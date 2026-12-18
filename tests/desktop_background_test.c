#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "apps/desktop_background.h"
#include "host_pmm_stub.h"

static uint8_t bmp[78], saved[256];
static uint32_t saved_size;
static int image_available = 1, save_fails;
static uint32_t drawn[64], drawn_width, drawn_height;

void log_write(const char* level, const char* file, int line, const char* message) {
    (void)level; (void)file; (void)line; (void)message;
}

int vfs_normalize_path(const char* cwd, const char* input, char* out, uint32_t capacity) {
    (void)cwd;
    if (input[0] != '/' || strlen(input) + 1U > capacity) return -1;
    strcpy(out, input);
    return 0;
}

int vfs_path_is_dir(const char* path, int* is_directory) {
    if (strcmp(path, "/DATA/BACKGRND.DAT") != 0 || saved_size == 0U) return -1;
    *is_directory = 0;
    return 0;
}

int vfs_read_file_segment(const char* path, uint32_t offset, char* out,
    uint32_t capacity, uint32_t* size, uint32_t* total) {
    const uint8_t* source;
    if (strcmp(path, "/PIC.BMP") == 0 && image_available) {
        source = bmp;
        *total = sizeof(bmp);
    } else if (strcmp(path, "/DATA/BACKGRND.DAT") == 0 && saved_size != 0U) {
        source = saved;
        *total = saved_size;
    } else return -1;
    if (offset > *total) return -1;
    *size = *total - offset < capacity ? *total - offset : capacity;
    memcpy(out, source + offset, *size);
    return 0;
}

int vfs_read_file(const char* path, char* out, uint32_t capacity, uint32_t* size) {
    if (strcmp(path, "/PIC.BMP") != 0 || !image_available || capacity <= sizeof(bmp)) return -1;
    memcpy(out, bmp, sizeof(bmp));
    out[sizeof(bmp)] = '\0';
    *size = sizeof(bmp);
    return 0;
}

int vfs_replace_file(const char* path, const char* data, uint32_t size, int overwrite) {
    assert(strcmp(path, "/DATA/BACKGRND.DAT") == 0 && overwrite == 1 && size <= sizeof(saved));
    if (save_fails) return -1;
    memcpy(saved, data, size);
    saved_size = size;
    return 0;
}

void console_fill_rgb_rect(uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t rgb) {
    assert(x == 0U && y == 0U && width * height <= 64U);
    drawn_width = width; drawn_height = height;
    for (uint32_t i = 0U; i < width * height; i++) drawn[i] = rgb;
}

void console_blit_rgb(const uint32_t* pixels, uint32_t width, uint32_t height) {
    assert(width * height <= 64U);
    drawn_width = width; drawn_height = height;
    memcpy(drawn, pixels, width * height * sizeof(*pixels));
}

void console_draw_rgb_pixel(uint32_t x, uint32_t y, uint32_t rgb) {
    assert(x < drawn_width && y < drawn_height);
    drawn[y * drawn_width + x] = rgb;
}

static void put32(uint32_t offset, uint32_t value) {
    for (uint32_t i = 0U; i < 4U; i++) bmp[offset + i] = (uint8_t)(value >> (8U * i));
}

static void make_bmp(void) {
    memset(bmp, 0, sizeof(bmp));
    bmp[0] = 'B'; bmp[1] = 'M';
    put32(2U, sizeof(bmp)); put32(10U, 54U); put32(14U, 40U);
    put32(18U, 3U); put32(22U, 2U);
    bmp[26] = 1U; bmp[28] = 24U;
    /* Bottom row: cyan, magenta, yellow. Top row: red, green, blue. */
    const uint8_t pixels[] = {
        255U, 255U, 0U, 255U, 0U, 255U, 0U, 255U, 255U, 0U, 0U, 0U,
        0U, 0U, 255U, 0U, 255U, 0U, 255U, 0U, 0U, 0U, 0U, 0U
    };
    memcpy(bmp + 54U, pixels, sizeof(pixels));
}

int main(void) {
    DesktopBackground bg, restored;
    GuiBackground color = {GUI_BACKGROUND_COLOR, 0x123456U, ""};
    GuiBackground image = {GUI_BACKGROUND_IMAGE, 0x123456U, "/PIC.BMP"};
    make_bmp();
    desktop_background_init(&bg);
    assert(desktop_background_load(&bg, 4U, 4U) == 1);
    assert(desktop_background_set(&bg, &color, 4U, 4U) == 0);
    desktop_background_draw(&bg, 4U, 4U);
    assert(drawn[0] == 0x123456U && drawn[15] == 0x123456U);
    desktop_background_init(&restored);
    assert(desktop_background_load(&restored, 4U, 4U) == 0);
    assert(restored.setting.color == 0x123456U && restored.pixels == 0);
    desktop_background_destroy(&restored);

    GuiBackground invalid = {GUI_BACKGROUND_COLOR, 0x1000000U, ""};
    assert(desktop_background_set(&bg, &invalid, 4U, 4U) == -1);
    invalid.mode = GUI_BACKGROUND_IMAGE;
    invalid.color = 0U;
    memset(invalid.path, 'A', sizeof(invalid.path));
    assert(desktop_background_set(&bg, &invalid, 4U, 4U) == -1);
    assert(bg.setting.color == 0x123456U && pmm_live_allocations == 0U);
    pmm_fail_after = 0;
    assert(desktop_background_set(&bg, &image, 4U, 4U) == -1);
    assert(bg.setting.mode == GUI_BACKGROUND_COLOR && pmm_live_allocations == 0U);
    pmm_fail_after = 1;
    assert(desktop_background_set(&bg, &image, 4U, 4U) == -1);
    assert(pmm_live_allocations == 0U);
    pmm_fail_after = -1;
    save_fails = 1;
    assert(desktop_background_set(&bg, &image, 4U, 4U) == -1);
    assert(bg.setting.mode == GUI_BACKGROUND_COLOR && pmm_live_allocations == 0U);
    save_fails = 0;
    assert(desktop_background_set(&bg, &image, 4U, 4U) == 0);
    desktop_background_draw(&bg, 4U, 4U);
    assert(drawn[0] == 0xFF0000U && drawn[3] == 0x00FF00U);
    assert(drawn[12] == 0x00FFFFU && drawn[15] == 0xFF00FFU);
    assert(pmm_live_allocations == 1U);

    desktop_background_init(&restored);
    assert(desktop_background_load(&restored, 4U, 4U) == 0);
    assert(restored.setting.mode == GUI_BACKGROUND_IMAGE && restored.pixels[0] == 0xFF0000U);
    assert(desktop_background_resize(&restored, 2U, 4U) == 0);
    assert(restored.width == 2U && restored.height == 4U);
    image_available = 0;
    assert(desktop_background_resize(&restored, 4U, 2U) == -1);
    drawn_width = 4U; drawn_height = 2U;
    desktop_background_draw(&restored, 4U, 2U);
    assert(drawn[0] == 0x00FF00U && drawn[4] == 0xFF00FFU);
    desktop_background_destroy(&restored);
    desktop_background_init(&restored);
    assert(desktop_background_load(&restored, 4U, 4U) == -1);
    assert(restored.setting.mode == GUI_BACKGROUND_COLOR && restored.pixels == 0);
    image_available = 1;
    bmp[0] = 'X';
    assert(desktop_background_set(&bg, &image, 4U, 4U) == -1);
    assert(bg.setting.mode == GUI_BACKGROUND_IMAGE && bg.pixels != 0);
    desktop_background_destroy(&bg);
    desktop_background_destroy(&restored);
    assert(pmm_live_allocations == 0U);
    return 0;
}
