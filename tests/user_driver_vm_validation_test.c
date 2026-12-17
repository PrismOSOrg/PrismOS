#define _GNU_SOURCE
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include "apps/prismcc_runtime.h"

/* Exercise the actual verifier and interpreter without entering ring 3. */
#include "../src/apps/user_driver_vm.c"

static uint8_t program[8192];
static uint32_t used;
static uint8_t* image;
static user_vm_state_t* first;
static user_vm_state_t* second;
static uint32_t compiled_size;

static const char* driver_source =
        "interface IValue<T> { T Value { get; } }"
        "class Counter<T> : IValue<T> { private T n; public Counter(T n) { this.n = n; }"
        " public virtual T Value { get { return this.n; } } }"
        "class More : Counter<int> { public More() : base(19) { }"
        " public override int Value { get { return base.Value + 2; } } }"
        "int driver_init() { return 0; } void driver_poll() { }"
        "void driver_shutdown() { } int main() { IValue<int> c = new More(); return c.Value; }";

int vfs_read_file(const char* path, char* out, uint32_t capacity, uint32_t* length) {
    size_t size = strlen(driver_source);
    if (strcmp(path, "/TEST.C") != 0 || size >= capacity) return -1;
    memcpy(out, driver_source, size + 1U);
    *length = (uint32_t)size;
    return 0;
}

int vfs_read_file_segment(const char* path, uint32_t offset, char* out, uint32_t capacity,
    uint32_t* length, uint32_t* total) {
    if (offset != 0U || vfs_read_file(path, out, capacity, length) != 0) return -1;
    *total = *length;
    return 0;
}

int vfs_normalize_path(const char* cwd, const char* input, char* out, uint32_t capacity) {
    return snprintf(out, capacity, "%s/%s", cwd, input) < (int)capacity ? 0 : -1;
}

int vfs_write_file(const char* path, const char* data, uint32_t length, int append) {
    if (strcmp(path, "/TEST.PDR") != 0 || append || length <= PRISM_APP_HEADER_SIZE
        || length - PRISM_APP_HEADER_SIZE >= 0x100000U) return -1;
    compiled_size = length - PRISM_APP_HEADER_SIZE;
    memcpy(image, data + PRISM_APP_HEADER_SIZE, compiled_size);
    return 0;
}

int vfs_replace_file(const char* path, const char* data, uint32_t length, int overwrite) {
    (void)overwrite;
    return vfs_write_file(path, data, length, 0);
}

void log_write(const char* level, const char* file, int line, const char* message) {
    (void)level; (void)file; (void)line; (void)message;
}

static void emit(uint8_t value) { assert(used < sizeof(program)); program[used++] = value; }
static void word(uint32_t value) { for (uint32_t i = 0; i < 4U; i++) emit((uint8_t)(value >> (i * 8U))); }
static void push(uint32_t value) { emit(BCVM_OP_PUSH_I32); word(value); }
static void local(uint8_t op, uint16_t index) { emit(op); emit((uint8_t)index); emit((uint8_t)(index >> 8)); }
static void object(uint8_t id, uint8_t fields) { emit(BCVM_OP_OBJ_NEW); emit(id); emit(fields); }
static void field(uint8_t op, uint8_t index) { emit(op); emit(index); }
static void array(uint16_t length) { emit(BCVM_OP_ARR_NEW); emit((uint8_t)length); emit((uint8_t)(length >> 8)); }
static void churn(uint32_t count) {
    for (uint32_t i = 0; i < count; i++) { object(3U, 1U); emit(BCVM_OP_POP); }
}
static void write_word(uint8_t* bytes, uint32_t value) {
    for (uint32_t i = 0; i < 4U; i++) bytes[i] = (uint8_t)(value >> (8U * i));
}
static uint32_t make_image(const char* data, uint32_t data_size) {
    assert(used != 0U && used + BCVM_IMAGE_HEADER_SIZE + data_size < 0x100000U);
    memset(image, 0, BCVM_IMAGE_HEADER_SIZE);
    memcpy(image, "BCVM", 4U);
    image[4] = BCVM_VERSION;
    write_word(image + 8U, used);
    write_word(image + 12U, data_size);
    memcpy(image + BCVM_IMAGE_HEADER_SIZE, program, used);
    memcpy(image + BCVM_IMAGE_HEADER_SIZE + used, data, data_size);
    return BCVM_IMAGE_HEADER_SIZE + used + data_size;
}
static user_vm_launch_t launch(user_vm_state_t* state, uint32_t size) {
    return (user_vm_launch_t){
        .image_address = (uint32_t)(uintptr_t)image, .image_size = size,
        .entry_offset = 0xFFFFFFFFU, .state_address = (uint32_t)(uintptr_t)state,
        .step_budget = 64U
    };
}
static int finish(user_vm_launch_t* call) {
    int result;
    do {
        result = uvm_run(call);
        call->resume = 1U;
    } while (result == BCVM_DRIVER_SLICE_YIELDED);
    return result;
}
static int execute(user_vm_state_t* state, const char* data, uint32_t data_size) {
    uint32_t size = make_image(data, data_size);
    assert(validate_driver_image(image, size) == 0);
    user_vm_launch_t call = launch(state, size);
    return finish(&call);
}
static void expect(int32_t value) {
    assert(execute(first, "", 0U) == 0);
    assert(first->return_value == value);
}
static void fault(void) { assert(execute(first, "", 0U) == BCVM_DRIVER_SLICE_FAILED); }

static void verifier(void) {
    used = 0U; object(32, 16); field(BCVM_OP_OBJ_GET, 15);
    field(BCVM_OP_OBJ_SET, 0); emit(BCVM_OP_OBJ_CLASS); emit(BCVM_OP_TRAP);
    uint32_t size = make_image("", 0U);
    assert(validate_driver_image(image, size) == 0);
    used = 0U; emit(BCVM_OP_OBJ_NEW); emit(1); size = make_image("", 0U);
    assert(validate_driver_image(image, size) != 0);
    used = 0U; emit(BCVM_OP_OBJ_GET); size = make_image("", 0U);
    assert(validate_driver_image(image, size) != 0);
    used = 0U; emit(BCVM_OP_OBJ_SET); size = make_image("", 0U);
    assert(validate_driver_image(image, size) != 0);
    used = 0U; object(0, 0); size = make_image("", 0U);
    assert(validate_driver_image(image, size) != 0);
    used = 0U; object(33, 0); size = make_image("", 0U);
    assert(validate_driver_image(image, size) != 0);
    used = 0U; object(1, 17); size = make_image("", 0U);
    assert(validate_driver_image(image, size) != 0);
    used = 0U; field(BCVM_OP_OBJ_GET, 16); size = make_image("", 0U);
    assert(validate_driver_image(image, size) != 0);
    used = 0U; field(BCVM_OP_OBJ_SET, 255); size = make_image("", 0U);
    assert(validate_driver_image(image, size) != 0);
    used = 0U; local(BCVM_OP_STATIC_GET, 0); size = make_image("", 0U);
    assert(validate_driver_image(image, size) != 0);
}

static void objects(void) {
    used = 0U;
    emit(BCVM_OP_ARR_NEW); emit(1); emit(0); local(BCVM_OP_STORE_LOCAL, 0);
    object(1, 1); local(BCVM_OP_STORE_LOCAL, 1);
    object(32, 1); local(BCVM_OP_STORE_LOCAL, 2);
    local(BCVM_OP_LOAD_LOCAL, 1); local(BCVM_OP_LOAD_LOCAL, 2); field(BCVM_OP_OBJ_SET, 0);
    local(BCVM_OP_LOAD_LOCAL, 2); local(BCVM_OP_LOAD_LOCAL, 1); field(BCVM_OP_OBJ_SET, 0);
    local(BCVM_OP_LOAD_LOCAL, 0); push(0); local(BCVM_OP_LOAD_LOCAL, 1); emit(BCVM_OP_ARR_SET);
    push(0); local(BCVM_OP_STORE_LOCAL, 1); push(0); local(BCVM_OP_STORE_LOCAL, 2);
    emit(BCVM_OP_CALL); uint32_t target = used; word(0);
    emit(BCVM_OP_POP); local(BCVM_OP_LOAD_LOCAL, 0); push(0); emit(BCVM_OP_ARR_GET);
    field(BCVM_OP_OBJ_GET, 0); emit(BCVM_OP_OBJ_CLASS); emit(BCVM_OP_RET);
    write_word(program + target, used); churn(300); push(0); emit(BCVM_OP_RET);
    expect(32);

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
    fault();
    used = 0U; object(17, 16); churn(300); emit(BCVM_OP_OBJ_CLASS); emit(BCVM_OP_RET); expect(17);
    used = 0U; object(1, 16); field(BCVM_OP_OBJ_GET, 15); emit(BCVM_OP_RET); expect(0);
    used = 0U; churn(500); push(9); emit(BCVM_OP_RET); expect(9);
    used = 0U;
    for (uint16_t i = 0; i < 129U; i++) { object(1, 0); local(BCVM_OP_STORE_LOCAL, i); }
    fault();
    used = 0U; push(0); emit(BCVM_OP_OBJ_CLASS); fault();
    used = 0U; push(1); field(BCVM_OP_OBJ_GET, 0); fault();
    used = 0U; object(1, 1); push(7); field(BCVM_OP_OBJ_SET, 1); fault();
    used = 0U; object(1, 0); field(BCVM_OP_OBJ_GET, 0); fault();
    used = 0U; emit(BCVM_OP_OBJ_CLASS); fault();
    used = 0U; emit(BCVM_OP_TRAP); fault();
    used = 0U; object(1, 0); emit(BCVM_OP_STR_LEN); fault();
    /* A jump into an immediate bypasses linear validation, not runtime checks. */
    used = 0U; object(1, 1); emit(BCVM_OP_JMP); word(9);
    emit(BCVM_OP_PUSH_I32); emit(BCVM_OP_OBJ_GET); emit(16); emit(0); emit(0); emit(BCVM_OP_RET);
    fault();

    used = 0U; object(1, 0); emit(BCVM_OP_RET);
    assert(execute(first, "", 0U) == 0);
    uint32_t old = (uint32_t)first->return_value;
    assert(execute(first, "", 0U) == 0);
    assert(old != (uint32_t)first->return_value && uvm_object_slot(first, old) < 0);
    old = (uint32_t)first->return_value;
    reset_runtime_state(first);
    assert(execute(first, "", 0U) == 0);
    assert(old != (uint32_t)first->return_value && uvm_object_slot(first, old) < 0);

    memset(second, 0, sizeof(*second));
    second->object_generation[0] = USER_VM_GENERATION_MAX - 1U;
    uint32_t retired, replacement;
    assert(uvm_new_object(second, 1, 0, &retired) == 0);
    uvm_collect(second);
    assert(second->object_generation[0] == USER_VM_GENERATION_MAX);
    assert(uvm_new_object(second, 1, 0, &replacement) == 0);
    assert((replacement & 0xFFU) != 0U && uvm_object_slot(second, retired) < 0);
}

static void arrays(void) {
    used = 0U;
    emit(BCVM_OP_ARR_NEW); emit(8); emit(0); emit(BCVM_OP_POP);
    emit(BCVM_OP_ARR_NEW); emit(8); emit(0); local(BCVM_OP_STORE_LOCAL, 0);
    local(BCVM_OP_LOAD_LOCAL, 0); push(7); object(27, 0); emit(BCVM_OP_ARR_SET);
    for (uint32_t i = 0; i < 150U; i++) {
        emit(BCVM_OP_ARR_NEW); emit(8); emit(0); emit(BCVM_OP_POP);
    }
    local(BCVM_OP_LOAD_LOCAL, 0); push(7); emit(BCVM_OP_ARR_GET);
    emit(BCVM_OP_OBJ_CLASS); emit(BCVM_OP_RET); expect(27);
    used = 0U;
    for (uint16_t i = 0U; i < 65U; i++) {
        emit(BCVM_OP_ARR_NEW); emit(1); emit(0); local(BCVM_OP_STORE_LOCAL, i);
    }
    fault();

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
    expect(6);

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
    fault();
    used = 0U; array(600); local(BCVM_OP_STORE_LOCAL, 0); array(425); fault();
}

static void strings(void) {
    memset(first, 0, sizeof(*first));
    used = 0U;
    object(1, 1); local(BCVM_OP_STORE_LOCAL, 0);
    local(BCVM_OP_LOAD_LOCAL, 0); push(0x80000000U); field(BCVM_OP_OBJ_SET, 0);
    push(0x80000001U); local(BCVM_OP_STORE_LOCAL, 1);
    emit(BCVM_OP_ARR_NEW); emit(1); emit(0); local(BCVM_OP_STORE_LOCAL, 2);
    local(BCVM_OP_LOAD_LOCAL, 2); push(0); push(0x80000002U); emit(BCVM_OP_ARR_SET);
    push(0x80000003U); churn(300);
    push(0x000C0004U); emit(BCVM_OP_STR_EQ);
    local(BCVM_OP_LOAD_LOCAL, 1); push(0x00040004U); emit(BCVM_OP_STR_EQ); emit(BCVM_OP_BIT_AND);
    local(BCVM_OP_LOAD_LOCAL, 2); push(0); emit(BCVM_OP_ARR_GET);
    push(0x00080004U); emit(BCVM_OP_STR_EQ); emit(BCVM_OP_BIT_AND);
    local(BCVM_OP_LOAD_LOCAL, 0); field(BCVM_OP_OBJ_GET, 0);
    push(4); emit(BCVM_OP_STR_EQ); emit(BCVM_OP_BIT_AND); emit(BCVM_OP_RET);
    uint32_t size = make_image("AAAABBBBCCCCDDDD", 16U);
    assert(validate_driver_image(image, size) == 0);
    user_vm_launch_t call = launch(first, size);
    call.step_budget = 1U;
    assert(uvm_run(&call) == BCVM_DRIVER_SLICE_YIELDED);
    memcpy(first->heap_string_data, "trashAAAABBBBCCCCDDDD", 21U);
    first->heap_string_used[4] = 1U; first->heap_string_length[4] = 5U;
    for (uint32_t i = 0; i < 4U; i++) {
        first->heap_string_used[i] = 1U;
        first->heap_string_offset[i] = (uint16_t)(5U + 4U * i);
        first->heap_string_length[i] = 4U;
    }
    first->heap_next_offset = 21U;
    call.resume = 1U; call.step_budget = 64U;
    assert(finish(&call) == 0 && first->return_value == 1);
    assert(first->heap_string_used[4] == 0U && first->heap_string_offset[0] == 0U);
}

static void independent_states(void) {
    memset(first, 0, sizeof(*first)); memset(second, 0, sizeof(*second));
    used = 0U; object(1, 1); local(BCVM_OP_STORE_LOCAL, 0);
    local(BCVM_OP_LOAD_LOCAL, 0); local(BCVM_OP_LOAD_LOCAL, 1); field(BCVM_OP_OBJ_SET, 0);
    churn(150); local(BCVM_OP_LOAD_LOCAL, 0); field(BCVM_OP_OBJ_GET, 0); emit(BCVM_OP_RET);
    uint32_t size = make_image("", 0U);
    user_vm_launch_t a = launch(first, size), b = launch(second, size);
    a.argument_count = b.argument_count = 2U;
    a.arguments[1] = 11; b.arguments[1] = 22;
    a.step_budget = b.step_budget = 64U;
    assert(uvm_run(&a) == BCVM_DRIVER_SLICE_YIELDED);
    assert(uvm_run(&b) == BCVM_DRIVER_SLICE_YIELDED);
    a.resume = b.resume = 1U;
    assert(finish(&a) == 0 && first->return_value == 11);
    assert(finish(&b) == 0 && second->return_value == 22);
}

static void compiled_class_driver(void) {
    char error[128];
    assert(prismcc_compile_file("/TEST.C", "/TEST.PDR", error, sizeof(error)) == 0);
    assert(validate_driver_image(image, compiled_size) == 0);
    user_vm_launch_t call = launch(first, compiled_size);
    assert(finish(&call) == 0 && first->return_value == 21);
    driver_source = "class C { public static int N; }"
        "int driver_init() { return 0; } void driver_poll() { }"
        "void driver_shutdown() { } int main() { return 0; }";
    assert(prismcc_compile_file("/TEST.C", "/TEST.PDR", error, sizeof(error)) != 0);
    assert(strstr(error, "static storage is unavailable") != 0);
    driver_source = "class C { public static int N { get; set; } }"
        "int driver_init() { return 0; } void driver_poll() { }"
        "void driver_shutdown() { } int main() { return 0; }";
    assert(prismcc_compile_file("/TEST.C", "/TEST.PDR", error, sizeof(error)) != 0);
    assert(strstr(error, "static storage is unavailable") != 0);
    driver_source = "class C { public static int Double(int n) { return n * 2; } }"
        "int driver_init() { return 0; } void driver_poll() { }"
        "void driver_shutdown() { } int main() { return C.Double(9); }";
    assert(prismcc_compile_file("/TEST.C", "/TEST.PDR", error, sizeof(error)) == 0);
    assert(validate_driver_image(image, compiled_size) == 0);
    call = launch(first, compiled_size);
    assert(finish(&call) == 0 && first->return_value == 18);
}

int main(void) {
    void* memory = mmap((void*)(uintptr_t)PAGING_USER_BASE, PAGING_USER_SIZE,
        PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    assert(memory == (void*)(uintptr_t)PAGING_USER_BASE);
    image = memory;
    first = (user_vm_state_t*)((uint8_t*)memory + 0x100000U);
    second = (user_vm_state_t*)((uint8_t*)memory + 0x200000U);
    verifier(); objects(); arrays(); strings(); independent_states(); compiled_class_driver();
    assert(munmap(memory, PAGING_USER_SIZE) == 0);
    puts("Isolated driver verifier and runtime tests passed");
    return 0;
}
