#include <stdint.h>

#include "debug/log.h"
#include "display/console.h"
#include "display/psf_font.h"
#include "shell/shell.h"
#include "interrupts/interrupts.h"
#include "input/keyboard.h"
#include "input/mouse.h"
#include "platform/process.h"
#include "comport/comport.h"
#include "memory/pmm.h"
#include "memory/paging.h"
#include "filesystem/blockdev.h"
#include "filesystem/partition_manager.h"
#include "filesystem/vfs.h"
#include "net/network.h"
#include "apps/app_manager.h"
#include "apps/desktop_install.h"
#include "apps/gui_desktop.h"

#include <stddef.h>
#include "display/serial.h"

extern unsigned int g_multiboot_magic;
extern unsigned int g_multiboot_info;
extern const uint8_t _binary_assets_fonts_cp850_8x16_psf_start[];
extern const uint8_t _binary_assets_fonts_cp850_8x16_psf_end[];

#define MULTIBOOT2_BOOTLOADER_MAGIC 0x36D76289U

struct multiboot_tag {
    uint32_t type;
    uint32_t size;
} __attribute__((packed));

struct multiboot_tag_framebuffer {
    uint32_t type;
    uint32_t size;
    uint64_t address;
    uint32_t pitch;
    uint32_t width;
    uint32_t height;
    uint8_t bpp;
    uint8_t framebuffer_type;
    uint16_t reserved;
    uint8_t red_position;
    uint8_t red_mask_size;
    uint8_t green_position;
    uint8_t green_mask_size;
    uint8_t blue_position;
    uint8_t blue_mask_size;
} __attribute__((packed));

static void kernel_halt(void) {
    while (1) {
    }
}

static int first_boot_prompt(void) {
    blockdev_drive_info_t drive_info;
    uint32_t drive = blockdev_current_drive();

    if (blockdev_get_drive_info(drive, &drive_info) != 0) {
        ERROR_LOG("could not identify the first-boot target disk");
        return -1;
    }

    console_set_color(COLOR_WHITE, COLOR_BLUE);
    console_clear();
    console_writeln("PrismOS first-boot setup");
    console_write("Target: drive ");
    console_write_uint(drive);
    console_write(" (");
    console_write_uint(drive_info.sector_count / 2048U);
    console_writeln(" MiB)");
    console_writeln("The disk is missing PrismOS folders or applications.");
    console_writeln("Y will erase its partition layout and format one FAT32 partition.");
    console_writeln("Existing files on this disk will be lost.");
    console_writeln("Type Y to set up, or N to continue without changing the disk:");

    for (;;) {
        KeyEvent event = keyboard_read_event();
        if (event.type != KEY_EVENT_CHARACTER) continue;
        if (event.character == 'y' || event.character == 'Y') {
            console_set_color(COLOR_WHITE, COLOR_BLACK);
            console_clear();
            return 1;
        }
        if (event.character == 'n' || event.character == 'N') {
            console_set_color(COLOR_WHITE, COLOR_BLACK);
            console_clear();
            return 0;
        }
    }
}

static void first_boot_setup_failed(void) {
    ERROR_LOG("first-boot disk setup failed; disk may be partially formatted");
    console_set_color(COLOR_LIGHT_RED, COLOR_BLACK);
    console_clear();
    console_writeln("First-boot setup failed.");
    console_writeln("The disk may be partially formatted; check storage and reboot.");
    console_writeln("Press any key to continue to the UI.");
    (void)keyboard_read_event();
    console_set_color(COLOR_WHITE, COLOR_BLACK);
}

static const struct multiboot_tag* multiboot2_next_tag(const struct multiboot_tag* tag) {
    uintptr_t next = (uintptr_t)tag + ((tag->size + 7U) & ~7U);
    return (const struct multiboot_tag*)next;
}

void main(void) {
    // First log point confirms kernel reached C entry.
    DEBUG_LOG("kernel entry");
    unsigned int magic = g_multiboot_magic;
    const uint8_t* boot_info = (const uint8_t*)(uintptr_t)g_multiboot_info;
    const uint8_t* font_start = _binary_assets_fonts_cp850_8x16_psf_start;
    const uint8_t* font_end = _binary_assets_fonts_cp850_8x16_psf_end;
    const uint32_t font_size = (uint32_t)(font_end - font_start);
    FramebufferInfo framebuffer = {0};
    int framebuffer_found = 0;
    int filesystem_ready = 0;

    if (magic != MULTIBOOT2_BOOTLOADER_MAGIC) {
        ERROR_LOG("invalid multiboot magic");
        kernel_halt();
    }

    if (boot_info != 0) {
        const uint32_t total_size = *(const uint32_t*)boot_info;
        const struct multiboot_tag* tag = (const struct multiboot_tag*)(boot_info + 8U);
        const struct multiboot_tag* end = (const struct multiboot_tag*)(boot_info + total_size);

        while (tag < end && tag->type != 0U) {
            if (tag->type == 8U) {
                const struct multiboot_tag_framebuffer* framebuffer_tag = (const struct multiboot_tag_framebuffer*)tag;

                /* Accept framebuffer provided by bootloader regardless of type.
                 * For RGB (type 1) we also capture color mask positions.
                 */
                framebuffer.address = framebuffer_tag->address;
                framebuffer.width = framebuffer_tag->width;
                framebuffer.height = framebuffer_tag->height;
                framebuffer.pitch = framebuffer_tag->pitch;
                framebuffer.bytes_per_pixel = (framebuffer_tag->bpp > 0) ? (uint8_t)((framebuffer_tag->bpp + 7U) / 8U) : 1U;

                if (framebuffer_tag->framebuffer_type == 1U) {
                    framebuffer.red_position = framebuffer_tag->red_position;
                    framebuffer.red_mask_size = framebuffer_tag->red_mask_size;
                    framebuffer.green_position = framebuffer_tag->green_position;
                    framebuffer.green_mask_size = framebuffer_tag->green_mask_size;
                    framebuffer.blue_position = framebuffer_tag->blue_position;
                    framebuffer.blue_mask_size = framebuffer_tag->blue_mask_size;
                } else {
                    /* For non-RGB framebuffers, choose a reasonable default mapping. */
                    framebuffer.red_position = 16;
                    framebuffer.red_mask_size = 8;
                    framebuffer.green_position = 8;
                    framebuffer.green_mask_size = 8;
                    framebuffer.blue_position = 0;
                    framebuffer.blue_mask_size = 8;
                }

                framebuffer_found = 1;
            }

            tag = multiboot2_next_tag(tag);
        }
    }

    if (!framebuffer_found) {
        ERROR_LOG("no framebuffer tag found");
        /* Initialize serial early so we have output on UEFI/modern machines */
        serial_init();
        serial_write("No framebuffer found. Using serial fallback for diagnostics.\n");

        if (boot_info == 0) {
            serial_write("multiboot info pointer is NULL\n");
            kernel_halt();
        }

        const uint32_t total_size = *(const uint32_t*)boot_info;
        serial_write("multiboot total_size: ");
        serial_write_hex(total_size);
        serial_write("\n");

        const struct multiboot_tag* tag = (const struct multiboot_tag*)(boot_info + 8U);
        const struct multiboot_tag* end = (const struct multiboot_tag*)(boot_info + total_size);

        while (tag < end && tag->type != 0U) {
            serial_write("tag type: ");
            serial_write_hex(tag->type);
            serial_write("\n");
            tag = multiboot2_next_tag(tag);
        }

        kernel_halt();
    }

    if (!psf_font_init(font_start, font_size)) {
        WARNINIG_LOG("PSF font load failed, using fallback");
        serial_init();
        serial_write("PSF load failed, using built-in fallback font\n");
    }

    // Console init is a key transition from boot parsing to interactive output.
    DEBUG_LOG("initializing console");
    console_init(&framebuffer);

    pmm_init(boot_info, &framebuffer);
    paging_init(&framebuffer);

    interrupts_init();
    if (mouse_init() != 0) {
        WARNING_LOG("PS/2 mouse initialization failed");
    }
    keyboard_init();
    comport_irq_init();
    if (process_self_test() != 0) {
        ERROR_LOG("isolated process scheduler self-test failed");
    } else {
        DEBUG_LOG("isolated process scheduler self-test passed");
    }

    if (network_init() == 0) {
        DEBUG_LOG("network interface initialized");
    } else {
        DEBUG_LOG("no supported network interface detected");
    }

    if (blockdev_init_disk() != 0) {
        ERROR_LOG("storage init failed");
        console_writeln("Storage initialization failed");
    } else {
        int partition_result = partition_manager_init();
        int filesystem_result = partition_result == 0 ? vfs_init() : -1;
        int setup_marker = filesystem_result == 0 ? desktop_install_has_setup_marker() : 0;

        if (setup_marker) {
            filesystem_ready = 1;
        } else {
            int answer;
            answer = first_boot_prompt();
            if (answer > 0) {
                vfs_unmount();
                if (partition_manager_format_default_disk() == 0 && vfs_init() == 0) {
                    filesystem_ready = 1;
                    DEBUG_LOG("first-boot disk setup completed");
                } else {
                    first_boot_setup_failed();
                }
            } else if (answer == 0) {
                DEBUG_LOG("first-boot disk setup skipped by user");
            }
        }
    }

    if (filesystem_ready) {
        DEBUG_LOG("filesystem mounted");
        if (app_manager_init() != 0) {
            ERROR_LOG("app manager init failed");
            console_writeln("Application manager initialization failed");
        } else if (desktop_install_defaults(boot_info) != 0) {
            ERROR_LOG("desktop app installation failed");
            console_writeln("Desktop app installation failed; check the boot media and disk.");
        }
    }

    if (gui_desktop_run() != 0) {
        ERROR_LOG("desktop failed; starting console");
        shell_run("Desktop failed; using the console.");
    } else {
        shell_run(0);
    }
}

void __cxa_pure_virtual() { }

void _exit(void) { kernel_halt(); }