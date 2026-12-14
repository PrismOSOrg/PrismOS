#include "apps/bmp.h"
#include "apps/gui_user/sdk.h"
#include "apps/gui_user/file_dialog.h"
#include "input/keyboard.h"
#include "platform/process_client.h"

typedef struct {
    char path[GUI_PATH_MAX], message[GUI_TEXT_MAX];
    GuiFileSegment file;
    BmpImage image;
    GuiBitmapUpdate update;
    GuiFileDialog dialog;
    uint32_t width, height, row, cached_offset, cached_size;
    uint32_t pan_x, pan_y, zoom_percent, scale_num, scale_den;
    int input_active, loading, visible, dialog_active;
} Viewer;

static void append_text(char* destination, uint32_t capacity, const char* text) {
    uint32_t length = 0U;
    while (length + 1U < capacity && destination[length] != '\0') length++;
    while (length + 1U < capacity && *text != '\0') destination[length++] = *text++;
    destination[length] = '\0';
}

static void append_number(char* destination, uint32_t capacity, uint32_t value) {
    char digits[10];
    uint32_t count = 0U;
    do {
        digits[count++] = (char)('0' + value % 10U);
        value /= 10U;
    } while (value != 0U && count < sizeof(digits));
    while (count > 0U) {
        char character[2] = {digits[--count], '\0'};
        append_text(destination, capacity, character);
    }
}

static void update_status(Viewer* viewer) {
    gui_clear(viewer->message, sizeof(viewer->message));
    append_number(viewer->message, sizeof(viewer->message), viewer->image.width);
    append_text(viewer->message, sizeof(viewer->message), "x");
    append_number(viewer->message, sizeof(viewer->message), viewer->image.height);
    append_text(viewer->message, sizeof(viewer->message), " ");
    append_number(viewer->message, sizeof(viewer->message), viewer->image.bits_per_pixel);
    append_text(viewer->message, sizeof(viewer->message), "bpp | ");
    if (viewer->zoom_percent == 0U) append_text(viewer->message, sizeof(viewer->message), "Fit");
    else {
        append_number(viewer->message, sizeof(viewer->message), viewer->zoom_percent);
        append_text(viewer->message, sizeof(viewer->message), "%");
    }
    append_text(viewer->message, sizeof(viewer->message), " | Arrows pan");
}

static void present(Viewer* viewer) {
    GuiScene scene;
    if (viewer->dialog_active) {
        file_dialog_scene(&viewer->dialog, &scene, 524U, 360U);
        if (gui_call(GUI_SERVICE_PRESENT, &scene, 0U) != 0)
            gui_copy(viewer->message, "Could not present viewer.", sizeof(viewer->message));
        return;
    }
    gui_clear(&scene, sizeof(scene));
    gui_component(&scene, GUI_COMPONENT_INPUT, 1U, 4, 3, 292, 28, viewer->path);
    gui_component(&scene, GUI_COMPONENT_BUTTON, 2U, 301, 3, 54, 28, "Open");
    gui_component(&scene, GUI_COMPONENT_BUTTON, 3U, 359, 3, 43, 28, "Fit");
    gui_component(&scene, GUI_COMPONENT_BUTTON, 4U, 406, 3, 43, 28, "1:1");
    gui_component(&scene, GUI_COMPONENT_BUTTON, 5U, 453, 3, 29, 28, "-");
    gui_component(&scene, GUI_COMPONENT_BUTTON, 6U, 486, 3, 29, 28, "+");
    if (viewer->visible)
        gui_component(&scene, GUI_COMPONENT_BITMAP, 0U, 4, 36,
            (uint16_t)viewer->width, (uint16_t)viewer->height, "");
    gui_component(&scene, GUI_COMPONENT_LABEL, 0U, 4, 338, 510, 20, viewer->message);
    if (gui_call(GUI_SERVICE_PRESENT, &scene, 0U) != 0)
        gui_copy(viewer->message, "Could not present viewer.", sizeof(viewer->message));
}

static uint32_t ceil_div(uint32_t value, uint32_t divisor) {
    return value / divisor + (value % divisor != 0U);
}

static void prepare_render(Viewer* viewer) {
    uint32_t scaled_width, scaled_height, visible_width, visible_height;
    if (viewer->zoom_percent == 0U) {
        if (viewer->image.width * GUI_BITMAP_HEIGHT > viewer->image.height * GUI_BITMAP_WIDTH) {
            viewer->scale_num = GUI_BITMAP_WIDTH;
            viewer->scale_den = viewer->image.width;
        } else {
            viewer->scale_num = GUI_BITMAP_HEIGHT;
            viewer->scale_den = viewer->image.height;
        }
    } else {
        viewer->scale_num = viewer->zoom_percent;
        viewer->scale_den = 100U;
    }
    scaled_width = ceil_div(viewer->image.width * viewer->scale_num, viewer->scale_den);
    scaled_height = ceil_div(viewer->image.height * viewer->scale_num, viewer->scale_den);
    viewer->width = scaled_width < GUI_BITMAP_WIDTH ? scaled_width : GUI_BITMAP_WIDTH;
    viewer->height = scaled_height < GUI_BITMAP_HEIGHT ? scaled_height : GUI_BITMAP_HEIGHT;
    if (viewer->width == 0U) viewer->width = 1U;
    if (viewer->height == 0U) viewer->height = 1U;
    visible_width = ceil_div(viewer->width * viewer->scale_den, viewer->scale_num);
    visible_height = ceil_div(viewer->height * viewer->scale_den, viewer->scale_num);
    if (viewer->pan_x + visible_width > viewer->image.width)
        viewer->pan_x = viewer->image.width > visible_width ? viewer->image.width - visible_width : 0U;
    if (viewer->pan_y + visible_height > viewer->image.height)
        viewer->pan_y = viewer->image.height > visible_height ? viewer->image.height - visible_height : 0U;
    viewer->row = 0U;
    viewer->visible = viewer->loading = 1;
    update_status(viewer);
}

static int read_at(Viewer* viewer, uint32_t offset, uint8_t* result) {
    if (viewer->cached_size == 0U || offset < viewer->cached_offset
        || offset - viewer->cached_offset >= viewer->cached_size) {
        viewer->file.offset = offset & ~(GUI_FILE_SEGMENT_SIZE - 1U);
        if (gui_call(GUI_SERVICE_READ_SEGMENT, &viewer->file, 0U) != 0) return -1;
        viewer->cached_offset = viewer->file.offset;
        viewer->cached_size = viewer->file.size;
        if (offset - viewer->cached_offset >= viewer->cached_size) return -1;
    }
    *result = viewer->file.data[offset - viewer->cached_offset];
    return 0;
}

static void open_image(Viewer* viewer) {
    gui_clear(&viewer->file, sizeof(viewer->file));
    gui_copy(viewer->file.path, viewer->path, sizeof(viewer->file.path));
    viewer->loading = viewer->visible = 0;
    viewer->cached_size = 0U;
    viewer->pan_x = viewer->pan_y = viewer->zoom_percent = 0U;
    if (viewer->path[0] != '/' || gui_call(GUI_SERVICE_READ_SEGMENT, &viewer->file, 0U) != 0) {
        gui_copy(viewer->message, "Cannot read bitmap file.", sizeof(viewer->message));
        return;
    }
    if (bmp_parse(viewer->file.data, viewer->file.size, viewer->file.total, &viewer->image) != 0) {
        gui_copy(viewer->message, "Unsupported or invalid BMP.", sizeof(viewer->message));
        return;
    }
    viewer->cached_offset = 0U;
    viewer->cached_size = viewer->file.size;
    prepare_render(viewer);
}

static void load_row(Viewer* viewer) {
    uint32_t source_y = viewer->pan_y + viewer->row * viewer->scale_den / viewer->scale_num;
    uint32_t row_offset = bmp_row_offset(&viewer->image, source_y);
    viewer->update.row = viewer->row;
    for (uint32_t column = 0U; column < viewer->width;) {
        uint32_t count = viewer->width - column;
        if (count > GUI_BITMAP_TRANSFER) count = GUI_BITMAP_TRANSFER;
        viewer->update.column = column;
        viewer->update.count = count;
        for (uint32_t i = 0U; i < count; i++) {
            uint32_t source_x = viewer->pan_x + (column + i) * viewer->scale_den / viewer->scale_num;
            uint32_t offset = row_offset + bmp_pixel_offset(&viewer->image, source_x);
            uint8_t pixel[4] = {0U, 0U, 0U, 0U};
            for (uint32_t j = 0U; j < viewer->image.bytes_per_pixel; j++) {
                if (read_at(viewer, offset + j, &pixel[j]) != 0) {
                    viewer->loading = viewer->visible = 0;
                    gui_copy(viewer->message, "Bitmap read failed.", sizeof(viewer->message));
                    present(viewer);
                    return;
                }
            }
            viewer->update.pixels[i] = bmp_rgb(&viewer->image, pixel, source_x);
        }
        if (gui_call(GUI_SERVICE_BITMAP, &viewer->update, 0U) != 0) {
            viewer->loading = viewer->visible = 0;
            gui_copy(viewer->message, "Bitmap display failed.", sizeof(viewer->message));
            present(viewer);
            return;
        }
        column += count;
    }
    if (++viewer->row == viewer->height) {
        viewer->loading = 0;
        update_status(viewer);
        present(viewer);
    }
}

static void set_zoom(Viewer* viewer, uint32_t zoom_percent) {
    viewer->zoom_percent = zoom_percent;
    viewer->pan_x = viewer->pan_y = 0U;
    prepare_render(viewer);
}

static void change_zoom(Viewer* viewer, int increase) {
    uint32_t zoom = viewer->zoom_percent;
    if (increase) zoom = zoom == 0U ? 100U : zoom < 1600U ? zoom * 2U : 1600U;
    else zoom = zoom == 0U ? 50U : zoom > 25U ? zoom / 2U : 25U;
    set_zoom(viewer, zoom);
}

static void pan(Viewer* viewer, int32_t dx, int32_t dy) {
    uint32_t step = viewer->scale_den * 16U / viewer->scale_num;
    if (step == 0U) step = 1U;
    if (dx < 0) viewer->pan_x = viewer->pan_x > step ? viewer->pan_x - step : 0U;
    else if (dx > 0) viewer->pan_x += step;
    if (dy < 0) viewer->pan_y = viewer->pan_y > step ? viewer->pan_y - step : 0U;
    else if (dy > 0) viewer->pan_y += step;
    prepare_render(viewer);
}

__attribute__((section(".entry"), noreturn))
void _start(void) {
    Viewer* viewer = (Viewer*)(uintptr_t)PROCESS_HEAP_ADDRESS;
    GuiEvent event;
    if (process_grow_heap((sizeof(*viewer) + 4095U) / 4096U) != 0) {
        __asm__ volatile ("int $0x80" : : "a"(1U), "b"(1U) : "memory", "cc");
        for (;;) {}
    }
    gui_clear(viewer, sizeof(*viewer));
    if (gui_call(GUI_SERVICE_OPEN_ARGUMENT, viewer->path, 0U) != 0)
        gui_copy(viewer->message, "Cannot read opening path.", sizeof(viewer->message));
    else if (viewer->path[0] != '\0') open_image(viewer);
    else gui_copy(viewer->message, "Choose Open or enter an absolute BMP path.", sizeof(viewer->message));
    present(viewer);
    for (;;) {
        if (gui_call(GUI_SERVICE_POLL, &event, 0U) > 0) {
            if (viewer->dialog_active) {
                int result = file_dialog_event(&viewer->dialog, &event);
                if (result != FILE_DIALOG_ACTIVE) {
                    viewer->dialog_active = 0;
                    if (result == FILE_DIALOG_ACCEPTED) {
                        gui_copy(viewer->path, viewer->dialog.result, sizeof(viewer->path));
                        open_image(viewer);
                    }
                }
            } else if (event.type == GUI_EVENT_CLICK && event.id == 1U) viewer->input_active = 1;
            else if (event.type == GUI_EVENT_CLICK && event.id == 2U) {
                char directory[GUI_PATH_MAX];
                uint32_t n = 0U;
                gui_copy(directory, viewer->path[0] == '/' ? viewer->path : "/", sizeof(directory));
                while (directory[n] != '\0') n++;
                while (n > 1U && directory[n - 1U] != '/') n--;
                if (n > 1U) n--;
                directory[n] = '\0';
                file_dialog_begin(&viewer->dialog, FILE_DIALOG_OPEN, directory, "");
                viewer->dialog_active = 1;
                viewer->input_active = 0;
            } else if (event.type == GUI_EVENT_KEY && viewer->input_active
                    && event.key_type == KEY_EVENT_ENTER) {
                viewer->input_active = 0;
                open_image(viewer);
            } else if (event.type == GUI_EVENT_CLICK && event.id == 3U && viewer->visible) {
                set_zoom(viewer, 0U);
            } else if (event.type == GUI_EVENT_CLICK && event.id == 4U && viewer->visible) {
                set_zoom(viewer, 100U);
            } else if (event.type == GUI_EVENT_CLICK && event.id == 5U && viewer->visible) {
                change_zoom(viewer, 0);
            } else if (event.type == GUI_EVENT_CLICK && event.id == 6U && viewer->visible) {
                change_zoom(viewer, 1);
            } else if (event.type == GUI_EVENT_KEY && viewer->input_active) {
                uint32_t length = 0U;
                while (viewer->path[length] != '\0') length++;
                if (event.key_type == KEY_EVENT_BACKSPACE && length > 0U)
                    viewer->path[length - 1U] = '\0';
                else if (event.key_type == KEY_EVENT_CHARACTER && event.character >= 32
                    && event.character <= 126 && length + 1U < sizeof(viewer->path)) {
                    viewer->path[length] = event.character;
                    viewer->path[length + 1U] = '\0';
                }
            } else if (event.type == GUI_EVENT_KEY && viewer->visible) {
                if (event.key_type == KEY_EVENT_LEFT) pan(viewer, -1, 0);
                else if (event.key_type == KEY_EVENT_RIGHT) pan(viewer, 1, 0);
                else if (event.key_type == KEY_EVENT_UP) pan(viewer, 0, -1);
                else if (event.key_type == KEY_EVENT_DOWN) pan(viewer, 0, 1);
            }
            present(viewer);
        }
        if (viewer->loading) load_row(viewer);
        gui_yield();
    }
}
