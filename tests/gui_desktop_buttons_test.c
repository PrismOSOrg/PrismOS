#include <assert.h>
#include <stdio.h>
#include "apps/gui_desktop.c"
#include "host_pmm_stub.h"

static uint32_t sample_x, sample_y, sample_color;
static uint8_t cursor_pixels[800U * 600U];
static uint32_t cursor_pixel_count;
static uint8_t icon_package[16384];
static uint32_t icon_package_size;
static char last_icon_path[GUI_PATH_MAX];
static uint32_t test_time;
static uint32_t discarded_gui_pid;

static void reset_desktop(void) {
    for (uint32_t i = 0U; i < desktop.window_capacity; i++) {
        if (desktop.windows[i] != 0) {
            if (desktop.windows[i]->vm != 0)
                pmm_free_pages(desktop.windows[i]->vm,
                    (sizeof(GuiVmWindow) + GUI_PAGE_SIZE - 1U) / GUI_PAGE_SIZE);
            release_window_slot(i);
        }
    }
    if (desktop.windows != 0)
        pmm_free_pages(desktop.windows, window_index_pages(desktop.window_capacity));
    memset(&desktop, 0, sizeof(desktop));
    for (uint32_t i = 0U; i < 4U; i++) assert(allocate_window_slot() == i);
}

uint32_t system_uptime_ms(void) { return test_time; }
int process_kill(uint32_t pid) { (void)pid; return 0; }
void bytecode_vm_gui_discard(uint32_t slot) { discarded_gui_pid = slot; }
int bytecode_vm_gui_valid_image(const uint8_t* image, uint32_t size) {
    return image != 0 && size != 0U;
}
void bytecode_vm_preview_discard(void) {}

int vfs_read_file_segment(const char* path, uint32_t offset, char* out,
    uint32_t capacity, uint32_t* out_size, uint32_t* out_total_size) {
    copy_text(last_icon_path, path, sizeof(last_icon_path));
    if (offset > icon_package_size) return -1;
    *out_size = icon_package_size - offset < capacity ? icon_package_size - offset : capacity;
    *out_total_size = icon_package_size;
    for (uint32_t i = 0U; i < *out_size; i++) out[i] = (char)icon_package[offset + i];
    return 0;
}

static void put32(uint8_t* out, uint32_t value) {
    for (uint32_t i = 0U; i < 4U; i++) out[i] = (uint8_t)(value >> (i * 8U));
}

static void test_ide_icon(void) {
    FILE* file = fopen("assets/images/prismide.bmp", "rb");
    DesktopItem item = {.name = "PRISMIDE.APP"};
    uint32_t icon_offset = PRISM_APP_HEADER_SIZE + 4U;
    assert(file != 0);
    icon_package_size = icon_offset
        + (uint32_t)fread(icon_package + icon_offset, 1U, sizeof(icon_package) - icon_offset, file);
    assert(!ferror(file) && feof(file));
    fclose(file);
    put32(icon_package, PRISM_APP_MAGIC);
    icon_package[4] = PRISM_APP_FORMAT_VERSION;
    icon_package[6] = PRISM_APP_FLAG_GUI;
    put32(icon_package + 12U, 4U);
    put32(icon_package + 16U, icon_offset);
    read_item_icon(&item, "/DESKTOP/PRISMIDE.APP");
    assert(item.has_icon);
    uint32_t i = 1U;
    while (i < 16U * 16U && item.icon[i] == item.icon[0]) i++;
    assert(i < 16U * 16U);

    GuiDirectory directory = {.path = "/DATA", .count = 2U,
        .entries = {{.name = "PRISMIDE.APP"}, {.name = "SUB", .directory = 1}}};
    GuiWindow* window = desktop.windows[0];
    copy_text(window->id, "filemngr", sizeof(window->id));
    load_file_icons(window, &directory, 0U);
    assert(window->file_icons[0].has_icon && !window->file_icons[1].has_icon);
    assert(strcmp(last_icon_path, "/DATA/PRISMIDE.APP") == 0);
    copy_text(directory.path, "/", sizeof(directory.path));
    load_file_icons(window, &directory, 0U);
    assert(strcmp(last_icon_path, "/PRISMIDE.APP") == 0);
    directory.count = 0U;
    load_file_icons(window, &directory, 0U);
    assert(!window->file_icons[0].has_icon);
    copy_text(window->id, "other", sizeof(window->id));
    directory.count = 1U;
    load_file_icons(window, &directory, 0U);
    assert(!window->file_icons[0].has_icon);
    load_file_icons(window, &directory, GUI_DIRECTORY_LOAD_ICONS);
    assert(window->file_icons[0].has_icon);

    item.has_icon = 0U;
    icon_package[icon_offset] = 0x89U;
    icon_package[icon_offset + 1U] = 'P';
    read_item_icon(&item, "/DESKTOP/PRISMIDE.APP");
    assert(!item.has_icon);

    file = fopen("assets/images/bmpview.bmp", "rb");
    assert(file != 0);
    icon_offset = 8192U;
    icon_package_size = icon_offset
        + (uint32_t)fread(icon_package + icon_offset, 1U, sizeof(icon_package) - icon_offset, file);
    assert(!ferror(file) && feof(file));
    fclose(file);
    put32(icon_package + 12U, icon_offset - PRISM_APP_HEADER_SIZE);
    put32(icon_package + 16U, icon_offset);
    read_item_icon(&item, "/DESKTOP/BMPVIEW.APP");
    assert(item.has_icon);
    desktop.windows[0]->taskbar_icon = item;
}

void console_fill_rgb_rect(uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t color) {
    if (in_rect(sample_x, sample_y, x, y, width, height)) sample_color = color;
}

void desktop_background_draw(const DesktopBackground* background, uint32_t width, uint32_t height) {
    console_fill_rgb_rect(0U, 0U, width, height, background->setting.color);
}

void console_fill_rgb_round_rect(uint32_t x, uint32_t y, uint32_t width, uint32_t height,
    uint32_t radius, uint32_t color) {
    (void)radius;
    console_fill_rgb_rect(x, y, width, height, color);
}

void console_fill_rgb_round_rect_custom(uint32_t x, uint32_t y, uint32_t width, uint32_t height,
    uint32_t radius, uint32_t color, bool tl, bool tr, bool bl, bool br) {
    (void)tl; (void)tr; (void)bl; (void)br;
    console_fill_rgb_round_rect(x, y, width, height, radius, color);
}

void console_set_rgb_clip(uint32_t x, uint32_t y, uint32_t width, uint32_t height) {
    (void)x; (void)y; (void)width; (void)height;
}
void console_reset_rgb_clip(void) {}
void console_invert_pixel(uint32_t x, uint32_t y) {
    assert(x < desktop.width && y < desktop.height && x < 800U && y < 600U);
    uint8_t* pixel = &cursor_pixels[y * 800U + x];
    *pixel ^= 1U;
    if (*pixel) cursor_pixel_count++;
    else cursor_pixel_count--;
}
void console_present_rect(uint32_t x, uint32_t y, uint32_t width, uint32_t height) {
    (void)x; (void)y; (void)width; (void)height;
}
uint32_t psf_font_get_height(void) { return 0U; }
const uint8_t* psf_font_get_glyph(uint32_t codepoint) { (void)codepoint; return 0; }
int ttf_font_draw_text(const TtfFont* font, const char* text, int x, int y, uint32_t size, uint32_t color) {
    (void)font; (void)text; (void)x; (void)y; (void)size; (void)color;
    return 0;
}
void log_write(const char* level, const char* file, int line, const char* message) {
    (void)level; (void)file; (void)line; (void)message;
}

static uint32_t color_at(GuiWindow* window, uint32_t x, uint32_t y) {
    sample_x = x;
    sample_y = y;
    sample_color = 0U;
    draw_window(window);
    return sample_color;
}

static void press_caption(GuiWindow* window, int kind) {
    desktop.cursor_x = caption_button_x(window, kind) + 10U;
    desktop.cursor_y = window->y + 10U;
    mouse_press();
    assert(desktop.capture_kind == kind && capture_hit());
}

static void press_taskbar(uint32_t index) {
    uint32_t x, width;
    assert(taskbar_tab_rect(index, &x, &width));
    desktop.cursor_x = x + 5U;
    desktop.cursor_y = 10U;
    mouse_press();
    assert(desktop.capture_kind == CAPTURE_TASKBAR_APP && release_taskbar());
}

static void test_window_management(void) {
    reset_desktop();
    GuiVmWindow* vm = pmm_alloc_pages_below((sizeof(*vm) + GUI_PAGE_SIZE - 1U) / GUI_PAGE_SIZE,
        PAGING_KERNEL_IDENTITY_LIMIT);
    assert(vm != 0);
    memset(vm, 0, sizeof(*vm));
    desktop.width = 800U;
    desktop.height = 600U;
    desktop.window_count = 2U;
    desktop.order[0] = desktop.taskbar_order[0] = 1U;
    desktop.order[1] = desktop.taskbar_order[1] = 2U;
    desktop.focus = 2U;
    GuiWindow* first = desktop.windows[0];
    GuiWindow* second = desktop.windows[1];
    first->pid = 1U;
    first->x = 40U; first->y = 60U;
    first->width = WINDOW_WIDTH; first->height = WINDOW_HEIGHT;
    second->pid = 2U;
    second->x = 80U; second->y = 80U;
    second->width = WINDOW_WIDTH; second->height = WINDOW_HEIGHT;

    press_caption(second, CAPTURE_MINIMIZE);
    desktop.cursor_x -= 50U;
    assert(!capture_hit() && release_window_button() && !second->minimized);
    press_caption(second, CAPTURE_MINIMIZE);
    assert(release_window_button() && second->minimized && desktop.focus == first->pid);
    assert(window_at(200U, 120U) == first);
    press_taskbar(0U);
    assert(first->minimized && desktop.focus == 0U && window_at(200U, 120U) == 0);
    press_taskbar(1U);
    assert(!second->minimized && desktop.focus == second->pid);
    press_taskbar(1U);
    assert(second->minimized && desktop.focus == 0U);
    press_taskbar(0U);
    assert(!first->minimized && desktop.focus == first->pid);
    assert(desktop.taskbar_order[0] == 1U && desktop.taskbar_order[1] == 2U);

    press_caption(first, CAPTURE_MAXIMIZE);
    desktop.cursor_x -= 40U;
    assert(release_window_button() && !first->maximized);
    press_caption(first, CAPTURE_MAXIMIZE);
    assert(release_window_button() && first->maximized);
    assert(first->x == 0U && first->y == TASKBAR_HEIGHT && first->width == 800U
        && first->height == 600U - TASKBAR_HEIGHT - STATUS_ROW_HEIGHT);
    assert(first->head != first->tail && first->events[first->tail].type == GUI_EVENT_RESIZE);
    desktop.width = 1024U; desktop.height = 768U;
    fit_display_window(first);
    assert(first->maximized && first->width == 1024U && first->height == 718U);
    desktop.width = 550U; desktop.height = 450U;
    fit_display_window(first);
    assert(first->width == 550U && first->height == 400U);
    assert((first->head + GUI_EVENT_QUEUE - first->tail) % GUI_EVENT_QUEUE == 1U);
    toggle_maximize(first);
    assert(!first->maximized && first->x == 14U && first->y == 34U
        && first->width == WINDOW_WIDTH && first->height == WINDOW_HEIGHT);

    desktop.width = 800U; desktop.height = 600U;
    desktop.cursor_x = first->x + 30U; desktop.cursor_y = first->y + 10U;
    test_time = 100U;
    mouse_press();
    assert(desktop.capture_kind == CAPTURE_DRAG);
    release_title_drag(first);
    test_time = 300U;
    mouse_press();
    release_title_drag(first);
    assert(first->maximized);
    desktop.cursor_x = 400U; desktop.cursor_y = TASKBAR_HEIGHT + 10U;
    mouse_press();
    assert(desktop.capture_kind == CAPTURE_DRAG);
    desktop.cursor_x += 20U; desktop.cursor_y += 40U;
    drag_window(first);
    assert(!first->maximized && desktop.drag_moved && first->width == WINDOW_WIDTH
        && desktop.cursor_x >= first->x && desktop.cursor_x < first->x + first->width);
    desktop.dragging = 0;
    desktop.capture_kind = CAPTURE_NONE;

    focus_window(second->pid);
    assert(!second->minimized);
    GuiWindow* hidden = desktop.windows[2];
    hidden->pid = 3U;
    hidden->minimized = 1;
    hidden->width = WINDOW_WIDTH; hidden->height = WINDOW_HEIGHT;
    desktop.order[2] = desktop.taskbar_order[2] = hidden->pid;
    desktop.window_count = 3U;
    focus_window(first->pid);
    assert(close_window(first->pid) == 0 && desktop.focus == second->pid);
    assert(hidden->minimized && desktop.window_count == 2U);

    second->vm = vm;
    vm->ui.scene.count = 1U;
    vm->ui.scene.components[0] = (GuiComponent){GUI_COMPONENT_INPUT, 1U, 12U, 12U, 500U, 28U, ""};
    toggle_maximize(second);
    assert(second->maximized && vm->ui.scene.components[0].width == 764U);
    minimize_window(second);
    assert(second->minimized && second->maximized && desktop.focus == 0U);
    focus_window(second->pid);
    assert(!second->minimized && second->maximized);
    toggle_maximize(second);
    assert(!second->maximized && vm->ui.scene.components[0].width == 500U);
    assert(close_window(second->pid) == 0 && desktop.focus == 0U && hidden->minimized);
}

static void test_absolute_mouse(void) {
    reset_desktop();
    desktop.width = 800U;
    desktop.height = 600U;
    MouseEvent event = {0, 0, 0U, 1U};
    move_mouse_cursor(&event);
    assert(desktop.cursor_x == 0U && desktop.cursor_y == 0U);
    event.dx = 32768;
    event.dy = 32768;
    move_mouse_cursor(&event);
    assert(desktop.cursor_x == 400U && desktop.cursor_y == 300U);
    event.dx = 65535;
    event.dy = 65535;
    move_mouse_cursor(&event);
    assert(desktop.cursor_x == 799U && desktop.cursor_y == 599U);
    event = (MouseEvent){-10, -20, 0U, 0U};
    move_mouse_cursor(&event);
    assert(desktop.cursor_x == 789U && desktop.cursor_y == 579U);
    desktop.width = 1920U;
    desktop.height = 1080U;
    event = (MouseEvent){65535, 32768, 0U, 1U};
    move_mouse_cursor(&event);
    assert(desktop.cursor_x == 1919U && desktop.cursor_y == 540U);
}

static void test_many_windows(void) {
    reset_desktop();
    desktop.width = 800U;
    desktop.height = 600U;
    for (uint32_t i = 0U; i < 4U; i++)
        attach_window(i, i + 1U, "app", 3U, 0, 0, 0);
    GuiWindow* first = desktop.windows[0];
    pmm_fail_after = 0;
    assert(allocate_window_slot() == UINT32_MAX);
    assert(desktop.window_count == 4U && desktop.windows[0] == first);
    pmm_fail_after = 1;
    assert(allocate_window_slot() == UINT32_MAX);
    assert(desktop.window_capacity == 8U && desktop.windows[0] == first);
    uint8_t image[] = {1U};
    pmm_fail_after = 1;
    assert(open_gui_vm(image, sizeof(image), "vm", 2U, 0, 0U) == 0U);
    assert(desktop.window_count == 4U && desktop.windows[4] == 0);
    pmm_fail_after = -1;
    for (uint32_t i = 4U; i < 12U; i++) {
        uint32_t slot = allocate_window_slot();
        assert(slot == i);
        attach_window(slot, i + 1U, "app", 3U, 0, 0, 0);
    }
    assert(desktop.window_count == 12U && desktop.window_capacity >= 12U);
    assert(desktop.taskbar_first > 0U);
    uint32_t x, width;
    assert(!taskbar_tab_rect(0U, &x, &width));
    assert(taskbar_tab_rect(11U, &x, &width));
    uint32_t previous = desktop.taskbar_first;
    desktop.cursor_x = desktop.width - 2U * TASKBAR_SCROLL_WIDTH + 5U;
    desktop.cursor_y = 10U;
    mouse_press();
    assert(desktop.capture_kind == CAPTURE_TASKBAR_PREV && release_taskbar());
    assert(desktop.taskbar_first == previous - 1U);
    focus_window(1U);
    assert(taskbar_tab_rect(0U, &x, &width) && desktop.taskbar_first == 0U);
    assert(close_window(5U) == 0 && find_window(5U) == 0);
    uint32_t vm_pid = open_gui_vm(image, sizeof(image), "vm", 2U, 0, 0U);
    assert(vm_pid >= PROCESS_PID_LIMIT && desktop.window_count == 12U);
    assert(find_window(vm_pid) != 0 && find_window(vm_pid)->vm != 0);
    assert(close_window(vm_pid) == 0 && discarded_gui_pid == vm_pid);
    assert(allocate_window_slot() == 4U);
    attach_window(4U, 20U, "new", 3U, 0, 0, 0);
    assert(desktop.window_count == 12U && find_window(20U) != 0);
    while (desktop.window_count != 0U)
        assert(close_window(desktop.order[desktop.window_count - 1U]) == 0);
    reset_desktop();
}

int main(void) {
    reset_desktop();
    test_ide_icon();
    GuiWindow* window = desktop.windows[0];
    sample_x = 3U;
    sample_y = 4U;
    sample_color = UINT32_MAX;
    draw_taskbar_app_icon(window, 0U, 0U);
    assert(sample_color == window->taskbar_icon.icon[4U * 16U + 3U]);
    desktop.width = 800U;
    desktop.height = 600U;
    desktop.window_count = 1U;
    desktop.order[0] = 1U;
    desktop.taskbar_order[0] = 1U;
    window->pid = 1U;
    window->x = 20U;
    window->y = 30U;
    window->width = WINDOW_WIDTH;
    window->height = WINDOW_HEIGHT;
    window->scene.count = 1U;
    GuiComponent* button = &window->scene.components[0];
    *button = (GuiComponent){GUI_COMPONENT_BUTTON, 1U, 10U, 10U, 80U, 28U, "Button"};
    uint32_t x = window->x + CLIENT_X + button->x + 5U;
    uint32_t y = window->y + CLIENT_Y + button->y + 5U;
    desktop.cursor_x = x;
    desktop.cursor_y = y;

    assert(color_at(window, x, y) == COMPONENT_BUTTON);
    mouse_press();
    assert(capture_hit());
    assert(color_at(window, x, y) == COMPONENT_PRESSED);
    desktop.cursor_x = x + 100U;
    assert(!capture_hit());
    assert(color_at(window, x, y) == COMPONENT_BUTTON);
    desktop.cursor_x = x;
    assert(color_at(window, x, y) == COMPONENT_PRESSED);
    desktop.capture_kind = CAPTURE_NONE;
    assert(color_at(window, x, y) == COMPONENT_BUTTON);

    button->type = GUI_COMPONENT_TOOL;
    assert(color_at(window, x, y) == WINDOW_BACKGROUND);
    mouse_press();
    assert(color_at(window, x, y) == COMPONENT_PRESSED);
    desktop.capture_kind = CAPTURE_NONE;
    button->type = GUI_COMPONENT_TAB_ACTIVE;
    window->is_ide = 1;
    assert(color_at(window, x, y) == 0x1B1B1BU);
    mouse_press();
    assert(color_at(window, x, y) == 0x080808U);
    desktop.capture_kind = CAPTURE_NONE;
    window->is_ide = 0;
    assert(color_at(window, x, y) == 0x101923U);
    button->type = GUI_COMPONENT_TAB;
    window->is_ide = 1;
    assert(color_at(window, x, y) == 0x363636U);
    mouse_press();
    assert(color_at(window, x, y) == COMPONENT_PRESSED);
    desktop.capture_kind = CAPTURE_NONE;

    *button = (GuiComponent){GUI_COMPONENT_FILE_ROW, 100U, 10U, 10U, 508U, 20U,
        "DDOCS        --"};
    assert(valid_scene(&window->scene, window));
    assert(color_at(window, x, y) == 0x303030U);
    assert(color_at(window, window->x + CLIENT_X + 18U,
        window->y + CLIENT_Y + 20U) == 0xF5C45EU);
    button->type = GUI_COMPONENT_FILE_ROW_SELECTED;
    assert(color_at(window, x, y) == 0x285578U);
    *button = (GuiComponent){GUI_COMPONENT_FILE_ROW, 100U, 10U, 10U, 508U, 20U,
        "APRISMIDE.APP123 B"};
    copy_text(window->file_icons[0].name, "PRISMIDE.APP", sizeof(window->file_icons[0].name));
    window->file_icons[0].has_icon = 1U;
    window->file_icons[0].icon[0] = 0x123456U;
    assert(color_at(window, window->x + CLIENT_X + 17U,
        window->y + CLIENT_Y + 12U) == 0x123456U);
    window->file_icons[0].has_icon = 0U;
    assert(color_at(window, window->x + CLIENT_X + 19U,
        window->y + CLIENT_Y + 13U) == 0x76B7E8U);
    button->type = GUI_COMPONENT_FILE_HEADER;
    button->id = 0U;
    assert(valid_scene(&window->scene, window));
    assert(component_at(window, x, y) == 0U);

    *button = (GuiComponent){GUI_COMPONENT_INPUT, 7U, 10U, 10U, 80U, 28U, ""};
    assert(text_cursor_at(x, y));
    button->type = GUI_COMPONENT_BUTTON;
    assert(!text_cursor_at(x, y));
    *button = (GuiComponent){GUI_COMPONENT_CELLS, 8U, 10U, 10U, 80U, 32U, ""};
    window->cells.cells[0][0] = (GuiCell){'X', 0xEEEEEEU, 0x111111U,
        GUI_CELL_CARET | GUI_CELL_EDITABLE};
    uint32_t cell_x = window->x + CLIENT_X + button->x;
    uint32_t cell_y = window->y + CLIENT_Y + button->y;
    assert(text_cursor_at(cell_x + 2U, cell_y + 2U));
    assert(!text_cursor_at(cell_x + CELL_WIDTH + 2U, cell_y + 2U));
    window->scene.components[1] = (GuiComponent){GUI_COMPONENT_BUTTON, 9U, 10U, 10U, 8U, 16U, ""};
    window->scene.count = 2U;
    assert(!text_cursor_at(cell_x + 2U, cell_y + 2U));
    window->scene.count = 1U;
    assert(color_at(window, cell_x, cell_y + 2U) == 0xFFFFFFU);
    assert(color_at(window, cell_x + 3U, cell_y + 2U) == 0x111111U);
    window->cells.cells[0][0].background = 0xF0F0F0U;
    assert(color_at(window, cell_x, cell_y + 2U) == 0U);
    window->cells.cells[0][0].background = 0x111111U;
    invert_cursor(cell_x, cell_y, 0);
    uint32_t arrow_pixels = cursor_pixel_count;
    assert(arrow_pixels != 0U);
    invert_cursor(cell_x, cell_y, 0);
    assert(cursor_pixel_count == 0U);
    invert_cursor(cell_x, cell_y, 1);
    assert(cursor_pixel_count != 0U && cursor_pixel_count != arrow_pixels);
    invert_cursor(cell_x, cell_y, 1);
    assert(cursor_pixel_count == 0U);
    invert_cursor(desktop.width - 1U, desktop.height - 1U, 1);
    invert_cursor(desktop.width - 1U, desktop.height - 1U, 1);
    assert(cursor_pixel_count == 0U);
    desktop.cursor_x = cell_x + 2U * CELL_WIDTH + 2U;
    desktop.cursor_y = cell_y + CELL_HEIGHT + 2U;
    mouse_press();
    assert(desktop.capture_kind == CAPTURE_COMPONENT);
    GuiEvent cell_click = component_click(window, button, desktop.cursor_x, desktop.cursor_y);
    assert(cell_click.type == GUI_EVENT_CLICK && cell_click.id == 8U);
    assert((uint32_t)cell_click.key_type == (2U | (1U << 16)));
    desktop.capture_kind = CAPTURE_NONE;

    desktop.cursor_x = window->x + window->width - 20U;
    desktop.cursor_y = window->y + 8U;
    mouse_press();
    assert(desktop.capture_kind == CAPTURE_CLOSE && capture_hit());
    assert(color_at(window, desktop.cursor_x, desktop.cursor_y) == 0x70383AU);
    desktop.capture_kind = CAPTURE_NONE;
    assert(color_at(window, desktop.cursor_x, desktop.cursor_y) == 0x9B4D50U);

    GuiWindow* second_window = desktop.windows[1];
    second_window->pid = 2U;
    copy_text(second_window->name, "BMPVIEW", sizeof(second_window->name));
    desktop.window_count = 2U;
    desktop.order[1] = 2U;
    desktop.taskbar_order[1] = 2U;
    focus_window(2U);
    uint32_t first_tab_x, first_tab_width, moved_tab_x;
    assert(taskbar_tab_rect(0U, &first_tab_x, &first_tab_width));
    assert(first_tab_x == TASKBAR_LAUNCHER_WIDTH && desktop.taskbar_order[0] == window->pid);
    desktop.cursor_x = first_tab_x + 10U;
    desktop.cursor_y = 10U;
    mouse_press();
    assert(desktop.capture_kind == CAPTURE_TASKBAR_APP && capture_hit());
    assert(release_taskbar());
    assert(desktop.focus == window->pid);
    assert(desktop.order[desktop.window_count - 1U] == window->pid);
    assert(desktop.taskbar_order[0] == window->pid);
    assert(taskbar_tab_rect(0U, &moved_tab_x, &first_tab_width) && moved_tab_x == first_tab_x);

    second_window->x = 40U;
    second_window->y = 50U;
    second_window->width = WINDOW_WIDTH;
    second_window->height = WINDOW_HEIGHT;
    for (uint32_t i = 0U; i < 16U * 16U; i++) {
        window->taskbar_icon.icon[i] = 0x123456U;
        second_window->taskbar_icon.icon[i] = 0x654321U;
    }
    window->taskbar_icon.has_icon = 1U;
    second_window->taskbar_icon.has_icon = 1U;
    desktop.cursor_x = desktop.width - 1U;
    desktop.cursor_y = desktop.height - 1U;
    desktop.capture_kind = CAPTURE_NONE;
    sample_x = TASKBAR_LAUNCHER_WIDTH + 6U;
    sample_y = 6U;
    sample_color = UINT32_MAX;
    draw_desktop();
    assert(sample_color == 0x123456U);
    uint32_t second_tab_x = TASKBAR_LAUNCHER_WIDTH
        + (desktop.width - TASKBAR_LAUNCHER_WIDTH) / desktop.window_count + 6U;
    sample_x = second_tab_x;
    sample_y = 6U;
    sample_color = UINT32_MAX;
    draw_desktop();
    assert(sample_color == 0x654321U);

    window->x = second_window->x = 80U;
    window->y = second_window->y = 80U;
    window->is_ide = 1;
    second_window->is_ide = 0;
    window->scene.count = 1U;
    second_window->scene.count = 1U;
    window->scene.components[0] = (GuiComponent){GUI_COMPONENT_TAB_ACTIVE, 1U,
        0U, 0U, 40U, 20U, "Front"};
    second_window->scene.components[0] = (GuiComponent){GUI_COMPONENT_TAB_ACTIVE, 2U,
        0U, 0U, 40U, 20U, "Behind"};
    sample_x = window->x + CLIENT_X + 2U;
    sample_y = window->y + CLIENT_Y + 3U;
    sample_color = UINT32_MAX;
    draw_desktop();
    assert(sample_color == 0x1B1B1BU);

    desktop.cursor_x = 12U;
    desktop.cursor_y = 10U;
    mouse_press();
    assert(desktop.capture_kind == CAPTURE_LAUNCHER && capture_hit());
    assert(release_taskbar());
    assert(desktop.menu_open);
    mouse_press();
    assert(!desktop.menu_open && desktop.capture_kind == CAPTURE_NONE);
    mouse_press();
    assert(desktop.capture_kind == CAPTURE_LAUNCHER && !desktop.menu_open);
    assert(release_taskbar());
    assert(desktop.menu_open);
    desktop.cursor_y = TASKBAR_HEIGHT + TASKBAR_MENU_ITEM_HEIGHT + 1U;
    mouse_press();
    assert(desktop.capture_kind == CAPTURE_MENU_RESTART);
    desktop.capture_kind = CAPTURE_NONE;
    desktop.cursor_y = TASKBAR_HEIGHT + TASKBAR_MENU_ITEM_HEIGHT * 2U + 1U;
    mouse_press();
    assert(desktop.capture_kind == CAPTURE_MENU_SHUTDOWN);
    desktop.capture_kind = CAPTURE_NONE;
    desktop.cursor_x = 12U;
    desktop.cursor_y = TASKBAR_HEIGHT + 12U;
    mouse_press();
    assert(desktop.capture_kind == CAPTURE_MENU_CONSOLE && capture_hit());
    assert(release_taskbar());
    assert(desktop.console_requested && !desktop.menu_open);
    test_window_management();
    test_absolute_mouse();
    test_many_windows();
    reset_desktop();
    return 0;
}
