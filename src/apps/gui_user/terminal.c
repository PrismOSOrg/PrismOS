#include "apps/gui_user/sdk.h"
#include "apps/terminal_emulator.h"
#include "input/keyboard.h"
#include "platform/process_client.h"
#include "platform/pty_client.h"
#include "platform/terminal_session_client.h"

#define TAB_MAX 4U
#define COLUMNS GUI_CELL_COLUMNS
#define ROWS GUI_CELL_ROWS
#define LINES 96U
#define INPUT_CAPACITY 512U
#define SHELL_PATH "/APPS/SHELL.APP"
#define TAB_WIDTH 76U
#define TOOLBAR_TOP 2U
#define TOOLBAR_HEIGHT 28U
#define TERMINAL_TOP 34U
#define STATUS_HEIGHT 18U
#define TERMINAL_BOTTOM 4U

#if TERMINAL_BOLD != GUI_CELL_BOLD || TERMINAL_UNDERLINE != GUI_CELL_UNDERLINE \
    || TERMINAL_INVERSE != GUI_CELL_INVERSE
#error Terminal and GUI cell attribute definitions must agree
#endif

typedef struct {
    uint32_t id, pid, input_head, input_count;
    uint8_t ended;
    uint8_t input[INPUT_CAPACITY];
    TerminalEmulator emulator;
    TerminalCell cells[COLUMNS * LINES];
} TerminalTab;

typedef struct {
    TerminalTab tabs[TAB_MAX];
    uint32_t active, columns, rows;
    uint8_t dirty, scene_dirty, blink;
    uint32_t blink_time;
    char message[GUI_TEXT_MAX];
} TerminalApp;

static void message(TerminalApp* app, const char* text) {
    gui_copy(app->message, text, sizeof(app->message));
    app->scene_dirty = 1U;
}

static int new_tab(TerminalApp* app) {
    TerminalSessionRequest request;
    uint32_t slot;
    for (slot = 0U; slot < TAB_MAX && app->tabs[slot].id != 0U; slot++) {}
    if (slot == TAB_MAX) {
        message(app, "No free tab slots.");
        return -1;
    }
    gui_clear(&request, sizeof(request));
    request.columns = (uint16_t)app->columns;
    request.rows = (uint16_t)app->rows;
    gui_copy(request.path, SHELL_PATH, sizeof(request.path));
    if (terminal_session_call(TERMINAL_SESSION_OPEN, &request) != 0) {
        message(app, "Cannot start /APPS/SHELL.APP.");
        return -1;
    }
    TerminalTab* tab = &app->tabs[slot];
    if (terminal_emulator_init(&tab->emulator, tab->cells, COLUMNS * LINES,
            COLUMNS, LINES, app->columns, app->rows) != 0) {
        if (terminal_session_call(TERMINAL_SESSION_CLOSE, &request) != 0) {
            __asm__ volatile ("int $0x80" : : "a"(1U), "b"(1U) : "memory", "cc");
            for (;;) {}
        }
        message(app, "Could not initialize terminal.");
        return -1;
    }
    tab->id = request.id;
    tab->pid = request.pid;
    tab->input_head = tab->input_count = 0U;
    tab->ended = 0U;
    app->active = slot;
    app->dirty = 1U;
    message(app, "");
    return 0;
}

static void close_tab(TerminalApp* app, uint32_t slot) {
    TerminalSessionRequest request;
    TerminalTab* tab;
    if (slot >= TAB_MAX || app->tabs[slot].id == 0U) return;
    tab = &app->tabs[slot];
    gui_clear(&request, sizeof(request));
    request.id = tab->id;
    if (terminal_session_call(TERMINAL_SESSION_CLOSE, &request) != 0) {
        message(app, "Could not close session.");
        return;
    }
    tab->id = 0U;
    if (app->active == slot) {
        app->active = TAB_MAX;
        for (uint32_t i = 0U; i < TAB_MAX; i++) {
            if (app->tabs[i].id != 0U) { app->active = i; break; }
        }
    }
    app->dirty = 1U;
    message(app, "");
}

static void scene(TerminalApp* app) {
    GuiScene value;
    char label[GUI_TEXT_MAX];
    uint16_t x = 4U;
    uint16_t status_y = (uint16_t)(TERMINAL_TOP + app->rows * 16U + 2U);
    gui_clear(&value, sizeof(value));
    for (uint32_t i = 0U; i < TAB_MAX; i++) {
        if (app->tabs[i].id == 0U) continue;
        gui_copy(label, "Shell ", sizeof(label));
        label[6] = (char)('1' + i);
        gui_component(&value, i == app->active ? GUI_COMPONENT_TAB_ACTIVE : GUI_COMPONENT_TAB,
            100U + i, x, TOOLBAR_TOP, TAB_WIDTH, TOOLBAR_HEIGHT, label);
        gui_component(&value, GUI_COMPONENT_BUTTON, 200U + i, (uint16_t)(x + 56U),
            6U, 18U, 20U, "x");
        x += TAB_WIDTH;
    }
    gui_component(&value, GUI_COMPONENT_BUTTON, 1U, x, TOOLBAR_TOP, 48U, TOOLBAR_HEIGHT, "Tab +");
    x += 52U;
    gui_component(&value, GUI_COMPONENT_BUTTON, 3U, x, TOOLBAR_TOP, 64U, TOOLBAR_HEIGHT, "Window");
    x += 68U;
    gui_component(&value, GUI_COMPONENT_BUTTON, 4U, x, TOOLBAR_TOP, 36U, TOOLBAR_HEIGHT, "Up");
    x += 40U;
    gui_component(&value, GUI_COMPONENT_BUTTON, 5U, x, TOOLBAR_TOP, 44U, TOOLBAR_HEIGHT, "Down");
    if (app->active < TAB_MAX)
        gui_component(&value, GUI_COMPONENT_CELLS, 0U, 4U, TERMINAL_TOP,
            (uint16_t)(app->columns * 8U), (uint16_t)(app->rows * 16U), "");
    else gui_component(&value, GUI_COMPONENT_LABEL, 0U, 8U, 44U, 500U, 24U,
        "Choose Tab + to open a terminal session.");
    if (app->message[0] != '\0')
        gui_component(&value, GUI_COMPONENT_LABEL, 0U, 8U, status_y, 500U, 16U, app->message);
    else if (app->active < TAB_MAX && app->tabs[app->active].ended)
        gui_component(&value, GUI_COMPONENT_LABEL, 0U, 8U, status_y, 500U, 16U,
            "Shell exited. Choose Tab + to start another session.");
    else
        gui_component(&value, GUI_COMPONENT_LABEL, 0U, 8U, status_y, 500U, 16U,
            "Ctrl+C interrupts | Use Up/Down buttons to scroll output.");
    if (gui_call(GUI_SERVICE_PRESENT, &value, 0U) != 0)
        message(app, "Could not present terminal window.");
    else app->scene_dirty = 0U;
}

static void render(TerminalApp* app) {
    GuiCellUpdate update;
    TerminalEmulator* terminal;
    if (app->active >= TAB_MAX) { app->dirty = 0U; return; }
    terminal = &app->tabs[app->active].emulator;
    gui_clear(&update, sizeof(update));
    update.count = app->columns;
    for (uint32_t y = 0U; y < app->rows; y++) {
        update.row = y;
        for (uint32_t x = 0U; x < app->columns; x++) {
            const TerminalCell* cell = terminal_emulator_cell(terminal, x, y);
            uint8_t attributes = cell->attributes;
            if (terminal->view_offset == 0U && terminal->cursor_visible && app->blink
                && terminal->cursor_x == x && terminal->cursor_y == y)
                attributes ^= GUI_CELL_INVERSE;
            update.cells[x] = (GuiCell){cell->codepoint, cell->foreground, cell->background, attributes};
        }
        if (gui_call(GUI_SERVICE_CELLS, &update, 0U) != 0) {
            message(app, "Could not update terminal screen.");
            app->dirty = 0U;
            return;
        }
    }
    app->dirty = 0U;
}

static int resize_terminal(TerminalApp* app) {
    GuiWindowInfo info;
    uint32_t columns, rows;
    if (gui_call(GUI_SERVICE_WINDOW_INFO, &info, 0U) != 0 || info.width < 16U
        || info.height < TERMINAL_TOP + STATUS_HEIGHT + TERMINAL_BOTTOM + 16U)
        return -1;
    columns = (info.width - 8U) / 8U;
    rows = (info.height - TERMINAL_TOP - STATUS_HEIGHT - TERMINAL_BOTTOM) / 16U;
    if (columns > COLUMNS) columns = COLUMNS;
    if (rows > ROWS) rows = ROWS;
    if (columns == 0U || rows == 0U) return -1;
    if (columns == app->columns && rows == app->rows) return 0;
    for (uint32_t i = 0U; i < TAB_MAX; i++) {
        TerminalTab* tab = &app->tabs[i];
        if (tab->id == 0U) continue;
        if (terminal_emulator_resize(&tab->emulator, columns, rows) != 0) return -1;
        PtyRequest request = {tab->id, 0U, 0U, (uint16_t)columns, (uint16_t)rows};
        if (!tab->ended && pty_call(PTY_OP_RESIZE, &request) != 0)
            message(app, "Could not resize terminal session.");
    }
    app->columns = columns;
    app->rows = rows;
    app->dirty = app->scene_dirty = 1U;
    return 0;
}

static void queue_key(TerminalApp* app, const GuiEvent* event) {
    uint8_t bytes[8];
    uint32_t length = 0U;
    if (app->active >= TAB_MAX) return;
    TerminalTab* tab = &app->tabs[app->active];
    if (tab->ended) return;
    if (event->modifiers & KEY_MOD_ALT) bytes[length++] = 27U;
    if (event->key_type == KEY_EVENT_CHARACTER) {
        uint8_t c = (uint8_t)event->character;
        if (event->modifiers & KEY_MOD_CTRL) {
            if (c == ' ') c = '@';
            if (c >= 'a' && c <= 'z') c = (uint8_t)(c - 'a' + 'A');
            if (c >= '@' && c <= '_') c &= 0x1FU;
        }
        bytes[length++] = c;
    } else if (event->key_type == KEY_EVENT_COPY) bytes[length++] = 3U;
    else if (event->key_type == KEY_EVENT_PASTE) bytes[length++] = 22U;
    else if (event->key_type == KEY_EVENT_ENTER) bytes[length++] = '\r';
    else if (event->key_type == KEY_EVENT_BACKSPACE) bytes[length++] = 127U;
    else {
        char final = 0;
        if (event->key_type == KEY_EVENT_UP) final = 'A';
        else if (event->key_type == KEY_EVENT_DOWN) final = 'B';
        else if (event->key_type == KEY_EVENT_RIGHT) final = 'C';
        else if (event->key_type == KEY_EVENT_LEFT) final = 'D';
        else if (event->key_type == KEY_EVENT_HOME) final = 'H';
        else if (event->key_type == KEY_EVENT_END) final = 'F';
        else if (event->key_type == KEY_EVENT_DELETE) final = '~';
        if (final != 0) {
            bytes[length++] = 27U;
            bytes[length++] = '[';
            if (final == '~') bytes[length++] = '3';
            bytes[length++] = (uint8_t)final;
        } else length = 0U;
    }
    if (length > INPUT_CAPACITY - tab->input_count) {
        message(app, "Input queue full.");
        return;
    }
    for (uint32_t i = 0U; i < length; i++)
        tab->input[(tab->input_head + tab->input_count++) % INPUT_CAPACITY] = bytes[i];
    if (length != 0U && tab->emulator.view_offset != 0U) {
        (void)terminal_emulator_scroll_view(&tab->emulator, -(int32_t)LINES);
        app->dirty = 1U;
    }
}

static void pump(TerminalApp* app, uint32_t slot) {
    TerminalTab* tab = &app->tabs[slot];
    uint8_t bytes[PTY_TRANSFER_MAX];
    PtyRequest request;
    int result;
    if (tab->id == 0U || tab->ended) return;
    if (tab->input_count != 0U) {
        uint32_t count = tab->input_count;
        if (count > sizeof(bytes)) count = sizeof(bytes);
        for (uint32_t i = 0U; i < count; i++)
            bytes[i] = tab->input[(tab->input_head + i) % INPUT_CAPACITY];
        request = (PtyRequest){tab->id, (uint32_t)(uintptr_t)bytes, count, 0U, 0U};
        result = pty_call(PTY_OP_WRITE, &request);
        if (result > 0) {
            tab->input_head = (tab->input_head + (uint32_t)result) % INPUT_CAPACITY;
            tab->input_count -= (uint32_t)result;
        } else if (result < 0 && result != PTY_HANGUP) {
            message(app, "Terminal input failed.");
        }
    }
    request = (PtyRequest){tab->id, (uint32_t)(uintptr_t)bytes, sizeof(bytes), 0U, 0U};
    result = pty_call(PTY_OP_READ, &request);
    if (result > 0) {
        if (terminal_emulator_write(&tab->emulator, bytes, (uint32_t)result) != 0)
            message(app, "Terminal output failed.");
        if (slot == app->active) app->dirty = 1U;
    } else if (result == PTY_HANGUP) {
        static const uint8_t ended[] = "\r\n[process exited]\r\n";
        tab->ended = 1U;
        if (terminal_emulator_write(&tab->emulator, ended, sizeof(ended) - 1U) != 0)
            message(app, "Terminal output failed.");
        app->scene_dirty = app->dirty = 1U;
    } else if (result < 0) message(app, "Terminal read failed.");
}

__attribute__((section(".entry"), noreturn))
void _start(void) {
    TerminalApp* app = (TerminalApp*)(uintptr_t)PROCESS_HEAP_ADDRESS;
    uint32_t pages = (sizeof(*app) + 4095U) / 4096U;
    if (process_grow_heap(pages) != 0) {
        __asm__ volatile ("int $0x80" : : "a"(1U), "b"(1U) : "memory", "cc");
        for (;;) {}
    }
    gui_clear(app, sizeof(*app));
    app->active = TAB_MAX;
    app->blink = 1U;
    if (gui_call(GUI_SERVICE_WINDOW_RESIZABLE, 0, 1U) != 0 || resize_terminal(app) != 0) {
        __asm__ volatile ("int $0x80" : : "a"(1U), "b"(1U) : "memory", "cc");
        for (;;) {}
    }
    (void)new_tab(app);
    for (;;) {
        GuiEvent event;
        uint32_t now = (uint32_t)gui_call(GUI_SERVICE_CLOCK, 0, 0U);
        if (now - app->blink_time >= 500U) {
            app->blink_time = now;
            app->blink = !app->blink;
            app->dirty = 1U;
            if (resize_terminal(app) != 0) message(app, "Could not resize terminal.");
        }
        int can_poll = app->active >= TAB_MAX || app->tabs[app->active].ended
            || app->tabs[app->active].input_count <= INPUT_CAPACITY - 8U;
        if (can_poll && gui_call(GUI_SERVICE_POLL, &event, 0U) > 0) {
            if (event.type == GUI_EVENT_KEY) queue_key(app, &event);
            else if (event.type == GUI_EVENT_RESIZE) {
                if (resize_terminal(app) != 0) message(app, "Could not resize terminal.");
            }
            else if (event.type == GUI_EVENT_CLICK) {
                if (event.id == 1U) (void)new_tab(app);
                else if (event.id == 3U) {
                    char id[GUI_APP_ID_MAX] = "terminal";
                    if (gui_call(GUI_SERVICE_TASK_OPEN, id, 0U) != 0)
                        message(app, "Could not open another window.");
                } else if ((event.id == 4U || event.id == 5U) && app->active < TAB_MAX) {
                    (void)terminal_emulator_scroll_view(&app->tabs[app->active].emulator,
                        event.id == 4U ? 10 : -10);
                    app->dirty = 1U;
                } else if (event.id >= 100U && event.id < 100U + TAB_MAX
                    && app->tabs[event.id - 100U].id != 0U) {
                    app->active = event.id - 100U;
                    app->dirty = app->scene_dirty = 1U;
                } else if (event.id >= 200U && event.id < 200U + TAB_MAX) {
                    close_tab(app, event.id - 200U);
                }
            }
        }
        for (uint32_t i = 0U; i < TAB_MAX; i++) pump(app, i);
        if (app->scene_dirty) scene(app);
        if (app->dirty) render(app);
        gui_yield();
    }
}
