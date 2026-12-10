#include "apps/bmp.h"
#include "apps/gui_user/sdk.h"
#include "input/keyboard.h"
#include "platform/process_client.h"

typedef struct {
    char path[GUI_PATH_MAX], message[GUI_TEXT_MAX];
    GuiFileSegment file;
    BmpImage image;
    GuiBitmapUpdate update;
    uint32_t width, height, row, cached_offset, cached_size;
    int input_active, loading, visible;
} Viewer;

static void present(Viewer* viewer) {
    GuiScene scene;
    gui_clear(&scene, sizeof(scene));
    gui_component(&scene, GUI_COMPONENT_INPUT, 1U, 4, 3, 425, 28, viewer->path);
    gui_component(&scene, GUI_COMPONENT_BUTTON, 2U, 435, 3, 80, 28, "Open");
    if (viewer->visible)
        gui_component(&scene, GUI_COMPONENT_BITMAP, 0U, 4, 36,
            (uint16_t)viewer->width, (uint16_t)viewer->height, "");
    gui_component(&scene, GUI_COMPONENT_LABEL, 0U, 4, 338, 510, 20, viewer->message);
    if (gui_call(GUI_SERVICE_PRESENT, &scene, 0U) != 0)
        gui_copy(viewer->message, "Could not present viewer.", sizeof(viewer->message));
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
    if (viewer->image.width * GUI_BITMAP_HEIGHT <= viewer->image.height * GUI_BITMAP_WIDTH) {
        viewer->height = GUI_BITMAP_HEIGHT;
        viewer->width = viewer->image.width * GUI_BITMAP_HEIGHT / viewer->image.height;
    } else {
        viewer->width = GUI_BITMAP_WIDTH;
        viewer->height = viewer->image.height * GUI_BITMAP_WIDTH / viewer->image.width;
    }
    if (viewer->width == 0U) viewer->width = 1U;
    if (viewer->height == 0U) viewer->height = 1U;
    viewer->row = 0U;
    viewer->visible = viewer->loading = 1;
    gui_copy(viewer->message, "Loading bitmap...", sizeof(viewer->message));
}

static void load_row(Viewer* viewer) {
    uint32_t source_y = viewer->row * viewer->image.height / viewer->height;
    uint32_t row_offset = bmp_row_offset(&viewer->image, source_y);
    viewer->update.row = viewer->row;
    for (uint32_t column = 0U; column < viewer->width;) {
        uint32_t count = viewer->width - column;
        if (count > GUI_BITMAP_TRANSFER) count = GUI_BITMAP_TRANSFER;
        viewer->update.column = column;
        viewer->update.count = count;
        for (uint32_t i = 0U; i < count; i++) {
            uint32_t source_x = (column + i) * viewer->image.width / viewer->width;
            uint32_t offset = row_offset + source_x * viewer->image.bytes_per_pixel;
            uint8_t pixel[3];
            for (uint32_t j = 0U; j < 3U; j++) {
                if (read_at(viewer, offset + j, &pixel[j]) != 0) {
                    viewer->loading = viewer->visible = 0;
                    gui_copy(viewer->message, "Bitmap read failed.", sizeof(viewer->message));
                    present(viewer);
                    return;
                }
            }
            viewer->update.pixels[i] = bmp_rgb(pixel);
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
        gui_copy(viewer->message, "Bitmap loaded.", sizeof(viewer->message));
        present(viewer);
    }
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
    else gui_copy(viewer->message, "Enter an absolute BMP path.", sizeof(viewer->message));
    present(viewer);
    for (;;) {
        if (gui_call(GUI_SERVICE_POLL, &event, 0U) > 0) {
            if (event.type == GUI_EVENT_CLICK && event.id == 1U) viewer->input_active = 1;
            else if ((event.type == GUI_EVENT_CLICK && event.id == 2U)
                || (event.type == GUI_EVENT_KEY && viewer->input_active
                    && event.key_type == KEY_EVENT_ENTER)) {
                viewer->input_active = 0;
                open_image(viewer);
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
            }
            present(viewer);
        }
        if (viewer->loading) load_row(viewer);
        gui_yield();
    }
}
