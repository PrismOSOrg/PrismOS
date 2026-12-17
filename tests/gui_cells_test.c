#include "apps/gui_cells.h"

#include <assert.h>
#include <string.h>

int main(void) {
    GuiCellGrid grid = {0}, previous;
    GuiCellUpdate update = {0};
    update.row = 2U;
    update.column = GUI_CELL_COLUMNS - 2U;
    update.count = 2U;
    update.cells[0] = (GuiCell){'A', 0xFFFFFFU, 0x123456U, GUI_CELL_BOLD};
    update.cells[1] = (GuiCell){0xE9U, 0x808080U, 0U, GUI_CELL_UNDERLINE | GUI_CELL_INVERSE};
    assert(gui_cells_update(&grid, &update) == 0);
    assert(grid.cells[2][GUI_CELL_COLUMNS - 2U].codepoint == 'A');
    assert(grid.cells[2][GUI_CELL_COLUMNS - 1U].codepoint == 0xE9U);
    update.cells[0].attributes = GUI_CELL_CARET | GUI_CELL_EDITABLE;
    assert(gui_cells_update(&grid, &update) == 0);
    assert(grid.cells[2][GUI_CELL_COLUMNS - 2U].attributes == (GUI_CELL_CARET | GUI_CELL_EDITABLE));
    previous = grid;

    update.count = 3U;
    assert(gui_cells_update(&grid, &update) == -1);
    update.count = 2U;
    update.cells[1].codepoint = 0xD800U;
    assert(gui_cells_update(&grid, &update) == -1);
    update.cells[1].codepoint = 0x110000U;
    assert(gui_cells_update(&grid, &update) == -1);
    update.cells[1].codepoint = 'B';
    update.cells[1].attributes = 0x80U;
    assert(gui_cells_update(&grid, &update) == -1);
    update.cells[1].attributes = 0U;
    update.cells[1].foreground = 0x1000000U;
    assert(gui_cells_update(&grid, &update) == -1);
    assert(memcmp(&grid, &previous, sizeof(grid)) == 0);
    update.row = GUI_CELL_ROWS;
    assert(gui_cells_update(&grid, &update) == -1);
    return 0;
}
