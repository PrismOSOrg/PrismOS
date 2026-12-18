#include "apps/bytecode_vm.h"

#include "apps/app_format.h"
#include "apps/application_api.h"
#include "apps/app_manager.h"
#include "apps/user_driver_vm.h"
#include "debug/log.h"
#include "display/console.h"
#include "drivers/driver_api.h"
#include "filesystem/vfs.h"
#include "input/keyboard.h"
#include "interrupts/interrupts.h"
#include "memory/paging.h"
#include "memory/pmm.h"
#include "commands/command.h"

#define BCVM_STACK_MAX 256U
#define BCVM_LOCALS_MAX 512U
#define BCVM_CALL_DEPTH_MAX 32U
#define BCVM_MAX_STEPS 200000U
#define BCVM_PREVIEW_SLICE_STEPS 4096U
#define BCVM_INPUT_MAX 127U
#define BCVM_HEAP_STRING_MAX 64U
#define BCVM_HEAP_STRING_BYTES 4096U
#define BCVM_HEAP_ARRAY_MAX 64U
#define BCVM_HEAP_ARRAY_CELLS 1024U
#define BCVM_HEAP_OBJECT_MAX 128U
#define BCVM_OBJECT_FIELDS_MAX 16U
#define VM_HANDLE_GENERATION_MAX 0x3FFFFFU
#define BCVM_FILE_PATH_MAX 128U
#define BCVM_FILE_TEXT_MAX 2048U
#define BCVM_FLOAT_SCALE 1000

typedef struct {
    char input_buffer[BCVM_INPUT_MAX + 1U];
    uint16_t input_length;
    char heap_string_data[BCVM_HEAP_STRING_BYTES];
    uint16_t heap_string_offset[BCVM_HEAP_STRING_MAX];
    uint16_t heap_string_length[BCVM_HEAP_STRING_MAX];
    uint8_t heap_string_used[BCVM_HEAP_STRING_MAX];
    uint32_t heap_string_generation[BCVM_HEAP_STRING_MAX];
    uint16_t heap_next_offset;
    int32_t heap_array_data[BCVM_HEAP_ARRAY_CELLS];
    uint16_t heap_array_offset[BCVM_HEAP_ARRAY_MAX];
    uint16_t heap_array_length[BCVM_HEAP_ARRAY_MAX];
    uint8_t heap_array_used[BCVM_HEAP_ARRAY_MAX];
    uint16_t heap_array_next_offset;
    int32_t object_fields[BCVM_HEAP_OBJECT_MAX][BCVM_OBJECT_FIELDS_MAX];
    uint32_t object_generation[BCVM_HEAP_OBJECT_MAX];
    uint8_t object_class[BCVM_HEAP_OBJECT_MAX];
    uint8_t object_field_count[BCVM_HEAP_OBJECT_MAX];
    int32_t stack[BCVM_STACK_MAX];
    int32_t locals[BCVM_CALL_DEPTH_MAX + 1U][BCVM_LOCALS_MAX];
    int32_t statics[BCVM_STATIC_MAX];
    uint32_t call_return_pc[BCVM_CALL_DEPTH_MAX];
    char file_path_buffer[BCVM_FILE_PATH_MAX];
    char file_text_buffer[BCVM_FILE_TEXT_MAX + 1U];
    uint32_t pc;
    uint32_t sp;
    uint32_t call_depth;
    uint32_t steps;
    uint32_t entry_offset;
    uint32_t started_ms, output_remaining, data_calls;
    uint16_t data_length;
    uint8_t application, output_limit;
    int32_t return_value;
    uint8_t stop_requested;
    const uint8_t* image;
    uint32_t image_size;
    uint8_t active_call;
} BytecodeVmContext;

static BytecodeVmContext app_vm_context;
static BytecodeVmContext preview_vm_context;
typedef struct GuiVmContext {
    uint32_t slot;
    BytecodeVmContext context;
    struct GuiVmContext* next;
} GuiVmContext;

static GuiVmContext* gui_vm_contexts;
static BytecodeVmContext* active_vm_context;

#define vm_input_buffer (active_vm_context->input_buffer)
#define vm_input_length (active_vm_context->input_length)
#define vm_heap_string_data (active_vm_context->heap_string_data)
#define vm_heap_string_offset (active_vm_context->heap_string_offset)
#define vm_heap_string_length (active_vm_context->heap_string_length)
#define vm_heap_string_used (active_vm_context->heap_string_used)
#define vm_heap_next_offset (active_vm_context->heap_next_offset)
#define vm_heap_array_data (active_vm_context->heap_array_data)
#define vm_heap_array_offset (active_vm_context->heap_array_offset)
#define vm_heap_array_length (active_vm_context->heap_array_length)
#define vm_heap_array_used (active_vm_context->heap_array_used)
#define vm_heap_array_next_offset (active_vm_context->heap_array_next_offset)
#define vm_stack (active_vm_context->stack)
#define vm_locals (active_vm_context->locals)
#define vm_call_return_pc (active_vm_context->call_return_pc)
#define vm_file_path_buffer (active_vm_context->file_path_buffer)
#define vm_file_text_buffer (active_vm_context->file_text_buffer)

#define VM_HANDLE_TAG_MASK 0xC0000000U
#define VM_STRING_DESC_HEAP_MASK 0x80000000U
#define VM_OBJECT_HANDLE_TAG 0xC0000000U

static int vm_system_command_allowed(const char* command, uint16_t length) {
    uint16_t first_end = 0;
    const char* allowed[] = {"help", "drive", "partitions", "net", "pwd", "ls"};
    int matched = 0;

    while (first_end < length && command[first_end] != ' ') {
        if (command[first_end] == ';' || command[first_end] == '|'
            || command[first_end] == '&' || command[first_end] == '>'
            || command[first_end] == '<' || command[first_end] == '`') {
            return 0;
        }
        first_end++;
    }

    if (first_end == 0U) {
        return 0;
    }

    for (uint32_t i = 0; i < sizeof(allowed) / sizeof(allowed[0]); i++) {
        uint32_t allowed_length = 0;
        while (allowed[i][allowed_length] != '\0') {
            allowed_length++;
        }
        if (allowed_length == first_end) {
            matched = 1;
            for (uint16_t j = 0; j < first_end; j++) {
                if (command[j] != allowed[i][j]) {
                    matched = 0;
                    break;
                }
            }
            if (matched) {
                break;
            }
        }
    }

    if (!matched) {
        return 0;
    }

    for (uint16_t i = first_end; i < length; i++) {
        char c = command[i];
        if (c == ';' || c == '|' || c == '&' || c == '>'
            || c == '<' || c == '`') {
            return 0;
        }
    }
    return 1;
}

static uint32_t vm_make_heap_string_descriptor(uint8_t slot) {
    return VM_STRING_DESC_HEAP_MASK | (active_vm_context->heap_string_generation[slot] << 8) | slot;
}

static int vm_resolve_string_descriptor(uint32_t descriptor,
    const uint8_t* data,
    const bcvm_image_header_t* header,
    const char** out_ptr,
    uint16_t* out_length) {
    if ((descriptor & VM_HANDLE_TAG_MASK) == VM_STRING_DESC_HEAP_MASK) {
        uint8_t slot = (uint8_t)(descriptor & 0xFFU);
        if (slot >= BCVM_HEAP_STRING_MAX || vm_heap_string_used[slot] == 0U
            || descriptor != vm_make_heap_string_descriptor(slot)) {
            return -1;
        }

        *out_ptr = &vm_heap_string_data[vm_heap_string_offset[slot]];
        *out_length = vm_heap_string_length[slot];
        return 0;
    }

    if ((descriptor & VM_STRING_DESC_HEAP_MASK) != 0U) return -1;
    {
        uint16_t offset = (uint16_t)((descriptor >> 16) & 0x7FFFU);
        uint16_t length = (uint16_t)(descriptor & 0xFFFFU);
        if ((uint32_t)offset + (uint32_t)length > header->data_size) {
            return -1;
        }

        *out_ptr = (const char*)&data[offset];
        *out_length = length;
    }

    return 0;
}

static int vm_object_slot(uint32_t handle) {
    uint32_t slot = handle & 0xFFU;
    BytecodeVmContext* vm = active_vm_context;
    if ((handle & VM_HANDLE_TAG_MASK) != VM_OBJECT_HANDLE_TAG
        || slot >= BCVM_HEAP_OBJECT_MAX || vm->object_class[slot] == 0U
        || ((handle >> 8) & VM_HANDLE_GENERATION_MAX) != vm->object_generation[slot])
        return -1;
    return (int)slot;
}

/* Values are untagged: integers that look like handles conservatively retain them. */
static void vm_mark_value(uint32_t value, uint8_t* objects, uint8_t* strings, uint8_t* arrays) {
    BytecodeVmContext* vm = active_vm_context;
    int slot = vm_object_slot(value);
    if (slot >= 0) objects[slot] = 1U;
    if ((value & VM_HANDLE_TAG_MASK) == VM_STRING_DESC_HEAP_MASK) {
        uint32_t index = value & 0xFFU;
        if (index < BCVM_HEAP_STRING_MAX && vm->heap_string_used[index]
            && value == vm_make_heap_string_descriptor((uint8_t)index)) strings[index] = 1U;
    }
    if (value < BCVM_HEAP_ARRAY_MAX && vm->heap_array_used[value]) arrays[value] = 1U;
}

static void vm_collect(void) {
    BytecodeVmContext* vm = active_vm_context;
    uint8_t objects[BCVM_HEAP_OBJECT_MAX] = {0};
    uint8_t scanned[BCVM_HEAP_OBJECT_MAX] = {0};
    uint8_t strings[BCVM_HEAP_STRING_MAX] = {0};
    uint8_t arrays[BCVM_HEAP_ARRAY_MAX] = {0};
    uint8_t array_scanned[BCVM_HEAP_ARRAY_MAX] = {0};
    uint8_t copied[BCVM_HEAP_ARRAY_MAX] = {0};
    uint32_t offset;

    for (uint32_t i = 0; i < vm->sp; i++)
        vm_mark_value((uint32_t)vm->stack[i], objects, strings, arrays);
    for (uint32_t frame = 0; frame <= vm->call_depth; frame++)
        for (uint32_t i = 0; i < BCVM_LOCALS_MAX; i++)
            vm_mark_value((uint32_t)vm->locals[frame][i], objects, strings, arrays);
    for (uint32_t i = 0U; i < BCVM_STATIC_MAX; i++)
        vm_mark_value((uint32_t)vm->statics[i], objects, strings, arrays);
    for (;;) {
        uint32_t i;
        for (i = 0; i < BCVM_HEAP_OBJECT_MAX; i++)
            if (objects[i] && !scanned[i]) break;
        if (i != BCVM_HEAP_OBJECT_MAX) {
            scanned[i] = 1U;
            for (uint32_t j = 0; j < vm->object_field_count[i]; j++)
                vm_mark_value((uint32_t)vm->object_fields[i][j], objects, strings, arrays);
            continue;
        }
        for (i = 0; i < BCVM_HEAP_ARRAY_MAX; i++)
            if (arrays[i] && !array_scanned[i]) break;
        if (i == BCVM_HEAP_ARRAY_MAX) break;
        array_scanned[i] = 1U;
        for (uint32_t j = 0; j < vm->heap_array_length[i]; j++)
            vm_mark_value((uint32_t)vm->heap_array_data[vm->heap_array_offset[i] + j],
                objects, strings, arrays);
    }

    for (uint32_t i = 0; i < BCVM_HEAP_OBJECT_MAX; i++) {
        if (vm->object_class[i] && !objects[i]) {
            vm->object_class[i] = 0U;
            if (vm->object_generation[i] < VM_HANDLE_GENERATION_MAX)
                vm->object_generation[i]++;
        }
    }
    for (uint32_t i = 0; i < BCVM_HEAP_STRING_MAX; i++) {
        if (vm->heap_string_used[i] && !strings[i]) {
            vm->heap_string_used[i] = 0U;
            if (vm->heap_string_generation[i] < VM_HANDLE_GENERATION_MAX)
                vm->heap_string_generation[i]++;
        }
    }
    for (uint32_t i = 0; i < BCVM_HEAP_ARRAY_MAX; i++)
        if (!arrays[i]) vm->heap_array_used[i] = 0U;

    /* Compact in physical order so moving a block never overwrites another. */
    offset = 0U;
    for (;;) {
        uint32_t slot = BCVM_HEAP_STRING_MAX;
        for (uint32_t i = 0; i < BCVM_HEAP_STRING_MAX; i++)
            if (vm->heap_string_used[i] && !copied[i]
                && (slot == BCVM_HEAP_STRING_MAX
                    || vm->heap_string_offset[i] < vm->heap_string_offset[slot])) slot = i;
        if (slot == BCVM_HEAP_STRING_MAX) break;
        copied[slot] = 1U;
        for (uint32_t j = 0; j < vm->heap_string_length[slot]; j++)
            vm->heap_string_data[offset + j] = vm->heap_string_data[vm->heap_string_offset[slot] + j];
        vm->heap_string_offset[slot] = (uint16_t)offset;
        offset += vm->heap_string_length[slot];
    }
    vm->heap_next_offset = (uint16_t)offset;
    for (uint32_t i = 0; i < BCVM_HEAP_ARRAY_MAX; i++) copied[i] = 0U;
    offset = 0U;
    for (;;) {
        uint32_t slot = BCVM_HEAP_ARRAY_MAX;
        for (uint32_t i = 0; i < BCVM_HEAP_ARRAY_MAX; i++)
            if (vm->heap_array_used[i] && !copied[i]
                && (slot == BCVM_HEAP_ARRAY_MAX
                    || vm->heap_array_offset[i] < vm->heap_array_offset[slot])) slot = i;
        if (slot == BCVM_HEAP_ARRAY_MAX) break;
        copied[slot] = 1U;
        for (uint32_t j = 0; j < vm->heap_array_length[slot]; j++)
            vm->heap_array_data[offset + j] = vm->heap_array_data[vm->heap_array_offset[slot] + j];
        vm->heap_array_offset[slot] = (uint16_t)offset;
        offset += vm->heap_array_length[slot];
    }
    vm->heap_array_next_offset = (uint16_t)offset;
}

static int vm_store_heap_string(const char* source, uint16_t length, uint32_t* out_descriptor) {
    uint32_t slot;

    if (length > BCVM_HEAP_STRING_BYTES) {
        return -1;
    }

    for (slot = 0; slot < BCVM_HEAP_STRING_MAX; slot++)
        if (!vm_heap_string_used[slot]
            && active_vm_context->heap_string_generation[slot] < VM_HANDLE_GENERATION_MAX) break;
    if (slot == BCVM_HEAP_STRING_MAX || vm_heap_next_offset + length > BCVM_HEAP_STRING_BYTES) {
        vm_collect();
        for (slot = 0; slot < BCVM_HEAP_STRING_MAX; slot++)
            if (!vm_heap_string_used[slot]
                && active_vm_context->heap_string_generation[slot] < VM_HANDLE_GENERATION_MAX) break;
        if (slot == BCVM_HEAP_STRING_MAX || vm_heap_next_offset + length > BCVM_HEAP_STRING_BYTES)
            return -1;
    }
    vm_heap_string_offset[slot] = vm_heap_next_offset;
    vm_heap_string_length[slot] = length;
    vm_heap_string_used[slot] = 1U;

    for (uint16_t i = 0; i < length; i++) {
        vm_heap_string_data[vm_heap_next_offset + i] = source[i];
    }

    vm_heap_next_offset = (uint16_t)(vm_heap_next_offset + length);
    *out_descriptor = vm_make_heap_string_descriptor((uint8_t)slot);
    return 0;
}

static int vm_copy_string_descriptor_to_buffer(uint32_t descriptor,
    const uint8_t* data,
    const bcvm_image_header_t* header,
    char* out,
    uint32_t out_capacity) {
    const char* ptr;
    uint16_t length;

    if (out == 0 || out_capacity == 0U) {
        return -1;
    }

    if (vm_resolve_string_descriptor(descriptor, data, header, &ptr, &length) != 0) {
        return -1;
    }

    if ((uint32_t)length + 1U > out_capacity) {
        return -1;
    }

    for (uint16_t i = 0; i < length; i++) {
        out[i] = ptr[i];
    }
    out[length] = '\0';
    return 0;
}

static int vm_create_object(uint8_t class_id, uint8_t field_count, uint32_t* out_handle) {
    BytecodeVmContext* vm = active_vm_context;
    uint32_t slot;
    if (class_id == 0U || class_id > 32U || field_count > BCVM_OBJECT_FIELDS_MAX) return -1;
    for (slot = 0; slot < BCVM_HEAP_OBJECT_MAX; slot++)
        if (!vm->object_class[slot] && vm->object_generation[slot] < VM_HANDLE_GENERATION_MAX) break;
    if (slot == BCVM_HEAP_OBJECT_MAX) {
        vm_collect();
        for (slot = 0; slot < BCVM_HEAP_OBJECT_MAX; slot++)
            if (!vm->object_class[slot] && vm->object_generation[slot] < VM_HANDLE_GENERATION_MAX) break;
        if (slot == BCVM_HEAP_OBJECT_MAX) return -1;
    }
    vm->object_class[slot] = class_id;
    vm->object_field_count[slot] = field_count;
    for (uint32_t i = 0; i < field_count; i++) vm->object_fields[slot][i] = 0;
    *out_handle = VM_OBJECT_HANDLE_TAG | (vm->object_generation[slot] << 8) | slot;
    return 0;
}

static int vm_create_array(uint16_t length, uint32_t* out_handle) {
    uint32_t slot;

    if (length == 0U || length > BCVM_HEAP_ARRAY_CELLS) {
        return -1;
    }

    for (slot = 0; slot < BCVM_HEAP_ARRAY_MAX && vm_heap_array_used[slot]; slot++);
    if (slot == BCVM_HEAP_ARRAY_MAX
        || (uint32_t)vm_heap_array_next_offset + length > BCVM_HEAP_ARRAY_CELLS) {
        vm_collect();
        for (slot = 0; slot < BCVM_HEAP_ARRAY_MAX && vm_heap_array_used[slot]; slot++);
        if (slot == BCVM_HEAP_ARRAY_MAX
            || (uint32_t)vm_heap_array_next_offset + length > BCVM_HEAP_ARRAY_CELLS) return -1;
    }
    vm_heap_array_offset[slot] = vm_heap_array_next_offset;
    vm_heap_array_length[slot] = length;
    vm_heap_array_used[slot] = 1U;

    for (uint16_t i = 0; i < length; i++) {
        vm_heap_array_data[vm_heap_array_next_offset + i] = 0;
    }

    vm_heap_array_next_offset = (uint16_t)(vm_heap_array_next_offset + length);
    *out_handle = (uint32_t)slot;
    return 0;
}

static int vm_get_array_value(uint32_t handle, int32_t index, int32_t* out_value) {
    uint16_t offset;
    uint16_t length;

    if (handle >= BCVM_HEAP_ARRAY_MAX || vm_heap_array_used[handle] == 0U || index < 0) {
        return -1;
    }

    offset = vm_heap_array_offset[handle];
    length = vm_heap_array_length[handle];
    if ((uint32_t)index >= length) {
        return -1;
    }

    *out_value = vm_heap_array_data[offset + (uint16_t)index];
    return 0;
}

static int vm_set_array_value(uint32_t handle, int32_t index, int32_t value) {
    uint16_t offset;
    uint16_t length;

    if (handle >= BCVM_HEAP_ARRAY_MAX || vm_heap_array_used[handle] == 0U || index < 0) {
        return -1;
    }

    offset = vm_heap_array_offset[handle];
    length = vm_heap_array_length[handle];
    if ((uint32_t)index >= length) {
        return -1;
    }

    vm_heap_array_data[offset + (uint16_t)index] = value;
    return 0;
}

static uint16_t read_u16le(const uint8_t* source) {
    return (uint16_t)(source[0] | ((uint16_t)source[1] << 8));
}

static uint32_t read_u32le(const uint8_t* source) {
    return (uint32_t)source[0]
        | ((uint32_t)source[1] << 8)
        | ((uint32_t)source[2] << 16)
        | ((uint32_t)source[3] << 24);
}

static int32_t read_i32le(const uint8_t* source) {
    return (int32_t)read_u32le(source);
}

static void vm_put(BcvmPreview* preview, char c) {
    if (active_vm_context->application) {
        if (active_vm_context->output_remaining == 0U) {
            active_vm_context->output_limit = 1U;
            return;
        }
        active_vm_context->output_remaining--;
    }
    if (preview == 0) {
        console_write_char(c);
    } else if (preview->length < BCVM_PREVIEW_OUTPUT_MAX) {
        if (c == '\r') return;
        preview->output[preview->length++] = c == '\n' ? c
            : c == '\t' ? ' ' : (c >= 32 && c <= 126) ? c : '?';
        preview->output[preview->length] = '\0';
    } else {
        preview->truncated = 1U;
    }
}

static void vm_write(BcvmPreview* preview, const char* text, uint32_t length) {
    for (uint32_t i = 0U; i < length; i++) {
        vm_put(preview, text[i]);
        if (active_vm_context->output_limit || (preview != 0 && preview->truncated)) break;
    }
}

static void vm_write_uint(BcvmPreview* preview, uint32_t value) {
    if (preview == 0 && !active_vm_context->application) {
        console_write_uint(value);
    } else {
        char digits[10];
        uint32_t n = 0U;
        do {
            digits[n++] = (char)('0' + value % 10U);
            value /= 10U;
        } while (value != 0U);
        while (n != 0U) vm_put(preview, digits[--n]);
    }
}

static uint32_t vm_unsigned_magnitude(BcvmPreview* preview, int32_t value) {
    if (value < 0) {
        vm_put(preview, '-');
        return 0U - (uint32_t)value;
    }
    return (uint32_t)value;
}

static void vm_write_int(BcvmPreview* preview, int32_t value) {
    vm_write_uint(preview, vm_unsigned_magnitude(preview, value));
}

static void vm_write_float(BcvmPreview* preview, int32_t value) {
    uint32_t magnitude = vm_unsigned_magnitude(preview, value);
    uint32_t fraction = magnitude % BCVM_FLOAT_SCALE;
    vm_write_uint(preview, magnitude / BCVM_FLOAT_SCALE);
    vm_put(preview, '.');
    if (fraction < 100U) vm_put(preview, '0');
    if (fraction < 10U) vm_put(preview, '0');
    vm_write_uint(preview, fraction);
}

static int preview_parse_int(const BcvmPreviewInput* input, int32_t* value) {
    uint32_t i = input->length != 0U && input->data[0] == '-';
    uint32_t negative = i, result = 0U, limit = (uint32_t)INT32_MAX + negative;
    for (; i < input->length; i++) {
        uint32_t digit = (uint32_t)((unsigned char)input->data[i] - '0');
        if (digit > 9U || result > (limit - digit) / 10U) return 0;
        result = result * 10U + digit;
    }
    *value = (int32_t)(negative ? 0U - result : result);
    return 1;
}

int bytecode_vm_preview_input_valid(uint32_t state, const BcvmPreviewInput* input) {
    int32_t value;
    if (input->length > sizeof(input->data)) return 0;
    if (state == BCVM_PREVIEW_INTEGER) return preview_parse_int(input, &value);
    if (state == BCVM_PREVIEW_KEY)
        return input->length == 1U && (input->data[0] == '\n' || input->data[0] == '\b'
            || (input->data[0] >= 32 && input->data[0] <= 126));
    if (state != BCVM_PREVIEW_TEXT) return 0;
    for (uint32_t i = 0; i < input->length; i++)
        if (input->data[i] < 32 || input->data[i] > 126) return 0;
    return 1;
}

static void vm_erase_last_echoed_char(void) {
    int x = console_get_x();
    int y = console_get_y();

    if (x <= 0) {
        return;
    }

    console_set_cursor(x - 1, y);
    console_write_char(' ');
    console_set_cursor(x - 1, y);
}

static int vm_event_requests_quit(KeyEvent event) {
    return event.type == KEY_EVENT_CHARACTER && event.character == 27;
}

static int vm_poll_quit_request(void) {
    KeyEvent event = keyboard_poll_event();
    if (event.type == KEY_EVENT_NONE) {
        return 0;
    }

    return vm_event_requests_quit(event);
}

static int vm_wait_key_release(char character) {
    while (keyboard_key_pressed(character)) {
        if (keyboard_key_pressed(27)) {
            return 0;
        }
        __asm__ volatile("hlt");
        app_manager_driver_tick();
    }
    return keyboard_key_pressed(27) ? 0 : 1;
}

static int32_t vm_read_int(void) {
    char buffer[32];
    uint32_t length = 0;

    while (1) {
        KeyEvent event = keyboard_read_event();

        if (event.type == KEY_EVENT_ENTER) {
            int32_t value = 0;
            int sign = 1;
            uint32_t i = 0;

            console_write_char('\n');

            if (length == 0U) {
                return 0;
            }

            if (buffer[0] == '-') {
                sign = -1;
                i = 1;
            }

            for (; i < length; i++) {
                value = value * 10 + (int32_t)(buffer[i] - '0');
            }

            return value * sign;
        }

        if (event.type == KEY_EVENT_BACKSPACE) {
            if (length > 0U) {
                length--;
                vm_erase_last_echoed_char();
            }
            continue;
        }

        if (event.type != KEY_EVENT_CHARACTER) {
            continue;
        }

        if (event.character == '-' && length == 0U) {
            buffer[length++] = event.character;
            console_write_char(event.character);
            continue;
        }

        if (event.character >= '0' && event.character <= '9') {
            if (length + 1U < sizeof(buffer)) {
                buffer[length++] = event.character;
                console_write_char(event.character);
            }
        }
    }
}

static int vm_read_text(uint32_t* out_descriptor) {
    vm_input_length = 0;
    vm_input_buffer[0] = '\0';

    while (1) {
        KeyEvent event = keyboard_read_event();

        if (active_vm_context->application && vm_event_requests_quit(event)) return 1;
        if (event.type == KEY_EVENT_ENTER) {
            console_write_char('\n');
            vm_input_buffer[vm_input_length] = '\0';
            return vm_store_heap_string(vm_input_buffer, vm_input_length, out_descriptor);
        }

        if (event.type == KEY_EVENT_BACKSPACE) {
            if (vm_input_length > 0U) {
                vm_input_length--;
                vm_input_buffer[vm_input_length] = '\0';
                vm_erase_last_echoed_char();
            }
            continue;
        }

        if (event.type != KEY_EVENT_CHARACTER) {
            continue;
        }

        if (event.character >= ' ' && event.character <= '~') {
            if (vm_input_length < BCVM_INPUT_MAX) {
                vm_input_buffer[vm_input_length++] = event.character;
                vm_input_buffer[vm_input_length] = '\0';
                console_write_char(event.character);
            }
        }
    }
}

enum { BCVM_HEADER_OK, BCVM_HEADER_INVALID, BCVM_HEADER_UNSUPPORTED };

static int vm_read_header(const uint8_t* image, uint32_t image_size, bcvm_image_header_t* out_header) {
    if (image == 0 || out_header == 0 || image_size < BCVM_IMAGE_HEADER_SIZE) {
        return BCVM_HEADER_INVALID;
    }

    out_header->magic = read_u32le(&image[0]);
    out_header->version = read_u16le(&image[4]);
    out_header->reserved = read_u16le(&image[6]);
    out_header->code_size = read_u32le(&image[8]);
    out_header->data_size = read_u32le(&image[12]);
    out_header->entry_offset = read_u32le(&image[16]);

    if (out_header->magic != BCVM_MAGIC || out_header->version < BCVM_MIN_COMPATIBLE_VERSION) {
        return BCVM_HEADER_INVALID;
    }
    if (out_header->version > BCVM_GUI_VERSION
        || (out_header->version >= BCVM_APPLICATION_VERSION && out_header->reserved != PRISM_APPLICATION_API)) {
        return BCVM_HEADER_UNSUPPORTED;
    }

    if (out_header->code_size > (image_size - BCVM_IMAGE_HEADER_SIZE)) {
        return BCVM_HEADER_INVALID;
    }

    if (out_header->data_size > (image_size - BCVM_IMAGE_HEADER_SIZE - out_header->code_size)) {
        return BCVM_HEADER_INVALID;
    }

    if (out_header->entry_offset >= out_header->code_size) {
        return BCVM_HEADER_INVALID;
    }

    return BCVM_HEADER_OK;
}

int bytecode_vm_gui_valid_image(const uint8_t* image, uint32_t size) {
    bcvm_image_header_t header;
    return vm_read_header(image, size, &header) == BCVM_HEADER_OK
        && header.version == BCVM_GUI_VERSION && header.code_size <= BCVM_CODE_MAX
        && header.data_size <= BCVM_DATA_MAX
        && size == BCVM_IMAGE_HEADER_SIZE + header.code_size + header.data_size;
}

#define APPLICATION_ARITY(id, name, arity, arguments, result) [id] = arity,
static const uint8_t application_arities[] = {
    PRISM_APPLICATION_CALLS(APPLICATION_ARITY)
    PRISM_GUI_CALLS(APPLICATION_ARITY)
};
#undef APPLICATION_ARITY

static int console_opcode(uint8_t operation) {
    switch (operation) {
        case BCVM_OP_PRINT_STR: case BCVM_OP_PRINT_INT: case BCVM_OP_PRINT_NL:
        case BCVM_OP_PRINT_COLOR_STR: case BCVM_OP_PRINT_STR_VAL: case BCVM_OP_PRINT_COLOR_STR_VAL:
        case BCVM_OP_PRINT_CHAR: case BCVM_OP_PRINT_FLOAT: case BCVM_OP_PRINT_INPUT:
        case BCVM_OP_INPUT_LEN: case BCVM_OP_INPUT_EQ: case BCVM_OP_READ_INT:
        case BCVM_OP_READ_TEXT: case BCVM_OP_APP_READ_KEY:
            return 1;
        default: return 0;
    }
}

static int32_t vm_application_call(uint8_t operation, int32_t argument, const uint8_t* data,
    const bcvm_image_header_t* header, const char* package, BcvmPreview* preview, int console) {
    BytecodeVmContext* context = active_vm_context;
    const char* text;
    uint16_t length;
    switch (operation) {
        case APP_API_VERSION: return PRISM_APPLICATION_API;
        case APP_API_YIELD:
            if (console) app_manager_driver_tick();
            return 0;
        case APP_API_ELAPSED: return (int32_t)((system_uptime_ms() - context->started_ms) & INT32_MAX);
        case APP_API_WRITE:
            if (vm_resolve_string_descriptor((uint32_t)argument, data, header, &text, &length) != 0)
                return PRISM_APP_INVALID;
            if (length > PRISM_APPLICATION_TEXT_MAX || length > context->output_remaining)
                return PRISM_APP_LIMIT;
            if (!application_text_valid(text, length)) return PRISM_APP_INVALID;
            vm_write(preview, text, length);
            return length;
        case APP_API_LOAD: {
            context->data_length = 0U;
            if (package == 0) return PRISM_APP_UNAVAILABLE;
            if (context->data_calls == PRISM_APPLICATION_DATA_CALLS) return PRISM_APP_LIMIT;
            context->data_calls++;
            int32_t loaded = application_data_load(package, vm_file_text_buffer);
            if (loaded >= 0) context->data_length = (uint16_t)loaded;
            return loaded;
        }
        case APP_API_SAVE:
            if (package == 0) return PRISM_APP_UNAVAILABLE;
            if (vm_resolve_string_descriptor((uint32_t)argument, data, header, &text, &length) != 0)
                return PRISM_APP_INVALID;
            if (context->data_calls == PRISM_APPLICATION_DATA_CALLS) return PRISM_APP_LIMIT;
            context->data_calls++;
            return application_data_save(package, text, length);
        default: return PRISM_APP_INVALID;
    }
}

static int bytecode_vm_run_context(const uint8_t* image, uint32_t image_size,
    const char* package, BytecodeVmContext* context, uint32_t entry_offset,
    int resume, BcvmPreview* preview, const BcvmPreviewInput* input, ApplicationGui* gui) {
    bcvm_image_header_t header;
    const uint8_t* code;
    const uint8_t* data;
    int32_t* stack;
    int32_t (*locals)[BCVM_LOCALS_MAX];
    uint32_t* call_return_pc;
    uint32_t sp;
    uint32_t call_depth;
    uint32_t pc;
    uint32_t steps;
    uint32_t slice_steps = 0U;
    int fullscreen_enabled = 0;
    int console = preview == 0 && gui == 0;
    uint32_t* state = gui != 0 ? &gui->state : preview != 0 ? &preview->state : 0;

    active_vm_context = context;
    stack = vm_stack;
    locals = vm_locals;
    call_return_pc = vm_call_return_pc;

    int header_status = vm_read_header(image, image_size, &header);
    if (header_status == BCVM_HEADER_UNSUPPORTED) {
        ERROR_LOG("BCVM unsupported image or Application API version");
        if (state != 0) *state = BCVM_PREVIEW_API_VERSION;
        else console_writeln("Unsupported bytecode or Application API version.");
        return -1;
    }
    if (header_status != BCVM_HEADER_OK) {
        ERROR_LOG("BCVM invalid image header");
        return -1;
    }
    if ((header.version == BCVM_GUI_VERSION) != (gui != 0)) {
        ERROR_LOG("BCVM GUI image requires desktop execution");
        if (state != 0) *state = BCVM_PREVIEW_UNSUPPORTED;
        else console_writeln("Launch GUI Applications from the desktop.");
        return -1;
    }

    if (entry_offset == 0xFFFFFFFFU) {
        entry_offset = header.entry_offset;
    }
    if (entry_offset >= header.code_size) {
        return -1;
    }

    if (resume) {
        if (context->active_call == 0U
            || context->image != image
            || context->image_size != image_size
            || context->entry_offset != entry_offset) {
            return -1;
        }
        sp = context->sp;
        call_depth = context->call_depth;
        pc = context->pc;
        steps = context->steps;
    } else {
        vm_input_length = 0U;
        vm_input_buffer[0] = '\0';
        vm_heap_next_offset = 0U;
        vm_heap_array_next_offset = 0U;
        for (uint32_t i = 0U; i < BCVM_HEAP_STRING_MAX; ++i) {
            if (vm_heap_string_used[i] && context->heap_string_generation[i] < VM_HANDLE_GENERATION_MAX)
                context->heap_string_generation[i]++;
            vm_heap_string_used[i] = 0U;
        }
        for (uint32_t i = 0U; i < BCVM_HEAP_ARRAY_MAX; ++i) {
            vm_heap_array_used[i] = 0U;
        }
        for (uint32_t i = 0U; i < BCVM_HEAP_OBJECT_MAX; ++i) {
            if (context->object_class[i] && context->object_generation[i] < VM_HANDLE_GENERATION_MAX)
                context->object_generation[i]++;
            context->object_class[i] = 0U;
        }
        sp = 0U;
        call_depth = 0U;
        pc = entry_offset;
        steps = 0U;
        context->application = header.version >= BCVM_APPLICATION_VERSION;
        if (context->application) context->started_ms = system_uptime_ms();
        context->output_remaining = BCVM_PREVIEW_OUTPUT_MAX;
        context->output_limit = 0U;
        context->data_calls = context->data_length = 0U;
        context->return_value = 0;
        context->stop_requested = 0U;

        {
            volatile int32_t* init_stack = &stack[0];
            volatile int32_t* init_locals = &locals[0][0];
            volatile uint32_t* init_returns = &call_return_pc[0];

            for (uint32_t i = 0U; i < BCVM_STACK_MAX; ++i) {
                init_stack[i] = 0;
            }
            for (uint32_t i = 0U;
                i < (BCVM_CALL_DEPTH_MAX + 1U) * BCVM_LOCALS_MAX; ++i) {
                init_locals[i] = 0;
            }
            for (uint32_t i = 0U; i < BCVM_CALL_DEPTH_MAX; ++i) {
                init_returns[i] = 0U;
            }
            for (uint32_t i = 0U; i < BCVM_STATIC_MAX; ++i) {
                context->statics[i] = 0;
            }
        }
        context->image = image;
        context->image_size = image_size;
        context->entry_offset = entry_offset;
        context->active_call = 1U;
    }

    {
        if (sp > BCVM_STACK_MAX || call_depth > BCVM_CALL_DEPTH_MAX) {
            context->active_call = 0U;
            return -1;
        }
    }

    code = image + BCVM_IMAGE_HEADER_SIZE;
    data = code + header.code_size;

    if (!resume) {
        DEBUG_LOG("BCVM started");
    }

    while (pc < header.code_size) {
        if (context->output_limit) goto output_limit;
        if (!console && slice_steps++ == BCVM_PREVIEW_SLICE_STEPS) goto pause;
        uint8_t opcode = code[pc++];
        steps++;
        context->sp = sp;
        context->call_depth = call_depth;

        if (!fullscreen_enabled && steps >= BCVM_MAX_STEPS) {
            if (state != 0) *state = BCVM_PREVIEW_STEP_LIMIT;
            else if (context->application) console_writeln("Application instruction limit reached.");
            break;
        }

        if (fullscreen_enabled && steps == 0xFFFFFFFFU) {
            steps = 0;
        }

        if (fullscreen_enabled && vm_poll_quit_request()) {
            console_set_cursor_visible(1);
            DEBUG_LOG("BCVM fullscreen quit shortcut triggered");
            return 0;
        }

        if (((preview != 0 || context->application) && bcvm_restricted_opcode(opcode))
            || (gui != 0 && console_opcode(opcode))) {
            if (state != 0) *state = BCVM_PREVIEW_UNSUPPORTED;
            ERROR_LOG("BCVM operation not allowed in restricted execution");
            return -1;
        }
        if (context->application && (opcode == BCVM_OP_READ_INT || opcode == BCVM_OP_APP_SHOULD_QUIT)) {
            ERROR_LOG("BCVM operation not available to Applications");
            if (state != 0) *state = BCVM_PREVIEW_UNSUPPORTED;
            return -1;
        }
        if (preview != 0) {
            switch (opcode) {
                case BCVM_OP_READ_INT: case BCVM_OP_READ_TEXT: case BCVM_OP_APP_READ_KEY:
                    if (input == 0) {
                        preview->state = opcode == BCVM_OP_READ_INT ? BCVM_PREVIEW_INTEGER
                            : opcode == BCVM_OP_READ_TEXT ? BCVM_PREVIEW_TEXT : BCVM_PREVIEW_KEY;
                        pc--;
                        steps--;
                        goto pause;
                    }
                    break;
                default: break;
            }
        }

        switch (opcode) {
            case BCVM_OP_APPLICATION: {
                if (!context->application || pc >= header.code_size) {
                    ERROR_LOG("BCVM invalid Application opcode");
                    return -1;
                }
                uint8_t operation = code[pc++];
                if (operation >= APP_API_CALL_COUNT || (gui == 0 && operation >= APP_API_GUI_TITLE)
                    || (gui != 0 && operation == APP_API_WRITE)) {
                    if (state != 0) *state = BCVM_PREVIEW_UNSUPPORTED;
                    ERROR_LOG("BCVM invalid Application operation for target");
                    return -1;
                }
                uint32_t arity = application_arities[operation];
                if (sp < arity || (arity == 0U && sp >= BCVM_STACK_MAX)) {
                    ERROR_LOG("BCVM Application call stack fault");
                    return -1;
                }
                sp -= arity;
                if (operation == APP_API_GUI_WAIT) {
                    int32_t event = application_gui_next(gui);
                    if (event == 0) {
                        gui->waiting = 1U;
                        pc -= 2U;
                        steps--;
                        goto pause;
                    }
                    steps = 0U;
                    stack[sp++] = event;
                } else if (operation == APP_API_GUI_TEXT || operation == APP_API_TEXT) {
                    uint32_t descriptor;
                    const char* text = operation == APP_API_TEXT ? vm_file_text_buffer
                        : application_gui_text(gui, stack[sp]);
                    if (text == 0) {
                        ERROR_LOG("BCVM gui_text called with an unknown control ID");
                        return -1;
                    }
                    uint16_t length = context->data_length;
                    if (operation == APP_API_GUI_TEXT) {
                        length = 0U;
                        while (text[length] != '\0') length++;
                    }
                    if (vm_store_heap_string(text, length, &descriptor) != 0) {
                        ERROR_LOG("BCVM cannot copy Application text");
                        return -1;
                    }
                    stack[sp++] = (int32_t)descriptor;
                } else if (operation >= APP_API_GUI_TITLE) {
                    const char* text;
                    uint16_t length;
                    int32_t result = PRISM_APP_INVALID;
                    if (vm_resolve_string_descriptor((uint32_t)stack[sp + arity - 1U],
                        data, &header, &text, &length) == 0)
                        result = application_gui_set(gui, operation, arity == 2U ? stack[sp] : 0,
                            text, length);
                    stack[sp++] = result;
                } else {
                    int32_t argument = arity != 0U ? stack[sp] : 0;
                    stack[sp++] = vm_application_call(operation, argument, data, &header, package,
                        preview, console);
                }
                if ((!console && operation == APP_API_YIELD)
                    || (gui != 0 && (operation == APP_API_LOAD || operation == APP_API_SAVE))) goto pause;
                break;
            }
            case BCVM_OP_PUSH_I32: {
                if (pc + 4U > header.code_size || sp >= BCVM_STACK_MAX) {
                    ERROR_LOG("BCVM PUSH_I32 fault");
                    return -1;
                }

                stack[sp++] = read_i32le(&code[pc]);
                pc += 4U;
                break;
            }
            case BCVM_OP_LOAD_LOCAL: {
                uint16_t index;
                if (pc + 2U > header.code_size || sp >= BCVM_STACK_MAX) {
                    ERROR_LOG("BCVM LOAD_LOCAL fault");
                    return -1;
                }

                index = read_u16le(&code[pc]);
                pc += 2U;
                if (index >= BCVM_LOCALS_MAX) {
                    return -1;
                }

                stack[sp++] = locals[call_depth][index];
                break;
            }
            case BCVM_OP_STORE_LOCAL: {
                uint16_t index;
                if (pc + 2U > header.code_size || sp == 0U) {
                    ERROR_LOG("BCVM STORE_LOCAL fault");
                    return -1;
                }

                index = read_u16le(&code[pc]);
                pc += 2U;
                if (index >= BCVM_LOCALS_MAX) {
                    return -1;
                }

                locals[call_depth][index] = stack[--sp];
                break;
            }
            case BCVM_OP_STATIC_GET:
            case BCVM_OP_STATIC_SET: {
                uint16_t index;
                if (pc + 2U > header.code_size
                    || (opcode == BCVM_OP_STATIC_GET ? sp >= BCVM_STACK_MAX : sp == 0U)) {
                    ERROR_LOG("BCVM static storage fault");
                    return -1;
                }
                index = read_u16le(&code[pc]);
                pc += 2U;
                if (index >= BCVM_STATIC_MAX) {
                    ERROR_LOG("BCVM invalid static storage slot");
                    return -1;
                }
                if (opcode == BCVM_OP_STATIC_GET) stack[sp++] = context->statics[index];
                else context->statics[index] = stack[--sp];
                break;
            }
            case BCVM_OP_ADD:
            case BCVM_OP_SUB:
            case BCVM_OP_MUL:
            case BCVM_OP_DIV:
            case BCVM_OP_MOD: {
                int32_t rhs;
                int32_t lhs;
                if (sp < 2U) {
                    ERROR_LOG("BCVM arithmetic underflow");
                    return -1;
                }

                rhs = stack[--sp];
                lhs = stack[--sp];

                if (opcode == BCVM_OP_ADD) {
                    stack[sp++] = (int32_t)((uint32_t)lhs + (uint32_t)rhs);
                } else if (opcode == BCVM_OP_SUB) {
                    stack[sp++] = (int32_t)((uint32_t)lhs - (uint32_t)rhs);
                } else if (opcode == BCVM_OP_MUL) {
                    stack[sp++] = (int32_t)((uint32_t)lhs * (uint32_t)rhs);
                } else {
                    if (rhs == 0) {
                        ERROR_LOG("BCVM divide by zero");
                        return -1;
                    }
                    stack[sp++] = lhs == INT32_MIN && rhs == -1
                        ? (opcode == BCVM_OP_DIV ? INT32_MIN : 0)
                        : (opcode == BCVM_OP_DIV ? lhs / rhs : lhs % rhs);
                }
                break;
            }
            case BCVM_OP_BIT_AND:
            case BCVM_OP_BIT_OR:
            case BCVM_OP_BIT_XOR:
            case BCVM_OP_SHIFT_LEFT:
            case BCVM_OP_SHIFT_RIGHT: {
                uint32_t rhs;
                uint32_t lhs;
                if (sp < 2U) {
                    ERROR_LOG("BCVM bitwise operation underflow");
                    return -1;
                }

                rhs = (uint32_t)stack[--sp];
                lhs = (uint32_t)stack[--sp];
                if (opcode == BCVM_OP_BIT_AND) {
                    stack[sp++] = (int32_t)(lhs & rhs);
                } else if (opcode == BCVM_OP_BIT_OR) {
                    stack[sp++] = (int32_t)(lhs | rhs);
                } else if (opcode == BCVM_OP_BIT_XOR) {
                    stack[sp++] = (int32_t)(lhs ^ rhs);
                } else if (opcode == BCVM_OP_SHIFT_LEFT) {
                    stack[sp++] = (int32_t)(lhs << (rhs & 31U));
                } else {
                    stack[sp++] = (int32_t)(lhs >> (rhs & 31U));
                }
                break;
            }
            case BCVM_OP_FMUL:
            case BCVM_OP_FDIV: {
                int32_t rhs;
                int32_t lhs;
                int32_t result;

                if (sp < 2U) {
                    ERROR_LOG("BCVM float arithmetic underflow");
                    return -1;
                }

                rhs = stack[--sp];
                lhs = stack[--sp];

                if (opcode == BCVM_OP_FDIV && rhs == 0) {
                    ERROR_LOG("BCVM float divide by zero");
                    return -1;
                }

                if (opcode == BCVM_OP_FMUL) {
                    int32_t lhs_whole = lhs / BCVM_FLOAT_SCALE;
                    int32_t lhs_fraction = lhs % BCVM_FLOAT_SCALE;
                    int32_t product = (int32_t)((uint32_t)lhs_fraction * (uint32_t)rhs);
                    result = (int32_t)((uint32_t)lhs_whole * (uint32_t)rhs
                        + (uint32_t)(product / BCVM_FLOAT_SCALE));
                } else {
                    int32_t lhs_whole = lhs == INT32_MIN && rhs == -1 ? INT32_MIN : lhs / rhs;
                    int32_t lhs_fraction = lhs == INT32_MIN && rhs == -1 ? 0 : lhs % rhs;
                    int32_t scaled = (int32_t)((uint32_t)lhs_fraction * BCVM_FLOAT_SCALE);
                    result = (int32_t)((uint32_t)lhs_whole * BCVM_FLOAT_SCALE + (uint32_t)(scaled / rhs));
                }

                stack[sp++] = (int32_t)result;
                break;
            }
            case BCVM_OP_NEG: {
                if (sp == 0U) {
                    return -1;
                }
                stack[sp - 1U] = (int32_t)(0U - (uint32_t)stack[sp - 1U]);
                break;
            }
            case BCVM_OP_BIT_NOT:
                if (sp == 0U) {
                    return -1;
                }
                stack[sp - 1U] = (int32_t)~(uint32_t)stack[sp - 1U];
                break;
            case BCVM_OP_EQ:
            case BCVM_OP_NE:
            case BCVM_OP_LT:
            case BCVM_OP_LE:
            case BCVM_OP_GT:
            case BCVM_OP_GE: {
                int32_t rhs;
                int32_t lhs;
                int32_t result = 0;

                if (sp < 2U) {
                    ERROR_LOG("BCVM compare underflow");
                    return -1;
                }

                rhs = stack[--sp];
                lhs = stack[--sp];

                if (opcode == BCVM_OP_EQ) {
                    result = (lhs == rhs) ? 1 : 0;
                } else if (opcode == BCVM_OP_NE) {
                    result = (lhs != rhs) ? 1 : 0;
                } else if (opcode == BCVM_OP_LT) {
                    result = (lhs < rhs) ? 1 : 0;
                } else if (opcode == BCVM_OP_LE) {
                    result = (lhs <= rhs) ? 1 : 0;
                } else if (opcode == BCVM_OP_GT) {
                    result = (lhs > rhs) ? 1 : 0;
                } else {
                    result = (lhs >= rhs) ? 1 : 0;
                }

                stack[sp++] = result;
                break;
            }
            case BCVM_OP_JMP: {
                uint32_t target;
                if (pc + 4U > header.code_size) {
                    ERROR_LOG("BCVM JMP fault");
                    return -1;
                }

                target = read_u32le(&code[pc]);
                if (target >= header.code_size) {
                    return -1;
                }

                pc = target;
                break;
            }
            case BCVM_OP_JMP_IF_ZERO: {
                uint32_t target;
                int32_t cond;

                if (pc + 4U > header.code_size || sp == 0U) {
                    ERROR_LOG("BCVM JMP_IF_ZERO fault");
                    return -1;
                }

                target = read_u32le(&code[pc]);
                pc += 4U;
                cond = stack[--sp];

                if (cond == 0) {
                    if (target >= header.code_size) {
                        return -1;
                    }
                    pc = target;
                }
                break;
            }
            case BCVM_OP_CALL: {
                uint32_t target;
                volatile int32_t* frame_locals;

                if (pc + 4U > header.code_size || call_depth >= BCVM_CALL_DEPTH_MAX) {
                    ERROR_LOG("BCVM CALL fault");
                    return -1;
                }

                target = read_u32le(&code[pc]);
                pc += 4U;

                if (target >= header.code_size) {
                    return -1;
                }

                call_return_pc[call_depth] = pc;
                call_depth++;
                frame_locals = &locals[call_depth][0];
                for (uint32_t i = 0; i < BCVM_LOCALS_MAX; i++) {
                    frame_locals[i] = 0;
                }
                pc = target;
                break;
            }
            case BCVM_OP_CALL_ARGS: {
                uint32_t target;
                uint8_t arg_count;
                volatile int32_t* frame_locals;

                if (pc + 5U > header.code_size || call_depth >= BCVM_CALL_DEPTH_MAX) {
                    ERROR_LOG("BCVM CALL_ARGS fault");
                    return -1;
                }

                target = read_u32le(&code[pc]);
                pc += 4U;
                arg_count = code[pc++];

                if (target >= header.code_size || sp < arg_count) {
                    return -1;
                }

                call_return_pc[call_depth] = pc;
                call_depth++;

                frame_locals = &locals[call_depth][0];
                for (uint32_t i = 0; i < BCVM_LOCALS_MAX; i++) {
                    frame_locals[i] = 0;
                }

                for (uint32_t i = 0; i < (uint32_t)arg_count; i++) {
                    frame_locals[(uint32_t)arg_count - 1U - i] = stack[--sp];
                }

                pc = target;
                break;
            }
            case BCVM_OP_PRINT_STR: {
                uint16_t offset;
                uint16_t length;
                if (pc + 4U > header.code_size) {
                    ERROR_LOG("BCVM PRINT_STR fault");
                    return -1;
                }

                offset = read_u16le(&code[pc]);
                length = read_u16le(&code[pc + 2U]);
                pc += 4U;

                if ((uint32_t)offset + (uint32_t)length > header.data_size) {
                    return -1;
                }

                vm_write(preview, (const char*)data + offset, length);
                break;
            }
            case BCVM_OP_SYSTEM: {
                const char* command;
                uint16_t command_length;
                int result = -1;

                if (sp == 0U
                    || vm_resolve_string_descriptor((uint32_t)stack[--sp],
                        data, &header, &command, &command_length) != 0) {
                    return -1;
                }

                if (vm_system_command_allowed(command, command_length)) {
                    char command_buffer[BCVM_INPUT_MAX + 1U];
                    if ((uint32_t)command_length + 1U <= sizeof(command_buffer)) {
                        for (uint16_t i = 0; i < command_length; i++) {
                            command_buffer[i] = command[i];
                        }
                        command_buffer[command_length] = '\0';
                        command_execute(command_buffer);
                        result = 0;
                    }
                }

                if (sp >= BCVM_STACK_MAX) {
                    return -1;
                }
                stack[sp++] = result;
                break;
            }
            case BCVM_OP_PRINT_INT: {
                if (sp == 0U) {
                    return -1;
                }

                vm_write_int(preview, stack[--sp]);
                break;
            }
            case BCVM_OP_PRINT_FLOAT:
                if (sp == 0U) {
                    return -1;
                }

                vm_write_float(preview, stack[--sp]);
                break;
            case BCVM_OP_PRINT_COLOR_STR: {
                uint16_t offset;
                uint16_t length;
                int32_t color_value;

                if (pc + 4U > header.code_size || sp == 0U) {
                    ERROR_LOG("BCVM PRINT_COLOR_STR fault");
                    return -1;
                }

                offset = read_u16le(&code[pc]);
                length = read_u16le(&code[pc + 2U]);
                pc += 4U;

                if ((uint32_t)offset + (uint32_t)length > header.data_size) {
                    return -1;
                }

                color_value = stack[--sp];
                if (color_value < 0) {
                    color_value = 0;
                }

                if (preview == 0) console_set_fg_color((VGA_Color)((uint32_t)color_value & 0x0FU));
                vm_write(preview, (const char*)data + offset, length);
                if (preview == 0) console_set_fg_color(COLOR_WHITE);
                break;
            }
            case BCVM_OP_PRINT_STR_VAL: {
                const char* string_ptr;
                uint16_t string_len;

                if (sp == 0U) {
                    return -1;
                }

                if (vm_resolve_string_descriptor((uint32_t)stack[--sp], data, &header, &string_ptr, &string_len) != 0) {
                    return -1;
                }

                vm_write(preview, string_ptr, string_len);
                break;
            }
            case BCVM_OP_PRINT_COLOR_STR_VAL: {
                const char* string_ptr;
                uint16_t string_len;
                int32_t color_value;

                if (sp < 2U) {
                    return -1;
                }

                color_value = stack[sp - 2U];
                if (vm_resolve_string_descriptor((uint32_t)stack[sp - 1U], data, &header, &string_ptr, &string_len) != 0) {
                    return -1;
                }

                sp -= 2U;
                if (preview == 0) console_set_fg_color((VGA_Color)((uint32_t)color_value & 0x0FU));
                vm_write(preview, string_ptr, string_len);
                if (preview == 0) console_set_fg_color(COLOR_WHITE);
                break;
            }
            case BCVM_OP_PRINT_NL:
                vm_put(preview, '\n');
                break;
            case BCVM_OP_PRINT_CHAR:
                if (sp == 0U) {
                    return -1;
                }

                vm_put(preview, (char)(stack[--sp] & 0xFF));
                break;
            case BCVM_OP_READ_INT:
                if (sp >= BCVM_STACK_MAX) {
                    return -1;
                }
                if (preview == 0) stack[sp++] = vm_read_int();
                else {
                    int32_t value;
                    if (!preview_parse_int(input, &value)) return -1;
                    stack[sp++] = value;
                    vm_write(preview, input->data, input->length);
                    vm_put(preview, '\n');
                    input = 0;
                }
                break;
            case BCVM_OP_READ_TEXT: {
                uint32_t descriptor;
                if (sp >= BCVM_STACK_MAX) {
                    return -1;
                }

                if (preview == 0) {
                    int result = vm_read_text(&descriptor);
                    if (result != 0) return result == 1 ? 2 : -1;
                } else {
                    vm_input_length = (uint16_t)input->length;
                    for (uint32_t i = 0U; i < input->length; i++) vm_input_buffer[i] = input->data[i];
                    vm_input_buffer[vm_input_length] = '\0';
                    if (vm_store_heap_string(vm_input_buffer, vm_input_length, &descriptor) != 0) return -1;
                    vm_write(preview, input->data, input->length);
                    vm_put(preview, '\n');
                    input = 0;
                }

                stack[sp++] = (int32_t)descriptor;
                break;
            }
            case BCVM_OP_PRINT_INPUT:
                vm_write(preview, vm_input_buffer, vm_input_length);
                break;
            case BCVM_OP_INPUT_LEN:
                if (sp >= BCVM_STACK_MAX) {
                    return -1;
                }
                stack[sp++] = (int32_t)vm_input_length;
                break;
            case BCVM_OP_INPUT_EQ: {
                uint16_t offset;
                uint16_t length;
                int32_t equal = 1;

                if (pc + 4U > header.code_size || sp >= BCVM_STACK_MAX) {
                    ERROR_LOG("BCVM INPUT_EQ fault");
                    return -1;
                }

                offset = read_u16le(&code[pc]);
                length = read_u16le(&code[pc + 2U]);
                pc += 4U;

                if ((uint32_t)offset + (uint32_t)length > header.data_size) {
                    return -1;
                }

                if (length != vm_input_length) {
                    equal = 0;
                } else {
                    for (uint16_t i = 0; i < length; i++) {
                        if (vm_input_buffer[i] != (char)data[offset + i]) {
                            equal = 0;
                            break;
                        }
                    }
                }

                stack[sp++] = equal;
                break;
            }
            case BCVM_OP_STR_LEN: {
                const char* string_ptr;
                uint16_t string_len;

                if (sp == 0U) {
                    return -1;
                }

                if (vm_resolve_string_descriptor((uint32_t)stack[sp - 1U], data, &header, &string_ptr, &string_len) != 0) {
                    return -1;
                }

                (void)string_ptr;
                stack[sp - 1U] = (int32_t)string_len;
                break;
            }
            case BCVM_OP_STR_EQ: {
                const char* lhs_ptr;
                const char* rhs_ptr;
                uint16_t lhs_len;
                uint16_t rhs_len;
                int32_t equal = 1;

                if (sp < 2U) {
                    return -1;
                }

                if (vm_resolve_string_descriptor((uint32_t)stack[sp - 2U], data, &header, &lhs_ptr, &lhs_len) != 0) {
                    return -1;
                }

                if (vm_resolve_string_descriptor((uint32_t)stack[sp - 1U], data, &header, &rhs_ptr, &rhs_len) != 0) {
                    return -1;
                }

                if (lhs_len != rhs_len) {
                    equal = 0;
                } else {
                    for (uint16_t i = 0; i < lhs_len; i++) {
                        if (lhs_ptr[i] != rhs_ptr[i]) {
                            equal = 0;
                            break;
                        }
                    }
                }

                sp -= 2U;
                stack[sp++] = equal;
                break;
            }
            case BCVM_OP_OBJ_NEW: {
                uint32_t handle;
                if (pc + 2U > header.code_size || sp >= BCVM_STACK_MAX
                    || vm_create_object(code[pc], code[pc + 1U], &handle) != 0) return -1;
                pc += 2U;
                stack[sp++] = (int32_t)handle;
                break;
            }
            case BCVM_OP_OBJ_GET:
            case BCVM_OP_OBJ_SET: {
                uint32_t needed = opcode == BCVM_OP_OBJ_GET ? 1U : 2U;
                if (pc >= header.code_size || sp < needed) return -1;
                uint8_t index = code[pc++];
                int slot = vm_object_slot((uint32_t)stack[sp - needed]);
                if (slot < 0 || index >= context->object_field_count[slot]) return -1;
                if (opcode == BCVM_OP_OBJ_GET)
                    stack[sp - 1U] = context->object_fields[slot][index];
                else {
                    context->object_fields[slot][index] = stack[sp - 1U];
                    sp -= 2U;
                }
                break;
            }
            case BCVM_OP_OBJ_CLASS: {
                if (sp == 0U) return -1;
                int slot = vm_object_slot((uint32_t)stack[sp - 1U]);
                if (slot < 0) return -1;
                stack[sp - 1U] = context->object_class[slot];
                break;
            }
            case BCVM_OP_TRAP:
                ERROR_LOG("BCVM explicit trap");
                return -1;
            case BCVM_OP_ARR_NEW: {
                uint16_t length;
                uint32_t handle;

                if (pc + 2U > header.code_size || sp >= BCVM_STACK_MAX) {
                    return -1;
                }

                length = read_u16le(&code[pc]);
                pc += 2U;
                if (vm_create_array(length, &handle) != 0) {
                    return -1;
                }

                stack[sp++] = (int32_t)handle;
                break;
            }
            case BCVM_OP_ARR_GET: {
                int32_t index;
                int32_t value;
                uint32_t handle;

                if (sp < 2U) {
                    return -1;
                }

                index = stack[--sp];
                handle = (uint32_t)stack[--sp];
                if (vm_get_array_value(handle, index, &value) != 0) {
                    return -1;
                }

                stack[sp++] = value;
                break;
            }
            case BCVM_OP_ARR_SET: {
                int32_t index;
                int32_t value;
                uint32_t handle;

                if (sp < 3U) {
                    return -1;
                }

                value = stack[--sp];
                index = stack[--sp];
                handle = (uint32_t)stack[--sp];
                if (vm_set_array_value(handle, index, value) != 0) {
                    return -1;
                }
                break;
            }
            case BCVM_OP_FILE_READ: {
                uint32_t path_desc;
                uint32_t size = 0;
                uint32_t text_desc;

                if (sp < 1U) {
                    return -1;
                }

                path_desc = (uint32_t)stack[--sp];
                if (vm_copy_string_descriptor_to_buffer(path_desc,
                        data,
                        &header,
                        vm_file_path_buffer,
                        sizeof(vm_file_path_buffer)) != 0) {
                    return -1;
                }

                if (vfs_read_file(vm_file_path_buffer,
                        vm_file_text_buffer,
                        BCVM_FILE_TEXT_MAX,
                        &size) != 0) {
                    return -1;
                }

                if (size > BCVM_FILE_TEXT_MAX) {
                    return -1;
                }

                vm_file_text_buffer[size] = '\0';
                if (vm_store_heap_string(vm_file_text_buffer, (uint16_t)size, &text_desc) != 0) {
                    return -1;
                }

                if (sp >= BCVM_STACK_MAX) {
                    return -1;
                }

                stack[sp++] = (int32_t)text_desc;
                break;
            }
            case BCVM_OP_FILE_WRITE: {
                uint32_t path_desc;
                uint32_t text_desc;
                const char* text_ptr;
                uint16_t text_len;
                int32_t status = -1;

                if (sp < 2U || sp >= BCVM_STACK_MAX) {
                    return -1;
                }

                text_desc = (uint32_t)stack[--sp];
                path_desc = (uint32_t)stack[--sp];

                if (vm_copy_string_descriptor_to_buffer(path_desc,
                        data,
                        &header,
                        vm_file_path_buffer,
                        sizeof(vm_file_path_buffer)) == 0
                    && vm_resolve_string_descriptor(text_desc, data, &header, &text_ptr, &text_len) == 0) {
                    if (vfs_write_file(vm_file_path_buffer, text_ptr, text_len, 0) == 0) {
                        status = 0;
                    }
                }

                stack[sp++] = status;
                break;
            }
            case BCVM_OP_FILE_APPEND: {
                uint32_t path_desc;
                uint32_t text_desc;
                const char* text_ptr;
                uint16_t text_len;
                int32_t status = -1;

                if (sp < 2U || sp >= BCVM_STACK_MAX) {
                    return -1;
                }

                text_desc = (uint32_t)stack[--sp];
                path_desc = (uint32_t)stack[--sp];

                if (vm_copy_string_descriptor_to_buffer(path_desc,
                        data,
                        &header,
                        vm_file_path_buffer,
                        sizeof(vm_file_path_buffer)) == 0
                    && vm_resolve_string_descriptor(text_desc, data, &header, &text_ptr, &text_len) == 0) {
                    if (vfs_write_file(vm_file_path_buffer, text_ptr, text_len, 1) == 0) {
                        status = 0;
                    }
                }

                stack[sp++] = status;
                break;
            }
            case BCVM_OP_FILE_EXISTS: {
                uint32_t path_desc;
                int is_dir = 0;
                int32_t exists = 0;

                if (sp < 1U || sp >= BCVM_STACK_MAX) {
                    return -1;
                }

                path_desc = (uint32_t)stack[--sp];
                if (vm_copy_string_descriptor_to_buffer(path_desc,
                        data,
                        &header,
                        vm_file_path_buffer,
                        sizeof(vm_file_path_buffer)) == 0) {
                    if (vfs_path_is_dir(vm_file_path_buffer, &is_dir) == 0) {
                        exists = 1;
                    }
                }

                stack[sp++] = exists;
                break;
            }
            case BCVM_OP_SET_FULLSCREEN: {
                int32_t enabled;

                if (sp == 0U) {
                    return -1;
                }

                enabled = stack[--sp];
                fullscreen_enabled = enabled != 0;
                console_set_cursor_visible(fullscreen_enabled ? 0 : 1);
                break;
            }
            case BCVM_OP_APP_SHOULD_QUIT:
                if (sp >= BCVM_STACK_MAX) {
                    return -1;
                }
                stack[sp++] = preview == 0 && vm_poll_quit_request() ? 1 : 0;
                break;
            case BCVM_OP_APP_READ_KEY: {
                KeyEvent event;
                if (sp >= BCVM_STACK_MAX) {
                    return -1;
                }
                if (preview != 0) {
                    stack[sp++] = (unsigned char)input->data[0];
                    input = 0;
                    break;
                }
                do {
                    event = keyboard_read_event();
                } while (event.type == KEY_EVENT_NONE);
                if (context->application && vm_event_requests_quit(event)) return 2;
                if (event.type == KEY_EVENT_CHARACTER) {
                    stack[sp++] = context->application && (event.character < ' ' || event.character > '~')
                        ? -1 : (unsigned char)event.character;
                } else if (event.type == KEY_EVENT_ENTER) {
                    stack[sp++] = '\n';
                } else if (event.type == KEY_EVENT_BACKSPACE) {
                    stack[sp++] = '\b';
                } else {
                    stack[sp++] = -1;
                }
                break;
            }
            case BCVM_OP_APP_WAIT_KEY_RELEASE:
                if (sp == 0U) {
                    return -1;
                }
                if (vm_wait_key_release((char)stack[sp - 1U]) == 0) {
                    stack[sp - 1U] = 0;
                } else {
                    stack[sp - 1U] = 1;
                }
                break;
            case BCVM_OP_DRIVER_SERVICE_CALL: {
                int32_t argument1;
                int32_t argument0;
                int32_t operation;
                int32_t driver_id;
                if (sp < 4U) {
                    return -1;
                }
                argument1 = stack[--sp];
                argument0 = stack[--sp];
                operation = stack[--sp];
                driver_id = stack[--sp];
                stack[sp++] = app_manager_driver_service_call(
                    (uint32_t)driver_id, operation, argument0, argument1);
                break;
            }
            case BCVM_OP_DRIVER_SERVICE_FIND: {
                int32_t service_type;
                if (sp == 0U) {
                    return -1;
                }
                service_type = stack[--sp];
                stack[sp++] = app_manager_driver_service_find(service_type);
                break;
            }
            case BCVM_OP_APP_EXIT:
                if (console) console_set_cursor_visible(1);
                DEBUG_LOG("BCVM app exit requested");
                return 0;
            case BCVM_OP_DRAW_PIXEL: {
                int32_t x;
                int32_t y;
                int32_t color;

                if (sp < 3U) {
                    return -1;
                }

                color = stack[--sp];
                y = stack[--sp];
                x = stack[--sp];

                if (color < 0) {
                    color = 0;
                }

                if (color > 15) {
                    color = 15;
                }

                console_draw_pixel((int)x, (int)y, (VGA_Color)color);
                break;
            }
            case BCVM_OP_DRIVER_SERIAL_WRITE:
            case BCVM_OP_DRIVER_SERIAL_READ:
            case BCVM_OP_DRIVER_PORT_READ8:
            case BCVM_OP_DRIVER_PORT_WRITE8:
            case BCVM_OP_DRIVER_MMIO_READ32:
            case BCVM_OP_DRIVER_MMIO_WRITE32:
            case BCVM_OP_DRIVER_SHOULD_STOP:
            case BCVM_OP_DRIVER_PCI_FIND:
            case BCVM_OP_DRIVER_PCI_READ_CONFIG32:
            case BCVM_OP_DRIVER_PCI_READ_BAR32:
            case BCVM_OP_DRIVER_PCI_CLAIM:
            case BCVM_OP_DRIVER_PCI_ENABLE:
            case BCVM_OP_DRIVER_PCI_CLAIM_IO_BAR:
            case BCVM_OP_DRIVER_PCI_IO_READ:
            case BCVM_OP_DRIVER_PCI_IO_WRITE:
            case BCVM_OP_DRIVER_DMA_ALLOC:
            case BCVM_OP_DRIVER_DMA_PHYSICAL:
            case BCVM_OP_DRIVER_DMA_READ:
            case BCVM_OP_DRIVER_DMA_WRITE:
            case BCVM_OP_DRIVER_DMA_FREE:
            case BCVM_OP_DRIVER_PCI_DISABLE:
            case BCVM_OP_DRIVER_PCI_CLAIM_MMIO_BAR:
            case BCVM_OP_DRIVER_PCI_MMIO_READ32:
            case BCVM_OP_DRIVER_PCI_MMIO_WRITE32:
            case BCVM_OP_DRIVER_DMA_ALLOC_BELOW:
            case BCVM_OP_DRIVER_STATE_READ:
            case BCVM_OP_DRIVER_STATE_WRITE:
            case BCVM_OP_DRIVER_PCI_SUBSCRIBE_IRQ:
            case BCVM_OP_DRIVER_IRQ_READ:
            case BCVM_OP_DRIVER_IRQ_DROPPED:
            case BCVM_OP_DRIVER_IRQ_ACK:
                if (preview != 0) preview->state = BCVM_PREVIEW_UNSUPPORTED;
                ERROR_LOG("BCVM driver opcode rejected outside ring-3 VM");
                return -1;
            case BCVM_OP_POP:
                if (sp == 0U) {
                    return -1;
                }
                sp--;
                break;
            case BCVM_OP_RET:
                if (sp == 0U) {
                    ERROR_LOG("BCVM RET fault");
                    return -1;
                }

                if (call_depth == 0U) {
                    context->return_value = stack[sp - 1U];
                    if (console) console_set_cursor_visible(1);
                    DEBUG_LOG("BCVM finished");
                    return 0;
                }

                {
                    int32_t ret_value = stack[--sp];
                    call_depth--;
                    if (sp >= BCVM_STACK_MAX) {
                        return -1;
                    }
                    stack[sp++] = ret_value;
                    pc = call_return_pc[call_depth];
                }
                break;
            case BCVM_OP_HALT:
                context->return_value = 0;
                if (console) console_set_cursor_visible(1);
                DEBUG_LOG("BCVM finished");
                return 0;
            default:
                ERROR_LOG("BCVM unknown opcode");
                return -1;
        }
    }

    if (context->output_limit) goto output_limit;
    ERROR_LOG("BCVM execution aborted");
    return -1;

output_limit:
    if (state != 0) *state = BCVM_PREVIEW_OUTPUT_LIMIT;
    else console_writeln("\nApplication output limit reached.");
    return -1;

pause:
    context->pc = pc;
    context->sp = sp;
    context->call_depth = call_depth;
    context->steps = steps;
    return 1;
}

int bytecode_vm_run(const uint8_t* image, uint32_t image_size, const char* package)
{
    int result = bytecode_vm_run_context(image, image_size, package,
        &app_vm_context, 0xFFFFFFFFU, 0, 0, 0, 0);
    app_vm_context.active_call = 0U;
    app_vm_context.image = 0;
    if (result == 2) {
        console_writeln("\nApplication cancelled.");
        return 0;
    }
    if (result == 0 && app_vm_context.application) {
        console_write("\nApplication exited with code ");
        int32_t code = app_vm_context.return_value;
        if (code < 0) console_write_char('-');
        console_write_uint(code < 0 ? 0U - (uint32_t)code : (uint32_t)code);
        console_write_char('\n');
    }
    return result;
}

void bytecode_vm_preview_discard(void) {
    preview_vm_context.active_call = 0U;
    preview_vm_context.image = 0;
}

void bytecode_vm_preview_slice(const uint8_t* image, uint32_t image_size,
    BcvmPreview* preview, const BcvmPreviewInput* input, int resume) {
    if (input != 0 && (!resume || !bytecode_vm_preview_input_valid(preview->state, input))) {
        preview->state = BCVM_PREVIEW_FAULT;
        bytecode_vm_preview_discard();
        return;
    }
    preview->state = BCVM_PREVIEW_RUNNING;
    if (!resume) {
        preview->length = preview->truncated = 0U;
        preview->exit_code = 0;
        preview->output[0] = '\0';
    }
    int result = bytecode_vm_run_context(image, image_size, 0, &preview_vm_context,
        UINT32_MAX, resume, preview, input, 0);
    if (result == 0) {
        preview->state = BCVM_PREVIEW_EXITED;
        preview->exit_code = preview_vm_context.return_value;
    } else if (result < 0 && preview->state == BCVM_PREVIEW_RUNNING) {
        preview->state = BCVM_PREVIEW_FAULT;
    }
    if (result != 1) bytecode_vm_preview_discard();
}

void bytecode_vm_gui_discard(uint32_t slot) {
    GuiVmContext** link = &gui_vm_contexts;
    while (*link != 0 && (*link)->slot != slot) link = &(*link)->next;
    if (*link != 0) {
        GuiVmContext* entry = *link;
        *link = entry->next;
        pmm_free_pages(entry, (sizeof(*entry) + 4095U) / 4096U);
    }
}

void bytecode_vm_gui_slice(uint32_t slot, const uint8_t* image, uint32_t size, const char* package,
    ApplicationGui* gui, int resume) {
    if (gui->state != BCVM_PREVIEW_RUNNING || (gui->waiting && gui->count == 0U)) return;
    GuiVmContext* entry = gui_vm_contexts;
    while (entry != 0 && entry->slot != slot) entry = entry->next;
    if (entry == 0) {
        if (resume) {
            ERROR_LOG("BCVM missing GUI runtime context");
            gui->state = BCVM_PREVIEW_FAULT;
            return;
        }
        entry = pmm_alloc_pages_below((sizeof(*entry) + 4095U) / 4096U,
            PAGING_KERNEL_IDENTITY_LIMIT);
        if (entry == 0) {
            ERROR_LOG("BCVM GUI runtime allocation failed");
            gui->state = BCVM_PREVIEW_FAULT;
            return;
        }
        *entry = (GuiVmContext){0};
        entry->slot = slot;
        entry->next = gui_vm_contexts;
        gui_vm_contexts = entry;
    }
    gui->waiting = 0U;
    BytecodeVmContext* context = &entry->context;
    int result = bytecode_vm_run_context(image, size, package, context, UINT32_MAX, resume, 0, 0, gui);
    if (result == 0) {
        gui->state = BCVM_PREVIEW_EXITED;
        gui->exit_code = context->return_value;
    } else if (result < 0 && gui->state == BCVM_PREVIEW_RUNNING) {
        gui->state = BCVM_PREVIEW_FAULT;
    }
    if (result != 1) bytecode_vm_gui_discard(slot);
}

int bytecode_vm_driver_slice(const uint8_t* image, uint32_t image_size,
    uint32_t entry_offset, uint32_t runtime_handle, int resume)
{
    return user_driver_vm_slice(image, image_size, entry_offset,
        runtime_handle, resume);
}

int bytecode_vm_driver_service(const uint8_t* image, uint32_t image_size,
    uint32_t entry_offset, uint32_t runtime_handle, int32_t operation,
    int32_t argument0, int32_t argument1, int resume)
{
    return user_driver_vm_service(image, image_size, entry_offset,
        runtime_handle, operation, argument0, argument1, resume);
}

int bytecode_vm_driver_service_find(int32_t service_type)
{
    return app_manager_driver_service_find(service_type);
}

void bytecode_vm_driver_reset(uint32_t runtime_handle)
{
    user_driver_vm_reset(runtime_handle);
}

void bytecode_vm_driver_destroy(uint32_t runtime_handle)
{
    user_driver_vm_destroy(runtime_handle);
}

int32_t bytecode_vm_driver_result(uint32_t runtime_handle)
{
    return user_driver_vm_result(runtime_handle);
}

int bytecode_vm_driver_stop_requested(uint32_t runtime_handle)
{
    return user_driver_vm_stop_requested(runtime_handle);
}

int bytecode_vm_driver_isolation_available(void)
{
    return user_driver_vm_isolation_available();
}

int bytecode_vm_run_driver(const uint8_t* image, uint32_t image_size, const char* args) {
    int result;
    int resume = 0;
    int runtime_handle;
    (void)args;

    if (!bytecode_vm_driver_isolation_available()) {
        ERROR_LOG("PrismCC driver execution rejected: ring-3 VM self-test unavailable");
        return -1;
    }
    runtime_handle = driver_runtime_create();
    if (runtime_handle < 0) {
        ERROR_LOG("PrismCC driver runtime could not claim hardware services");
        return -1;
    }

    do {
        result = bytecode_vm_driver_slice(image, image_size,
            0xFFFFFFFFU, (uint32_t)runtime_handle, resume);
        resume = result == BCVM_DRIVER_SLICE_YIELDED;
    } while (resume);
    bytecode_vm_driver_destroy((uint32_t)runtime_handle);
    driver_runtime_destroy((uint32_t)runtime_handle);
    return result;
}
