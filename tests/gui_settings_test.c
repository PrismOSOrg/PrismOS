#include <assert.h>
#include <stdio.h>
#include <string.h>

#define _start settings_app_start
#include "apps/gui_user/settings.c"
#undef _start

static GuiScene presented;
static GuiBackground applied;
static int fail_save;
static uint32_t apply_count;

int gui_call(uint32_t operation, void* value, uint32_t extra) {
    (void)extra;
    if (operation == GUI_SERVICE_PRESENT) {
        presented = *(GuiScene*)value;
        return 0;
    }
    if (operation == GUI_SERVICE_DISPLAY_INFO) {
        *(GuiDisplayInfo*)value = (GuiDisplayInfo){800U, 600U, 1U, 1U};
        return 0;
    }
    if (operation == GUI_SERVICE_BACKGROUND_SET) {
        apply_count++;
        if (fail_save) return -1;
        applied = *(GuiBackground*)value;
        return 0;
    }
    if (operation == GUI_SERVICE_DIRECTORY) {
        GuiDirectory* directory = value;
        assert(strcmp(directory->path, "/") == 0);
        directory->count = directory->total = 1U;
        strcpy(directory->entries[0].name, "PIC.BMP");
        return 0;
    }
    return -1;
}

void gui_yield(void) {}
void gui_clear(void* value, uint32_t size) { memset(value, 0, size); }
void gui_copy(char* destination, const char* source, uint32_t capacity) {
    if (capacity != 0U) snprintf(destination, capacity, "%s", source);
}
void gui_append(char* destination, const char* source, uint32_t capacity) {
    uint32_t length = (uint32_t)strlen(destination);
    if (length < capacity) gui_copy(destination + length, source, capacity - length);
}
void gui_number(char* output, uint32_t number) { sprintf(output, "%u", number); }
void gui_component(GuiScene* scene, uint32_t type, uint32_t id,
    uint16_t x, uint16_t y, uint16_t width, uint16_t height, const char* text) {
    assert(scene->count < GUI_COMPONENT_MAX);
    GuiComponent* c = &scene->components[scene->count++];
    *c = (GuiComponent){.type = type, .id = id, .x = x, .y = y, .width = width, .height = height};
    gui_copy(c->text, text, sizeof(c->text));
}

static int has_component(uint32_t id) {
    for (uint32_t i = 0U; i < presented.count; i++)
        if (presented.components[i].id == id) return 1;
    return 0;
}

static void click(Settings* settings, uint32_t id) {
    GuiEvent event = {.type = GUI_EVENT_CLICK, .id = id};
    handle_event(settings, &event);
}

int main(void) {
    Settings settings = {0};
    settings.background = (GuiBackground){GUI_BACKGROUND_COLOR, 0x10243AU, ""};
    format_color(settings.color, settings.background.color);
    render(&settings);
    assert(has_component(CHOOSE_IMAGE) && has_component(COLOR_INPUT) && has_component(APPLY_COLOR));
    click(&settings, COLOR_FIRST + 3U);
    assert(apply_count == 1U && applied.mode == GUI_BACKGROUND_COLOR && applied.color == 0x174B3AU);
    assert(strcmp(settings.color, "174B3A") == 0);
    strcpy(settings.color, "BAD");
    click(&settings, APPLY_COLOR);
    assert(apply_count == 1U && strcmp(settings.message, "Enter six hexadecimal digits.") == 0);
    strcpy(settings.color, "a1b2c3");
    click(&settings, APPLY_COLOR);
    assert(apply_count == 2U && applied.color == 0xA1B2C3U);
    assert(strcmp(settings.color, "A1B2C3") == 0);
    click(&settings, COLOR_INPUT);
    GuiEvent key = {.type = GUI_EVENT_KEY, .key_type = KEY_EVENT_CHARACTER, .character = 'F'};
    handle_event(&settings, &key);
    assert(strcmp(settings.color, "F") == 0);
    strcpy(settings.color, "A1B2C3");
    fail_save = 1;
    click(&settings, COLOR_FIRST);
    assert(settings.background.color == 0xA1B2C3U
        && strcmp(settings.message, "Could not apply or save background.") == 0);
    fail_save = 0;
    click(&settings, CHOOSE_IMAGE);
    assert(settings.dialog_active);
    render(&settings);
    click(&settings, 1010U);
    click(&settings, 1002U);
    assert(!settings.dialog_active && applied.mode == GUI_BACKGROUND_IMAGE
        && strcmp(applied.path, "/PIC.BMP") == 0);
    click(&settings, CHOOSE_IMAGE);
    click(&settings, 1003U);
    assert(!settings.dialog_active && settings.background.mode == GUI_BACKGROUND_IMAGE);
    return 0;
}
