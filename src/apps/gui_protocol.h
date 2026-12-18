#ifndef PRISMOS_APPS_GUI_PROTOCOL_H
#define PRISMOS_APPS_GUI_PROTOCOL_H

#include <stdint.h>

#define GUI_COMPONENT_MAX 24U
#define GUI_TEXT_MAX 64U
#define GUI_APP_ID_MAX 16U
#define GUI_APP_NAME_MAX 32U
#define GUI_PATH_MAX 128U
#define GUI_FILES_PER_PAGE 10U
#define GUI_DIRECTORY_LOAD_ICONS 1U
#define GUI_CELL_COLUMNS 128U
#define GUI_CELL_ROWS 48U
#define GUI_CELL_BOLD 0x01U
#define GUI_CELL_UNDERLINE 0x02U
#define GUI_CELL_INVERSE 0x04U
#define GUI_CELL_CARET 0x08U
#define GUI_CELL_EDITABLE 0x10U
#define GUI_BITMAP_WIDTH 512U
#define GUI_BITMAP_HEIGHT 288U
#define GUI_BITMAP_TRANSFER 128U
#define GUI_FILE_SEGMENT_SIZE 16384U

enum {
    GUI_SERVICE_POLL = 1,
    GUI_SERVICE_PRESENT,
    GUI_SERVICE_TASK_INFO,
    GUI_SERVICE_TASK_OPEN,
    GUI_SERVICE_TASK_CLOSE,
    GUI_SERVICE_DIRECTORY,
    GUI_SERVICE_READ_FILE,
    GUI_SERVICE_CREATE_FILE,
    GUI_SERVICE_CREATE_DIRECTORY,
    GUI_SERVICE_DELETE_FILE,
    GUI_SERVICE_DELETE_DIRECTORY,
    GUI_SERVICE_DISPLAY_INFO,
    GUI_SERVICE_DISPLAY_SET,
    GUI_SERVICE_THEME_SET,
    GUI_SERVICE_TASK_OPEN_PATH,
    GUI_SERVICE_CELLS,
    GUI_SERVICE_CLOCK,
    GUI_SERVICE_WINDOW_INFO,
    GUI_SERVICE_WINDOW_RESIZABLE,
    GUI_SERVICE_BITMAP,
    GUI_SERVICE_OPEN_FILE,
    GUI_SERVICE_OPEN_ARGUMENT,
    GUI_SERVICE_READ_SEGMENT,
    GUI_SERVICE_CLOSE_EVENTS,
    GUI_SERVICE_IDE_WRITE,
    GUI_SERVICE_IDE_BUILD,
    GUI_SERVICE_IDE_BUILD_STATUS,
    GUI_SERVICE_IDE_RENAME,
    GUI_SERVICE_IDE_RUN,
    GUI_SERVICE_IDE_RUN_STATUS,
    GUI_SERVICE_IDE_RUN_INPUT,
    GUI_SERVICE_IDE_RUN_STOP,
    GUI_SERVICE_FILE_TRANSFER,
    GUI_SERVICE_FILE_RENAME,
    GUI_SERVICE_BACKGROUND_GET,
    GUI_SERVICE_BACKGROUND_SET
};

enum { GUI_BACKGROUND_COLOR, GUI_BACKGROUND_IMAGE };

typedef struct {
    uint32_t mode, color;
    char path[GUI_PATH_MAX];
} GuiBackground;

enum { GUI_EVENT_NONE = 0, GUI_EVENT_CLICK, GUI_EVENT_KEY, GUI_EVENT_REFRESH, GUI_EVENT_TASKS_CHANGED,
    GUI_EVENT_RESIZE, GUI_EVENT_CLOSE };
enum { GUI_COMPONENT_LABEL = 1, GUI_COMPONENT_BUTTON, GUI_COMPONENT_INPUT, GUI_COMPONENT_ROW,
    GUI_COMPONENT_CELLS, GUI_COMPONENT_TAB, GUI_COMPONENT_TAB_ACTIVE, GUI_COMPONENT_TOOL,
    GUI_COMPONENT_BITMAP, GUI_COMPONENT_FILE_ROW, GUI_COMPONENT_FILE_ROW_SELECTED,
    GUI_COMPONENT_FILE_HEADER };

/* File row text: kind (D/A/I/F), a 12-character padded name, then the size. */

typedef struct {
    uint32_t codepoint, foreground, background;
    uint8_t attributes;
} GuiCell;

typedef struct {
    uint32_t row, column, count;
    GuiCell cells[GUI_CELL_COLUMNS];
} GuiCellUpdate;

typedef struct {
    GuiCell cells[GUI_CELL_ROWS][GUI_CELL_COLUMNS];
} GuiCellGrid;

typedef struct {
    uint32_t row, column, count;
    uint32_t pixels[GUI_BITMAP_TRANSFER];
} GuiBitmapUpdate;

typedef struct {
    uint32_t pixels[GUI_BITMAP_HEIGHT][GUI_BITMAP_WIDTH];
} GuiBitmap;

typedef struct {
    uint32_t type, id;
    /* For a CELLS click, key_type packs the cell column and row into its low and high 16 bits. */
    int32_t key_type;
    char character;
    uint8_t modifiers;
} GuiEvent;

typedef struct {
    uint32_t type, id;
    uint16_t x, y, width, height;
    char text[GUI_TEXT_MAX];
} GuiComponent;

typedef struct {
    uint32_t count;
    GuiComponent components[GUI_COMPONENT_MAX];
} GuiScene;

typedef struct {
    uint32_t index, pid;
    char id[GUI_APP_ID_MAX];
    char name[GUI_APP_NAME_MAX];
} GuiTaskInfo;

typedef struct {
    uint32_t width, height, switchable, theme;
} GuiDisplayInfo;

typedef struct {
    uint32_t width, height;
} GuiWindowInfo;

typedef struct {
    char name[13];
    uint8_t directory;
    uint32_t size;
} GuiFileEntry;

typedef struct {
    char path[GUI_PATH_MAX];
    uint32_t offset, count, total;
    GuiFileEntry entries[GUI_FILES_PER_PAGE];
} GuiDirectory;

typedef struct {
    char path[GUI_PATH_MAX];
    uint32_t size, total;
    char content[256];
} GuiFileContent;

typedef struct {
    char path[GUI_PATH_MAX];
    uint32_t offset, size, total;
    uint8_t data[GUI_FILE_SEGMENT_SIZE];
} GuiFileSegment;

typedef struct {
    char source[GUI_PATH_MAX], destination[GUI_PATH_MAX];
    uint32_t move;
} GuiFileTransfer;

typedef struct {
    char path[GUI_PATH_MAX], name[13];
} GuiFileRename;

typedef struct {
    char path[GUI_PATH_MAX];
    uint32_t size, overwrite;
    char data[GUI_FILE_SEGMENT_SIZE];
} GuiIdeWrite;

typedef struct {
    char path[GUI_PATH_MAX];
    char name[13];
} GuiIdeRename;

enum { GUI_IDE_PENDING, GUI_IDE_OK, GUI_IDE_COMPILE_ERROR, GUI_IDE_READ_ERROR,
    GUI_IDE_OUTPUT_ERROR, GUI_IDE_OUTPUT_EXISTS, GUI_IDE_MANIFEST_ERROR, GUI_IDE_TARGET_ERROR,
    GUI_IDE_API_VERSION_ERROR, GUI_IDE_LAUNCH_ERROR };

typedef struct {
    char root[GUI_PATH_MAX];
    uint32_t overwrite;
} GuiIdeBuildRequest;

typedef struct {
    uint32_t result, line, column;
    char path[GUI_PATH_MAX], output[GUI_PATH_MAX], message[128];
} GuiIdeBuildResult;

#endif
