#include "display/ttf_font.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WIDTH 800U
#define HEIGHT 120U
#define BACKGROUND 0x180A0EU

static uint32_t pixels[HEIGHT][WIDTH];
static uint32_t reference[HEIGHT][WIDTH];

void console_blend_rgb_pixel(uint32_t x, uint32_t y, uint32_t rgb, uint8_t alpha) {
    uint32_t result = 0U;
    if (x >= WIDTH || y >= HEIGHT) return;
    for (uint32_t shift = 0U; shift < 24U; shift += 8U) {
        uint32_t foreground = (rgb >> shift) & 255U;
        uint32_t background = (pixels[y][x] >> shift) & 255U;
        result |= ((foreground * alpha + background * (255U - alpha) + 127U) / 255U) << shift;
    }
    pixels[y][x] = result;
}

static void fill_pixels(uint32_t color) {
    for (uint32_t y = 0U; y < HEIGHT; y++) {
        for (uint32_t x = 0U; x < WIDTH; x++) pixels[y][x] = color;
    }
}

static void clear_pixels(void) {
    fill_pixels(BACKGROUND);
}

int main(int argc, char** argv) {
    assert(argc == 2);
    FILE* file = fopen(argv[1], "rb");
    assert(file != NULL);
    assert(fseek(file, 0, SEEK_END) == 0);
    long length = ftell(file);
    assert(length > 0);
    rewind(file);
    uint8_t* data = malloc((size_t)length);
    assert(data != NULL && fread(data, 1, (size_t)length, file) == (size_t)length);
    fclose(file);

    TtfFont font = {0};
    assert(ttf_font_init(&font, data, (uint32_t)length) == 0);
    clear_pixels();
    assert(ttf_font_draw_text(&font, "PrismOS Desktop", 24, 0, 32, 0xFFFFFFU) == 0);
    assert(ttf_font_draw_text(&font, "TrueType - Roboto Regular", 24, 44, 20, 0xFFFFFFU) == 0);
    unsigned int filled = 0U, antialiased = 0U;
    for (uint32_t y = 0U; y < HEIGHT; y++) {
        for (uint32_t x = 0U; x < WIDTH; x++) {
            if (pixels[y][x] != BACKGROUND) filled++;
            if (pixels[y][x] != BACKGROUND && pixels[y][x] != 0xFFFFFFU) antialiased++;
        }
    }
    assert(filled > 500U && antialiased > 0U);
    for (uint32_t size = 12U; size <= 16U; size += 2U) {
        clear_pixels();
        assert(ttf_font_draw_text(&font, "Cache: Task 42", 2, 0, size, 0x93BAF0U) == 0);
        memcpy(reference, pixels, sizeof(pixels));
        clear_pixels();
        assert(ttf_font_draw_text(&font, "Cache: Task 42", 2, 0, size, 0x93BAF0U) == 0);
        assert(memcmp(reference, pixels, sizeof(pixels)) == 0);
        clear_pixels();
        assert(ttf_font_draw_text(&font, "Cache: Task 42", 2, 0, size, 0xFAE0A1U) == 0);
        memcpy(reference, pixels, sizeof(pixels));
        assert(ttf_font_init(&font, data, (uint32_t)length) == 0);
        clear_pixels();
        assert(ttf_font_draw_text(&font, "Cache: Task 42", 2, 0, size, 0xFAE0A1U) == 0);
        assert(memcmp(reference, pixels, sizeof(pixels)) == 0);
    }
    for (unsigned char c = 32U; c < 127U; c++) {
        char text[] = {(char)c, '\0'};
        if (ttf_font_draw_text(&font, text, 0, 0, 20, 0xFFFFFFU) != 0) {
            fprintf(stderr, "Unsupported Roboto ASCII character: %c\n", c);
            return 1;
        }
    }

    clear_pixels();
    assert(ttf_font_draw_text(&font, "O", 24, 0, 48, 0xFFFFFFU) == 0);
    uint32_t left = WIDTH, right = 0U, top = HEIGHT, bottom = 0U;
    for (uint32_t y = 0U; y < HEIGHT; y++) {
        for (uint32_t x = 0U; x < WIDTH; x++) {
            if (pixels[y][x] == BACKGROUND) continue;
            if (x < left) left = x;
            if (x > right) right = x;
            if (y < top) top = y;
            if (y > bottom) bottom = y;
        }
    }
    assert(left < right && top < bottom);
    assert(pixels[(top + bottom) / 2U][(left + right) / 2U] == BACKGROUND);

    clear_pixels();
    assert(ttf_font_draw_text(&font, ":", 24, 0, 48, 0xFFFFFFU) == 0);
    int runs = 0, previous = 0;
    for (uint32_t y = 0U; y < HEIGHT; y++) {
        int present = 0;
        for (uint32_t x = 0U; x < WIDTH; x++) {
            if (pixels[y][x] != BACKGROUND) present = 1;
        }
        if (present && !previous) runs++;
        previous = present;
    }
    assert(runs == 2);
    clear_pixels();
    assert(ttf_font_draw_text(&font, "\xC3\xA9", 24, 0, 32, 0xFFFFFFU) == 0);
    memcpy(reference, pixels, sizeof(pixels));
    clear_pixels();
    assert(ttf_font_draw_codepoint(&font, 0xE9U, 24, 0, 32, 0xFFFFFFU) == 0);
    assert(memcmp(reference, pixels, sizeof(pixels)) == 0);
    clear_pixels();
    assert(ttf_font_draw_codepoint(&font, 0xE9U, 24, 0, 14, 0xFFFFFFU) == 0);
    memcpy(reference, pixels, sizeof(pixels));
    clear_pixels();
    assert(ttf_font_draw_codepoint(&font, 0xE9U, 24, 0, 14, 0xFFFFFFU) == 0);
    assert(memcmp(reference, pixels, sizeof(pixels)) == 0);
    assert(ttf_font_draw_text(&font, "\xC3", 0, 0, 32, 0xFFFFFFU) == -1);
    assert(ttf_font_draw_text(&font, "\xC0\xAF", 0, 0, 32, 0xFFFFFFU) == -1);
    assert(ttf_font_draw_text(&font, "\xED\xA0\x80", 0, 0, 32, 0xFFFFFFU) == -1);
    assert(ttf_font_draw_text(&font, "\xF0\x9F\x98\x80", 0, 0, 32, 0xFFFFFFU) == -1);
    assert(ttf_font_draw_codepoint(&font, 0x110000U, 0, 0, 32, 0xFFFFFFU) == -1);
    assert(ttf_font_draw_text(&font, "A", 0, 0, 0, 0xFFFFFFU) == -1);

    {
        uint8_t levels[256] = {0};
        uint32_t distinct = 0U, edge_x = WIDTH, edge_y = HEIGHT;
        fill_pixels(0U);
        assert(ttf_font_draw_text(&font, "S", 24, 0, 16, 0xFFFFFFU) == 0);
        for (uint32_t y = 0U; y < HEIGHT; y++) {
            for (uint32_t x = 0U; x < WIDTH; x++) {
                uint32_t value = pixels[y][x] & 255U;
                if (!levels[value]) { levels[value] = 1U; distinct++; }
                if (value > 0U && value < 255U) { edge_x = x; edge_y = y; }
            }
        }
        assert(distinct > 5U && edge_x < WIDTH && edge_y < HEIGHT);
        uint32_t edge = pixels[edge_y][edge_x] & 255U;
        fill_pixels(0x0000FFU);
        assert(ttf_font_draw_text(&font, "S", 24, 0, 16, 0xFFFFFFU) == 0);
        assert(pixels[edge_y][edge_x] == (edge << 16 | edge << 8 | 255U));
    }

    TtfFont invalid = {0};
    assert(ttf_font_init(&invalid, data, 11U) == -1);
    for (uint32_t size = 0U; size < (uint32_t)length; size += 997U) {
        if (ttf_font_init(&invalid, data, size) == 0) {
            assert(ttf_font_draw_text(&invalid, "Desktop: 42", 0, 0, 20, 0xFFFFFFU) == 0);
        }
    }
    uint8_t* broken = malloc((size_t)length);
    assert(broken != NULL);
    memcpy(broken, data, (size_t)length);
    broken[0] = 0xFFU;
    assert(ttf_font_init(&invalid, broken, (uint32_t)length) == -1);
    free(broken);
    free(data);
    puts("TrueType renderer tests passed");
    return 0;
}
