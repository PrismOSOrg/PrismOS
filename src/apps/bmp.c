#include "apps/bmp.h"

static uint16_t read16(const uint8_t* p) {
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t read32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8)
        | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

int bmp_parse(const uint8_t* header, uint32_t header_size, uint32_t file_size, BmpImage* image) {
    uint32_t dib_size, width, height, bits, stride, offset, declared;
    uint8_t top_down;
    if (header == 0 || image == 0 || header_size < BMP_HEADER_SIZE || file_size < BMP_HEADER_SIZE
        || header[0] != 'B' || header[1] != 'M') return -1;
    declared = read32(header + 2U);
    offset = read32(header + 10U);
    dib_size = read32(header + 14U);
    width = read32(header + 18U);
    height = read32(header + 22U);
    bits = read16(header + 28U);
    if (dib_size < 40U || dib_size > file_size - 14U || offset < 14U + dib_size
        || offset > file_size || width == 0U || width > 8192U
        || height == 0U || height == 0x80000000U
        || read16(header + 26U) != 1U || (bits != 24U && bits != 32U)
        || read32(header + 30U) != 0U) return -1;
    top_down = (height & 0x80000000U) != 0U;
    if (top_down) height = 0U - height;
    if (height > 8192U) return -1;
    stride = (width * (bits / 8U) + 3U) & ~3U;
    if (height > (file_size - offset) / stride
        || (declared != 0U && (declared > file_size || declared < offset
            || height > (declared - offset) / stride))) return -1;
    *image = (BmpImage){width, height, stride, offset, (uint8_t)(bits / 8U), top_down};
    return 0;
}

uint32_t bmp_row_offset(const BmpImage* image, uint32_t y) {
    return image->pixel_offset + (image->top_down ? y : image->height - 1U - y) * image->stride;
}

uint32_t bmp_rgb(const uint8_t* pixel) {
    return ((uint32_t)pixel[2] << 16) | ((uint32_t)pixel[1] << 8) | pixel[0];
}
