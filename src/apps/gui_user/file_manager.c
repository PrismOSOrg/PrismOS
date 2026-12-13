#include "apps/gui_user/sdk.h"
#include "input/keyboard.h"

enum { DIALOG_NONE, DIALOG_NEW, DIALOG_RENAME };
enum {
    BUTTON_UP = 1, BUTTON_OPEN, BUTTON_NEW, BUTTON_CUT, BUTTON_COPY, BUTTON_PASTE,
    BUTTON_RENAME, BUTTON_DELETE, BUTTON_REFRESH, ROW_FIRST = 100,
    INPUT_NAME = 20, CREATE_FILE, CREATE_FOLDER, CANCEL_DIALOG, APPLY_RENAME
};

typedef struct {
    GuiDirectory directory;
    GuiFileContent file;
    GuiFileEntry selected;
    char name[13];
    char clipboard[GUI_PATH_MAX];
    char message[GUI_TEXT_MAX];
    uint32_t selected_row;
    int selected_valid, input_active, viewing, confirm_delete, dialog, clipboard_cut;
} FileManager;

static int refresh(FileManager* state) {
    state->selected_valid = 0;
    state->confirm_delete = 0;
    if (gui_call(GUI_SERVICE_DIRECTORY, &state->directory, 0U) != 0) {
        state->directory.count = 0U;
        state->directory.total = 0U;
        gui_copy(state->message, "Cannot read this folder.", sizeof(state->message));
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

static const char* path_leaf(const char* path) {
    uint32_t length = 0U, leaf = 0U;
    while (path[length] != '\0') {
        if (path[length] == '/') leaf = length + 1U;
        length++;
    }
    return path + leaf;
}

static void show_size(char* output, uint32_t size) {
    char number[11];
    gui_number(number, size);
    gui_copy(output, number, GUI_TEXT_MAX);
    gui_append(output, " B", GUI_TEXT_MAX);
}

static void render(FileManager* state) {
    GuiScene scene;
    char line[GUI_TEXT_MAX], size[GUI_TEXT_MAX];
    gui_clear(&scene, sizeof(scene));
    gui_component(&scene, GUI_COMPONENT_LABEL, 0U, 10U, 8U, 420U, 24U,
        state->viewing ? state->file.path : state->directory.path);
    gui_component(&scene, GUI_COMPONENT_BUTTON, BUTTON_UP, 440U, 7U, 62U, 27U,
        state->viewing ? "Back" : "Up");

    if (!state->viewing) {
        if (state->dialog == DIALOG_NONE) {
            gui_component(&scene, GUI_COMPONENT_BUTTON, BUTTON_OPEN, 8U, 38U, 54U, 28U, "Open");
            gui_component(&scene, GUI_COMPONENT_BUTTON, BUTTON_NEW, 66U, 38U, 54U, 28U, "New");
            gui_component(&scene, GUI_COMPONENT_BUTTON, BUTTON_CUT, 124U, 38U, 44U, 28U, "Cut");
            gui_component(&scene, GUI_COMPONENT_BUTTON, BUTTON_COPY, 172U, 38U, 50U, 28U, "Copy");
            gui_component(&scene, GUI_COMPONENT_BUTTON, BUTTON_PASTE, 226U, 38U, 54U, 28U, "Paste");
            gui_component(&scene, GUI_COMPONENT_BUTTON, BUTTON_RENAME, 284U, 38U, 62U, 28U, "Rename");
            gui_component(&scene, GUI_COMPONENT_BUTTON, BUTTON_DELETE, 350U, 38U, 62U, 28U,
                state->confirm_delete ? "Confirm" : "Delete");
            gui_component(&scene, GUI_COMPONENT_BUTTON, BUTTON_REFRESH, 416U, 38U, 86U, 28U, "Refresh");
        } else {
            gui_component(&scene, GUI_COMPONENT_INPUT, INPUT_NAME, 8U, 38U, 218U, 28U, state->name);
            if (state->dialog == DIALOG_NEW) {
                gui_component(&scene, GUI_COMPONENT_BUTTON, CREATE_FILE, 232U, 38U, 92U, 28U, "Create file");
                gui_component(&scene, GUI_COMPONENT_BUTTON, CREATE_FOLDER, 330U, 38U, 100U, 28U, "Create folder");
                gui_component(&scene, GUI_COMPONENT_BUTTON, CANCEL_DIALOG, 436U, 38U, 66U, 28U, "Cancel");
            } else {
                gui_component(&scene, GUI_COMPONENT_BUTTON, APPLY_RENAME, 232U, 38U, 110U, 28U, "Save name");
                gui_component(&scene, GUI_COMPONENT_BUTTON, CANCEL_DIALOG, 350U, 38U, 72U, 28U, "Cancel");
            }
        }

        gui_component(&scene, GUI_COMPONENT_LABEL, 0U, 12U, 72U, 490U, 18U,
            "NAME                                              TYPE         SIZE");
        for (uint32_t i = 0U; i < state->directory.count; i++) {
            const GuiFileEntry* entry = &state->directory.entries[i];
            gui_copy(line, state->selected_valid && state->selected_row == i ? "> " : "  ", sizeof(line));
            gui_append(line, entry->name, sizeof(line));
            gui_append(line, entry->directory ? "                  Folder" : "                  File", sizeof(line));
            if (entry->directory) gui_append(line, "             --", sizeof(line));
            else {
                show_size(size, entry->size);
                gui_append(line, "             ", sizeof(line));
                gui_append(line, size, sizeof(line));
            }
            gui_component(&scene, GUI_COMPONENT_ROW, ROW_FIRST + i, 10U,
                (uint16_t)(92U + i * 22U), 492U, 20U, line);
        }
        gui_component(&scene, GUI_COMPONENT_BUTTON, 30U, 10U, 318U, 64U, 27U, "Previous");
        gui_component(&scene, GUI_COMPONENT_BUTTON, 31U, 80U, 318U, 64U, 27U, "Next");
        gui_component(&scene, GUI_COMPONENT_LABEL, 0U, 154U, 321U, 348U, 22U, state->message);
    } else {
        for (uint32_t row = 0U; row < 9U; row++) {
            uint32_t start = row * 30U, n = 0U;
            if (start >= state->file.size) break;
            while (n < 30U && start + n < state->file.size) {
                char c = state->file.content[start + n];
                line[n++] = c >= 32 && c <= 126 ? c : '.';
            }
            line[n] = '\0';
            gui_component(&scene, GUI_COMPONENT_LABEL, 0U, 12U, (uint16_t)(78U + row * 26U),
                490U, 22U, line);
        }
        gui_component(&scene, GUI_COMPONENT_LABEL, 0U, 12U, 326U, 490U, 22U, state->message);
    }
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
    if (!state->selected_valid || child_path(path, state->directory.path, state->selected.name) != 0) {
        gui_copy(state->message, "Select an item to open.", sizeof(state->message));
        return;
    }
    if (state->selected.directory) {
        GuiDirectory next;
        gui_clear(&next, sizeof(next));
        gui_copy(next.path, path, sizeof(next.path));
        if (gui_call(GUI_SERVICE_DIRECTORY, &next, 0U) != 0) {
            gui_copy(state->message, "Cannot open this folder.", sizeof(state->message));
        } else {
            state->directory = next;
            state->selected_valid = 0;
            state->confirm_delete = 0;
            gui_copy(state->message, "Folder opened.", sizeof(state->message));
        }
        return;
    }

    while (state->selected.name[name_length] != '\0') name_length++;
    if (name_length >= 4U && state->selected.name[name_length - 4U] == '.'
        && state->selected.name[name_length - 3U] == 'A'
        && state->selected.name[name_length - 2U] == 'P'
        && state->selected.name[name_length - 1U] == 'P') {
        if (gui_call(GUI_SERVICE_TASK_OPEN_PATH, path, 0U) == 0)
            gui_copy(state->message, "Application opened.", sizeof(state->message));
        else gui_copy(state->message, "Cannot open this application.", sizeof(state->message));
        return;
    }
    if (name_length >= 4U && state->selected.name[name_length - 4U] == '.'
        && state->selected.name[name_length - 3U] == 'B'
        && state->selected.name[name_length - 2U] == 'M'
        && state->selected.name[name_length - 1U] == 'P') {
        if (gui_call(GUI_SERVICE_OPEN_FILE, path, 0U) == 0)
            gui_copy(state->message, "Image opened.", sizeof(state->message));
        else gui_copy(state->message, "Cannot open this image.", sizeof(state->message));
        return;
    }

    gui_clear(&state->file, sizeof(state->file));
    gui_copy(state->file.path, path, sizeof(state->file.path));
    if (gui_call(GUI_SERVICE_READ_FILE, &state->file, 0U) != 0) {
        gui_copy(state->message, "Cannot preview this file.", sizeof(state->message));
    } else {
        state->viewing = 1;
        gui_copy(state->message, state->file.size < state->file.total
            ? "Preview is truncated." : "Text preview.", sizeof(state->message));
    }
}

static void open_new_dialog(FileManager* state) {
    state->dialog = DIALOG_NEW;
    state->input_active = 0;
    state->name[0] = '\0';
    state->confirm_delete = 0;
    gui_copy(state->message, "Names must use FAT 8.3 format.", sizeof(state->message));
}

static void create_entry(FileManager* state, int directory) {
    char path[GUI_PATH_MAX];
    uint32_t operation = directory ? GUI_SERVICE_CREATE_DIRECTORY : GUI_SERVICE_CREATE_FILE;
    if (state->name[0] == '\0' || child_path(path, state->directory.path, state->name) != 0) {
        gui_copy(state->message, "Enter a valid 8.3 name.", sizeof(state->message));
        return;
    }
    if (gui_call(operation, path, 0U) != 0) {
        gui_copy(state->message, "Could not create item; check its name.", sizeof(state->message));
        return;
    }
    state->dialog = DIALOG_NONE;
    state->input_active = 0;
    state->name[0] = '\0';
    if (refresh(state) == 0)
        gui_copy(state->message, directory ? "Folder created." : "File created.", sizeof(state->message));
}

static void open_rename_dialog(FileManager* state) {
    if (!state->selected_valid) {
        gui_copy(state->message, "Select an item to rename.", sizeof(state->message));
        return;
    }
    state->dialog = DIALOG_RENAME;
    state->input_active = 0;
    gui_copy(state->name, state->selected.name, sizeof(state->name));
    state->confirm_delete = 0;
    gui_copy(state->message, "Enter a new 8.3 name.", sizeof(state->message));
}

static void rename_selected(FileManager* state) {
    GuiFileRename request;
    if (!state->selected_valid || state->name[0] == '\0'
        || child_path(request.path, state->directory.path, state->selected.name) != 0) {
        gui_copy(state->message, "Select an item and enter a name.", sizeof(state->message));
        return;
    }
    gui_copy(request.name, state->name, sizeof(request.name));
    if (gui_call(GUI_SERVICE_FILE_RENAME, &request, 0U) != 0) {
        gui_copy(state->message, "Rename failed; check the 8.3 name.", sizeof(state->message));
        return;
    }
    state->dialog = DIALOG_NONE;
    state->input_active = 0;
    state->name[0] = '\0';
    if (refresh(state) == 0) gui_copy(state->message, "Item renamed.", sizeof(state->message));
}

static int set_clipboard(FileManager* state, int cut) {
    if (!state->selected_valid) {
        gui_copy(state->message, "Select a file first.", sizeof(state->message));
        return -1;
    }
    if (state->selected.directory) {
        gui_copy(state->message, "Cut and copy currently support files.", sizeof(state->message));
        return -1;
    }
    if (child_path(state->clipboard, state->directory.path, state->selected.name) != 0) {
        gui_copy(state->message, "File path is too long.", sizeof(state->message));
        return -1;
    }
    state->clipboard_cut = cut;
    gui_copy(state->message, cut ? "File marked to move." : "File copied to clipboard.", sizeof(state->message));
    return 0;
}

static void paste_file(FileManager* state) {
    GuiFileTransfer transfer;
    if (state->clipboard[0] == '\0') {
        gui_copy(state->message, "Clipboard is empty.", sizeof(state->message));
        return;
    }
    gui_copy(transfer.source, state->clipboard, sizeof(transfer.source));
    if (child_path(transfer.destination, state->directory.path, path_leaf(state->clipboard)) != 0) {
        gui_copy(state->message, "Destination path is too long.", sizeof(state->message));
        return;
    }
    transfer.move = state->clipboard_cut != 0;
    int result = gui_call(GUI_SERVICE_FILE_TRANSFER, &transfer, 0U);
    if (result == 0) {
        if (transfer.move) state->clipboard[0] = '\0';
        if (refresh(state) == 0)
            gui_copy(state->message, transfer.move ? "File moved here." : "File pasted here.", sizeof(state->message));
    } else if (result == 1) {
        state->clipboard[0] = '\0';
        (void)refresh(state);
        gui_copy(state->message, "Copied, but original could not be removed.", sizeof(state->message));
    } else {
        gui_copy(state->message, "Paste failed; check the name and destination.", sizeof(state->message));
    }
}

static void delete_selected(FileManager* state) {
    char path[GUI_PATH_MAX];
    if (!state->selected_valid) {
        gui_copy(state->message, "Select an item to delete.", sizeof(state->message));
        return;
    }
    if (!state->confirm_delete) {
        state->confirm_delete = 1;
        gui_copy(state->message, "Press Delete again to confirm.", sizeof(state->message));
        return;
    }
    if (child_path(path, state->directory.path, state->selected.name) != 0) {
        gui_copy(state->message, "Selected item path is too long.", sizeof(state->message));
        return;
    }
    int result = gui_call(state->selected.directory ? GUI_SERVICE_DELETE_DIRECTORY : GUI_SERVICE_DELETE_FILE,
        path, 0U);
    if (result != 0) {
        gui_copy(state->message, state->selected.directory ? "Folder must be empty to delete." : "Could not delete this file.",
            sizeof(state->message));
    } else if (refresh(state) == 0) {
        gui_copy(state->message, "Item deleted.", sizeof(state->message));
    }
}

static void cancel_dialog(FileManager* state) {
    state->dialog = DIALOG_NONE;
    state->input_active = 0;
    state->name[0] = '\0';
    gui_copy(state->message, "Ready.", sizeof(state->message));
}

static void handle_key(FileManager* state, const GuiEvent* event) {
    int ctrl = (event->modifiers & KEY_MOD_CTRL) != 0U;
    int key = event->key_type;
    char lower = event->character >= 'A' && event->character <= 'Z'
        ? (char)(event->character - 'A' + 'a') : event->character;
    if (state->viewing) {
        if (key == KEY_EVENT_CHARACTER && event->character == 27) state->viewing = 0;
        return;
    }
    if (state->input_active && state->dialog != DIALOG_NONE) {
        uint32_t length = 0U;
        while (state->name[length] != '\0') length++;
        if (key == KEY_EVENT_BACKSPACE && length > 0U) state->name[length - 1U] = '\0';
        else if (key == KEY_EVENT_DELETE || (ctrl && lower == 'a')) state->name[0] = '\0';
        else if (key == KEY_EVENT_CHARACTER && event->character >= 33 && event->character <= 126
            && event->character != '/' && event->character != '\\' && length + 1U < sizeof(state->name)) {
            state->name[length] = event->character;
            state->name[length + 1U] = '\0';
        } else if (key == KEY_EVENT_ENTER) {
            if (state->dialog == DIALOG_RENAME) rename_selected(state);
            else create_entry(state, 0);
        } else if (key == KEY_EVENT_CHARACTER && event->character == 27) cancel_dialog(state);
        return;
    }
    if (key == KEY_EVENT_COPY) (void)set_clipboard(state, 0);
    else if (key == KEY_EVENT_PASTE) paste_file(state);
    else if (key == KEY_EVENT_CHARACTER && ctrl && lower == 'x') (void)set_clipboard(state, 1);
    else if (key == KEY_EVENT_CHARACTER && ctrl && lower == 'n') open_new_dialog(state);
    else if (key == KEY_EVENT_CHARACTER && ctrl && lower == 'r') (void)refresh(state);
    else if (key == KEY_EVENT_ENTER) open_selected(state);
    else if (key == KEY_EVENT_DELETE) delete_selected(state);
    else if (key == KEY_EVENT_CHARACTER && event->character == 27 && state->dialog != DIALOG_NONE)
        cancel_dialog(state);
}

__attribute__((section(".entry"), noreturn))
void _start(void) {
    FileManager state;
    GuiEvent event;
    gui_clear(&state, sizeof(state));
    gui_copy(state.directory.path, "/", sizeof(state.directory.path));
    gui_copy(state.message, "Select an item. Enter opens; Ctrl+C/X/V copy, cut, paste.", sizeof(state.message));
    refresh(&state);
    render(&state);
    for (;;) {
        int result = gui_call(GUI_SERVICE_POLL, &event, 0U);
        if (result > 0) {
            if (event.type == GUI_EVENT_CLICK) {
                if (event.id == BUTTON_UP) {
                    if (state.viewing) state.viewing = 0;
                    else go_up(&state);
                } else if (!state.viewing && event.id == BUTTON_OPEN) open_selected(&state);
                else if (!state.viewing && event.id == BUTTON_NEW) open_new_dialog(&state);
                else if (!state.viewing && event.id == BUTTON_CUT) (void)set_clipboard(&state, 1);
                else if (!state.viewing && event.id == BUTTON_COPY) (void)set_clipboard(&state, 0);
                else if (!state.viewing && event.id == BUTTON_PASTE) paste_file(&state);
                else if (!state.viewing && event.id == BUTTON_RENAME) open_rename_dialog(&state);
                else if (!state.viewing && event.id == BUTTON_DELETE) delete_selected(&state);
                else if (!state.viewing && event.id == BUTTON_REFRESH) (void)refresh(&state);
                else if (!state.viewing && event.id == CREATE_FILE) create_entry(&state, 0);
                else if (!state.viewing && event.id == CREATE_FOLDER) create_entry(&state, 1);
                else if (!state.viewing && event.id == APPLY_RENAME) rename_selected(&state);
                else if (!state.viewing && event.id == CANCEL_DIALOG) cancel_dialog(&state);
                else if (!state.viewing && event.id == INPUT_NAME) state.input_active = 1;
                else if (!state.viewing && event.id == 30U && state.directory.offset > 0U) {
                    state.directory.offset -= GUI_FILES_PER_PAGE;
                    (void)refresh(&state);
                } else if (!state.viewing && event.id == 31U
                    && state.directory.offset + state.directory.count < state.directory.total) {
                    state.directory.offset += GUI_FILES_PER_PAGE;
                    (void)refresh(&state);
                } else if (!state.viewing && event.id >= ROW_FIRST
                    && event.id - ROW_FIRST < state.directory.count) {
                    state.selected_row = event.id - ROW_FIRST;
                    state.selected = state.directory.entries[state.selected_row];
                    state.selected_valid = 1;
                    state.confirm_delete = 0;
                    state.input_active = 0;
                }
            } else if (event.type == GUI_EVENT_KEY) {
                handle_key(&state, &event);
            }
            render(&state);
        }
        gui_yield();
    }
}
