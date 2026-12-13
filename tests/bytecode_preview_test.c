#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "apps/app_format.h"
#include "apps/app_manager.h"
#include "apps/bytecode_vm.h"
#include "commands/command.h"
#include "debug/log.h"
#include "display/console.h"
#include "filesystem/vfs.h"
#include "input/keyboard.h"

#define UNEXPECTED() assert(!"preview must not use console or OS I/O")

void app_manager_driver_tick(void) { UNEXPECTED(); }
int app_manager_driver_service_call(uint32_t id, int32_t op, int32_t a, int32_t b) {
    (void)id; (void)op; (void)a; (void)b; UNEXPECTED(); return -1;
}
int app_manager_driver_service_find(int32_t type) { (void)type; UNEXPECTED(); return -1; }
void command_execute(const char* line) { (void)line; UNEXPECTED(); }
void console_draw_pixel(int x, int y, VGA_Color c) { (void)x; (void)y; (void)c; UNEXPECTED(); }
int console_get_x(void) { UNEXPECTED(); return -1; }
int console_get_y(void) { UNEXPECTED(); return -1; }
void console_set_cursor(int x, int y) { (void)x; (void)y; UNEXPECTED(); }
void console_set_cursor_visible(int yes) { (void)yes; UNEXPECTED(); }
void console_set_fg_color(VGA_Color c) { (void)c; UNEXPECTED(); }
void console_write_char(char c) { (void)c; UNEXPECTED(); }
void console_write_uint(unsigned int n) { (void)n; UNEXPECTED(); }
int keyboard_key_pressed(char c) { (void)c; UNEXPECTED(); return 0; }
KeyEvent keyboard_read_event(void) { UNEXPECTED(); return (KeyEvent){0}; }
KeyEvent keyboard_poll_event(void) { UNEXPECTED(); return (KeyEvent){0}; }
int vfs_read_file(const char* path, char* out, uint32_t capacity, uint32_t* size) {
    (void)path; (void)out; (void)capacity; (void)size; UNEXPECTED(); return -1;
}
int vfs_write_file(const char* path, const char* text, uint32_t size, int append) {
    (void)path; (void)text; (void)size; (void)append; UNEXPECTED(); return -1;
}
int vfs_path_is_dir(const char* path, int* out) { (void)path; (void)out; UNEXPECTED(); return -1; }
void log_write(const char* level, const char* path, int line, const char* message) {
    (void)level; (void)path; (void)line; (void)message;
}

static uint8_t image[BCVM_IMAGE_HEADER_SIZE + 64U];
static uint32_t size;
static BcvmPreview preview;

static void start(const uint8_t* code, uint32_t length, const char* data, uint32_t data_size) {
    assert(BCVM_IMAGE_HEADER_SIZE + length + data_size <= sizeof(image));
    memset(image, 0, sizeof(image));
    memcpy(image, "BCVM", 4U);
    image[4] = BCVM_VERSION;
    image[8] = (uint8_t)length;
    image[12] = (uint8_t)data_size;
    memcpy(image + BCVM_IMAGE_HEADER_SIZE, code, length);
    memcpy(image + BCVM_IMAGE_HEADER_SIZE + length, data, data_size);
    size = BCVM_IMAGE_HEADER_SIZE + length + data_size;
    bytecode_vm_preview_slice(image, size, &preview, 0, 0);
}

static void resume(const BcvmPreviewInput* input) {
    bytecode_vm_preview_slice(image, size, &preview, input, 1);
}

int main(void) {
    const uint8_t interactive[] = {BCVM_OP_PRINT_STR, 0, 0, 5, 0, BCVM_OP_READ_TEXT,
        BCVM_OP_PRINT_STR_VAL, BCVM_OP_READ_INT, BCVM_OP_RET};
    start(interactive, sizeof(interactive), "Name?", 5U);
    assert(preview.state == BCVM_PREVIEW_TEXT && !strcmp(preview.output, "Name?"));
    const BcvmPreviewInput name = {3U, "Ada"};
    resume(&name);
    assert(preview.state == BCVM_PREVIEW_INTEGER && !strcmp(preview.output, "Name?Ada\nAda"));
    const BcvmPreviewInput too_big = {10U, "2147483648"}, integer = {11U, "-2147483648"};
    assert(!bytecode_vm_preview_input_valid(preview.state, &too_big));
    resume(&integer);
    assert(preview.state == BCVM_PREVIEW_EXITED && preview.exit_code == INT32_MIN);

    const uint8_t forbidden[] = {BCVM_OP_FILE_READ};
    start(forbidden, sizeof(forbidden), "", 0U);
    assert(preview.state == BCVM_PREVIEW_UNSUPPORTED);

    const uint8_t fault[] = {BCVM_OP_PUSH_I32, 1, 0, 0, 0, BCVM_OP_PUSH_I32, 0, 0, 0, 0, BCVM_OP_DIV};
    start(fault, sizeof(fault), "", 0U);
    assert(preview.state == BCVM_PREVIEW_FAULT);

    const uint8_t loop[] = {BCVM_OP_PRINT_STR, 0, 0, 3, 0, BCVM_OP_JMP, 0, 0, 0, 0};
    start(loop, sizeof(loop), "abc", 3U);
    assert(preview.state == BCVM_PREVIEW_RUNNING && preview.truncated
        && preview.length == BCVM_PREVIEW_OUTPUT_MAX && preview.output[preview.length] == '\0');
    for (uint32_t i = 0U; preview.state == BCVM_PREVIEW_RUNNING && i < 100U; i++) resume(0);
    assert(preview.state == BCVM_PREVIEW_STEP_LIMIT);
    puts("PrismCC preview tests passed");
}
