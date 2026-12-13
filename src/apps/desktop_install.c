#include "apps/desktop_install.h"

#include <stdint.h>

#include "apps/app_format.h"
#include "apps/app_loader.h"
#include "debug/log.h"
#include "filesystem/vfs.h"
#include "memory/paging.h"
#include "util/string.h"

typedef struct {
    uint32_t type, size, start, end;
    char name[];
} BootModule;

typedef struct {
    const char* name;
    int found;
} EntrySearch;

static int find_entry(const vfs_entry_t* entry, void* context) {
    EntrySearch* search = context;
    if (strcmp(entry->name, search->name) == 0) search->found = 1;
    return 0;
}

static int entry_exists(const char* directory, const char* name, int* exists) {
    EntrySearch search = {name, 0};
    if (vfs_list(directory, find_entry, &search) != 0) return -1;
    *exists = search.found;
    return 0;
}

int desktop_install_has_setup_marker(void) {
    int is_directory;
    return vfs_path_is_dir("/DATA/SETTINGS.DAT", &is_directory) == 0 && !is_directory;
}

static int ensure_setup_marker(void) {
    if (desktop_install_has_setup_marker()) return 0;
    return vfs_write_file("/DATA/SETTINGS.DAT", "1", 1U, 0);
}

static uint32_t read32(const uint8_t* bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8)
        | ((uint32_t)bytes[2] << 16) | ((uint32_t)bytes[3] << 24);
}

static int install_module(const BootModule* module, const char* prefix,
    const char* directory, uint16_t flags, int install_missing) {
    char path[23];
    uint32_t length = 0U, size, directory_length = 0U;
    int exists;
    const uint8_t* bytes;
    app_loader_image_t installed;
    if (module->size < sizeof(*module) + 10U || module->end <= module->start
        || module->end > 0xFFFFF000U) return -1;
    for (uint32_t i = 0U; i < 8U; i++) if (module->name[i] != prefix[i]) return -1;
    while (length < 12U && 16U + 8U + length < module->size
        && module->name[8U + length] != '\0') {
        char c = module->name[8U + length];
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.')) return -1;
        length++;
    }
    if (length < 5U || 16U + 8U + length >= module->size
        || module->name[8U + length] != '\0'
        || strcmp(module->name + 8U + length - 4U, ".APP") != 0) return -1;
    while (directory[directory_length] != '\0') directory_length++;
    if (directory_length + length + 2U > sizeof(path)) return -1;
    memcpy(path, directory, directory_length);
    path[directory_length++] = '/';
    memcpy(path + directory_length, module->name + 8U, length);
    path[directory_length + length] = '\0';
    if (entry_exists(directory, module->name + 8U, &exists) != 0) return -1;
    if (exists) {
        if (app_loader_load_image(path, &installed) == 0 && installed.header.flags == flags) return 0;
        WARNING_LOG("repairing invalid bundled app package");
    } else if (!install_missing) {
        return 0;
    }
    size = module->end - module->start;
    if (size < PRISM_APP_HEADER_SIZE || size > 96U * 1024U
        || (module->start < PAGING_USER_BASE + PAGING_USER_SIZE && module->end > PAGING_USER_BASE)) return -1;
    for (uint32_t page = module->start & 0xFFFFF000U; page < module->end; page += 4096U) {
        paging_map(page, page, PAGING_FLAG_READ_WRITE);
        if (paging_get_physical(page) != page) return -1;
    }
    bytes = (const uint8_t*)(uintptr_t)module->start;
    if (read32(bytes) != PRISM_APP_MAGIC || bytes[4] != PRISM_APP_FORMAT_VERSION
        || bytes[5] != 0U || bytes[6] != flags || bytes[7] != 0U
        || read32(bytes + 12U) > size - PRISM_APP_HEADER_SIZE
        || read32(bytes + 8U) >= read32(bytes + 12U)) return -1;
    return vfs_write_file(path, (const char*)bytes, size, 0);
}

int desktop_install_defaults(const void* boot_info) {
    const uint8_t* info = boot_info;
    const uint8_t* end;
    const BootModule* tag;
    int desktop_exists, pending, modules = 0, is_directory, terminal_installed, terminal_modules = 0;
    int install_desktop, ide_installed;
    if (info == 0 || entry_exists("/", "DESKTOP", &desktop_exists) != 0
        || entry_exists("/DATA", "DESKINIT", &pending) != 0
        || entry_exists("/DATA", "TERM1", &terminal_installed) != 0
        || entry_exists("/DATA", "IDE1", &ide_installed) != 0) return -1;
    if (desktop_exists && (vfs_path_is_dir("/DESKTOP", &is_directory) != 0 || !is_directory)) return -1;
    install_desktop = !desktop_exists || pending;
    if (install_desktop && !pending && vfs_write_file("/DATA/DESKINIT", "1", 1U, 0) != 0) return -1;
    if (!desktop_exists && vfs_mkdir("/DESKTOP") != 0) return -1;
    end = info + *(const uint32_t*)info;
    tag = (const BootModule*)(info + 8U);
    while ((const uint8_t*)tag + 8U <= end && tag->type != 0U) {
        if (tag->size < 8U || (const uint8_t*)tag + tag->size > end) return -1;
        if (tag->type == 3U && tag->size >= sizeof(*tag) + 8U
            && strncmp(tag->name, "desktop:", 8U) == 0) {
            int install_missing = install_desktop
                || (tag->size >= sizeof(*tag) + 8U + sizeof("BMPVIEW.APP")
                    && strncmp(tag->name + 8U, "BMPVIEW.APP", sizeof("BMPVIEW.APP")) == 0);
            if (install_module(tag, "desktop:", "/DESKTOP", PRISM_APP_FLAG_GUI, install_missing) != 0) {
                ERROR_LOG("failed to install desktop app module");
                return -1;
            }
            modules++;
        } else if (!ide_installed && tag->type == 3U
            && tag->size >= sizeof(*tag) + sizeof("ideinit:PRISMIDE.APP")
            && strncmp(tag->name, "ideinit:PRISMIDE.APP", sizeof("ideinit:PRISMIDE.APP")) == 0) {
            int exists;
            if (entry_exists("/DESKTOP", "PRISMIDE.APP", &exists) != 0
                || (!exists && install_module(tag, "ideinit:", "/DESKTOP", PRISM_APP_FLAG_GUI, 1) != 0)
                || vfs_write_file("/DATA/IDE1", "1", 1U, 0) != 0) return -1;
            ide_installed = 1;
        } else if (tag->type == 3U && tag->size >= sizeof(*tag) + 8U
            && strncmp(tag->name, "appinit:", 8U) == 0) {
            if (!terminal_installed && tag->size >= sizeof(*tag) + 8U + sizeof("TERMINAL.APP")
                && strncmp(tag->name + 8U, "TERMINAL.APP", sizeof("TERMINAL.APP")) == 0) {
                if (install_module(tag, "appinit:", "/DESKTOP", PRISM_APP_FLAG_GUI,
                        !terminal_installed) != 0) return -1;
                terminal_modules |= 1;
            } else if (!terminal_installed && tag->size >= sizeof(*tag) + 8U + sizeof("SHELL.APP")
                && strncmp(tag->name + 8U, "SHELL.APP", sizeof("SHELL.APP")) == 0) {
                if (install_module(tag, "appinit:", "/APPS", PRISM_APP_FLAG_TERMINAL,
                        !terminal_installed) != 0) return -1;
                terminal_modules |= 2;
            }
        }
        tag = (const BootModule*)((const uint8_t*)tag + ((tag->size + 7U) & ~7U));
    }
    if (!terminal_installed && (terminal_modules != 3
        || vfs_write_file("/DATA/TERM1", "1", 1U, 0) != 0)) return -1;
    if (install_desktop && (modules == 0 || vfs_rm("/DATA/DESKINIT") != 0)) return -1;
    return ensure_setup_marker();
}
