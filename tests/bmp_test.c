#include <assert.h>
#include <stdint.h>
#include <stdio.h>

#include "apps/bmp.h"

static void put32(uint8_t* p, uint32_t n) {
    p[0] = (uint8_t)n; p[1] = (uint8_t)(n >> 8);
    p[2] = (uint8_t)(n >> 16); p[3] = (uint8_t)(n >> 24);
}

static void set_base(uint8_t* header, uint32_t file_size, uint32_t offset,
    uint32_t dib_size, uint32_t width, uint32_t height, uint16_t bits, uint32_t compression) {
    header[0] = 'B';
    header[1] = 'M';
    put32(header + 2U, file_size);
    put32(header + 10U, offset);
    put32(header + 14U, dib_size);
    put32(header + 18U, width);
    put32(header + 22U, height);
    header[26] = 1U;
    header[28] = (uint8_t)bits;
    put32(header + 30U, compression);
}

static void check_asset(const char* path, uint32_t width, uint32_t height) {
    uint8_t header[BMP_READ_HEADER_SIZE];
    BmpImage image;
    FILE* file = fopen(path, "rb");
    long file_size;
    uint32_t header_size;
    assert(file != 0);
    assert(fseek(file, 0L, SEEK_END) == 0);
    file_size = ftell(file);
    assert(file_size >= (long)BMP_HEADER_SIZE);
    rewind(file);
    header_size = (uint32_t)file_size < sizeof(header) ? (uint32_t)file_size : sizeof(header);
    assert(fread(header, 1U, header_size, file) == header_size);
    assert(bmp_parse(header, header_size, (uint32_t)file_size, &image) == 0);
    assert(image.width == width && image.height == height);
    fclose(file);
}

int main(void) {
    uint8_t header[BMP_HEADER_SIZE] = {'B', 'M'};
    uint8_t pixel[] = {0x12, 0x34, 0x56, 0xAA};
    BmpImage image;
    set_base(header, 78U, 54U, 40U, 3U, 2U, 24U, 0U);
    assert(bmp_parse(header, sizeof(header), 78U, &image) == 0);
    assert(image.width == 3U && image.height == 2U && image.stride == 12U);
    assert(bmp_row_offset(&image, 0U) == 66U && bmp_row_offset(&image, 1U) == 54U);
    assert(bmp_pixel_offset(&image, 2U) == 6U);
    assert(bmp_rgb(&image, pixel, 0U) == 0x563412U);
    put32(header + 22, 0xFFFFFFFEU);
    assert(bmp_parse(header, sizeof(header), 78U, &image) == 0 && image.top_down);
    assert(bmp_row_offset(&image, 0U) == 54U);
    assert(bmp_parse(header, sizeof(header), 77U, &image) != 0);
    put32(header + 30U, 1U);
    assert(bmp_parse(header, sizeof(header), 78U, &image) != 0);
    put32(header + 30U, 0U);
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
    put32(header + 2U, 77U);
    assert(bmp_parse(header, sizeof(header), 78U, &image) != 0);
    put32(header + 2, 78U);
    header[28] = 8U;
    assert(bmp_parse(header, sizeof(header), 78U, &image) != 0);
    header[28] = 24U;
    assert(bmp_parse(header, sizeof(header) - 1U, 78U, &image) != 0);

    {
        uint8_t indexed[66] = {0U};
        set_base(indexed, 66U, 62U, 40U, 2U, 1U, 8U, 0U);
        put32(indexed + 46U, 2U);
        indexed[58U] = 0U;
        indexed[59U] = 0U;
        indexed[60U] = 255U;
        indexed[62U] = 0U;
        indexed[63U] = 1U;
        assert(bmp_parse(indexed, sizeof(indexed), sizeof(indexed), &image) == 0);
        assert(image.palette_count == 2U && image.stride == 4U);
        assert(bmp_rgb(&image, indexed + 63U, 1U) == 0xFF0000U);
    }

    {
        uint8_t bitfields[74] = {0U};
        set_base(bitfields, sizeof(bitfields), 70U, 56U, 1U, 1U, 16U, 3U);
        put32(bitfields + 54U, 0xF800U);
        put32(bitfields + 58U, 0x07E0U);
        put32(bitfields + 62U, 0x001FU);
        bitfields[70U] = 0xE0U;
        bitfields[71U] = 0x07U;
        assert(bmp_parse(bitfields, sizeof(bitfields), sizeof(bitfields), &image) == 0);
        assert(image.stride == 4U);
        assert(bmp_rgb(&image, bitfields + 70U, 0U) == 0x00FF00U);
    }

    {
        uint8_t alpha_bitfields[74] = {0U};
        set_base(alpha_bitfields, sizeof(alpha_bitfields), 70U, 56U, 1U, 1U, 32U, 6U);
        put32(alpha_bitfields + 54U, 0x00FF0000U);
        put32(alpha_bitfields + 58U, 0x0000FF00U);
        put32(alpha_bitfields + 62U, 0x000000FFU);
        put32(alpha_bitfields + 66U, 0xFF000000U);
        alpha_bitfields[70U] = 0x33U;
        alpha_bitfields[71U] = 0x22U;
        alpha_bitfields[72U] = 0x11U;
        alpha_bitfields[73U] = 0xFFU;
        assert(bmp_parse(alpha_bitfields, sizeof(alpha_bitfields), sizeof(alpha_bitfields), &image) == 0);
        assert(bmp_rgb(&image, alpha_bitfields + 70U, 0U) == 0x112233U);
    }

    {
        uint8_t rgb16[58] = {0U};
        set_base(rgb16, sizeof(rgb16), 54U, 40U, 1U, 1U, 16U, 0U);
        rgb16[55U] = 0x7CU;
        assert(bmp_parse(rgb16, BMP_HEADER_SIZE, sizeof(rgb16), &image) == 0);
        assert(bmp_rgb(&image, rgb16 + 54U, 0U) == 0xFF0000U);
    }

    {
        uint8_t indexed4[122] = {0U};
        set_base(indexed4, sizeof(indexed4), 118U, 40U, 2U, 1U, 4U, 0U);
        indexed4[46U] = 16U;
        indexed4[60U] = 255U;
        indexed4[118U] = 0x01U;
        assert(bmp_parse(indexed4, sizeof(indexed4), sizeof(indexed4), &image) == 0);
        assert(bmp_pixel_offset(&image, 1U) == 0U);
        assert(bmp_rgb(&image, indexed4 + 118U, 1U) == 0xFF0000U);
    }

    {
        uint8_t indexed1[66] = {0U};
        set_base(indexed1, sizeof(indexed1), 62U, 40U, 2U, 1U, 1U, 0U);
        indexed1[58U] = 255U;
        indexed1[59U] = 255U;
        indexed1[60U] = 255U;
        indexed1[62U] = 0x40U;
        assert(bmp_parse(indexed1, sizeof(indexed1), sizeof(indexed1), &image) == 0);
        assert(bmp_rgb(&image, indexed1 + 62U, 1U) == 0xFFFFFFU);
    }

    check_asset("assets/images/bmpview.bmp", 32U, 32U);
    check_asset("assets/images/filemngr.bmp", 32U, 32U);
    check_asset("assets/images/settings.bmp", 32U, 32U);
    check_asset("assets/images/taskmngr.bmp", 32U, 32U);
    check_asset("assets/images/terminal.bmp", 32U, 32U);
    check_asset("assets/images/prismide.bmp", 16U, 16U);
    return 0;
}
