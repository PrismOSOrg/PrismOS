#include "input/mouse.h"
#include "input/mouse_queue.h"

#include "debug/log.h"
#include "interrupts/irq.h"
#include "platform/io.h"
#include "platform/pci.h"
#include "platform/pic.h"

#define PS2_DATA_PORT 0x60U
#define PS2_STATUS_PORT 0x64U
#define PS2_COMMAND_PORT 0x64U
#define PS2_TIMEOUT 100000U
#define VMPORT_MAGIC 0x564D5868U
#define VMPORT_PORT 0x5658U
#define VMMOUSE_DATA 39U
#define VMMOUSE_STATUS 40U
#define VMMOUSE_COMMAND 41U
#define VMMOUSE_READ_ID 0x45414552U
#define VMMOUSE_ABSOLUTE 0x53424152U
#define VMMOUSE_DISABLE 0xF5U
#define VMMOUSE_VERSION 0x3442554AU
static MouseQueue mouse_queue;
static uint8_t mouse_packet[3];
static uint8_t mouse_packet_index;
static uint8_t vmmouse_active;
static uint8_t vmmouse_failed;

static int find_qemu_vga(const pci_device_t* device, void* context) {
    uint8_t* found = context;
    if (device->vendor_id == 0x1234U && device->device_id == 0x1111U
        && device->class_code == 0x03U && device->subclass == 0x00U) {
        *found = 1U;
        return 1;
    }
    return 0;
}

typedef struct {
    uint32_t eax, ebx, ecx, edx;
} VmPortResult;

static VmPortResult vmport(uint32_t command, uint32_t argument) {
    VmPortResult result = {VMPORT_MAGIC, argument, command, VMPORT_PORT};
    __asm__ volatile("inl %%dx, %%eax"
        : "+a"(result.eax), "+b"(result.ebx), "+c"(result.ecx), "+d"(result.edx)
        : : "memory");
    return result;
}

static int vmmouse_init(void) {
    uint8_t qemu_vga = 0U;
    VmPortResult result;
    (void)pci_scan(find_qemu_vga, &qemu_vga);
    if (!qemu_vga) return 0;
    result = vmport(10U, 0U);
    if (result.ebx != VMPORT_MAGIC || result.eax == UINT32_MAX) return 0;
    (void)vmport(VMMOUSE_COMMAND, VMMOUSE_READ_ID);
    result = vmport(VMMOUSE_STATUS, 0U);
    if ((result.eax >> 16) != 0U || (result.eax & 0xFFFFU) < 1U) {
        (void)vmport(VMMOUSE_COMMAND, VMMOUSE_DISABLE);
        return 0;
    }
    result = vmport(VMMOUSE_DATA, 1U);
    if (result.eax != VMMOUSE_VERSION) {
        (void)vmport(VMMOUSE_COMMAND, VMMOUSE_DISABLE);
        return 0;
    }
    (void)vmport(VMMOUSE_COMMAND, VMMOUSE_ABSOLUTE);
    return 1;
}

static int vmmouse_poll(void) {
    for (uint32_t i = 0U; i < 256U; i++) {
        VmPortResult status = vmport(VMMOUSE_STATUS, 0U);
        VmPortResult data;
        uint8_t buttons = 0U;
        if ((status.eax >> 16) != 0U) {
            (void)vmport(VMMOUSE_COMMAND, VMMOUSE_DISABLE);
            vmmouse_active = 0U;
            vmmouse_failed = 1U;
            return 0;
        }
        if ((status.eax & 0xFFFFU) < 4U) return 1;
        data = vmport(VMMOUSE_DATA, 4U);
        if (data.eax & 0x20U) buttons |= MOUSE_BUTTON_LEFT;
        if (data.eax & 0x10U) buttons |= MOUSE_BUTTON_RIGHT;
        if (data.eax & 0x08U) buttons |= MOUSE_BUTTON_MIDDLE;
        if (data.eax & 0x10000U) {
            mouse_queue_push(&mouse_queue, (int32_t)data.ebx, (int32_t)data.ecx, buttons);
        } else {
            uint16_t x = data.ebx > 65535U ? 65535U : (uint16_t)data.ebx;
            uint16_t y = data.ecx > 65535U ? 65535U : (uint16_t)data.ecx;
            mouse_queue_push_absolute(&mouse_queue, x, y, buttons);
        }
    }
    return 1;
}

static int ps2_wait_write(void) {
    for (uint32_t i = 0U; i < PS2_TIMEOUT; i++) {
        if ((inb(PS2_STATUS_PORT) & 0x02U) == 0U) return 0;
    }
    return -1;
}

static int ps2_command(uint8_t command) {
    if (ps2_wait_write() != 0) return -1;
    outb(PS2_COMMAND_PORT, command);
    return 0;
}

static int ps2_write_data(uint8_t data) {
    if (ps2_wait_write() != 0) return -1;
    outb(PS2_DATA_PORT, data);
    return 0;
}

static int ps2_read_data(int auxiliary, uint8_t* value) {
    for (uint32_t i = 0U; i < PS2_TIMEOUT; i++) {
        uint8_t status = inb(PS2_STATUS_PORT);
        if ((status & 0x01U) != 0U) {
            if (((status & 0x20U) != 0U) != auxiliary) return -1;
            *value = inb(PS2_DATA_PORT);
            return 0;
        }
    }
    return -1;
}

static int mouse_command(uint8_t command) {
    uint8_t response;
    if (ps2_command(0xD4U) != 0 || ps2_write_data(command) != 0
        || ps2_read_data(1, &response) != 0 || response != 0xFAU) {
        return -1;
    }
    return 0;
}

static void mouse_irq_handler(registers_t* regs) {
    uint8_t status;
    uint8_t data;
    (void)regs;

    status = inb(PS2_STATUS_PORT);
    if ((status & 0x21U) != 0x21U) return;
    data = inb(PS2_DATA_PORT);
    if ((status & 0xC0U) != 0U) {
        mouse_packet_index = 0U;
        return;
    }

    if (mouse_packet_index == 0U && (data & 0x08U) == 0U) return;
    mouse_packet[mouse_packet_index++] = data;
    if (mouse_packet_index == 3U) {
        uint8_t flags = mouse_packet[0];
        mouse_packet_index = 0U;
        if (vmmouse_active && vmmouse_poll()) return;
        int32_t dx = 0, dy = 0;
        if ((flags & 0xC0U) == 0U) {
            dx = (int32_t)mouse_packet[1] - ((flags & 0x10U) ? 256 : 0);
            dy = (int32_t)mouse_packet[2] - ((flags & 0x20U) ? 256 : 0);
        }
        mouse_queue_push(&mouse_queue, dx, -dy, (uint8_t)(flags & 0x07U));
    }
}

int mouse_init(void) {
    uint8_t config;
    uint32_t flags;

    __asm__ volatile("pushfl; popl %0; cli" : "=r"(flags) : : "memory");
    vmmouse_active = 0U;
    vmmouse_failed = 0U;
    /* Keyboard IRQ is still masked; discard any stale controller output. */
    for (uint32_t i = 0U; i < PS2_TIMEOUT && (inb(PS2_STATUS_PORT) & 1U); i++) {
        (void)inb(PS2_DATA_PORT);
    }

    if (ps2_command(0xA8U) != 0 || ps2_command(0x20U) != 0
        || ps2_read_data(0, &config) != 0
        || mouse_command(0xF6U) != 0 || mouse_command(0xF4U) != 0) {
        (void)ps2_command(0xA7U);
        if (flags & 0x200U) __asm__ volatile("sti" : : : "memory");
        return -1;
    }

    mouse_queue.buttons = 0U;
    mouse_queue_reset(&mouse_queue);
    mouse_packet_index = 0U;
    irq_register_handler(12U, mouse_irq_handler);
    if (ps2_command(0x60U) != 0 || ps2_write_data((uint8_t)((config | 0x02U) & ~0x20U)) != 0) {
        irq_unregister_handler(12U);
        (void)ps2_command(0xA7U);
        if (flags & 0x200U) __asm__ volatile("sti" : : : "memory");
        return -1;
    }
    vmmouse_active = (uint8_t)vmmouse_init();
    pic_unmask_irq(12U);
    if (flags & 0x200U) __asm__ volatile("sti" : : : "memory");
    return 0;
}

uint8_t mouse_reset_events(void) {
    uint32_t flags;
    uint8_t buttons;
    __asm__ volatile("pushfl; popl %0; cli" : "=r"(flags) : : "memory");
    buttons = mouse_queue_reset(&mouse_queue);
    if (flags & 0x200U) __asm__ volatile("sti" : : : "memory");
    return buttons;
}

int mouse_poll_event(MouseEvent* event) {
    uint32_t flags;
    int result;
    uint8_t failed;
    __asm__ volatile("pushfl; popl %0; cli" : "=r"(flags) : : "memory");
    result = mouse_queue_pop(&mouse_queue, event);
    failed = vmmouse_failed;
    vmmouse_failed = 0U;
    if (flags & 0x200U) __asm__ volatile("sti" : : : "memory");
    if (failed) WARNING_LOG("absolute mouse failed; using PS/2 relative input");
    return result;
}
