#include <assert.h>
#include <stdint.h>
#include <string.h>

#include "apps/terminal_emulator.h"

static void write_text(TerminalEmulator* terminal, const char* text) {
    assert(terminal_emulator_write(terminal, (const uint8_t*)text, (uint32_t)strlen(text)) == 0);
}

int main(void) {
    TerminalCell cells[8U * 6U];
    TerminalEmulator terminal;
    const TerminalCell* cell;
    assert(terminal_emulator_init(&terminal, cells, 47U, 8U, 6U, 5U, 2U) == -1);
    assert(terminal_emulator_init(&terminal, cells, 48U, 8U, 6U, 5U, 2U) == 0);
    write_text(&terminal, "abcdeX");
    assert(terminal_emulator_cell(&terminal, 4U, 0U)->codepoint == 'e');
    assert(terminal_emulator_cell(&terminal, 0U, 1U)->codepoint == 'X');
    write_text(&terminal, "\r\nY");
    assert(terminal.history == 1U);
    assert(terminal_emulator_cell(&terminal, 0U, 0U)->codepoint == 'X');
    assert(terminal_emulator_scroll_view(&terminal, 1) == 0);
    assert(terminal_emulator_cell(&terminal, 0U, 0U)->codepoint == 'a');
    write_text(&terminal, "\r\nZ");
    assert(terminal_emulator_cell(&terminal, 0U, 0U)->codepoint == 'a');
    assert(terminal_emulator_scroll_view(&terminal, -100) == 0);
    assert(terminal_emulator_cell(&terminal, 0U, 1U)->codepoint == 'Z');
    write_text(&terminal, "\x1b[3J");
    assert(terminal.history == 0U && terminal_emulator_cell(&terminal, 0U, 1U)->codepoint == 'Z');

    assert(terminal_emulator_init(&terminal, cells, 48U, 8U, 6U, 8U, 3U) == 0);
    write_text(&terminal, "\x1b[1;4;38;5;202;48;2;1;2;3mA\x1b[0mB");
    cell = terminal_emulator_cell(&terminal, 0U, 0U);
    assert(cell->codepoint == 'A' && cell->foreground == 0xFF5F00U
        && cell->background == 0x010203U
        && cell->attributes == (TERMINAL_BOLD | TERMINAL_UNDERLINE));
    cell = terminal_emulator_cell(&terminal, 1U, 0U);
    assert(cell->codepoint == 'B' && cell->foreground == 0xC0C0C0U
        && cell->background == 0U && cell->attributes == 0U);
    write_text(&terminal, "\x1b[38;2;1;2;300mC");
    cell = terminal_emulator_cell(&terminal, 2U, 0U);
    assert(cell->codepoint == 'C' && cell->foreground == 0xC0C0C0U && cell->attributes == 0U);
    write_text(&terminal, "\x1b[2;3Hxyz\x1b[2D\x1b[K");
    assert(terminal_emulator_cell(&terminal, 2U, 1U)->codepoint == 'x');
    assert(terminal_emulator_cell(&terminal, 3U, 1U)->codepoint == ' ');
    assert(terminal_emulator_cell(&terminal, 4U, 1U)->codepoint == ' ');
    write_text(&terminal, "\x1b[?25l");
    assert(!terminal.cursor_visible);
    write_text(&terminal, "\x1b[?25h\x1b]title\x07");
    assert(terminal.cursor_visible);

    assert(terminal_emulator_init(&terminal, cells, 48U, 8U, 6U, 8U, 3U) == 0);
    write_text(&terminal, "abcdef\x1b[1;3H\x1b[2@");
    assert(terminal_emulator_cell(&terminal, 2U, 0U)->codepoint == ' ');
    assert(terminal_emulator_cell(&terminal, 3U, 0U)->codepoint == ' ');
    assert(terminal_emulator_cell(&terminal, 4U, 0U)->codepoint == 'c');
    assert(terminal_emulator_cell(&terminal, 7U, 0U)->codepoint == 'f');
    write_text(&terminal, "\x1b[3P");
    assert(terminal_emulator_cell(&terminal, 2U, 0U)->codepoint == 'd');
    assert(terminal_emulator_cell(&terminal, 4U, 0U)->codepoint == 'f');
    assert(terminal_emulator_cell(&terminal, 5U, 0U)->codepoint == ' ');
    write_text(&terminal, "\x1b[2X");
    assert(terminal_emulator_cell(&terminal, 2U, 0U)->codepoint == ' ');
    assert(terminal_emulator_cell(&terminal, 3U, 0U)->codepoint == ' ');
    assert(terminal_emulator_cell(&terminal, 4U, 0U)->codepoint == 'f');
    write_text(&terminal, "\x1b[999@\x1b[999P\x1b[999X");
    assert(terminal_emulator_cell(&terminal, 7U, 0U)->codepoint == ' ');
    write_text(&terminal, "\x1b[7mI\x1b[27mN");
    assert(terminal_emulator_cell(&terminal, 2U, 0U)->attributes & TERMINAL_INVERSE);
    assert(!(terminal_emulator_cell(&terminal, 3U, 0U)->attributes & TERMINAL_INVERSE));

    assert(terminal_emulator_init(&terminal, cells, 48U, 8U, 6U, 8U, 3U) == 0);
    assert(terminal_emulator_write(&terminal, (const uint8_t*)"\xE2\x82", 2U) == 0);
    assert(terminal_emulator_write(&terminal, (const uint8_t*)"\xAC", 1U) == 0);
    assert(terminal_emulator_cell(&terminal, 0U, 0U)->codepoint == 0x20ACU);
    write_text(&terminal, "\xC2" "A");
    assert(terminal_emulator_cell(&terminal, 1U, 0U)->codepoint == 0xFFFDU);
    assert(terminal_emulator_cell(&terminal, 2U, 0U)->codepoint == 'A');
    write_text(&terminal, "\xF0\x80\x80\x80");
    assert(terminal_emulator_cell(&terminal, 3U, 0U)->codepoint == 0xFFFDU);
    assert(terminal_emulator_resize(&terminal, 3U, 2U) == 0);
    assert(terminal.cursor_x == 2U);
    assert(terminal_emulator_resize(&terminal, 8U, 3U) == 0);
    assert(terminal_emulator_cell(&terminal, 3U, 0U)->codepoint == ' ');
    assert(terminal_emulator_write(&terminal, 0, 1U) == -1);
    {
        TerminalEmulator resized;
        TerminalCell resized_cells[8U * 8U];
        assert(terminal_emulator_init(&resized, resized_cells, 64U, 8U, 8U, 8U, 3U) == 0);
        write_text(&resized, "top\r\nmiddle\r\nbottom");
        assert(terminal_emulator_resize(&resized, 8U, 2U) == 0);
        assert(resized.cursor_y == 1U && resized.history == 1U);
        assert(terminal_emulator_cell(&resized, 0U, 0U)->codepoint == 'm');
        assert(terminal_emulator_cell(&resized, 0U, 1U)->codepoint == 'b');
        assert(terminal_emulator_scroll_view(&resized, 1) == 0);
        assert(terminal_emulator_cell(&resized, 0U, 0U)->codepoint == 't');
    }
    {
        uint32_t random = 0x12345678U;
        for (uint32_t i = 0U; i < 20000U; i++) {
            random = random * 1664525U + 1013904223U;
            uint8_t byte = (uint8_t)(random >> 24);
            assert(terminal_emulator_write(&terminal, &byte, 1U) == 0);
            if (i % 37U == 0U)
                assert(terminal_emulator_resize(&terminal, (random % 8U) + 1U,
                    ((random >> 8) % 6U) + 1U) == 0);
            assert(terminal.cursor_x < terminal.columns && terminal.cursor_y < terminal.rows);
            assert(terminal.history <= terminal.line_capacity - terminal.rows);
            assert(terminal.view_offset <= terminal.history);
            assert(terminal_emulator_cell(&terminal, terminal.columns - 1U, terminal.rows - 1U) != 0);
        }
    }
    return 0;
}
