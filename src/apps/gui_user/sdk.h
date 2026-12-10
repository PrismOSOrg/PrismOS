#ifndef PRISMOS_GUI_USER_SDK_H
#define PRISMOS_GUI_USER_SDK_H

#include "apps/gui_protocol.h"

int gui_call(uint32_t operation, void* value, uint32_t extra);
void gui_yield(void);
void gui_clear(void* value, uint32_t size);
void gui_copy(char* destination, const char* source, uint32_t capacity);
void gui_append(char* destination, const char* source, uint32_t capacity);
void gui_number(char* output, uint32_t number);
void gui_component(GuiScene* scene, uint32_t type, uint32_t id,
    uint16_t x, uint16_t y, uint16_t width, uint16_t height, const char* text);

#endif
