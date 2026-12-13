#ifndef PRISMOS_APPLICATION_API_H
#define PRISMOS_APPLICATION_API_H

#include <stdint.h>

#define PRISM_APPLICATION_API 1U
#define PRISM_APPLICATION_API_TEXT "1"
#define PRISM_APPLICATION_TEXT_MAX 512U
#define PRISM_APPLICATION_DATA_CALLS 64U

enum {
    PRISM_APP_UNAVAILABLE = -1,
    PRISM_APP_INVALID = -2,
    PRISM_APP_STORAGE_ERROR = -3,
    PRISM_APP_LIMIT = -4
};

/* Wire IDs are append-only. The last fields are arity, string argument
 * bitmask (in source order), and whether the result is a string. */
#define PRISM_APPLICATION_CALLS(X) \
    X(APP_API_VERSION, app_api_version, 0, 0, 0) \
    X(APP_API_WRITE, app_write, 1, 1, 0) \
    X(APP_API_YIELD, app_yield, 0, 0, 0) \
    X(APP_API_ELAPSED, app_elapsed_ms, 0, 0, 0) \
    X(APP_API_LOAD, app_data_load, 0, 0, 0) \
    X(APP_API_TEXT, app_data_text, 0, 0, 1) \
    X(APP_API_SAVE, app_data_save, 1, 1, 0)

#define PRISM_GUI_CALLS(X) \
    X(APP_API_GUI_TITLE, gui_title, 1, 1, 0) \
    X(APP_API_GUI_LABEL, gui_label, 2, 2, 0) \
    X(APP_API_GUI_BUTTON, gui_button, 2, 2, 0) \
    X(APP_API_GUI_INPUT, gui_input, 2, 2, 0) \
    X(APP_API_GUI_SET, gui_set_text, 2, 2, 0) \
    X(APP_API_GUI_TEXT, gui_text, 1, 0, 1) \
    X(APP_API_GUI_WAIT, gui_wait, 0, 0, 0)

#define PRISM_APPLICATION_ID(id, name, arity, arguments, result) id,
enum {
    PRISM_APPLICATION_CALLS(PRISM_APPLICATION_ID)
    PRISM_GUI_CALLS(PRISM_APPLICATION_ID)
    APP_API_CALL_COUNT
};
#undef PRISM_APPLICATION_ID

int application_text_valid(const char* text, uint32_t length);
int32_t application_data_load(const char* package, char* text);
int32_t application_data_save(const char* package, const char* text, uint32_t length);

#endif
