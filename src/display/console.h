#ifndef PRISMOS_CONSOLE_H
#define PRISMOS_CONSOLE_H

#include <stdbool.h>
#include <stdint.h>

typedef enum
{
    COLOR_BLACK = 0,
    COLOR_BLUE = 1,
    COLOR_GREEN = 2,
    COLOR_CYAN = 3,
    COLOR_RED = 4,
    COLOR_MAGENTA = 5,
    COLOR_BROWN = 6,
    COLOR_LIGHT_GRAY = 7,
    COLOR_DARK_GRAY = 8,
    COLOR_LIGHT_BLUE = 9,
    COLOR_LIGHT_GREEN = 10,
    COLOR_LIGHT_CYAN = 11,
    COLOR_LIGHT_RED = 12,
    COLOR_LIGHT_MAGENTA = 13,
    COLOR_YELLOW = 14,
    COLOR_WHITE = 15,
} VGA_Color;

typedef struct
{
    uint64_t address;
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
} FramebufferInfo;

void console_init(const FramebufferInfo *framebuffer);
void console_get_framebuffer(FramebufferInfo *framebuffer);
int console_resize_buffered(const FramebufferInfo *framebuffer);

void console_clear(void);
void console_clear_row(int row);
void console_write_char(char c);
void console_write(const char *str);
void console_writeln(const char *str);
void console_write_uint(unsigned int value);
void console_set_fg_color(VGA_Color color);
void console_set_bg_color(VGA_Color color);
void console_set_color(VGA_Color fg, VGA_Color bg);
void console_set_cursor_visible(int visible);
void console_set_cursor(int x, int y);
void console_draw_pixel(int x, int y, VGA_Color color);
void console_draw_rgb_pixel(uint32_t x, uint32_t y, uint32_t rgb);
/* Draw a tightly packed 0x00RRGGBB image at the origin. */
void console_blit_rgb(const uint32_t* pixels, uint32_t width, uint32_t height);
void console_blend_rgb_pixel(uint32_t x, uint32_t y, uint32_t rgb, uint8_t alpha);
void console_invert_pixel(uint32_t x, uint32_t y);
void console_fill_rgb_rect(uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t rgb);
/* Rounded corners use a radius of at most 32 pixels. */
void console_fill_rgb_round_rect(uint32_t x, uint32_t y, uint32_t width, uint32_t height,
                                 uint32_t radius, uint32_t rgb);
void console_fill_rgb_round_rect_custom(uint32_t x, uint32_t y,
                                        uint32_t width, uint32_t height, uint32_t radius, uint32_t rgb,
                                        bool top_left, bool top_right, bool bottom_left, bool bottom_right);
void console_set_rgb_clip(uint32_t x, uint32_t y, uint32_t width, uint32_t height);
void console_reset_rgb_clip(void);
/* Route drawing to an off-screen buffer until console_end_buffering(). */
int console_begin_buffering(void);
void console_present_rect(uint32_t x, uint32_t y, uint32_t width, uint32_t height);
void console_end_buffering(void);
void console_tick(void);
int console_get_x(void);
int console_get_y(void);
uint32_t console_get_framebuffer_width(void);
uint32_t console_get_framebuffer_height(void);

#endif