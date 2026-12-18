#include "display/console.h"

#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static int allocations, frees, fail_allocation;

uint32_t psf_font_get_width(void) { return 8U; }
uint32_t psf_font_get_height(void) { return 16U; }
const uint8_t* psf_font_get_glyph(uint32_t codepoint) {
    static const uint8_t glyph[16] = {0};
    (void)codepoint;
    return glyph;
}

void* pmm_alloc_pages_below(size_t count, uint64_t limit) {
    assert(limit == 0x04000000ULL);
    if (fail_allocation) return 0;
    allocations++;
    return calloc(count, 4096U);
}

void pmm_free_pages(void* address, size_t count) {
    assert(count > 0U);
    frees++;
    free(address);
}

static void check_format(uint8_t bpp, uint32_t pitch) {
    uint8_t framebuffer[24U * 132U];
    uint8_t saved[sizeof(framebuffer)];
    FramebufferInfo info = {(uintptr_t)framebuffer, 32U, 24U, pitch, bpp,
        16U, 8U, 8U, 8U, 0U, 8U};
    memset(framebuffer, 0xA5, sizeof(framebuffer));
    console_init(&info);
    console_set_cursor_visible(0);
    memcpy(saved, framebuffer, sizeof(framebuffer));
    assert(console_begin_buffering() == 0);
    assert(console_begin_buffering() == -1);
    console_fill_rgb_rect(0U, 0U, 32U, 24U, 0x123456U);
    assert(memcmp(framebuffer, saved, sizeof(framebuffer)) == 0);
    console_present_rect(3U, 4U, 4U, 2U);
    for (uint32_t y = 0U; y < 24U; y++) {
        for (uint32_t x = 0U; x < 32U; x++) {
            uint32_t offset = y * pitch + x * bpp;
            if (x >= 3U && x < 7U && y >= 4U && y < 6U) {
                assert(framebuffer[offset] == 0x56U);
                assert(framebuffer[offset + 1U] == 0x34U);
                assert(framebuffer[offset + 2U] == 0x12U);
            } else assert(memcmp(framebuffer + offset, saved + offset, bpp) == 0);
        }
    }
    console_invert_pixel(3U, 4U);
    console_present_rect(3U, 4U, 1U, 1U);
    assert(framebuffer[4U * pitch + 3U * bpp] == (uint8_t)(0x56U ^ 0xFFU));
    console_present_rect(31U, 23U, 100U, 100U);
    assert(framebuffer[23U * pitch + 31U * bpp] == 0x56U);
    assert(framebuffer[23U * pitch + 32U * bpp] == saved[23U * pitch + 32U * bpp]);
    console_end_buffering();
    console_end_buffering();
    assert(allocations == frees);
}

static void check_resize(void) {
    uint8_t first[32U * 24U * 4U], second[48U * 30U * 4U];
    FramebufferInfo info = {(uintptr_t)first, 32U, 24U, 128U, 4U,
        16U, 8U, 8U, 8U, 0U, 8U};
    FramebufferInfo changed = {(uintptr_t)second, 48U, 30U, 192U, 4U,
        16U, 8U, 8U, 8U, 0U, 8U};
    console_init(&info);
    assert(console_begin_buffering() == 0);
    fail_allocation = 1;
    assert(console_resize_buffered(&changed) == -1);
    assert(console_get_framebuffer_width() == 32U);
    fail_allocation = 0;
    assert(console_resize_buffered(&changed) == 0);
    assert(console_get_framebuffer_width() == 48U);
    assert(console_get_framebuffer_height() == 30U);
    console_fill_rgb_rect(47U, 29U, 1U, 1U, 0x123456U);
    console_present_rect(47U, 29U, 1U, 1U);
    assert(second[29U * 192U + 47U * 4U] == 0x56U);
    console_end_buffering();
    assert(allocations == frees);
}

static void check_full_hd_columns(void) {
    uint8_t* framebuffer = calloc(1920U * 1080U, 4U);
    FramebufferInfo info = {(uintptr_t)framebuffer, 1920U, 1080U, 1920U * 4U, 4U,
        16U, 8U, 8U, 8U, 0U, 8U};
    assert(framebuffer != 0);
    console_init(&info);
    console_set_cursor_visible(0);
    for (uint32_t i = 0U; i < 239U; i++) console_write_char('A');
    assert(console_get_x() == 239 && console_get_y() == 0);
    console_write_char('A');
    assert(console_get_x() == 0 && console_get_y() == 1);
    free(framebuffer);
}

static void check_blending(uint8_t bpp) {
    uint8_t framebuffer[16U * 40U];
    uint32_t pitch = 8U * bpp;
    FramebufferInfo info = {(uintptr_t)framebuffer, 8U, 16U, pitch, bpp,
        16U, 8U, 8U, 8U, 0U, 8U};
    console_init(&info);
    console_set_cursor_visible(0);
    assert(console_begin_buffering() == 0);
    console_fill_rgb_rect(0U, 0U, 8U, 16U, 0x0000FFU);
    console_blend_rgb_pixel(1U, 0U, 0xFFFFFFU, 128U);
    console_blend_rgb_pixel(2U, 0U, 0xFFFFFFU, 0U);
    console_blend_rgb_pixel(3U, 0U, 0x123456U, 255U);
    console_set_rgb_clip(4U, 0U, 1U, 1U);
    console_blend_rgb_pixel(5U, 0U, 0xFFFFFFU, 128U);
    console_reset_rgb_clip();
    assert(framebuffer[1U * bpp] == 0U && framebuffer[1U * bpp + 1U] == 0U
        && framebuffer[1U * bpp + 2U] == 0U);
    console_present_rect(0U, 0U, 8U, 16U);
    assert(framebuffer[1U * bpp] == 255U && framebuffer[1U * bpp + 1U] == 128U
        && framebuffer[1U * bpp + 2U] == 128U);
    assert(framebuffer[2U * bpp] == 255U && framebuffer[2U * bpp + 1U] == 0U
        && framebuffer[2U * bpp + 2U] == 0U);
    assert(framebuffer[3U * bpp] == 0x56U && framebuffer[3U * bpp + 1U] == 0x34U
        && framebuffer[3U * bpp + 2U] == 0x12U);
    assert(framebuffer[5U * bpp] == 255U && framebuffer[5U * bpp + 1U] == 0U);
    console_end_buffering();
}

static void check_blending_rgb565(void) {
    uint16_t framebuffer[8U * 16U];
    FramebufferInfo info = {(uintptr_t)framebuffer, 8U, 16U, 16U, 2U,
        11U, 5U, 5U, 6U, 0U, 5U};
    console_init(&info);
    console_set_cursor_visible(0);
    console_fill_rgb_rect(0U, 0U, 8U, 16U, 0x0000FFU);
    console_blend_rgb_pixel(0U, 0U, 0xFFFFFFU, 128U);
    assert(framebuffer[0] == 0x841FU);
}

static void check_blit(uint8_t bpp) {
    uint8_t framebuffer[16U * 8U * 4U] = {0};
    uint32_t image[4] = {0xFF123456U, 0x00ABCDEFU, 0x00010203U, 0x00FEDCBAU};
    FramebufferInfo info = {(uintptr_t)framebuffer, 8U, 16U, 8U * bpp, bpp,
        16U, 8U, 8U, 8U, 0U, 8U};
    console_init(&info);
    console_set_cursor_visible(0);
    console_blit_rgb(image, 2U, 2U);
    assert(framebuffer[0] == 0x56U && framebuffer[1] == 0x34U && framebuffer[2] == 0x12U);
    assert(framebuffer[bpp] == 0xEFU && framebuffer[bpp + 1U] == 0xCDU);
    assert(framebuffer[8U * bpp] == 0x03U && framebuffer[8U * bpp + 2U] == 0x01U);
    if (bpp == 4U) assert(framebuffer[3] == 0U);
    console_set_rgb_clip(1U, 0U, 1U, 1U);
    image[0] = image[1] = 0xFFFFFFFFU;
    console_blit_rgb(image, 2U, 2U);
    console_reset_rgb_clip();
    assert(framebuffer[0] == 0x56U && framebuffer[bpp] == 0xFFU);
}

static void check_blit_rgb565(void) {
    uint16_t framebuffer[8U * 16U] = {0};
    uint32_t pixels[] = {0xFF0000U, 0x00FF00U, 0x0000FFU};
    FramebufferInfo info = {(uintptr_t)framebuffer, 8U, 16U, 16U, 2U,
        11U, 5U, 5U, 6U, 0U, 5U};
    console_init(&info);
    console_set_cursor_visible(0);
    console_blit_rgb(pixels, 3U, 1U);
    assert(framebuffer[0] == 0xF800U && framebuffer[1] == 0x07E0U
        && framebuffer[2] == 0x001FU);
}

static void check_rounded_rect(void) {
    uint32_t framebuffer[20U * 16U];
    uint32_t corner_reference;
    FramebufferInfo info = {(uintptr_t)framebuffer, 20U, 16U, 80U, 4U,
        16U, 8U, 8U, 8U, 0U, 8U};
    int partial = 0;
    console_init(&info);
    console_set_cursor_visible(0);
    console_fill_rgb_rect(0U, 0U, 20U, 16U, 0x112233U);
    console_fill_rgb_round_rect(1U, 1U, 14U, 12U, 4U, 0xFFFFFFU);
    assert(framebuffer[1U * 20U + 1U] == 0x112233U);
    assert(framebuffer[6U * 20U + 7U] == 0xFFFFFFU);
    for (uint32_t y = 0U; y < 4U; y++) {
        for (uint32_t x = 0U; x < 4U; x++) {
            uint32_t color = framebuffer[(1U + y) * 20U + 1U + x];
            assert(color == framebuffer[(1U + y) * 20U + 14U - x]);
            assert(color == framebuffer[(12U - y) * 20U + 1U + x]);
            if (color != 0x112233U && color != 0xFFFFFFU) partial = 1;
        }
    }
    assert(partial);
    corner_reference = framebuffer[2U * 20U + 2U];
    console_fill_rgb_rect(0U, 0U, 20U, 16U, 0x112233U);
    console_set_rgb_clip(5U, 3U, 4U, 4U);
    console_fill_rgb_round_rect(1U, 1U, 14U, 12U, 4U, 0xFFFFFFU);
    console_reset_rgb_clip();
    assert(framebuffer[3U * 20U + 5U] == 0xFFFFFFU);
    assert(framebuffer[3U * 20U + 4U] == 0x112233U);
    assert(framebuffer[7U * 20U + 5U] == 0x112233U);
    console_fill_rgb_rect(0U, 0U, 20U, 16U, 0x112233U);
    console_fill_rgb_round_rect(18U, 14U, 14U, 12U, 4U, 0xFFFFFFU);
    assert(framebuffer[15U * 20U + 19U] == corner_reference);
    console_fill_rgb_round_rect(0U, 0U, 1U, 1U, 32U, 0xFFFFFFU);
    assert(framebuffer[0] == 0xFFFFFFU);
    console_fill_rgb_round_rect(0xFFFFFFFFU, 0U, 10U, 10U, 4U, 0xFFFFFFU);
    assert(framebuffer[1] == 0x112233U);
}

int main(void) {
    check_format(4U, 132U);
    check_format(3U, 97U);
    fail_allocation = 1;
    assert(console_begin_buffering() == -1);
    assert(allocations == frees);
    fail_allocation = 0;
    check_resize();
    check_full_hd_columns();
    check_blending(3U);
    check_blending(4U);
    check_blending_rgb565();
    check_blit(3U);
    check_blit(4U);
    check_blit_rgb565();
    check_rounded_rect();
    return 0;
}
