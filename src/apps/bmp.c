#include "apps/bmp.h"

static uint16_t read16(const uint8_t* p) {
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t read32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8)
        | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int valid_mask(uint32_t mask, uint16_t bits) {
    uint32_t value = mask;
    if (mask == 0U || (bits < 32U && (mask >> bits) != 0U)) return 0;
    while ((value & 1U) == 0U) value >>= 1;
    return value <= 0xFFFFU && (value & (value + 1U)) == 0U;
}

int bmp_parse(const uint8_t* header, uint32_t header_size, uint32_t file_size, BmpImage* image) {
    uint32_t dib_size, width, height, bits, stride, offset, declared;
    uint32_t compression, palette_start, palette_count, colors_used;
    uint8_t top_down;
    if (header == 0 || image == 0 || header_size < BMP_HEADER_SIZE || file_size < BMP_HEADER_SIZE
        || header[0] != 'B' || header[1] != 'M') return -1;
    declared = read32(header + 2U);
    offset = read32(header + 10U);
    dib_size = read32(header + 14U);
    width = read32(header + 18U);
    height = read32(header + 22U);
    bits = read16(header + 28U);
    compression = read32(header + 30U);
    colors_used = read32(header + 46U);
    if (dib_size < 40U || dib_size > file_size - 14U || offset < 14U + dib_size
        || offset > file_size || width == 0U || width > 8192U
        || height == 0U || height == 0x80000000U
        || read16(header + 26U) != 1U
        || (bits != 1U && bits != 4U && bits != 8U && bits != 16U
            && bits != 24U && bits != 32U)
        || (compression != 0U && compression != 3U && compression != 6U)
        || ((compression == 3U || compression == 6U) && bits != 16U && bits != 32U)
        || (compression == 6U && bits != 32U)) return -1;
    top_down = (height & 0x80000000U) != 0U;
    if (top_down) height = 0U - height;
    if (height > 8192U) return -1;
    stride = ((width * bits + 31U) / 32U) * 4U;
    if (height > (file_size - offset) / stride
        || (declared != 0U && (declared > file_size || declared < offset
            || height > (declared - offset) / stride))) return -1;
    image->width = width;
    image->height = height;
    image->stride = stride;
    image->pixel_offset = offset;
    image->bits_per_pixel = (uint16_t)bits;
    image->bytes_per_pixel = (uint8_t)((bits + 7U) / 8U);
    image->top_down = top_down;
    image->compression = (uint8_t)compression;
    image->palette_count = 0U;
    image->red_mask = 0U;
    image->green_mask = 0U;
    image->blue_mask = 0U;

    if (compression == 3U || compression == 6U) {
        uint32_t mask_end = compression == 6U ? 70U : 66U;
        if (header_size < mask_end || (dib_size != 40U && dib_size < 52U)) return -1;
        image->red_mask = read32(header + 54U);
        image->green_mask = read32(header + 58U);
        image->blue_mask = read32(header + 62U);
        if (!valid_mask(image->red_mask, image->bits_per_pixel)
            || !valid_mask(image->green_mask, image->bits_per_pixel)
            || !valid_mask(image->blue_mask, image->bits_per_pixel)
            || (image->red_mask & image->green_mask) != 0U
            || (image->red_mask & image->blue_mask) != 0U
            || (image->green_mask & image->blue_mask) != 0U) return -1;
        if (compression == 6U) {
            uint32_t alpha_mask = read32(header + 66U);
            if (!valid_mask(alpha_mask, image->bits_per_pixel)
                || (alpha_mask & image->red_mask) != 0U
                || (alpha_mask & image->green_mask) != 0U
                || (alpha_mask & image->blue_mask) != 0U) return -1;
        }
        if ((compression == 3U && dib_size == 40U && offset < mask_end)
            || (compression == 6U && dib_size < 56U && offset < mask_end)) return -1;
    } else if (bits == 16U) {
        image->red_mask = 0x7C00U;
        image->green_mask = 0x03E0U;
        image->blue_mask = 0x001FU;
    }

    if (bits <= 8U) {
        uint32_t maximum = 1U << bits;
        palette_count = colors_used == 0U ? maximum : colors_used;
        palette_start = 14U + dib_size;
        if (palette_count == 0U || palette_count > maximum
            || palette_start > header_size
            || palette_count > (header_size - palette_start) / 4U
            || offset < palette_start + palette_count * 4U) return -1;
        image->palette_count = (uint16_t)palette_count;
        for (uint32_t i = 0U; i < palette_count; i++) {
            const uint8_t* color = header + palette_start + i * 4U;
            image->palette[i] = ((uint32_t)color[2] << 16)
                | ((uint32_t)color[1] << 8) | color[0];
        }
    }
    return 0;
}

uint32_t bmp_row_offset(const BmpImage* image, uint32_t y) {
    return image->pixel_offset + (image->top_down ? y : image->height - 1U - y) * image->stride;
}

uint32_t bmp_pixel_offset(const BmpImage* image, uint32_t x) {
    if (image->bits_per_pixel == 1U) return x / 8U;
    if (image->bits_per_pixel == 4U) return x / 2U;
    return x * image->bytes_per_pixel;
}

static uint8_t mask_component(uint32_t pixel, uint32_t mask) {
    uint32_t shift = 0U, maximum = mask, value;
    while ((maximum & 1U) == 0U) {
        maximum >>= 1;
        shift++;
    }
    value = (pixel & mask) >> shift;
    return (uint8_t)((value * 255U + maximum / 2U) / maximum);
}

uint32_t bmp_rgb(const BmpImage* image, const uint8_t* pixel, uint32_t x) {
    uint32_t value;
    if (image->bits_per_pixel == 1U) {
        uint32_t index = (pixel[0] >> (7U - (x & 7U))) & 1U;
        return index < image->palette_count ? image->palette[index] : 0U;
    }
    if (image->bits_per_pixel == 4U) {
        uint32_t index = (x & 1U) == 0U ? pixel[0] >> 4 : pixel[0] & 0x0FU;
        return index < image->palette_count ? image->palette[index] : 0U;
    }
    if (image->bits_per_pixel == 8U)
        return pixel[0] < image->palette_count ? image->palette[pixel[0]] : 0U;
    if (image->bits_per_pixel == 24U)
        return ((uint32_t)pixel[2] << 16) | ((uint32_t)pixel[1] << 8) | pixel[0];
    if (image->bytes_per_pixel == 2U) value = read16(pixel);
    else value = read32(pixel);
    if (image->red_mask != 0U)
        return ((uint32_t)mask_component(value, image->red_mask) << 16)
            | ((uint32_t)mask_component(value, image->green_mask) << 8)
            | mask_component(value, image->blue_mask);
    return ((uint32_t)pixel[2] << 16) | ((uint32_t)pixel[1] << 8) | pixel[0];
}
