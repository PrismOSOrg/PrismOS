#include "apps/app_format.h"
#include "apps/gui_icon.h"

#include <assert.h>
#include <stdint.h>
static void put32(uint8_t* p, uint32_t value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}

int main(void) {
    uint8_t header[PRISM_APP_HEADER_SIZE] = {0};
    uint8_t icon[PRISM_APP_ICON_SIZE] = {0};
    uint32_t offset = 0U;
    put32(header, PRISM_APP_MAGIC);
    header[4] = PRISM_APP_FORMAT_VERSION;
    header[6] = PRISM_APP_FLAG_GUI;
    put32(header + 12U, 100U);
    put32(header + 16U, PRISM_APP_HEADER_SIZE + 100U);
    assert(gui_icon_offset(header, 164U, &offset) == 0 && offset == 120U);
    assert(gui_icon_offset(header, 163U, &offset) != 0);
    header[6] = 0U;
    assert(gui_icon_offset(header, 164U, &offset) != 0);
    header[6] = PRISM_APP_FLAG_GUI;
    header[4] = 2U;
    assert(gui_icon_offset(header, 164U, &offset) != 0);
    header[4] = PRISM_APP_FORMAT_VERSION;
    put32(header + 16U, 0U);
    assert(gui_icon_offset(header, 164U, &offset) != 0);
    put32(header + 16U, 120U);
    put32(header + 8U, 100U);
    assert(gui_icon_offset(header, 164U, &offset) != 0);
    put32(header + 8U, 0U);
    put32(header + 12U, 0xFFFFFFFFU);
    assert(gui_icon_offset(header, 164U, &offset) != 0);
    put32(icon, PRISM_APP_ICON_MAGIC);
    assert(gui_icon_valid(icon, sizeof(icon)));
    assert(!gui_icon_valid(icon, sizeof(icon) - 1U));
    icon[0] = 0U;
    assert(!gui_icon_valid(icon, sizeof(icon)));
    return 0;
}
