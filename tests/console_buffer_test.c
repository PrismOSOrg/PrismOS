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

int main(void) {
    check_format(4U, 132U);
    check_format(3U, 97U);
    fail_allocation = 1;
    assert(console_begin_buffering() == -1);
    assert(allocations == frees);
    fail_allocation = 0;
    check_resize();
    check_full_hd_columns();
    return 0;
}
