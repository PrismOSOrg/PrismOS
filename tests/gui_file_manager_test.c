#include <assert.h>
#include <stdio.h>
#include <string.h>

#define _start file_manager_app_start
#include "apps/gui_user/file_manager.c"
#undef _start

static GuiScene presented;
static uint32_t total = 21U, last_operation;

int gui_call(uint32_t operation, void* value, uint32_t extra) {
    (void)extra;
    last_operation = operation;
    if (operation == GUI_SERVICE_PRESENT) {
        presented = *(GuiScene*)value;
        return 0;
    }
    if (operation == GUI_SERVICE_DIRECTORY) {
        assert(extra == GUI_DIRECTORY_LOAD_ICONS);
        GuiDirectory* directory = value;
        if (strcmp(directory->path, "/FAIL") == 0) return -1;
        directory->total = total;
        directory->count = directory->offset < total ? total - directory->offset : 0U;
        if (directory->count > GUI_FILES_PER_PAGE) directory->count = GUI_FILES_PER_PAGE;
        for (uint32_t i = 0U; i < directory->count; i++) {
            GuiFileEntry* entry = &directory->entries[i];
            uint32_t index = directory->offset + i;
            snprintf(entry->name, sizeof(entry->name), "ITEM%u.TXT", index);
            entry->directory = index == 0U;
            entry->size = index * 100U;
        }
        return 0;
    }
    if (operation == GUI_SERVICE_DELETE_FILE || operation == GUI_SERVICE_DELETE_DIRECTORY) total--;
    return 0;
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

static const GuiComponent* component(uint32_t id) {
    for (uint32_t i = 0U; i < presented.count; i++)
        if (presented.components[i].id == id) return &presented.components[i];
    return NULL;
}

int main(void) {
    FileManager state = {0};
    GuiEvent down = {.key_type = KEY_EVENT_DOWN};
    GuiEvent up = {.key_type = KEY_EVENT_UP};
    GuiEvent character = {.key_type = KEY_EVENT_CHARACTER, .character = 'A'};
    char text[GUI_TEXT_MAX];
    GuiFileEntry entry = {.name = "MAXNAME8.BMP", .size = 4294967295U};

    row_text(text, &entry);
    assert(strcmp(text, "IMAXNAME8.BMP4294967295 B") == 0);
    gui_copy(entry.name, "TEST.app", sizeof(entry.name));
    row_text(text, &entry);
    assert(text[0] == 'A');

    gui_copy(state.directory.path, "/", sizeof(state.directory.path));
    assert(refresh(&state) == 0);
    handle_click(&state, ROW_FIRST);
    assert(state.selected_valid && state.selected.directory);
    render(&state);
    assert(component(ROW_FIRST)->type == GUI_COMPONENT_FILE_ROW_SELECTED);
    assert(component(ROW_FIRST + 1U)->type == GUI_COMPONENT_FILE_ROW);
    assert(component(PAGE_NEXT) != NULL && component(PAGE_PREVIOUS) == NULL);
    assert(component(BUTTON_OPEN) != NULL && component(BUTTON_REFRESH) != NULL);

    handle_click(&state, PAGE_NEXT);
    assert(state.directory.offset == 10U && !state.selected_valid);
    render(&state);
    assert(presented.count == GUI_COMPONENT_MAX);
    assert(component(PAGE_PREVIOUS) != NULL && component(PAGE_NEXT) != NULL);
    select_row(&state, 9U);
    handle_key(&state, &down);
    assert(state.directory.offset == 20U && state.selected_row == 0U);
    handle_key(&state, &up);
    assert(state.directory.offset == 10U && state.selected_row == 9U);

    gui_copy(state.directory.path, "/FAIL", sizeof(state.directory.path));
    go_up(&state);
    assert(strcmp(state.directory.path, "/") == 0);
    gui_copy(state.directory.path, "/FAIL/CHILD", sizeof(state.directory.path));
    go_up(&state);
    assert(strcmp(state.directory.path, "/FAIL/CHILD") == 0);
    assert(strcmp(state.message, "Cannot open this folder.") == 0);
    assert(navigate_to(&state, "/") == 0);

    handle_click(&state, BUTTON_NEW);
    assert(state.dialog == DIALOG_NEW && state.input_active);
    render(&state);
    assert(component(INPUT_NAME) != NULL && component(BUTTON_UP) == NULL
        && component(BUTTON_REFRESH) == NULL);
    handle_key(&state, &character);
    assert(strcmp(state.name, "A") == 0);
    handle_click(&state, ROW_FIRST);
    assert(state.dialog == DIALOG_NEW && !state.selected_valid);
    handle_click(&state, CANCEL_DIALOG);
    assert(state.dialog == DIALOG_NONE);

    total = 11U;
    assert(refresh(&state) == 0);
    assert(change_page(&state, 1));
    select_row(&state, 0U);
    delete_selected(&state);
    assert(state.confirm_delete);
    handle_click(&state, BUTTON_COPY);
    assert(!state.confirm_delete && state.clipboard[0] != '\0');
    delete_selected(&state);
    assert(state.confirm_delete);
    delete_selected(&state);
    assert(state.directory.offset == 0U && state.directory.count == 10U);

    gui_copy(state.selected.name, "VIEW.bmp", sizeof(state.selected.name));
    state.selected.directory = 0;
    state.selected_valid = 1;
    open_selected(&state);
    assert(last_operation == GUI_SERVICE_OPEN_FILE);
    return 0;
}
