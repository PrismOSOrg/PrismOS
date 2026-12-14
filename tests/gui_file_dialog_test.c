#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "apps/gui_user/file_dialog.c"

int gui_call(uint32_t operation, void* value, uint32_t extra) {
    GuiDirectory* dir = value;
    (void)extra;
    assert(operation == GUI_SERVICE_DIRECTORY);
    if (strcmp(dir->path, "/FAIL") == 0) return -1;
    dir->total = 12U;
    dir->count = dir->offset < dir->total ? dir->total - dir->offset : 0U;
    if (dir->count > GUI_FILES_PER_PAGE) dir->count = GUI_FILES_PER_PAGE;
    for (uint32_t i = 0; i < dir->count; i++) {
        snprintf(dir->entries[i].name, sizeof(dir->entries[i].name), "F%u.C", i + dir->offset);
        dir->entries[i].directory = 0;
    }
    if (dir->offset == 0U) {
        strcpy(dir->entries[0].name, "FOLDER");
        dir->entries[0].directory = 1;
    }
    return 0;
}
void gui_clear(void* value, uint32_t size) { memset(value, 0, size); }
void gui_copy(char* dst, const char* src, uint32_t capacity) {
    if (capacity != 0U) snprintf(dst, capacity, "%s", src);
}
void gui_append(char* dst, const char* src, uint32_t capacity) {
    size_t n = strlen(dst);
    if (n < capacity) gui_copy(dst + n, src, capacity - (uint32_t)n);
}
void gui_component(GuiScene* scene, uint32_t type, uint32_t id,
    uint16_t x, uint16_t y, uint16_t width, uint16_t height, const char* text) {
    assert(scene->count < GUI_COMPONENT_MAX);
    GuiComponent* c = &scene->components[scene->count++];
    *c = (GuiComponent){.type = type, .id = id, .x = x, .y = y, .width = width, .height = height};
    gui_copy(c->text, text, sizeof(c->text));
}

static int click(GuiFileDialog* dialog, uint32_t id) {
    GuiEvent event = {.type = GUI_EVENT_CLICK, .id = id};
    return file_dialog_event(dialog, &event);
}
static int key(GuiFileDialog* dialog, int type, char character) {
    GuiEvent event = {.type = GUI_EVENT_KEY, .key_type = type, .character = character};
    return file_dialog_event(dialog, &event);
}

int main(void) {
    GuiFileDialog dialog;
    GuiScene scene;
    file_dialog_begin(&dialog, FILE_DIALOG_OPEN, "/", "");
    file_dialog_scene(&dialog, &scene, 524U, 166U);
    assert(dialog.visible_rows == 2U);
    for (uint32_t i = 0U; i < scene.count; i++) {
        const GuiComponent* c = &scene.components[i];
        assert(c->x + c->width <= 524U && c->y + c->height <= 166U);
    }
    assert(click(&dialog, NEXT) == FILE_DIALOG_ACTIVE && dialog.top == 2U);
    assert(click(&dialog, PREVIOUS) == FILE_DIALOG_ACTIVE && dialog.top == 0U);
    for (uint32_t i = 0U; i < 5U; i++) click(&dialog, NEXT);
    assert(dialog.directory.offset == 10U && dialog.top == 0U);
    click(&dialog, PREVIOUS);
    assert(dialog.directory.offset == 0U && dialog.top == 8U);
    for (uint32_t i = 0U; i < 4U; i++) click(&dialog, PREVIOUS);
    assert(click(&dialog, ROW) == FILE_DIALOG_ACTIVE);
    assert(click(&dialog, ROW) == FILE_DIALOG_ACTIVE);
    assert(strcmp(dialog.directory.path, "/FOLDER") == 0);
    assert(click(&dialog, UP) == FILE_DIALOG_ACTIVE && strcmp(dialog.directory.path, "/") == 0);
    assert(click(&dialog, ROW + 1U) == FILE_DIALOG_ACTIVE);
    key(&dialog, KEY_EVENT_CHARACTER, '\t');
    assert(dialog.focus_name && dialog.selected == GUI_FILES_PER_PAGE);
    assert(click(&dialog, ACCEPT) == FILE_DIALOG_ACCEPTED && strcmp(dialog.result, "/F1.C") == 0);

    file_dialog_begin(&dialog, FILE_DIALOG_SAVE, "/DATA", "AB.C");
    key(&dialog, KEY_EVENT_LEFT, 0);
    key(&dialog, KEY_EVENT_LEFT, 0);
    key(&dialog, KEY_EVENT_CHARACTER, 'X');
    assert(strcmp(dialog.name, "ABX.C") == 0);
    key(&dialog, KEY_EVENT_BACKSPACE, 0);
    key(&dialog, KEY_EVENT_DELETE, 0);
    assert(strcmp(dialog.name, "ABC") == 0);
    assert(click(&dialog, ACCEPT) == FILE_DIALOG_ACCEPTED && strcmp(dialog.result, "/DATA/ABC") == 0);
    file_dialog_begin(&dialog, FILE_DIALOG_FOLDER, "/DATA", "");
    assert(click(&dialog, ACCEPT) == FILE_DIALOG_ACCEPTED && strcmp(dialog.result, "/DATA") == 0);
    assert(key(&dialog, KEY_EVENT_CHARACTER, 27) == FILE_DIALOG_CANCELLED);
    file_dialog_begin(&dialog, FILE_DIALOG_OPEN, "/FAIL", "");
    assert(strcmp(dialog.message, "Cannot read this folder.") == 0);
    return 0;
}
