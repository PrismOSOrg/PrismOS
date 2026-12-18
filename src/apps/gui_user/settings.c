#include "apps/gui_user/sdk.h"
#include "apps/gui_user/file_dialog.h"
#include "input/keyboard.h"

enum { RESOLUTION_SMALL = 1, RESOLUTION_LARGE, COLOR_FIRST = 10,
    CHOOSE_IMAGE = 20, COLOR_INPUT, APPLY_COLOR };

typedef struct {
    GuiBackground background;
    GuiFileDialog dialog;
    char color[7], message[GUI_TEXT_MAX];
    int dialog_active, input_active, replace_color;
} Settings;

static const uint32_t colors[] = {
    0x180A0EU, 0x10243AU, 0x374151U, 0x174B3AU, 0x683341U, 0xA16A39U
};
static const char* const color_names[] = {"Dark", "Blue", "Slate", "Forest", "Wine", "Sand"};

static void format_color(char* output, uint32_t color) {
    const char* digits = "0123456789ABCDEF";
    for (uint32_t i = 0U; i < 6U; i++)
        output[i] = digits[(color >> (20U - i * 4U)) & 15U];
    output[6] = '\0';
}

static int parse_color(const char* text, uint32_t* color) {
    uint32_t value = 0U;
    for (uint32_t i = 0U; i < 6U; i++) {
        char c = text[i];
        uint32_t digit;
        if (c >= '0' && c <= '9') digit = (uint32_t)(c - '0');
        else if (c >= 'A' && c <= 'F') digit = (uint32_t)(c - 'A') + 10U;
        else if (c >= 'a' && c <= 'f') digit = (uint32_t)(c - 'a') + 10U;
        else return -1;
        value = (value << 4) | digit;
    }
    if (text[6] != '\0') return -1;
    *color = value;
    return 0;
}

static void render(Settings* state) {
    GuiScene scene;
    GuiDisplayInfo display;
    char text[GUI_TEXT_MAX], number[11];
    if (state->dialog_active) {
        file_dialog_scene(&state->dialog, &scene, 524U, 360U);
        (void)gui_call(GUI_SERVICE_PRESENT, &scene, 0U);
        return;
    }
    gui_clear(&scene, sizeof(scene));
    gui_clear(&display, sizeof(display));
    gui_component(&scene, GUI_COMPONENT_LABEL, 0U, 12, 8, 490, 24, "Display");
    if (gui_call(GUI_SERVICE_DISPLAY_INFO, &display, 0U) == 0) {
        gui_copy(text, "Current resolution: ", sizeof(text));
        gui_number(number, display.width);
        gui_append(text, number, sizeof(text));
        gui_append(text, " x ", sizeof(text));
        gui_number(number, display.height);
        gui_append(text, number, sizeof(text));
        gui_component(&scene, GUI_COMPONENT_LABEL, 0U, 12, 38, 490, 24, text);
        if (display.switchable) {
            gui_component(&scene, GUI_COMPONENT_BUTTON, RESOLUTION_SMALL, 12, 66, 180, 30, "800 x 600");
            gui_component(&scene, GUI_COMPONENT_BUTTON, RESOLUTION_LARGE, 202, 66, 180, 30, "1920 x 1080");
        } else {
            gui_component(&scene, GUI_COMPONENT_LABEL, 0U, 12, 66, 490, 24,
                "Live switching is unavailable on this display.");
        }
    } else {
        gui_component(&scene, GUI_COMPONENT_LABEL, 0U, 12, 38, 490, 24, "Display information unavailable.");
    }
    gui_component(&scene, GUI_COMPONENT_LABEL, 0U, 12, 108, 490, 24, "Desktop background");
    for (uint32_t i = 0U; i < 6U; i++) {
        gui_copy(text, color_names[i], sizeof(text));
        if (state->background.mode == GUI_BACKGROUND_COLOR && state->background.color == colors[i])
            gui_append(text, " (selected)", sizeof(text));
        gui_component(&scene, GUI_COMPONENT_BUTTON, COLOR_FIRST + i,
            (uint16_t)(12U + (i % 3U) * 160U), (uint16_t)(134U + (i / 3U) * 35U),
            150U, 30U, text);
    }
    gui_component(&scene, GUI_COMPONENT_BUTTON, CHOOSE_IMAGE, 12, 209, 150, 30, "Choose BMP...");
    gui_component(&scene, GUI_COMPONENT_LABEL, 0U, 172, 214, 335, 24,
        state->background.mode == GUI_BACKGROUND_IMAGE ? state->background.path : "Solid color");
    gui_component(&scene, GUI_COMPONENT_LABEL, 0U, 12, 247, 185, 24, "Custom color (RRGGBB)");
    gui_component(&scene, GUI_COMPONENT_INPUT, COLOR_INPUT, 200, 243, 110, 30, state->color);
    gui_component(&scene, GUI_COMPONENT_BUTTON, APPLY_COLOR, 320, 243, 100, 30, "Apply");
    gui_component(&scene, GUI_COMPONENT_LABEL, 0U, 12, 300, 490, 24, state->message);
    (void)gui_call(GUI_SERVICE_PRESENT, &scene, 0U);
}

static void apply_background(Settings* state, GuiBackground* background) {
    if (gui_call(GUI_SERVICE_BACKGROUND_SET, background, 0U) != 0) {
        gui_copy(state->message, "Could not apply or save background.", sizeof(state->message));
        return;
    }
    state->background = *background;
    format_color(state->color, background->color);
    gui_copy(state->message, "Background saved.", sizeof(state->message));
}

static void apply_color(Settings* state, uint32_t color) {
    GuiBackground background = {0};
    background.mode = GUI_BACKGROUND_COLOR;
    background.color = color;
    apply_background(state, &background);
}

static void handle_event(Settings* state, const GuiEvent* event) {
    if (state->dialog_active) {
        int result = file_dialog_event(&state->dialog, event);
        if (result != FILE_DIALOG_ACTIVE) {
            state->dialog_active = 0;
            if (result == FILE_DIALOG_ACCEPTED) {
                GuiBackground background = state->background;
                background.mode = GUI_BACKGROUND_IMAGE;
                gui_copy(background.path, state->dialog.result, sizeof(background.path));
                apply_background(state, &background);
            }
        }
    } else if (event->type == GUI_EVENT_CLICK
        && (event->id == RESOLUTION_SMALL || event->id == RESOLUTION_LARGE)) {
        GuiDisplayInfo display = {0};
        display.width = event->id == RESOLUTION_SMALL ? 800U : 1920U;
        display.height = event->id == RESOLUTION_SMALL ? 600U : 1080U;
        gui_copy(state->message, gui_call(GUI_SERVICE_DISPLAY_SET, &display, 0U) == 0
            ? "Applying resolution..." : "Could not request resolution.", sizeof(state->message));
    } else if (event->type == GUI_EVENT_CLICK && event->id >= COLOR_FIRST && event->id < COLOR_FIRST + 6U) {
        state->input_active = 0;
        apply_color(state, colors[event->id - COLOR_FIRST]);
    } else if (event->type == GUI_EVENT_CLICK && event->id == CHOOSE_IMAGE) {
        file_dialog_begin(&state->dialog, FILE_DIALOG_OPEN, "/", "");
        state->dialog_active = 1;
        state->input_active = 0;
    } else if (event->type == GUI_EVENT_CLICK && event->id == COLOR_INPUT) {
        state->input_active = 1;
        state->replace_color = 1;
    } else if ((event->type == GUI_EVENT_CLICK && event->id == APPLY_COLOR)
        || (event->type == GUI_EVENT_KEY && state->input_active && event->key_type == KEY_EVENT_ENTER)) {
        uint32_t color;
        if (parse_color(state->color, &color) != 0)
            gui_copy(state->message, "Enter six hexadecimal digits.", sizeof(state->message));
        else {
            state->input_active = 0;
            apply_color(state, color);
        }
    } else if (event->type == GUI_EVENT_KEY && state->input_active) {
        uint32_t length = 0U;
        while (state->color[length] != '\0') length++;
        if (event->key_type == KEY_EVENT_BACKSPACE && state->replace_color) {
            state->color[0] = '\0';
            state->replace_color = 0;
        } else if (event->key_type == KEY_EVENT_BACKSPACE && length > 0U) state->color[length - 1U] = '\0';
        else if (event->key_type == KEY_EVENT_CHARACTER
            && ((event->character >= '0' && event->character <= '9')
                || (event->character >= 'A' && event->character <= 'F')
                || (event->character >= 'a' && event->character <= 'f'))) {
            if (state->replace_color) length = 0U;
            state->replace_color = 0;
            if (length < 6U) {
                state->color[length] = event->character;
                state->color[length + 1U] = '\0';
            }
        }
    } else if (event->type == GUI_EVENT_REFRESH) {
        gui_copy(state->message, event->key_type == 0 ? "Resolution changed." :
            "Resolution failed; previous mode restored.", sizeof(state->message));
    }
}

__attribute__((section(".entry"), noreturn))
void _start(void) {
    Settings state;
    GuiEvent event;
    gui_clear(&state, sizeof(state));
    if (gui_call(GUI_SERVICE_BACKGROUND_GET, &state.background, 0U) != 0)
        gui_copy(state.message, "Could not read the desktop background.", sizeof(state.message));
    else gui_copy(state.message, "Background choices are saved.", sizeof(state.message));
    format_color(state.color, state.background.color);
    render(&state);
    for (;;) {
        if (gui_call(GUI_SERVICE_POLL, &event, 0U) > 0) {
            handle_event(&state, &event);
            render(&state);
        }
        gui_yield();
    }
}
