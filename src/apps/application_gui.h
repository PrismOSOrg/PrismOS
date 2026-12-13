#ifndef PRISMOS_APPLICATION_GUI_H
#define PRISMOS_APPLICATION_GUI_H

#include "apps/gui_protocol.h"

#define APP_GUI_SLOTS 4U
#define APP_GUI_WIDGETS 10U
#define APP_GUI_EVENTS 16U

typedef struct {
    GuiScene scene;
    char title[GUI_APP_NAME_MAX];
    uint32_t focus;
    int32_t events[APP_GUI_EVENTS];
    uint32_t head, count;
    uint32_t state;
    int32_t exit_code;
    uint8_t waiting, dirty;
} ApplicationGui;

int32_t application_gui_set(ApplicationGui* gui, uint8_t operation, int32_t id,
    const char* text, uint16_t length);
const char* application_gui_text(const ApplicationGui* gui, int32_t id);
int32_t application_gui_next(ApplicationGui* gui);
int application_gui_event(ApplicationGui* gui, const GuiEvent* event);

#endif
