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

void console_draw_rgb_pixel(uint32_t x, uint32_t y, uint32_t rgb) {
    if (x < WIDTH && y < HEIGHT) pixels[y][x] = rgb;
}

static void clear_pixels(void) {
    for (uint32_t y = 0U; y < HEIGHT; y++) {
        for (uint32_t x = 0U; x < WIDTH; x++) pixels[y][x] = BACKGROUND;
    }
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
    assert(ttf_font_draw_text(&font, "PrismOS Debug UI", 24, 0, 32, 0xFFFFFFU, BACKGROUND) == 0);
    assert(ttf_font_draw_text(&font, "TrueType - Roboto Regular", 24, 44, 20, 0xFFFFFFU, BACKGROUND) == 0);
    unsigned int filled = 0U, antialiased = 0U;
    for (uint32_t y = 0U; y < HEIGHT; y++) {
        for (uint32_t x = 0U; x < WIDTH; x++) {
            if (pixels[y][x] != BACKGROUND) filled++;
            if (pixels[y][x] != BACKGROUND && pixels[y][x] != 0xFFFFFFU) antialiased++;
        }
    }
    assert(filled > 500U && antialiased > 0U);
    for (uint32_t size = 14U; size <= 16U; size += 2U) {
        clear_pixels();
        assert(ttf_font_draw_text(&font, "Cache: Task 42", 2, 0, size, 0x93BAF0U, BACKGROUND) == 0);
        memcpy(reference, pixels, sizeof(pixels));
        clear_pixels();
        assert(ttf_font_draw_text(&font, "Cache: Task 42", 2, 0, size, 0x93BAF0U, BACKGROUND) == 0);
        assert(memcmp(reference, pixels, sizeof(pixels)) == 0);
        clear_pixels();
        assert(ttf_font_draw_text(&font, "Cache: Task 42", 2, 0, size, 0xFAE0A1U, BACKGROUND) == 0);
        memcpy(reference, pixels, sizeof(pixels));
        assert(ttf_font_init(&font, data, (uint32_t)length) == 0);
        clear_pixels();
        assert(ttf_font_draw_text(&font, "Cache: Task 42", 2, 0, size, 0xFAE0A1U, BACKGROUND) == 0);
        assert(memcmp(reference, pixels, sizeof(pixels)) == 0);
    }
    for (unsigned char c = 32U; c < 127U; c++) {
        char text[] = {(char)c, '\0'};
        if (ttf_font_draw_text(&font, text, 0, 0, 20, 0xFFFFFFU, BACKGROUND) != 0) {
            fprintf(stderr, "Unsupported Roboto ASCII character: %c\n", c);
            return 1;
        }
    }

    clear_pixels();
    assert(ttf_font_draw_text(&font, "O", 24, 0, 48, 0xFFFFFFU, BACKGROUND) == 0);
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
    assert(ttf_font_draw_text(&font, ":", 24, 0, 48, 0xFFFFFFU, BACKGROUND) == 0);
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
    assert(ttf_font_draw_text(&font, "\xC3\xA9", 0, 0, 32, 0xFFFFFFU, BACKGROUND) == -1);
    assert(ttf_font_draw_text(&font, "A", 0, 0, 0, 0xFFFFFFU, BACKGROUND) == -1);

    TtfFont invalid = {0};
    assert(ttf_font_init(&invalid, data, 11U) == -1);
    for (uint32_t size = 0U; size < (uint32_t)length; size += 997U) {
        if (ttf_font_init(&invalid, data, size) == 0) {
            assert(ttf_font_draw_text(&invalid, "Debug UI: 42", 0, 0, 20, 0xFFFFFFU, BACKGROUND) == 0);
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
