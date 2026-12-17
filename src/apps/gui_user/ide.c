#include "apps/gui_user/sdk.h"
#include "apps/gui_user/file_dialog.h"
#include "apps/application_api.h"
#include "apps/bytecode_preview.h"
#include "apps/ide_model.h"
#include "input/keyboard.h"
#include "platform/process_client.h"

#define TABS 4U
#define NO_TAB TABS
#define NO_ANCHOR UINT32_MAX
#define TAB_WIDTH 4U
#define TOOL_HEIGHT 54U
#define SIDEBAR 19U
#define PANEL_HEIGHT 6U
#define LOG_ROWS 8U
#define LOG_WIDTH 192U
#define SUGGESTIONS 12U
#define INDEX_FILES 8U
#define INDEX_BYTES IDE_SOURCE_MAX

#define INK 0xE8E8E8U
#define MUTED 0xB8B8B8U
#define ACCENT 0xD0D0D0U
#define EDIT_BG 0x1C1C1CU
#define LINE_BG 0x292929U
#define TOOL_BG 0x303030U
#define SELECT_BG 0x505050U
#define ERROR_INK 0xFFC294U

enum { EDITOR, EXPLORER, TOOLS };
enum { PANEL_HIDDEN, PANEL_OUTPUT, PANEL_PROBLEMS, PANEL_RUN };
enum {
    NONE, MENU, NEW_PROJECT, OPEN_PROJECT, NEW_SOURCE, NEW_FOLDER, DELETE_ENTRY, SAVE,
    BUILD, TARGET, STARTUP, FIND, GOTO, REPLACE, CLOSE_TAB, QUIT, SHOW_EXPLORER,
    SHOW_OUTPUT, SHOW_PROBLEMS, REFRESH, OPEN_ENTRY, UP_DIRECTORY, PREVIOUS_PAGE, NEXT_PAGE,
    NEXT_TAB, COMPLETE, HELP, FIND_REPLACE, OPEN_RECENT, RENAME_ENTRY, RUN, STOP, SHOW_RUN,
    OPEN_SOURCE, SAVE_AS
};
enum { PROMPT_NONE, PROMPT_TEXT, PROMPT_DIRTY, PROMPT_DELETE, PROMPT_OVERWRITE, PROMPT_MENU,
    PROMPT_PROJECT_TYPE, PROMPT_SAVE_AS_OVERWRITE };
enum { TAB_ID = 100, ENTRY_ID = 200, EDITOR_CELLS_ID = 500 };

static const struct { uint32_t target; const char* name; } project_types[] = {
    {IDE_TARGET_APP, "1  PrismCC APP (legacy bytecode)"},
    {IDE_TARGET_APPLICATION, "2  PrismOS Application (text API v" PRISM_APPLICATION_API_TEXT ")"},
    {IDE_TARGET_PDR, "3  PDR (driver)"},
    {IDE_TARGET_GUI, "4  PrismOS GUI Application"}
};
#define PROJECT_TYPES ((uint32_t)(sizeof(project_types) / sizeof(project_types[0])))

typedef struct {
    char path[GUI_PATH_MAX];
    char text[IDE_SOURCE_MAX + 1U], history[IDE_SOURCE_MAX + 1U];
    uint32_t length, cursor, anchor, preferred, top, left;
    uint32_t revision, saved, history_length, history_cursor, history_revision;
    int crlf, has_history, redo;
} Document;

typedef struct {
    char text[32], detail[13];
} Suggestion;

typedef struct {
    Document tabs[TABS];
    uint32_t active, revision;
    IdeProject project;
    char root[GUI_PATH_MAX];
    GuiDirectory directory;
    uint32_t entry, explorer_top;
    int focus, show_explorer, panel, building, build_for_run, running, have_run;
    BcvmPreview preview;
    BcvmPreviewInput run_input;
    char status[LOG_WIDTH], log[LOG_ROWS][LOG_WIDTH], find[GUI_PATH_MAX];
    uint32_t log_count, panel_scroll, panel_scroll_limit, build_revision;
    GuiIdeBuildResult result;
    int prompt, action;
    GuiFileDialog file_dialog;
    int file_dialog_active, file_dialog_action;
    uint32_t menu_index, project_type_index, input_cursor;
    char input[GUI_PATH_MAX], clipboard[IDE_SOURCE_MAX];
    uint32_t clipboard_size;
    Suggestion choices[SUGGESTIONS];
    uint32_t choice, choices_count, prefix_start, prefix_end, prefix_length, index_entry, indexed;
    int completing, indexing, completion_manual;
    char prefix[32];
    GuiWindowInfo window;
    uint32_t columns, rows, editor_x, editor_rows, explorer_rows, panel_y;
    GuiScene scene, previous_scene;
    GuiCellUpdate row;
    GuiCellGrid previous_cells;
    GuiFileSegment read;
    GuiIdeWrite write;
} Ide;

static const struct { int action; const char* name; const char* key; } commands[] = {
    {NEW_PROJECT, "New project", "Ctrl+N"}, {OPEN_PROJECT, "Open project", "Ctrl+O"},
    {OPEN_RECENT, "Open last project", "Ctrl+Shift+O"},
    {OPEN_SOURCE, "Open source file", ""}, {SAVE_AS, "Save source as", "Ctrl+Shift+S"},
    {NEW_SOURCE, "New source file", ""}, {NEW_FOLDER, "New folder", ""},
    {RENAME_ENTRY, "Rename selected entry", ""}, {DELETE_ENTRY, "Delete selected entry", ""},
    {REFRESH, "Refresh explorer", ""},
    {OPEN_ENTRY, "Open selected entry", "Enter in Files"},
    {UP_DIRECTORY, "Parent folder", "Left in Files"},
    {PREVIOUS_PAGE, "Previous directory page", "PgUp in Files"},
    {NEXT_PAGE, "Next directory page", "PgDn in Files"},
    {STARTUP, "Use selected root .C as startup", ""}, {TARGET, "Switch APP / PDR target", ""},
    {SAVE, "Save active file", "Ctrl+S"}, {BUILD, "Build project", "Ctrl+B"},
    {RUN, "Run project", "Ctrl+Enter"}, {STOP, "Stop running project", "Ctrl+Esc"},
    {SHOW_RUN, "Show last run", ""},
    {SHOW_OUTPUT, "Toggle Output", "Ctrl+L"}, {SHOW_PROBLEMS, "Show Problems", "Ctrl+D"},
    {SHOW_EXPLORER, "Focus Files / Editor", "Ctrl+E"}, {NEXT_TAB, "Next document tab", "Ctrl+Tab"},
    {FIND, "Find text", "Ctrl+F"}, {REPLACE, "Replace next match", "Ctrl+R"},
    {GOTO, "Go to line", "Ctrl+G"}, {COMPLETE, "Show completions", "Ctrl+Space"},
    {CLOSE_TAB, "Close document", "Ctrl+W"}, {QUIT, "Close PrismIDE", "Ctrl+Q"},
    {HELP, "Editor shortcut help", ""}
};
#define COMMANDS ((uint32_t)(sizeof(commands) / sizeof(commands[0])))

static uint32_t min(uint32_t a, uint32_t b) { return a < b ? a : b; }
static int dirty(const Document* d) { return d->path[0] != '\0' && d->revision != d->saved; }
static Document* current(Ide* ide) { return ide->active < TABS ? &ide->tabs[ide->active] : 0; }
static void status(Ide* ide, const char* text) { gui_copy(ide->status, text, sizeof(ide->status)); }

static void bytes(char* dst, const char* src, uint32_t length) {
    for (uint32_t i = 0U; i < length; i++) dst[i] = src[i];
}

static int same_bytes(const void* left, const void* right, uint32_t length) {
    const unsigned char* a = left;
    const unsigned char* b = right;
    for (uint32_t i = 0U; i < length; i++) if (a[i] != b[i]) return 0;
    return 1;
}

static void terminate(uint32_t code) __attribute__((noreturn));
static void terminate(uint32_t code) {
    __asm__ volatile ("int $0x80" : : "a"(1U), "b"(code) : "memory", "cc");
    for (;;) gui_yield();
}

static uint32_t line_start(const Document* d, uint32_t offset) {
    while (offset != 0U && d->text[offset - 1U] != '\n') offset--;
    return offset;
}

static uint32_t line_end(const Document* d, uint32_t offset) {
    while (offset < d->length && d->text[offset] != '\n') offset++;
    return offset;
}

static uint32_t line_number(const Document* d, uint32_t offset) {
    uint32_t line = 1U;
    for (uint32_t i = 0U; i < offset; i++) if (d->text[i] == '\n') line++;
    return line;
}

static uint32_t line_offset(const Document* d, uint32_t line) {
    uint32_t offset = 0U;
    while (line > 1U) {
        offset = line_end(d, offset);
        if (offset == d->length) return NO_ANCHOR;
        offset++;
        line--;
    }
    return offset;
}

static uint32_t cell_width(char c, uint32_t column) {
    return c == '\t' ? TAB_WIDTH - column % TAB_WIDTH : 1U;
}

static uint32_t visual_column(const Document* d, uint32_t from, uint32_t to) {
    uint32_t column = 0U;
    while (from < to) column += cell_width(d->text[from++], column);
    return column;
}

static uint32_t offset_in_line(const Document* d, uint32_t offset, uint32_t column) {
    uint32_t x = 0U;
    while (offset < d->length && d->text[offset] != '\n') {
        x += cell_width(d->text[offset], x);
        if (x > column) break;
        offset++;
    }
    return offset;
}

static void selection(const Document* d, uint32_t* from, uint32_t* to) {
    uint32_t anchor = d->anchor == NO_ANCHOR ? d->cursor : d->anchor;
    *from = min(d->cursor, anchor);
    *to = d->cursor > anchor ? d->cursor : anchor;
}

static int edit(Ide* ide, Document* d, uint32_t from, uint32_t to, const char* insert, uint32_t count) {
    if (to - from == count && same_bytes(d->text + from, insert, count)) {
        d->cursor = from + count;
        d->anchor = d->preferred = NO_ANCHOR;
        return 1;
    }
    uint32_t size = d->length - (to - from) + count;
    if (d->crlf && size <= IDE_SOURCE_MAX) {
        for (uint32_t i = 0U; i < d->length; i++)
            if ((i < from || i >= to) && d->text[i] == '\n') size++;
        for (uint32_t i = 0U; i < count; i++) if (insert[i] == '\n') size++;
    }
    if (size > IDE_SOURCE_MAX) {
        status(ide, "Edit rejected: source would exceed 16 KiB on disk.");
        return 0;
    }
    bytes(d->history, d->text, d->length + 1U);
    d->history_length = d->length;
    d->history_cursor = d->cursor;
    d->history_revision = d->revision;
    d->has_history = 1;
    d->redo = 0;
    if (count > to - from) {
        for (uint32_t i = d->length + 1U; i > to; i--) d->text[from + count + i - 1U - to] = d->text[i - 1U];
    } else {
        for (uint32_t i = to; i <= d->length; i++) d->text[from + count + i - to] = d->text[i];
    }
    bytes(d->text + from, insert, count);
    d->length = d->length - (to - from) + count;
    d->cursor = from + count;
    d->anchor = d->preferred = NO_ANCHOR;
    d->revision = ++ide->revision;
    if (ide->status[0] != '\0') status(ide, "");
    return 1;
}

static void undo(Ide* ide, Document* d, int redo) {
    if (!d->has_history || d->redo != redo) {
        status(ide, redo ? "Nothing to redo." : "One-step undo history exhausted.");
        return;
    }
    uint32_t length = d->length;
    uint32_t cursor = d->cursor, revision = d->revision;
    bytes(ide->write.data, d->text, length);
    bytes(d->text, d->history, d->history_length + 1U);
    bytes(d->history, ide->write.data, length);
    d->history[length] = '\0';
    d->length = d->history_length;
    d->cursor = d->history_cursor;
    d->revision = d->history_revision;
    d->history_length = length;
    d->history_cursor = cursor;
    d->history_revision = revision;
    d->redo = !redo;
    d->anchor = d->preferred = NO_ANCHOR;
    status(ide, redo ? "Redone." : "Undone.");
}

static int save(Ide* ide, Document* d) {
    if (!dirty(d)) return 1;
    gui_copy(ide->write.path, d->path, sizeof(ide->write.path));
    ide->write.size = 0U;
    ide->write.overwrite = 1U;
    for (uint32_t i = 0U; i < d->length; i++) {
        if (d->crlf && d->text[i] == '\n') ide->write.data[ide->write.size++] = '\r';
        ide->write.data[ide->write.size++] = d->text[i];
    }
    if (gui_call(GUI_SERVICE_IDE_WRITE, &ide->write, 0U) != 0) {
        status(ide, "Save failed: check the project directory and free disk space. Edits kept.");
        return 0;
    }
    d->saved = d->revision;
    status(ide, "Saved ");
    gui_append(ide->status, d->path, sizeof(ide->status));
    return 1;
}

static void save_as(Ide* ide, uint32_t overwrite) {
    Document* d = current(ide);
    const char* path = ide->file_dialog.result;
    if (d == 0) return;
    if (!ide_path(path, 0) || !ide_source(ide_leaf(path))) {
        status(ide, "Save As requires an 8.3 .C or .H path under /DATA/project.");
        return;
    }
    for (uint32_t i = 0U; i < TABS; i++) {
        if (&ide->tabs[i] != d && ide_equal(ide->tabs[i].path, path)) {
            status(ide, "That source file is already open in another tab.");
            return;
        }
    }
    if (ide_equal(d->path, path)) {
        if (!dirty(d)) status(ide, "No changes to save.");
        else (void)save(ide, d);
        return;
    }
    gui_copy(ide->write.path, path, sizeof(ide->write.path));
    ide->write.size = 0U;
    ide->write.overwrite = overwrite;
    for (uint32_t i = 0U; i < d->length; i++) {
        if (d->crlf && d->text[i] == '\n') ide->write.data[ide->write.size++] = '\r';
        ide->write.data[ide->write.size++] = d->text[i];
    }
    int result = gui_call(GUI_SERVICE_IDE_WRITE, &ide->write, 0U);
    if (result == 1 && !overwrite) {
        ide->prompt = PROMPT_SAVE_AS_OVERWRITE;
        return;
    }
    if (result != 0) {
        status(ide, "Save As failed; edits kept.");
        return;
    }
    gui_copy(d->path, path, sizeof(d->path));
    d->saved = d->revision;
    status(ide, "Saved ");
    gui_append(ide->status, d->path, sizeof(ide->status));
}

static int read_path(Ide* ide, const char* path) {
    gui_copy(ide->read.path, path, sizeof(ide->read.path));
    ide->read.offset = 0U;
    return gui_call(GUI_SERVICE_READ_SEGMENT, &ide->read, 0U) == 0;
}

static Document* open_source(Ide* ide, const char* path) {
    uint32_t slot = NO_TAB;
    if (!ide_path(path, 0) || !ide_source(ide_leaf(path))) {
        status(ide, "Only 8.3 .C and .H source files can be edited.");
        return 0;
    }
    for (uint32_t i = 0U; i < TABS; i++) {
        if (ide_equal(path, ide->tabs[i].path)) {
            ide->active = i;
            ide->focus = EDITOR;
            return &ide->tabs[i];
        }
        if (slot == NO_TAB && ide->tabs[i].path[0] == '\0') slot = i;
    }
    if (slot == NO_TAB) { status(ide, "Four tabs are open; close one first."); return 0; }
    if (!read_path(ide, path)) { status(ide, "Could not read source file."); return 0; }
    if (ide->read.size != ide->read.total || ide->read.total > IDE_SOURCE_MAX) {
        status(ide, "File exceeds 16 KiB; it was not opened or changed.");
        return 0;
    }
    Document* d = &ide->tabs[slot];
    int decoded = ide_text_decode(d->text, (const char*)ide->read.data, ide->read.size, &d->length, &d->crlf);
    if (decoded != IDE_TEXT_OK) {
        status(ide, decoded == IDE_TEXT_MIXED_EOL ? "Mixed LF/CRLF is not editable."
            : "Unsupported bytes: PrismIDE edits printable ASCII, tabs, LF or CRLF.");
        return 0;
    }
    gui_copy(d->path, path, sizeof(d->path));
    d->cursor = d->top = d->left = d->revision = d->saved = 0U;
    d->has_history = 0;
    d->anchor = d->preferred = NO_ANCHOR;
    ide->active = slot;
    ide->focus = EDITOR;
    status(ide, "");
    return d;
}

static void close_document(Ide* ide, uint32_t index) {
    ide->tabs[index].path[0] = '\0';
    if (ide->active != index) return;
    ide->active = NO_TAB;
    for (uint32_t i = 0U; i < TABS; i++)
        if (ide->tabs[i].path[0] != '\0') { ide->active = i; break; }
}

static int read_directory(GuiDirectory* dir, const char* path, uint32_t offset) {
    gui_clear(dir, sizeof(*dir));
    gui_copy(dir->path, path, sizeof(dir->path));
    dir->offset = offset;
    return gui_call(GUI_SERVICE_DIRECTORY, dir, 0U) == 0;
}

static int browse(Ide* ide, const char* path, uint32_t offset) {
    GuiDirectory next;
    if (!read_directory(&next, path, offset)) {
        status(ide, "Cannot read project directory.");
        return 0;
    }
    if (next.count == 0U && offset != 0U) return browse(ide, path, 0U);
    ide->directory = next;
    ide->explorer_top = ide->entry = 0U;
    return 1;
}

static int selected_path(Ide* ide, char out[GUI_PATH_MAX]) {
    if (ide->entry >= ide->directory.count) { status(ide, "Select a project entry first."); return 0; }
    if (!ide_join(out, ide->directory.path, ide->directory.entries[ide->entry].name)) {
        status(ide, "Entry has an unsupported 8.3 name or path.");
        return 0;
    }
    return 1;
}

static int write_manifest(Ide* ide, const char* root, const IdeProject* project, uint32_t overwrite) {
    if (!ide_join(ide->write.path, root, IDE_MANIFEST)) { status(ide, "Invalid project path."); return 0; }
    ide->write.size = ide_manifest_format(ide->write.data, project);
    ide->write.overwrite = overwrite;
    if (ide->write.size == 0U || gui_call(GUI_SERVICE_IDE_WRITE, &ide->write, 0U) != 0) {
        status(ide, "Could not write PROJECT.PRJ.");
        return 0;
    }
    return 1;
}

static int read_recent(Ide* ide, char name[9]) {
    return read_path(ide, IDE_RECENT_PATH) && ide->read.size == ide->read.total
        && ide_recent_parse((const char*)ide->read.data, ide->read.size, name);
}

static void remember_project(Ide* ide) {
    char previous[9];
    const char* name = ide_leaf(ide->root);
    if (read_recent(ide, previous) && ide_equal(previous, name)) return;
    gui_copy(ide->write.path, IDE_RECENT_PATH, sizeof(ide->write.path));
    gui_copy(ide->write.data, IDE_RECENT_PREFIX, sizeof(ide->write.data));
    gui_append(ide->write.data, name, sizeof(ide->write.data));
    gui_append(ide->write.data, "\n", sizeof(ide->write.data));
    ide->write.size = ide_length(ide->write.data);
    ide->write.overwrite = 0U;
    if (gui_call(GUI_SERVICE_IDE_WRITE, &ide->write, 0U) != 0)
        gui_append(ide->status, " Last project not saved.", sizeof(ide->status));
}

static void project_switch(Ide* ide, int create) {
    char root[GUI_PATH_MAX] = IDE_PROJECT_BASE, path[GUI_PATH_MAX];
    IdeProject project = {{0}, "MAIN.C", IDE_TARGET_APP, 0U};
    ide_upper(ide->input);
    if (!ide_name(ide->input, 1)) {
        status(ide, "Use a 1-8 character project folder: A-Z, 0-9, _ or -.");
        return;
    }
    gui_copy(project.name, ide->input, sizeof(project.name));
    gui_append(root, ide->input, sizeof(root));
    if (create) {
        static const char app_starter[] = "int main() {\n    print(\"Hello from PrismIDE\");\n    return 0;\n}\n";
        static const char driver_starter[] = "int driver_init() { return 0; }\n"
            "void driver_poll() {}\nvoid driver_shutdown() {}\nint main() { return 0; }\n";
        project.target = project_types[ide->project_type_index].target;
        const char* starter = project.target == IDE_TARGET_GUI ? ide_gui_starter
            : project.target == IDE_TARGET_APPLICATION ? ide_application_starter
            : project.target == IDE_TARGET_PDR ? driver_starter : app_starter;
        if (project.target == IDE_TARGET_APPLICATION || project.target == IDE_TARGET_GUI)
            project.api_version = PRISM_APPLICATION_API;
        if (gui_call(GUI_SERVICE_CREATE_DIRECTORY, root, 0U) != 0) {
            status(ide, "Could not create project directory; it may already exist.");
            return;
        }
        if (!ide_join(ide->write.path, root, project.source)) { status(ide, "Invalid source path."); return; }
        ide->write.size = ide_length(starter);
        ide->write.overwrite = 0U;
        bytes(ide->write.data, starter, ide->write.size);
        if (gui_call(GUI_SERVICE_IDE_WRITE, &ide->write, 0U) != 0) {
            status(ide, "Could not write MAIN.C in the new project folder.");
            return;
        }
        if (project.target == IDE_TARGET_GUI) {
            if (!ide_join(ide->write.path, root, IDE_GUI_LIBRARY)) {
                status(ide, "Invalid GUI library path.");
                return;
            }
            ide->write.size = ide_length(ide_gui_library);
            if (ide->write.size > sizeof(ide->write.data)) {
                status(ide, "GUI library exceeds the project file limit.");
                return;
            }
            bytes(ide->write.data, ide_gui_library, ide->write.size);
            if (gui_call(GUI_SERVICE_IDE_WRITE, &ide->write, 0U) != 0) {
                status(ide, "Could not write PRISMGUI.H in the new project folder.");
                return;
            }
            if (!ide_join(ide->write.path, root, IDE_GUI_LAYOUT)) {
                status(ide, "Invalid GUI layout path.");
                return;
            }
            ide->write.size = ide_length(ide_gui_layout);
            bytes(ide->write.data, ide_gui_layout, ide->write.size);
            if (gui_call(GUI_SERVICE_IDE_WRITE, &ide->write, 0U) != 0) {
                status(ide, "Could not write LAYOUT.H in the new project folder.");
                return;
            }
        }
        if (!write_manifest(ide, root, &project, 0U)) {
            status(ide, "Setup failed: could not write PROJECT.PRJ.");
            return;
        }
    } else {
        if (!ide_join(path, root, IDE_MANIFEST) || !read_path(ide, path)) {
            status(ide, "Cannot read PROJECT.PRJ. Check the folder name or choose New Project.");
            return;
        }
        int parsed = ide->read.total == ide->read.size
            ? ide_manifest_parse((const char*)ide->read.data, ide->read.size, &project) : IDE_MANIFEST_INVALID;
        if (parsed != IDE_MANIFEST_OK) {
            status(ide, parsed == IDE_MANIFEST_UNSUPPORTED_API ? "Unsupported Application API in PROJECT.PRJ."
                : "Invalid PROJECT.PRJ: check PRISMIDE 1, NAME, SOURCE, TARGET and any API field.");
            return;
        }
    }
    if (!browse(ide, root, 0U)) return;
    for (uint32_t i = 0U; i < TABS; i++) close_document(ide, i);
    gui_copy(ide->root, root, sizeof(ide->root));
    ide->project = project;
    ide->log_count = ide->panel_scroll = 0U;
    ide->result.result = GUI_IDE_PENDING;
    ide->have_run = 0;
    if (ide->panel == PANEL_RUN) ide->panel = PANEL_HIDDEN;
    ide->show_explorer = 1;
    if (ide_join(path, root, project.source) && open_source(ide, path) != 0)
        status(ide, create ? "Project created." : "Project opened.");
    else ide->focus = EXPLORER;
    remember_project(ide);
}

static void create_entry(Ide* ide, int folder) {
    ide_upper(ide->input);
    if ((folder && !ide_name(ide->input, 1)) || (!folder && !ide_source(ide->input))) {
        status(ide, folder ? "Use a 1-8 character folder name." : "Use an 8.3 filename ending in .C or .H.");
        return;
    }
    char path[GUI_PATH_MAX];
    if (!ide_join(path, ide->directory.path, ide->input)) { status(ide, "Path is too long."); return; }
    if (folder) {
        if (gui_call(GUI_SERVICE_CREATE_DIRECTORY, path, 0U) != 0) {
            status(ide, "Could not create folder; it may already exist.");
            return;
        }
    } else {
        gui_copy(ide->write.path, path, sizeof(ide->write.path));
        ide->write.size = ide->write.overwrite = 0U;
        int result = gui_call(GUI_SERVICE_IDE_WRITE, &ide->write, 0U);
        if (result != 0) { status(ide, result == 1 ? "File already exists." : "Could not create source file."); return; }
    }
    if (!browse(ide, ide->directory.path, ide->directory.offset)) return;
    if (!folder && open_source(ide, path) == 0) return;
    status(ide, folder ? "Folder created." : "Source file created.");
}

static void remove_entry(Ide* ide) {
    char path[GUI_PATH_MAX];
    if (!selected_path(ide, path)) return;
    if (ide_equal(ide->directory.path, ide->root)
        && (ide_equal(ide_leaf(path), IDE_MANIFEST) || ide_equal(ide_leaf(path), ide->project.source))) {
        status(ide, "Cannot delete the project manifest or startup source.");
        return;
    }
    for (uint32_t i = 0U; i < TABS; i++) {
        if (ide_equal(ide->tabs[i].path, path) && dirty(&ide->tabs[i])) {
            status(ide, "Save or close the modified tab before deleting it.");
            return;
        }
    }
    int dir = ide->directory.entries[ide->entry].directory;
    if (gui_call(dir ? GUI_SERVICE_DELETE_DIRECTORY : GUI_SERVICE_DELETE_FILE, path, 0U) != 0) {
        status(ide, dir ? "Could not remove folder; it must be empty." : "Could not delete file.");
        return;
    }
    for (uint32_t i = 0U; i < TABS; i++) if (ide_equal(ide->tabs[i].path, path)) close_document(ide, i);
    if (browse(ide, ide->directory.path, ide->directory.offset)) status(ide, "Entry deleted.");
}

static void rename_entry(Ide* ide) {
    GuiIdeRename request;
    char path[GUI_PATH_MAX];
    if (!selected_path(ide, request.path)) return;
    ide_upper(ide->input);
    int folder = ide->directory.entries[ide->entry].directory;
    if (!(folder ? ide_name(ide->input, 1) : ide_source(ide->input))
        || !ide_join(path, ide->directory.path, ide->input)) {
        status(ide, folder ? "Use a valid short folder name." : "Use a valid short .C or .H filename.");
        return;
    }
    const char* leaf = ide_leaf(request.path);
    if ((!folder && !ide_source(leaf)) || (ide_equal(ide->directory.path, ide->root)
        && ide_equal(leaf, ide->project.source))) {
        status(ide, "Only folders and non-startup source files can be renamed.");
        return;
    }
    uint32_t length = ide_length(request.path);
    for (uint32_t i = 0U; i < TABS; i++) {
        const char* open = ide->tabs[i].path;
        if (same_bytes(open, request.path, length) && (open[length] == '\0' || open[length] == '/')) {
            status(ide, "Close the affected source tabs before renaming.");
            return;
        }
    }
    gui_copy(request.name, ide->input, sizeof(request.name));
    if (gui_call(GUI_SERVICE_IDE_RENAME, &request, 0U) != 0) {
        status(ide, "Could not rename: check for a name conflict or disk error.");
        return;
    }
    if (browse(ide, ide->directory.path, ide->directory.offset)) {
        for (uint32_t i = 0U; i < ide->directory.count; i++)
            if (ide_equal(ide->directory.entries[i].name, request.name)) { ide->entry = i; break; }
        status(ide, "Entry renamed; rebuild to refresh diagnostics.");
        ide->result.result = GUI_IDE_PENDING;
        ide->log_count = ide->panel_scroll = 0U;
    }
}

static void log_line(Ide* ide, const char* leading, const char* text) {
    if (ide->log_count == LOG_ROWS) return;
    char* line = ide->log[ide->log_count++];
    gui_copy(line, leading, LOG_WIDTH);
    gui_append(line, text, LOG_WIDTH);
}

static const char* target(const Ide* ide) {
    return ide->project.target == IDE_TARGET_GUI ? "GUI API v" PRISM_APPLICATION_API_TEXT
        : ide->project.target == IDE_TARGET_PDR ? "PDR"
        : ide->project.target == IDE_TARGET_APPLICATION ? "App API v" PRISM_APPLICATION_API_TEXT : "APP";
}

static void start_build(Ide* ide, uint32_t overwrite, int run) {
    GuiIdeBuildRequest request = {{0}, overwrite};
    gui_copy(request.root, ide->root, sizeof(request.root));
    ide->log_count = ide->panel_scroll = 0U;
    ide->panel = PANEL_OUTPUT;
    ide->result.result = GUI_IDE_PENDING;
    log_line(ide, "PrismCC started: ", ide->project.source);
    log_line(ide, "Target: ", target(ide));
    if (run && ide->project.api_version != 0U)
        log_line(ide, "Preview: persistent data is available only when launching the built package.", "");
    if (gui_call(run ? GUI_SERVICE_IDE_RUN : GUI_SERVICE_IDE_BUILD, &request, 0U) != 0) {
        log_line(ide, "Build request failed.", "");
        status(ide, "Could not queue the build.");
        return;
    }
    ide->building = 1;
    ide->build_for_run = run;
    ide->build_revision = ide->revision;
    status(ide, run ? "Compiling for Run..." : "Building...");
}

static const char* build_label(uint32_t result) {
    switch (result) {
        case GUI_IDE_OK: return "Build succeeded";
        case GUI_IDE_COMPILE_ERROR: return "Compile error";
        case GUI_IDE_READ_ERROR: return "Read error";
        case GUI_IDE_OUTPUT_ERROR: return "Output write failed";
        case GUI_IDE_OUTPUT_EXISTS: return "Output already exists";
        case GUI_IDE_MANIFEST_ERROR: return "Manifest error";
        case GUI_IDE_TARGET_ERROR: return "Unsupported run target";
        case GUI_IDE_API_VERSION_ERROR: return "Unsupported Application API";
        case GUI_IDE_LAUNCH_ERROR: return "Could not open GUI preview";
        default: return "Not built";
    }
}

static void poll_build(Ide* ide) {
    if (gui_call(GUI_SERVICE_IDE_BUILD_STATUS, &ide->result, 0U) != 0) {
        ide->building = 0;
        log_line(ide, "Could not retrieve build result.", "");
        status(ide, "Could not retrieve build result.");
        return;
    }
    if (ide->result.result == GUI_IDE_PENDING) return;
    ide->building = 0;
    const char* label = build_label(ide->result.result);
    log_line(ide, label, "");
    if (ide->result.output[0] != '\0') log_line(ide, "Output: ", ide->result.output);
    if (ide->result.result != GUI_IDE_OK) log_line(ide, "", ide->result.message);
    if (ide->result.line != 0U) log_line(ide, "Source: ", ide->result.path);
    status(ide, label);
    if (ide->result.result == GUI_IDE_OK && ide->build_for_run) {
        gui_clear(&ide->preview, sizeof(ide->preview));
        ide->running = ide->have_run = 1;
        ide->panel = PANEL_RUN;
        ide->panel_scroll = UINT32_MAX;
        ide->focus = TOOLS;
        ide->run_input.length = 0U;
        status(ide, ide->project.target == IDE_TARGET_GUI
            ? "GUI preview opened in its own window." : "Running... Ctrl+Esc stops.");
    } else if (ide->result.result == GUI_IDE_OK) {
        uint32_t entry = ide->entry;
        if (browse(ide, ide->directory.path, ide->directory.offset) && entry < ide->directory.count)
            ide->entry = entry;
    }
    if (ide->result.result == GUI_IDE_OUTPUT_EXISTS && ide->prompt == PROMPT_NONE)
        ide->prompt = PROMPT_OVERWRITE;
}

static int run_waiting(const Ide* ide) {
    return ide->running && ide->preview.state >= BCVM_PREVIEW_TEXT && ide->preview.state <= BCVM_PREVIEW_KEY;
}

static const char* run_label(const Ide* ide, char text[LOG_WIDTH]) {
    switch (ide->preview.state) {
        case BCVM_PREVIEW_RUNNING: return ide->project.target == IDE_TARGET_GUI
            ? "GUI window open. Close it or use Ctrl+Esc to stop." : "Running... Ctrl+Esc stops.";
        case BCVM_PREVIEW_TEXT: return "Waiting for text input. Type and press Enter.";
        case BCVM_PREVIEW_INTEGER: return "Waiting for an integer. Type and press Enter.";
        case BCVM_PREVIEW_KEY: return "Waiting for a key. Ctrl+Esc stops.";
        case BCVM_PREVIEW_STOPPED: return "Execution stopped.";
        case BCVM_PREVIEW_STEP_LIMIT: return "Execution stopped: instruction limit reached.";
        case BCVM_PREVIEW_UNSUPPORTED: return "Execution stopped: operation unavailable for this target.";
        case BCVM_PREVIEW_API_VERSION: return "Execution stopped: unsupported Application API.";
        case BCVM_PREVIEW_OUTPUT_LIMIT: return "Execution stopped: Application output limit reached.";
        case BCVM_PREVIEW_FAULT: return "Execution failed: PrismCC virtual machine error.";
        case BCVM_PREVIEW_EXITED: {
            int32_t code = ide->preview.exit_code;
            char digits[11];
            gui_number(digits, code < 0 ? 0U - (uint32_t)code : (uint32_t)code);
            gui_copy(text, "Process exited with code ", LOG_WIDTH);
            if (code < 0) gui_append(text, "-", LOG_WIDTH);
            gui_append(text, digits, LOG_WIDTH);
            gui_append(text, ".", LOG_WIDTH);
            return text;
        }
        default: return "Run result unavailable.";
    }
}

static int poll_run(Ide* ide) {
    uint32_t old_state = ide->preview.state, old_size = ide->preview.length, old_truncated = ide->preview.truncated;
    if (gui_call(GUI_SERVICE_IDE_RUN_STATUS, &ide->preview, 0U) != 0) {
        ide->running = 0;
        ide->preview.state = BCVM_PREVIEW_FAULT;
        status(ide, "Could not retrieve execution status.");
        return 1;
    }
    if (ide->preview.state >= BCVM_PREVIEW_EXITED) ide->running = 0;
    if (old_state != ide->preview.state) {
        char label[LOG_WIDTH];
        status(ide, run_label(ide, label));
    }
    if (old_state == ide->preview.state && old_size == ide->preview.length
        && old_truncated == ide->preview.truncated) return 0;
    return 1;
}

static void run_key(Ide* ide, const GuiEvent* event) {
    BcvmPreviewInput* input = &ide->run_input;
    int key = event->key_type;
    char c = event->character;
    if (event->modifiers & (KEY_MOD_CTRL | KEY_MOD_ALT)) return;
    if (ide->preview.state == BCVM_PREVIEW_KEY) {
        if (key == KEY_EVENT_ENTER) c = '\n';
        else if (key == KEY_EVENT_BACKSPACE) c = '\b';
        else if (key != KEY_EVENT_CHARACTER || c < 32 || c > 126) return;
        input->length = 1U;
        input->data[0] = c;
    } else if (key != KEY_EVENT_ENTER) {
        if (key == KEY_EVENT_BACKSPACE && input->length != 0U) input->length--;
        else if (key == KEY_EVENT_CHARACTER && c >= 32 && c <= 126) {
            if (ide->preview.state == BCVM_PREVIEW_INTEGER && !(c >= '0' && c <= '9')
                && !(c == '-' && input->length == 0U)) return;
            if (input->length < sizeof(input->data)) input->data[input->length++] = c;
            else status(ide, "Run input limit reached.");
        }
        return;
    }
    if (gui_call(GUI_SERVICE_IDE_RUN_INPUT, input, 0U) != 0) {
        status(ide, "Input rejected. Integers must fit in a signed 32-bit value.");
        return;
    }
    input->length = 0U;
    ide->preview.state = BCVM_PREVIEW_RUNNING;
    ide->panel_scroll = UINT32_MAX;
    status(ide, "Running... Ctrl+Esc stops.");
}

static int is_problem(const Ide* ide) {
    return !ide->building && (ide->result.result == GUI_IDE_COMPILE_ERROR
        || ide->result.result == GUI_IDE_READ_ERROR || ide->result.result == GUI_IDE_OUTPUT_ERROR
        || ide->result.result == GUI_IDE_MANIFEST_ERROR || ide->result.result == GUI_IDE_TARGET_ERROR);
}

static void goto_position(Ide* ide, Document* d, uint32_t line, uint32_t column) {
    uint32_t offset = line_offset(d, line);
    if (offset == NO_ANCHOR) { status(ide, "Line does not exist in the current buffer."); return; }
    d->cursor = offset + min(column - 1U, line_end(d, offset) - offset);
    d->anchor = d->preferred = NO_ANCHOR;
    ide->focus = EDITOR;
}

static void go_to_problem(Ide* ide) {
    char path[GUI_PATH_MAX];
    if (!is_problem(ide) || ide->result.line == 0U || ide->result.column == 0U) {
        status(ide, "There is no source location for this build result.");
        return;
    }
    if (ide->build_revision != ide->revision) {
        status(ide, "Source changed after this build. Build again for a current location.");
        return;
    }
    gui_copy(path, ide->result.path, sizeof(path));
    ide_upper(path);
    uint32_t root_length = ide_length(ide->root);
    if (ide_length(path) <= root_length || !same_bytes(path, ide->root, root_length)
        || path[root_length] != '/') {
        status(ide, "Diagnostic is outside this project.");
        return;
    }
    Document* d = open_source(ide, path);
    if (d != 0) goto_position(ide, d, ide->result.line, ide->result.column);
}

static int find_next(Ide* ide, Document* d) {
    uint32_t length = ide_length(ide->find);
    if (length == 0U) { status(ide, "Enter text to find."); return 0; }
    for (uint32_t i = 0U, from = d->cursor; i <= d->length; i++) {
        if (from + length <= d->length && same_bytes(d->text + from, ide->find, length)) {
            d->anchor = from;
            d->cursor = from + length;
            d->preferred = NO_ANCHOR;
            status(ide, "Match selected. Ctrl+J finds next.");
            return 1;
        }
        from = from == d->length ? 0U : from + 1U;
    }
    status(ide, "No match in the active file.");
    return 0;
}

static int prefix_matches(const char* prefix, const char* text, uint32_t length) {
    for (uint32_t i = 0U; i < length; i++) {
        char a = prefix[i], b = text[i];
        if (a >= 'A' && a <= 'Z') a += 'a' - 'A';
        if (b >= 'A' && b <= 'Z') b += 'a' - 'A';
        if (a != b) return 0;
    }
    return 1;
}

static void add_suggestion(Ide* ide, const char* text, uint32_t n, const char* detail) {
    if (ide->choices_count == SUGGESTIONS || n >= sizeof(ide->choices[0].text)
        || n < ide->prefix_length || !prefix_matches(ide->prefix, text, ide->prefix_length)
        || (n == ide->prefix_length && same_bytes(ide->prefix, text, n))) return;
    for (uint32_t i = 0U; i < ide->choices_count; i++)
        if (ide_length(ide->choices[i].text) == n && same_bytes(ide->choices[i].text, text, n)) return;
    Suggestion* choice = &ide->choices[ide->choices_count++];
    bytes(choice->text, text, n);
    choice->text[n] = '\0';
    gui_copy(choice->detail, detail, sizeof(choice->detail));
}

static void scan_symbols(Ide* ide, const char* text, uint32_t size, const char* filename) {
    for (uint32_t i = 0U; i < size && ide->choices_count < SUGGESTIONS;) {
        int kind;
        uint32_t n = ide_token(text + i, size - i, &kind);
        if (kind == IDE_IDENTIFIER) add_suggestion(ide, text + i, n, filename);
        i += n;
    }
}

static int completion_context(const Document* d) {
    uint32_t end = line_end(d, d->cursor);
    for (uint32_t i = line_start(d, d->cursor); i < d->cursor;) {
        int kind;
        uint32_t n = ide_token(d->text + i, end - i, &kind);
        if (d->cursor <= i + n && (kind == IDE_STRING || kind == IDE_COMMENT || kind == IDE_DIRECTIVE))
            return 0;
        i += n;
    }
    return 1;
}

static int application_builtin(const char* text) {
#define CHECK_API(id, name, arity, argument, result) if (ide_equal(text, #name)) return 1;
    PRISM_APPLICATION_CALLS(CHECK_API)
    PRISM_GUI_CALLS(CHECK_API)
#undef CHECK_API
    return 0;
}

static void completion_start(Ide* ide, Document* d, int manual) {
    uint32_t start = d->cursor, end = d->cursor;
    ide->completing = ide->indexing = 0;
    if (!completion_context(d)) {
        if (manual) status(ide, "Completion is unavailable inside strings, comments or directives.");
        return;
    }
    while (start != 0U && ide_ident(d->text[start - 1U])) start--;
    while (end < d->length && ide_ident(d->text[end])) end++;
    if (start < d->cursor && d->text[start] >= '0' && d->text[start] <= '9') return;
    if (d->cursor - start >= sizeof(ide->prefix)) {
        status(ide, "Completion prefix is too long.");
        return;
    }
    ide->prefix_start = start;
    ide->prefix_end = end;
    ide->prefix_length = d->cursor - start;
    bytes(ide->prefix, d->text + start, ide->prefix_length);
    ide->prefix[ide->prefix_length] = '\0';
    ide->choice = ide->choices_count = ide->index_entry = ide->indexed = 0U;
    ide->completing = 1;
    ide->completion_manual = manual;
    ide->indexing = ide->directory.count != 0U;
    scan_symbols(ide, d->text, d->length, ide_leaf(d->path));
    for (uint32_t i = 0U; i < TABS; i++) {
        const Document* other = &ide->tabs[i];
        if (other != d && other->path[0] != '\0')
            scan_symbols(ide, other->text, other->length, ide_leaf(other->path));
    }
    for (uint32_t i = 0U; ide_keywords[i] != 0; i++)
        add_suggestion(ide, ide_keywords[i], ide_length(ide_keywords[i]), "language");
    for (uint32_t i = 0U; ide_builtins[i] != 0; i++)
        if (!application_builtin(ide_builtins[i]))
            add_suggestion(ide, ide_builtins[i], ide_length(ide_builtins[i]), "built-in");
    if (ide->project.api_version != 0U) {
#define SUGGEST_API(id, name, arity, argument, result) \
    if ((id) != APP_API_WRITE || ide->project.target != IDE_TARGET_GUI) \
        add_suggestion(ide, #name, sizeof(#name) - 1U, "App API v1");
        PRISM_APPLICATION_CALLS(SUGGEST_API)
        if (ide->project.target == IDE_TARGET_GUI) {
            PRISM_GUI_CALLS(SUGGEST_API)
        } else add_suggestion(ide, "read_key", sizeof("read_key") - 1U, "App API v1");
#undef SUGGEST_API
    }
    if (!manual && !ide->indexing && ide->choices_count == 0U) ide->completing = 0;
}

static void complete_index(Ide* ide) {
    while (ide->index_entry < ide->directory.count && ide->indexed < INDEX_FILES
        && ide->choices_count < SUGGESTIONS) {
        const GuiFileEntry* entry = &ide->directory.entries[ide->index_entry++];
        char path[GUI_PATH_MAX];
        if (entry->directory || entry->size > INDEX_BYTES || !ide_source(entry->name)
            || !ide_join(path, ide->directory.path, entry->name)) continue;
        uint32_t slot = 0U;
        while (slot < TABS && !ide_equal(ide->tabs[slot].path, path)) slot++;
        if (slot != TABS) continue;
        ide->indexed++;
        if (!read_path(ide, path)) {
            status(ide, "Completion could not read a project source file.");
        } else if (ide->read.size == ide->read.total && ide->read.total <= INDEX_BYTES) {
            uint32_t length;
            int crlf;
            if (ide_text_decode(0, (const char*)ide->read.data, ide->read.size, &length, &crlf) == IDE_TEXT_OK)
                scan_symbols(ide, (const char*)ide->read.data, ide->read.size, entry->name);
            else status(ide, "Completion skipped a source file with unsupported text.");
        } else status(ide, "Completion could not read the entire project source file.");
        return;
    }
    ide->indexing = 0;
    if (!ide->completion_manual && ide->choices_count == 0U) ide->completing = 0;
}

static int save_all(Ide* ide) {
    for (uint32_t i = 0U; i < TABS; i++) if (!save(ide, &ide->tabs[i])) return 0;
    return 1;
}

static int any_dirty(const Ide* ide) {
    for (uint32_t i = 0U; i < TABS; i++) if (dirty(&ide->tabs[i])) return 1;
    return 0;
}

static void text_prompt(Ide* ide, int action) {
    ide->action = action;
    ide->prompt = PROMPT_TEXT;
    ide->input[0] = '\0';
    ide->input_cursor = 0U;
}

static void begin_file_dialog(Ide* ide, int action) {
    char directory[GUI_PATH_MAX] = "/DATA";
    const char* name = "";
    Document* d = current(ide);
    if (action != OPEN_PROJECT && ide->root[0] != '\0')
        gui_copy(directory, ide->directory.path, sizeof(directory));
    if (action == SAVE_AS && d != 0) {
        uint32_t n;
        gui_copy(directory, d->path, sizeof(directory));
        n = ide_length(directory);
        while (n > 1U && directory[n - 1U] != '/') n--;
        if (n > 1U) n--;
        directory[n] = '\0';
        name = ide_leaf(d->path);
    }
    file_dialog_begin(&ide->file_dialog, action == OPEN_PROJECT ? FILE_DIALOG_FOLDER
        : action == SAVE_AS ? FILE_DIALOG_SAVE : FILE_DIALOG_OPEN, directory, name);
    ide->file_dialog_active = 1;
    ide->file_dialog_action = action;
}

static void dialog_event(Ide* ide, const GuiEvent* event) {
    int result = file_dialog_event(&ide->file_dialog, event);
    if (result == FILE_DIALOG_ACTIVE) return;
    ide->file_dialog_active = 0;
    if (result == FILE_DIALOG_CANCELLED) { status(ide, "Cancelled."); return; }
    ide_upper(ide->file_dialog.result);
    if (ide->file_dialog_action == OPEN_PROJECT) {
        if (!ide_path(ide->file_dialog.result, 1)) {
            status(ide, "Select a project folder directly under /DATA.");
            return;
        }
        gui_copy(ide->input, ide_leaf(ide->file_dialog.result), sizeof(ide->input));
        project_switch(ide, 0);
    } else if (ide->file_dialog_action == OPEN_SOURCE) {
        (void)open_source(ide, ide->file_dialog.result);
    } else save_as(ide, 0U);
}

static void project_action(Ide* ide, int action) {
    if (action == CLOSE_TAB) close_document(ide, ide->active);
    else if (action == QUIT) terminate(0U);
    else if (action == BUILD || action == RUN) start_build(ide, 0U, action == RUN);
    else if (action == NEW_PROJECT) {
        ide->project_type_index = 0U;
        ide->prompt = PROMPT_PROJECT_TYPE;
    }
    else if (action == OPEN_RECENT) {
        if (read_recent(ide, ide->input)) project_switch(ide, 0);
        else status(ide, "No readable last project. Use Open and enter a project folder.");
    }
    else if (action == OPEN_PROJECT) begin_file_dialog(ide, action);
    else text_prompt(ide, action);
}

static void file_command(Ide* ide, int action);

static void command(Ide* ide, int action) {
    Document* d = current(ide);
    if ((ide->building || ide->running) && (action == NEW_PROJECT || action == OPEN_PROJECT || action == OPEN_RECENT
        || action == QUIT || action == BUILD || action == RUN || action == TARGET || action == STARTUP
        || action == DELETE_ENTRY || action == RENAME_ENTRY)) {
        status(ide, ide->running ? "Stop the running project first (Ctrl+Esc)." : "Wait for compilation to finish.");
        return;
    }
    switch (action) {
        case MENU: ide->prompt = PROMPT_MENU; return;
        case NEW_PROJECT: case OPEN_PROJECT: case OPEN_RECENT: case QUIT: case BUILD: case RUN: case CLOSE_TAB:
            if (action == CLOSE_TAB && d == 0) { status(ide, "No document is open."); return; }
            if ((action == BUILD || action == RUN) && ide->root[0] == '\0') {
                status(ide, action == RUN ? "Open a project to run." : "Open a project to build.");
                return;
            }
            if (action == RUN && ide->project.target == IDE_TARGET_PDR) {
                status(ide, "PDR drivers cannot run in PrismIDE. Use the console.");
                return;
            }
            if (action == CLOSE_TAB ? dirty(d) : any_dirty(ide)) {
                ide->prompt = PROMPT_DIRTY;
                ide->action = action;
            } else project_action(ide, action);
            return;
        case STOP:
            if (ide->running && gui_call(GUI_SERVICE_IDE_RUN_STOP, 0, 0U) != 0)
                status(ide, "Could not stop execution.");
            return;
        case SHOW_RUN:
            if (!ide->have_run) { status(ide, "Run a project first."); return; }
            ide->panel = PANEL_RUN;
            ide->focus = TOOLS;
            ide->panel_scroll = UINT32_MAX;
            return;
        case SHOW_EXPLORER:
            if (ide->focus == EXPLORER) { ide->focus = EDITOR; ide->show_explorer = 0; }
            else { ide->focus = EXPLORER; ide->show_explorer = 1; }
            return;
        case SHOW_OUTPUT: case SHOW_PROBLEMS: {
            int panel = action == SHOW_OUTPUT ? PANEL_OUTPUT : PANEL_PROBLEMS;
            ide->panel = ide->panel == panel && ide->focus == TOOLS ? PANEL_HIDDEN : panel;
            ide->panel_scroll = 0U;
            ide->focus = ide->panel != PANEL_HIDDEN ? TOOLS : EDITOR;
            return;
        }
        case HELP:
            status(ide, "Shift selects | Ctrl+A/C/X/V edit | Ctrl+Z/Y one-step undo/redo | Ctrl+J find next");
            return;
        case NEXT_TAB:
            for (uint32_t i = 1U; i <= TABS; i++) {
                uint32_t next = (ide->active < TABS ? ide->active + i : i - 1U) % TABS;
                if (ide->tabs[next].path[0] != '\0') { ide->active = next; ide->focus = EDITOR; break; }
            }
            return;
        case OPEN_SOURCE:
            begin_file_dialog(ide, action);
            return;
        case SAVE_AS:
            if (d == 0) { status(ide, "Open a source file first."); return; }
            begin_file_dialog(ide, action);
            return;
        case SAVE: case FIND: case GOTO: case REPLACE: case COMPLETE:
            if (d == 0) { status(ide, "Open a source file first."); return; }
            ide->focus = EDITOR;
            if (action == SAVE) {
                if (dirty(d)) (void)save(ide, d);
                else status(ide, "No changes to save.");
            } else if (action == COMPLETE) completion_start(ide, d, 1);
            else if (action == REPLACE && ide->find[0] != '\0') {
                if (find_next(ide, d)) text_prompt(ide, REPLACE);
            } else text_prompt(ide, action == REPLACE ? FIND_REPLACE : action);
            return;
        default: break;
    }

    file_command(ide, action);
}

static const char* prompt_label(int action) {
    switch (action) {
        case NEW_PROJECT: return "New project folder under /DATA:";
        case OPEN_PROJECT: return "Open project folder under /DATA:";
        case NEW_SOURCE: return "New source name (.C or .H):";
        case NEW_FOLDER: return "New folder name:";
        case RENAME_ENTRY: return "New name for selected entry:";
        case GOTO: return "Line number:";
        case REPLACE: return "Replace selected match with:";
        default: return "Find (case-sensitive):";
    }
}

static void submit_text(Ide* ide) {
    int action = ide->action;
    Document* d = current(ide);
    ide->prompt = PROMPT_NONE;
    switch (action) {
        case NEW_PROJECT: case OPEN_PROJECT: project_switch(ide, action == NEW_PROJECT); return;
        case NEW_SOURCE: case NEW_FOLDER: create_entry(ide, action == NEW_FOLDER); return;
        case RENAME_ENTRY: rename_entry(ide); return;
        default: break;
    }
    if (d == 0) { status(ide, "Open a source file first."); return; }
    if (action == GOTO) {
        uint32_t line = 0U;
        for (uint32_t i = 0U; ide->input[i] != '\0'; i++) {
            char c = ide->input[i];
            if (c < '0' || c > '9' || line > IDE_SOURCE_MAX + 1U) {
                status(ide, "Enter a valid positive line number.");
                return;
            }
            line = line * 10U + (uint32_t)(c - '0');
        }
        if (line == 0U) { status(ide, "Line numbers start at 1."); return; }
        status(ide, "");
        goto_position(ide, d, line, 1U);
    } else if (action == REPLACE) {
        uint32_t from, to;
        selection(d, &from, &to);
        if (edit(ide, d, from, to, ide->input, ide_length(ide->input))) status(ide, "Replaced one match.");
    } else {
        gui_copy(ide->find, ide->input, sizeof(ide->find));
        if (find_next(ide, d) && action == FIND_REPLACE) text_prompt(ide, REPLACE);
    }
}

static void prompt_key(Ide* ide, const GuiEvent* event, char lower) {
    int key = event->key_type;
    if (event->character == 27) { ide->prompt = PROMPT_NONE; status(ide, "Cancelled."); return; }
    switch (ide->prompt) {
        case PROMPT_PROJECT_TYPE:
            if (key == KEY_EVENT_UP || key == KEY_EVENT_LEFT)
                ide->project_type_index = (ide->project_type_index + PROJECT_TYPES - 1U) % PROJECT_TYPES;
            else if (key == KEY_EVENT_DOWN || key == KEY_EVENT_RIGHT)
                ide->project_type_index = (ide->project_type_index + 1U) % PROJECT_TYPES;
            else if (key == KEY_EVENT_ENTER) text_prompt(ide, NEW_PROJECT);
            else if (lower >= '1' && (uint32_t)(lower - '1') < PROJECT_TYPES) {
                ide->project_type_index = (uint32_t)(lower - '1');
                text_prompt(ide, NEW_PROJECT);
            }
            break;
        case PROMPT_MENU:
            if (key == KEY_EVENT_UP && ide->menu_index != 0U) ide->menu_index--;
            else if (key == KEY_EVENT_DOWN && ide->menu_index + 1U < COMMANDS) ide->menu_index++;
            else if (key == KEY_EVENT_HOME) ide->menu_index = 0U;
            else if (key == KEY_EVENT_END) ide->menu_index = COMMANDS - 1U;
            else if (key == KEY_EVENT_ENTER) {
                ide->prompt = PROMPT_NONE;
                command(ide, commands[ide->menu_index].action);
            } else if (lower >= 'a' && lower <= 'z' && !(event->modifiers & KEY_MOD_CTRL)) {
                for (uint32_t i = 1U; i <= COMMANDS; i++) {
                    uint32_t index = (ide->menu_index + i) % COMMANDS;
                    if (commands[index].name[0] == lower - ('a' - 'A')) {
                        ide->menu_index = index;
                        break;
                    }
                }
            }
            break;
        case PROMPT_TEXT: {
            uint32_t n = ide_length(ide->input);
            if (key == KEY_EVENT_ENTER) submit_text(ide);
            else if (key == KEY_EVENT_LEFT && ide->input_cursor != 0U) ide->input_cursor--;
            else if (key == KEY_EVENT_RIGHT && ide->input_cursor < n) ide->input_cursor++;
            else if (key == KEY_EVENT_HOME) ide->input_cursor = 0U;
            else if (key == KEY_EVENT_END) ide->input_cursor = n;
            else if ((key == KEY_EVENT_BACKSPACE && ide->input_cursor != 0U)
                || (key == KEY_EVENT_DELETE && ide->input_cursor < n)) {
                if (key == KEY_EVENT_BACKSPACE) ide->input_cursor--;
                for (uint32_t i = ide->input_cursor; i < n; i++) ide->input[i] = ide->input[i + 1U];
            }
            else if (key == KEY_EVENT_CHARACTER && event->character >= 32 && event->character <= 126
                && !(event->modifiers & (KEY_MOD_ALT | KEY_MOD_CTRL))) {
                if (n + 1U == sizeof(ide->input)) status(ide, "Input limit reached.");
                else {
                    for (uint32_t i = n + 1U; i > ide->input_cursor; i--) ide->input[i] = ide->input[i - 1U];
                    ide->input[ide->input_cursor++] = event->character;
                }
            }
            break;
        }
        case PROMPT_DIRTY:
            if (lower == 's' || (lower == 'd' && ide->action != BUILD && ide->action != RUN)) {
                int action = ide->action;
                if (lower == 's' && !(action == CLOSE_TAB ? save(ide, current(ide)) : save_all(ide))) {
                    ide->prompt = PROMPT_NONE;
                    return;
                }
                ide->prompt = PROMPT_NONE;
                project_action(ide, action);
            }
            break;
        case PROMPT_DELETE: case PROMPT_OVERWRITE: case PROMPT_SAVE_AS_OVERWRITE:
            if (lower == 'y' || lower == 'n') {
                int prompt = ide->prompt;
                ide->prompt = PROMPT_NONE;
                if (lower == 'n') status(ide, "Cancelled.");
                else if (prompt == PROMPT_DELETE) remove_entry(ide);
                else if (prompt == PROMPT_SAVE_AS_OVERWRITE) save_as(ide, 1U);
                else start_build(ide, 1U, 0);
            }
            break;
        default: break;
    }
}

static void move_cursor(Ide* ide, Document* d, const GuiEvent* event) {
    uint32_t from, to, old = d->cursor, next = old;
    int type = event->key_type, shift = (event->modifiers & KEY_MOD_SHIFT) != 0U;
    int ctrl = (event->modifiers & KEY_MOD_CTRL) != 0U;
    selection(d, &from, &to);
    switch (type) {
        case KEY_EVENT_LEFT:
            if (from != to && !shift && !ctrl) next = from;
            else if (ctrl) {
                while (next != 0U && !ide_ident(d->text[next - 1U])) next--;
                while (next != 0U && ide_ident(d->text[next - 1U])) next--;
            } else if (next != 0U) next--;
            break;
        case KEY_EVENT_RIGHT:
            if (from != to && !shift && !ctrl) next = to;
            else if (ctrl) {
                while (next < d->length && ide_ident(d->text[next])) next++;
                while (next < d->length && !ide_ident(d->text[next])) next++;
            } else if (next < d->length) next++;
            break;
        case KEY_EVENT_HOME: next = ctrl ? 0U : line_start(d, old); break;
        case KEY_EVENT_END: next = ctrl ? d->length : line_end(d, old); break;
        default: {
            uint32_t start = line_start(d, old);
            uint32_t count = type == KEY_EVENT_PAGE_UP || type == KEY_EVENT_PAGE_DOWN
                ? (ide->editor_rows > 1U ? ide->editor_rows - 1U : 1U) : 1U;
            if (d->preferred == NO_ANCHOR) d->preferred = visual_column(d, start, old);
            while (count-- != 0U) {
                if (type == KEY_EVENT_UP || type == KEY_EVENT_PAGE_UP) {
                    if (start == 0U) break;
                    start = line_start(d, start - 1U);
                } else {
                    uint32_t end = line_end(d, start);
                    if (end == d->length) break;
                    start = end + 1U;
                }
            }
            next = offset_in_line(d, start, d->preferred);
            break;
        }
    }
    if (type == KEY_EVENT_HOME || type == KEY_EVENT_END || type == KEY_EVENT_LEFT || type == KEY_EVENT_RIGHT)
        d->preferred = NO_ANCHOR;
    if (shift && d->anchor == NO_ANCHOR) d->anchor = old;
    else if (!shift) d->anchor = NO_ANCHOR;
    d->cursor = next;
}

static void editor_key(Ide* ide, Document* d, const GuiEvent* event, char lower) {
    uint32_t from, to;
    int ctrl = (event->modifiers & KEY_MOD_CTRL) != 0U;
    selection(d, &from, &to);
    if (event->key_type == KEY_EVENT_COPY || (ctrl && lower == 'x')) {
        if (from == to) { status(ide, "Select text to copy or cut."); return; }
        ide->clipboard_size = to - from;
        bytes(ide->clipboard, d->text + from, ide->clipboard_size);
        if (ctrl && lower == 'x') (void)edit(ide, d, from, to, "", 0U);
        else status(ide, "Copied to PrismIDE clipboard.");
        return;
    }
    if (event->key_type == KEY_EVENT_PASTE) {
        if (ide->clipboard_size != 0U) (void)edit(ide, d, from, to, ide->clipboard, ide->clipboard_size);
        else status(ide, "The PrismIDE clipboard is empty.");
        return;
    }
    if (ctrl) {
        if (lower == 'z' || lower == 'y') { undo(ide, d, lower == 'y'); return; }
        if (lower == 'a') { d->anchor = 0U; d->cursor = d->length; d->preferred = NO_ANCHOR; return; }
        if (lower == 'j') { (void)find_next(ide, d); return; }
    }
    switch (event->key_type) {
        case KEY_EVENT_LEFT: case KEY_EVENT_RIGHT: case KEY_EVENT_UP: case KEY_EVENT_DOWN:
        case KEY_EVENT_HOME: case KEY_EVENT_END: case KEY_EVENT_PAGE_UP: case KEY_EVENT_PAGE_DOWN:
            move_cursor(ide, d, event);
            break;
        case KEY_EVENT_BACKSPACE: case KEY_EVENT_DELETE:
            if (from == to) {
                if (event->key_type == KEY_EVENT_BACKSPACE && from != 0U) from--;
                if (event->key_type == KEY_EVENT_DELETE && to < d->length) to++;
            }
            (void)edit(ide, d, from, to, "", 0U);
            break;
        case KEY_EVENT_ENTER: {
            char indent[65] = {'\n'};
            uint32_t n = 1U, i = line_start(d, from);
            while (n < sizeof(indent) && i < from && (d->text[i] == ' ' || d->text[i] == '\t'))
                indent[n++] = d->text[i++];
            (void)edit(ide, d, from, to, indent, n);
            break;
        }
        case KEY_EVENT_CHARACTER:
            if (ctrl || (event->modifiers & KEY_MOD_ALT)) break;
            if (event->character == '\t') {
                uint32_t start = line_start(d, d->cursor);
                if (event->modifiers & KEY_MOD_SHIFT) {
                    uint32_t end = start;
                    if (d->text[end] == '\t') end++;
                    else while (end - start < TAB_WIDTH && d->text[end] == ' ') end++;
                    if (end != start) {
                        uint32_t cursor = d->cursor;
                        if (edit(ide, d, start, end, "", 0U))
                            d->cursor = cursor - min(cursor - start, end - start);
                    }
                } else {
                    uint32_t col = visual_column(d, line_start(d, from), from);
                    (void)edit(ide, d, from, to, "    ", TAB_WIDTH - col % TAB_WIDTH);
                }
            } else if (event->character >= 32 && event->character <= 126)
                (void)edit(ide, d, from, to, &event->character, 1U);
            break;
        default: break;
    }
}

static void keyboard(Ide* ide, const GuiEvent* event) {
    char lower = event->character;
    if (lower >= 'A' && lower <= 'Z') lower += 'a' - 'A';
    if (lower == 27 && ide->running && (event->modifiers & KEY_MOD_CTRL)) {
        command(ide, STOP);
        return;
    }
    if (ide->prompt != PROMPT_NONE) { prompt_key(ide, event, lower); return; }
    Document* d = current(ide);
    int key = event->key_type;
    if (ide->completing && d != 0) {
        if (ide->choices_count != 0U && !(event->modifiers & (KEY_MOD_CTRL | KEY_MOD_ALT | KEY_MOD_SHIFT))
            && (key == KEY_EVENT_UP || key == KEY_EVENT_DOWN)) {
            if (key == KEY_EVENT_UP && ide->choice > 0U) ide->choice--;
            if (key == KEY_EVENT_DOWN && ide->choice + 1U < ide->choices_count) ide->choice++;
            return;
        }
        if (lower == 27 && !(event->modifiers & (KEY_MOD_CTRL | KEY_MOD_ALT))) {
            ide->completing = ide->indexing = 0;
            return;
        }
        if (ide->choices_count != 0U && !(event->modifiers & (KEY_MOD_CTRL | KEY_MOD_ALT | KEY_MOD_SHIFT))
            && (key == KEY_EVENT_ENTER || (key == KEY_EVENT_CHARACTER && event->character == '\t'))) {
            const char* completion = ide->choices[ide->choice].text;
            ide->completing = ide->indexing = 0;
            (void)edit(ide, d, ide->prefix_start, ide->prefix_end, completion, ide_length(completion));
            return;
        }
        ide->completing = ide->indexing = 0;
    }
    if (event->modifiers & KEY_MOD_CTRL) {
        int action = NONE;
        if (key == KEY_EVENT_ENTER) { command(ide, RUN); return; }
        switch (lower) {
            case 'n': action = NEW_PROJECT; break;
            case 'o': action = (event->modifiers & KEY_MOD_SHIFT) ? OPEN_RECENT : OPEN_PROJECT; break;
            case 'k': action = MENU; break;
            case 'e': action = SHOW_EXPLORER; break;
            case 'b': action = BUILD; break;
            case 's': action = (event->modifiers & KEY_MOD_SHIFT) ? SAVE_AS : SAVE; break;
            case 'l': action = SHOW_OUTPUT; break;
            case 'd': action = SHOW_PROBLEMS; break;
            case 'f': action = FIND; break;
            case 'r': action = REPLACE; break;
            case 'g': action = GOTO; break;
            case 'q': action = QUIT; break;
            case 'w': action = CLOSE_TAB; break;
            case ' ': action = COMPLETE; break;
            case '\t': action = NEXT_TAB; break;
            default: break;
        }
        if (action != NONE) { command(ide, action); return; }
    }
    if (lower == 27) { ide->focus = EDITOR; return; }
    if (ide->focus == EXPLORER) {
        if (key == KEY_EVENT_UP && ide->entry > 0U) ide->entry--;
        else if (key == KEY_EVENT_DOWN && ide->entry + 1U < ide->directory.count) ide->entry++;
        else if (key == KEY_EVENT_HOME) ide->entry = 0U;
        else if (key == KEY_EVENT_END && ide->directory.count != 0U) ide->entry = ide->directory.count - 1U;
        else if (key == KEY_EVENT_LEFT) command(ide, UP_DIRECTORY);
        else if (key == KEY_EVENT_ENTER || key == KEY_EVENT_RIGHT) command(ide, OPEN_ENTRY);
        else if (key == KEY_EVENT_PAGE_UP) command(ide, PREVIOUS_PAGE);
        else if (key == KEY_EVENT_PAGE_DOWN) command(ide, NEXT_PAGE);
        else if (key == KEY_EVENT_DELETE) command(ide, DELETE_ENTRY);
    } else if (ide->focus == TOOLS) {
        if (key == KEY_EVENT_ENTER && ide->panel == PANEL_PROBLEMS) go_to_problem(ide);
        else if (key == KEY_EVENT_END && ide->panel == PANEL_RUN) ide->panel_scroll = UINT32_MAX;
        else if (key == KEY_EVENT_UP || key == KEY_EVENT_PAGE_UP) {
            uint32_t top = min(ide->panel_scroll, ide->panel_scroll_limit);
            ide->panel_scroll = top > 0U ? top - 1U : 0U;
        } else if ((key == KEY_EVENT_DOWN || key == KEY_EVENT_PAGE_DOWN)
            && ide->panel_scroll < ide->panel_scroll_limit) ide->panel_scroll++;
        else if (ide->panel == PANEL_RUN && run_waiting(ide)) run_key(ide, event);
    } else if (d != 0) {
        uint32_t revision = d->revision;
        int trigger = !(event->modifiers & (KEY_MOD_CTRL | KEY_MOD_ALT))
            && ((key == KEY_EVENT_CHARACTER && (ide_ident(event->character) || event->character == '.'))
                || (key == KEY_EVENT_BACKSPACE && d->cursor != 0U
                    && (ide_ident(d->text[d->cursor - 1U]) || d->text[d->cursor - 1U] == '.')));
        editor_key(ide, d, event, lower);
        if (trigger && d->revision != revision && d->anchor == NO_ANCHOR)
            completion_start(ide, d, 0);
    }
}

static void label_number(char* label, uint32_t capacity, uint32_t n) {
    char number[11];
    gui_number(number, n);
    gui_append(label, number, capacity);
}

static uint32_t add_tool(Ide* ide, uint32_t x, uint32_t width, int action, const char* name) {
    if (x + width <= ide->window.width && ide->window.height >= 27U)
        gui_component(&ide->scene, GUI_COMPONENT_TOOL, (uint32_t)action, (uint16_t)x, 2U,
            (uint16_t)width, 24U, name);
    return x + width + 3U;
}

static void layout(Ide* ide) {
    gui_clear(&ide->scene, sizeof(ide->scene));
    ide->columns = min(ide->window.width / 8U, GUI_CELL_COLUMNS);
    ide->rows = ide->window.height > TOOL_HEIGHT
        ? min((ide->window.height - TOOL_HEIGHT) / 16U, GUI_CELL_ROWS) : 0U;
    uint32_t x = 2U;
    x = add_tool(ide, x, 51U, MENU, "Menu");
    x = add_tool(ide, x, 42U, NEW_PROJECT, "New");
    x = add_tool(ide, x, 48U, OPEN_PROJECT, "Open");
    x = add_tool(ide, x, 45U, SAVE, "Save");
    x = add_tool(ide, x, 48U, BUILD, "Build");
    x = add_tool(ide, x, 48U, ide->running ? STOP : RUN, ide->running ? "Stop" : "Run");
    x = add_tool(ide, x, 47U, SHOW_EXPLORER, "Files");
    x = add_tool(ide, x, 58U, SHOW_OUTPUT, "Output");
    (void)add_tool(ide, x, 77U, SHOW_PROBLEMS, "Problems");
    x = 2U;
    for (uint32_t i = 0U; i < TABS; i++) {
        if (ide->tabs[i].path[0] == '\0') continue;
        if (x + 102U > ide->window.width || ide->window.height < TOOL_HEIGHT) break;
        char name[GUI_TEXT_MAX];
        gui_copy(name, ide_leaf(ide->tabs[i].path), sizeof(name));
        if (dirty(&ide->tabs[i])) gui_append(name, " *", sizeof(name));
        gui_component(&ide->scene, i == ide->active ? GUI_COMPONENT_TAB_ACTIVE : GUI_COMPONENT_TAB,
            TAB_ID + i, (uint16_t)x, 28U, 102U, 24U, name);
        x += 104U;
    }
    uint32_t body = ide->rows > 2U ? ide->rows - 2U : 0U;
    uint32_t panel = ide->panel == PANEL_HIDDEN ? 0U : body > PANEL_HEIGHT + 4U ? PANEL_HEIGHT
        : ide->focus == TOOLS ? body : 0U;
    ide->panel_y = body - panel;
    ide->editor_rows = ide->panel_y;
    ide->editor_x = 0U;
    if (ide->show_explorer && ide->root[0] != '\0' && ide->editor_rows >= 5U) {
        if (ide->columns >= 46U) ide->editor_x = SIDEBAR;
        else if (ide->focus == EXPLORER) ide->editor_x = ide->columns;
    }
    ide->explorer_rows = ide->editor_x != 0U ? min(ide->editor_rows - 3U, GUI_FILES_PER_PAGE) : 0U;
    if (ide->columns != 0U && ide->rows != 0U)
        gui_component(&ide->scene, GUI_COMPONENT_CELLS, EDITOR_CELLS_ID, 0U, TOOL_HEIGHT,
            (uint16_t)(ide->columns * 8U), (uint16_t)(ide->rows * 16U), "");
    if (ide->explorer_rows != 0U) {
        if (ide->entry < ide->explorer_top) ide->explorer_top = ide->entry;
        if (ide->entry >= ide->explorer_top + ide->explorer_rows)
            ide->explorer_top = ide->entry - ide->explorer_rows + 1U;
        if (ide->prompt == PROMPT_NONE && ide->editor_x >= 13U) {
            for (uint32_t i = 0U; i < ide->explorer_rows && ide->explorer_top + i < ide->directory.count; i++) {
                uint32_t index = ide->explorer_top + i;
                gui_component(&ide->scene, GUI_COMPONENT_TOOL, ENTRY_ID + index, 0U,
                    (uint16_t)(TOOL_HEIGHT + (i + 3U) * 16U),
                    (uint16_t)(ide->editor_x * 8U), 16U, "");
            }
        }
    }
}

static void put(Ide* ide, uint32_t x, char c, uint32_t fg, uint32_t bg, uint8_t attr) {
    if (x >= ide->columns) return;
    if (c < 32 || c > 126) c = ' ';
    GuiCell* cell = &ide->row.cells[x];
    cell->codepoint = (uint32_t)c;
    cell->foreground = fg;
    cell->background = bg;
    cell->attributes = attr;
}

static void fill(Ide* ide, uint32_t x, uint32_t end, uint32_t bg) {
    for (uint32_t i = x; i < end; i++) put(ide, i, ' ', INK, bg, 0U);
}

static void line_text(Ide* ide, uint32_t x, uint32_t end, const char* text, uint32_t ink, uint32_t bg) {
    for (; x < end && *text != '\0'; x++, text++) put(ide, x, *text, ink, bg, 0U);
}

static void draw_explorer(Ide* ide, uint32_t row) {
    uint32_t width = ide->editor_x;
    if (width == 0U) return;
    char value[GUI_TEXT_MAX];
    uint32_t bg = TOOL_BG;
    if (row == 0U) {
        gui_copy(value, ide->focus == EXPLORER ? "> " : "  ", sizeof(value));
        gui_append(value, ide->project.name, sizeof(value));
        gui_append(value, " / Files", sizeof(value));
    } else if (row == 1U) {
        gui_copy(value, "/", sizeof(value));
        gui_append(value, ide_leaf(ide->directory.path), sizeof(value));
    } else if (row == 2U) {
        gui_copy(value, "Page ", sizeof(value));
        label_number(value, sizeof(value), ide->directory.offset / GUI_FILES_PER_PAGE + 1U);
        gui_append(value, "  PgUp/PgDn", sizeof(value));
    } else {
        uint32_t index = ide->explorer_top + row - 3U;
        value[0] = '\0';
        if (row - 3U < ide->explorer_rows && index < ide->directory.count) {
            const GuiFileEntry* entry = &ide->directory.entries[index];
            if (index == ide->entry) bg = ide->focus == EXPLORER ? SELECT_BG : LINE_BG;
            gui_copy(value, index == ide->entry ? "> " : "  ", sizeof(value));
            if (entry->directory) gui_append(value, "/", sizeof(value));
            gui_append(value, entry->name, sizeof(value));
        }
    }
    fill(ide, 0U, width, bg);
    line_text(ide, 0U, width > 1U ? width - 1U : width, value, row == 0U ? ACCENT : INK, bg);
}

static void draw_source(Ide* ide, Document* d, uint32_t row, uint32_t start) {
    if (start == NO_ANCHOR || ide->editor_x >= ide->columns) return;
    uint32_t end = line_end(d, start), from, to;
    uint32_t last_x = ide->columns, gutter = 7U, x = ide->editor_x;
    uint32_t bg = d->cursor >= start && d->cursor <= end ? LINE_BG : EDIT_BG;
    if (last_x - x <= gutter) gutter = 0U;
    fill(ide, x, last_x, bg);
    if (gutter != 0U) {
        char number[11];
        gui_number(number, row);
        line_text(ide, x + 5U - ide_length(number), x + 5U, number, MUTED, bg);
        put(ide, x + 5U, d->left != 0U ? '<' : '|', MUTED, bg, 0U);
    }
    x += gutter;
    selection(d, &from, &to);
    static const uint32_t colors[] = {MUTED, INK, 0x96C6FFU, 0xFFBD98U,
        0xB0E4AAU, 0x92B89AU, 0xC8BDD9U, 0xE2C58FU, 0xC8A6E8U};
    uint32_t col = 0U;
    for (uint32_t i = start; i < end && col < d->left + last_x - x;) {
        int kind;
        uint32_t n = ide_token(d->text + i, end - i, &kind);
        while (n-- != 0U) {
            char c = d->text[i];
            uint32_t w = cell_width(c, col);
            uint32_t cbg = from <= i && i < to ? SELECT_BG : bg;
            uint8_t caret = d->cursor == i && ide->focus == EDITOR
                && ide->prompt == PROMPT_NONE ? GUI_CELL_CARET : 0U;
            for (uint32_t j = 0U; j < w; j++, col++) {
                if (col >= d->left) put(ide, x + col - d->left, c, colors[kind], cbg, j == 0U ? caret : 0U);
            }
            i++;
        }
    }
    if (col >= d->left && col - d->left < last_x - x && d->cursor == end
        && ide->focus == EDITOR && ide->prompt == PROMPT_NONE)
        put(ide, x + col - d->left, ' ', ACCENT, bg, GUI_CELL_CARET);
}

static const char* panel_line(Ide* ide, uint32_t i, char location[LOG_WIDTH]) {
    if (ide->panel == PANEL_OUTPUT)
        return i < ide->log_count ? ide->log[i] : (!i ? "No build yet. Ctrl+B builds." : 0);
    if (!is_problem(ide)) return i == 0U ? "No build problems." : 0;
    if (i == 0U) return build_label(ide->result.result);
    if (i == 1U) return ide->result.message;
    if (i == 2U && ide->result.line != 0U) {
        gui_copy(location, ide->result.path, LOG_WIDTH);
        gui_append(location, ":", LOG_WIDTH);
        label_number(location, LOG_WIDTH, ide->result.line);
        gui_append(location, ":", LOG_WIDTH);
        label_number(location, LOG_WIDTH, ide->result.column);
        return location;
    }
    return 0;
}

static uint32_t wrapped_panel_line(Ide* ide, uint32_t visual, int draw) {
    uint32_t seen = 0U, width = ide->columns > 2U ? ide->columns - 2U : 1U;
    for (uint32_t i = 0U; i < LOG_ROWS; i++) {
        char location[LOG_WIDTH];
        const char* text = panel_line(ide, i, location);
        if (text == 0) break;
        uint32_t n = ide_length(text), height = n != 0U ? (n + width - 1U) / width : 1U;
        if (draw && visual >= seen && visual < seen + height) {
            line_text(ide, 1U, 1U + width, text + (visual - seen) * width,
                ide->panel == PANEL_PROBLEMS ? ERROR_INK : INK, TOOL_BG);
            return 0U;
        }
        seen += height;
    }
    return seen;
}

static uint32_t run_output_line(Ide* ide, uint32_t visual, int draw) {
    uint32_t width = ide->columns > 2U ? ide->columns - 2U : 1U;
    const char* output = ide->preview.output;
    uint32_t row = 0U, from = 0U;
    for (uint32_t i = 0U; i <= ide->preview.length; i++) {
        int end = i == ide->preview.length || output[i] == '\n';
        if (!end && i - from < width) continue;
        if (end && i == from && i == ide->preview.length) break;
        if (draw && row == visual) {
            for (uint32_t x = 0U; from + x < i; x++) put(ide, x + 1U, output[from + x], INK, TOOL_BG, 0U);
            return 0U;
        }
        row++;
        from = end ? i + 1U : i;
    }
    if (draw && row == visual) {
        if (ide->preview.truncated) line_text(ide, 1U, ide->columns, "[Output truncated]", ERROR_INK, TOOL_BG);
        else if (row == 0U) line_text(ide, 1U, ide->columns, ide->project.target == IDE_TARGET_GUI
            ? "(GUI projects display results in their own window)" : "(No program output)", MUTED, TOOL_BG);
    }
    return row + (ide->preview.truncated || row == 0U);
}

static void draw_run_panel(Ide* ide, uint32_t row, uint32_t top) {
    if (row == 0U) {
        char label[LOG_WIDTH];
        line_text(ide, 1U, ide->columns, "RUN  |  ", ACCENT, TOOL_BG);
        line_text(ide, 9U, ide->columns, run_label(ide, label),
            ide->preview.state >= BCVM_PREVIEW_FAULT ? ERROR_INK : ACCENT, TOOL_BG);
    } else if (run_waiting(ide) && row == ide->rows - ide->panel_y - 3U) {
        uint32_t length = ide->run_input.length;
        uint32_t width = ide->columns > 5U ? ide->columns - 5U : 0U;
        uint32_t start = length > width ? length - width : 0U;
        fill(ide, 0U, ide->columns, SELECT_BG);
        line_text(ide, 1U, ide->columns, "> ", ACCENT, SELECT_BG);
        for (uint32_t i = start; i < length; i++)
            put(ide, 3U + i - start, ide->run_input.data[i], INK, SELECT_BG, 0U);
        put(ide, 3U + length - start, '_', ACCENT, SELECT_BG, 0U);
    } else (void)run_output_line(ide, top + row - 1U, 1);
}

static void draw_footer(Ide* ide, Document* d, uint32_t row, uint32_t line) {
    char text[LOG_WIDTH] = "";
    fill(ide, 0U, ide->columns, TOOL_BG);
    if (row == ide->rows - 1U) {
        if (d != 0) {
            gui_copy(text, ide_leaf(d->path), sizeof(text));
            gui_append(text, "  Ln ", sizeof(text));
            label_number(text, sizeof(text), line);
            gui_append(text, " Col ", sizeof(text));
            label_number(text, sizeof(text), d->cursor - line_start(d, d->cursor) + 1U);
            gui_append(text, dirty(d) ? "  INS *" : "  INS", sizeof(text));
        } else gui_copy(text, "No document", sizeof(text));
        gui_append(text, "  |  ", sizeof(text));
        if (ide->root[0] != '\0') {
            gui_append(text, target(ide), sizeof(text));
            gui_append(text, " / ", sizeof(text));
            gui_append(text, ide->building ? "Building" : build_label(ide->result.result), sizeof(text));
            if (!ide->building && ide->result.result != GUI_IDE_PENDING && ide->build_revision != ide->revision)
                gui_append(text, " (stale)", sizeof(text));
        } else gui_append(text, "Ctrl+N New  Ctrl+O Open", sizeof(text));
        line_text(ide, 1U, ide->columns, text, ACCENT, TOOL_BG);
    } else line_text(ide, 1U, ide->columns, ide->status[0] != '\0' ? ide->status
        : "Ctrl+K Menu  |  Ctrl+Space completion  |  Tab accepts", INK, TOOL_BG);
}

typedef struct {
    uint32_t x, y, width, height, first;
} CompletionBox;

static int completion_box(const Ide* ide, const Document* d, CompletionBox* box) {
    if (!ide->completing || d == 0 || ide->editor_rows < 2U || ide->columns <= ide->editor_x)
        return 0;
    uint32_t line = line_number(d, d->cursor);
    uint32_t gutter = ide->columns - ide->editor_x > 7U ? 7U : 0U;
    uint32_t text_x = ide->editor_x + gutter;
    uint32_t col = visual_column(d, line_start(d, d->cursor), d->cursor);
    if (line <= d->top || line > d->top + ide->editor_rows || col < d->left
        || col - d->left >= ide->columns - text_x) return 0;
    uint32_t caret_y = line - d->top - 1U;
    uint32_t below = ide->editor_rows - caret_y - 1U, above = caret_y;
    uint32_t wanted = min(6U, ide->choices_count != 0U ? ide->choices_count : 1U);
    uint32_t available = below < wanted && above > below ? above : below;
    if (available == 0U) return 0;
    box->height = min(wanted, available);
    box->y = below < wanted && above > below ? caret_y - box->height : caret_y + 1U;
    box->width = min(42U, ide->columns - text_x);
    box->x = text_x + col - d->left;
    if (box->x + box->width > ide->columns) box->x = ide->columns - box->width;
    box->first = ide->choice < box->height ? 0U : ide->choice - box->height + 1U;
    return 1;
}

static void draw_completion(Ide* ide, uint32_t y) {
    CompletionBox box;
    if (!completion_box(ide, current(ide), &box) || y < box.y || y >= box.y + box.height) return;
    uint32_t index = box.first + y - box.y;
    char text[LOG_WIDTH];
    if (ide->choices_count == 0U) {
        gui_copy(text, ide->indexing ? "Scanning project..." : "No matches", sizeof(text));
    } else if (index < ide->choices_count) {
        gui_copy(text, index == ide->choice ? "> " : "  ", sizeof(text));
        gui_append(text, ide->choices[index].text, sizeof(text));
        gui_append(text, "  ", sizeof(text));
        gui_append(text, ide->choices[index].detail, sizeof(text));
    } else return;
    uint32_t bg = ide->choices_count != 0U && index == ide->choice ? SELECT_BG : TOOL_BG;
    fill(ide, box.x, box.x + box.width, bg);
    line_text(ide, box.x, box.x + box.width, text, INK, bg);
}

static void prompt_input_view(const Ide* ide, uint32_t* text_x, uint32_t* end,
    uint32_t* top, uint32_t* first) {
    uint32_t x = ide->columns > 60U ? (ide->columns - 60U) / 2U : 0U;
    *end = min(x + 60U, ide->columns);
    *top = ide->rows > 12U ? 2U : 0U;
    *text_x = min(x + 3U, *end);
    uint32_t width = *end - *text_x;
    *first = width != 0U && ide->input_cursor >= width ? ide->input_cursor - width + 1U : 0U;
}

static void draw_popup(Ide* ide, uint32_t y) {
    if (ide->prompt == PROMPT_NONE) {
        draw_completion(ide, y);
        return;
    }
    if (ide->rows < 4U) return;
    uint32_t top = ide->rows > 12U ? 2U : 0U;
    uint32_t x = ide->columns > 60U ? (ide->columns - 60U) / 2U : 0U;
    uint32_t end = min(x + 60U, ide->columns);
    if (y < top || y >= ide->rows - 2U) return;
    uint32_t row = y - top;
    char text[LOG_WIDTH];
    if (ide->prompt == PROMPT_MENU) {
        uint32_t visible = min(10U, ide->rows - top - 3U);
        uint32_t first = ide->menu_index < visible ? 0U : ide->menu_index - visible + 1U;
        if (row == 0U) gui_copy(text, "COMMANDS  |  arrows + Enter  |  Esc cancels", sizeof(text));
        else if (row <= visible && first + row - 1U < COMMANDS) {
            uint32_t choice = first + row - 1U;
            gui_copy(text, choice == ide->menu_index ? "> " : "  ", sizeof(text));
            gui_append(text, commands[choice].name, sizeof(text));
            if (commands[choice].key[0] != '\0') {
                gui_append(text, "   ", sizeof(text));
                gui_append(text, commands[choice].key, sizeof(text));
            }
        } else return;
    } else if (ide->prompt == PROMPT_PROJECT_TYPE) {
        if (row == 0U) gui_copy(text, "NEW PROJECT  |  arrows + Enter or 1-4", sizeof(text));
        else if (row <= PROJECT_TYPES) {
            gui_copy(text, row - 1U == ide->project_type_index ? "> " : "  ", sizeof(text));
            gui_append(text, project_types[row - 1U].name, sizeof(text));
        } else return;
    } else if (ide->prompt != PROMPT_NONE) {
        if (row >= 3U) return;
        if (ide->prompt == PROMPT_TEXT) {
            if (row == 0U) gui_copy(text, prompt_label(ide->action), sizeof(text));
            else if (row == 1U) {
                uint32_t text_x, input_end, input_top, first;
                prompt_input_view(ide, &text_x, &input_end, &input_top, &first);
                gui_copy(text, "> ", sizeof(text));
                gui_append(text, ide->input + first, sizeof(text));
            } else gui_copy(text, "Enter accepts | Esc cancels", sizeof(text));
        } else if (ide->prompt == PROMPT_DIRTY) {
            int compiling = ide->action == BUILD || ide->action == RUN;
            gui_copy(text, row == 0U ? "UNSAVED CHANGES" : row == 1U
                ? (compiling ? "Save before compiling the project?" : "Keep your changes before continuing?")
                : (ide->action == RUN ? "[S] Save and run   [Esc] Cancel" : compiling
                    ? "[S] Save and build   [Esc] Cancel" : "[S] Save   [D] Discard   [Esc] Cancel"), sizeof(text));
        } else {
            gui_copy(text, row == 0U ? (ide->prompt == PROMPT_DELETE ? "DELETE PROJECT ENTRY"
                : ide->prompt == PROMPT_SAVE_AS_OVERWRITE ? "REPLACE EXISTING SOURCE" : "REPLACE EXISTING OUTPUT")
                : row == 2U ? "[Y] Confirm   [N/Esc] Cancel"
                : (ide->prompt == PROMPT_DELETE ? ide->directory.entries[ide->entry].name
                    : ide->prompt == PROMPT_SAVE_AS_OVERWRITE ? ide->file_dialog.result : ide->result.output), sizeof(text));
        }
    } else return;
    fill(ide, x, end, row == 0U ? SELECT_BG : TOOL_BG);
    line_text(ide, x + 1U, end, text, row == 0U ? ACCENT : INK, row == 0U ? SELECT_BG : TOOL_BG);
    if (ide->prompt == PROMPT_TEXT && row == 1U) {
        uint32_t text_x, input_end, input_top, first;
        prompt_input_view(ide, &text_x, &input_end, &input_top, &first);
        for (uint32_t i = text_x; i < input_end; i++) ide->row.cells[i].attributes |= GUI_CELL_EDITABLE;
        if (ide->input_cursor >= first && ide->input_cursor - first < input_end - text_x)
            ide->row.cells[text_x + ide->input_cursor - first].attributes |= GUI_CELL_CARET;
    }
}

static int render(Ide* ide) {
    if (ide->file_dialog_active) {
        file_dialog_scene(&ide->file_dialog, &ide->scene, ide->window.width, ide->window.height);
        if (!same_bytes(&ide->scene, &ide->previous_scene, sizeof(ide->scene))) {
            if (gui_call(GUI_SERVICE_PRESENT, &ide->scene, 0U) != 0) return 0;
            ide->previous_scene = ide->scene;
        }
        return 1;
    }
    layout(ide);
    Document* d = current(ide);
    uint32_t line = d != 0 ? line_number(d, d->cursor) : 1U;
    uint32_t start = NO_ANCHOR;
    if (d != 0 && ide->editor_rows != 0U && ide->columns > ide->editor_x) {
        if (line <= d->top) d->top = line - 1U;
        if (line > d->top + ide->editor_rows) d->top = line - ide->editor_rows;
        uint32_t col = visual_column(d, line_start(d, d->cursor), d->cursor);
        uint32_t width = ide->columns - ide->editor_x;
        if (width > 7U) width -= 7U;
        if (col < d->left) d->left = col;
        if (col >= d->left + width) d->left = col - width + 1U;
        start = line_offset(d, d->top + 1U);
    }
    uint32_t panel_count = ide->rows > ide->panel_y + 2U ? ide->rows - ide->panel_y - 3U : 0U;
    ide->panel_scroll_limit = 0U;
    if (panel_count != 0U) {
        uint32_t length = ide->panel == PANEL_RUN ? run_output_line(ide, 0U, 0) : wrapped_panel_line(ide, 0U, 0);
        if (ide->panel == PANEL_RUN && run_waiting(ide)) panel_count--;
        ide->panel_scroll_limit = length > panel_count ? length - panel_count : 0U;
        if (ide->panel_scroll != UINT32_MAX) ide->panel_scroll = min(ide->panel_scroll, ide->panel_scroll_limit);
    }
    uint32_t panel_top = min(ide->panel_scroll, ide->panel_scroll_limit);
    for (uint32_t y = 0U; y < ide->rows; y++) {
        fill(ide, 0U, ide->columns, EDIT_BG);
        if (y + 2U >= ide->rows) draw_footer(ide, d, y, line);
        else if (y >= ide->panel_y) {
            fill(ide, 0U, ide->columns, TOOL_BG);
            if (ide->panel == PANEL_RUN) draw_run_panel(ide, y - ide->panel_y, panel_top);
            else if (y == ide->panel_y) line_text(ide, 1U, ide->columns, ide->panel == PANEL_PROBLEMS
                ? "PROBLEMS  |  Enter jumps to source  |  Ctrl+D" : "OUTPUT  |  Ctrl+L focuses, arrows scroll",
                ACCENT, TOOL_BG);
            else (void)wrapped_panel_line(ide, ide->panel_scroll + y - ide->panel_y - 1U, 1);
        } else {
            draw_explorer(ide, y);
            if (d != 0) {
                draw_source(ide, d, d->top + y + 1U, start);
                if (ide->prompt == PROMPT_NONE) {
                    uint32_t gutter = ide->columns - ide->editor_x > 7U ? 7U : 0U;
                    for (uint32_t x = ide->editor_x + gutter; x < ide->columns; x++)
                        ide->row.cells[x].attributes |= GUI_CELL_EDITABLE;
                }
                if (start != NO_ANCHOR) {
                    uint32_t end = line_end(d, start);
                    start = end < d->length ? end + 1U : NO_ANCHOR;
                }
            } else if (y == 2U) line_text(ide, ide->editor_x + 1U, ide->columns,
                "Create or open a project to start editing.", INK, EDIT_BG);
        }
        draw_popup(ide, y);
        uint32_t size = ide->columns * sizeof(GuiCell);
        if (size != 0U && !same_bytes(ide->row.cells, ide->previous_cells.cells[y], size)) {
            ide->row.column = 0U;
            ide->row.count = ide->columns;
            ide->row.row = y;
            if (gui_call(GUI_SERVICE_CELLS, &ide->row, 0U) != 0) return 0;
            bytes((char*)ide->previous_cells.cells[y], (const char*)ide->row.cells, size);
        }
    }
    if (!same_bytes(&ide->scene, &ide->previous_scene, sizeof(ide->scene))) {
        if (gui_call(GUI_SERVICE_PRESENT, &ide->scene, 0U) != 0) return 0;
        ide->previous_scene = ide->scene;
    }
    return 1;
}

static void click(Ide* ide, const GuiEvent* event) {
    if (ide->prompt != PROMPT_NONE) {
        if (ide->prompt == PROMPT_TEXT && event->id == EDITOR_CELLS_ID && ide->rows >= 4U) {
            uint32_t col = (uint32_t)event->key_type & 0xFFFFU;
            uint32_t row = (uint32_t)event->key_type >> 16;
            uint32_t text_x, end, top, first;
            prompt_input_view(ide, &text_x, &end, &top, &first);
            if (row == top + 1U && col >= text_x && col < end)
                ide->input_cursor = min(first + col - text_x, ide_length(ide->input));
        }
        return;
    }
    uint32_t id = event->id;
    if (id == EDITOR_CELLS_ID) {
        uint32_t col = (uint32_t)event->key_type & 0xFFFFU;
        uint32_t row = (uint32_t)event->key_type >> 16;
        Document* d = current(ide);
        CompletionBox box;
        if (completion_box(ide, d, &box) && col >= box.x && col < box.x + box.width
            && row >= box.y && row < box.y + box.height) {
            uint32_t choice = box.first + row - box.y;
            if (choice < ide->choices_count) {
                const char* text = ide->choices[choice].text;
                (void)edit(ide, d, ide->prefix_start, ide->prefix_end, text, ide_length(text));
            }
            ide->completing = ide->indexing = 0;
            return;
        }
        ide->indexing = ide->completing = 0;
        if (d != 0 && row < ide->editor_rows && col >= ide->editor_x && col < ide->columns) {
            uint32_t start = line_offset(d, d->top + row + 1U);
            uint32_t gutter = ide->columns - ide->editor_x > 7U ? 7U : 0U;
            uint32_t text_x = ide->editor_x + gutter;
            d->cursor = start == NO_ANCHOR ? d->length : offset_in_line(d, start,
                col < text_x ? 0U : d->left + col - text_x);
            d->anchor = d->preferred = NO_ANCHOR;
            ide->focus = EDITOR;
        }
        return;
    }
    ide->indexing = ide->completing = 0;
    if ((id > NONE && id <= SHOW_PROBLEMS) || id == RUN || id == STOP) command(ide, (int)id);
    else if (id >= TAB_ID && id < TAB_ID + TABS && ide->tabs[id - TAB_ID].path[0] != '\0') {
        ide->active = id - TAB_ID;
        ide->focus = EDITOR;
    } else if (id >= ENTRY_ID && id - ENTRY_ID < ide->directory.count) {
        uint32_t selected = id - ENTRY_ID;
        if (ide->focus == EXPLORER && ide->entry == selected) command(ide, OPEN_ENTRY);
        else { ide->entry = selected; ide->focus = EXPLORER; }
    }
}

__attribute__((section(".entry"), noreturn))
void _start(void) {
    Ide* ide = (Ide*)(uintptr_t)PROCESS_HEAP_ADDRESS;
    if (process_grow_heap((sizeof(*ide) + 4095U) / 4096U) != 0
        || gui_call(GUI_SERVICE_WINDOW_RESIZABLE, 0, 1U) != 0
        || gui_call(GUI_SERVICE_CLOSE_EVENTS, 0, 1U) != 0
        || gui_call(GUI_SERVICE_WINDOW_INFO, &ide->window, 0U) != 0) terminate(1U);
    ide->active = NO_TAB;
    ide->show_explorer = 1;
    status(ide, "Welcome to PrismIDE. Choose New, Open or Ctrl+K for commands.");
    int redraw = 1;
    for (;;) {
        GuiEvent event;
        int polled;
        if (ide->building) {
            poll_build(ide);
            if (!ide->building) redraw = 1;
        }
        if (ide->running && poll_run(ide)) redraw = 1;
        for (uint32_t i = 0U; i < 12U; i++) {
            polled = gui_call(GUI_SERVICE_POLL, &event, 0U);
            if (polled < 0) terminate(1U);
            if (polled == 0) break;
            if (ide->file_dialog_active && (event.type == GUI_EVENT_KEY || event.type == GUI_EVENT_CLICK))
                dialog_event(ide, &event);
            else if (event.type == GUI_EVENT_KEY) keyboard(ide, &event);
            else if (event.type == GUI_EVENT_CLICK) click(ide, &event);
            else if (event.type == GUI_EVENT_CLOSE) {
                ide->indexing = ide->completing = 0;
                ide->file_dialog_active = 0;
                ide->prompt = PROMPT_NONE;
                command(ide, QUIT);
            } else if (event.type == GUI_EVENT_RESIZE) {
                if (gui_call(GUI_SERVICE_WINDOW_INFO, &ide->window, 0U) != 0)
                    status(ide, "Cannot read the window size.");
            } else continue;
            redraw = 1;
        }
        if (ide->indexing) { complete_index(ide); redraw = 1; }
        if (redraw) {
            if (!render(ide)) {
                if (gui_call(GUI_SERVICE_WINDOW_INFO, &ide->window, 0U) != 0)
                    status(ide, "Could not refresh the IDE window.");
            } else redraw = 0;
        }
        gui_yield();
    }
}

static void file_command(Ide* ide, int action) {
    char path[GUI_PATH_MAX];
    if (ide->root[0] == '\0') { status(ide, "Create or open a project first."); return; }
    switch (action) {
        case NEW_SOURCE: case NEW_FOLDER: text_prompt(ide, action); break;
        case RENAME_ENTRY:
            if (selected_path(ide, path)) text_prompt(ide, action);
            break;
        case DELETE_ENTRY:
            if (selected_path(ide, path)) ide->prompt = PROMPT_DELETE;
            break;
        case OPEN_ENTRY:
            ide->show_explorer = 1;
            if (selected_path(ide, path)) {
                if (ide->directory.entries[ide->entry].directory) {
                    if (browse(ide, path, 0U)) { ide->focus = EXPLORER; status(ide, ""); }
                } else (void)open_source(ide, path);
            }
            break;
        case UP_DIRECTORY:
            if (!ide_equal(ide->root, ide->directory.path)) {
                gui_copy(path, ide->directory.path, sizeof(path));
                path[ide_leaf(path) - path - 1] = '\0';
                (void)browse(ide, path, 0U);
            }
            break;
        case REFRESH: (void)browse(ide, ide->directory.path, ide->directory.offset); break;
        case PREVIOUS_PAGE:
            if (ide->directory.offset >= GUI_FILES_PER_PAGE)
                (void)browse(ide, ide->directory.path, ide->directory.offset - GUI_FILES_PER_PAGE);
            break;
        case NEXT_PAGE:
            if (ide->directory.offset + ide->directory.count < ide->directory.total)
                (void)browse(ide, ide->directory.path, ide->directory.offset + GUI_FILES_PER_PAGE);
            break;
        case TARGET: case STARTUP: {
            IdeProject project = ide->project;
            if (action == TARGET && project.api_version != 0U) {
                status(ide, "Application type is fixed. Use New to choose a different project type.");
                return;
            }
            if (action == TARGET) project.target = project.target == IDE_TARGET_APP ? IDE_TARGET_PDR : IDE_TARGET_APP;
            else if (!ide_equal(ide->directory.path, ide->root) || !selected_path(ide, path)
                || ide->directory.entries[ide->entry].directory || !ide_source(ide_leaf(path))
                || ide_leaf(path)[ide_length(ide_leaf(path)) - 1U] != 'C') {
                status(ide, "Select a .C file in the project root.");
                return;
            } else gui_copy(project.source, ide_leaf(path), sizeof(project.source));
            if (write_manifest(ide, ide->root, &project, 1U)) {
                ide->project = project;
                ide->result.result = GUI_IDE_PENDING;
                ide->log_count = ide->panel_scroll = 0U;
                status(ide, "Project settings saved.");
            }
            break;
        }
        default: break;
    }
}
