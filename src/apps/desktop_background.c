#include "apps/desktop_background.h"

#include "apps/bmp.h"
#include "debug/log.h"
#include "display/console.h"
#include "filesystem/vfs.h"
#include "memory/paging.h"
#include "memory/pmm.h"
#include "util/string.h"

#define BACKGROUND_PATH "/DATA/BACKGRND.DAT"
#define BACKGROUND_MAGIC 0x31474250U
#define PAGE_SIZE 4096U

typedef struct {
    uint32_t magic;
    GuiBackground setting;
} SavedBackground;

static int image_prepare(const char* path, uint32_t width, uint32_t height,
    uint32_t** pixels, uint32_t* pages) {
    uint8_t header[BMP_HEADER_SIZE];
    uint32_t read, size, actual, file_pages, crop_width, crop_height, left, top;
    uint8_t* file;
    BmpImage image;
    if (width == 0U || height == 0U || width > 65535U || height > 65535U
        || width > (UINT32_MAX - (PAGE_SIZE - 1U)) / sizeof(uint32_t) / height
        || vfs_read_file_segment(path, 0U, (char*)header, sizeof(header), &read, &size) != 0
        || read != sizeof(header) || size == UINT32_MAX) {
        ERROR_LOG("background image dimensions or file are invalid");
        return -1;
    }
    file_pages = size / PAGE_SIZE + 1U;
    file = pmm_alloc_pages_below(file_pages, PAGING_KERNEL_IDENTITY_LIMIT);
    if (file == 0) {
        ERROR_LOG("background image allocation failed");
        return -1;
    }
    if (vfs_read_file(path, (char*)file, size + 1U, &actual) != 0 || actual != size
        || bmp_parse(file, actual, actual, &image) != 0) {
        ERROR_LOG("background image is unreadable or is not a supported BMP");
        pmm_free_pages(file, file_pages);
        return -1;
    }
    *pages = (width * height * sizeof(uint32_t) + PAGE_SIZE - 1U) / PAGE_SIZE;
    *pixels = pmm_alloc_pages_below(*pages, PAGING_KERNEL_IDENTITY_LIMIT);
    if (*pixels == 0) {
        ERROR_LOG("background pixel allocation failed");
        pmm_free_pages(file, file_pages);
        return -1;
    }
    crop_width = image.width;
    crop_height = image.height;
    if (image.width * height > image.height * width)
        crop_width = image.height * width / height;
    else
        crop_height = image.width * height / width;
    if (crop_width == 0U) crop_width = 1U;
    if (crop_height == 0U) crop_height = 1U;
    left = (image.width - crop_width) / 2U;
    top = (image.height - crop_height) / 2U;
    for (uint32_t y = 0U; y < height; y++) {
        uint32_t source_y = top + y * crop_height / height;
        const uint8_t* row = file + bmp_row_offset(&image, source_y);
        for (uint32_t x = 0U; x < width; x++) {
            uint32_t source_x = left + x * crop_width / width;
            (*pixels)[y * width + x] = bmp_rgb(&image, row + bmp_pixel_offset(&image, source_x), source_x);
        }
    }
    pmm_free_pages(file, file_pages);
    return 0;
}

void desktop_background_init(DesktopBackground* background) {
    memset(background, 0, sizeof(*background));
    background->setting.mode = GUI_BACKGROUND_COLOR;
    background->setting.color = DESKTOP_BACKGROUND_DEFAULT;
}

static int prepare(const GuiBackground* setting, GuiBackground* normalized,
    uint32_t width, uint32_t height, uint32_t** pixels, uint32_t* pages) {
    *normalized = *setting;
    *pixels = 0;
    *pages = 0U;
    if (setting->color > 0xFFFFFFU) return -1;
    if (setting->mode == GUI_BACKGROUND_COLOR) {
        normalized->path[0] = '\0';
        return 0;
    }
    if (setting->mode != GUI_BACKGROUND_IMAGE) return -1;
    uint32_t length = 0U;
    while (length < sizeof(setting->path) && setting->path[length] != '\0') {
        if ((unsigned char)setting->path[length] < 32U
            || (unsigned char)setting->path[length] > 126U) return -1;
        length++;
    }
    if (length == sizeof(setting->path) || setting->path[0] != '/'
        || vfs_normalize_path("/", setting->path, normalized->path, sizeof(normalized->path)) != 0
        || normalized->path[1] == '\0') return -1;
    return image_prepare(normalized->path, width, height, pixels, pages);
}

static void replace(DesktopBackground* background, const GuiBackground* setting,
    uint32_t* pixels, uint32_t pages, uint32_t width, uint32_t height) {
    if (background->pixels != 0) pmm_free_pages(background->pixels, background->pages);
    background->setting = *setting;
    background->pixels = pixels;
    background->pages = pages;
    background->width = pixels != 0 ? width : 0U;
    background->height = pixels != 0 ? height : 0U;
}

int desktop_background_set(DesktopBackground* background, const GuiBackground* setting,
    uint32_t width, uint32_t height) {
    SavedBackground saved;
    uint32_t* pixels;
    uint32_t pages;
    saved.magic = BACKGROUND_MAGIC;
    if (prepare(setting, &saved.setting, width, height, &pixels, &pages) != 0) {
        ERROR_LOG("desktop rejected background selection");
        return -1;
    }
    if (vfs_replace_file(BACKGROUND_PATH, (const char*)&saved, sizeof(saved), 1) != 0) {
        ERROR_LOG("could not save desktop background");
        if (pixels != 0) pmm_free_pages(pixels, pages);
        return -1;
    }
    replace(background, &saved.setting, pixels, pages, width, height);
    return 0;
}

int desktop_background_load(DesktopBackground* background, uint32_t width, uint32_t height) {
    SavedBackground saved;
    GuiBackground normalized;
    uint32_t size, total, pages, *pixels;
    int is_directory;
    if (vfs_path_is_dir(BACKGROUND_PATH, &is_directory) != 0) return 1;
    if (is_directory || vfs_read_file_segment(BACKGROUND_PATH, 0U, (char*)&saved,
            sizeof(saved), &size, &total) != 0
        || size != sizeof(saved) || total != size || saved.magic != BACKGROUND_MAGIC
        || prepare(&saved.setting, &normalized, width, height, &pixels, &pages) != 0) {
        ERROR_LOG("could not load saved desktop background");
        return -1;
    }
    replace(background, &normalized, pixels, pages, width, height);
    return 0;
}

int desktop_background_resize(DesktopBackground* background, uint32_t width, uint32_t height) {
    uint32_t *pixels, pages;
    if (background->setting.mode != GUI_BACKGROUND_IMAGE) return 0;
    if (image_prepare(background->setting.path, width, height, &pixels, &pages) != 0) return -1;
    replace(background, &background->setting, pixels, pages, width, height);
    return 0;
}

void desktop_background_draw(const DesktopBackground* background, uint32_t width, uint32_t height) {
    if (background->pixels == 0) {
        console_fill_rgb_rect(0U, 0U, width, height, background->setting.color);
    } else if (background->width == width && background->height == height) {
        console_blit_rgb(background->pixels, width, height);
    } else {
        uint32_t sy = 0U;
        uint64_t y_error = 0U;
        for (uint32_t y = 0U; y < height; y++) {
            uint32_t sx = 0U;
            uint64_t x_error = 0U;
            for (uint32_t x = 0U; x < width; x++) {
                console_draw_rgb_pixel(x, y, background->pixels[sy * background->width + sx]);
                x_error += background->width;
                while (x_error >= width) {
                    x_error -= width;
                    sx++;
                }
            }
            y_error += background->height;
            while (y_error >= height) {
                y_error -= height;
                sy++;
            }
        }
    }
}

void desktop_background_destroy(DesktopBackground* background) {
    if (background->pixels != 0) pmm_free_pages(background->pixels, background->pages);
    background->pixels = 0;
    background->pages = 0U;
}
