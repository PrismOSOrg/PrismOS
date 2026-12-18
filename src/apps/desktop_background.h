#ifndef PRISMOS_DESKTOP_BACKGROUND_H
#define PRISMOS_DESKTOP_BACKGROUND_H

#include "apps/gui_protocol.h"

#define DESKTOP_BACKGROUND_DEFAULT 0x10243AU

typedef struct {
    GuiBackground setting;
    uint32_t* pixels;
    uint32_t width, height, pages;
} DesktopBackground;

void desktop_background_init(DesktopBackground* background);
/* Returns 1 when no saved preference exists, 0 on success, -1 on error. */
int desktop_background_load(DesktopBackground* background, uint32_t width, uint32_t height);
int desktop_background_set(DesktopBackground* background, const GuiBackground* setting,
    uint32_t width, uint32_t height);
int desktop_background_resize(DesktopBackground* background, uint32_t width, uint32_t height);
void desktop_background_draw(const DesktopBackground* background, uint32_t width, uint32_t height);
void desktop_background_destroy(DesktopBackground* background);

#endif
