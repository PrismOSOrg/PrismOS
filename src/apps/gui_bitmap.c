#include "apps/gui_bitmap.h"

int gui_bitmap_update(GuiBitmap* bitmap, const GuiBitmapUpdate* update) {
    if (bitmap == 0 || update == 0 || update->row >= GUI_BITMAP_HEIGHT
        || update->column >= GUI_BITMAP_WIDTH || update->count == 0U
        || update->count > GUI_BITMAP_TRANSFER
        || update->count > GUI_BITMAP_WIDTH - update->column) return -1;
    for (uint32_t i = 0U; i < update->count; i++)
        if (update->pixels[i] > 0xFFFFFFU) return -1;
    for (uint32_t i = 0U; i < update->count; i++)
        bitmap->pixels[update->row][update->column + i] = update->pixels[i];
    return 0;
}
