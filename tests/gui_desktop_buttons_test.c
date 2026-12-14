#include <assert.h>
#include <stdio.h>
#include "apps/gui_desktop.c"

static uint32_t sample_x, sample_y, sample_color;
static uint8_t icon_package[16384];
static uint32_t icon_package_size;
static char last_icon_path[GUI_PATH_MAX];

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
    GuiWindow* window = &desktop.windows[0];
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
    desktop.windows[0].taskbar_icon = item;
}

void console_fill_rgb_rect(uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t color) {
    if (in_rect(sample_x, sample_y, x, y, width, height)) sample_color = color;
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
void console_invert_pixel(uint32_t x, uint32_t y) { (void)x; (void)y; }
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

int main(void) {
    test_ide_icon();
    GuiWindow* window = &desktop.windows[0];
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

    desktop.cursor_x = window->x + window->width - 20U;
    desktop.cursor_y = window->y + 8U;
    mouse_press();
    assert(desktop.capture_kind == CAPTURE_CLOSE && capture_hit());
    assert(color_at(window, desktop.cursor_x, desktop.cursor_y) == 0x70383AU);
    desktop.capture_kind = CAPTURE_NONE;
    assert(color_at(window, desktop.cursor_x, desktop.cursor_y) == 0x9B4D50U);

    GuiWindow* second_window = &desktop.windows[1];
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
    return 0;
}
