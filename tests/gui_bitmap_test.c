#include <assert.h>
#include "apps/gui_bitmap.h"

static GuiBitmap bitmap;

int main(void) {
    GuiBitmapUpdate update = {0};
    update.row = GUI_BITMAP_HEIGHT - 1U;
    update.column = GUI_BITMAP_WIDTH - 2U;
    update.count = 2U;
    update.pixels[0] = 0x123456U;
    update.pixels[1] = 0xABCDEFU;
    assert(gui_bitmap_update(&bitmap, &update) == 0);
    assert(bitmap.pixels[update.row][update.column] == 0x123456U);
    update.pixels[0] = 0U;
    update.pixels[1] = 0x1000000U;
    assert(gui_bitmap_update(&bitmap, &update) != 0);
    assert(bitmap.pixels[update.row][update.column] == 0x123456U);
    update.pixels[1] = 0U;
    update.count = 3U;
    assert(gui_bitmap_update(&bitmap, &update) != 0);
    update.count = 0U;
    assert(gui_bitmap_update(&bitmap, &update) != 0);
    return 0;
}
