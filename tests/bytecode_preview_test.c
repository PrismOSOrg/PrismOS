#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "host_pmm_stub.h"

#include "apps/app_format.h"
#include "apps/application_api.h"
#include "apps/app_manager.h"
#include "apps/bytecode_vm.h"
#include "commands/command.h"
#include "debug/log.h"
#include "display/console.h"
#include "filesystem/vfs.h"
#include "input/keyboard.h"

#define UNEXPECTED() assert(!"preview must not use console or OS I/O")

static int packaged, have_record, have_directory, reject_replace;
static char record[1024], console[128];
static uint32_t record_size, console_size, now_ms, ticks;

uint32_t system_uptime_ms(void) { return now_ms; }
void app_manager_driver_tick(void) { assert(packaged); ticks++; }
int app_manager_driver_service_call(uint32_t id, int32_t op, int32_t a, int32_t b) {
    (void)id; (void)op; (void)a; (void)b; UNEXPECTED(); return -1;
}
int app_manager_driver_service_find(int32_t type) { (void)type; UNEXPECTED(); return -1; }
void command_execute(const char* line) { (void)line; UNEXPECTED(); }
void console_draw_pixel(int x, int y, VGA_Color c) { (void)x; (void)y; (void)c; UNEXPECTED(); }
int console_get_x(void) { UNEXPECTED(); return -1; }
int console_get_y(void) { UNEXPECTED(); return -1; }
void console_set_cursor(int x, int y) { (void)x; (void)y; UNEXPECTED(); }
void console_set_cursor_visible(int yes) { assert(yes && packaged); }
void console_set_fg_color(VGA_Color c) { (void)c; UNEXPECTED(); }
void console_write_char(char c) {
    assert(packaged && console_size + 1U < sizeof(console));
    console[console_size++] = c;
    console[console_size] = '\0';
}
void console_write(const char* text) { while (*text != '\0') console_write_char(*text++); }
void console_writeln(const char* text) { console_write(text); console_write_char('\n'); }
void console_write_uint(unsigned int n) {
    char text[11];
    snprintf(text, sizeof(text), "%u", n);
    console_write(text);
}
int keyboard_key_pressed(char c) { (void)c; UNEXPECTED(); return 0; }
KeyEvent keyboard_read_event(void) { UNEXPECTED(); return (KeyEvent){0}; }
KeyEvent keyboard_poll_event(void) { UNEXPECTED(); return (KeyEvent){0}; }
int vfs_read_file(const char* path, char* out, uint32_t capacity, uint32_t* size) {
    (void)path; (void)out; (void)capacity; (void)size; UNEXPECTED(); return -1;
}
int vfs_write_file(const char* path, const char* text, uint32_t size, int append) {
    (void)path; (void)text; (void)size; (void)append; UNEXPECTED(); return -1;
}
int vfs_path_is_dir(const char* path, int* out) {
    assert(packaged && !strcmp(path, "/DATA/DEMO/APPDATA"));
    *out = have_directory;
    return have_directory ? 0 : -1;
}
int vfs_mkdir(const char* path) {
    assert(packaged && !strcmp(path, "/DATA/DEMO/APPDATA") && !have_directory);
    have_directory = 1;
    return 0;
}
int vfs_read_file_segment(const char* path, uint32_t offset, char* out,
    uint32_t capacity, uint32_t* size, uint32_t* total) {
    assert(packaged && !strcmp(path, "/DATA/DEMO/APPDATA/PROGRAM.DAT") && offset == 0U);
    if (!have_record) return -1;
    *total = record_size;
    *size = record_size < capacity ? record_size : capacity;
    memcpy(out, record, *size);
    return 0;
}
int vfs_replace_file(const char* path, const char* text, uint32_t size, int overwrite) {
    assert(packaged && have_directory && !strcmp(path, "/DATA/DEMO/APPDATA/PROGRAM.DAT"));
    if (have_record && !overwrite) return 1;
    if (reject_replace) return -1;
    assert(size <= sizeof(record));
    memcpy(record, text, size);
    record_size = size;
    have_record = 1;
    return 0;
}
void log_write(const char* level, const char* path, int line, const char* message) {
    (void)level; (void)path; (void)line; (void)message;
}

static uint8_t image[BCVM_GUI_IMAGE_MAX];
static uint32_t size;
static BcvmPreview preview;

static void make_image(const uint8_t* code, uint32_t length, const char* data, uint32_t data_size,
    uint8_t version, uint8_t api) {
    assert(BCVM_IMAGE_HEADER_SIZE + length + data_size <= sizeof(image));
    memset(image, 0, sizeof(image));
    memcpy(image, "BCVM", 4U);
    image[4] = version;
    image[6] = api;
    for (uint32_t i = 0; i < 4U; i++) {
        image[8U + i] = (uint8_t)(length >> (i * 8U));
        image[12U + i] = (uint8_t)(data_size >> (i * 8U));
    }
    memcpy(image + BCVM_IMAGE_HEADER_SIZE, code, length);
    memcpy(image + BCVM_IMAGE_HEADER_SIZE + length, data, data_size);
    size = BCVM_IMAGE_HEADER_SIZE + length + data_size;
}

static void start(const uint8_t* code, uint32_t length, const char* data, uint32_t data_size) {
    make_image(code, length, data, data_size, BCVM_VERSION, 0U);
    bytecode_vm_preview_slice(image, size, &preview, 0, 0);
}

static void resume(const BcvmPreviewInput* input) {
    bytecode_vm_preview_slice(image, size, &preview, input, 1);
}

static void applications(void) {
    const uint8_t timing[] = {BCVM_OP_APPLICATION, APP_API_YIELD, BCVM_OP_POP,
        BCVM_OP_APPLICATION, APP_API_ELAPSED, BCVM_OP_RET};
    make_image(timing, sizeof(timing), "", 0U, BCVM_APPLICATION_VERSION, PRISM_APPLICATION_API);
    now_ms = UINT32_MAX - 9U;
    bytecode_vm_preview_slice(image, size, &preview, 0, 0);
    assert(preview.state == BCVM_PREVIEW_RUNNING);
    now_ms = 20U;
    resume(0);
    assert(preview.state == BCVM_PREVIEW_EXITED && preview.exit_code == 30);
    packaged = 1;
    assert(bytecode_vm_run(image, size, "/DATA/DEMO/PROGRAM.APP") == 0);
    assert(ticks == 1U && strstr(console, "exited with code 0") != 0);
    console_size = 0U;
    packaged = 0;
    image[6] = 99U;
    bytecode_vm_preview_slice(image, size, &preview, 0, 0);
    assert(preview.state == BCVM_PREVIEW_API_VERSION);

    const uint8_t save[] = {BCVM_OP_PUSH_I32, 3, 0, 0, 0,
        BCVM_OP_APPLICATION, APP_API_SAVE, BCVM_OP_RET};
    make_image(save, sizeof(save), "Ada", 3U, BCVM_APPLICATION_VERSION, PRISM_APPLICATION_API);
    bytecode_vm_preview_slice(image, size, &preview, 0, 0);
    assert(preview.state == BCVM_PREVIEW_EXITED && preview.exit_code == PRISM_APP_UNAVAILABLE);
    packaged = 1;
    assert(bytecode_vm_run(image, size, "/DATA/DEMO/PROGRAM.APP") == 0);
    assert(have_record && strstr(console, "exited with code 3") != 0);
    assert(application_data_save("/DATA/DEMO/../PROGRAM.APP", "Bob", 3U) == PRISM_APP_UNAVAILABLE);
    assert(application_data_save("/DATA/DEMO/PROGRAM.APP", "\x01", 1U) == PRISM_APP_INVALID);
    assert(application_data_save("/DATA/DEMO/PROGRAM.APP", "", PRISM_APPLICATION_TEXT_MAX + 1U) == PRISM_APP_LIMIT);
    reject_replace = 1;
    assert(application_data_save("/DATA/DEMO/PROGRAM.APP", "Bob", 3U) == PRISM_APP_STORAGE_ERROR);
    reject_replace = 0;
    const uint8_t load[] = {BCVM_OP_APPLICATION, APP_API_LOAD, BCVM_OP_POP,
        BCVM_OP_APPLICATION, APP_API_TEXT, BCVM_OP_PRINT_STR_VAL, BCVM_OP_HALT};
    make_image(load, sizeof(load), "", 0U, BCVM_APPLICATION_VERSION, PRISM_APPLICATION_API);
    console_size = 0U;
    assert(bytecode_vm_run(image, size, "/DATA/DEMO/PROGRAM.APP") == 0);
    assert(!strncmp(console, "Ada\nApplication exited with code 0", 34));
    memcpy(record, "unrelated", 9U);
    record_size = 9U;
    assert(application_data_save("/DATA/DEMO/PROGRAM.APP", "Bob", 3U) == PRISM_APP_STORAGE_ERROR);
    assert(record_size == 9U && !memcmp(record, "unrelated", record_size));

    const uint8_t raw_file[] = {BCVM_OP_FILE_READ};
    make_image(raw_file, sizeof(raw_file), "", 0U, BCVM_APPLICATION_VERSION, PRISM_APPLICATION_API);
    assert(bytecode_vm_run(image, size, "/DATA/DEMO/PROGRAM.APP") == -1);
    packaged = 0;

    const uint8_t write[] = {BCVM_OP_PUSH_I32, 1, 0, 0, 0,
        BCVM_OP_APPLICATION, APP_API_WRITE, BCVM_OP_RET};
    make_image(write, sizeof(write), "\x01", 1U, BCVM_APPLICATION_VERSION, PRISM_APPLICATION_API);
    bytecode_vm_preview_slice(image, size, &preview, 0, 0);
    assert(preview.state == BCVM_PREVIEW_EXITED && preview.exit_code == PRISM_APP_INVALID && preview.length == 0U);
    image[4] = BCVM_VERSION;
    bytecode_vm_preview_slice(image, size, &preview, 0, 0);
    assert(preview.state == BCVM_PREVIEW_FAULT);

    const uint8_t flood[] = {BCVM_OP_PRINT_STR, 0, 0, 3, 0, BCVM_OP_JMP, 0, 0, 0, 0};
    make_image(flood, sizeof(flood), "abc", 3U, BCVM_APPLICATION_VERSION, PRISM_APPLICATION_API);
    bytecode_vm_preview_slice(image, size, &preview, 0, 0);
    assert(preview.state == BCVM_PREVIEW_OUTPUT_LIMIT && preview.length == BCVM_PREVIEW_OUTPUT_MAX);
}

static void gui_applications(void) {
    const uint8_t code[] = {
        BCVM_OP_PUSH_I32, 2, 0, 0, 0, BCVM_OP_PUSH_I32, 0, 0, 0, 0,
        BCVM_OP_APPLICATION, APP_API_GUI_INPUT, BCVM_OP_POP,
        BCVM_OP_PUSH_I32, 3, 0, 0, 0, BCVM_OP_PUSH_I32, 2, 0, 0, 0,
        BCVM_OP_APPLICATION, APP_API_GUI_LABEL, BCVM_OP_POP,
        BCVM_OP_APPLICATION, APP_API_GUI_WAIT, BCVM_OP_POP,
        BCVM_OP_PUSH_I32, 3, 0, 0, 0, BCVM_OP_PUSH_I32, 2, 0, 0, 0,
        BCVM_OP_APPLICATION, APP_API_GUI_TEXT, BCVM_OP_APPLICATION, APP_API_GUI_SET, BCVM_OP_POP,
        BCVM_OP_APPLICATION, APP_API_GUI_WAIT, BCVM_OP_RET
    };
    make_image(code, sizeof(code), "Hi", 2U, BCVM_GUI_VERSION, PRISM_APPLICATION_API);
    assert(bytecode_vm_gui_valid_image(image, size));
    assert(!bytecode_vm_gui_valid_image(image, size - 1U));
    ApplicationGui first = {0}, second = {0};
    bytecode_vm_gui_slice(0U, image, size, 0, &first, 0);
    bytecode_vm_gui_slice(1U, image, size, 0, &second, 0);
    assert(first.waiting && second.waiting && first.scene.count == 2U);
    assert(!strcmp(application_gui_text(&first, 3), "Hi"));
    const GuiEvent type = {GUI_EVENT_KEY, 0U, KEY_EVENT_CHARACTER, 'Z', KEY_MOD_SHIFT};
    const GuiEvent enter = {GUI_EVENT_KEY, 0U, KEY_EVENT_ENTER, 0, 0U};
    assert(application_gui_event(&first, &type) == 0);
    assert(application_gui_event(&first, &enter) == 0);
    bytecode_vm_gui_slice(0U, image, size, 0, &first, 1);
    assert(first.waiting && first.count == 0U && !strcmp(application_gui_text(&first, 3), "Z"));
    assert(second.waiting && !strcmp(application_gui_text(&second, 3), "Hi"));
    assert(application_gui_event(&first, &enter) == 0);
    bytecode_vm_gui_slice(0U, image, size, 0, &first, 1);
    assert(first.state == BCVM_PREVIEW_EXITED && first.exit_code == 2);
    bytecode_vm_gui_discard(1U);

    ApplicationGui many[8] = {0};
    for (uint32_t i = 0U; i < 8U; i++) {
        bytecode_vm_gui_slice(i + 10U, image, size, 0, &many[i], 0);
        assert(many[i].waiting && !strcmp(application_gui_text(&many[i], 3), "Hi"));
    }
    assert(application_gui_event(&many[7], &type) == 0);
    assert(application_gui_event(&many[7], &enter) == 0);
    bytecode_vm_gui_slice(17U, image, size, 0, &many[7], 1);
    assert(!strcmp(application_gui_text(&many[7], 3), "Z"));
    assert(!strcmp(application_gui_text(&many[0], 3), "Hi"));
    for (uint32_t i = 0U; i < 8U; i++) bytecode_vm_gui_discard(i + 10U);
    pmm_fail_after = 0;
    ApplicationGui failed = {0};
    bytecode_vm_gui_slice(20U, image, size, 0, &failed, 0);
    assert(failed.state == BCVM_PREVIEW_FAULT);
    pmm_fail_after = -1;

    assert(application_gui_set(&second, APP_API_GUI_BUTTON, 2, "duplicate", 9U) == PRISM_APP_INVALID);
    assert(application_gui_set(&second, APP_API_GUI_BUTTON, 5, "Done", 4U) == 0);
    const GuiEvent click = {GUI_EVENT_CLICK, 5U, 0, 0, 0U};
    for (uint32_t i = 0U; i < APP_GUI_EVENTS; i++) assert(application_gui_event(&second, &click) == 0);
    assert(application_gui_event(&second, &click) != 0);
    for (uint32_t i = 0U; i < APP_GUI_EVENTS; i++) assert(application_gui_next(&second) == 5);
    assert(application_gui_next(&second) == 0);

    const uint8_t forged[] = {BCVM_OP_READ_TEXT, BCVM_OP_RET};
    make_image(forged, sizeof(forged), "", 0U, BCVM_GUI_VERSION, PRISM_APPLICATION_API);
    first = (ApplicationGui){0};
    bytecode_vm_gui_slice(0U, image, size, 0, &first, 0);
    assert(first.state == BCVM_PREVIEW_UNSUPPORTED);
    bytecode_vm_preview_slice(image, size, &preview, 0, 0);
    assert(preview.state == BCVM_PREVIEW_UNSUPPORTED);

    const uint8_t loop[] = {BCVM_OP_JMP, 0, 0, 0, 0};
    make_image(loop, sizeof(loop), "", 0U, BCVM_GUI_VERSION, PRISM_APPLICATION_API);
    first = (ApplicationGui){0};
    for (uint32_t i = 0U; i < 100U && first.state == BCVM_PREVIEW_RUNNING; i++)
        bytecode_vm_gui_slice(0U, image, size, 0, &first, i != 0U);
    assert(first.state == BCVM_PREVIEW_STEP_LIMIT);
}

static uint8_t program[8192];
static uint32_t used;
static void emit(uint8_t byte) { assert(used < sizeof(program)); program[used++] = byte; }
static void word(uint32_t value) { for (uint32_t i = 0; i < 4U; i++) emit((uint8_t)(value >> (8U * i))); }
static void push(uint32_t value) { emit(BCVM_OP_PUSH_I32); word(value); }
static void local(uint8_t op, uint16_t index) { emit(op); emit((uint8_t)index); emit((uint8_t)(index >> 8)); }
static void object(uint8_t id, uint8_t fields) { emit(BCVM_OP_OBJ_NEW); emit(id); emit(fields); }
static void field(uint8_t op, uint8_t index) { emit(op); emit(index); }
static void array(uint16_t length) { emit(BCVM_OP_ARR_NEW); emit((uint8_t)length); emit((uint8_t)(length >> 8)); }
static void churn(uint32_t count) {
    for (uint32_t i = 0; i < count; i++) { object(3U, 1U); emit(BCVM_OP_POP); }
}
static void finish_preview(int32_t value) {
    start(program, used, "", 0U);
    while (preview.state == BCVM_PREVIEW_RUNNING) resume(0);
    assert(preview.state == BCVM_PREVIEW_EXITED && preview.exit_code == value);
}
static void fault_preview(void) {
    start(program, used, "", 0U);
    while (preview.state == BCVM_PREVIEW_RUNNING) resume(0);
    assert(preview.state == BCVM_PREVIEW_FAULT);
}

static void managed_objects(void) {
    /* A caller's array keeps a cyclic object graph alive during callee allocation. */
    used = 0U;
    emit(BCVM_OP_ARR_NEW); emit(1); emit(0); local(BCVM_OP_STORE_LOCAL, 0);
    object(1, 1); local(BCVM_OP_STORE_LOCAL, 1);
    object(32, 1); local(BCVM_OP_STORE_LOCAL, 2);
    local(BCVM_OP_LOAD_LOCAL, 1); local(BCVM_OP_LOAD_LOCAL, 2); field(BCVM_OP_OBJ_SET, 0);
    local(BCVM_OP_LOAD_LOCAL, 2); local(BCVM_OP_LOAD_LOCAL, 1); field(BCVM_OP_OBJ_SET, 0);
    local(BCVM_OP_LOAD_LOCAL, 0); push(0); local(BCVM_OP_LOAD_LOCAL, 1); emit(BCVM_OP_ARR_SET);
    push(0); local(BCVM_OP_STORE_LOCAL, 1); push(0); local(BCVM_OP_STORE_LOCAL, 2);
    emit(BCVM_OP_CALL); uint32_t call_target = used; word(0);
    emit(BCVM_OP_POP);
    local(BCVM_OP_LOAD_LOCAL, 0); push(0); emit(BCVM_OP_ARR_GET);
    field(BCVM_OP_OBJ_GET, 0); emit(BCVM_OP_OBJ_CLASS); emit(BCVM_OP_RET);
    uint32_t sub = used;
    for (uint32_t i = 0; i < 4U; i++) program[call_target + i] = (uint8_t)(sub >> (8U * i));
    churn(300); push(0); emit(BCVM_OP_RET);
    finish_preview(32);

    /* Unreachable cycles are reclaimed; an encoded stale handle cannot alias a reuse. */
    used = 0U;
    object(4, 1); local(BCVM_OP_STORE_LOCAL, 0);
    object(5, 1); local(BCVM_OP_STORE_LOCAL, 1);
    local(BCVM_OP_LOAD_LOCAL, 0); local(BCVM_OP_LOAD_LOCAL, 1); field(BCVM_OP_OBJ_SET, 0);
    local(BCVM_OP_LOAD_LOCAL, 1); local(BCVM_OP_LOAD_LOCAL, 0); field(BCVM_OP_OBJ_SET, 0);
    local(BCVM_OP_LOAD_LOCAL, 0); push(0x40000000U); emit(BCVM_OP_BIT_XOR); local(BCVM_OP_STORE_LOCAL, 2);
    push(0); local(BCVM_OP_STORE_LOCAL, 0); push(0); local(BCVM_OP_STORE_LOCAL, 1);
    churn(300);
    local(BCVM_OP_LOAD_LOCAL, 2); push(0x40000000U); emit(BCVM_OP_BIT_XOR);
    emit(BCVM_OP_OBJ_CLASS); emit(BCVM_OP_RET);
    fault_preview();

    used = 0U; churn(500); push(9); emit(BCVM_OP_RET); finish_preview(9);
    used = 0U; object(17, 16); churn(300); emit(BCVM_OP_OBJ_CLASS); emit(BCVM_OP_RET); finish_preview(17);
    used = 0U; object(1, 16); field(BCVM_OP_OBJ_GET, 15); emit(BCVM_OP_RET); finish_preview(0);
    used = 0U;
    emit(BCVM_OP_ARR_NEW); emit(8); emit(0); emit(BCVM_OP_POP);
    emit(BCVM_OP_ARR_NEW); emit(8); emit(0); local(BCVM_OP_STORE_LOCAL, 0);
    local(BCVM_OP_LOAD_LOCAL, 0); push(7); object(27, 0); emit(BCVM_OP_ARR_SET);
    for (uint32_t i = 0; i < 150U; i++) {
        emit(BCVM_OP_ARR_NEW); emit(8); emit(0); emit(BCVM_OP_POP);
    }
    local(BCVM_OP_LOAD_LOCAL, 0); push(7); emit(BCVM_OP_ARR_GET);
    emit(BCVM_OP_OBJ_CLASS); emit(BCVM_OP_RET); finish_preview(27);
    used = 0U;
    for (uint16_t i = 0; i < 129U; i++) { object(1, 0); local(BCVM_OP_STORE_LOCAL, i); }
    fault_preview();

    used = 0U; push(0); emit(BCVM_OP_OBJ_CLASS); fault_preview();
    used = 0U; push(1); field(BCVM_OP_OBJ_GET, 0); fault_preview();
    used = 0U; object(1, 1); push(7); field(BCVM_OP_OBJ_SET, 1); fault_preview();
    used = 0U; object(1, 0); field(BCVM_OP_OBJ_GET, 0); fault_preview();
    used = 0U; object(0, 0); fault_preview();
    used = 0U; object(33, 0); fault_preview();
    used = 0U; object(1, 17); fault_preview();
    used = 0U; emit(BCVM_OP_OBJ_NEW); emit(1); fault_preview();
    used = 0U; emit(BCVM_OP_OBJ_GET); fault_preview();
    used = 0U; emit(BCVM_OP_OBJ_SET); fault_preview();
    used = 0U; emit(BCVM_OP_OBJ_CLASS); fault_preview();
    used = 0U; object(1, 0); emit(BCVM_OP_STR_LEN); fault_preview();
    used = 0U; emit(BCVM_OP_TRAP); fault_preview();
}

static void managed_strings(void) {
    used = 0U;
    object(1, 1); local(BCVM_OP_STORE_LOCAL, 0);
    local(BCVM_OP_LOAD_LOCAL, 0); emit(BCVM_OP_READ_TEXT); field(BCVM_OP_OBJ_SET, 0);
    for (uint32_t i = 0; i < 80U; i++) { emit(BCVM_OP_READ_TEXT); emit(BCVM_OP_POP); }
    local(BCVM_OP_LOAD_LOCAL, 0); field(BCVM_OP_OBJ_GET, 0); push(4);
    emit(BCVM_OP_STR_EQ); emit(BCVM_OP_RET);
    start(program, used, "kept", 4U);
    const BcvmPreviewInput first = {4U, "kept"};
    const BcvmPreviewInput later = {100U,
        "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"};
    assert(preview.state == BCVM_PREVIEW_TEXT);
    resume(&first);
    for (uint32_t i = 0; i < 80U; i++) {
        assert(preview.state == BCVM_PREVIEW_TEXT);
        resume(&later);
    }
    assert(preview.state == BCVM_PREVIEW_EXITED && preview.exit_code == 1);

    used = 0U;
    emit(BCVM_OP_READ_TEXT); local(BCVM_OP_STATIC_SET, 0);
    for (uint32_t i = 0; i < 80U; i++) { emit(BCVM_OP_READ_TEXT); emit(BCVM_OP_POP); }
    local(BCVM_OP_STATIC_GET, 0); push(4);
    emit(BCVM_OP_STR_EQ); emit(BCVM_OP_RET);
    start(program, used, "kept", 4U);
    resume(&first);
    for (uint32_t i = 0; i < 80U; i++) {
        assert(preview.state == BCVM_PREVIEW_TEXT);
        resume(&later);
    }
    assert(preview.state == BCVM_PREVIEW_EXITED && preview.exit_code == 1);

    /* Local, array and stack roots survive compaction independently. */
    used = 0U;
    emit(BCVM_OP_READ_TEXT); local(BCVM_OP_STORE_LOCAL, 0);
    emit(BCVM_OP_ARR_NEW); emit(1); emit(0); local(BCVM_OP_STORE_LOCAL, 1);
    local(BCVM_OP_LOAD_LOCAL, 1); push(0); emit(BCVM_OP_READ_TEXT); emit(BCVM_OP_ARR_SET);
    emit(BCVM_OP_READ_TEXT);
    for (uint32_t i = 0; i < 80U; i++) { emit(BCVM_OP_READ_TEXT); emit(BCVM_OP_POP); }
    push(0x00080004U); emit(BCVM_OP_STR_EQ);
    local(BCVM_OP_LOAD_LOCAL, 0); push(4); emit(BCVM_OP_STR_EQ); emit(BCVM_OP_BIT_AND);
    local(BCVM_OP_LOAD_LOCAL, 1); push(0); emit(BCVM_OP_ARR_GET);
    push(0x00040004U); emit(BCVM_OP_STR_EQ); emit(BCVM_OP_BIT_AND); emit(BCVM_OP_RET);
    start(program, used, "keepsafehold", 12U);
    const BcvmPreviewInput keep = {4U, "keep"}, safe = {4U, "safe"}, hold = {4U, "hold"};
    resume(&keep); resume(&safe); resume(&hold);
    for (uint32_t i = 0; i < 80U; i++) {
        assert(preview.state == BCVM_PREVIEW_TEXT);
        resume(&later);
    }
    assert(preview.state == BCVM_PREVIEW_EXITED && preview.exit_code == 1);

    used = 0U;
    for (uint16_t i = 0; i < 65U; i++) {
        emit(BCVM_OP_READ_TEXT); local(BCVM_OP_STORE_LOCAL, i);
    }
    start(program, used, "", 0U);
    for (uint32_t i = 0; i < 64U; i++) {
        assert(preview.state == BCVM_PREVIEW_TEXT);
        resume(&first);
    }
    assert(preview.state == BCVM_PREVIEW_TEXT);
    resume(&first);
    assert(preview.state == BCVM_PREVIEW_FAULT);

    used = 0U;
    for (uint16_t i = 0; i < 41U; i++) {
        emit(BCVM_OP_READ_TEXT); local(BCVM_OP_STORE_LOCAL, i);
    }
    start(program, used, "", 0U);
    for (uint32_t i = 0; i < 40U; i++) {
        assert(preview.state == BCVM_PREVIEW_TEXT);
        resume(&later);
    }
    assert(preview.state == BCVM_PREVIEW_TEXT);
    resume(&later);
    assert(preview.state == BCVM_PREVIEW_FAULT);
}

static void managed_array_graphs(void) {
    used = 0U;
    array(1); emit(BCVM_OP_POP);
    object(6, 1); local(BCVM_OP_STORE_LOCAL, 0);
    array(1); local(BCVM_OP_STORE_LOCAL, 1);
    object(7, 1); local(BCVM_OP_STORE_LOCAL, 2);
    local(BCVM_OP_LOAD_LOCAL, 0); local(BCVM_OP_LOAD_LOCAL, 1); field(BCVM_OP_OBJ_SET, 0);
    local(BCVM_OP_LOAD_LOCAL, 1); push(0); local(BCVM_OP_LOAD_LOCAL, 2); emit(BCVM_OP_ARR_SET);
    local(BCVM_OP_LOAD_LOCAL, 2); local(BCVM_OP_LOAD_LOCAL, 0); field(BCVM_OP_OBJ_SET, 0);
    push(0); local(BCVM_OP_STORE_LOCAL, 1); push(0); local(BCVM_OP_STORE_LOCAL, 2);
    for (uint32_t i = 0; i < 150U; i++) { array(1); emit(BCVM_OP_POP); }
    array(1000); emit(BCVM_OP_POP); array(1000); emit(BCVM_OP_POP);
    churn(200);
    local(BCVM_OP_LOAD_LOCAL, 0); field(BCVM_OP_OBJ_GET, 0); push(0); emit(BCVM_OP_ARR_GET);
    field(BCVM_OP_OBJ_GET, 0); emit(BCVM_OP_OBJ_CLASS); emit(BCVM_OP_RET);
    finish_preview(6);

    used = 0U;
    array(1); emit(BCVM_OP_POP);
    object(6, 1); local(BCVM_OP_STORE_LOCAL, 0);
    array(1); local(BCVM_OP_STORE_LOCAL, 1);
    local(BCVM_OP_LOAD_LOCAL, 0); local(BCVM_OP_LOAD_LOCAL, 1); field(BCVM_OP_OBJ_SET, 0);
    local(BCVM_OP_LOAD_LOCAL, 1); push(0); local(BCVM_OP_LOAD_LOCAL, 0); emit(BCVM_OP_ARR_SET);
    local(BCVM_OP_LOAD_LOCAL, 0); push(0x40000000U); emit(BCVM_OP_BIT_XOR); local(BCVM_OP_STORE_LOCAL, 2);
    push(0); local(BCVM_OP_STORE_LOCAL, 0); push(0); local(BCVM_OP_STORE_LOCAL, 1);
    churn(300);
    local(BCVM_OP_LOAD_LOCAL, 2); push(0x40000000U); emit(BCVM_OP_BIT_XOR);
    emit(BCVM_OP_OBJ_CLASS); emit(BCVM_OP_RET);
    fault_preview();

    used = 0U; array(600); local(BCVM_OP_STORE_LOCAL, 0); array(425); fault_preview();
    used = 0U;
    for (uint16_t i = 0; i < 65U; i++) { array(1); local(BCVM_OP_STORE_LOCAL, i); }
    fault_preview();
}

static void managed_gui_slots(void) {
    used = 0U;
    object(1, 1); local(BCVM_OP_STORE_LOCAL, 0);
    local(BCVM_OP_LOAD_LOCAL, 0); emit(BCVM_OP_APPLICATION); emit(APP_API_GUI_WAIT);
    field(BCVM_OP_OBJ_SET, 0);
    churn(150);
    emit(BCVM_OP_APPLICATION); emit(APP_API_GUI_WAIT); emit(BCVM_OP_POP);
    local(BCVM_OP_LOAD_LOCAL, 0); field(BCVM_OP_OBJ_GET, 0); emit(BCVM_OP_RET);
    make_image(program, used, "", 0U, BCVM_GUI_VERSION, PRISM_APPLICATION_API);
    ApplicationGui first = {0}, second = {0};
    bytecode_vm_gui_slice(0, image, size, 0, &first, 0);
    bytecode_vm_gui_slice(1, image, size, 0, &second, 0);
    assert(first.waiting && second.waiting);
    first.events[0] = 11; first.count = 1;
    second.events[0] = 22; second.count = 1;
    bytecode_vm_gui_slice(0, image, size, 0, &first, 1);
    bytecode_vm_gui_slice(1, image, size, 0, &second, 1);
    assert(first.waiting && second.waiting);
    first.events[first.head] = 1; first.count = 1;
    second.events[second.head] = 1; second.count = 1;
    bytecode_vm_gui_slice(0, image, size, 0, &first, 1);
    bytecode_vm_gui_slice(1, image, size, 0, &second, 1);
    assert(first.state == BCVM_PREVIEW_EXITED && first.exit_code == 11);
    assert(second.state == BCVM_PREVIEW_EXITED && second.exit_code == 22);
}

static void static_storage_faults(void) {
    used = 0U; emit(BCVM_OP_STATIC_GET); fault_preview();
    used = 0U; local(BCVM_OP_STATIC_GET, BCVM_STATIC_MAX); fault_preview();
    used = 0U; local(BCVM_OP_STATIC_SET, 0); fault_preview();
    used = 0U; push(1); local(BCVM_OP_STATIC_SET, BCVM_STATIC_MAX); fault_preview();
    used = 0U; local(BCVM_OP_STATIC_GET, BCVM_STATIC_MAX - 1U); emit(BCVM_OP_RET); finish_preview(0);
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
    applications();
    gui_applications();
    managed_objects();
    managed_array_graphs();
    managed_strings();
    managed_gui_slots();
    static_storage_faults();
    puts("PrismCC preview tests passed");
    return 0;
}
