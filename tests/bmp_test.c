#include <assert.h>
#include <stdint.h>

#include "apps/bmp.h"

static void put32(uint8_t* p, uint32_t n) {
    p[0] = (uint8_t)n; p[1] = (uint8_t)(n >> 8);
    p[2] = (uint8_t)(n >> 16); p[3] = (uint8_t)(n >> 24);
}

int main(void) {
    uint8_t header[BMP_HEADER_SIZE] = {'B', 'M'};
    uint8_t pixel[] = {0x12, 0x34, 0x56, 0xAA};
    BmpImage image;
    put32(header + 2, 78U); put32(header + 10, 54U); put32(header + 14, 40U);
    put32(header + 18, 3U); put32(header + 22, 2U);
    header[26] = 1U; header[28] = 24U;
    assert(bmp_parse(header, sizeof(header), 78U, &image) == 0);
    assert(image.width == 3U && image.height == 2U && image.stride == 12U);
    assert(bmp_row_offset(&image, 0U) == 66U && bmp_row_offset(&image, 1U) == 54U);
    assert(bmp_rgb(pixel) == 0x563412U);
    put32(header + 22, 0xFFFFFFFEU);
    assert(bmp_parse(header, sizeof(header), 78U, &image) == 0 && image.top_down);
    assert(bmp_row_offset(&image, 0U) == 54U);
    assert(bmp_parse(header, sizeof(header), 77U, &image) != 0);
    header[30] = 1U;
    assert(bmp_parse(header, sizeof(header), 78U, &image) != 0);
    header[30] = 0U;
    header[28] = 32U;
    assert(bmp_parse(header, sizeof(header), 78U, &image) == 0 && image.bytes_per_pixel == 4U);
    put32(header + 18, 0xFFFFFFFFU);
    assert(bmp_parse(header, sizeof(header), 78U, &image) != 0);
    put32(header + 18, 3U);
    put32(header + 10, 53U);
    assert(bmp_parse(header, sizeof(header), 78U, &image) != 0);
    put32(header + 10, 54U);
    put32(header + 22, 0x80000000U);
    assert(bmp_parse(header, sizeof(header), 78U, &image) != 0);
    put32(header + 22, 2U);
    put32(header + 2, 77U);
    assert(bmp_parse(header, sizeof(header), 78U, &image) != 0);
    put32(header + 2, 78U);
    header[28] = 8U;
    assert(bmp_parse(header, sizeof(header), 78U, &image) != 0);
    header[28] = 24U;
    assert(bmp_parse(header, sizeof(header) - 1U, 78U, &image) != 0);
    return 0;
}
