#include <assert.h>
#include <stdio.h>
#include <string.h>

#define _start ide_app_test_start
#include "apps/gui_user/ide.c"
#undef _start

static int write_result;
static GuiIdeWrite written;
static int project_test, project_write_count, fail_library;

int gui_call(uint32_t operation, void* value, uint32_t extra) {
    (void)extra;
    if (operation == GUI_SERVICE_CELLS || operation == GUI_SERVICE_PRESENT) return 0;
    if (operation == GUI_SERVICE_READ_SEGMENT) return -1;
    if (project_test) {
        if (operation == GUI_SERVICE_CREATE_DIRECTORY) {
            assert(!strcmp(value, "/DATA/DEMO"));
            return 0;
        }
        if (operation == GUI_SERVICE_DIRECTORY) return -1;
        assert(operation == GUI_SERVICE_IDE_WRITE);
        const GuiIdeWrite* file = value;
        const char* expected[] = {"/DATA/DEMO/MAIN.C", "/DATA/DEMO/PRISMGUI.H",
            "/DATA/DEMO/LAYOUT.H", "/DATA/DEMO/PROJECT.PRJ"};
        assert(project_write_count < 4 && !strcmp(file->path, expected[project_write_count]));
        assert(file->overwrite == 0U);
        if (project_write_count == 0) {
            assert(file->size == strlen(ide_gui_starter));
            assert(memcmp(file->data, ide_gui_starter, file->size) == 0);
        }
        if (project_write_count == 1) {
            assert(file->size == strlen(ide_gui_library));
            assert(memcmp(file->data, ide_gui_library, file->size) == 0);
            if (fail_library) return -1;
        }
        if (project_write_count == 2) {
            assert(file->size == strlen(ide_gui_layout));
            assert(memcmp(file->data, ide_gui_layout, file->size) == 0);
        }
        project_write_count++;
        return 0;
    }
    assert(operation == GUI_SERVICE_IDE_WRITE);
    written = *(GuiIdeWrite*)value;
    return write_result;
}
void gui_clear(void* value, uint32_t size) { memset(value, 0, size); }
void gui_copy(char* dst, const char* src, uint32_t capacity) {
    uint32_t i = 0U;
    if (capacity == 0U) return;
    while (i + 1U < capacity && src[i] != '\0') { dst[i] = src[i]; i++; }
    dst[i] = '\0';
}
void gui_append(char* dst, const char* src, uint32_t capacity) {
    size_t n = strlen(dst);
    if (n < capacity) gui_copy(dst + n, src, capacity - (uint32_t)n);
}
void gui_number(char* output, uint32_t number) { sprintf(output, "%u", number); }
void gui_yield(void) {}
void gui_component(GuiScene* scene, uint32_t type, uint32_t id,
    uint16_t x, uint16_t y, uint16_t width, uint16_t height, const char* text) {
    if (scene->count >= GUI_COMPONENT_MAX) return;
    GuiComponent* component = &scene->components[scene->count++];
    *component = (GuiComponent){type, id, x, y, width, height, ""};
    gui_copy(component->text, text, sizeof(component->text));
}

static void type_key(Ide* ide, int type, char character, uint8_t modifiers) {
    GuiEvent event = {GUI_EVENT_KEY, 0U, type, character, modifiers};
    keyboard(ide, &event);
}

static void editor_interaction(void) {
    static Ide ide;
    Document* d = &ide.tabs[0];
    ide.active = 0U;
    strcpy(d->path, "/DATA/PROJ/MAIN.C");
    strcpy(d->text, "class Catalog {}\nint main() {\n    Cat");
    d->length = d->cursor = strlen(d->text);
    d->anchor = d->preferred = NO_ANCHOR;
    type_key(&ide, KEY_EVENT_CHARACTER, 'a', 0U);
    assert(ide.completing && ide.choices_count && !strcmp(ide.choices[0].text, "Catalog"));
    type_key(&ide, KEY_EVENT_CHARACTER, 'l', 0U);
    assert(ide.completing && !strcmp(ide.prefix, "Catal"));
    type_key(&ide, KEY_EVENT_BACKSPACE, 0, 0U);
    assert(ide.completing && ide.prefix_length == 4U);
    type_key(&ide, KEY_EVENT_CHARACTER, 'l', 0U);
    assert(ide.completing && !strcmp(ide.choices[0].text, "Catalog"));
    type_key(&ide, KEY_EVENT_CHARACTER, '\t', 0U);
    assert(!ide.completing && strstr(d->text, "    Catalog") != 0);

    strcpy(d->text, "class Catalog {}\nCatSuffix");
    d->length = strlen(d->text);
    d->cursor = strlen("class Catalog {}\nCat");
    d->anchor = NO_ANCHOR;
    type_key(&ide, KEY_EVENT_CHARACTER, ' ', KEY_MOD_CTRL);
    assert(ide.completing && !strcmp(ide.choices[0].text, "Catalog"));
    type_key(&ide, KEY_EVENT_ENTER, 0, 0U);
    assert(!strcmp(d->text, "class Catalog {}\nCatalog"));

    strcpy(d->text, "class GuiWindow {}\nguiw");
    d->length = d->cursor = strlen(d->text);
    type_key(&ide, KEY_EVENT_CHARACTER, 'i', 0U);
    assert(ide.completing && !strcmp(ide.choices[0].text, "GuiWindow"));
    type_key(&ide, KEY_EVENT_CHARACTER, '\t', 0U);
    assert(!strcmp(d->text, "class GuiWindow {}\nGuiWindow"));
    strcpy(d->text, "class GuiWindow {}\nguiwindo");
    d->length = d->cursor = strlen(d->text);
    type_key(&ide, KEY_EVENT_CHARACTER, 'w', 0U);
    assert(ide.completing && !strcmp(ide.choices[0].text, "GuiWindow"));
    type_key(&ide, KEY_EVENT_ENTER, 0, 0U);
    assert(!strcmp(d->text, "class GuiWindow {}\nGuiWindow"));

    strcpy(d->text, "class Catalog {}\nCa");
    d->length = d->cursor = strlen(d->text);
    ide.columns = 60U;
    ide.editor_rows = 8U;
    completion_start(&ide, d, 1);
    CompletionBox choice_box;
    assert(completion_box(&ide, d, &choice_box));
    GuiEvent choose = {GUI_EVENT_CLICK, EDITOR_CELLS_ID,
        (int32_t)(choice_box.x | (choice_box.y << 16)), 0, 0U};
    click(&ide, &choose);
    assert(!ide.completing && !strcmp(d->text, "class Catalog {}\nCatalog"));

    strcpy(ide.directory.path, "/DATA/PROJ");
    ide.directory.count = 1U;
    strcpy(ide.directory.entries[0].name, "OTHER.H");
    completion_start(&ide, d, 1);
    assert(ide.indexing);
    complete_index(&ide);
    assert(strstr(ide.status, "could not read") != 0);
    ide.directory.count = 0U;
    ide.completing = ide.indexing = 0;

    strcpy(d->text, "// Ca");
    d->length = d->cursor = strlen(d->text);
    type_key(&ide, KEY_EVENT_CHARACTER, 't', 0U);
    assert(!ide.completing && !strcmp(d->text, "// Cat"));
    strcpy(d->text, "\"Ca\"");
    d->length = strlen(d->text);
    d->cursor = 3U;
    type_key(&ide, KEY_EVENT_CHARACTER, 't', 0U);
    assert(!ide.completing && !strcmp(d->text, "\"Cat\""));
    type_key(&ide, KEY_EVENT_CHARACTER, ' ', KEY_MOD_CTRL);
    assert(!ide.completing && strstr(ide.status, "unavailable") != 0);

    strcpy(d->text, "class Catalog {}\nCa");
    d->length = d->cursor = strlen(d->text);
    type_key(&ide, KEY_EVENT_CHARACTER, 't', 0U);
    assert(ide.completing);
    type_key(&ide, KEY_EVENT_CHARACTER, 27, 0U);
    assert(!ide.completing && strstr(d->text, "\nCat"));
    type_key(&ide, KEY_EVENT_ENTER, 0, 0U);
    assert(d->text[d->cursor - 1U] == '\n');

    strcpy(d->text, "\tCatalog\n\tCat");
    d->length = d->cursor = strlen(d->text);
    d->top = 0U;
    d->left = 2U;
    ide.editor_x = 19U;
    ide.columns = 40U;
    ide.editor_rows = 4U;
    ide.completing = 1;
    ide.choices_count = 4U;
    ide.choice = 3U;
    CompletionBox box;
    assert(completion_box(&ide, d, &box));
    assert(box.x == 26U && box.y == 2U && box.width == 14U
        && box.height == 2U && box.first == 2U);
    d->top = 1U;
    assert(completion_box(&ide, d, &box) && box.y == 1U);
    d->top = 0U;
    ide.editor_rows = 2U;
    assert(completion_box(&ide, d, &box) && box.y == 0U && box.height == 1U);

    ide.completing = 0;
    ide.editor_rows = 4U;
    GuiEvent click_event = {GUI_EVENT_CLICK, EDITOR_CELLS_ID,
        (int32_t)(27U | (1U << 16)), 0, 0U};
    click(&ide, &click_event);
    assert(d->cursor == strlen("\tCatalog\n") && d->anchor == NO_ANCHOR);
    click_event.key_type = (int32_t)(28U | (1U << 16));
    click(&ide, &click_event);
    assert(d->cursor == strlen("\tCatalog\n\t"));

    memset(&ide, 0, sizeof(ide));
    d = &ide.tabs[0];
    ide.active = 0U;
    ide.window.width = 640U;
    ide.window.height = 54U + 12U * 16U;
    strcpy(d->path, "/DATA/PROJ/MAIN.C");
    strcpy(d->text, "class Example");
    d->length = strlen(d->text);
    d->cursor = 6U;
    d->anchor = d->preferred = NO_ANCHOR;
    assert(render(&ide));
    assert((ide.previous_cells.cells[0][13].attributes & (GUI_CELL_CARET | GUI_CELL_EDITABLE))
        == (GUI_CELL_CARET | GUI_CELL_EDITABLE));
    assert(!(ide.previous_cells.cells[0][0].attributes & GUI_CELL_EDITABLE));
    assert(ide.previous_cells.cells[1][10].attributes & GUI_CELL_EDITABLE);
    assert(!(ide.previous_cells.cells[ide.rows - 1U][10].attributes & GUI_CELL_EDITABLE));

    text_prompt(&ide, FIND);
    type_key(&ide, KEY_EVENT_CHARACTER, 'a', 0U);
    type_key(&ide, KEY_EVENT_CHARACTER, 'b', 0U);
    type_key(&ide, KEY_EVENT_CHARACTER, 'c', 0U);
    type_key(&ide, KEY_EVENT_LEFT, 0, 0U);
    type_key(&ide, KEY_EVENT_CHARACTER, 'X', 0U);
    assert(!strcmp(ide.input, "abXc") && ide.input_cursor == 3U);
    type_key(&ide, KEY_EVENT_LEFT, 0, 0U);
    type_key(&ide, KEY_EVENT_DELETE, 0, 0U);
    type_key(&ide, KEY_EVENT_HOME, 0, 0U);
    type_key(&ide, KEY_EVENT_RIGHT, 0, 0U);
    type_key(&ide, KEY_EVENT_BACKSPACE, 0, 0U);
    type_key(&ide, KEY_EVENT_CHARACTER, 'A', 0U);
    assert(!strcmp(ide.input, "Abc") && ide.input_cursor == 1U);
    assert(render(&ide));
    uint32_t text_x, input_end, input_top, first;
    prompt_input_view(&ide, &text_x, &input_end, &input_top, &first);
    assert((ide.previous_cells.cells[input_top + 1U][text_x + 1U].attributes
        & (GUI_CELL_CARET | GUI_CELL_EDITABLE)) == (GUI_CELL_CARET | GUI_CELL_EDITABLE));
    GuiEvent input_click = {GUI_EVENT_CLICK, EDITOR_CELLS_ID,
        (int32_t)((text_x + 2U) | ((input_top + 1U) << 16)), 0, 0U};
    click(&ide, &input_click);
    type_key(&ide, KEY_EVENT_CHARACTER, 'Z', 0U);
    assert(!strcmp(ide.input, "AbZc") && ide.input_cursor == 3U);
    type_key(&ide, KEY_EVENT_END, 0, 0U);
    assert(ide.input_cursor == 4U);
    text_prompt(&ide, FIND);
    for (uint32_t i = 0U; i < 80U; i++) type_key(&ide, KEY_EVENT_CHARACTER, 'a', 0U);
    assert(render(&ide));
    prompt_input_view(&ide, &text_x, &input_end, &input_top, &first);
    assert(first > 0U && text_x + ide.input_cursor - first < input_end);
    input_click.key_type = (int32_t)(text_x | ((input_top + 1U) << 16));
    click(&ide, &input_click);
    assert(ide.input_cursor == first);
}

int main(void) {
    static Ide ide;
    Document* d = &ide.tabs[0];
    ide.active = 0U;
    strcpy(d->path, "/DATA/PROJ/MAIN.C");
    strcpy(d->text, "a\nb");
    d->length = 3U;
    d->crlf = 1;
    d->revision = 2U;
    d->saved = 1U;
    strcpy(ide.file_dialog.result, "/DATA/PROJ/COPY.C");

    write_result = 1;
    save_as(&ide, 0U);
    assert(ide.prompt == PROMPT_SAVE_AS_OVERWRITE && written.overwrite == 0U);
    assert(strcmp(d->path, "/DATA/PROJ/MAIN.C") == 0 && dirty(d));
    assert(written.size == 4U && memcmp(written.data, "a\r\nb", 4U) == 0);

    write_result = -1;
    save_as(&ide, 1U);
    assert(strcmp(d->path, "/DATA/PROJ/MAIN.C") == 0 && dirty(d));
    write_result = 0;
    save_as(&ide, 1U);
    assert(written.overwrite == 1U && strcmp(d->path, "/DATA/PROJ/COPY.C") == 0 && !dirty(d));

    strcpy(ide.file_dialog.result, "/DATA/PROJ/OTHER.C");
    strcpy(ide.tabs[1].path, "/DATA/PROJ/OTHER.C");
    written.size = 999U;
    save_as(&ide, 0U);
    assert(written.size == 999U && strcmp(d->path, "/DATA/PROJ/COPY.C") == 0);
    strcpy(ide.file_dialog.result, "/OUTSIDE.C");
    save_as(&ide, 0U);
    assert(written.size == 999U && strcmp(d->path, "/DATA/PROJ/COPY.C") == 0);

    memset(&ide, 0, sizeof(ide));
    strcpy(ide.input, "demo");
    ide.project_type_index = 3U;
    project_test = 1;
    project_switch(&ide, 1);
    assert(project_write_count == 4);
    memset(&ide, 0, sizeof(ide));
    strcpy(ide.input, "demo");
    ide.project_type_index = 3U;
    project_write_count = 0;
    fail_library = 1;
    project_switch(&ide, 1);
    assert(project_write_count == 1 && strstr(ide.status, "Could not write PRISMGUI.H"));
    project_test = 0;
    editor_interaction();
    return 0;
}
