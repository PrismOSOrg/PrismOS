#include "apps/gui_desktop.h"

#include "apps/app_manager.h"
#include "apps/app_loader.h"
#include "apps/bmp.h"
#include "apps/bytecode_vm.h"
#include "apps/desktop_background.h"
#include "apps/gui_protocol.h"
#include "apps/gui_bitmap.h"
#include "apps/gui_cells.h"
#include "apps/gui_icon.h"
#include "apps/ide_model.h"
#include "apps/prismcc_runtime.h"
#include "debug/log.h"
#include "display/bochs_display.h"
#include "display/console.h"
#include "display/psf_font.h"
#include "display/ttf_font.h"
#include "filesystem/vfs.h"
#include "input/keyboard.h"
#include "input/mouse.h"
#include "interrupts/interrupts.h"
#include "memory/paging.h"
#include "memory/pmm.h"
#include "net/network.h"
#include "platform/io.h"
#include "platform/process.h"
#include "util/string.h"

#define WINDOW_BACKGROUND 0x252525U
#define WINDOW_HEADER 0x353535U
#define WINDOW_BORDER 0x4A4A4AU
#define COMPONENT_BUTTON 0x404040U
#define COMPONENT_PRESSED 0x202020U
#define COMPONENT_INPUT 0x101010U
#define COMPONENT_ROW 0x404040U
#define DESKTOP_TEXT 0xF1F4F7U
#define BACKGROUND_DARK 0x180A0EU
#define BACKGROUND_BLUE 0x10243AU
#define WINDOW_WIDTH 536U
#define WINDOW_HEIGHT 394U
#define CLIENT_X 6U
#define CLIENT_Y 28U
#define CLIENT_WIDTH 524U
#define CLIENT_HEIGHT 360U
#define GUI_EVENT_QUEUE 32U
#define GUI_PAGE_SIZE 4096U
#define DESKTOP_ITEMS_MAX 192U
#define DESKTOP_CELL_WIDTH 100U
#define DESKTOP_CELL_HEIGHT 100U
#define STATUS_BUTTON_WIDTH 80U
#define STATUS_ROW_HEIGHT 22U
#define CELL_WIDTH 8U
#define CELL_HEIGHT 16U
#define IDE_APP_PATH "/DESKTOP/PRISMIDE.APP"
#define TASKBAR_HEIGHT 28U
#define TASKBAR_LAUNCHER_WIDTH 44U
#define TASKBAR_MIN_TAB_WIDTH 96U
#define TASKBAR_SCROLL_WIDTH 24U
#define TASKBAR_MENU_WIDTH 168U
#define TASKBAR_MENU_ITEM_HEIGHT 24U
#define CAPTION_BUTTON_WIDTH 21U
#define CAPTION_BUTTON_HEIGHT 20U
#define TITLE_CLICK_MS 500U

extern const uint8_t _binary_assets_fonts_Roboto_Regular_ttf_start[];
extern const uint8_t _binary_assets_fonts_Roboto_Regular_ttf_end[];
typedef struct {
    char name[13];
    uint8_t directory, has_icon;
    uint32_t icon[16U * 16U];
} DesktopItem;

typedef struct {
    ApplicationGui ui;
    uint32_t owner, image_size;
    int resumed;
    char package[GUI_PATH_MAX];
    uint8_t image[BCVM_GUI_IMAGE_MAX];
} GuiVmWindow;

typedef struct {
    uint32_t pid, x, y, width, height;
    uint32_t restore_x, restore_y, restore_width, restore_height;
    char id[GUI_APP_ID_MAX], name[GUI_APP_NAME_MAX];
    char argument[GUI_PATH_MAX];
    GuiScene scene;
    GuiCellGrid cells;
    GuiBitmap bitmap;
    GuiEvent events[GUI_EVENT_QUEUE];
    DesktopItem taskbar_icon;
    DesktopItem file_icons[GUI_FILES_PER_PAGE];
    uint32_t head, tail;
    int closing, resizable, is_ide, close_events, minimized, maximized;
    GuiVmWindow* vm;
} GuiWindow;

typedef struct {
    uint32_t width, height, cursor_x, cursor_y;
    GuiWindow** windows;
    uint32_t* order;
    uint32_t* taskbar_order;
    uint32_t window_capacity, window_count, focus, taskbar_first;
    TtfFont font;
    char status[GUI_TEXT_MAX];
    uint8_t buttons;
    uint32_t capture_pid, capture_id, capture_app;
    uint32_t drag_start_x, drag_start_y, title_click_pid, title_click_time, title_click_x, title_click_y;
    int capture_kind, dragging, drag_moved;
    int32_t drag_x, drag_y;
    int dirty, font_failed, cursor_text;
    DesktopBackground background;
    uint32_t display_available;
    uint32_t pending_width, pending_height, pending_pid;
    uint32_t item_count, item_total, item_offset, page_size, columns;
    int console_requested, menu_open;
    DesktopItem items[DESKTOP_ITEMS_MAX];
} Desktop;

enum { CAPTURE_NONE, CAPTURE_ICON, CAPTURE_CLOSE, CAPTURE_COMPONENT, CAPTURE_DRAG, CAPTURE_RESIZE,
    CAPTURE_PREV, CAPTURE_NEXT, CAPTURE_TASKBAR_APP, CAPTURE_LAUNCHER,
    CAPTURE_MENU_CONSOLE, CAPTURE_MENU_RESTART, CAPTURE_MENU_SHUTDOWN,
    CAPTURE_MINIMIZE, CAPTURE_MAXIMIZE, CAPTURE_TASKBAR_PREV, CAPTURE_TASKBAR_NEXT };
static Desktop desktop;
static uint32_t next_gui_pid = PROCESS_PID_LIMIT;
static GuiScene scene_buffer;
static GuiDirectory directory_buffer;
static GuiFileContent file_buffer;
static GuiFileSegment segment_buffer;
static GuiIdeWrite ide_write_buffer;
static uint8_t gui_file_transfer_buffer[4096U];
static GuiIdeBuildRequest ide_build_request;
static GuiIdeBuildResult ide_build_result;
static uint32_t ide_build_pid;
static int ide_build_for_run;
static uint32_t ide_run_pid, ide_image_size, ide_gui_pid;
static const uint8_t* ide_image;
static BcvmPreview ide_preview;
static BcvmPreviewInput ide_preview_input;
static int ide_preview_resume, ide_input_ready;
static int reload_desktop(void);
static int capture_hit(void);
static void read_item_icon(DesktopItem* item, const char* path);
static void taskbar_show(uint32_t pid);

static void copy_text(char* destination, const char* source, uint32_t capacity) {
    uint32_t i = 0U;
    if (capacity == 0U) return;
    while (i + 1U < capacity && source[i] != '\0') {
        destination[i] = source[i];
        i++;
    }
    destination[i] = '\0';
}

static int is_app_name(const char* name) {
    uint32_t length = 0U;
    while (name[length] != '\0') length++;
    return length >= 4U && name[length - 4U] == '.'
        && (name[length - 3U] == 'A' || name[length - 3U] == 'a')
        && (name[length - 2U] == 'P' || name[length - 2U] == 'p')
        && (name[length - 1U] == 'P' || name[length - 1U] == 'p');
}

static int is_bmp_name(const char* name) {
    uint32_t length = 0U;
    while (name[length] != '\0') length++;
    if (length < 4U || name[length - 4U] != '.') return 0;
    return (name[length - 3U] == 'B' || name[length - 3U] == 'b')
        && (name[length - 2U] == 'M' || name[length - 2U] == 'm')
        && (name[length - 1U] == 'P' || name[length - 1U] == 'p');
}

static int valid_text(const char* text, uint32_t capacity) {
    for (uint32_t i = 0U; i < capacity; i++) {
        unsigned char c = (unsigned char)text[i];
        if (c == 0U) return 1;
        if (c < 32U || c > 126U) return 0;
    }
    return 0;
}

static GuiWindow* find_window(uint32_t pid) {
    for (uint32_t i = 0U; i < desktop.window_capacity; i++) {
        if (desktop.windows[i] != 0 && desktop.windows[i]->pid == pid && pid != 0U)
            return desktop.windows[i];
    }
    return 0;
}

static void set_status(const char* text) {
    copy_text(desktop.status, text, sizeof(desktop.status));
    desktop.dirty = 1;
}

static int send_event(GuiWindow* window, GuiEvent event) {
    if (window->vm != 0) {
        if (application_gui_event(&window->vm->ui, &event) == 0) return 0;
        WARNING_LOG("GUI Application activation queue full");
        set_status("Application input queue full.");
        return -1;
    }
    if (event.type == GUI_EVENT_RESIZE) {
        for (uint32_t i = window->tail; i != window->head; i = (i + 1U) % GUI_EVENT_QUEUE) {
            if (window->events[i].type == GUI_EVENT_RESIZE) {
                window->events[i] = event;
                return 0;
            }
        }
    }
    uint32_t next = (window->head + 1U) % GUI_EVENT_QUEUE;
    if (next == window->tail) {
        WARNING_LOG("desktop application event queue full");
        set_status("Application input queue full.");
        return -1;
    }
    window->events[window->head] = event;
    window->head = next;
    return 0;
}

static void notify_tasks(void) {
    for (uint32_t i = 0U; i < desktop.window_capacity; i++) {
        GuiWindow* window = desktop.windows[i];
        if (window != 0 && window->pid != 0U) {
            (void)send_event(window, (GuiEvent){GUI_EVENT_TASKS_CHANGED, 0U, 0, 0, 0U});
        }
    }
}

static void focus_window(uint32_t pid) {
    GuiWindow* window = find_window(pid);
    if (window == 0) return;
    for (uint32_t i = 0U; i < desktop.window_count; i++) {
        if (desktop.order[i] == pid) {
            int was_minimized = window->minimized;
            window->minimized = 0;
            if (i + 1U == desktop.window_count && desktop.focus == pid && !was_minimized) return;
            for (uint32_t j = i + 1U; j < desktop.window_count; j++) desktop.order[j - 1U] = desktop.order[j];
            desktop.order[desktop.window_count - 1U] = pid;
            desktop.focus = pid;
            taskbar_show(pid);
            desktop.dirty = 1;
            return;
        }
    }
}

static uint32_t top_visible_window(void) {
    for (uint32_t i = desktop.window_count; i > 0U; i--) {
        GuiWindow* window = find_window(desktop.order[i - 1U]);
        if (window != 0 && !window->minimized) return window->pid;
    }
    return 0U;
}

static void minimize_window(GuiWindow* window) {
    if (window->minimized) return;
    window->minimized = 1;
    if (desktop.focus == window->pid) desktop.focus = top_visible_window();
    desktop.title_click_pid = 0U;
    desktop.dirty = 1;
}

static void resize_vm_controls(GuiWindow* window) {
    if (window->vm == 0) return;
    uint32_t client_width = window->width - (WINDOW_WIDTH - CLIENT_WIDTH);
    uint32_t width = client_width > 24U ? client_width - 24U : 1U;
    if (width > UINT16_MAX) width = UINT16_MAX;
    for (uint32_t i = 0U; i < window->vm->ui.scene.count; i++)
        window->vm->ui.scene.components[i].width = (uint16_t)width;
}

static void set_window_geometry(GuiWindow* window, uint32_t x, uint32_t y,
    uint32_t width, uint32_t height) {
    int resized = window->width != width || window->height != height;
    if (window->x == x && window->y == y && !resized) return;
    window->x = x;
    window->y = y;
    window->width = width;
    window->height = height;
    if (resized) {
        if (window->vm != 0) resize_vm_controls(window);
        else (void)send_event(window, (GuiEvent){GUI_EVENT_RESIZE, 0U, 0, 0, 0U});
    }
    desktop.dirty = 1;
}

static void fit_window_geometry(GuiWindow* window, uint32_t x, uint32_t y,
    uint32_t width, uint32_t height) {
    uint32_t bottom = desktop.height > STATUS_ROW_HEIGHT ? desktop.height - STATUS_ROW_HEIGHT : desktop.height;
    uint32_t top = bottom > TASKBAR_HEIGHT ? TASKBAR_HEIGHT : 0U;
    uint32_t available_height = bottom - top;
    if (width > desktop.width) width = desktop.width;
    if (height > available_height) height = available_height;
    if (x > desktop.width - width) x = desktop.width - width;
    if (y < top) y = top;
    if (y > bottom - height) y = bottom - height;
    set_window_geometry(window, x, y, width, height);
}

static void maximize_window(GuiWindow* window) {
    uint32_t bottom = desktop.height > STATUS_ROW_HEIGHT ? desktop.height - STATUS_ROW_HEIGHT : desktop.height;
    uint32_t top = bottom > TASKBAR_HEIGHT ? TASKBAR_HEIGHT : 0U;
    set_window_geometry(window, 0U, top, desktop.width, bottom - top);
}

static void toggle_maximize(GuiWindow* window) {
    if (!window->maximized) {
        window->restore_x = window->x;
        window->restore_y = window->y;
        window->restore_width = window->width;
        window->restore_height = window->height;
        window->maximized = 1;
        maximize_window(window);
    } else {
        window->maximized = 0;
        fit_window_geometry(window, window->restore_x, window->restore_y,
            window->restore_width, window->restore_height);
    }
    desktop.dirty = 1;
}

static size_t window_index_pages(uint32_t capacity) {
    return ((size_t)capacity * (sizeof(GuiWindow*) + 2U * sizeof(uint32_t))
        + GUI_PAGE_SIZE - 1U) / GUI_PAGE_SIZE;
}

static uint32_t allocate_window_slot(void) {
    uint32_t slot = 0U;
    while (slot < desktop.window_capacity && desktop.windows[slot] != 0) slot++;
    if (slot == desktop.window_capacity) {
        uint32_t capacity = desktop.window_capacity == 0U ? 4U : desktop.window_capacity * 2U;
        if (capacity < desktop.window_capacity
            || capacity > UINT32_MAX / (sizeof(GuiWindow*) + 2U * sizeof(uint32_t))) {
            ERROR_LOG("desktop window index capacity exhausted");
            return UINT32_MAX;
        }
        GuiWindow** windows = pmm_alloc_pages_below(window_index_pages(capacity),
            PAGING_KERNEL_IDENTITY_LIMIT);
        if (windows == 0) {
            ERROR_LOG("desktop window index allocation failed");
            return UINT32_MAX;
        }
        uint32_t* order = (uint32_t*)(windows + capacity);
        uint32_t* taskbar_order = order + capacity;
        for (uint32_t i = 0U; i < capacity; i++) {
            windows[i] = i < desktop.window_capacity ? desktop.windows[i] : 0;
            order[i] = i < desktop.window_count ? desktop.order[i] : 0U;
            taskbar_order[i] = i < desktop.window_count ? desktop.taskbar_order[i] : 0U;
        }
        if (desktop.windows != 0)
            pmm_free_pages(desktop.windows, window_index_pages(desktop.window_capacity));
        desktop.windows = windows;
        desktop.order = order;
        desktop.taskbar_order = taskbar_order;
        desktop.window_capacity = capacity;
    }
    GuiWindow* window = pmm_alloc_pages_below((sizeof(*window) + GUI_PAGE_SIZE - 1U) / GUI_PAGE_SIZE,
        PAGING_KERNEL_IDENTITY_LIMIT);
    if (window == 0) {
        ERROR_LOG("desktop window allocation failed");
        return UINT32_MAX;
    }
    memset(window, 0, sizeof(*window));
    desktop.windows[slot] = window;
    return slot;
}

static void release_window_slot(uint32_t slot) {
    pmm_free_pages(desktop.windows[slot], (sizeof(GuiWindow) + GUI_PAGE_SIZE - 1U) / GUI_PAGE_SIZE);
    desktop.windows[slot] = 0;
}

static void attach_window(uint32_t slot, uint32_t pid, const char* name, uint32_t length,
    int is_ide, const char* argument, GuiVmWindow* vm) {
    GuiWindow* window = desktop.windows[slot];
    memset(window, 0, sizeof(*window));
    window->pid = pid;
    window->vm = vm;
    window->is_ide = is_ide;
    window->width = WINDOW_WIDTH;
    window->height = WINDOW_HEIGHT;
    if (argument != 0) copy_text(window->argument, argument, sizeof(window->argument));
    for (uint32_t i = 0U; i < length; i++) {
        char c = name[i];
        window->id[i] = c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
        window->name[i] = c;
    }
    if (is_ide) copy_text(window->name, "PrismIDE", sizeof(window->name));
    window->x = desktop.width > WINDOW_WIDTH ? (desktop.width - WINDOW_WIDTH) / 2U : 0U;
    window->y = desktop.height > WINDOW_HEIGHT ? (desktop.height - WINDOW_HEIGHT) / 2U : 0U;
    if (window->y < TASKBAR_HEIGHT) window->y = TASKBAR_HEIGHT;
    if (desktop.window_count > 0U && desktop.width > WINDOW_WIDTH + desktop.window_count * 18U)
        window->x = (window->x + desktop.window_count * 18U) % (desktop.width - WINDOW_WIDTH + 1U);
    if (desktop.window_count > 0U && desktop.height > WINDOW_HEIGHT + desktop.window_count * 18U)
        window->y = (window->y + desktop.window_count * 18U) % (desktop.height - WINDOW_HEIGHT + 1U);
    desktop.order[desktop.window_count] = pid;
    desktop.taskbar_order[desktop.window_count] = pid;
    desktop.window_count++;
    focus_window(pid);
    notify_tasks();
}

static uint32_t open_gui_vm(const uint8_t* image, uint32_t size, const char* name, uint32_t length,
    const char* package, uint32_t owner) {
    if (size > BCVM_GUI_IMAGE_MAX || !bytecode_vm_gui_valid_image(image, size)) {
        ERROR_LOG("desktop could not start GUI bytecode: invalid image");
        return 0U;
    }
    uint32_t slot = allocate_window_slot();
    if (slot == UINT32_MAX) return 0U;
    GuiVmWindow* vm = pmm_alloc_pages_below((sizeof(*vm) + GUI_PAGE_SIZE - 1U) / GUI_PAGE_SIZE,
        PAGING_KERNEL_IDENTITY_LIMIT);
    if (vm == 0) {
        ERROR_LOG("desktop GUI application allocation failed");
        release_window_slot(slot);
        return 0U;
    }
    memset(&vm->ui, 0, sizeof(vm->ui));
    vm->owner = owner;
    vm->resumed = 0;
    vm->image_size = size;
    vm->package[0] = '\0';
    if (package != 0) copy_text(vm->package, package, sizeof(vm->package));
    memcpy(vm->image, image, size);
    uint32_t pid, first_pid = next_gui_pid;
    do {
        pid = next_gui_pid++;
        if (next_gui_pid == 0U) next_gui_pid = PROCESS_PID_LIMIT;
        if (find_window(pid) != 0 && next_gui_pid == first_pid) {
            ERROR_LOG("desktop GUI identifier space exhausted");
            pmm_free_pages(vm, (sizeof(*vm) + GUI_PAGE_SIZE - 1U) / GUI_PAGE_SIZE);
            release_window_slot(slot);
            return 0U;
        }
    } while (find_window(pid) != 0);
    attach_window(slot, pid, name, length, 0, 0, vm);
    if (package != 0 && package[0] != '\0')
        read_item_icon(&desktop.windows[slot]->taskbar_icon, package);
    return pid;
}

static int open_app_path(const char* path, const char* argument) {
    int is_ide = strcmp(path, IDE_APP_PATH) == 0;
    if (is_ide) {
        for (uint32_t i = 0U; i < desktop.window_capacity; i++) {
            if (desktop.windows[i] != 0 && desktop.windows[i]->is_ide) {
                focus_window(desktop.windows[i]->pid);
                return 0;
            }
        }
    }
    const char* name = ide_leaf(path);
    uint32_t length = 0U;
    while (name[length] != '\0' && name[length] != '.' && length + 1U < GUI_APP_ID_MAX) length++;
    uint32_t slot, pid;
    app_loader_image_t image;
    if (length == 0U || app_loader_load_image(path, &image) != 0) {
        ERROR_LOG("desktop could not load GUI application");
        return -1;
    }
    if (image.header.flags == PRISM_APP_FLAGS_GUI_VM && image.entry_offset == 0U && argument == 0)
        return open_gui_vm(image.image, image.image_size, name, length, path, 0U) != 0U ? 0 : -1;
    slot = allocate_window_slot();
    if (slot == UINT32_MAX) return -1;
    if (image.header.flags != PRISM_APP_FLAG_GUI
        || process_create(image.image, image.image_size, image.entry_offset, &pid) != 0) {
        ERROR_LOG("desktop could not start GUI application");
        release_window_slot(slot);
        return -1;
    }
    attach_window(slot, pid, name, length, is_ide, argument, 0);
    read_item_icon(&desktop.windows[slot]->taskbar_icon, path);
    return 0;
}

static int open_app_id(const char* id) {
    char path[23] = "/DESKTOP/";
    uint32_t length = 0U;
    int is_directory;
    while (id[length] != '\0' && length < 8U) {
        char c = id[length];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))) return -1;
        path[9U + length] = c >= 'a' && c <= 'z' ? (char)(c - 'a' + 'A') : c;
        length++;
    }
    if (length == 0U || id[length] != '\0') return -1;
    copy_text(path + 9U + length, ".APP", sizeof(path) - 9U - length);
    if (vfs_path_is_dir(path, &is_directory) == 0 && !is_directory) return open_app_path(path, 0);
    memcpy(path, "/APPS/", 6U);
    for (uint32_t i = 0U; i < length + 5U; i++) path[6U + i] = path[9U + i];
    return open_app_path(path, 0);
}

static int open_bitmap(const char* path) {
    int directory;
    if (!is_bmp_name(path) || vfs_path_is_dir(path, &directory) != 0 || directory) return -1;
    return open_app_path("/DESKTOP/BMPVIEW.APP", path);
}
static int close_window(uint32_t pid) {
    GuiWindow* window = find_window(pid);
    if (window == 0 || (window->vm == 0 && process_kill(pid) != 0)) return -1;
    if (window->vm != 0) {
        bytecode_vm_gui_discard(pid);
        if (ide_gui_pid == pid) {
            ide_gui_pid = 0U;
            ide_preview.state = window->vm->ui.state >= BCVM_PREVIEW_EXITED
                ? window->vm->ui.state : BCVM_PREVIEW_STOPPED;
            ide_preview.exit_code = window->vm->ui.exit_code;
        }
    }
    if (ide_build_pid == pid) ide_build_pid = 0U;
    if (ide_run_pid == pid) {
        uint32_t child = ide_gui_pid;
        ide_run_pid = 0U;
        if (child != 0U) (void)close_window(child);
        else bytecode_vm_preview_discard();
    }
    for (uint32_t i = 0U; i < desktop.window_count; i++) {
        if (desktop.order[i] == pid) {
            for (uint32_t j = i + 1U; j < desktop.window_count; j++) desktop.order[j - 1U] = desktop.order[j];
            desktop.window_count--;
            break;
        }

    }
    for (uint32_t i = 0U; i < desktop.window_count + 1U; i++) {
        if (desktop.taskbar_order[i] == pid) {
            for (uint32_t j = i + 1U; j < desktop.window_count + 1U; j++)
                desktop.taskbar_order[j - 1U] = desktop.taskbar_order[j];
            break;
        }
    }
    if (window->vm != 0)
        pmm_free_pages(window->vm, (sizeof(GuiVmWindow) + GUI_PAGE_SIZE - 1U) / GUI_PAGE_SIZE);
    for (uint32_t i = 0U; i < desktop.window_capacity; i++) {
        if (desktop.windows[i] == window) {
            release_window_slot(i);
            break;
        }
    }
    if (desktop.focus == pid) desktop.focus = top_visible_window();
    if (desktop.title_click_pid == pid) desktop.title_click_pid = 0U;
    if (desktop.capture_pid == pid) {
        desktop.capture_kind = CAPTURE_NONE;
        desktop.dragging = 0;
    }
    desktop.dirty = 1;
    notify_tasks();
    return 0;
}

static int request_close(GuiWindow* window) {
    if (!window->close_events) return close_window(window->pid);
    focus_window(window->pid);
    return send_event(window, (GuiEvent){GUI_EVENT_CLOSE, 0U, 0, 0, 0U}) == 0 ? 1 : -1;
}

static int directory_visitor(const vfs_entry_t* entry, void* context) {
    GuiDirectory* directory = context;
    if (strcmp(entry->name, ".") == 0 || strcmp(entry->name, "..") == 0) return 0;
    if (directory->total >= directory->offset && directory->count < GUI_FILES_PER_PAGE) {
        GuiFileEntry* target = &directory->entries[directory->count++];
        copy_text(target->name, entry->name, sizeof(target->name));
        target->directory = entry->is_directory;
        target->size = entry->size;
    }
    directory->total++;
    return 0;
}

static int desktop_visitor(const vfs_entry_t* entry, void* context) {
    Desktop* state = context;
    if (strcmp(entry->name, ".") == 0 || strcmp(entry->name, "..") == 0) return 0;
    if (state->item_total >= state->item_offset && state->item_count < state->page_size) {
        DesktopItem* item = &state->items[state->item_count++];
        memset(item, 0, sizeof(*item));
        copy_text(item->name, entry->name, sizeof(item->name));
        item->directory = entry->is_directory;
    }
    state->item_total++;
    return 0;
}

static uint32_t read_u32le(const uint8_t* bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8)
        | ((uint32_t)bytes[2] << 16) | ((uint32_t)bytes[3] << 24);
}

static void read_item_icon(DesktopItem* item, const char* path) {
    uint8_t header[PRISM_APP_HEADER_SIZE];
    uint8_t icon_header[BMP_READ_HEADER_SIZE], row[1024U];
    BmpImage image;
    uint32_t count, total, offset;
    if (item->directory) return;
    if (vfs_read_file_segment(path, 0U, (char*)header, sizeof(header), &count, &total) != 0
        || count != sizeof(header) || gui_icon_offset(header, total, &offset) != 0) return;
    if (vfs_read_file_segment(path, offset, (char*)icon_header, sizeof(icon_header), &count, &total) != 0) return;
    if (gui_icon_valid(icon_header, count)) {
        uint32_t foreground = read_u32le(icon_header + 4U) & 0xFFFFFFU;
        uint32_t background = read_u32le(icon_header + 8U) & 0xFFFFFFU;
        for (uint32_t y = 0U; y < 16U; y++) {
            uint16_t bits = (uint16_t)(((uint16_t)icon_header[12U + y * 2U] << 8)
                | icon_header[13U + y * 2U]);
            for (uint32_t x = 0U; x < 16U; x++)
                item->icon[y * 16U + x] = (bits & (0x8000U >> x)) ? foreground : background;
        }
    } else {
        if (bmp_parse(icon_header, count, total - offset, &image) != 0 || image.width > 256U) return;
        for (uint32_t y = 0U; y < 16U; y++) {
            uint32_t source_y = y * image.height / 16U;
            uint32_t size = image.stride;
            if (vfs_read_file_segment(path, offset + bmp_row_offset(&image, source_y),
                    (char*)row, size, &count, &total) != 0 || count != size) return;
            for (uint32_t x = 0U; x < 16U; x++)
                item->icon[y * 16U + x] = bmp_rgb(&image,
                    row + bmp_pixel_offset(&image, x * image.width / 16U), x * image.width / 16U);
        }
    }
    item->has_icon = 1U;
}

static void load_file_icons(GuiWindow* window, const GuiDirectory* directory, uint32_t flags) {
    uint32_t length = (uint32_t)strlen(directory->path);
    /* Older installed File Manager packages do not request icons explicitly. */
    if ((flags & GUI_DIRECTORY_LOAD_ICONS) == 0U && strcmp(window->id, "filemngr") != 0) return;
    memset(window->file_icons, 0, sizeof(window->file_icons));
    for (uint32_t i = 0U; i < directory->count; i++) {
        const GuiFileEntry* entry = &directory->entries[i];
        DesktopItem* icon = &window->file_icons[i];
        uint32_t name_length = (uint32_t)strlen(entry->name);
        uint32_t prefix = length;
        char path[GUI_PATH_MAX];
        if (entry->directory || !is_app_name(entry->name)
            || length + name_length + (length > 1U ? 1U : 0U) >= sizeof(path)) continue;
        copy_text(icon->name, entry->name, sizeof(icon->name));
        copy_text(path, directory->path, sizeof(path));
        if (prefix > 1U) path[prefix++] = '/';
        copy_text(path + prefix, entry->name, sizeof(path) - prefix);
        read_item_icon(icon, path);
    }
}

static int reload_desktop(void) {
    uint32_t rows;
    desktop.capture_kind = CAPTURE_NONE;
    desktop.columns = desktop.width / DESKTOP_CELL_WIDTH;
    rows = desktop.height > 60U ? (desktop.height - 60U) / DESKTOP_CELL_HEIGHT : 0U;
    if (desktop.columns == 0U) desktop.columns = 1U;
    if (rows == 0U) rows = 1U;
    desktop.page_size = desktop.columns > DESKTOP_ITEMS_MAX / rows ?
        DESKTOP_ITEMS_MAX : desktop.columns * rows;
    desktop.item_count = 0U;
    desktop.item_total = 0U;
    if (vfs_list("/DESKTOP", desktop_visitor, &desktop) != 0) {
        ERROR_LOG("could not list desktop directory");
        set_status("Cannot read /DESKTOP.");
        return -1;
    }
    if (desktop.item_offset >= desktop.item_total && desktop.item_offset != 0U) {
        desktop.item_offset = desktop.item_total == 0U ? 0U :
            ((desktop.item_total - 1U) / desktop.page_size) * desktop.page_size;
        desktop.item_count = desktop.item_total = 0U;
        if (vfs_list("/DESKTOP", desktop_visitor, &desktop) != 0) {
            ERROR_LOG("could not refresh desktop directory");
            set_status("Cannot read /DESKTOP.");
            return -1;
        }
    }
    for (uint32_t i = 0U; i < desktop.item_count; i++) {
        char path[23] = "/DESKTOP/";
        copy_text(path + 9U, desktop.items[i].name, sizeof(path) - 9U);
        read_item_icon(&desktop.items[i], path);
    }
    desktop.dirty = 1;
    return 0;
}

static int valid_scene(const GuiScene* scene, const GuiWindow* window) {
    uint32_t client_width = window->width - (WINDOW_WIDTH - CLIENT_WIDTH);
    uint32_t client_height = window->height - (WINDOW_HEIGHT - CLIENT_HEIGHT);
    if (scene->count > GUI_COMPONENT_MAX) return 0;
    for (uint32_t i = 0U; i < scene->count; i++) {
        const GuiComponent* c = &scene->components[i];
        if (c->type < GUI_COMPONENT_LABEL || c->type > GUI_COMPONENT_FILE_HEADER
            || (c->type != GUI_COMPONENT_LABEL && c->type != GUI_COMPONENT_CELLS
                && c->type != GUI_COMPONENT_BITMAP && c->type != GUI_COMPONENT_FILE_HEADER && c->id == 0U)
            || c->width == 0U || c->height == 0U
            || c->x >= client_width || c->y >= client_height
            || c->width > client_width - c->x || c->height > client_height - c->y
            || (c->type == GUI_COMPONENT_CELLS
                && (c->width > GUI_CELL_COLUMNS * CELL_WIDTH
                    || c->height > GUI_CELL_ROWS * CELL_HEIGHT))
            || (c->type == GUI_COMPONENT_BITMAP
                && (c->width > GUI_BITMAP_WIDTH || c->height > GUI_BITMAP_HEIGHT))
            || !valid_text(c->text, sizeof(c->text))) return 0;
    }
    return 1;
}

static int ide_write(uint32_t pid, uint32_t address) {
    GuiIdeWrite* write = &ide_write_buffer;
    if (process_copy_from(pid, write, address, sizeof(*write)) != 0 || write->overwrite > 1U
        || write->size > sizeof(write->data) || !valid_text(write->path, sizeof(write->path)))
        return -1;
    if (ide_equal(write->path, IDE_RECENT_PATH)) {
        char name[9], old[sizeof(IDE_RECENT_PREFIX) + 9U];
        uint32_t size, total;
        if (!ide_recent_parse(write->data, write->size, name)) return -1;
        int overwrite = vfs_read_file_segment(IDE_RECENT_PATH, 0U, old, sizeof(old), &size, &total) == 0
            && size == total && ide_recent_parse(old, size, name);
        return vfs_replace_file(IDE_RECENT_PATH, write->data, write->size, overwrite);
    }
    if (!ide_path(write->path, 0)) return -1;
    const char* leaf = ide_leaf(write->path);
    if (ide_equal(leaf, IDE_MANIFEST)) {
        char parent[GUI_PATH_MAX];
        IdeProject project;
        uint32_t length = (uint32_t)(leaf - write->path - 1);
        memcpy(parent, write->path, length);
        parent[length] = '\0';
        if (!ide_path(parent, 1) || ide_manifest_parse(write->data, write->size, &project) != IDE_MANIFEST_OK)
            return -1;
    } else {
        uint32_t length;
        int crlf;
        if (!ide_source(leaf)
            || ide_text_decode(0, write->data, write->size, &length, &crlf) != IDE_TEXT_OK)
            return -1;
    }
    return vfs_replace_file(write->path, write->data, write->size, (int)write->overwrite);
}

static int ide_rename(uint32_t pid, uint32_t address) {
    GuiIdeRename request;
    int directory;
    if (process_copy_from(pid, &request, address, sizeof(request)) != 0
        || !ide_path(request.path, 0) || ide_path(request.path, 1)
        || !valid_text(request.name, sizeof(request.name))
        || vfs_path_is_dir(request.path, &directory) != 0 || !ide_name(request.name, directory)
        || ide_equal(ide_leaf(request.path), IDE_MANIFEST) || ide_equal(request.name, IDE_MANIFEST)
        || (!directory && (!ide_source(ide_leaf(request.path)) || !ide_source(request.name))))
        return -1;
    return vfs_rename(request.path, request.name);
}

static void complete_ide_build(void) {
    const char* root = ide_build_request.root;
    char source[GUI_PATH_MAX], path[GUI_PATH_MAX], manifest[IDE_MANIFEST_MAX];
    uint32_t size, total;
    IdeProject project;
    PrismCCDiagnostic diagnostic;
    GuiIdeBuildResult* result = &ide_build_result;
    if (ide_build_pid == 0U || result->result != GUI_IDE_PENDING) return;
    if (!ide_join(path, root, IDE_MANIFEST)
        || vfs_read_file_segment(path, 0U, manifest, sizeof(manifest), &size, &total) != 0) {
        result->result = GUI_IDE_READ_ERROR;
        copy_text(result->message, "Cannot read PROJECT.PRJ.", sizeof(result->message));
        return;
    }
    int parsed = size == total ? ide_manifest_parse(manifest, size, &project) : IDE_MANIFEST_INVALID;
    if (parsed == IDE_MANIFEST_UNSUPPORTED_API) {
        result->result = GUI_IDE_API_VERSION_ERROR;
        copy_text(result->message, "Unsupported Application API in PROJECT.PRJ.",
            sizeof(result->message));
        return;
    }
    if (parsed != IDE_MANIFEST_OK || !ide_join(source, root, project.source)
        || !ide_join(result->output, root, project.target == IDE_TARGET_PDR ? "BUILD.PDR"
            : project.target == IDE_TARGET_GUI ? "WINDOW.APP"
            : project.target == IDE_TARGET_APPLICATION ? "PROGRAM.APP" : "BUILD.APP")) {
        result->result = GUI_IDE_MANIFEST_ERROR;
        copy_text(result->message, "Invalid PROJECT.PRJ: check version, name, source and target.",
            sizeof(result->message));
        return;
    }
    if (ide_build_for_run && project.target == IDE_TARGET_PDR) {
        result->result = GUI_IDE_TARGET_ERROR;
        copy_text(result->message, "PDR drivers cannot run in PrismIDE. Use the console.",
            sizeof(result->message));
        return;
    }
    int compiled, gui = project.target == IDE_TARGET_GUI;
    if (ide_build_for_run) {
        result->output[0] = '\0';
        compiled = prismcc_compile_preview(root, source, project.api_version, gui, &ide_image, &ide_image_size,
            result->message, sizeof(result->message), &diagnostic);
        if (compiled == PRISMCC_PROJECT_OK) {
            if (gui) {
                ide_gui_pid = open_gui_vm(ide_image, ide_image_size, project.name,
                    ide_length(project.name), 0, ide_build_pid);
                if (ide_gui_pid == 0U) {
                    result->result = GUI_IDE_LAUNCH_ERROR;
                    copy_text(result->message, "Close another window and run again.", sizeof(result->message));
                    return;
                }
            }
            memset(&ide_preview, 0, sizeof(ide_preview));
            ide_input_ready = ide_preview_resume = 0;
            ide_run_pid = ide_build_pid;
        }
    } else compiled = prismcc_compile_project(root, source, result->output,
        project.api_version, gui, (int)ide_build_request.overwrite,
        result->message, sizeof(result->message), &diagnostic);
    switch (compiled) {
        case PRISMCC_PROJECT_OK: result->result = GUI_IDE_OK; break;
        case PRISMCC_PROJECT_READ_ERROR: result->result = GUI_IDE_READ_ERROR; break;
        case PRISMCC_PROJECT_OUTPUT_ERROR: result->result = GUI_IDE_OUTPUT_ERROR; break;
        case PRISMCC_PROJECT_OUTPUT_EXISTS: result->result = GUI_IDE_OUTPUT_EXISTS; break;
        default:
            result->result = GUI_IDE_COMPILE_ERROR;
            result->line = diagnostic.line;
            result->column = diagnostic.column;
            copy_text(result->path, diagnostic.path, sizeof(result->path));
            break;
    }
}

static void tick_ide_run(void) {
    if (ide_run_pid == 0U || ide_gui_pid != 0U
        || (ide_preview.state != BCVM_PREVIEW_RUNNING && !ide_input_ready)) return;
    bytecode_vm_preview_slice(ide_image, ide_image_size, &ide_preview,
        ide_input_ready ? &ide_preview_input : 0, ide_preview_resume);
    ide_preview_resume = 1;
    ide_input_ready = 0;
}

static void tick_gui_windows(void) {
    for (uint32_t i = 0U; i < desktop.window_capacity; i++) {
        GuiWindow* window = desktop.windows[i];
        if (window == 0) continue;
        GuiVmWindow* vm = window->vm;
        if (vm == 0) continue;
        bytecode_vm_gui_slice(window->pid, vm->image, vm->image_size, vm->package[0] != '\0' ? vm->package : 0,
            &vm->ui, vm->resumed);
        vm->resumed = 1;
        if (vm->ui.state >= BCVM_PREVIEW_EXITED) {
            if (vm->owner == 0U)
                set_status(vm->ui.state == BCVM_PREVIEW_STEP_LIMIT ? "GUI Application instruction limit reached."
                    : vm->ui.state != BCVM_PREVIEW_EXITED ? "GUI Application runtime error."
                    : vm->ui.exit_code == 0 ? "GUI Application exited." : "GUI Application returned an error.");
            if (close_window(window->pid) != 0) ERROR_LOG("desktop could not close finished GUI Application");
        } else if (vm->ui.dirty) {
            resize_vm_controls(window);
            if (vm->ui.title[0] != '\0') copy_text(window->name, vm->ui.title, sizeof(window->name));
            vm->ui.dirty = 0U;
            desktop.dirty = 1;
        }
    }
}

static int normalize_file_path(const char* path, char* normalized) {
    return valid_text(path, GUI_PATH_MAX) && path[0] == '/'
        && vfs_normalize_path("/", path, normalized, GUI_PATH_MAX) == 0
        && normalized[1] != '\0';
}

static int file_parent_path(const char* path, char* parent, const char** leaf) {
    uint32_t length = 0U, slash = UINT32_MAX;
    while (path[length] != '\0') {
        if (path[length] == '/') slash = length;
        length++;
    }
    if (slash == UINT32_MAX || slash + 1U == length) return -1;
    *leaf = path + slash + 1U;
    if (slash == 0U) {
        parent[0] = '/';
        parent[1] = '\0';
    } else {
        memcpy(parent, path, slash);
        parent[slash] = '\0';
    }
    return 0;
}

static int same_file_parent(const char* left, const char* right) {
    char left_parent[GUI_PATH_MAX], right_parent[GUI_PATH_MAX];
    const char* left_leaf;
    const char* right_leaf;
    return file_parent_path(left, left_parent, &left_leaf) == 0
        && file_parent_path(right, right_parent, &right_leaf) == 0
        && strcmp(left_parent, right_parent) == 0;
}

static int transfer_file(const GuiFileTransfer* request) {
    char source[GUI_PATH_MAX], destination[GUI_PATH_MAX], parent[GUI_PATH_MAX];
    const char* destination_leaf;
    uint32_t offset = 0U, read_size = 0U, total = 0U;
    int source_is_directory = 0, destination_is_directory = 0, parent_is_directory = 0;
    if (request->move > 1U
        || !normalize_file_path(request->source, source)
        || !normalize_file_path(request->destination, destination)
        || strcmp(source, destination) == 0
        || vfs_path_is_dir(source, &source_is_directory) != 0 || source_is_directory
        || vfs_path_is_dir(destination, &destination_is_directory) == 0
        || file_parent_path(destination, parent, &destination_leaf) != 0
        || vfs_path_is_dir(parent, &parent_is_directory) != 0 || !parent_is_directory) return -1;

    if (request->move && same_file_parent(source, destination)) {
        if (vfs_rename(source, destination_leaf) != 0) return -1;
        (void)reload_desktop();
        return 0;
    }

    if (vfs_read_file_segment(source, 0U, (char*)gui_file_transfer_buffer,
            sizeof(gui_file_transfer_buffer), &read_size, &total) != 0) return -1;
    if (total == 0U) {
        if (vfs_write_file(destination, "", 0U, 0) != 0) return -1;
    } else {
        while (offset < total) {
            if (read_size == 0U || read_size > sizeof(gui_file_transfer_buffer)
                || vfs_write_file(destination, (const char*)gui_file_transfer_buffer,
                    read_size, offset != 0U) != 0) {
                int is_directory;
                if (vfs_path_is_dir(destination, &is_directory) == 0
                    && !is_directory && vfs_rm(destination) != 0)
                    ERROR_LOG("file transfer failed and partial destination could not be removed");
                return -1;
            }
            offset += read_size;
            if (offset < total && vfs_read_file_segment(source, offset,
                    (char*)gui_file_transfer_buffer, sizeof(gui_file_transfer_buffer),
                    &read_size, &total) != 0) {
                int is_directory;
                if (vfs_path_is_dir(destination, &is_directory) == 0
                    && !is_directory && vfs_rm(destination) != 0)
                    ERROR_LOG("file transfer failed and partial destination could not be removed");
                return -1;
            }
        }
    }

    if (request->move && vfs_rm(source) != 0) {
        (void)reload_desktop();
        return 1;
    }
    (void)reload_desktop();
    return 0;
}

static int32_t desktop_service(uint32_t pid, uint32_t operation, uint32_t address, uint32_t extra) {
    GuiWindow* window = find_window(pid);
    if (window == 0) return -1;
    if (operation == GUI_SERVICE_CLOCK) return (int32_t)system_uptime_ms();
    if (operation == GUI_SERVICE_CLOSE_EVENTS) {
        if (extra > 1U) return -1;
        window->close_events = (int)extra;
        return 0;
    }
    if (operation == GUI_SERVICE_IDE_WRITE) return window->is_ide ? ide_write(pid, address) : -1;
    if (operation == GUI_SERVICE_IDE_RENAME) return window->is_ide ? ide_rename(pid, address) : -1;
    if (operation == GUI_SERVICE_IDE_BUILD || operation == GUI_SERVICE_IDE_RUN) {
        if (!window->is_ide || ide_build_pid != 0U || ide_run_pid != 0U
            || process_copy_from(pid, &ide_build_request, address, sizeof(ide_build_request)) != 0
            || ide_build_request.overwrite > (operation == GUI_SERVICE_IDE_BUILD ? 1U : 0U)
            || !ide_path(ide_build_request.root, 1)) return -1;
        memset(&ide_build_result, 0, sizeof(ide_build_result));
        ide_build_for_run = operation == GUI_SERVICE_IDE_RUN;
        ide_build_pid = pid;
        return 0;
    }
    if (operation == GUI_SERVICE_IDE_BUILD_STATUS) {
        if (ide_build_pid != pid || process_copy_to(pid, address, &ide_build_result,
            sizeof(ide_build_result)) != 0) return -1;
        if (ide_build_result.result != GUI_IDE_PENDING) ide_build_pid = 0U;
        return 0;
    }
    if (operation == GUI_SERVICE_IDE_RUN_STATUS) {
        if (ide_run_pid != pid || process_copy_to(pid, address, &ide_preview, sizeof(ide_preview)) != 0)
            return -1;
        if (ide_preview.state >= BCVM_PREVIEW_EXITED) ide_run_pid = 0U;
        return 0;
    }
    if (operation == GUI_SERVICE_IDE_RUN_INPUT) {
        if (ide_run_pid != pid || ide_input_ready
            || process_copy_from(pid, &ide_preview_input, address, sizeof(ide_preview_input)) != 0
            || !bytecode_vm_preview_input_valid(ide_preview.state, &ide_preview_input)) return -1;
        ide_input_ready = 1;
        return 0;
    }
    if (operation == GUI_SERVICE_IDE_RUN_STOP) {
        if (ide_run_pid != pid || ide_preview.state >= BCVM_PREVIEW_EXITED) return -1;
        if (ide_gui_pid != 0U) return close_window(ide_gui_pid);
        ide_input_ready = 0;
        ide_preview.state = BCVM_PREVIEW_STOPPED;
        bytecode_vm_preview_discard();
        return 0;
    }
    if (operation == GUI_SERVICE_WINDOW_INFO) {
        GuiWindowInfo info = {window->width - (WINDOW_WIDTH - CLIENT_WIDTH),
            window->height - (WINDOW_HEIGHT - CLIENT_HEIGHT)};
        return process_copy_to(pid, address, &info, sizeof(info));
    }
    if (operation == GUI_SERVICE_WINDOW_RESIZABLE) {
        if (extra > 1U) return -1;
        window->resizable = (int)extra;
        if (window->resizable && desktop.height > STATUS_ROW_HEIGHT) {
            uint32_t usable_height = desktop.height - STATUS_ROW_HEIGHT;
            if (window->height > usable_height) window->height = usable_height;
            if (window->y > usable_height - window->height)
                window->y = usable_height - window->height;
        }
        desktop.dirty = 1;
        return 0;
    }
    if (operation == GUI_SERVICE_POLL) {
        if (window->tail == window->head) return 0;
        if (process_copy_to(pid, address, &window->events[window->tail], sizeof(GuiEvent)) != 0) return -1;
        window->tail = (window->tail + 1U) % GUI_EVENT_QUEUE;
        return 1;
    }
    if (operation == GUI_SERVICE_PRESENT) {
        if (process_copy_from(pid, &scene_buffer, address, sizeof(scene_buffer)) != 0
            || !valid_scene(&scene_buffer, window)) {
            ERROR_LOG("desktop rejected an invalid application scene");
            return -1;
        }
        window->scene = scene_buffer;
        desktop.dirty = 1;
        return 0;
    }
    if (operation == GUI_SERVICE_CELLS) {
        GuiCellUpdate update;
        if (process_copy_from(pid, &update, address, sizeof(update)) != 0
            || gui_cells_update(&window->cells, &update) != 0) {
            ERROR_LOG("desktop rejected an invalid application cell update");
            return -1;
        }
        desktop.dirty = 1;
        return 0;
    }
    if (operation == GUI_SERVICE_BITMAP) {
        GuiBitmapUpdate update;
        if (process_copy_from(pid, &update, address, sizeof(update)) != 0
            || gui_bitmap_update(&window->bitmap, &update) != 0) {
            ERROR_LOG("desktop rejected an invalid bitmap update");
            return -1;
        }
        desktop.dirty = 1;
        return 0;
    }
    if (operation == GUI_SERVICE_OPEN_ARGUMENT)
        return process_copy_to(pid, address, window->argument, sizeof(window->argument));
    if (operation == GUI_SERVICE_TASK_INFO) {
        GuiTaskInfo task;
        GuiWindow* target;
        if (process_copy_from(pid, &task, address, sizeof(task)) != 0
            || task.index >= desktop.window_count) return -1;
        target = find_window(desktop.taskbar_order[task.index]);
        if (target == 0) return -1;
        task.pid = target->pid;
        copy_text(task.id, target->id, sizeof(task.id));
        copy_text(task.name, target->name, sizeof(task.name));
        return process_copy_to(pid, address, &task, sizeof(task));
    }
    if (operation == GUI_SERVICE_TASK_OPEN) {
        char id[GUI_APP_ID_MAX];
        if (process_copy_from(pid, id, address, sizeof(id)) != 0 || !valid_text(id, sizeof(id))) return -1;
        return open_app_id(id);
    }
    if (operation == GUI_SERVICE_TASK_OPEN_PATH) {
        char path[GUI_PATH_MAX], normalized[GUI_PATH_MAX];
        if (process_copy_from(pid, path, address, sizeof(path)) != 0
            || !valid_text(path, sizeof(path)) || path[0] != '/'
            || vfs_normalize_path("/", path, normalized, sizeof(normalized)) != 0) return -1;
        return open_app_path(normalized, 0);
    }
    if (operation == GUI_SERVICE_OPEN_FILE) {
        char path[GUI_PATH_MAX], normalized[GUI_PATH_MAX];
        if (process_copy_from(pid, path, address, sizeof(path)) != 0
            || !valid_text(path, sizeof(path)) || path[0] != '/'
            || vfs_normalize_path("/", path, normalized, sizeof(normalized)) != 0) return -1;
        return open_bitmap(normalized);
    }
    if (operation == GUI_SERVICE_TASK_CLOSE) {
        GuiWindow* target = find_window(extra);
        if (target == 0) return -1;
        if (target == window) {
            target->closing = 1;
            return 0;
        }
        return request_close(target);
    }
    if (operation == GUI_SERVICE_DIRECTORY) {
        if (process_copy_from(pid, &directory_buffer, address, sizeof(directory_buffer)) != 0
            || !valid_text(directory_buffer.path, sizeof(directory_buffer.path))
            || directory_buffer.path[0] != '/') return -1;
        directory_buffer.count = 0U;
        directory_buffer.total = 0U;
        if (vfs_list(directory_buffer.path, directory_visitor, &directory_buffer) != 0) return -1;
        load_file_icons(window, &directory_buffer, extra);
        return process_copy_to(pid, address, &directory_buffer, sizeof(directory_buffer));
    }
    if (operation == GUI_SERVICE_READ_FILE) {
        if (process_copy_from(pid, &file_buffer, address, sizeof(file_buffer)) != 0
            || !valid_text(file_buffer.path, sizeof(file_buffer.path))
            || file_buffer.path[0] != '/') return -1;
        if (vfs_read_file_segment(file_buffer.path, 0U, file_buffer.content, sizeof(file_buffer.content),
                &file_buffer.size, &file_buffer.total) != 0) return -1;
        return process_copy_to(pid, address, &file_buffer, sizeof(file_buffer));
    }
    if (operation == GUI_SERVICE_READ_SEGMENT) {
        if (process_copy_from(pid, &segment_buffer, address, sizeof(segment_buffer)) != 0
            || !valid_text(segment_buffer.path, sizeof(segment_buffer.path))
            || segment_buffer.path[0] != '/') return -1;
        if (vfs_read_file_segment(segment_buffer.path, segment_buffer.offset,
                (char*)segment_buffer.data, sizeof(segment_buffer.data),
                &segment_buffer.size, &segment_buffer.total) != 0) return -1;
        return process_copy_to(pid, address, &segment_buffer, sizeof(segment_buffer));
    }
    if (operation == GUI_SERVICE_FILE_TRANSFER) {
        GuiFileTransfer transfer;
        if (process_copy_from(pid, &transfer, address, sizeof(transfer)) != 0) return -1;
        return transfer_file(&transfer);
    }
    if (operation == GUI_SERVICE_FILE_RENAME) {
        GuiFileRename rename;
        char normalized[GUI_PATH_MAX];
        int is_directory;
        if (process_copy_from(pid, &rename, address, sizeof(rename)) != 0
            || !normalize_file_path(rename.path, normalized)
            || !valid_text(rename.name, sizeof(rename.name))
            || vfs_path_is_dir(normalized, &is_directory) != 0
            || vfs_rename(normalized, rename.name) != 0) return -1;
        (void)reload_desktop();
        return 0;
    }
    if (operation >= GUI_SERVICE_CREATE_FILE && operation <= GUI_SERVICE_DELETE_DIRECTORY) {
        char path[GUI_PATH_MAX], normalized[GUI_PATH_MAX];
        if (process_copy_from(pid, path, address, sizeof(path)) != 0 || !valid_text(path, sizeof(path))
            || path[0] != '/' || vfs_normalize_path("/", path, normalized, sizeof(normalized)) != 0
            || normalized[1] == '\0') return -1;
        int result;
        switch (operation) {
            case GUI_SERVICE_CREATE_FILE: {
                int is_directory;
                result = vfs_path_is_dir(normalized, &is_directory) == 0 ? -1 : vfs_touch(normalized);
                break;
            }
            case GUI_SERVICE_CREATE_DIRECTORY: result = vfs_mkdir(normalized); break;
            case GUI_SERVICE_DELETE_FILE: result = vfs_rm(normalized); break;
            default: result = vfs_rmdir(normalized); break;
        }
        if (result == 0) (void)reload_desktop();
        return result;
    }
    if (operation == GUI_SERVICE_DISPLAY_INFO) {
        uint32_t theme = desktop.background.setting.mode == GUI_BACKGROUND_COLOR
            && desktop.background.setting.color == BACKGROUND_DARK ? 0U
            : desktop.background.setting.mode == GUI_BACKGROUND_COLOR
                && desktop.background.setting.color == BACKGROUND_BLUE ? 1U : 2U;
        GuiDisplayInfo info = {desktop.width, desktop.height, desktop.display_available, theme};
        return process_copy_to(pid, address, &info, sizeof(info));
    }
    if (operation == GUI_SERVICE_DISPLAY_SET) {
        GuiDisplayInfo info;
        if (!desktop.display_available || desktop.pending_pid != 0U
            || process_copy_from(pid, &info, address, sizeof(info)) != 0
            || !((info.width == 800U && info.height == 600U)
                || (info.width == 1920U && info.height == 1080U))) return -1;
        desktop.pending_width = info.width;
        desktop.pending_height = info.height;
        desktop.pending_pid = pid;
        return 0;
    }
    if (operation == GUI_SERVICE_THEME_SET) {
        if (extra > 1U) return -1;
        desktop_background_destroy(&desktop.background);
        desktop.background.setting.mode = GUI_BACKGROUND_COLOR;
        desktop.background.setting.color = extra ? BACKGROUND_BLUE : BACKGROUND_DARK;
        desktop.background.setting.path[0] = '\0';
        desktop.dirty = 1;
        return 0;
    }
    if (operation == GUI_SERVICE_BACKGROUND_GET)
        return process_copy_to(pid, address, &desktop.background.setting, sizeof(GuiBackground));
    if (operation == GUI_SERVICE_BACKGROUND_SET) {
        GuiBackground setting;
        if (process_copy_from(pid, &setting, address, sizeof(setting)) != 0
            || desktop_background_set(&desktop.background, &setting, desktop.width, desktop.height) != 0)
            return -1;
        desktop.dirty = 1;
        return 0;
    }
    return -1;
}

static void draw_text(const char* text, uint32_t x, uint32_t y, uint32_t size,
    uint32_t color) {
    if (!desktop.font_failed && ttf_font_draw_text(&desktop.font, text, (int)x, (int)y,
            size, color) != 0) {
        ERROR_LOG("desktop TrueType text rendering failed");
        desktop.font_failed = 1;
    }
}

static void draw_terminal_glyph(uint32_t codepoint, uint32_t x, uint32_t y, uint32_t color,
    uint8_t attributes) {
    uint32_t font_height = psf_font_get_height();
    const uint8_t* glyph = psf_font_get_glyph(codepoint < 128U ? codepoint : '?');
    if (glyph == 0 || font_height == 0U) return;
    for (uint32_t row = 0U; row < CELL_HEIGHT; row++) {
        uint8_t bits = glyph[row * font_height / CELL_HEIGHT];
        if (attributes & GUI_CELL_BOLD) bits |= (uint8_t)(bits << 1);
        for (uint32_t column = 0U; column < CELL_WIDTH;) {
            if ((bits & (1U << column)) == 0U) {
                column++;
                continue;
            }
            uint32_t start = column++;
            while (column < CELL_WIDTH && (bits & (1U << column)) != 0U) column++;
            console_fill_rgb_rect(x + start, y + row, column - start, 1U, color);
        }
    }
}

static void draw_icon(uint32_t index) {
    DesktopItem* item = &desktop.items[index];
    uint32_t x = (index % desktop.columns) * DESKTOP_CELL_WIDTH;
    uint32_t y = TASKBAR_HEIGHT + 4U + (index / desktop.columns) * DESKTOP_CELL_HEIGHT;
    if (item->has_icon) {
        for (uint32_t row = 0U; row < 16U; row++) {
            for (uint32_t col = 0U; col < 16U; col++)
                console_fill_rgb_rect(x + 24U + col * 3U, y + row * 3U, 3U, 3U,
                    item->icon[row * 16U + col]);
        }
    } else if (item->directory) {
        console_fill_rgb_rect(x + 24U, y + 8U, 48U, 36U, 0xD5A653U);
        console_fill_rgb_rect(x + 24U, y + 3U, 22U, 8U, 0xD5A653U);
    } else {
        console_fill_rgb_rect(x + 30U, y, 36U, 48U, 0xC5CFDAU);
        console_fill_rgb_rect(x + 36U, y + 12U, 24U, 3U, 0x40556BU);
        console_fill_rgb_rect(x + 36U, y + 21U, 24U, 3U, 0x40556BU);
    }
    console_set_rgb_clip(x, y + 50U, DESKTOP_CELL_WIDTH, 22U);
    draw_text(item->name, x + 4U, y + 52U, 12U, 0x000000U);
    draw_text(item->name, x + 3U, y + 51U, 12U, DESKTOP_TEXT);
    console_reset_rgb_clip();
}

static uint32_t caption_button_x(const GuiWindow* window, int kind) {
    uint32_t offset = kind == CAPTURE_CLOSE ? 26U : kind == CAPTURE_MAXIMIZE ? 50U : 74U;
    return window->x + window->width - offset;
}

static void draw_caption_button(const GuiWindow* window, int kind, int pressed) {
    uint32_t x = caption_button_x(window, kind), y = window->y + 3U;
    uint32_t color = kind == CAPTURE_CLOSE ? (pressed ? 0x70383AU : 0x9B4D50U)
        : pressed ? COMPONENT_PRESSED : WINDOW_HEADER;
    console_fill_rgb_round_rect(x, y, CAPTION_BUTTON_WIDTH, CAPTION_BUTTON_HEIGHT, 4U, color);
    if (kind == CAPTURE_CLOSE) {
        draw_text("X", x + 5U, y, 16U, DESKTOP_TEXT);
    } else if (kind == CAPTURE_MINIMIZE) {
        console_fill_rgb_rect(x + 6U, y + 13U, 9U, 1U, DESKTOP_TEXT);
    } else {
        if (window->maximized) {
            console_fill_rgb_rect(x + 9U, y + 5U, 7U, 1U, DESKTOP_TEXT);
            console_fill_rgb_rect(x + 15U, y + 5U, 1U, 7U, DESKTOP_TEXT);
        }
        uint32_t left = x + (window->maximized ? 5U : 6U);
        uint32_t top = y + (window->maximized ? 8U : 6U);
        console_fill_rgb_rect(left, top, 9U, 1U, DESKTOP_TEXT);
        console_fill_rgb_rect(left, top + 7U, 9U, 1U, DESKTOP_TEXT);
        console_fill_rgb_rect(left, top, 1U, 8U, DESKTOP_TEXT);
        console_fill_rgb_rect(left + 8U, top, 1U, 8U, DESKTOP_TEXT);
    }
}

static void draw_window(const GuiWindow* window) {
    uint32_t x = window->x, y = window->y;
    int captured = desktop.capture_pid == window->pid && capture_hit();
    uint32_t client_width = window->width - (WINDOW_WIDTH - CLIENT_WIDTH);
    uint32_t client_height = window->height - (WINDOW_HEIGHT - CLIENT_HEIGHT);
    console_fill_rgb_round_rect(x, y, window->width, window->height, 6U, WINDOW_BORDER);
    console_fill_rgb_round_rect(x + 1U, y + 1U, window->width - 2U, window->height - 2U, 5U, WINDOW_BACKGROUND);
    console_fill_rgb_round_rect_custom(x + 1U, y + 1U, window->width - 2U, 25U, 5U, WINDOW_HEADER, true, true, false, false);
    if (window->width > 90U) {
        console_set_rgb_clip(x + 10U, y + 1U, window->width - 90U, 24U);
        draw_text(window->name, x + 10U, y + 4U, 16U, DESKTOP_TEXT);
        console_reset_rgb_clip();
    }
    draw_caption_button(window, CAPTURE_MINIMIZE, captured && desktop.capture_kind == CAPTURE_MINIMIZE);
    draw_caption_button(window, CAPTURE_MAXIMIZE, captured && desktop.capture_kind == CAPTURE_MAXIMIZE);
    draw_caption_button(window, CAPTURE_CLOSE, captured && desktop.capture_kind == CAPTURE_CLOSE);
    const GuiScene* scene = window->vm != 0 ? &window->vm->ui.scene : &window->scene;
    for (uint32_t i = 0U; i < scene->count; i++) {
        const GuiComponent* component = &scene->components[i];
        uint32_t cx = x + CLIENT_X + component->x, cy = y + CLIENT_Y + component->y;
        uint32_t background = WINDOW_BACKGROUND;
        int pressed = captured && desktop.capture_kind == CAPTURE_COMPONENT
            && desktop.capture_id == component->id;
        uint32_t width, height;
        if (component->x >= client_width || component->y >= client_height) continue;
        width = component->width < client_width - component->x
            ? component->width : client_width - component->x;
        height = component->height < client_height - component->y
            ? component->height : client_height - component->y;
        if (component->type == GUI_COMPONENT_CELLS) {
            console_set_rgb_clip(cx, cy, width, height);
            for (uint32_t row = 0U; row < GUI_CELL_ROWS && row * CELL_HEIGHT < height; row++) {
                for (uint32_t col = 0U; col < GUI_CELL_COLUMNS && col * CELL_WIDTH < width; col++) {
                    const GuiCell* cell = &window->cells.cells[row][col];
                    uint32_t px = cx + col * CELL_WIDTH, py = cy + row * CELL_HEIGHT;
                    uint32_t foreground = cell->foreground, cell_background = cell->background;
                    if (cell->attributes & GUI_CELL_INVERSE) {
                        foreground = cell->background;
                        cell_background = cell->foreground;
                    }
                    console_fill_rgb_rect(px, py, CELL_WIDTH, CELL_HEIGHT, cell_background);
                    if (cell->codepoint > 32U)
                        draw_terminal_glyph(cell->codepoint, px, py, foreground, cell->attributes);
                    if (cell->attributes & GUI_CELL_UNDERLINE)
                        console_fill_rgb_rect(px, py + CELL_HEIGHT - 2U, CELL_WIDTH, 1U, foreground);
                    if (cell->attributes & GUI_CELL_CARET) {
                        uint32_t brightness = ((cell_background >> 16) & 0xFFU) * 299U
                            + ((cell_background >> 8) & 0xFFU) * 587U + (cell_background & 0xFFU) * 114U;
                        console_fill_rgb_rect(px, py + 1U, 2U, CELL_HEIGHT - 2U,
                            brightness >= 160000U ? 0U : 0xFFFFFFU);
                    }
                }
            }
            console_reset_rgb_clip();
            continue;
        }
        if (component->type == GUI_COMPONENT_BITMAP) {
            console_set_rgb_clip(cx, cy, width, height);
            for (uint32_t row = 0U; row < height; row++) {
                for (uint32_t col = 0U; col < width;) {
                    uint32_t color = window->bitmap.pixels[row][col], end = col + 1U;
                    while (end < width && window->bitmap.pixels[row][end] == color) end++;
                    console_fill_rgb_rect(cx + col, cy + row, end - col, 1U, color);
                    col = end;
                }
            }
            console_reset_rgb_clip();
            continue;
        }
        if (component->type == GUI_COMPONENT_TAB || component->type == GUI_COMPONENT_TAB_ACTIVE) {
            console_set_rgb_clip(cx, cy, width, height);
            if (component->type == GUI_COMPONENT_TAB_ACTIVE) {
                console_fill_rgb_rect(cx, cy, component->width, component->height,
                    pressed ? 0x080808U : window->is_ide ? 0x1B1B1BU : 0x101923U);
                console_fill_rgb_rect(cx, cy, component->width, 2U,
                    window->is_ide ? 0xA0A0A0U : 0x61A5E8U);
            } else {
                console_fill_rgb_rect(cx, cy, component->width, component->height,
                    pressed ? COMPONENT_PRESSED : window->is_ide ? 0x363636U : 0x263646U);
                console_fill_rgb_rect(cx + component->width - 1U, cy + 5U, 1U,
                    component->height > 10U ? component->height - 10U : 0U, WINDOW_BORDER);
            }
            draw_text(component->text, cx + 8U, cy + 6U, 14U, DESKTOP_TEXT);
            console_reset_rgb_clip();
            continue;
        }
        if (component->type == GUI_COMPONENT_TOOL) {
            console_set_rgb_clip(cx, cy, width, height);
            if (pressed && component->text[0] != '\0')
                console_fill_rgb_round_rect(cx, cy, component->width, component->height, 4U, COMPONENT_PRESSED);
            draw_text(component->text, cx + 7U, cy + 4U, 16U, DESKTOP_TEXT);
            console_reset_rgb_clip();
            continue;
        }
        if (component->type == GUI_COMPONENT_FILE_HEADER) {
            if (width > 30U) {
                console_set_rgb_clip(cx + 30U, cy, width - 30U < 200U ? width - 30U : 200U, height);
                draw_text(component->text, cx + 30U, cy + 2U, 16U, DESKTOP_TEXT);
            }
            if (width > 242U) {
                console_set_rgb_clip(cx + 242U, cy, width - 242U < 130U ? width - 242U : 130U, height);
                draw_text("Type", cx + 242U, cy + 2U, 16U, DESKTOP_TEXT);
            }
            if (width > 385U) {
                console_set_rgb_clip(cx + 385U, cy, width - 385U, height);
                draw_text("Size", cx + 385U, cy + 2U, 16U, DESKTOP_TEXT);
            }
            console_reset_rgb_clip();
            continue;
        }
        if (component->type == GUI_COMPONENT_FILE_ROW
            || component->type == GUI_COMPONENT_FILE_ROW_SELECTED) {
            char name[13];
            uint32_t length = 0U;
            int has_size;
            const char* type = "File";
            char kind = component->text[0];
            while (kind != '\0' && length < 12U && component->text[1U + length] != '\0') {
                name[length] = component->text[1U + length];
                length++;
            }
            has_size = length == 12U;
            while (length > 0U && name[length - 1U] == ' ') length--;
            name[length] = '\0';
            console_set_rgb_clip(cx, cy, width, height);
            console_fill_rgb_rect(cx, cy, width, height,
                component->type == GUI_COMPONENT_FILE_ROW_SELECTED ? 0x285578U
                    : pressed ? COMPONENT_PRESSED : 0x303030U);
            if (kind == 'D') {
                type = "Folder";
                console_fill_rgb_rect(cx + 7U, cy + 5U, 7U, 3U, 0xE8B34BU);
                console_fill_rgb_rect(cx + 7U, cy + 8U, 16U, 10U, 0xF5C45EU);
            } else {
                uint32_t color = kind == 'A' ? 0x76B7E8U : kind == 'I' ? 0x84C99BU : 0xCBD5DFU;
                const DesktopItem* icon = 0;
                if (kind == 'A') type = "Application";
                else if (kind == 'I') type = "Image";
                if (kind == 'A') {
                    for (uint32_t i = 0U; i < GUI_FILES_PER_PAGE; i++)
                        if (window->file_icons[i].has_icon && strcmp(window->file_icons[i].name, name) == 0) {
                            icon = &window->file_icons[i];
                            break;
                        }
                }
                if (icon != 0) {
                    for (uint32_t row = 0U; row < 16U; row++)
                        for (uint32_t col = 0U; col < 16U; col++)
                            console_fill_rgb_rect(cx + 7U + col, cy + 2U + row, 1U, 1U,
                                icon->icon[row * 16U + col]);
                } else {
                    console_fill_rgb_rect(cx + 9U, cy + 3U, 12U, 15U, color);
                    console_fill_rgb_rect(cx + 11U, cy + 7U, 8U, 2U, 0x40556BU);
                    console_fill_rgb_rect(cx + 11U, cy + 11U, 8U, 2U, 0x40556BU);
                }
            }
            if (width > 30U) {
                console_set_rgb_clip(cx + 30U, cy, width - 30U < 200U ? width - 30U : 200U, height);
                draw_text(name, cx + 30U, cy + 2U, 16U, DESKTOP_TEXT);
            }
            if (width > 242U) {
                console_set_rgb_clip(cx + 242U, cy, width - 242U < 130U ? width - 242U : 130U, height);
                draw_text(type, cx + 242U, cy + 2U, 16U, DESKTOP_TEXT);
            }
            if (width > 385U && has_size) {
                console_set_rgb_clip(cx + 385U, cy, width - 385U, height);
                draw_text(component->text + 13U, cx + 385U, cy + 2U, 16U, DESKTOP_TEXT);
            }
            console_reset_rgb_clip();
            continue;
        }
        if (component->type == GUI_COMPONENT_BUTTON) background = pressed ? COMPONENT_PRESSED : COMPONENT_BUTTON;
        else if (component->type == GUI_COMPONENT_INPUT) background = COMPONENT_INPUT;
        else if (component->type == GUI_COMPONENT_ROW) background = COMPONENT_ROW;
        console_set_rgb_clip(cx, cy, width, height);
        if (component->type != GUI_COMPONENT_LABEL) {
            console_fill_rgb_round_rect(cx, cy, component->width, component->height, 4U, background);
            if (window->vm != 0 && desktop.focus == window->pid && component->id == window->vm->ui.focus)
                console_fill_rgb_rect(cx + 4U, cy + component->height - 3U, component->width - 8U, 2U, 0x61A5E8U);
        }
        console_set_rgb_clip(cx, cy, width, height);
        draw_text(component->text, cx + 4U, cy + 3U, 16U, DESKTOP_TEXT);
        console_reset_rgb_clip();
    }
    if (window->resizable && !window->maximized)
        console_fill_rgb_rect(x + window->width - 10U, y + window->height - 5U, 6U, 2U, WINDOW_BORDER);
}

static int text_cursor_at(uint32_t x, uint32_t y);

static void cursor_origin(uint32_t* x, uint32_t* y, int text) {
    if (text) {
        *x = *x >= 3U ? *x - 3U : 0U;
        *y = *y >= 7U ? *y - 7U : 0U;
    }
}

static void invert_cursor(uint32_t x, uint32_t y, int text) {
    static const uint16_t arrow[] = {
        0x8000U, 0xC000U, 0xE000U, 0xF000U, 0xF800U, 0xFC00U,
        0xFE00U, 0xFF00U, 0xFF80U, 0xFC00U, 0xDC00U, 0x8E00U,
        0x0E00U, 0x0700U, 0x0700U
    };
    static const uint16_t ibeam[] = {
        0x7C00U, 0x1000U, 0x1000U, 0x1000U, 0x1000U, 0x1000U,
        0x1000U, 0x1000U, 0x1000U, 0x1000U, 0x1000U, 0x1000U,
        0x1000U, 0x1000U, 0x7C00U
    };
    const uint16_t* shape = text ? ibeam : arrow;
    cursor_origin(&x, &y, text);
    if (x >= desktop.width || y >= desktop.height) return;
    for (uint32_t row = 0U; row < 15U && row < desktop.height - y; row++) {
        for (uint32_t col = 0U; col < 9U && col < desktop.width - x; col++) {
            if (shape[row] & (0x8000U >> col)) console_invert_pixel(x + col, y + row);
        }
    }
}

static uint32_t taskbar_visible_count(void) {
    uint32_t available = desktop.width > TASKBAR_LAUNCHER_WIDTH
        ? desktop.width - TASKBAR_LAUNCHER_WIDTH : 0U;
    if (desktop.window_count == 0U) return 0U;
    if (available / TASKBAR_MIN_TAB_WIDTH >= desktop.window_count
        || available <= 2U * TASKBAR_SCROLL_WIDTH)
        return desktop.window_count;
    available -= 2U * TASKBAR_SCROLL_WIDTH;
    uint32_t count = available / TASKBAR_MIN_TAB_WIDTH;
    return count == 0U ? 1U : count;
}

static void taskbar_clamp(void) {
    uint32_t count = taskbar_visible_count();
    uint32_t max_first = desktop.window_count - count;
    if (desktop.taskbar_first > max_first) desktop.taskbar_first = max_first;
}

static void taskbar_show(uint32_t pid) {
    uint32_t count = taskbar_visible_count();
    taskbar_clamp();
    for (uint32_t i = 0U; i < desktop.window_count; i++) {
        if (desktop.taskbar_order[i] != pid) continue;
        if (i < desktop.taskbar_first) desktop.taskbar_first = i;
        else if (count != 0U && i - desktop.taskbar_first >= count)
            desktop.taskbar_first = i - count + 1U;
        return;
    }
}

static int taskbar_tab_rect(uint32_t index, uint32_t* x, uint32_t* width) {
    uint32_t available, count;
    if (index >= desktop.window_count || desktop.width <= TASKBAR_LAUNCHER_WIDTH) return 0;
    count = taskbar_visible_count();
    taskbar_clamp();
    if (index < desktop.taskbar_first || index - desktop.taskbar_first >= count) return 0;
    available = desktop.width - TASKBAR_LAUNCHER_WIDTH;
    if (count < desktop.window_count) available -= 2U * TASKBAR_SCROLL_WIDTH;
    *width = available / count;
    if (*width == 0U) return 0;
    *x = TASKBAR_LAUNCHER_WIDTH + (index - desktop.taskbar_first) * *width;
    return 1;
}

static void draw_taskbar_app_icon(const GuiWindow* window, uint32_t x, uint32_t y) {
    if (window->taskbar_icon.has_icon) {
        for (uint32_t row = 0U; row < 16U; row++) {
            for (uint32_t col = 0U; col < 16U; col++) {
                console_fill_rgb_rect(x + col, y + row, 1U, 1U,
                    window->taskbar_icon.icon[row * 16U + col]);
            }
        }
    } else {
        console_fill_rgb_rect(x, y, 16U, 16U, 0x557A9EU);
        char icon_text[2] = {window->name[0], '\0'};
        draw_text(icon_text, x + 3U, y, 11U, DESKTOP_TEXT);
    }
}

static void draw_desktop(void) {
    console_reset_rgb_clip();
    desktop_background_draw(&desktop.background, desktop.width, desktop.height);
    for (uint32_t i = 0U; i < desktop.item_count; i++) draw_icon(i);
    for (uint32_t i = 0U; i < desktop.window_count; i++) {
        GuiWindow* window = find_window(desktop.order[i]);
        if (window != 0 && !window->minimized) draw_window(window);
    }
    if (desktop.height > STATUS_ROW_HEIGHT) {
        uint32_t reserved = desktop.width > 264U && desktop.item_total > desktop.page_size ? 264U : 0U;
        console_set_rgb_clip(0U, desktop.height - 22U,
            desktop.width > reserved ? desktop.width - reserved : 0U, 22U);
        draw_text(desktop.status, 13U, desktop.height - 19U, 14U, 0x000000U);
        draw_text(desktop.status, 12U, desktop.height - 20U, 14U, DESKTOP_TEXT);
        console_reset_rgb_clip();
        if (desktop.width > 264U && desktop.item_total > desktop.page_size) {
            draw_text("[ Prev ]", desktop.width - 260U, desktop.height - 20U, 14U, DESKTOP_TEXT);
            draw_text("[ Next ]", desktop.width - 172U, desktop.height - 20U, 14U, DESKTOP_TEXT);
        }
    }
    console_fill_rgb_rect(0U, 0U, desktop.width, TASKBAR_HEIGHT, 0x303030U);
    console_fill_rgb_round_rect(4U, 3U, 34U, 22U, 4U,
        desktop.capture_kind == CAPTURE_LAUNCHER && capture_hit() ? COMPONENT_PRESSED : COMPONENT_BUTTON);
    draw_text("P", 16U, 4U, 16U, DESKTOP_TEXT);
    if (desktop.window_count != 0U) {
        for (uint32_t i = 0U; i < desktop.window_count; i++) {
            GuiWindow* window = find_window(desktop.taskbar_order[i]);
            uint32_t x, tab_width;
            if (window == 0 || !taskbar_tab_rect(i, &x, &tab_width)) continue;
            console_fill_rgb_rect(x + 2U, 3U, tab_width > 4U ? tab_width - 4U : 1U, 22U,
                desktop.capture_kind == CAPTURE_TASKBAR_APP
                    && desktop.capture_pid == window->pid && capture_hit()
                    ? COMPONENT_PRESSED : desktop.focus == window->pid ? 0x484848U : 0x383838U);
            if (tab_width > 4U) console_set_rgb_clip(x + 2U, 3U, tab_width - 4U, 22U);
            draw_taskbar_app_icon(window, x + 6U, 6U);
            if (tab_width > 30U) {
                draw_text(window->name, x + 25U, 5U, 13U, DESKTOP_TEXT);
            }
            console_reset_rgb_clip();
        }
        if (taskbar_visible_count() < desktop.window_count) {
            uint32_t x = desktop.width - 2U * TASKBAR_SCROLL_WIDTH;
            console_fill_rgb_rect(x, 3U, 2U * TASKBAR_SCROLL_WIDTH, 22U, COMPONENT_BUTTON);
            draw_text("<", x + 7U, 5U, 13U, DESKTOP_TEXT);
            draw_text(">", x + TASKBAR_SCROLL_WIDTH + 7U, 5U, 13U, DESKTOP_TEXT);
        }
    }
    if (desktop.menu_open) {
        const char* labels[3] = {"Back to console", "Restart", "Shut down"};
        console_fill_rgb_rect(0U, TASKBAR_HEIGHT, TASKBAR_MENU_WIDTH,
            TASKBAR_MENU_ITEM_HEIGHT * 3U, 0x383838U);
        for (uint32_t i = 0U; i < 3U; i++) {
            int pressed = desktop.capture_kind == CAPTURE_MENU_CONSOLE + (int)i && capture_hit();
            if (pressed)
                console_fill_rgb_rect(0U, TASKBAR_HEIGHT + i * TASKBAR_MENU_ITEM_HEIGHT,
                    TASKBAR_MENU_WIDTH, TASKBAR_MENU_ITEM_HEIGHT, COMPONENT_PRESSED);
            draw_text(labels[i], 10U, TASKBAR_HEIGHT + i * TASKBAR_MENU_ITEM_HEIGHT + 3U,
                14U, DESKTOP_TEXT);
        }
    }
    desktop.cursor_text = text_cursor_at(desktop.cursor_x, desktop.cursor_y);
    if (desktop.width != 0U && desktop.height != 0U)
        invert_cursor(desktop.cursor_x, desktop.cursor_y, desktop.cursor_text);
    console_present_rect(0U, 0U, desktop.width, desktop.height);
    desktop.dirty = 0;
}

static int in_rect(uint32_t x, uint32_t y, uint32_t left, uint32_t top, uint32_t width, uint32_t height) {
    return x >= left && x - left < width && y >= top && y - top < height;
}

static uint32_t move_coordinate(uint32_t value, int32_t delta, uint32_t limit) {
    if (delta < 0) {
        uint32_t distance = (uint32_t)-delta;
        return distance > value ? 0U : value - distance;
    }
    return (uint32_t)delta >= limit - value ? limit - 1U : value + (uint32_t)delta;
}

static GuiWindow* window_at(uint32_t x, uint32_t y) {
    for (uint32_t i = desktop.window_count; i > 0U; i--) {
        GuiWindow* window = find_window(desktop.order[i - 1U]);
        if (window != 0 && !window->minimized
            && in_rect(x, y, window->x, window->y, window->width, window->height)) return window;
    }
    return 0;
}

static const GuiComponent* component_at_position(const GuiWindow* window, uint32_t x, uint32_t y) {
    if (!in_rect(x, y, window->x + CLIENT_X, window->y + CLIENT_Y,
            window->width - (WINDOW_WIDTH - CLIENT_WIDTH),
            window->height - (WINDOW_HEIGHT - CLIENT_HEIGHT))) return 0;
    const GuiScene* scene = window->vm != 0 ? &window->vm->ui.scene : &window->scene;
    for (uint32_t i = scene->count; i > 0U; i--) {
        const GuiComponent* c = &scene->components[i - 1U];
        if (c->type != GUI_COMPONENT_LABEL && c->type != GUI_COMPONENT_FILE_HEADER
            && in_rect(x, y, window->x + CLIENT_X + c->x,
                window->y + CLIENT_Y + c->y, c->width, c->height)) return c;
    }
    return 0;
}

static uint32_t component_at(const GuiWindow* window, uint32_t x, uint32_t y) {
    const GuiComponent* c = component_at_position(window, x, y);
    return c != 0 ? c->id : 0U;
}

static int caption_hit(const GuiWindow* window, int kind, uint32_t x, uint32_t y) {
    return in_rect(x, y, caption_button_x(window, kind), window->y + 3U,
        CAPTION_BUTTON_WIDTH, CAPTION_BUTTON_HEIGHT);
}

static int title_hit(const GuiWindow* window, uint32_t x, uint32_t y) {
    return window->width > 74U && in_rect(x, y, window->x, window->y, window->width - 74U, 27U);
}

static GuiEvent component_click(const GuiWindow* window, const GuiComponent* component,
    uint32_t x, uint32_t y) {
    int32_t position = 0;
    if (component->type == GUI_COMPONENT_CELLS) {
        uint32_t col = (x - window->x - CLIENT_X - component->x) / CELL_WIDTH;
        uint32_t row = (y - window->y - CLIENT_Y - component->y) / CELL_HEIGHT;
        position = (int32_t)(col | (row << 16));
    }
    return (GuiEvent){GUI_EVENT_CLICK, component->id, position, 0, 0U};
}

static int text_cursor_at(uint32_t x, uint32_t y) {
    if (desktop.dragging || y < TASKBAR_HEIGHT
        || (desktop.height > STATUS_ROW_HEIGHT && y >= desktop.height - STATUS_ROW_HEIGHT)
        || (desktop.menu_open && in_rect(x, y, 0U, TASKBAR_HEIGHT,
            TASKBAR_MENU_WIDTH, TASKBAR_MENU_ITEM_HEIGHT * 3U))) return 0;
    GuiWindow* window = window_at(x, y);
    if (window == 0) return 0;
    const GuiComponent* c = component_at_position(window, x, y);
    if (c == 0) return 0;
    if (c->type == GUI_COMPONENT_INPUT) return 1;
    if (c->type == GUI_COMPONENT_CELLS) {
        uint32_t col = (x - window->x - CLIENT_X - c->x) / CELL_WIDTH;
        uint32_t row = (y - window->y - CLIENT_Y - c->y) / CELL_HEIGHT;
        return col < GUI_CELL_COLUMNS && row < GUI_CELL_ROWS
            && (window->cells.cells[row][col].attributes & GUI_CELL_EDITABLE) != 0U;
    }
    return 0;
}

static void back_to_console(void) {
    uint32_t i = 0U;
    while (i < desktop.window_capacity && (desktop.windows[i] == 0 || !desktop.windows[i]->close_events)) i++;
    if (i == desktop.window_capacity) desktop.console_requested = 1;
    else set_status("Close PrismIDE before switching to the console.");
}

static int capture_hit(void) {
    GuiWindow* window;
    if (desktop.capture_kind == CAPTURE_TASKBAR_PREV || desktop.capture_kind == CAPTURE_TASKBAR_NEXT) {
        if (taskbar_visible_count() >= desktop.window_count) return 0;
        uint32_t x = desktop.width - 2U * TASKBAR_SCROLL_WIDTH;
        if (desktop.capture_kind == CAPTURE_TASKBAR_NEXT) x += TASKBAR_SCROLL_WIDTH;
        return in_rect(desktop.cursor_x, desktop.cursor_y, x, 3U, TASKBAR_SCROLL_WIDTH, 22U);
    }
    if (desktop.capture_kind == CAPTURE_LAUNCHER)
        return in_rect(desktop.cursor_x, desktop.cursor_y, 4U, 3U, 34U, 22U);
    if (desktop.capture_kind >= CAPTURE_MENU_CONSOLE
        && desktop.capture_kind <= CAPTURE_MENU_SHUTDOWN) {
        uint32_t item = (uint32_t)(desktop.capture_kind - CAPTURE_MENU_CONSOLE);
        return desktop.menu_open && in_rect(desktop.cursor_x, desktop.cursor_y, 0U,
            TASKBAR_HEIGHT + item * TASKBAR_MENU_ITEM_HEIGHT,
            TASKBAR_MENU_WIDTH, TASKBAR_MENU_ITEM_HEIGHT);
    }
    if (desktop.capture_kind == CAPTURE_TASKBAR_APP) {
        for (uint32_t i = 0U; i < desktop.window_count; i++) {
            uint32_t x, width;
            if (desktop.taskbar_order[i] == desktop.capture_pid && taskbar_tab_rect(i, &x, &width))
                return in_rect(desktop.cursor_x, desktop.cursor_y, x + 2U, 3U,
                    width > 4U ? width - 4U : 1U, 22U);
        }
        return 0;
    }
    if (desktop.capture_kind != CAPTURE_COMPONENT && desktop.capture_kind != CAPTURE_CLOSE
        && desktop.capture_kind != CAPTURE_MINIMIZE && desktop.capture_kind != CAPTURE_MAXIMIZE) return 0;
    window = find_window(desktop.capture_pid);
    if (window == 0 || window_at(desktop.cursor_x, desktop.cursor_y) != window) return 0;
    if (desktop.capture_kind != CAPTURE_COMPONENT)
        return caption_hit(window, desktop.capture_kind, desktop.cursor_x, desktop.cursor_y);
    return component_at(window, desktop.cursor_x, desktop.cursor_y) == desktop.capture_id;
}

static void mouse_press(void) {
    GuiWindow* window;
    desktop.capture_kind = CAPTURE_NONE;
    window = find_window(desktop.title_click_pid);
    if (window == 0 || desktop.menu_open || window_at(desktop.cursor_x, desktop.cursor_y) != window
        || !title_hit(window, desktop.cursor_x, desktop.cursor_y))
        desktop.title_click_pid = 0U;
    if (desktop.menu_open && in_rect(desktop.cursor_x, desktop.cursor_y, 4U, 3U, 34U, 22U)) {
        desktop.menu_open = 0;
        desktop.dirty = 1;
        return;
    }
    if (desktop.menu_open && in_rect(desktop.cursor_x, desktop.cursor_y, 0U,
            TASKBAR_HEIGHT, TASKBAR_MENU_WIDTH, TASKBAR_MENU_ITEM_HEIGHT * 3U)) {
        uint32_t item = (desktop.cursor_y - TASKBAR_HEIGHT) / TASKBAR_MENU_ITEM_HEIGHT;
        desktop.capture_kind = CAPTURE_MENU_CONSOLE + (int)item;
        return;
    }
    if (desktop.menu_open) {
        desktop.menu_open = 0;
        desktop.dirty = 1;
    }
    if (desktop.cursor_y < TASKBAR_HEIGHT) {
        if (in_rect(desktop.cursor_x, desktop.cursor_y, 4U, 3U, 34U, 22U)) {
            desktop.capture_kind = CAPTURE_LAUNCHER;
            return;
        }
        if (taskbar_visible_count() < desktop.window_count
            && desktop.cursor_x >= desktop.width - 2U * TASKBAR_SCROLL_WIDTH
            && desktop.cursor_y >= 3U && desktop.cursor_y < 25U) {
            desktop.capture_kind = desktop.cursor_x < desktop.width - TASKBAR_SCROLL_WIDTH
                ? CAPTURE_TASKBAR_PREV : CAPTURE_TASKBAR_NEXT;
            return;
        }
        for (uint32_t i = 0U; i < desktop.window_count; i++) {
            uint32_t x, width;
            if (taskbar_tab_rect(i, &x, &width) && in_rect(desktop.cursor_x,
                    desktop.cursor_y, x + 2U, 3U, width > 4U ? width - 4U : 1U, 22U)) {
                desktop.capture_pid = desktop.taskbar_order[i];
                desktop.capture_kind = CAPTURE_TASKBAR_APP;
                return;
            }
        }
        return;
    }
    if (desktop.width > 264U && desktop.height > STATUS_ROW_HEIGHT
        && desktop.item_total > desktop.page_size
        && in_rect(desktop.cursor_x, desktop.cursor_y, desktop.width - 260U,
            desktop.height - STATUS_ROW_HEIGHT, STATUS_BUTTON_WIDTH, STATUS_ROW_HEIGHT)) {
        desktop.capture_kind = CAPTURE_PREV;
        return;
    }
    if (desktop.width > 264U && desktop.height > STATUS_ROW_HEIGHT
        && desktop.item_total > desktop.page_size
        && in_rect(desktop.cursor_x, desktop.cursor_y, desktop.width - 172U,
            desktop.height - STATUS_ROW_HEIGHT, STATUS_BUTTON_WIDTH, STATUS_ROW_HEIGHT)) {
        desktop.capture_kind = CAPTURE_NEXT;
        return;
    }
    window = window_at(desktop.cursor_x, desktop.cursor_y);
    if (window != 0) {
        focus_window(window->pid);
        desktop.capture_pid = window->pid;
        if (caption_hit(window, CAPTURE_CLOSE, desktop.cursor_x, desktop.cursor_y)) {
            desktop.capture_kind = CAPTURE_CLOSE;
        } else if (caption_hit(window, CAPTURE_MAXIMIZE, desktop.cursor_x, desktop.cursor_y)) {
            desktop.capture_kind = CAPTURE_MAXIMIZE;
        } else if (caption_hit(window, CAPTURE_MINIMIZE, desktop.cursor_x, desktop.cursor_y)) {
            desktop.capture_kind = CAPTURE_MINIMIZE;
        } else if (window->resizable && !window->maximized && in_rect(desktop.cursor_x, desktop.cursor_y,
                window->x + window->width - 16U, window->y + window->height - 16U, 16U, 16U)) {
            desktop.capture_kind = CAPTURE_RESIZE;
            desktop.dragging = 1;
            desktop.drag_x = (int32_t)(window->x + window->width - desktop.cursor_x);
            desktop.drag_y = (int32_t)(window->y + window->height - desktop.cursor_y);
        } else if (title_hit(window, desktop.cursor_x, desktop.cursor_y)) {
            desktop.capture_kind = CAPTURE_DRAG;
            desktop.dragging = 1;
            desktop.drag_x = (int32_t)(desktop.cursor_x - window->x);
            desktop.drag_y = (int32_t)(desktop.cursor_y - window->y);
            desktop.drag_start_x = desktop.cursor_x;
            desktop.drag_start_y = desktop.cursor_y;
            desktop.drag_moved = 0;
        } else {
            desktop.capture_id = component_at(window, desktop.cursor_x, desktop.cursor_y);
            if (desktop.capture_id != 0U) desktop.capture_kind = CAPTURE_COMPONENT;
        }
        return;
    }
    if (desktop.focus != 0U) {
        desktop.focus = 0U;
        desktop.dirty = 1;
    }
    for (uint32_t i = 0U; i < desktop.item_count; i++) {
        if (in_rect(desktop.cursor_x, desktop.cursor_y,
                (i % desktop.columns) * DESKTOP_CELL_WIDTH,
                TASKBAR_HEIGHT + 4U + (i / desktop.columns) * DESKTOP_CELL_HEIGHT,
                DESKTOP_CELL_WIDTH, 75U)) {
            desktop.capture_kind = CAPTURE_ICON;
            desktop.capture_app = i;
            break;
        }
    }
}

static int release_taskbar(void) {
    if (desktop.capture_kind == CAPTURE_LAUNCHER) {
        if (capture_hit()) {
            desktop.menu_open = !desktop.menu_open;
            desktop.dirty = 1;
        }
    } else if (desktop.capture_kind == CAPTURE_TASKBAR_APP) {
        GuiWindow* window = find_window(desktop.capture_pid);
        if (capture_hit() && window != 0) {
            if (!window->minimized && desktop.focus == window->pid) minimize_window(window);
            else focus_window(window->pid);
        }
    } else if (desktop.capture_kind == CAPTURE_TASKBAR_PREV
        || desktop.capture_kind == CAPTURE_TASKBAR_NEXT) {
        if (capture_hit()) {
            taskbar_clamp();
            if (desktop.capture_kind == CAPTURE_TASKBAR_PREV && desktop.taskbar_first > 0U)
                desktop.taskbar_first--;
            else if (desktop.capture_kind == CAPTURE_TASKBAR_NEXT
                && desktop.taskbar_first + taskbar_visible_count() < desktop.window_count)
                desktop.taskbar_first++;
            desktop.dirty = 1;
        }
    } else if (desktop.capture_kind == CAPTURE_MENU_CONSOLE) {
        if (capture_hit()) {
            back_to_console();
            desktop.menu_open = 0;
            desktop.dirty = 1;
        }
    } else if (desktop.capture_kind == CAPTURE_MENU_RESTART) {
        if (capture_hit()) reboot_system();
    } else if (desktop.capture_kind == CAPTURE_MENU_SHUTDOWN) {
        if (capture_hit()) shutdown_system();
    } else {
        return 0;
    }
    desktop.capture_kind = CAPTURE_NONE;
    desktop.dragging = 0;
    return 1;
}

static int release_window_button(void) {
    if (desktop.capture_kind != CAPTURE_MINIMIZE && desktop.capture_kind != CAPTURE_MAXIMIZE) return 0;
    GuiWindow* window = find_window(desktop.capture_pid);
    if (window != 0 && capture_hit()) {
        if (desktop.capture_kind == CAPTURE_MINIMIZE) minimize_window(window);
        else toggle_maximize(window);
    }
    desktop.capture_kind = CAPTURE_NONE;
    desktop.dragging = 0;
    return 1;
}

static uint32_t distance(uint32_t a, uint32_t b) { return a > b ? a - b : b - a; }

static void release_title_drag(GuiWindow* window) {
    if (window == 0 || desktop.drag_moved || window_at(desktop.cursor_x, desktop.cursor_y) != window
        || !title_hit(window, desktop.cursor_x, desktop.cursor_y)) {
        desktop.title_click_pid = 0U;
        return;
    }
    uint32_t now = system_uptime_ms();
    if (desktop.title_click_pid == window->pid && (uint32_t)(now - desktop.title_click_time) <= TITLE_CLICK_MS
        && distance(desktop.cursor_x, desktop.title_click_x) <= 4U
        && distance(desktop.cursor_y, desktop.title_click_y) <= 4U) {
        desktop.title_click_pid = 0U;
        toggle_maximize(window);
    } else {
        desktop.title_click_pid = window->pid;
        desktop.title_click_time = now;
        desktop.title_click_x = desktop.cursor_x;
        desktop.title_click_y = desktop.cursor_y;
    }
}

static void mouse_release(void) {
    GuiWindow* window = find_window(desktop.capture_pid);
    if (release_taskbar()) return;
    if (release_window_button()) return;
    if (desktop.capture_kind == CAPTURE_ICON && window_at(desktop.cursor_x, desktop.cursor_y) == 0
        && desktop.capture_app < desktop.item_count
        && in_rect(desktop.cursor_x, desktop.cursor_y,
            (desktop.capture_app % desktop.columns) * DESKTOP_CELL_WIDTH,
            TASKBAR_HEIGHT + 4U + (desktop.capture_app / desktop.columns) * DESKTOP_CELL_HEIGHT,
            DESKTOP_CELL_WIDTH, 75U)) {
        DesktopItem* item = &desktop.items[desktop.capture_app];
        char path[23] = "/DESKTOP/";
        copy_text(path + 9U, item->name, sizeof(path) - 9U);
        if (item->directory) set_status("Open folders using File Manager.");
        else if (is_bmp_name(item->name)) {
            if (open_bitmap(path) != 0) set_status("Could not open bitmap viewer.");
        } else if (!is_app_name(item->name)) set_status("Open files using File Manager.");
        else if (open_app_path(path, 0) != 0) set_status("Could not open GUI application.");
    } else if (desktop.capture_kind == CAPTURE_PREV && desktop.item_offset > 0U
        && in_rect(desktop.cursor_x, desktop.cursor_y, desktop.width - 260U, desktop.height - 22U, 80U, 22U)) {
        desktop.item_offset = desktop.item_offset > desktop.page_size ? desktop.item_offset - desktop.page_size : 0U;
        (void)reload_desktop();
    } else if (desktop.capture_kind == CAPTURE_NEXT
        && desktop.item_offset + desktop.item_count < desktop.item_total
        && in_rect(desktop.cursor_x, desktop.cursor_y, desktop.width - 172U, desktop.height - 22U, 80U, 22U)) {
        desktop.item_offset += desktop.page_size;
        (void)reload_desktop();
    } else if (desktop.capture_kind == CAPTURE_CLOSE && window != 0
        && window_at(desktop.cursor_x, desktop.cursor_y) == window
        && in_rect(desktop.cursor_x, desktop.cursor_y, window->x + window->width - 26U, window->y + 3U, 21U, 20U)) {
        if (request_close(window) < 0) set_status("Could not close task.");
    } else if (desktop.capture_kind == CAPTURE_DRAG) {
        release_title_drag(window);
    } else if (desktop.capture_kind == CAPTURE_COMPONENT && window != 0
        && window_at(desktop.cursor_x, desktop.cursor_y) == window
        && component_at(window, desktop.cursor_x, desktop.cursor_y) == desktop.capture_id) {
        const GuiComponent* component = component_at_position(window, desktop.cursor_x, desktop.cursor_y);
        if (component != 0)
            (void)send_event(window, component_click(window, component, desktop.cursor_x, desktop.cursor_y));
    }
    desktop.capture_kind = CAPTURE_NONE;
    desktop.dragging = 0;
}

static void drag_window(GuiWindow* window) {
    if (window->maximized) {
        if (distance(desktop.cursor_x, desktop.drag_start_x) < 4U
            && distance(desktop.cursor_y, desktop.drag_start_y) < 4U) return;
        toggle_maximize(window);
        if ((uint32_t)desktop.drag_x >= window->width) desktop.drag_x = (int32_t)(window->width / 2U);
        desktop.drag_moved = 1;
    }
    int32_t x = (int32_t)desktop.cursor_x - desktop.drag_x;
    int32_t y = (int32_t)desktop.cursor_y - desktop.drag_y;
    uint32_t usable_height = window->resizable && desktop.height > STATUS_ROW_HEIGHT
        ? desktop.height - STATUS_ROW_HEIGHT : desktop.height;
    uint32_t max_x = desktop.width > window->width ? desktop.width - window->width : 0U;
    uint32_t max_y = usable_height > window->height ? usable_height - window->height : 0U;
    uint32_t new_x = x < 0 ? 0U : (uint32_t)x > max_x ? max_x : (uint32_t)x;
    uint32_t min_y = max_y >= TASKBAR_HEIGHT ? TASKBAR_HEIGHT : 0U;
    uint32_t new_y = y < (int32_t)min_y ? min_y
        : (uint32_t)y > max_y ? max_y : (uint32_t)y;
    if (window->x != new_x || window->y != new_y) {
        window->x = new_x;
        window->y = new_y;
        desktop.drag_moved = 1;
        desktop.dirty = 1;
    }
}

static void move_mouse_cursor(const MouseEvent* event) {
    if (event->absolute) {
        desktop.cursor_x = (uint32_t)(((uint64_t)(uint32_t)event->dx * desktop.width) >> 16);
        desktop.cursor_y = (uint32_t)(((uint64_t)(uint32_t)event->dy * desktop.height) >> 16);
    } else {
        desktop.cursor_x = move_coordinate(desktop.cursor_x, event->dx, desktop.width);
        desktop.cursor_y = move_coordinate(desktop.cursor_y, event->dy, desktop.height);
    }
}

static void mouse_event(const MouseEvent* event, int result) {
    int down = (event->buttons & MOUSE_BUTTON_LEFT) != 0U;
    int was_down = (desktop.buttons & MOUSE_BUTTON_LEFT) != 0U;
    int was_captured = capture_hit();
    if (result < 0) {
        WARNING_LOG("desktop mouse event queue overflow");
        desktop.capture_kind = CAPTURE_NONE;
        desktop.dragging = 0;
        if (event->absolute) move_mouse_cursor(event);
        set_status("Mouse input overflow; action cancelled.");
    } else {
        move_mouse_cursor(event);
        if (desktop.dragging && down) {
            GuiWindow* window = find_window(desktop.capture_pid);
            if (window != 0 && desktop.capture_kind == CAPTURE_DRAG) {
                drag_window(window);
            } else if (window != 0 && desktop.capture_kind == CAPTURE_RESIZE) {
                int32_t w = (int32_t)desktop.cursor_x + desktop.drag_x - (int32_t)window->x;
                int32_t h = (int32_t)desktop.cursor_y + desktop.drag_y - (int32_t)window->y;
                uint32_t usable_height = desktop.height > STATUS_ROW_HEIGHT
                    ? desktop.height - STATUS_ROW_HEIGHT : desktop.height;
                uint32_t max_w = desktop.width - window->x, max_h = usable_height - window->y;
                uint32_t width = w < (int32_t)WINDOW_WIDTH ? WINDOW_WIDTH : (uint32_t)w;
                uint32_t height = h < 200 ? 200U : (uint32_t)h;
                if (width > max_w) width = max_w;
                if (height > max_h) height = max_h;
                set_window_geometry(window, window->x, window->y, width, height);
            }
        }
        if (down && !was_down) mouse_press();
        if (!down && was_down) mouse_release();
    }
    desktop.buttons = event->buttons;
    if (was_captured != capture_hit()) desktop.dirty = 1;
}

static void fit_display_window(GuiWindow* window) {
    uint32_t old_width = window->width, old_height = window->height;
    if (window->maximized) {
        maximize_window(window);
    } else {
        uint32_t usable_height = window->resizable && desktop.height > STATUS_ROW_HEIGHT
            ? desktop.height - STATUS_ROW_HEIGHT : desktop.height;
        uint32_t width = window->width > desktop.width ? desktop.width : window->width;
        uint32_t height = window->height > usable_height ? usable_height : window->height;
        uint32_t max_x = desktop.width > width ? desktop.width - width : 0U;
        uint32_t max_y = usable_height > height ? usable_height - height : 0U;
        uint32_t x = window->x > max_x ? max_x : window->x;
        uint32_t y = window->y > max_y ? max_y : window->y;
        if (y < TASKBAR_HEIGHT && max_y >= TASKBAR_HEIGHT) y = TASKBAR_HEIGHT;
        set_window_geometry(window, x, y, width, height);
    }
    if (window->resizable && window->vm == 0
        && old_width == window->width && old_height == window->height)
        (void)send_event(window, (GuiEvent){GUI_EVENT_RESIZE, 0U, 0, 0, 0U});
}

static void apply_display_request(void) {
    GuiWindow* requester;
    if (desktop.pending_pid == 0U) return;
    requester = find_window(desktop.pending_pid);
    if ((desktop.pending_width == desktop.width && desktop.pending_height == desktop.height)
        || bochs_display_set_mode(desktop.pending_width, desktop.pending_height) == 0) {
        desktop.width = desktop.pending_width;
        desktop.height = desktop.pending_height;
        int background_failed = desktop_background_resize(&desktop.background, desktop.width, desktop.height) != 0;
        desktop.item_offset = 0U;
        (void)reload_desktop();
        if (desktop.cursor_x >= desktop.width) desktop.cursor_x = desktop.width - 1U;
        if (desktop.cursor_y >= desktop.height) desktop.cursor_y = desktop.height - 1U;
        for (uint32_t i = 0U; i < desktop.window_capacity; i++) {
            GuiWindow* window = desktop.windows[i];
            if (window == 0 || window->pid == 0U) continue;
            fit_display_window(window);
        }
        desktop.capture_kind = CAPTURE_NONE;
        desktop.dragging = 0;
        console_set_cursor_visible(0);
        set_status(background_failed ? "Resolution changed; wallpaper reload failed." : "Resolution changed.");
        if (requester != 0) (void)send_event(requester, (GuiEvent){GUI_EVENT_REFRESH, 0U, 0, 0, 0U});
    } else {
        set_status("Resolution change failed; previous mode restored.");
        if (requester != 0) (void)send_event(requester, (GuiEvent){GUI_EVENT_REFRESH, 0U, -1, 0, 0U});
    }
    desktop.pending_pid = 0U;
}

int gui_desktop_run(void) {
    const uint8_t* font_start = _binary_assets_fonts_Roboto_Regular_ttf_start;
    const uint8_t* font_end = _binary_assets_fonts_Roboto_Regular_ttf_end;
    uint32_t last_tick = system_uptime_ms();
    int running = 1;
    int cleanup_failed = 0;
    memset(&desktop, 0, sizeof(desktop));
    desktop.width = console_get_framebuffer_width();
    desktop.height = console_get_framebuffer_height();
    desktop_background_init(&desktop.background);
    desktop.display_available = (uint32_t)bochs_display_available();
    if (desktop.width == 0U || desktop.height == 0U
        || ttf_font_init(&desktop.font, font_start, (uint32_t)(font_end - font_start)) != 0) {
        ERROR_LOG("desktop requires a framebuffer and TrueType font");
        return -1;
    }
    desktop.cursor_x = desktop.width / 2U;
    desktop.cursor_y = desktop.height / 2U;
    desktop.buttons = mouse_reset_events();
    copy_text(desktop.status, "Files in /DESKTOP.", sizeof(desktop.status));
    (void)reload_desktop();
    console_set_color(COLOR_BLACK, COLOR_BLACK);
    console_clear();
    console_set_cursor_visible(0);
    if (console_begin_buffering() != 0) {
        ERROR_LOG("desktop could not allocate a framebuffer back buffer");
        console_set_color(COLOR_WHITE, COLOR_BLACK);
        console_clear();
        console_set_cursor_visible(1);
        desktop_background_destroy(&desktop.background);
        return -1;
    }
    if (desktop_background_load(&desktop.background, desktop.width, desktop.height) < 0)
        set_status("Could not load saved desktop background.");
    process_set_service_handler(desktop_service);
    draw_desktop();
    DEBUG_LOG("desktop ready");
    while (running) {
        KeyEvent key;
        MouseEvent mouse;
        int mouse_result, had_mouse = 0;
        uint32_t old_x = desktop.cursor_x, old_y = desktop.cursor_y;
        int old_text = desktop.cursor_text;
        network_poll();
        app_manager_driver_tick();
        key = keyboard_poll_event();
        if (key.type != KEY_EVENT_NONE && desktop.focus != 0U) {
            GuiWindow* window = find_window(desktop.focus);
            if (window != 0 && window->pid == ide_gui_pid && key.type == KEY_EVENT_CHARACTER
                && key.character == 27 && (key.modifiers & KEY_MOD_CTRL)) {
                if (close_window(window->pid) != 0) set_status("Could not stop GUI preview.");
            } else if (window != 0) {
                (void)send_event(window, (GuiEvent){GUI_EVENT_KEY, 0U, key.type, key.character, key.modifiers});
            }
        }
        for (uint32_t i = 0U; running && i < 128U; i++) {
            mouse_result = mouse_poll_event(&mouse);
            if (mouse_result == 0) break;
            had_mouse = 1;
            mouse_event(&mouse, mouse_result);
            if (desktop.console_requested) running = 0;
        }
        if (running && system_uptime_ms() != last_tick) {
            last_tick = system_uptime_ms();
            (void)process_schedule();
            tick_ide_run();
            tick_gui_windows();
            apply_display_request();
            for (uint32_t i = 0U; i < desktop.window_capacity; i++) {
                GuiWindow* window = desktop.windows[i];
                ProcessInfo info;
                if (window != 0 && window->pid != 0U && window->vm == 0 && (window->closing
                    || (process_get_info(window->pid, &info) == 0 && info.state == PROCESS_EXITED))) {
                    if (!window->closing) set_status("Application exited.");
                    if (close_window(window->pid) != 0) ERROR_LOG("desktop could not release an application");
                }
            }
        }
        if (running && desktop.dirty) draw_desktop();
        else if (running && had_mouse && (old_x != desktop.cursor_x || old_y != desktop.cursor_y)) {
            uint32_t x = old_x, y = old_y;
            invert_cursor(old_x, old_y, old_text);
            desktop.cursor_text = text_cursor_at(desktop.cursor_x, desktop.cursor_y);
            invert_cursor(desktop.cursor_x, desktop.cursor_y, desktop.cursor_text);
            cursor_origin(&x, &y, old_text);
            console_present_rect(x, y, 9U, 15U);
            x = desktop.cursor_x;
            y = desktop.cursor_y;
            cursor_origin(&x, &y, desktop.cursor_text);
            console_present_rect(x, y, 9U, 15U);
        }
        if (running) complete_ide_build();
        if (running && key.type == KEY_EVENT_NONE && !had_mouse) __asm__ volatile("hlt");
    }
    while (desktop.window_count > 0U) {
        if (close_window(desktop.order[desktop.window_count - 1U]) != 0) {
            ERROR_LOG("desktop failed to stop an application");
            cleanup_failed = 1;
            break;
        }
    }
    if (!cleanup_failed && desktop.windows != 0) {
        pmm_free_pages(desktop.windows, window_index_pages(desktop.window_capacity));
        desktop.windows = 0;
        desktop.order = 0;
        desktop.taskbar_order = 0;
        desktop.window_capacity = 0U;
    }
    process_set_service_handler(0);
    desktop_background_destroy(&desktop.background);
    console_reset_rgb_clip();
    console_end_buffering();
    console_set_color(COLOR_WHITE, COLOR_BLACK);
    console_clear();
    console_set_cursor_visible(1);
    return cleanup_failed ? -1 : 0;
}
