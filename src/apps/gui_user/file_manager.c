#include "apps/gui_user/sdk.h"
#include "input/keyboard.h"

typedef struct {
    GuiDirectory directory;
    GuiFileContent file;
    GuiFileEntry selected;
    char name[13];
    char message[GUI_TEXT_MAX];
    uint32_t selected_row;
    int selected_valid, input_active, viewing, confirm_delete;
} FileManager;

static int refresh(FileManager* state) {
    state->selected_valid = 0;
    state->confirm_delete = 0;
    if (gui_call(GUI_SERVICE_DIRECTORY, &state->directory, 0U) != 0) {
        state->directory.count = 0U;
        state->directory.total = 0U;
        gui_copy(state->message, "Cannot read directory.", sizeof(state->message));
        return -1;
    }
    return 0;
}

static int child_path(char* output, const char* parent, const char* name) {
    uint32_t length = 0U, n = 0U;
    while (parent[length] != '\0') length++;
    while (name[n] != '\0') n++;
    if (length + n + 2U > GUI_PATH_MAX) return -1;
    gui_copy(output, parent, GUI_PATH_MAX);
    if (length > 1U) gui_append(output, "/", GUI_PATH_MAX);
    gui_append(output, name, GUI_PATH_MAX);
    return 0;
}

static void render(FileManager* state) {
    GuiScene scene;
    char line[GUI_TEXT_MAX];
    gui_clear(&scene, sizeof(scene));
    gui_component(&scene, GUI_COMPONENT_LABEL, 0U, 12, 8, 490, 24, state->viewing ? state->file.path : state->directory.path);
    gui_component(&scene, GUI_COMPONENT_BUTTON, 1U, 12, 36, 54, 28, state->viewing ? "Back" : "Up");
    if (!state->viewing) {
        gui_component(&scene, GUI_COMPONENT_BUTTON, 2U, 72, 36, 66, 28, "Open");
        gui_component(&scene, GUI_COMPONENT_BUTTON, 3U, 144, 36, 90, 28, "New file");
        gui_component(&scene, GUI_COMPONENT_BUTTON, 4U, 240, 36, 100, 28, "New folder");
        gui_component(&scene, GUI_COMPONENT_BUTTON, 5U, 346, 36, 80, 28,
            state->confirm_delete ? "Confirm" : "Delete");
        gui_component(&scene, GUI_COMPONENT_BUTTON, 6U, 432, 36, 70, 28, "Refresh");
        for (uint32_t i = 0U; i < state->directory.count; i++) {
            gui_copy(line, state->selected_valid && state->selected_row == i ? "> " : "  ", sizeof(line));
            gui_append(line, state->directory.entries[i].directory ? "[DIR]  " : "[FILE] ", sizeof(line));
            gui_append(line, state->directory.entries[i].name, sizeof(line));
            gui_component(&scene, GUI_COMPONENT_ROW, 100U + i, 12, (uint16_t)(70U + i * 22U), 490, 21, line);
        }
        gui_component(&scene, GUI_COMPONENT_BUTTON, 7U, 12, 298, 62, 28, "Prev");
        gui_component(&scene, GUI_COMPONENT_BUTTON, 8U, 80, 298, 62, 28, "Next");
        gui_component(&scene, GUI_COMPONENT_INPUT, 9U, 160, 298, 190, 28, state->name);
        gui_component(&scene, GUI_COMPONENT_LABEL, 0U, 358, 302, 144, 20, "Name (8.3)");
    } else {
        for (uint32_t row = 0U; row < 9U; row++) {
            uint32_t start = row * 30U;
            if (start >= state->file.size) break;
            uint32_t n = 0U;
            while (n < 30U && start + n < state->file.size) {
                char c = state->file.content[start + n];
                line[n++] = c >= 32 && c <= 126 ? c : '.';
            }
            line[n] = '\0';
            gui_component(&scene, GUI_COMPONENT_LABEL, 0U, 12, (uint16_t)(75U + row * 25U), 490, 22, line);
        }
    }
    gui_component(&scene, GUI_COMPONENT_LABEL, 0U, 12, 338, 490, 22, state->message);
    (void)gui_call(GUI_SERVICE_PRESENT, &scene, 0U);
}

static void go_up(FileManager* state) {
    uint32_t length = 0U;
    while (state->directory.path[length] != '\0') length++;
    while (length > 1U && state->directory.path[length - 1U] != '/') length--;
    if (length > 1U) length--;
    state->directory.path[length] = '\0';
    state->directory.offset = 0U;
    refresh(state);
}

static void open_selected(FileManager* state) {
    char path[GUI_PATH_MAX];
    uint32_t name_length = 0U;
    if (!state->selected_valid
        || child_path(path, state->directory.path, state->selected.name) != 0) {
        gui_copy(state->message, "Select an entry first.", sizeof(state->message));
        return;
    }
    if (state->selected.directory) {
        GuiDirectory next;
        gui_clear(&next, sizeof(next));
        gui_copy(next.path, path, sizeof(next.path));
        if (gui_call(GUI_SERVICE_DIRECTORY, &next, 0U) != 0) {
            gui_copy(state->message, "Cannot read directory.", sizeof(state->message));
        } else {
            state->directory = next;
            state->selected_valid = 0;
            state->confirm_delete = 0;
            gui_copy(state->message, "Directory opened.", sizeof(state->message));
        }
    } else {
        while (state->selected.name[name_length] != '\0') name_length++;
        if (name_length >= 4U && state->selected.name[name_length - 4U] == '.'
            && state->selected.name[name_length - 3U] == 'A'
            && state->selected.name[name_length - 2U] == 'P'
            && state->selected.name[name_length - 1U] == 'P') {
            if (gui_call(GUI_SERVICE_TASK_OPEN_PATH, path, 0U) == 0) {
                gui_copy(state->message, "Application opened.", sizeof(state->message));
            } else gui_copy(state->message, "Cannot open GUI application.", sizeof(state->message));
            return;
        }
        if (name_length >= 4U && state->selected.name[name_length - 4U] == '.'
            && state->selected.name[name_length - 3U] == 'B'
            && state->selected.name[name_length - 2U] == 'M'
            && state->selected.name[name_length - 1U] == 'P') {
            if (gui_call(GUI_SERVICE_OPEN_FILE, path, 0U) == 0)
                gui_copy(state->message, "Bitmap opened.", sizeof(state->message));
            else gui_copy(state->message, "Cannot open bitmap viewer.", sizeof(state->message));
            return;
        }
        gui_clear(&state->file, sizeof(state->file));
        gui_copy(state->file.path, path, sizeof(state->file.path));
        if (gui_call(GUI_SERVICE_READ_FILE, &state->file, 0U) != 0) {
            gui_copy(state->message, "Cannot read file.", sizeof(state->message));
        } else {
            state->viewing = 1;
            gui_copy(state->message, state->file.size < state->file.total
                ? "Preview is truncated." : "File preview.", sizeof(state->message));
        }
    }
}

static void mutate(FileManager* state, uint32_t operation) {
    char path[GUI_PATH_MAX];
    const char* name = operation == GUI_SERVICE_DELETE_FILE || operation == GUI_SERVICE_DELETE_DIRECTORY
        ? state->selected.name : state->name;
    if (name[0] == '\0' || child_path(path, state->directory.path, name) != 0) {
        gui_copy(state->message, "Enter a valid 8.3 name.", sizeof(state->message));
        return;
    }
    if (gui_call(operation, path, 0U) != 0) {
        gui_copy(state->message, "Filesystem operation failed.", sizeof(state->message));
    } else {
        if (refresh(state) == 0)
            gui_copy(state->message, "Filesystem operation completed.", sizeof(state->message));
        else gui_copy(state->message, "Operation completed; refresh failed.", sizeof(state->message));
        state->name[0] = '\0';
    }
}

__attribute__((section(".entry"), noreturn))
void _start(void) {
    FileManager state;
    GuiEvent event;
    gui_clear(&state, sizeof(state));
    gui_copy(state.directory.path, "/", sizeof(state.directory.path));
    gui_copy(state.message, "Select an entry, then choose Open.", sizeof(state.message));
    refresh(&state);
    render(&state);
    for (;;) {
        int result = gui_call(GUI_SERVICE_POLL, &event, 0U);
        if (result > 0) {
            if (event.type == GUI_EVENT_CLICK) {
                if (event.id == 1U) {
                    if (state.viewing) state.viewing = 0;
                    else go_up(&state);
                } else if (!state.viewing && event.id == 2U) open_selected(&state);
                else if (!state.viewing && event.id == 3U) mutate(&state, GUI_SERVICE_CREATE_FILE);
                else if (!state.viewing && event.id == 4U) mutate(&state, GUI_SERVICE_CREATE_DIRECTORY);
                else if (!state.viewing && event.id == 5U) {
                    if (!state.selected_valid) gui_copy(state.message, "Select an entry to delete.", sizeof(state.message));
                    else if (!state.confirm_delete) {
                        state.confirm_delete = 1;
                        gui_copy(state.message, "Click Confirm to delete selected entry.", sizeof(state.message));
                    } else {
                        mutate(&state, state.selected.directory ? GUI_SERVICE_DELETE_DIRECTORY : GUI_SERVICE_DELETE_FILE);
                        state.confirm_delete = 0;
                    }
                } else if (!state.viewing && event.id == 6U) refresh(&state);
                else if (!state.viewing && event.id == 7U && state.directory.offset > 0U) {
                    state.directory.offset -= GUI_FILES_PER_PAGE;
                    refresh(&state);
                } else if (!state.viewing && event.id == 8U
                    && state.directory.offset + state.directory.count < state.directory.total) {
                    state.directory.offset += GUI_FILES_PER_PAGE;
                    refresh(&state);
                } else if (!state.viewing && event.id == 9U) state.input_active = 1;
                else if (!state.viewing && event.id >= 100U
                    && event.id - 100U < state.directory.count) {
                    state.selected_row = event.id - 100U;
                    state.selected = state.directory.entries[state.selected_row];
                    state.selected_valid = 1;
                    state.confirm_delete = 0;
                    state.input_active = 0;
                }
            } else if (event.type == GUI_EVENT_KEY && state.input_active && !state.viewing) {
                uint32_t length = 0U;
                while (state.name[length] != '\0') length++;
                if (event.key_type == KEY_EVENT_BACKSPACE && length > 0U) state.name[length - 1U] = '\0';
                else if (event.key_type == KEY_EVENT_CHARACTER && event.character >= 33 && event.character <= 126
                    && event.character != '/' && length + 1U < sizeof(state.name)) {
                    state.name[length] = event.character;
                    state.name[length + 1U] = '\0';
                }
            }
            render(&state);
        }
        gui_yield();
    }
}
