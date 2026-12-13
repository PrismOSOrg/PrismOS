#include "apps/application_gui.h"
#include "apps/application_api.h"
#include "input/keyboard.h"

static uint32_t widget_index(const ApplicationGui* gui, uint32_t id) {
    for (uint32_t i = 0U; i < gui->scene.count; i++)
        if (gui->scene.components[i].id == id) return i;
    return gui->scene.count;
}

static int32_t assign_text(ApplicationGui* gui, char* out, uint32_t capacity,
    const char* text, uint16_t length) {
    if (length >= capacity) return PRISM_APP_LIMIT;
    for (uint16_t i = 0U; i < length; i++)
        if (text[i] < ' ' || text[i] > '~') return PRISM_APP_INVALID;
    uint16_t equal = 0U;
    while (equal < length && out[equal] == text[equal]) equal++;
    if (equal == length && out[length] == '\0') return 0;
    for (uint16_t i = 0U; i < length; i++) out[i] = text[i];
    out[length] = '\0';
    gui->dirty = 1U;
    return 0;
}

int32_t application_gui_set(ApplicationGui* gui, uint8_t operation, int32_t id,
    const char* text, uint16_t length) {
    if (operation == APP_API_GUI_TITLE)
        return length == 0U ? PRISM_APP_INVALID : assign_text(gui, gui->title, sizeof(gui->title), text, length);
    if (id <= 0) return PRISM_APP_INVALID;
    uint32_t at = widget_index(gui, (uint32_t)id);
    if (operation == APP_API_GUI_SET) {
        if (at == gui->scene.count) return PRISM_APP_INVALID;
        GuiComponent* widget = &gui->scene.components[at];
        return assign_text(gui, widget->text, sizeof(widget->text), text, length);
    }
    if (at != gui->scene.count) return PRISM_APP_INVALID;
    if (at >= APP_GUI_WIDGETS) return PRISM_APP_LIMIT;
    GuiComponent* widget = &gui->scene.components[at];
    uint32_t type;
    if (operation == APP_API_GUI_LABEL) type = GUI_COMPONENT_LABEL;
    else if (operation == APP_API_GUI_BUTTON) type = GUI_COMPONENT_BUTTON;
    else if (operation == APP_API_GUI_INPUT) type = GUI_COMPONENT_INPUT;
    else return PRISM_APP_INVALID;
    int32_t result = assign_text(gui, widget->text, sizeof(widget->text), text, length);
    if (result != 0) return result;
    widget->type = type;
    widget->id = (uint32_t)id;
    widget->x = 12U;
    widget->y = (uint16_t)(12U + at * 34U);
    widget->width = 500U;
    widget->height = 28U;
    if (gui->focus == 0U && type != GUI_COMPONENT_LABEL) gui->focus = widget->id;
    gui->scene.count++;
    gui->dirty = 1U;
    return 0;
}

const char* application_gui_text(const ApplicationGui* gui, int32_t id) {
    if (id <= 0) return 0;
    uint32_t at = widget_index(gui, (uint32_t)id);
    return at == gui->scene.count ? 0 : gui->scene.components[at].text;
}

int32_t application_gui_next(ApplicationGui* gui) {
    if (gui->count == 0U) return 0;
    int32_t id = gui->events[gui->head];
    gui->head = (gui->head + 1U) % APP_GUI_EVENTS;
    gui->count--;
    return id;
}

static int activate(ApplicationGui* gui, uint32_t id) {
    if (gui->count == APP_GUI_EVENTS) return -1;
    gui->events[(gui->head + gui->count++) % APP_GUI_EVENTS] = (int32_t)id;
    return 0;
}

int application_gui_event(ApplicationGui* gui, const GuiEvent* event) {
    if (event->type == GUI_EVENT_CLICK) {
        uint32_t at = widget_index(gui, event->id);
        if (at == gui->scene.count || gui->scene.components[at].type == GUI_COMPONENT_LABEL) return 0;
        gui->focus = event->id;
        gui->dirty = 1U;
        return gui->scene.components[at].type == GUI_COMPONENT_BUTTON ? activate(gui, event->id) : 0;
    }
    if (event->type != GUI_EVENT_KEY || (event->modifiers & (KEY_MOD_CTRL | KEY_MOD_ALT))) return 0;
    uint32_t at = widget_index(gui, gui->focus);
    if (event->key_type == KEY_EVENT_CHARACTER && event->character == '\t') {
        uint32_t count = gui->scene.count;
        for (uint32_t i = 1U; i <= count; i++) {
            uint32_t offset = event->modifiers & KEY_MOD_SHIFT ? count - i : i;
            GuiComponent* next = &gui->scene.components[(at + offset) % count];
            if (next->type != GUI_COMPONENT_LABEL) {
                gui->focus = next->id;
                gui->dirty = 1U;
                break;
            }
        }
        return 0;
    }
    if (at == gui->scene.count) return 0;
    GuiComponent* widget = &gui->scene.components[at];
    if (event->key_type == KEY_EVENT_ENTER) return activate(gui, widget->id);
    if (widget->type != GUI_COMPONENT_INPUT) return 0;
    uint32_t len = 0U;
    while (widget->text[len] != '\0') len++;
    if (event->key_type == KEY_EVENT_BACKSPACE && len != 0U) widget->text[len - 1U] = '\0';
    else if (event->key_type == KEY_EVENT_CHARACTER && event->character >= ' ' && event->character <= '~'
        && len + 1U < sizeof(widget->text)) {
        widget->text[len] = event->character;
        widget->text[len + 1U] = '\0';
    } else return 0;
    gui->dirty = 1U;
    return 0;
}
