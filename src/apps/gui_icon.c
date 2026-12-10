#include "apps/gui_icon.h"
#include "apps/app_format.h"

static uint32_t read32(const uint8_t* bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8)
        | ((uint32_t)bytes[2] << 16) | ((uint32_t)bytes[3] << 24);
}

int gui_icon_offset(const uint8_t* header, uint32_t file_size, uint32_t* offset) {
    uint32_t image_size, icon_offset;
    if (header == 0 || offset == 0 || file_size < PRISM_APP_HEADER_SIZE
        || read32(header) != PRISM_APP_MAGIC
        || header[4] != PRISM_APP_FORMAT_VERSION || header[5] != 0U
        || header[6] != PRISM_APP_FLAG_GUI || header[7] != 0U) return -1;
    image_size = read32(header + 12U);
    icon_offset = read32(header + 16U);
    if (image_size > file_size - PRISM_APP_HEADER_SIZE
        || read32(header + 8U) >= image_size
        || icon_offset != PRISM_APP_HEADER_SIZE + image_size
        || icon_offset > file_size || file_size - icon_offset < PRISM_APP_ICON_SIZE) return -1;
    *offset = icon_offset;
    return 0;
}

int gui_icon_valid(const uint8_t* icon, uint32_t size) {
    return icon != 0 && size >= PRISM_APP_ICON_SIZE && read32(icon) == PRISM_APP_ICON_MAGIC;
}
