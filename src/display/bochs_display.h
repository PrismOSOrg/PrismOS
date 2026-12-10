#ifndef PRISMOS_BOCHS_DISPLAY_H
#define PRISMOS_BOCHS_DISPLAY_H

#include <stdint.h>

int bochs_display_available(void);
int bochs_display_set_mode(uint32_t width, uint32_t height);

#endif
