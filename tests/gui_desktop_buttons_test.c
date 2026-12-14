#include <assert.h>
#include <stdio.h>
#include "apps/gui_desktop.c"

static uint32_t sample_x, sample_y, sample_color;
static uint8_t icon_package[4096];
static uint32_t icon_package_size;

int vfs_read_file_segment(const char* path, uint32_t offset, char* out,
    uint32_t capacity, uint32_t* out_size, uint32_t* out_total_size) {
    (void)path;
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
    read_item_icon(&item);
    assert(item.has_icon);
    uint32_t i = 1U;
    while (i < 16U * 16U && item.icon[i] == item.icon[0]) i++;
    assert(i < 16U * 16U);

    item.has_icon = 0U;
    icon_package[icon_offset] = 0x89U;
    icon_package[icon_offset + 1U] = 'P';
    read_item_icon(&item);
    assert(!item.has_icon);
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
    desktop.width = 800U;
    desktop.height = 600U;
    desktop.window_count = 1U;
    desktop.order[0] = 1U;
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

    desktop.cursor_x = desktop.width - 80U;
    desktop.cursor_y = desktop.height - 10U;
    mouse_press();
    assert(desktop.capture_kind == CAPTURE_CONSOLE && capture_hit());
    desktop.cursor_x = 0U;
    assert(!capture_hit());
    return 0;
}
