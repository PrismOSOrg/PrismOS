#include "display/bochs_display.h"

#include "debug/log.h"
#include "display/console.h"
#include "memory/paging.h"
#include "platform/io.h"
#include "platform/pci.h"

#define DISPI_INDEX 0x1CEU
#define DISPI_DATA 0x1CFU
#define DISPI_ENABLE 4U
#define DISPI_ENABLED 1U
#define DISPI_GETCAPS 2U
#define DISPI_LFB 0x40U
#define DISPI_VIDEO_MEMORY 10U
#define DISPI_CONFIG 12U
#define DISPI_CONFIG_SUPPORT 0x1000U
#define DISPI_CONFIG_VRAM_SIZE 0x0001U
#define DISPI_VBOX_VIDEO_ID 0xBE00U

static uint16_t read_register(uint16_t index) {
    outw(DISPI_INDEX, index);
    return inw(DISPI_DATA);
}

static void write_register(uint16_t index, uint16_t value) {
    outw(DISPI_INDEX, index);
    outw(DISPI_DATA, value);
}

typedef struct {
    uint64_t address;
    int found, is_vbox;
} DisplayProbe;

static int find_vga(const pci_device_t* device, void* context) {
    DisplayProbe* probe = context;
    uint64_t base;
    int is_io;
    int supported_adapter = (device->vendor_id == 0x1234U && device->device_id == 0x1111U)
        || (device->vendor_id == 0x80EEU && device->device_id == 0xBEEFU);
    if (!supported_adapter || device->class_code != 0x03U || device->subclass != 0x00U) return 0;
    for (uint8_t bar = 0U; bar < 6U; bar++) {
        if (pci_read_bar(device, bar, &base, &is_io) == 0 && !is_io && base == probe->address) {
            probe->found = 1;
            probe->is_vbox = device->vendor_id == 0x80EEU;
            return 1;
        }
    }
    return 0;
}

static uint32_t video_memory_size_bytes(int is_vbox) {
    uint16_t old_config;
    uint32_t size;
    if (!is_vbox) return (uint32_t)read_register(DISPI_VIDEO_MEMORY) * 65536U;

    old_config = read_register(DISPI_CONFIG);
    write_register(DISPI_CONFIG, DISPI_CONFIG_SUPPORT | DISPI_CONFIG_VRAM_SIZE);
    if (inl(DISPI_DATA) == 0U) {
        write_register(DISPI_CONFIG, old_config);
        return 0U;
    }
    write_register(DISPI_CONFIG, DISPI_CONFIG_VRAM_SIZE);
    size = inl(DISPI_DATA);
    write_register(DISPI_CONFIG, old_config);
    return size;
}

int bochs_display_available(void) {
    FramebufferInfo framebuffer;
    DisplayProbe probe;
    uint16_t id;
    console_get_framebuffer(&framebuffer);
    if (framebuffer.address < 0x80000000ULL || framebuffer.address > 0xFFFFFFFFULL
        || (framebuffer.address & 4095U) != 0U
        || framebuffer.bytes_per_pixel != 4U || framebuffer.pitch != framebuffer.width * 4U
        || framebuffer.red_position != 16U || framebuffer.red_mask_size != 8U
        || framebuffer.green_position != 8U || framebuffer.green_mask_size != 8U
        || framebuffer.blue_position != 0U || framebuffer.blue_mask_size != 8U) {
        DEBUG_LOG("bochs display: boot framebuffer format is incompatible");
        return 0;
    }
    probe.address = framebuffer.address;
    probe.found = 0;
    probe.is_vbox = 0;
    (void)pci_scan(find_vga, &probe);
    if (!probe.found) {
        DEBUG_LOG("bochs display: matching PCI framebuffer not found");
        return 0;
    }
    id = read_register(0U);
    if (id < 0xB0C2U || id > 0xB0C5U
        || (read_register(DISPI_ENABLE) & DISPI_ENABLED) == 0U
        || read_register(1U) != framebuffer.width || read_register(2U) != framebuffer.height
        || read_register(3U) != 32U) {
        DEBUG_LOG("bochs display: active VBE mode is incompatible");
        return 0;
    }
    return 1;
}

int bochs_display_set_mode(uint32_t width, uint32_t height) {
    FramebufferInfo framebuffer;
    DisplayProbe probe;
    uint16_t old[10], maximum_width, maximum_height;
    uint32_t start, size;
    if ((width != 800U || height != 600U) && (width != 1920U || height != 1080U)) return -1;
    if (!bochs_display_available()) return -1;
    console_get_framebuffer(&framebuffer);
    probe.address = framebuffer.address;
    probe.found = 0;
    probe.is_vbox = 0;
    (void)pci_scan(find_vga, &probe);
    if (!probe.found) return -1;
    for (uint16_t i = 1U; i <= 9U; i++) old[i] = read_register(i);
    write_register(DISPI_ENABLE, old[DISPI_ENABLE] | DISPI_GETCAPS);
    maximum_width = read_register(1U);
    maximum_height = read_register(2U);
    write_register(DISPI_ENABLE, old[DISPI_ENABLE]);
    size = width * height * 4U;
    if (width > maximum_width || height > maximum_height
        || video_memory_size_bytes(probe.is_vbox) < size
        || framebuffer.address + size > 0xFFFFF000ULL) return -1;
    start = (uint32_t)framebuffer.address;
    for (uint32_t offset = 0U; offset < size; offset += 4096U) {
        paging_map(start + offset, start + offset, PAGING_FLAG_READ_WRITE);
        if (paging_get_physical(start + offset) != start + offset) return -1;
    }
    write_register(DISPI_ENABLE, 0U);
    write_register(1U, (uint16_t)width);
    write_register(2U, (uint16_t)height);
    write_register(3U, 32U);
    write_register(DISPI_ENABLE, DISPI_ENABLED | DISPI_LFB);
    framebuffer.width = width;
    framebuffer.height = height;
    framebuffer.pitch = width * 4U;
    if (read_register(1U) == width && read_register(2U) == height
        && read_register(3U) == 32U && console_resize_buffered(&framebuffer) == 0) return 0;
    write_register(DISPI_ENABLE, 0U);
    for (uint16_t i = 1U; i <= 3U; i++) write_register(i, old[i]);
    write_register(DISPI_ENABLE, old[DISPI_ENABLE]);
    write_register(6U, old[6U]);
    write_register(8U, old[8U]);
    write_register(9U, old[9U]);
    ERROR_LOG("display mode change failed; restored previous mode");
    return -1;
}
