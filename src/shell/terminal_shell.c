#include "apps/gui_user/sdk.h"
#include "platform/filesystem_client.h"
#include "platform/pty_client.h"
#include "platform/terminal_session_client.h"

#define LINE_MAX 96U
#define HISTORY_MAX 16U

typedef struct {
    uint32_t id, length, cursor, history_count, history_index, view;
    char cwd[FILESYSTEM_PATH_MAX], line[LINE_MAX + 1U], draft[LINE_MAX + 1U];
    char history[HISTORY_MAX][LINE_MAX + 1U];
    uint8_t escape, input_overflow;
} Shell;

static int equal(const char* a, const char* b) {
    while (*a != '\0' && *a == *b) { a++; b++; }
    return *a == *b;
}

static uint32_t length(const char* text) {
    uint32_t n = 0U;
    while (text[n] != '\0') n++;
    return n;
}

static int write_bytes(Shell* shell, const uint8_t* bytes, uint32_t size) {
    uint32_t offset = 0U;
    while (offset < size) {
        PtyRequest request = {shell->id, (uint32_t)(uintptr_t)(bytes + offset),
            size - offset, 0U, 0U};
        int written = pty_call(PTY_OP_WRITE, &request);
        if (written < 0) return -1;
        offset += (uint32_t)written;
        if (written == 0) gui_yield();
    }
    return 0;
}

static int write_text(Shell* shell, const char* text) {
    return write_bytes(shell, (const uint8_t*)text, length(text));
}

static int write_content(Shell* shell, const uint8_t* input, uint32_t size) {
    uint8_t output[PTY_TRANSFER_MAX];
    uint32_t used = 0U;
    for (uint32_t i = 0U; i < size; i++) {
        if (input[i] == '\n') {
            if (used == sizeof(output) && write_bytes(shell, output, used) != 0) return -1;
            if (used == sizeof(output)) used = 0U;
            output[used++] = '\r';
        }
        if (used == sizeof(output) && write_bytes(shell, output, used) != 0) return -1;
        if (used == sizeof(output)) used = 0U;
        output[used++] = input[i];
    }
    return write_bytes(shell, output, used);
}

static void prepare(FilesystemRequest* request, const Shell* shell, const char* path) {
    gui_clear(request, sizeof(*request));
    gui_copy(request->cwd, shell->cwd, sizeof(request->cwd));
    gui_copy(request->path, path, sizeof(request->path));
}

static int redraw(Shell* shell) {
    PtySize size;
    PtyRequest request = {shell->id, (uint32_t)(uintptr_t)&size, sizeof(size), 0U, 0U};
    char number[11];
    uint32_t cwd_length = length(shell->cwd), visible_cwd, available, count, position;
    if (pty_call(PTY_OP_GET_SIZE, &request) != 0 || size.columns < 8U) return -1;
    visible_cwd = cwd_length < size.columns / 2U ? cwd_length : size.columns / 2U;
    available = size.columns - visible_cwd - 3U;
    if (shell->cursor < shell->view) shell->view = shell->cursor;
    if (shell->cursor >= shell->view + available) shell->view = shell->cursor - available + 1U;
    count = shell->length - shell->view;
    if (count > available) count = available;
    if (write_text(shell, "\r\x1b[2K") != 0
        || write_bytes(shell, (const uint8_t*)(shell->cwd + cwd_length - visible_cwd), visible_cwd) != 0
        || write_text(shell, "> ") != 0
        || write_bytes(shell, (const uint8_t*)(shell->line + shell->view), count) != 0
        || write_text(shell, "\r\x1b[") != 0) return -1;
    position = visible_cwd + 2U + shell->cursor - shell->view;
    gui_number(number, position);
    return write_text(shell, number) != 0 || write_text(shell, "C") != 0 ? -1 : 0;
}

static void set_line(Shell* shell, const char* text) {
    gui_copy(shell->line, text, sizeof(shell->line));
    shell->length = length(shell->line);
    shell->cursor = shell->length;
    shell->view = 0U;
    shell->input_overflow = 0U;
}

static void remember(Shell* shell) {
    if (shell->length == 0U) return;
    if (shell->history_count != 0U && equal(shell->history[shell->history_count - 1U], shell->line)) return;
    if (shell->history_count == HISTORY_MAX) {
        for (uint32_t i = 1U; i < HISTORY_MAX; i++)
            gui_copy(shell->history[i - 1U], shell->history[i], sizeof(shell->history[0]));
        shell->history_count--;
    }
    gui_copy(shell->history[shell->history_count++], shell->line, sizeof(shell->history[0]));
}

static char* skip_spaces(char* text) {
    while (*text == ' ') text++;
    return text;
}

static char* next_token(char** input) {
    char* result = skip_spaces(*input);
    char* end = result;
    while (*end != '\0' && *end != ' ') end++;
    if (*end != '\0') *end++ = '\0';
    *input = skip_spaces(end);
    return result;
}

static int parse_number(const char* text, uint32_t* value) {
    uint32_t number = 0U;
    if (*text == '\0') return -1;
    while (*text != '\0') {
        uint32_t digit;
        if (*text < '0' || *text > '9') return -1;
        digit = (uint32_t)(*text++ - '0');
        if (number > (0xFFFFFFFFU - digit) / 10U) return -1;
        number = number * 10U + digit;
    }
    *value = number;
    return 0;
}

static int write_number(Shell* shell, uint32_t number) {
    char text[11];
    gui_number(text, number);
    return write_text(shell, text);
}

static int run_command(Shell* shell) {
    FilesystemRequest request;
    char* arguments = shell->line;
    char* command = next_token(&arguments);
    char* path;
    int operation = 0;
    if (*command == '\0') return 0;
    if (equal(command, "exit")) return 1;
    if (equal(command, "echo")) return write_text(shell, arguments) != 0
        || write_text(shell, "\r\n") != 0 ? -1 : 0;
    if (equal(command, "clear")) return write_text(shell, "\x1b[2J\x1b[H");
    if (equal(command, "pwd")) return write_text(shell, shell->cwd) != 0
        || write_text(shell, "\r\n") != 0 ? -1 : 0;
    if (equal(command, "about")) return write_text(shell, "PrismOS terminal shell\r\n");
    if (equal(command, "help")) return write_text(shell,
        "Commands: about append cat cd clear delete drive echo exit help ls mkdir partitions pwd rm rmdir touch write\r\n");
    if (equal(command, "drive")) {
        path = next_token(&arguments);
        prepare(&request, shell, "");
        if (*path == '\0') {
            if (filesystem_call(FILESYSTEM_VOLUME_INFO, &request) != 0)
                return write_text(shell, "Cannot read volume information.\r\n");
            if (write_text(shell, "Drive ") != 0 || write_number(shell, request.directory) != 0
                || write_text(shell, " of ") != 0 || write_number(shell, request.total) != 0
                || write_text(shell, ": ") != 0 || write_text(shell, (const char*)request.data) != 0
                || write_text(shell, "\r\n") != 0) return -1;
            return 0;
        }
        if (parse_number(path, &request.offset) != 0 || *arguments != '\0')
            return write_text(shell, "Usage: drive [index]\r\n");
        if (filesystem_call(FILESYSTEM_SELECT_DRIVE, &request) != 0)
            return write_text(shell, "Cannot mount drive.\r\n");
        gui_copy(shell->cwd, "/", sizeof(shell->cwd));
        return 0;
    }
    if (equal(command, "partitions")) {
        path = next_token(&arguments);
        prepare(&request, shell, "");
        if (*path == '\0' || equal(path, "list")) {
            if (*arguments != '\0') return write_text(shell, "Usage: partitions [list|mount <slot>]\r\n");
            if (filesystem_call(FILESYSTEM_LIST_PARTITIONS, &request) != 0)
                return write_text(shell, "Cannot list partitions.\r\n");
            for (uint32_t i = 0U; i < request.count; i++) {
                FilesystemPartition* partition = &request.partitions[i];
                if (write_text(shell, partition->selected ? "* " : "  ") != 0
                    || write_number(shell, partition->slot) != 0
                    || write_text(shell, partition->valid ? ": " : ": invalid ") != 0
                    || write_number(shell, partition->sectors) != 0
                    || write_text(shell, " sectors\r\n") != 0) return -1;
            }
            return 0;
        }
        if (!equal(path, "mount")) return write_text(shell, "Usage: partitions [list|mount <slot>]\r\n");
        path = next_token(&arguments);
        if (parse_number(path, &request.offset) != 0 || *arguments != '\0')
            return write_text(shell, "Usage: partitions mount <slot>\r\n");
        if (filesystem_call(FILESYSTEM_SELECT_PARTITION, &request) != 0)
            return write_text(shell, "Cannot mount partition.\r\n");
        gui_copy(shell->cwd, "/", sizeof(shell->cwd));
        return 0;
    }
    if (equal(command, "cd")) {
        path = next_token(&arguments);
        if (*path == '\0') path = "/";
        prepare(&request, shell, path);
        if (filesystem_call(FILESYSTEM_STAT, &request) != 0 || !request.directory)
            return write_text(shell, "Cannot open directory.\r\n");
        gui_copy(shell->cwd, request.path, sizeof(shell->cwd));
        return 0;
    }
    if (equal(command, "ls")) {
        path = next_token(&arguments);
        prepare(&request, shell, path);
        do {
            if (filesystem_call(FILESYSTEM_LIST, &request) != 0)
                return write_text(shell, "Cannot list directory.\r\n");
            for (uint32_t i = 0U; i < request.count; i++) {
                if (write_text(shell, request.entries[i].directory ? "[D] " : "[F] ") != 0
                    || write_text(shell, request.entries[i].name) != 0
                    || write_text(shell, "\r\n") != 0) return -1;
            }
            request.offset += request.count;
            if (request.count == 0U) break;
        } while (request.offset < request.total);
        return 0;
    }
    if (equal(command, "cat")) {
        path = next_token(&arguments);
        if (*path == '\0') return write_text(shell, "Usage: cat <path>\r\n");
        prepare(&request, shell, path);
        do {
            if (filesystem_call(FILESYSTEM_READ, &request) != 0)
                return write_text(shell, "Cannot read file.\r\n");
            if (write_content(shell, request.data, request.size) != 0) return -1;
            request.offset += request.size;
            if (request.size == 0U) break;
        } while (request.offset < request.total);
        return write_text(shell, "\r\n");
    }
    if (equal(command, "touch")) operation = FILESYSTEM_TOUCH;
    else if (equal(command, "mkdir")) operation = FILESYSTEM_MKDIR;
    else if (equal(command, "rm")) operation = FILESYSTEM_REMOVE;
    else if (equal(command, "rmdir")) operation = FILESYSTEM_RMDIR;
    else if (equal(command, "write")) operation = FILESYSTEM_WRITE;
    else if (equal(command, "append")) operation = FILESYSTEM_APPEND;
    else if (equal(command, "delete")) operation = FILESYSTEM_STAT;
    else return write_text(shell, "Unknown command. Type help.\r\n");
    path = next_token(&arguments);
    if (*path == '\0') return write_text(shell, "A path is required.\r\n");
    prepare(&request, shell, path);
    if (equal(command, "delete")) {
        if (filesystem_call(FILESYSTEM_STAT, &request) != 0)
            return write_text(shell, "Cannot find path.\r\n");
        operation = request.directory ? FILESYSTEM_RMDIR : FILESYSTEM_REMOVE;
    }
    if (operation == FILESYSTEM_WRITE || operation == FILESYSTEM_APPEND) {
        request.size = length(arguments);
        for (uint32_t i = 0U; i < request.size; i++) request.data[i] = (uint8_t)arguments[i];
    }
    return filesystem_call((uint32_t)operation, &request) == 0
        ? 0 : write_text(shell, "Filesystem operation failed.\r\n");
}

static int handle_input(Shell* shell, uint8_t byte) {
    if (shell->escape != 0U) {
        if (shell->escape == 1U) shell->escape = byte == '[' ? 2U : 0U;
        else if (shell->escape == 2U) {
            shell->escape = 0U;
            if (byte == 'A' && shell->history_count != 0U) {
                if (shell->history_index == shell->history_count)
                    gui_copy(shell->draft, shell->line, sizeof(shell->draft));
                if (shell->history_index > 0U) shell->history_index--;
                set_line(shell, shell->history[shell->history_index]);
            } else if (byte == 'B' && shell->history_index < shell->history_count) {
                shell->history_index++;
                set_line(shell, shell->history_index == shell->history_count
                    ? shell->draft : shell->history[shell->history_index]);
            } else if (byte == 'C' && shell->cursor < shell->length) shell->cursor++;
            else if (byte == 'D' && shell->cursor > 0U) shell->cursor--;
            else if (byte == 'H') shell->cursor = 0U;
            else if (byte == 'F') shell->cursor = shell->length;
            else if (byte == '3') { shell->escape = 3U; return 0; }
        } else {
            shell->escape = 0U;
            if (byte == '~' && shell->cursor < shell->length) {
                for (uint32_t i = shell->cursor; i < shell->length; i++) shell->line[i] = shell->line[i + 1U];
                shell->length--;
            }
        }
        return redraw(shell);
    }
    if (byte == 27U) { shell->escape = 1U; return 0; }
    if (byte == '\r' || byte == '\n') {
        remember(shell);
        if (write_text(shell, "\r\n") != 0) return -1;
        int result = run_command(shell);
        if (result != 0) return result;
        set_line(shell, "");
        shell->history_index = shell->history_count;
        shell->draft[0] = '\0';
        return redraw(shell);
    }
    if (byte == 3U) {
        set_line(shell, "");
        shell->history_index = shell->history_count;
        if (write_text(shell, "^C\r\n") != 0) return -1;
    } else if (byte == 4U && shell->length == 0U) return 1;
    else if (byte == 1U) shell->cursor = 0U;
    else if (byte == 5U) shell->cursor = shell->length;
    else if ((byte == 127U || byte == 8U) && shell->cursor > 0U) {
        for (uint32_t i = shell->cursor - 1U; i < shell->length; i++) shell->line[i] = shell->line[i + 1U];
        shell->cursor--;
        shell->length--;
    } else if (byte >= 32U && byte < 127U && shell->length < LINE_MAX) {
        for (uint32_t i = shell->length + 1U; i > shell->cursor; i--) shell->line[i] = shell->line[i - 1U];
        shell->line[shell->cursor++] = (char)byte;
        shell->length++;
    } else if (byte >= 32U && byte < 127U && !shell->input_overflow) {
        shell->input_overflow = 1U;
        if (write_text(shell, "\r\nInput limit reached (96 bytes).\r\n") != 0) return -1;
    } else return 0;
    return redraw(shell);
}

__attribute__((section(".entry"), noreturn))
void _start(void) {
    Shell shell;
    TerminalSessionRequest self;
    uint8_t byte;
    int status = 0;
    gui_clear(&shell, sizeof(shell));
    gui_clear(&self, sizeof(self));
    if (terminal_session_call(TERMINAL_SESSION_SELF, &self) != 0) status = 1;
    else {
        shell.id = self.id;
        gui_copy(shell.cwd, "/", sizeof(shell.cwd));
        if (write_text(&shell, "PrismOS terminal shell\r\n") != 0 || redraw(&shell) != 0) status = 1;
        else for (;;) {
            PtyRequest request = {shell.id, (uint32_t)(uintptr_t)&byte, 1U, 0U, 0U};
            int result = pty_call(PTY_OP_READ, &request);
            if (result < 0) { if (result != PTY_HANGUP) status = 1; break; }
            if (result == 0) { gui_yield(); continue; }
            result = handle_input(&shell, byte);
            if (result != 0) { if (result < 0) status = 1; break; }
        }
    }
    __asm__ volatile ("int $0x80" : : "a"(1U), "b"(status) : "memory", "cc");
    for (;;) {}
}
