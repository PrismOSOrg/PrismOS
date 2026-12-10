#ifndef PRISMOS_GUI_ICON_H
#define PRISMOS_GUI_ICON_H

#include <stdint.h>

int gui_icon_offset(const uint8_t* header, uint32_t file_size, uint32_t* offset);
int gui_icon_valid(const uint8_t* icon, uint32_t size);

#endif
