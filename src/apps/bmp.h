#ifndef PRISMOS_APPS_BMP_H
#define PRISMOS_APPS_BMP_H

#include <stdint.h>

#define BMP_HEADER_SIZE 54U

typedef struct {
    uint32_t width, height, stride, pixel_offset;
    uint8_t bytes_per_pixel, top_down;
} BmpImage;

int bmp_parse(const uint8_t* header, uint32_t header_size, uint32_t file_size, BmpImage* image);
uint32_t bmp_row_offset(const BmpImage* image, uint32_t y);
uint32_t bmp_rgb(const uint8_t* pixel);

#endif
