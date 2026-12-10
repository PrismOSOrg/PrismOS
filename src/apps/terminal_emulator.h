#ifndef PRISMOS_APPS_TERMINAL_EMULATOR_H
#define PRISMOS_APPS_TERMINAL_EMULATOR_H

#include <stdint.h>

#define TERMINAL_BOLD 0x01U
#define TERMINAL_UNDERLINE 0x02U
#define TERMINAL_INVERSE 0x04U

typedef struct {
    uint32_t codepoint, foreground, background;
    uint8_t attributes;
} TerminalCell;

typedef struct {
    TerminalCell* cells;
    uint32_t max_columns, line_capacity, columns, rows;
    uint32_t top, history, view_offset;
    uint32_t cursor_x, cursor_y, saved_x, saved_y;
    uint32_t foreground, background;
    uint32_t utf_value, utf_min;
    int32_t parameters[16];
    uint8_t attributes, cursor_visible, wrap_pending;
    uint8_t parser_state, parameter_count, private_sequence, sequence_invalid;
    uint8_t utf_remaining;
} TerminalEmulator;

int terminal_emulator_init(TerminalEmulator* terminal, TerminalCell* cells,
    uint32_t cell_capacity, uint32_t max_columns, uint32_t line_capacity,
    uint32_t columns, uint32_t rows);
int terminal_emulator_resize(TerminalEmulator* terminal, uint32_t columns, uint32_t rows);
int terminal_emulator_write(TerminalEmulator* terminal, const uint8_t* bytes, uint32_t length);
int terminal_emulator_scroll_view(TerminalEmulator* terminal, int32_t lines);
const TerminalCell* terminal_emulator_cell(const TerminalEmulator* terminal, uint32_t x, uint32_t y);

#endif
