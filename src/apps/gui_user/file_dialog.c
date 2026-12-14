#include "apps/gui_user/file_dialog.h"
#include "input/keyboard.h"

enum { UP = 1000, NAME, ACCEPT, CANCEL, PREVIOUS, NEXT, ROW = 1010 };

static uint32_t length(const char* text) {
    uint32_t n = 0U;
    while (text[n] != '\0') n++;
    return n;
}

static int navigate(GuiFileDialog* dialog, const char* path, uint32_t offset) {
    GuiDirectory next;
    gui_clear(&next, sizeof(next));
    gui_copy(next.path, path, sizeof(next.path));
    next.offset = offset;
    if (gui_call(GUI_SERVICE_DIRECTORY, &next, 0U) != 0) {
        gui_copy(dialog->message, "Cannot read this folder.", sizeof(dialog->message));
        return 0;
    }
    dialog->directory = next;
    dialog->selected = GUI_FILES_PER_PAGE;
    dialog->top = 0U;
    dialog->message[0] = '\0';
    return 1;
}

static int join(char* out, const char* parent, const char* name) {
    uint32_t p = length(parent), n = length(name);
    if (n == 0U || p + n + (p > 1U ? 1U : 0U) >= GUI_PATH_MAX) return 0;
    for (uint32_t i = 0U; i < n; i++)
        if (name[i] == '/' || name[i] == '\\') return 0;
    if ((n == 1U && name[0] == '.') || (n == 2U && name[0] == '.' && name[1] == '.')) return 0;
    gui_copy(out, parent, GUI_PATH_MAX);
    if (p > 1U) gui_append(out, "/", GUI_PATH_MAX);
    gui_append(out, name, GUI_PATH_MAX);
    return 1;
}

void file_dialog_begin(GuiFileDialog* dialog, int mode, const char* directory, const char* name) {
    gui_clear(dialog, sizeof(*dialog));
    dialog->mode = mode;
    dialog->focus_name = mode != FILE_DIALOG_FOLDER;
    gui_copy(dialog->name, name, sizeof(dialog->name));
    dialog->cursor = length(dialog->name);
    gui_copy(dialog->directory.path, directory, sizeof(dialog->directory.path));
    (void)navigate(dialog, directory, 0U);
}

void file_dialog_scene(GuiFileDialog* dialog, GuiScene* scene, uint32_t width, uint32_t height) {
    char text[GUI_TEXT_MAX];
    uint32_t row_width = width > 16U ? width - 16U : 1U;
    uint32_t bottom = height > 54U ? height - 54U : 0U;
    uint32_t list_height = bottom > 72U ? bottom - 72U : 0U;
    dialog->visible_rows = list_height / 20U;
    if (dialog->visible_rows > GUI_FILES_PER_PAGE) dialog->visible_rows = GUI_FILES_PER_PAGE;
    if (dialog->visible_rows == 0U) dialog->visible_rows = 1U;
    if (dialog->top >= dialog->directory.count) dialog->top = 0U;
    gui_clear(scene, sizeof(*scene));
    gui_component(scene, GUI_COMPONENT_LABEL, 0U, 8U, 2U, 300U, 20U,
        dialog->mode == FILE_DIALOG_SAVE ? "Save As" : dialog->mode == FILE_DIALOG_FOLDER
            ? "Open project folder" : "Open file");
    gui_component(scene, GUI_COMPONENT_BUTTON, UP, 8U, 25U, 50U, 24U, "Up");
    gui_component(scene, GUI_COMPONENT_LABEL, 0U, 66U, 28U, (uint16_t)(width - 250U), 20U, dialog->directory.path);
    if (dialog->top != 0U || dialog->directory.offset != 0U)
        gui_component(scene, GUI_COMPONENT_BUTTON, PREVIOUS, (uint16_t)(width - 190U), 25U, 86U, 24U, "Previous");
    if (dialog->top + dialog->visible_rows < dialog->directory.count
        || dialog->directory.offset + dialog->directory.count < dialog->directory.total)
        gui_component(scene, GUI_COMPONENT_BUTTON, NEXT, (uint16_t)(width - 96U), 25U, 88U, 24U, "Next");
    gui_component(scene, GUI_COMPONENT_FILE_HEADER, 0U, 8U, 52U, (uint16_t)row_width, 18U, "Name");
    for (uint32_t i = dialog->top; i < dialog->directory.count && i - dialog->top < dialog->visible_rows; i++) {
        const GuiFileEntry* entry = &dialog->directory.entries[i];
        uint32_t n = 1U;
        text[0] = entry->directory ? 'D' : 'F';
        while (n <= 12U && entry->name[n - 1U] != '\0') {
            text[n] = entry->name[n - 1U];
            n++;
        }
        while (n <= 12U) text[n++] = ' ';
        text[n] = '\0';
        gui_component(scene, i == dialog->selected ? GUI_COMPONENT_FILE_ROW_SELECTED : GUI_COMPONENT_FILE_ROW,
            ROW + i, 8U, (uint16_t)(72U + (i - dialog->top) * 20U), (uint16_t)row_width, 20U, text);
    }
    if (dialog->mode != FILE_DIALOG_FOLDER) {
        uint32_t n = length(dialog->name), start = dialog->cursor > 20U ? dialog->cursor - 20U : 0U;
        uint32_t out = 0U;
        for (uint32_t i = start; i <= n && out < 27U; i++) {
            if (i == dialog->cursor && dialog->focus_name) text[out++] = '|';
            if (i < n) text[out++] = dialog->name[i];
        }
        text[out] = '\0';
        gui_component(scene, GUI_COMPONENT_INPUT, NAME, 8U, (uint16_t)bottom,
            (uint16_t)(width - 224U), 25U, text);
    }
    gui_component(scene, GUI_COMPONENT_BUTTON, ACCEPT, (uint16_t)(width - 208U), (uint16_t)bottom, 96U, 25U,
        dialog->mode == FILE_DIALOG_SAVE ? "Save" : dialog->mode == FILE_DIALOG_FOLDER ? "Select" : "Open");
    gui_component(scene, GUI_COMPONENT_BUTTON, CANCEL, (uint16_t)(width - 104U), (uint16_t)bottom, 96U, 25U, "Cancel");
    gui_component(scene, GUI_COMPONENT_LABEL, 0U, 8U, (uint16_t)(height - 21U), (uint16_t)row_width, 20U, dialog->message);
}

static void parent(GuiFileDialog* dialog) {
    char path[GUI_PATH_MAX];
    uint32_t n;
    gui_copy(path, dialog->directory.path, sizeof(path));
    n = length(path);
    while (n > 1U && path[n - 1U] != '/') n--;
    if (n > 1U) n--;
    path[n] = '\0';
    (void)navigate(dialog, path, 0U);
}

static int accept(GuiFileDialog* dialog) {
    if (dialog->selected < dialog->directory.count
        && dialog->directory.entries[dialog->selected].directory) {
        char path[GUI_PATH_MAX];
        if (!join(path, dialog->directory.path, dialog->directory.entries[dialog->selected].name)) {
            gui_copy(dialog->message, "Path is too long.", sizeof(dialog->message));
        } else (void)navigate(dialog, path, 0U);
        return FILE_DIALOG_ACTIVE;
    }
    if (dialog->mode == FILE_DIALOG_FOLDER) {
        gui_copy(dialog->result, dialog->directory.path, sizeof(dialog->result));
        return FILE_DIALOG_ACCEPTED;
    }
    if (!join(dialog->result, dialog->directory.path, dialog->name)) {
        gui_copy(dialog->message, "Enter a valid filename.", sizeof(dialog->message));
        return FILE_DIALOG_ACTIVE;
    }
    return FILE_DIALOG_ACCEPTED;
}

static void page(GuiFileDialog* dialog, int forward) {
    uint32_t visible = dialog->visible_rows != 0U ? dialog->visible_rows : GUI_FILES_PER_PAGE;
    uint32_t old_top = dialog->top;
    if (forward) {
        if (dialog->top + visible < dialog->directory.count) dialog->top += visible;
        else if (dialog->directory.offset + dialog->directory.count < dialog->directory.total)
            (void)navigate(dialog, dialog->directory.path, dialog->directory.offset + GUI_FILES_PER_PAGE);
    } else if (dialog->top != 0U) {
        dialog->top = dialog->top > visible ? dialog->top - visible : 0U;
    } else if (dialog->directory.offset >= GUI_FILES_PER_PAGE) {
        if (navigate(dialog, dialog->directory.path, dialog->directory.offset - GUI_FILES_PER_PAGE)
            && dialog->directory.count > visible)
            dialog->top = dialog->directory.count - visible;
    }
    if (dialog->top != old_top) dialog->selected = GUI_FILES_PER_PAGE;
}

int file_dialog_event(GuiFileDialog* dialog, const GuiEvent* event) {
    uint32_t n = length(dialog->name);
    if (event->type == GUI_EVENT_CLICK) {
        uint32_t id = event->id;
        if (id == CANCEL) return FILE_DIALOG_CANCELLED;
        if (id == UP) parent(dialog);
        else if (id == NAME) { dialog->focus_name = 1; dialog->selected = GUI_FILES_PER_PAGE; }
        else if (id == ACCEPT) return accept(dialog);
        else if (id == PREVIOUS) page(dialog, 0);
        else if (id == NEXT) page(dialog, 1);
        else if (id >= ROW && id - ROW < dialog->directory.count) {
            uint32_t row = id - ROW;
            if (row == dialog->selected) return accept(dialog);
            dialog->selected = row;
            dialog->focus_name = 0;
            if (!dialog->directory.entries[row].directory) {
                gui_copy(dialog->name, dialog->directory.entries[row].name, sizeof(dialog->name));
                dialog->cursor = length(dialog->name);
            }
        }
    } else if (event->type == GUI_EVENT_KEY) {
        int key = event->key_type;
        if (key == KEY_EVENT_CHARACTER && event->character == 27) return FILE_DIALOG_CANCELLED;
        if (key == KEY_EVENT_ENTER) return accept(dialog);
        if (key == KEY_EVENT_CHARACTER && event->character == '\t' && dialog->mode != FILE_DIALOG_FOLDER) {
            dialog->focus_name = !dialog->focus_name;
            if (dialog->focus_name) dialog->selected = GUI_FILES_PER_PAGE;
            return FILE_DIALOG_ACTIVE;
        }
        if (key == KEY_EVENT_PAGE_UP) page(dialog, 0);
        else if (key == KEY_EVENT_PAGE_DOWN) page(dialog, 1);
        else if (key == KEY_EVENT_UP || key == KEY_EVENT_DOWN) {
            if (dialog->directory.count != 0U) {
                if (dialog->selected >= dialog->directory.count) dialog->selected = 0U;
                else if (key == KEY_EVENT_UP && dialog->selected > 0U) dialog->selected--;
                else if (key == KEY_EVENT_DOWN && dialog->selected + 1U < dialog->directory.count) dialog->selected++;
                if (dialog->selected < dialog->top) dialog->top = dialog->selected;
                if (dialog->visible_rows != 0U && dialog->selected >= dialog->top + dialog->visible_rows)
                    dialog->top = dialog->selected - dialog->visible_rows + 1U;
                dialog->focus_name = 0;
                if (!dialog->directory.entries[dialog->selected].directory) {
                    gui_copy(dialog->name, dialog->directory.entries[dialog->selected].name, sizeof(dialog->name));
                    dialog->cursor = length(dialog->name);
                }
            }
        } else if (dialog->focus_name) {
            if (key == KEY_EVENT_LEFT && dialog->cursor > 0U) dialog->cursor--;
            else if (key == KEY_EVENT_RIGHT && dialog->cursor < n) dialog->cursor++;
            else if (key == KEY_EVENT_HOME) dialog->cursor = 0U;
            else if (key == KEY_EVENT_END) dialog->cursor = n;
            else if ((key == KEY_EVENT_BACKSPACE && dialog->cursor > 0U)
                || (key == KEY_EVENT_DELETE && dialog->cursor < n)) {
                uint32_t pos = key == KEY_EVENT_BACKSPACE ? --dialog->cursor : dialog->cursor;
                for (uint32_t i = pos; i < n; i++) dialog->name[i] = dialog->name[i + 1U];
                dialog->selected = GUI_FILES_PER_PAGE;
            } else if (key == KEY_EVENT_CHARACTER && event->character >= 32 && event->character <= 126
                && !(event->modifiers & (KEY_MOD_CTRL | KEY_MOD_ALT)) && n + 1U < sizeof(dialog->name)) {
                for (uint32_t i = n + 1U; i > dialog->cursor; i--) dialog->name[i] = dialog->name[i - 1U];
                dialog->name[dialog->cursor++] = event->character;
                dialog->selected = GUI_FILES_PER_PAGE;
            }
        } else if (key == KEY_EVENT_BACKSPACE) parent(dialog);
    }
    return FILE_DIALOG_ACTIVE;
}
