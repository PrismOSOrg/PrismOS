#include "apps/gui_cells.h"

int gui_cells_update(GuiCellGrid* grid, const GuiCellUpdate* update) {
    if (grid == 0 || update == 0 || update->row >= GUI_CELL_ROWS
        || update->column >= GUI_CELL_COLUMNS
        || update->count == 0U || update->count > GUI_CELL_COLUMNS - update->column) return -1;
    for (uint32_t i = 0U; i < update->count; i++) {
        const GuiCell* cell = &update->cells[i];
        if (cell->codepoint > 0x10FFFFU
            || (cell->codepoint >= 0xD800U && cell->codepoint <= 0xDFFFU)
            || cell->foreground > 0xFFFFFFU || cell->background > 0xFFFFFFU
            || (cell->attributes & ~(GUI_CELL_BOLD | GUI_CELL_UNDERLINE | GUI_CELL_INVERSE
                | GUI_CELL_CARET | GUI_CELL_EDITABLE)) != 0U)
            return -1;
    }
    for (uint32_t i = 0U; i < update->count; i++)
        grid->cells[update->row][update->column + i] = update->cells[i];
    return 0;
}
