#include "apps/terminal_emulator.h"

#define DEFAULT_FOREGROUND 0xC0C0C0U
#define DEFAULT_BACKGROUND 0x000000U
#define REPLACEMENT_CHARACTER 0xFFFDU

enum { PARSER_TEXT, PARSER_ESCAPE, PARSER_CSI, PARSER_OSC, PARSER_OSC_ESCAPE };

static const uint32_t palette[16] = {
    0x000000U, 0x800000U, 0x008000U, 0x808000U,
    0x000080U, 0x800080U, 0x008080U, 0xC0C0C0U,
    0x808080U, 0xFF0000U, 0x00FF00U, 0xFFFF00U,
    0x0000FFU, 0xFF00FFU, 0x00FFFFU, 0xFFFFFFU
};

static TerminalCell blank(const TerminalEmulator* terminal) {
    return (TerminalCell){' ', terminal->foreground, terminal->background, terminal->attributes};
}

static TerminalCell* line(TerminalEmulator* terminal, uint32_t row) {
    return terminal->cells + ((terminal->top + row) % terminal->line_capacity) * terminal->max_columns;
}

static void clear_range(TerminalEmulator* terminal, uint32_t row, uint32_t first, uint32_t end) {
    TerminalCell* cells = line(terminal, row);
    for (uint32_t x = first; x < end; x++) cells[x] = blank(terminal);
}

int terminal_emulator_init(TerminalEmulator* terminal, TerminalCell* cells,
    uint32_t cell_capacity, uint32_t max_columns, uint32_t line_capacity,
    uint32_t columns, uint32_t rows) {
    if (terminal == 0 || cells == 0 || max_columns == 0U || max_columns > 512U
        || line_capacity == 0U || line_capacity > 4096U || columns == 0U
        || columns > max_columns || rows == 0U || rows > line_capacity
        || line_capacity > cell_capacity / max_columns) return -1;
    *terminal = (TerminalEmulator){0};
    terminal->cells = cells;
    terminal->max_columns = max_columns;
    terminal->line_capacity = line_capacity;
    terminal->columns = columns;
    terminal->rows = rows;
    terminal->foreground = DEFAULT_FOREGROUND;
    terminal->background = DEFAULT_BACKGROUND;
    terminal->cursor_visible = 1U;
    for (uint32_t i = 0U; i < max_columns * line_capacity; i++) cells[i] = blank(terminal);
    return 0;
}

int terminal_emulator_resize(TerminalEmulator* terminal, uint32_t columns, uint32_t rows) {
    uint32_t old_rows, shift = 0U;
    if (terminal == 0 || terminal->cells == 0 || columns == 0U || columns > terminal->max_columns
        || rows == 0U || rows > terminal->line_capacity) return -1;
    old_rows = terminal->rows;
    if (rows < old_rows && terminal->cursor_y >= rows) {
        shift = terminal->cursor_y - rows + 1U;
        terminal->top = (terminal->top + shift) % terminal->line_capacity;
        terminal->cursor_y -= shift;
        terminal->saved_y = terminal->saved_y >= shift ? terminal->saved_y - shift : 0U;
        if (terminal->history + shift < terminal->line_capacity - rows)
            terminal->history += shift;
        else terminal->history = terminal->line_capacity - rows;
        if (terminal->view_offset != 0U) {
            if (shift < terminal->history - terminal->view_offset) terminal->view_offset += shift;
            else terminal->view_offset = terminal->history;
        }
    }
    if (columns < terminal->columns) {
        for (uint32_t y = 0U; y < terminal->line_capacity; y++)
            for (uint32_t x = columns; x < terminal->max_columns; x++)
                terminal->cells[y * terminal->max_columns + x] = blank(terminal);
    }
    terminal->columns = columns;
    terminal->rows = rows;
    if (terminal->history > terminal->line_capacity - rows)
        terminal->history = terminal->line_capacity - rows;
    if (terminal->view_offset > terminal->history) terminal->view_offset = terminal->history;
    for (uint32_t y = old_rows; y < rows; y++) clear_range(terminal, y, 0U, terminal->max_columns);
    if (terminal->cursor_x >= columns) terminal->cursor_x = columns - 1U;
    if (terminal->cursor_y >= rows) terminal->cursor_y = rows - 1U;
    if (terminal->saved_x >= columns) terminal->saved_x = columns - 1U;
    if (terminal->saved_y >= rows) terminal->saved_y = rows - 1U;
    terminal->wrap_pending = 0U;
    return 0;
}

static void scroll_up(TerminalEmulator* terminal) {
    terminal->top = (terminal->top + 1U) % terminal->line_capacity;
    if (terminal->history < terminal->line_capacity - terminal->rows) terminal->history++;
    if (terminal->view_offset != 0U && terminal->view_offset < terminal->history)
        terminal->view_offset++;
    clear_range(terminal, terminal->rows - 1U, 0U, terminal->max_columns);
}

static void line_feed(TerminalEmulator* terminal) {
    terminal->wrap_pending = 0U;
    if (terminal->cursor_y + 1U < terminal->rows) terminal->cursor_y++;
    else scroll_up(terminal);
}

static void put_character(TerminalEmulator* terminal, uint32_t codepoint) {
    TerminalCell* cell;
    if (terminal->wrap_pending) {
        terminal->cursor_x = 0U;
        line_feed(terminal);
    }
    cell = &line(terminal, terminal->cursor_y)[terminal->cursor_x];
    *cell = (TerminalCell){codepoint, terminal->foreground, terminal->background, terminal->attributes};
    if (terminal->cursor_x + 1U == terminal->columns) terminal->wrap_pending = 1U;
    else terminal->cursor_x++;
}

static uint32_t parameter(const TerminalEmulator* terminal, uint32_t index, uint32_t fallback) {
    return index >= terminal->parameter_count || terminal->parameters[index] <= 0
        ? fallback : (uint32_t)terminal->parameters[index];
}

static uint32_t color_256(uint32_t index) {
    if (index < 16U) return palette[index];
    if (index < 232U) {
        uint32_t n = index - 16U, r = n / 36U, g = (n / 6U) % 6U, b = n % 6U;
        r = r ? 55U + 40U * r : 0U;
        g = g ? 55U + 40U * g : 0U;
        b = b ? 55U + 40U * b : 0U;
        return (r << 16) | (g << 8) | b;
    }
    uint32_t gray = 8U + (index - 232U) * 10U;
    return (gray << 16) | (gray << 8) | gray;
}

static void set_graphics(TerminalEmulator* terminal) {
    for (uint32_t i = 0U; i < terminal->parameter_count; i++) {
        int32_t p = terminal->parameters[i];
        if (p < 0) p = 0;
        if (p == 0) {
            terminal->attributes = 0U;
            terminal->foreground = DEFAULT_FOREGROUND;
            terminal->background = DEFAULT_BACKGROUND;
        } else if (p == 1) terminal->attributes |= TERMINAL_BOLD;
        else if (p == 4) terminal->attributes |= TERMINAL_UNDERLINE;
        else if (p == 7) terminal->attributes |= TERMINAL_INVERSE;
        else if (p == 22) terminal->attributes &= (uint8_t)~TERMINAL_BOLD;
        else if (p == 24) terminal->attributes &= (uint8_t)~TERMINAL_UNDERLINE;
        else if (p == 27) terminal->attributes &= (uint8_t)~TERMINAL_INVERSE;
        else if (p >= 30 && p <= 37) terminal->foreground = palette[p - 30];
        else if (p >= 40 && p <= 47) terminal->background = palette[p - 40];
        else if (p >= 90 && p <= 97) terminal->foreground = palette[p - 90 + 8];
        else if (p >= 100 && p <= 107) terminal->background = palette[p - 100 + 8];
        else if (p == 39) terminal->foreground = DEFAULT_FOREGROUND;
        else if (p == 49) terminal->background = DEFAULT_BACKGROUND;
        else if (p == 38 || p == 48) {
            uint32_t color = 0U;
            int valid = 0;
            if (i + 2U < terminal->parameter_count && terminal->parameters[i + 1U] == 5) {
                int32_t index = terminal->parameters[i + 2U];
                if (index >= 0 && index <= 255) { color = color_256((uint32_t)index); valid = 1; }
                i += 2U;
            } else if (i + 4U < terminal->parameter_count && terminal->parameters[i + 1U] == 2) {
                int32_t r = terminal->parameters[i + 2U], g = terminal->parameters[i + 3U];
                int32_t b = terminal->parameters[i + 4U];
                if (r >= 0 && r <= 255 && g >= 0 && g <= 255 && b >= 0 && b <= 255) {
                    color = ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
                    valid = 1;
                }
                i += 4U;
            } else break;
            if (valid) {
                if (p == 38) terminal->foreground = color; else terminal->background = color;
            }
        }
    }
}

static void erase_display(TerminalEmulator* terminal, uint32_t mode) {
    if (mode == 3U) {
        terminal->history = terminal->view_offset = 0U;
    } else if (mode == 2U) {
        for (uint32_t y = 0U; y < terminal->rows; y++) clear_range(terminal, y, 0U, terminal->columns);
    } else if (mode == 0U) {
        clear_range(terminal, terminal->cursor_y, terminal->cursor_x, terminal->columns);
        for (uint32_t y = terminal->cursor_y + 1U; y < terminal->rows; y++)
            clear_range(terminal, y, 0U, terminal->columns);
    } else if (mode == 1U) {
        for (uint32_t y = 0U; y < terminal->cursor_y; y++) clear_range(terminal, y, 0U, terminal->columns);
        clear_range(terminal, terminal->cursor_y, 0U, terminal->cursor_x + 1U);
    }
}

static void execute_csi(TerminalEmulator* terminal, uint8_t command) {
    uint32_t n = parameter(terminal, 0U, 1U);
    uint32_t mode = terminal->parameters[0] < 0 ? 0U : (uint32_t)terminal->parameters[0];
    if (terminal->sequence_invalid) return;
    if (terminal->private_sequence) {
        if (mode == 25U && (command == 'h' || command == 'l'))
            terminal->cursor_visible = command == 'h';
        return;
    }
    switch (command) {
        case 'A': terminal->cursor_y = n > terminal->cursor_y ? 0U : terminal->cursor_y - n; break;
        case 'B': terminal->cursor_y = n >= terminal->rows - terminal->cursor_y
            ? terminal->rows - 1U : terminal->cursor_y + n; break;
        case 'C': terminal->cursor_x = n >= terminal->columns - terminal->cursor_x
            ? terminal->columns - 1U : terminal->cursor_x + n; break;
        case 'D': terminal->cursor_x = n > terminal->cursor_x ? 0U : terminal->cursor_x - n; break;
        case 'E': terminal->cursor_y = n >= terminal->rows - terminal->cursor_y
            ? terminal->rows - 1U : terminal->cursor_y + n; terminal->cursor_x = 0U; break;
        case 'F': terminal->cursor_y = n > terminal->cursor_y ? 0U : terminal->cursor_y - n;
            terminal->cursor_x = 0U; break;
        case 'G': terminal->cursor_x = n > terminal->columns ? terminal->columns - 1U : n - 1U; break;
        case 'd': terminal->cursor_y = n > terminal->rows ? terminal->rows - 1U : n - 1U; break;
        case 'H':
        case 'f': {
            uint32_t column = parameter(terminal, 1U, 1U);
            terminal->cursor_y = n > terminal->rows ? terminal->rows - 1U : n - 1U;
            terminal->cursor_x = column > terminal->columns ? terminal->columns - 1U : column - 1U;
            break;
        }
        case 'J': erase_display(terminal, mode); break;
        case 'K':
            if (mode == 0U) clear_range(terminal, terminal->cursor_y, terminal->cursor_x, terminal->columns);
            else if (mode == 1U) clear_range(terminal, terminal->cursor_y, 0U, terminal->cursor_x + 1U);
            else if (mode == 2U) clear_range(terminal, terminal->cursor_y, 0U, terminal->columns);
            break;
        case '@':
        case 'P': {
            TerminalCell* cells = line(terminal, terminal->cursor_y);
            uint32_t count = terminal->columns - terminal->cursor_x;
            if (n < count) count = n;
            if (command == '@') {
                for (uint32_t x = terminal->columns; x > terminal->cursor_x + count; x--)
                    cells[x - 1U] = cells[x - 1U - count];
                clear_range(terminal, terminal->cursor_y, terminal->cursor_x, terminal->cursor_x + count);
            } else {
                for (uint32_t x = terminal->cursor_x; x < terminal->columns - count; x++)
                    cells[x] = cells[x + count];
                clear_range(terminal, terminal->cursor_y, terminal->columns - count, terminal->columns);
            }
            break;
        }
        case 'X': {
            uint32_t count = terminal->columns - terminal->cursor_x;
            if (n < count) count = n;
            clear_range(terminal, terminal->cursor_y, terminal->cursor_x, terminal->cursor_x + count);
            break;
        }
        case 'm': set_graphics(terminal); break;
        case 's': terminal->saved_x = terminal->cursor_x; terminal->saved_y = terminal->cursor_y; break;
        case 'u': terminal->cursor_x = terminal->saved_x; terminal->cursor_y = terminal->saved_y; break;
        default: break;
    }
    if (command != 'm') terminal->wrap_pending = 0U;
}

static void text_byte(TerminalEmulator* terminal, uint8_t byte) {
    if (terminal->utf_remaining != 0U) {
        if ((byte & 0xC0U) == 0x80U) {
            terminal->utf_value = (terminal->utf_value << 6) | (byte & 0x3FU);
            if (--terminal->utf_remaining == 0U) {
                uint32_t value = terminal->utf_value;
                if (value < terminal->utf_min || value > 0x10FFFFU
                    || (value >= 0xD800U && value <= 0xDFFFU)) value = REPLACEMENT_CHARACTER;
                put_character(terminal, value);
            }
            return;
        }
        terminal->utf_remaining = 0U;
        put_character(terminal, REPLACEMENT_CHARACTER);
    }
    if (byte == 0x1BU) terminal->parser_state = PARSER_ESCAPE;
    else if (byte == '\r') { terminal->cursor_x = 0U; terminal->wrap_pending = 0U; }
    else if (byte == '\n' || byte == '\v' || byte == '\f') line_feed(terminal);
    else if (byte == '\b') {
        terminal->wrap_pending = 0U;
        if (terminal->cursor_x != 0U) terminal->cursor_x--;
    } else if (byte == '\t') {
        uint32_t target = (terminal->cursor_x + 8U) & ~7U;
        terminal->cursor_x = target < terminal->columns ? target : terminal->columns - 1U;
        terminal->wrap_pending = 0U;
    } else if (byte >= 32U && byte < 127U) put_character(terminal, byte);
    else if (byte >= 0xC2U && byte <= 0xDFU) {
        terminal->utf_value = byte & 0x1FU; terminal->utf_min = 0x80U; terminal->utf_remaining = 1U;
    } else if (byte >= 0xE0U && byte <= 0xEFU) {
        terminal->utf_value = byte & 0x0FU; terminal->utf_min = 0x800U; terminal->utf_remaining = 2U;
    } else if (byte >= 0xF0U && byte <= 0xF4U) {
        terminal->utf_value = byte & 0x07U; terminal->utf_min = 0x10000U; terminal->utf_remaining = 3U;
    } else if (byte >= 0x80U) put_character(terminal, REPLACEMENT_CHARACTER);
}

int terminal_emulator_write(TerminalEmulator* terminal, const uint8_t* bytes, uint32_t length) {
    if (terminal == 0 || terminal->cells == 0 || (bytes == 0 && length != 0U)) return -1;
    for (uint32_t i = 0U; i < length; i++) {
        uint8_t byte = bytes[i];
        if (terminal->parser_state == PARSER_TEXT) text_byte(terminal, byte);
        else if (terminal->parser_state == PARSER_ESCAPE) {
            terminal->parser_state = PARSER_TEXT;
            if (byte == '[') {
                terminal->parser_state = PARSER_CSI;
                terminal->parameter_count = 1U;
                terminal->parameters[0] = -1;
                terminal->private_sequence = terminal->sequence_invalid = 0U;
            } else if (byte == ']') terminal->parser_state = PARSER_OSC;
            else if (byte == '7') { terminal->saved_x = terminal->cursor_x; terminal->saved_y = terminal->cursor_y; }
            else if (byte == '8') { terminal->cursor_x = terminal->saved_x; terminal->cursor_y = terminal->saved_y;
                terminal->wrap_pending = 0U; }
            else if (byte == 'D') line_feed(terminal);
        } else if (terminal->parser_state == PARSER_CSI) {
            if (byte >= '0' && byte <= '9') {
                int32_t* p = &terminal->parameters[terminal->parameter_count - 1U];
                if (*p < 0) *p = 0;
                if (*p > 9999) terminal->sequence_invalid = 1U;
                else *p = *p * 10 + (byte - '0');
            } else if (byte == ';') {
                if (terminal->parameter_count >= 16U) terminal->sequence_invalid = 1U;
                else terminal->parameters[terminal->parameter_count++] = -1;
            } else if (byte == '?' && terminal->parameter_count == 1U
                && terminal->parameters[0] < 0) terminal->private_sequence = 1U;
            else if (byte >= 0x40U && byte <= 0x7EU) {
                execute_csi(terminal, byte);
                terminal->parser_state = PARSER_TEXT;
            } else if (byte == 0x1BU) terminal->parser_state = PARSER_ESCAPE;
            else terminal->sequence_invalid = 1U;
        } else if (terminal->parser_state == PARSER_OSC) {
            if (byte == 7U) terminal->parser_state = PARSER_TEXT;
            else if (byte == 0x1BU) terminal->parser_state = PARSER_OSC_ESCAPE;
        } else if (terminal->parser_state == PARSER_OSC_ESCAPE) {
            terminal->parser_state = byte == '\\' ? PARSER_TEXT : PARSER_OSC;
        }
    }
    return 0;
}

int terminal_emulator_scroll_view(TerminalEmulator* terminal, int32_t lines) {
    if (terminal == 0 || terminal->cells == 0) return -1;
    if (lines > 0) {
        uint32_t count = (uint32_t)lines;
        terminal->view_offset = count > terminal->history - terminal->view_offset
            ? terminal->history : terminal->view_offset + count;
    } else if (lines < 0) {
        uint32_t count = (uint32_t)(-(lines + 1)) + 1U;
        terminal->view_offset = count > terminal->view_offset ? 0U : terminal->view_offset - count;
    }
    return 0;
}

const TerminalCell* terminal_emulator_cell(const TerminalEmulator* terminal, uint32_t x, uint32_t y) {
    uint32_t row;
    if (terminal == 0 || terminal->cells == 0 || x >= terminal->columns || y >= terminal->rows) return 0;
    row = (terminal->top + terminal->line_capacity - terminal->view_offset + y) % terminal->line_capacity;
    return &terminal->cells[row * terminal->max_columns + x];
}
