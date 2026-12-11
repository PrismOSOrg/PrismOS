#ifndef PRISMOS_APPS_BMP_H
#define PRISMOS_APPS_BMP_H

#include <stdint.h>

#define BMP_HEADER_SIZE 54U
#define BMP_PALETTE_MAX_ENTRIES 256U
#define BMP_READ_HEADER_SIZE (14U + 124U + BMP_PALETTE_MAX_ENTRIES * 4U)

typedef struct {
    uint32_t width, height, stride, pixel_offset;
    uint32_t red_mask, green_mask, blue_mask;
    uint32_t palette[BMP_PALETTE_MAX_ENTRIES];
    uint16_t bits_per_pixel, palette_count;
    uint8_t bytes_per_pixel, top_down, compression;
} BmpImage;

int bmp_parse(const uint8_t* header, uint32_t header_size, uint32_t file_size, BmpImage* image);
uint32_t bmp_row_offset(const BmpImage* image, uint32_t y);
uint32_t bmp_pixel_offset(const BmpImage* image, uint32_t x);
uint32_t bmp_rgb(const BmpImage* image, const uint8_t* pixel, uint32_t x);

#endif
