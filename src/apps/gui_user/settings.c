#include "apps/gui_user/sdk.h"

static void render(const char* message) {
    GuiScene scene;
    GuiDisplayInfo display;
    char text[GUI_TEXT_MAX], number[11];
    gui_clear(&scene, sizeof(scene));
    gui_clear(&display, sizeof(display));
    gui_component(&scene, GUI_COMPONENT_LABEL, 0U, 12, 10, 490, 24, "Display");
    if (gui_call(GUI_SERVICE_DISPLAY_INFO, &display, 0U) == 0) {
        gui_copy(text, "Current resolution: ", sizeof(text));
        gui_number(number, display.width);
        gui_append(text, number, sizeof(text));
        gui_append(text, " x ", sizeof(text));
        gui_number(number, display.height);
        gui_append(text, number, sizeof(text));
        gui_component(&scene, GUI_COMPONENT_LABEL, 0U, 12, 42, 490, 24, text);
        if (display.switchable) {
            gui_component(&scene, GUI_COMPONENT_BUTTON, 1U, 12, 74, 180, 32, "800 x 600");
            gui_component(&scene, GUI_COMPONENT_BUTTON, 2U, 202, 74, 180, 32, "1920 x 1080");
        } else {
            gui_component(&scene, GUI_COMPONENT_LABEL, 0U, 12, 74, 490, 24,
                "Live switching is unavailable on this display.");
        }
        gui_component(&scene, GUI_COMPONENT_LABEL, 0U, 12, 132, 490, 24, "Desktop background");
        gui_component(&scene, GUI_COMPONENT_BUTTON, 3U, 12, 164, 180, 32,
            display.theme == 0U ? "Dark (selected)" : "Dark");
        gui_component(&scene, GUI_COMPONENT_BUTTON, 4U, 202, 164, 180, 32,
            display.theme == 1U ? "Blue (selected)" : "Blue");
    } else {
        gui_component(&scene, GUI_COMPONENT_LABEL, 0U, 12, 42, 490, 24, "Display information unavailable.");
    }
    gui_component(&scene, GUI_COMPONENT_LABEL, 0U, 12, 222, 490, 24, message);
    (void)gui_call(GUI_SERVICE_PRESENT, &scene, 0U);
}

__attribute__((section(".entry"), noreturn))
void _start(void) {
    GuiEvent event;
    GuiDisplayInfo display;
    char message[GUI_TEXT_MAX];
    gui_copy(message, "Resolution lasts until reboot; theme until desktop exit.", sizeof(message));
    render(message);
    for (;;) {
        int result = gui_call(GUI_SERVICE_POLL, &event, 0U);
        if (result > 0) {
            if (event.type == GUI_EVENT_CLICK && (event.id == 1U || event.id == 2U)) {
                gui_clear(&display, sizeof(display));
                display.width = event.id == 1U ? 800U : 1920U;
                display.height = event.id == 1U ? 600U : 1080U;
                if (gui_call(GUI_SERVICE_DISPLAY_SET, &display, 0U) == 0)
                    gui_copy(message, "Applying resolution...", sizeof(message));
                else gui_copy(message, "Could not request resolution.", sizeof(message));
            } else if (event.type == GUI_EVENT_CLICK && (event.id == 3U || event.id == 4U)) {
                if (gui_call(GUI_SERVICE_THEME_SET, 0, event.id - 3U) == 0)
                    gui_copy(message, "Background changed.", sizeof(message));
                else gui_copy(message, "Could not change background.", sizeof(message));
            } else if (event.type == GUI_EVENT_REFRESH) {
                gui_copy(message, event.key_type == 0 ? "Resolution changed." :
                    "Resolution failed; previous mode restored.", sizeof(message));
            }
            render(message);
        }
        gui_yield();
    }
}
