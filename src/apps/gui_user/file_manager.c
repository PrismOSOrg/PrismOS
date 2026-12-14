#include "apps/gui_user/sdk.h"
#include "input/keyboard.h"

enum { DIALOG_NONE, DIALOG_NEW, DIALOG_RENAME };
enum {
    BUTTON_UP = 1, BUTTON_OPEN, BUTTON_NEW, BUTTON_CUT, BUTTON_COPY, BUTTON_PASTE,
    BUTTON_RENAME, BUTTON_DELETE, BUTTON_REFRESH,
    INPUT_NAME = 20, CREATE_FILE, CREATE_FOLDER, CANCEL_DIALOG, APPLY_RENAME,
    PAGE_PREVIOUS = 30, PAGE_NEXT, ROW_FIRST = 100
};

typedef struct {
    GuiDirectory directory;
    GuiFileContent file;
    GuiFileEntry selected;
    char name[13];
    char clipboard[GUI_PATH_MAX];
    char message[GUI_TEXT_MAX];
    uint32_t selected_row;
    int selected_valid, input_active, viewing, confirm_delete, dialog, clipboard_cut, load_failed;
} FileManager;

static int refresh(FileManager* state) {
    state->selected_valid = 0;
    state->confirm_delete = 0;
    if (gui_call(GUI_SERVICE_DIRECTORY, &state->directory, GUI_DIRECTORY_LOAD_ICONS) != 0) {
        state->load_failed = 1;
        state->directory.count = 0U;
        state->directory.total = 0U;
        gui_copy(state->message, "Cannot read this folder.", sizeof(state->message));
        return -1;
    }
    if (state->directory.offset != 0U && state->directory.offset >= state->directory.total) {
        state->directory.offset = state->directory.total == 0U ? 0U
            : ((state->directory.total - 1U) / GUI_FILES_PER_PAGE) * GUI_FILES_PER_PAGE;
        if (gui_call(GUI_SERVICE_DIRECTORY, &state->directory, GUI_DIRECTORY_LOAD_ICONS) != 0) {
            state->load_failed = 1;
            state->directory.count = 0U;
            state->directory.total = 0U;
            gui_copy(state->message, "Cannot read this folder.", sizeof(state->message));
            return -1;
        }
        state->load_failed = 0;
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

static int has_extension(const char* name, const char* extension) {
    uint32_t length = 0U;
    while (name[length] != '\0') length++;
    if (length < 4U || name[length - 4U] != '.') return 0;
    for (uint32_t i = 0U; i < 3U; i++) {
        char c = name[length - 3U + i];
        if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
        if (c != extension[i]) return 0;
    }
    return 1;
}

static void row_text(char* text, const GuiFileEntry* entry) {
    uint32_t length = 1U;
    text[0] = entry->directory ? 'D' : has_extension(entry->name, "APP") ? 'A'
        : has_extension(entry->name, "BMP") ? 'I' : 'F';
    while (length <= 12U && entry->name[length - 1U] != '\0') {
        text[length] = entry->name[length - 1U];
        length++;
    }
    while (length <= 12U) text[length++] = ' ';
    text[length] = '\0';
    if (entry->directory) gui_append(text, "--", GUI_TEXT_MAX);
    else {
        char size[GUI_TEXT_MAX];
        show_size(size, entry->size);
        gui_append(text, size, GUI_TEXT_MAX);
    }
}

static void location_text(char* text, const char* path) {
    uint32_t length = 0U;
    while (path[length] != '\0') length++;
    gui_copy(text, "Location: ", GUI_TEXT_MAX);
    if (length > 32U) {
        gui_append(text, "...", GUI_TEXT_MAX);
        path += length - 32U;
    }
    gui_append(text, path, GUI_TEXT_MAX);
}

static void render(FileManager* state) {
    GuiScene scene;
    char line[GUI_TEXT_MAX], number[11];
    gui_clear(&scene, sizeof(scene));
    if (state->dialog == DIALOG_NONE)
        gui_component(&scene, GUI_COMPONENT_BUTTON, BUTTON_UP, 8U, 5U, 54U, 27U,
            state->viewing ? "Back" : "Up");
    location_text(line, state->viewing ? state->file.path : state->directory.path);
    gui_component(&scene, GUI_COMPONENT_LABEL, 0U, 70U, 8U, 360U, 22U, line);
    if (!state->viewing && state->dialog == DIALOG_NONE)
        gui_component(&scene, GUI_COMPONENT_BUTTON, BUTTON_REFRESH, 436U, 5U, 80U, 27U, "Refresh");

    if (!state->viewing) {
        if (state->dialog == DIALOG_NONE) {
            gui_component(&scene, GUI_COMPONENT_BUTTON, BUTTON_OPEN, 8U, 40U, 58U, 27U, "Open");
            gui_component(&scene, GUI_COMPONENT_BUTTON, BUTTON_NEW, 70U, 40U, 54U, 27U, "New");
            gui_component(&scene, GUI_COMPONENT_BUTTON, BUTTON_CUT, 128U, 40U, 44U, 27U, "Cut");
            gui_component(&scene, GUI_COMPONENT_BUTTON, BUTTON_COPY, 176U, 40U, 54U, 27U, "Copy");
            gui_component(&scene, GUI_COMPONENT_BUTTON, BUTTON_PASTE, 234U, 40U, 58U, 27U, "Paste");
            gui_component(&scene, GUI_COMPONENT_BUTTON, BUTTON_RENAME, 296U, 40U, 74U, 27U, "Rename");
            gui_component(&scene, GUI_COMPONENT_BUTTON, BUTTON_DELETE, 374U, 40U, 88U, 27U,
                state->confirm_delete ? "Confirm" : "Delete");
        } else {
            gui_component(&scene, GUI_COMPONENT_INPUT, INPUT_NAME, 8U, 40U, 218U, 27U, state->name);
            if (state->dialog == DIALOG_NEW) {
                gui_component(&scene, GUI_COMPONENT_BUTTON, CREATE_FILE, 232U, 40U, 92U, 27U, "Create file");
                gui_component(&scene, GUI_COMPONENT_BUTTON, CREATE_FOLDER, 330U, 40U, 110U, 27U, "Create folder");
                gui_component(&scene, GUI_COMPONENT_BUTTON, CANCEL_DIALOG, 446U, 40U, 70U, 27U, "Cancel");
            } else {
                gui_component(&scene, GUI_COMPONENT_BUTTON, APPLY_RENAME, 232U, 40U, 110U, 27U, "Save name");
                gui_component(&scene, GUI_COMPONENT_BUTTON, CANCEL_DIALOG, 350U, 40U, 72U, 27U, "Cancel");
            }
        }

        gui_copy(line, "Name (", sizeof(line));
        if (state->directory.count != 0U) {
            gui_number(number, state->directory.offset + 1U);
            gui_append(line, number, sizeof(line));
            gui_append(line, "-", sizeof(line));
            gui_number(number, state->directory.offset + state->directory.count);
            gui_append(line, number, sizeof(line));
            gui_append(line, " of ", sizeof(line));
        }
        gui_number(number, state->directory.total);
        gui_append(line, number, sizeof(line));
        gui_append(line, ")", sizeof(line));
        gui_component(&scene, GUI_COMPONENT_FILE_HEADER, 0U, 8U, 77U, 508U, 20U, line);
        for (uint32_t i = 0U; i < state->directory.count; i++) {
            const GuiFileEntry* entry = &state->directory.entries[i];
            row_text(line, entry);
            gui_component(&scene, state->selected_valid && state->selected_row == i
                ? GUI_COMPONENT_FILE_ROW_SELECTED : GUI_COMPONENT_FILE_ROW, ROW_FIRST + i, 8U,
                (uint16_t)(101U + i * 20U), 508U, 20U, line);
        }
        if (state->directory.total == 0U && !state->load_failed)
            gui_component(&scene, GUI_COMPONENT_LABEL, 0U, 38U, 130U, 300U, 22U, "This folder is empty.");
        if (state->directory.offset > 0U)
            gui_component(&scene, GUI_COMPONENT_BUTTON, PAGE_PREVIOUS, 344U, 309U, 86U, 25U, "Previous");
        if (state->directory.offset + state->directory.count < state->directory.total)
            gui_component(&scene, GUI_COMPONENT_BUTTON, PAGE_NEXT, 436U, 309U, 80U, 25U, "Next");
        gui_component(&scene, GUI_COMPONENT_LABEL, 0U, 8U, 337U, 508U, 20U, state->message);
    } else {
        gui_component(&scene, GUI_COMPONENT_LABEL, 0U, 12U, 44U, 490U, 22U, "File preview");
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
        gui_component(&scene, GUI_COMPONENT_LABEL, 0U, 12U, 337U, 490U, 20U, state->message);
    }
    (void)gui_call(GUI_SERVICE_PRESENT, &scene, 0U);
}

static int navigate_to(FileManager* state, const char* path) {
    GuiDirectory next;
    gui_clear(&next, sizeof(next));
    gui_copy(next.path, path, sizeof(next.path));
    if (gui_call(GUI_SERVICE_DIRECTORY, &next, GUI_DIRECTORY_LOAD_ICONS) != 0) {
        gui_copy(state->message, "Cannot open this folder.", sizeof(state->message));
        return -1;
    }
    state->directory = next;
    state->selected_valid = 0;
    state->confirm_delete = 0;
    state->load_failed = 0;
    state->viewing = 0;
    gui_copy(state->message, "Select an item, then press Open or Enter.", sizeof(state->message));
    return 0;
}

static void go_up(FileManager* state) {
    char path[GUI_PATH_MAX];
    uint32_t length = 0U;
    gui_copy(path, state->directory.path, sizeof(path));
    while (path[length] != '\0') length++;
    while (length > 1U && path[length - 1U] != '/') length--;
    if (length > 1U) length--;
    path[length] = '\0';
    (void)navigate_to(state, path);
}

static void open_selected(FileManager* state) {
    char path[GUI_PATH_MAX];
    if (!state->selected_valid) {
        gui_copy(state->message, "Select an item to open.", sizeof(state->message));
        return;
    }
    if (child_path(path, state->directory.path, state->selected.name) != 0) {
        gui_copy(state->message, "Selected item path is too long.", sizeof(state->message));
        return;
    }
    if (state->selected.directory) {
        (void)navigate_to(state, path);
        return;
    }

    if (has_extension(state->selected.name, "APP")) {
        if (gui_call(GUI_SERVICE_TASK_OPEN_PATH, path, 0U) == 0)
            gui_copy(state->message, "Application opened.", sizeof(state->message));
        else gui_copy(state->message, "Cannot open this application.", sizeof(state->message));
        return;
    }
    if (has_extension(state->selected.name, "BMP")) {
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
    state->input_active = 1;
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
    state->input_active = 1;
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
    state->confirm_delete = 0;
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
    gui_copy(state->message, "Select an item, then press Open or Enter.", sizeof(state->message));
}

static void select_row(FileManager* state, uint32_t row) {
    if (row >= state->directory.count) return;
    state->selected_row = row;
    state->selected = state->directory.entries[row];
    state->selected_valid = 1;
    state->confirm_delete = 0;
    state->input_active = 0;
    gui_copy(state->message, "Selected: ", sizeof(state->message));
    gui_append(state->message, state->selected.name, sizeof(state->message));
    gui_append(state->message, "  |  Enter to open", sizeof(state->message));
}

static int change_page(FileManager* state, int forward) {
    if (forward) {
        if (state->directory.offset + state->directory.count >= state->directory.total) return 0;
        state->directory.offset += GUI_FILES_PER_PAGE;
    } else {
        if (state->directory.offset == 0U) return 0;
        state->directory.offset = state->directory.offset > GUI_FILES_PER_PAGE
            ? state->directory.offset - GUI_FILES_PER_PAGE : 0U;
    }
    if (refresh(state) != 0) return 0;
    gui_copy(state->message, "Select an item, then press Open or Enter.", sizeof(state->message));
    return 1;
}

static void leave_preview(FileManager* state) {
    state->viewing = 0;
    gui_copy(state->message, "Select an item, then press Open or Enter.", sizeof(state->message));
}

static void handle_key(FileManager* state, const GuiEvent* event) {
    int ctrl = (event->modifiers & KEY_MOD_CTRL) != 0U;
    int key = event->key_type;
    char lower = event->character >= 'A' && event->character <= 'Z'
        ? (char)(event->character - 'A' + 'a') : event->character;
    if (state->viewing) {
        if (key == KEY_EVENT_CHARACTER && event->character == 27) leave_preview(state);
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
    if (state->confirm_delete && key != KEY_EVENT_DELETE
        && !(key == KEY_EVENT_CHARACTER && event->character == 27)) {
        state->confirm_delete = 0;
        gui_copy(state->message, "Deletion cancelled.", sizeof(state->message));
    }
    if (key == KEY_EVENT_COPY) (void)set_clipboard(state, 0);
    else if (key == KEY_EVENT_PASTE) paste_file(state);
    else if (key == KEY_EVENT_CHARACTER && ctrl && lower == 'x') (void)set_clipboard(state, 1);
    else if (key == KEY_EVENT_CHARACTER && ctrl && lower == 'n') open_new_dialog(state);
    else if (key == KEY_EVENT_CHARACTER && ctrl && lower == 'r') {
        if (refresh(state) == 0) gui_copy(state->message, "Folder refreshed.", sizeof(state->message));
    }
    else if (key == KEY_EVENT_UP) {
        if (!state->selected_valid) select_row(state, 0U);
        else if (state->selected_row > 0U) select_row(state, state->selected_row - 1U);
        else if (change_page(state, 0) && state->directory.count > 0U)
            select_row(state, state->directory.count - 1U);
    } else if (key == KEY_EVENT_DOWN) {
        if (!state->selected_valid) select_row(state, 0U);
        else if (state->selected_row + 1U < state->directory.count)
            select_row(state, state->selected_row + 1U);
        else if (change_page(state, 1)) select_row(state, 0U);
    }
    else if (key == KEY_EVENT_BACKSPACE) go_up(state);
    else if (key == KEY_EVENT_ENTER) open_selected(state);
    else if (key == KEY_EVENT_DELETE) delete_selected(state);
    else if (key == KEY_EVENT_CHARACTER && event->character == 27 && state->dialog != DIALOG_NONE)
        cancel_dialog(state);
    else if (key == KEY_EVENT_CHARACTER && event->character == 27 && state->confirm_delete) {
        state->confirm_delete = 0;
        gui_copy(state->message, "Deletion cancelled.", sizeof(state->message));
    }
}

static void handle_click(FileManager* state, uint32_t id) {
    if (state->dialog != DIALOG_NONE) {
        if (id == INPUT_NAME) state->input_active = 1;
        else if (id == CANCEL_DIALOG) cancel_dialog(state);
        else if (state->dialog == DIALOG_NEW && id == CREATE_FILE) create_entry(state, 0);
        else if (state->dialog == DIALOG_NEW && id == CREATE_FOLDER) create_entry(state, 1);
        else if (state->dialog == DIALOG_RENAME && id == APPLY_RENAME) rename_selected(state);
        return;
    }
    if (state->confirm_delete && id != BUTTON_DELETE) {
        state->confirm_delete = 0;
        gui_copy(state->message, "Deletion cancelled.", sizeof(state->message));
    }
    if (id == BUTTON_UP) {
        if (state->viewing) leave_preview(state);
        else go_up(state);
    } else if (state->viewing) return;
    else if (id == BUTTON_OPEN) open_selected(state);
    else if (id == BUTTON_NEW) open_new_dialog(state);
    else if (id == BUTTON_CUT) (void)set_clipboard(state, 1);
    else if (id == BUTTON_COPY) (void)set_clipboard(state, 0);
    else if (id == BUTTON_PASTE) paste_file(state);
    else if (id == BUTTON_RENAME) open_rename_dialog(state);
    else if (id == BUTTON_DELETE) delete_selected(state);
    else if (id == BUTTON_REFRESH) {
        if (refresh(state) == 0) gui_copy(state->message, "Folder refreshed.", sizeof(state->message));
    } else if (id == PAGE_PREVIOUS) (void)change_page(state, 0);
    else if (id == PAGE_NEXT) (void)change_page(state, 1);
    else if (id >= ROW_FIRST && id - ROW_FIRST < state->directory.count)
        select_row(state, id - ROW_FIRST);
}

__attribute__((section(".entry"), noreturn))
void _start(void) {
    FileManager state;
    GuiEvent event;
    gui_clear(&state, sizeof(state));
    gui_copy(state.directory.path, "/", sizeof(state.directory.path));
    gui_copy(state.message, "Select an item, then press Open or Enter.", sizeof(state.message));
    refresh(&state);
    render(&state);
    for (;;) {
        int result = gui_call(GUI_SERVICE_POLL, &event, 0U);
        if (result > 0) {
            if (event.type == GUI_EVENT_CLICK) {
                handle_click(&state, event.id);
            } else if (event.type == GUI_EVENT_KEY) {
                handle_key(&state, &event);
            }
            render(&state);
        }
        gui_yield();
    }
}
