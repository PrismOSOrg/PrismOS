#include <stdint.h>

#include "console.h"
#include "psf_font.h"
#include "memory/pmm.h"

#define FONT_WIDTH 8U
#define FONT_HEIGHT 16U
#define MAX_COLUMNS 240U
#define MAX_ROWS 120U

typedef struct {
    uintptr_t address;
    uint32_t width;
    uint32_t height;
    uint32_t pitch;
    uint8_t bytes_per_pixel;
    uint8_t red_position;
    uint8_t red_mask_size;
    uint8_t green_position;
    uint8_t green_mask_size;
    uint8_t blue_position;
    uint8_t blue_mask_size;
} FramebufferState;

typedef struct {
    int x;
    int y;
    VGA_Color fg_color;
    VGA_Color bg_color;
    int ready;
    int cursor_visible;
    uint32_t blink_counter;
    FramebufferState framebuffer;
    uint8_t cells[MAX_ROWS][MAX_COLUMNS];
    uint8_t cell_fg[MAX_ROWS][MAX_COLUMNS];
    uint8_t cell_bg[MAX_ROWS][MAX_COLUMNS];
} Console;

static Console console = {0, 0, COLOR_WHITE, COLOR_BLACK, 0, 0, 0, {0}, {{0}}, {{0}}, {{0}}};
static uint32_t rgb_clip_x, rgb_clip_y, rgb_clip_right, rgb_clip_bottom;
static int rgb_clip_enabled;
static uint8_t* draw_buffer;
static uint32_t draw_buffer_pages;

static const uint32_t color_palette[16] = {
    0x000000U, 0x0000AAU, 0x00AA00U, 0x00AAAAU,
    0xAA0000U, 0xAA00AAU, 0xAA5500U, 0xAAAAAAU,
    0x555555U, 0x5555FFU, 0x55FF55U, 0x55FFFFU,
    0xFF5555U, 0xFF55FFU, 0xFFFF55U, 0xFFFFFFU,
};

static uint32_t scale_component(uint8_t component, uint8_t mask_size) {
    if (mask_size == 0U) {
        return 0U;
    }

    if (mask_size >= 8U) {
        return (uint32_t)component;
    }

    return ((uint32_t)component * ((1U << mask_size) - 1U) + 127U) / 255U;
}

static uint32_t framebuffer_make_rgb_pixel(uint32_t rgb) {
    const uint8_t red = (uint8_t)((rgb >> 16) & 0xFFU);
    const uint8_t green = (uint8_t)((rgb >> 8) & 0xFFU);
    const uint8_t blue = (uint8_t)(rgb & 0xFFU);

    return (scale_component(red, console.framebuffer.red_mask_size) << console.framebuffer.red_position)
        | (scale_component(green, console.framebuffer.green_mask_size) << console.framebuffer.green_position)
        | (scale_component(blue, console.framebuffer.blue_mask_size) << console.framebuffer.blue_position);
}

static uint32_t framebuffer_make_pixel(VGA_Color color) {
    return framebuffer_make_rgb_pixel(color_palette[color & 0x0FU]);
}

static uint8_t* framebuffer_base(void) {
    return draw_buffer != 0 ? draw_buffer : (uint8_t*)(uintptr_t)console.framebuffer.address;
}

static uint32_t console_source_font_width(void) {
    return psf_font_get_width();
}

static uint32_t console_source_font_height(void) {
    return psf_font_get_height();
}

static uint32_t console_cell_width(void) {
    return FONT_WIDTH;
}

static uint32_t console_cell_height(void) {
    return FONT_HEIGHT;
}

static uint32_t console_cursor_thickness(void) {
    const uint32_t cell_height = console_cell_height();
    uint32_t thickness = cell_height / 8U;

    if (thickness == 0U) {
        thickness = 1U;
    }

    return thickness;
}

static int console_columns(void) {
    const uint32_t cell_width = console_cell_width();

    if (!console.ready || cell_width == 0U || console.framebuffer.width < cell_width) {
        return 0;
    }

    if (console.framebuffer.width / cell_width > MAX_COLUMNS) {
        return (int)MAX_COLUMNS;
    }

    return (int)(console.framebuffer.width / cell_width);
}

static int console_rows(void) {
    const uint32_t cell_height = console_cell_height();

    if (!console.ready || cell_height == 0U || console.framebuffer.height < cell_height) {
        return 0;
    }

    if (console.framebuffer.height / cell_height > MAX_ROWS) {
        return (int)MAX_ROWS;
    }

    return (int)(console.framebuffer.height / cell_height);
}

static void console_draw_cell(int column, int row);
static void framebuffer_fill_rect(uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t color);

static void console_draw_cursor(void) {
    const uint32_t foreground = framebuffer_make_pixel(console.fg_color);
    const int columns = console_columns();
    const int rows = console_rows();
    const uint32_t blink_period = 60U;
    const int is_cursor_visible = (console.blink_counter / blink_period) % 2 == 0 ? 1 : 0;

    if (!console.ready || !console.cursor_visible || !is_cursor_visible || columns <= 0 || rows <= 0) {
        return;
    }

    if (console.x < 0 || console.x >= columns || console.y < 0 || console.y >= rows) {
        return;
    }

    framebuffer_fill_rect(
        (uint32_t)console.x * console_cell_width(),
        (uint32_t)console.y * console_cell_height() + (console_cell_height() - console_cursor_thickness()),
        console_cell_width(),
        console_cursor_thickness(),
        foreground);
}

static void console_erase_cursor(void) {
    const int columns = console_columns();
    const int rows = console_rows();

    if (!console.ready || !console.cursor_visible || columns <= 0 || rows <= 0) {
        return;
    }

    if (console.x < 0 || console.x >= columns || console.y < 0 || console.y >= rows) {
        return;
    }

    console_draw_cell(console.x, console.y);
}

static void framebuffer_write_pixel(uint32_t x, uint32_t y, uint32_t color) {
    uint8_t* pixel;

    if (!console.ready) {
        return;
    }

    if (x >= console.framebuffer.width || y >= console.framebuffer.height) {
        return;
    }

    pixel = framebuffer_base() + (y * console.framebuffer.pitch) + (x * console.framebuffer.bytes_per_pixel);

    switch (console.framebuffer.bytes_per_pixel) {
        case 4:
            *(uint32_t*)pixel = color;
            break;
        case 3:
            pixel[0] = (uint8_t)(color & 0xFFU);
            pixel[1] = (uint8_t)((color >> 8) & 0xFFU);
            pixel[2] = (uint8_t)((color >> 16) & 0xFFU);
            break;
        case 2:
            *(uint16_t*)pixel = (uint16_t)color;
            break;
        case 1:
            *pixel = (uint8_t)color;
            break;
        default:
            break;
    }
}

static void framebuffer_fill_row(uint32_t y, uint32_t color) {
    uint32_t x;

    if (!console.ready || y >= console.framebuffer.height) {
        return;
    }

    for (x = 0; x < console.framebuffer.width; x++) {
        framebuffer_write_pixel(x, y, color);
    }
}

static void framebuffer_fill_rect(uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t color) {
    uint32_t row;
    uint32_t col;

    if (!console.ready || x >= console.framebuffer.width || y >= console.framebuffer.height) {
        return;
    }

    if (width > console.framebuffer.width - x) width = console.framebuffer.width - x;
    if (height > console.framebuffer.height - y) height = console.framebuffer.height - y;
    if (console.framebuffer.bytes_per_pixel == 4U
        && ((uintptr_t)framebuffer_base() & 3U) == 0U
        && (console.framebuffer.pitch & 3U) == 0U) {
        for (row = 0; row < height; row++) {
            uint32_t* pixels = (uint32_t*)(framebuffer_base()
                + (y + row) * console.framebuffer.pitch) + x;
            for (col = 0; col < width; col++) pixels[col] = color;
        }
        return;
    }
    for (row = 0; row < height; row++) {
        for (col = 0; col < width; col++) {
            framebuffer_write_pixel(x + col, y + row, color);
        }
    }
}

static void framebuffer_copy_rows_up(uint32_t pixel_rows) {
    uint32_t y;
    uint8_t* base;

    if (!console.ready || pixel_rows == 0U || pixel_rows >= console.framebuffer.height) {
        return;
    }

    base = framebuffer_base();
    for (y = pixel_rows; y < console.framebuffer.height; y++) {
        uint8_t* destination = base + ((y - pixel_rows) * console.framebuffer.pitch);
        uint8_t* source = base + (y * console.framebuffer.pitch);

        for (uint32_t index = 0; index < console.framebuffer.pitch; index++) {
            destination[index] = source[index];
        }
    }
}

static void console_render_glyph(unsigned char codepoint, int column, int row, VGA_Color fg, VGA_Color bg) {
    const uint8_t* glyph = psf_font_get_glyph(codepoint);
    const uint32_t cell_width = console_cell_width();
    const uint32_t cell_height = console_cell_height();
    const uint32_t font_width = console_source_font_width();
    const uint32_t font_height = console_source_font_height();
    const uint32_t foreground = framebuffer_make_pixel(fg);
    const uint32_t background = framebuffer_make_pixel(bg);
    const uint32_t start_x = (uint32_t)column * cell_width;
    const uint32_t start_y = (uint32_t)row * cell_height;

    if (glyph == 0 || font_width == 0U || font_height == 0U || cell_width == 0U || cell_height == 0U) {
        return;
    }

    for (uint32_t pixel_row = 0; pixel_row < cell_height; pixel_row++) {
        const uint32_t glyph_row = (pixel_row * font_height) / cell_height;
        const uint8_t row_bits = glyph[glyph_row];

        for (uint32_t pixel_column = 0; pixel_column < cell_width; pixel_column++) {
            const uint32_t glyph_column = (pixel_column * font_width) / cell_width;
            const uint32_t color = (row_bits & (1U << glyph_column)) != 0U ? foreground : background;
            const uint32_t pixel_x = start_x + pixel_column;
            const uint32_t pixel_y = start_y + pixel_row;

            framebuffer_write_pixel(pixel_x, pixel_y, color);
        }
    }
}

static void console_draw_cell(int column, int row) {
    unsigned char codepoint;
    VGA_Color fg;
    VGA_Color bg;

    if (!console.ready || column < 0 || row < 0 || column >= console_columns() || row >= console_rows()) {
        return;
    }

    codepoint = console.cells[row][column];
    fg = (VGA_Color)console.cell_fg[row][column];
    bg = (VGA_Color)console.cell_bg[row][column];
    console_render_glyph(codepoint, column, row, fg, bg);
}

static void console_write_cell(int column, int row, unsigned char codepoint, VGA_Color fg, VGA_Color bg) {
    if (!console.ready || column < 0 || row < 0 || column >= console_columns() || row >= console_rows()) {
        return;
    }

    console.cells[row][column] = codepoint;
    console.cell_fg[row][column] = (uint8_t)fg;
    console.cell_bg[row][column] = (uint8_t)bg;
    console_render_glyph(codepoint, column, row, fg, bg);
}

static void console_newline(void) {
    const int rows = console_rows();
    const uint32_t cell_height = console_cell_height();

    console_erase_cursor();
    console.x = 0;
    console.y++;

    if (rows <= 0) {
        return;
    }

    if (console.y >= rows) {
        framebuffer_copy_rows_up(cell_height);
        for (uint32_t row = (uint32_t)console.framebuffer.height - cell_height; row < console.framebuffer.height; row++) {
            framebuffer_fill_row(row, framebuffer_make_pixel(console.bg_color));
        }

        for (int row = 1; row < rows; row++) {
            for (int column = 0; column < console_columns(); column++) {
                console.cells[row - 1][column] = console.cells[row][column];
                console.cell_fg[row - 1][column] = console.cell_fg[row][column];
                console.cell_bg[row - 1][column] = console.cell_bg[row][column];
            }
        }

        for (int column = 0; column < console_columns(); column++) {
            console.cells[rows - 1][column] = ' ';
            console.cell_fg[rows - 1][column] = (uint8_t)console.fg_color;
            console.cell_bg[rows - 1][column] = (uint8_t)console.bg_color;
        }

        console.y = rows - 1;
    }

    console_draw_cursor();
}

void console_init(const FramebufferInfo* framebuffer) {
    if (framebuffer == 0
        || framebuffer->address == 0U
        || console_source_font_width() == 0U
        || console_source_font_height() == 0U
        || framebuffer->width < FONT_WIDTH
        || framebuffer->height < FONT_HEIGHT
        || framebuffer->bytes_per_pixel == 0U) {
        console.ready = 0;
        return;
    }

    console.framebuffer.address = (uintptr_t)framebuffer->address;
    console.framebuffer.width = framebuffer->width;
    console.framebuffer.height = framebuffer->height;
    console.framebuffer.pitch = framebuffer->pitch;
    console.framebuffer.bytes_per_pixel = framebuffer->bytes_per_pixel;
    console.framebuffer.red_position = framebuffer->red_position;
    console.framebuffer.red_mask_size = framebuffer->red_mask_size;
    console.framebuffer.green_position = framebuffer->green_position;
    console.framebuffer.green_mask_size = framebuffer->green_mask_size;
    console.framebuffer.blue_position = framebuffer->blue_position;
    console.framebuffer.blue_mask_size = framebuffer->blue_mask_size;
    console.fg_color = COLOR_WHITE;
    console.bg_color = COLOR_BLACK;
    console.x = 0;
    console.y = 0;
    console.cursor_visible = 1;
    console.ready = 1;

    for (uint32_t row = 0; row < MAX_ROWS; row++) {
        for (uint32_t column = 0; column < MAX_COLUMNS; column++) {
            console.cells[row][column] = ' ';
            console.cell_fg[row][column] = (uint8_t)console.fg_color;
            console.cell_bg[row][column] = (uint8_t)console.bg_color;
        }
    }

    console_clear();
}

void console_get_framebuffer(FramebufferInfo* framebuffer) {
    if (framebuffer == 0) return;
    framebuffer->address = console.framebuffer.address;
    framebuffer->width = console.framebuffer.width;
    framebuffer->height = console.framebuffer.height;
    framebuffer->pitch = console.framebuffer.pitch;
    framebuffer->bytes_per_pixel = console.framebuffer.bytes_per_pixel;
    framebuffer->red_position = console.framebuffer.red_position;
    framebuffer->red_mask_size = console.framebuffer.red_mask_size;
    framebuffer->green_position = console.framebuffer.green_position;
    framebuffer->green_mask_size = console.framebuffer.green_mask_size;
    framebuffer->blue_position = console.framebuffer.blue_position;
    framebuffer->blue_mask_size = console.framebuffer.blue_mask_size;
}

int console_resize_buffered(const FramebufferInfo* framebuffer) {
    uint32_t size, pages, old_pages;
    uint8_t *buffer, *old_buffer;
    if (draw_buffer == 0 || framebuffer == 0 || framebuffer->address == 0U
        || framebuffer->width < FONT_WIDTH || framebuffer->height < FONT_HEIGHT
        || framebuffer->bytes_per_pixel == 0U || framebuffer->bytes_per_pixel > 4U
        || framebuffer->pitch == 0U
        || framebuffer->width > framebuffer->pitch / framebuffer->bytes_per_pixel
        || framebuffer->height > (0xFFFFFFFFU - 4095U) / framebuffer->pitch) return -1;
    size = framebuffer->pitch * framebuffer->height;
    pages = (size + 4095U) / 4096U;
    buffer = pmm_alloc_pages_below(pages, 0x04000000ULL);
    if (buffer == 0) return -1;
    old_buffer = draw_buffer;
    old_pages = draw_buffer_pages;
    draw_buffer = buffer;
    draw_buffer_pages = pages;
    console_init(framebuffer);
    pmm_free_pages(old_buffer, old_pages);
    return 0;
}

void console_clear_row(int row) {
    const uint32_t background = framebuffer_make_pixel(console.bg_color);
    const int columns = console_columns();
    const uint32_t cell_height = console_cell_height();

    if (!console.ready || row < 0 || row >= console_rows()) {
        return;
    }

    console_erase_cursor();

    for (int column = 0; column < columns; column++) {
        console.cells[row][column] = ' ';
        console.cell_fg[row][column] = (uint8_t)console.fg_color;
        console.cell_bg[row][column] = (uint8_t)console.bg_color;
    }

    framebuffer_fill_rect(0U, (uint32_t)row * cell_height, console.framebuffer.width, cell_height, background);
    console_draw_cursor();
}

void console_clear(void) {
    const int columns = console_columns();
    const int rows = console_rows();

    if (console.ready) {
        framebuffer_fill_rect(0U, 0U, console.framebuffer.width, console.framebuffer.height, framebuffer_make_pixel(console.bg_color));
    }

    console.cursor_visible = 1;
    console.x = 0;
    console.y = 0;

    for (int row = 0; row < rows; row++) {
        for (int column = 0; column < columns; column++) {
            console.cells[row][column] = ' ';
            console.cell_fg[row][column] = (uint8_t)console.fg_color;
            console.cell_bg[row][column] = (uint8_t)console.bg_color;
        }
    }

    console_draw_cursor();
}

void console_write_char(char c) {
    const int columns = console_columns();
    const int rows = console_rows();
    unsigned char codepoint;

    if (!console.ready || columns <= 0 || rows <= 0) {
        return;
    }

    if (c == '\n') {
        console_newline();
        return;
    }

    if (c == '\r') {
        return;
    }

    if (c == '\t') {
        console_write_char(' ');
        console_write_char(' ');
        console_write_char(' ');
        console_write_char(' ');
        return;
    }

    if (console.x >= columns) {
        console_newline();
    }

    console_erase_cursor();

    codepoint = (unsigned char)c;

    if (codepoint < 32U || codepoint > 127U) {
        codepoint = '?';
    }

    console_write_cell(console.x, console.y, codepoint, console.fg_color, console.bg_color);
    console.x++;

    if (console.x >= columns) {
        console_newline();
        return;
    }

    console_draw_cursor();
}

void console_write(const char* str) {
    while (*str != '\0') {
        console_write_char(*str++);
    }
}

void console_writeln(const char* str) {
    console_write(str);
    console_write_char('\n');
}

void console_write_uint(unsigned int value) {
    char buffer[11];
    int index = 0;

    if (value == 0U) {
        console_write_char('0');
        return;
    }

    while (value > 0U && index < 10) {
        buffer[index++] = (char)('0' + (value % 10U));
        value /= 10U;
    }

    while (index > 0) {
        console_write_char(buffer[--index]);
    }
}

void console_set_fg_color(VGA_Color color) {
    console.fg_color = color;
}

void console_set_bg_color(VGA_Color color) {
    console.bg_color = color;
}

void console_set_color(VGA_Color fg, VGA_Color bg) {
    console.fg_color = fg;
    console.bg_color = bg;
}

void console_set_cursor_visible(int visible) {
    if (!console.ready) {
        return;
    }

    if (visible) {
        console.cursor_visible = 1;
        console_draw_cursor();
    } else {
        console_erase_cursor();
        console.cursor_visible = 0;
    }
}

void console_set_cursor(int x, int y) {
    const int columns = console_columns();
    const int rows = console_rows();

    if (x >= 0 && x < columns && y >= 0 && y < rows) {
        console_erase_cursor();
        console.x = x;
        console.y = y;
        console_draw_cursor();
    }
}

void console_draw_pixel(int x, int y, VGA_Color color) {
    if (!console.ready || x < 0 || y < 0) {
        return;
    }

    framebuffer_write_pixel((uint32_t)x, (uint32_t)y, framebuffer_make_pixel(color));
}

void console_draw_rgb_pixel(uint32_t x, uint32_t y, uint32_t rgb) {
    if (!console.ready || x >= console.framebuffer.width || y >= console.framebuffer.height
        || (rgb_clip_enabled && (x < rgb_clip_x || x >= rgb_clip_right
            || y < rgb_clip_y || y >= rgb_clip_bottom))) {
        return;
    }

    framebuffer_write_pixel(x, y, framebuffer_make_rgb_pixel(rgb));
}

void console_blit_rgb(const uint32_t* pixels, uint32_t width, uint32_t height) {
    uint32_t visible_width, visible_height;
    if (!console.ready || pixels == 0 || width == 0U || height == 0U
        || width > UINT32_MAX / height) return;
    visible_width = width < console.framebuffer.width ? width : console.framebuffer.width;
    visible_height = height < console.framebuffer.height ? height : console.framebuffer.height;
    if (!rgb_clip_enabled && console.framebuffer.bytes_per_pixel == 4U
        && console.framebuffer.red_position == 16U && console.framebuffer.red_mask_size == 8U
        && console.framebuffer.green_position == 8U && console.framebuffer.green_mask_size == 8U
        && console.framebuffer.blue_position == 0U && console.framebuffer.blue_mask_size == 8U) {
        for (uint32_t y = 0U; y < visible_height; y++) {
            uint32_t* row = (uint32_t*)(framebuffer_base() + y * console.framebuffer.pitch);
            for (uint32_t x = 0U; x < visible_width; x++) row[x] = pixels[y * width + x] & 0xFFFFFFU;
        }
    } else {
        for (uint32_t y = 0U; y < visible_height; y++)
            for (uint32_t x = 0U; x < visible_width; x++)
                console_draw_rgb_pixel(x, y, pixels[y * width + x]);
    }
}

static uint32_t framebuffer_read_component(uint32_t pixel, uint8_t position, uint8_t size) {
    uint32_t maximum, value;
    if (size == 0U || position >= 32U) return 0U;
    if (size > 8U) size = 8U;
    if (size > 32U - position) size = (uint8_t)(32U - position);
    maximum = (1U << size) - 1U;
    value = (pixel >> position) & maximum;
    return (value * 255U + maximum / 2U) / maximum;
}

void console_blend_rgb_pixel(uint32_t x, uint32_t y, uint32_t rgb, uint8_t alpha) {
    uint8_t* source;
    uint32_t pixel = 0U, background, blended = 0U;
    if (alpha == 0U || !console.ready || x >= console.framebuffer.width || y >= console.framebuffer.height
        || console.framebuffer.bytes_per_pixel > 4U
        || (rgb_clip_enabled && (x < rgb_clip_x || x >= rgb_clip_right
            || y < rgb_clip_y || y >= rgb_clip_bottom))) return;
    if (alpha == 255U) {
        framebuffer_write_pixel(x, y, framebuffer_make_rgb_pixel(rgb));
        return;
    }
    source = framebuffer_base() + y * console.framebuffer.pitch + x * console.framebuffer.bytes_per_pixel;
    for (uint32_t i = 0U; i < console.framebuffer.bytes_per_pixel; i++) pixel |= (uint32_t)source[i] << (8U * i);
    background = (framebuffer_read_component(pixel, console.framebuffer.red_position, console.framebuffer.red_mask_size) << 16)
        | (framebuffer_read_component(pixel, console.framebuffer.green_position, console.framebuffer.green_mask_size) << 8)
        | framebuffer_read_component(pixel, console.framebuffer.blue_position, console.framebuffer.blue_mask_size);
    for (uint32_t shift = 0U; shift < 24U; shift += 8U) {
        uint32_t foreground = (rgb >> shift) & 255U;
        uint32_t back = (background >> shift) & 255U;
        blended |= ((foreground * alpha + back * (255U - alpha) + 127U) / 255U) << shift;
    }
    framebuffer_write_pixel(x, y, framebuffer_make_rgb_pixel(blended));
}

static uint32_t framebuffer_component_mask(uint8_t position, uint8_t size) {
    if (position >= 32U || size == 0U) return 0U;
    if (size >= 32U - position) return 0xFFFFFFFFU << position;
    return ((1U << size) - 1U) << position;
}

void console_invert_pixel(uint32_t x, uint32_t y) {
    uint8_t* pixel;
    uint32_t mask;

    if (!console.ready || x >= console.framebuffer.width || y >= console.framebuffer.height
        || console.framebuffer.bytes_per_pixel > 4U) {
        return;
    }

    pixel = framebuffer_base() + y * console.framebuffer.pitch + x * console.framebuffer.bytes_per_pixel;
    mask = framebuffer_component_mask(console.framebuffer.red_position, console.framebuffer.red_mask_size)
        | framebuffer_component_mask(console.framebuffer.green_position, console.framebuffer.green_mask_size)
        | framebuffer_component_mask(console.framebuffer.blue_position, console.framebuffer.blue_mask_size);
    for (uint32_t i = 0U; i < console.framebuffer.bytes_per_pixel; i++) {
        pixel[i] ^= (uint8_t)(mask >> (i * 8U));
    }
}

void console_fill_rgb_rect(uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t rgb) {
    if (!console.ready || x >= console.framebuffer.width || y >= console.framebuffer.height) {
        return;
    }

    if (width > console.framebuffer.width - x) {
        width = console.framebuffer.width - x;
    }
    if (height > console.framebuffer.height - y) {
        height = console.framebuffer.height - y;
    }

    if (rgb_clip_enabled) {
        uint32_t right = x + width, bottom = y + height;
        if (x < rgb_clip_x) x = rgb_clip_x;
        if (y < rgb_clip_y) y = rgb_clip_y;
        if (right > rgb_clip_right) right = rgb_clip_right;
        if (bottom > rgb_clip_bottom) bottom = rgb_clip_bottom;
        if (right <= x || bottom <= y) return;
        width = right - x;
        height = bottom - y;
    }
    framebuffer_fill_rect(x, y, width, height, framebuffer_make_rgb_pixel(rgb));
}

void console_fill_rgb_round_rect(uint32_t x, uint32_t y, uint32_t width, uint32_t height,
    uint32_t radius, uint32_t rgb) {
    if (!console.ready || x >= console.framebuffer.width || y >= console.framebuffer.height
        || width == 0U || height == 0U) return;
    if (width > 0xFFFFFFFFU - x) width = 0xFFFFFFFFU - x;
    if (height > 0xFFFFFFFFU - y) height = 0xFFFFFFFFU - y;
    if (radius > 32U) radius = 32U;
    if (radius > width / 2U) radius = width / 2U;
    if (radius > height / 2U) radius = height / 2U;
    if (radius == 0U) {
        console_fill_rgb_rect(x, y, width, height, rgb);
        return;
    }
    console_fill_rgb_rect(x + radius, y, width - 2U * radius, height, rgb);
    console_fill_rgb_rect(x, y + radius, radius, height - 2U * radius, rgb);
    console_fill_rgb_rect(x + width - radius, y + radius, radius, height - 2U * radius, rgb);
    for (uint32_t row = 0U; row < radius; row++) {
        for (uint32_t col = 0U; col < radius; col++) {
            uint32_t coverage = 0U;
            int32_t center = (int32_t)radius * 8;
            for (int32_t sy = 1; sy <= 7; sy += 2) {
                for (int32_t sx = 1; sx <= 7; sx += 2) {
                    int32_t dx = center - ((int32_t)col * 8 + sx);
                    int32_t dy = center - ((int32_t)row * 8 + sy);
                    if (dx * dx + dy * dy <= center * center) coverage++;
                }
            }
            uint8_t alpha = (uint8_t)((coverage * 255U + 8U) / 16U);
            console_blend_rgb_pixel(x + col, y + row, rgb, alpha);
            console_blend_rgb_pixel(x + width - 1U - col, y + row, rgb, alpha);
            console_blend_rgb_pixel(x + col, y + height - 1U - row, rgb, alpha);
            console_blend_rgb_pixel(x + width - 1U - col, y + height - 1U - row, rgb, alpha);
        }
    }
}

void console_fill_rgb_round_rect_custom(uint32_t x, uint32_t y,
    uint32_t width, uint32_t height, uint32_t radius, uint32_t rgb,
    bool top_left, bool top_right, bool bottom_left, bool bottom_right) {

    if (!console.ready || x >= console.framebuffer.width ||
        y >= console.framebuffer.height ||
        width == 0U || height == 0U) return;

    if (width > 0xFFFFFFFFU - x) width = 0xFFFFFFFFU - x;
    if (height > 0xFFFFFFFFU - y) height = 0xFFFFFFFFU - y;

    if (radius > 32U) radius = 32U;
    if (radius > width / 2U) radius = width / 2U;
    if (radius > height / 2U) radius = height / 2U;

    if (radius == 0U || (!top_left && !top_right && !bottom_left && !bottom_right)) {
        console_fill_rgb_rect(x, y, width, height, rgb);
        return;
    }

    console_fill_rgb_rect(x + radius, y, width - 2U * radius, height, rgb);
    console_fill_rgb_rect(x, y + radius, radius, height - 2U * radius, rgb);
    console_fill_rgb_rect(x + width - radius, y + radius, radius, height - 2U * radius, rgb);

    for (uint32_t row = 0U; row < radius; row++) {
        for (uint32_t col = 0U; col < radius; col++) {
            uint32_t coverage = 0U;
            int32_t center = (int32_t)radius * 8;

            for (int32_t sy = 1; sy <= 7; sy += 2) {
                for (int32_t sx = 1; sx <= 7; sx += 2) {
                    int32_t dx = center - ((int32_t)col * 8 + sx);
                    int32_t dy = center - ((int32_t)row * 8 + sy);

                    if (dx * dx + dy * dy <= center * center)
                        coverage++;
                }
            }

            uint8_t alpha = (uint8_t)((coverage * 255U + 8U) / 16U);

            if (top_left)
                console_blend_rgb_pixel(x + col, y + row, rgb, alpha);

            if (top_right)
                console_blend_rgb_pixel(x + width - 1U - col, y + row, rgb, alpha);

            if (bottom_left)
                console_blend_rgb_pixel(x + col, y + height - 1U - row, rgb, alpha);

            if (bottom_right)
                console_blend_rgb_pixel(x + width - 1U - col,
                    y + height - 1U - row, rgb, alpha);
        }
    }

    if (!top_left)
        console_fill_rgb_rect(x, y, radius, radius, rgb);

    if (!top_right)
        console_fill_rgb_rect(x + width - radius, y, radius, radius, rgb);

    if (!bottom_left)
        console_fill_rgb_rect(x, y + height - radius, radius, radius, rgb);

    if (!bottom_right)
        console_fill_rgb_rect(x + width - radius, y + height - radius, radius, radius, rgb);
}

void console_set_rgb_clip(uint32_t x, uint32_t y, uint32_t width, uint32_t height) {
    rgb_clip_x = x;
    rgb_clip_y = y;
    rgb_clip_right = width > 0xFFFFFFFFU - x ? 0xFFFFFFFFU : x + width;
    rgb_clip_bottom = height > 0xFFFFFFFFU - y ? 0xFFFFFFFFU : y + height;
    rgb_clip_enabled = 1;
}

void console_reset_rgb_clip(void) {
    rgb_clip_enabled = 0;
}

int console_begin_buffering(void) {
    uint32_t size;
    if (!console.ready || draw_buffer != 0 || console.framebuffer.pitch == 0U
        || console.framebuffer.bytes_per_pixel > 4U
        || console.framebuffer.width > console.framebuffer.pitch / console.framebuffer.bytes_per_pixel
        || console.framebuffer.height > (0xFFFFFFFFU - 4095U) / console.framebuffer.pitch) {
        return -1;
    }
    size = console.framebuffer.pitch * console.framebuffer.height;
    draw_buffer_pages = (size + 4095U) / 4096U;
    draw_buffer = pmm_alloc_pages_below(draw_buffer_pages, 0x04000000ULL);
    if (draw_buffer == 0) {
        draw_buffer_pages = 0U;
        return -1;
    }
    return 0;
}

void console_present_rect(uint32_t x, uint32_t y, uint32_t width, uint32_t height) {
    uint32_t bytes;
    uint8_t* front = (uint8_t*)(uintptr_t)console.framebuffer.address;
    if (draw_buffer == 0 || x >= console.framebuffer.width || y >= console.framebuffer.height) return;
    if (width > console.framebuffer.width - x) width = console.framebuffer.width - x;
    if (height > console.framebuffer.height - y) height = console.framebuffer.height - y;
    bytes = width * console.framebuffer.bytes_per_pixel;
    for (uint32_t row = 0U; row < height; row++) {
        uint32_t offset = (y + row) * console.framebuffer.pitch + x * console.framebuffer.bytes_per_pixel;
        const uint8_t* source = draw_buffer + offset;
        volatile uint8_t* destination = front + offset;
        if ((((uintptr_t)source | (uintptr_t)destination | bytes) & 3U) == 0U) {
            const uint32_t* src = (const uint32_t*)source;
            volatile uint32_t* dst = (volatile uint32_t*)destination;
            for (uint32_t i = 0U; i < bytes / 4U; i++) dst[i] = src[i];
        } else {
            for (uint32_t i = 0U; i < bytes; i++) destination[i] = source[i];
        }
    }
}

void console_end_buffering(void) {
    if (draw_buffer != 0) {
        pmm_free_pages(draw_buffer, draw_buffer_pages);
        draw_buffer = 0;
        draw_buffer_pages = 0U;
    }
}

void console_tick(void) {
    if (console.ready) {
        console.blink_counter++;
        
        // Reset counter to prevent overflow and keep blinking stable
        // One full cycle is 2 * blink_period
        if (console.blink_counter >= 120U) {
            console.blink_counter = 0;
        }
        
        // Redraw cursor at new blink state
        console_erase_cursor();
        console_draw_cursor();
    }
}

int console_get_x(void) {
    return console.x;
}

int console_get_y(void) {
    return console.y;
}

uint32_t console_get_framebuffer_width(void) {
    return console.framebuffer.width;
}

uint32_t console_get_framebuffer_height(void) {
    return console.framebuffer.height;
}