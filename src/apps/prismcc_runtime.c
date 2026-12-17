#include "apps/prismcc_runtime.h"
#include "apps/application_api.h"

#include "apps/app_format.h"
#include "debug/log.h"
#include "filesystem/vfs.h"

#define PRISMCC_MAX_SOURCE_SIZE (32U * 1024U)
#define PRISMCC_MAX_CODE_SIZE BCVM_CODE_MAX
#define PRISMCC_MAX_DATA_SIZE BCVM_DATA_MAX
#define PRISMCC_MAX_LOCALS 512U
#define PRISMCC_MAX_TOKEN_TEXT 64U
#define PRISMCC_MAX_FUNCTIONS 64U
#define PRISMCC_MAX_CALL_PATCHES 256U
#define PRISMCC_MAX_PARAMS 255U
#define PRISMCC_MAX_STRUCTS 32U
#define PRISMCC_MAX_STRUCT_FIELDS 16U
#define PRISMCC_MAX_CLASSES 32U
#define PRISMCC_MAX_GENERIC_TYPES 16U
#define PRISMCC_MAX_GENERIC_PARAMS 4U
#define PRISMCC_MAX_METHODS 64U
#define PRISMCC_MAX_PROPERTIES 64U
#define PRISMCC_MAX_METHOD_PARAMS 16U
#define PRISMCC_MAX_METHOD_CALLS 256U
#define PRISMCC_MAX_INCLUDE_DEPTH 8U
#define PRISMCC_MAX_PATH 128U
#define PRISMCC_MAX_SOURCE_SPANS 256U
#define PRISMCC_PROJECT_NESTING_MAX 12U
#define PRISMCC_PROJECT_FILES_MAX 32U
#define PRISMCC_FLOAT_SCALE 1000

typedef enum {
    TOK_EOF = 0,
    TOK_INT,
    TOK_INT8,
    TOK_INT16,
    TOK_INT32,
    TOK_UINT8,
    TOK_UINT16,
    TOK_UINT32,
    TOK_VOID,
    TOK_FLOAT_TYPE,
    TOK_CHAR_TYPE,
    TOK_MAIN,
    TOK_RETURN,
    TOK_PRINT,
    TOK_PRINT_INT,
    TOK_PRINT_CHAR,
    TOK_PRINT_COLOR,
    TOK_READ_TEXT,
    TOK_PRINT_INPUT,
    TOK_INPUT_INT,
    TOK_INPUT_LEN,
    TOK_INPUT_EQ,
    TOK_STRING_LEN,
    TOK_STRING_EQ,
    TOK_FILE_READ,
    TOK_FILE_WRITE,
    TOK_FILE_APPEND,
    TOK_FILE_EXISTS,
    TOK_SET_FULLSCREEN,
    TOK_APP_SHOULD_QUIT,
    TOK_APP_READ_KEY,
    TOK_APP_WAIT_KEY_RELEASE,
    TOK_APP_EXIT,
    TOK_DRIVER_SERVICE_CALL,
    TOK_DRIVER_SERVICE_FIND,
    TOK_SYSTEM,
    TOK_DRAW_PIXEL,
    TOK_DRIVER_SERIAL_WRITE,
    TOK_DRIVER_SERIAL_READ,
    TOK_DRIVER_PORT_READ8,
    TOK_DRIVER_PORT_WRITE8,
    TOK_DRIVER_MMIO_READ32,
    TOK_DRIVER_MMIO_WRITE32,
    TOK_DRIVER_SHOULD_STOP,
    TOK_DRIVER_PCI_FIND,
    TOK_DRIVER_PCI_READ_CONFIG32,
    TOK_DRIVER_PCI_READ_BAR32,
    TOK_DRIVER_PCI_CLAIM,
    TOK_DRIVER_PCI_ENABLE,
    TOK_DRIVER_PCI_DISABLE,
    TOK_DRIVER_PCI_CLAIM_IO_BAR,
    TOK_DRIVER_PCI_CLAIM_MMIO_BAR,
    TOK_DRIVER_PCI_IO_READ,
    TOK_DRIVER_PCI_IO_WRITE,
    TOK_DRIVER_PCI_MMIO_READ32,
    TOK_DRIVER_PCI_MMIO_WRITE32,
    TOK_DRIVER_DMA_ALLOC,
    TOK_DRIVER_DMA_ALLOC_BELOW,
    TOK_DRIVER_DMA_PHYSICAL,
    TOK_DRIVER_DMA_READ,
    TOK_DRIVER_DMA_WRITE,
    TOK_DRIVER_DMA_FREE,
    TOK_DRIVER_STATE_READ,
    TOK_DRIVER_STATE_WRITE,
    TOK_DRIVER_PCI_SUBSCRIBE_IRQ,
    TOK_DRIVER_IRQ_READ,
    TOK_DRIVER_IRQ_DROPPED,
    TOK_DRIVER_IRQ_ACK,
    TOK_IF,
    TOK_ELSE,
    TOK_WHILE,
    TOK_FOR,
    TOK_STRUCT,
    TOK_CLASS,
    TOK_INTERFACE,
    TOK_WHERE,
    TOK_PUBLIC,
    TOK_PRIVATE,
    TOK_PROTECTED,
    TOK_VIRTUAL,
    TOK_OVERRIDE,
    TOK_ABSTRACT,
    TOK_STATIC,
    TOK_NEW,
    TOK_THIS,
    TOK_BASE,
    TOK_NULL,
    TOK_STRING_TYPE,
    TOK_IDENTIFIER,
    TOK_NUMBER,
    TOK_FLOAT_NUMBER,
    TOK_STRING,
    TOK_LPAREN,
    TOK_RPAREN,
    TOK_LBRACKET,
    TOK_RBRACKET,
    TOK_LBRACE,
    TOK_RBRACE,
    TOK_SEMI,
    TOK_ASSIGN,
    TOK_COMMA,
    TOK_COLON,
    TOK_DOT,
    TOK_PLUS,
    TOK_PLUSPLUS,
    TOK_MINUS,
    TOK_MINUSMINUS,
    TOK_STAR,
    TOK_SLASH,
    TOK_PERCENT,
    TOK_EQEQ,
    TOK_NEQ,
    TOK_LT,
    TOK_LTE,
    TOK_GT,
    TOK_GTE,
    TOK_BIT_AND,
    TOK_BIT_OR,
    TOK_BIT_XOR,
    TOK_BIT_NOT,
    TOK_SHIFT_LEFT,
    TOK_SHIFT_RIGHT
} TokenType;

typedef struct {
    TokenType type;
    char text[PRISMCC_MAX_TOKEN_TEXT];
    int32_t number;
    uint32_t line;
    uint32_t offset;
} Token;

typedef struct {
    const char* src;
    uint32_t length;
    uint32_t position;
    uint32_t line;
    Token current;
    uint8_t generic_scope;
} Lexer;

typedef struct {
    char name[32];
    char parameters[PRISMCC_MAX_GENERIC_PARAMS][32];
    uint8_t parameter_count, is_interface, abstract;
    Lexer declaration;
} GenericType;

typedef struct {
    char name[32];
    uint16_t index;
    uint8_t type;
    uint8_t struct_index;
    uint8_t array_value_type;
    uint8_t array_struct_index;
} Local;

typedef enum {
    LOCAL_TYPE_INT = 0,
    LOCAL_TYPE_STRING = 1,
    LOCAL_TYPE_ARRAY = 2,
    LOCAL_TYPE_STRUCT = 3,
    LOCAL_TYPE_FLOAT = 4,
    LOCAL_TYPE_VOID = 5,
    LOCAL_TYPE_CLASS_BASE = 16,
    LOCAL_TYPE_NULL = 254
} LocalType;

typedef struct {
    char name[32];
    uint8_t type;
} StructField;

typedef struct {
    char name[32];
    uint8_t field_count;
    StructField fields[PRISMCC_MAX_STRUCT_FIELDS];
} StructDef;

enum { CLASS_ACCESS_DEFAULT, CLASS_ACCESS_PUBLIC, CLASS_ACCESS_PRIVATE, CLASS_ACCESS_PROTECTED };
enum {
    METHOD_VIRTUAL = 1U, METHOD_OVERRIDE = 2U, METHOD_ABSTRACT = 4U,
    METHOD_CONSTRUCTOR = 8U, METHOD_AUTO_GET = 16U, METHOD_AUTO_SET = 32U,
    METHOD_STATIC = 64U
};

typedef struct {
    char name[32];
    uint8_t type, access, owner;
} ClassField;

typedef struct {
    char name[32];
    uint8_t base, field_count, abstract, legacy, defined, defining, is_interface;
    uint8_t generic, generic_args[PRISMCC_MAX_GENERIC_PARAMS];
    uint32_t interfaces;
    ClassField fields[PRISMCC_MAX_STRUCT_FIELDS];
} ClassDef;

typedef struct {
    char name[35];
    uint8_t owner, access, flags, return_type, param_count, root;
    uint8_t param_types[PRISMCC_MAX_METHOD_PARAMS];
    char param_names[PRISMCC_MAX_METHOD_PARAMS][32];
    Lexer body;
    Lexer base_arguments;
    uint8_t has_base_arguments, auto_field;
    uint32_t entry_offset, dispatch_offset;
} ClassMethod;

typedef struct {
    char name[32];
    uint8_t owner, type, getter, setter;
} ClassProperty;

typedef struct {
    char name[32];
    uint8_t owner, type, access, slot;
} ClassStaticField;

typedef struct {
    uint32_t offset;
    uint8_t method, virtual_call;
} MethodPatch;

typedef struct {
    char name[32];
    uint32_t entry_offset;
    uint8_t param_count;
    uint8_t return_type;
    uint8_t param_types[PRISMCC_MAX_PARAMS];
} FunctionDef;

typedef struct {
    char callee[32];
    uint32_t code_immediate_offset;
    uint8_t arg_count;
    uint8_t expects_value;
    uint8_t arg_types[PRISMCC_MAX_PARAMS];
} CallPatch;

typedef struct {
    Lexer lexer;
    uint8_t code[PRISMCC_MAX_CODE_SIZE];
    uint32_t code_size;
    uint8_t data[PRISMCC_MAX_DATA_SIZE];
    uint32_t data_size;
    Local locals[PRISMCC_MAX_LOCALS];
    uint32_t local_count;
    FunctionDef functions[PRISMCC_MAX_FUNCTIONS];
    uint32_t function_count;
    StructDef structs[PRISMCC_MAX_STRUCTS];
    uint32_t struct_count;
    ClassDef classes[PRISMCC_MAX_CLASSES];
    uint32_t class_count;
    GenericType generic_types[PRISMCC_MAX_GENERIC_TYPES];
    uint32_t generic_count;
    ClassMethod methods[PRISMCC_MAX_METHODS];
    uint32_t method_count;
    ClassProperty properties[PRISMCC_MAX_PROPERTIES];
    uint32_t property_count;
    ClassStaticField static_fields[BCVM_STATIC_MAX];
    uint32_t static_field_count, static_slot_count;
    MethodPatch method_patches[PRISMCC_MAX_METHOD_CALLS];
    uint32_t method_patch_count;
    uint8_t current_class, infer_depth, type_depth;
    CallPatch call_patches[PRISMCC_MAX_CALL_PATCHES];
    uint32_t call_patch_count;
    uint32_t main_entry;
    uint8_t current_function_return_type;
    uint8_t driver_mode;
    uint8_t application_mode;
    uint8_t gui_mode;
    uint8_t error_has_location;
    uint8_t bounded, nesting;
    const char* error;
} PrismCompiler;

static char source_buffer[PRISMCC_MAX_SOURCE_SIZE + 1U];
static char include_file_buffers[PRISMCC_MAX_INCLUDE_DEPTH][PRISMCC_MAX_SOURCE_SIZE + 1U];
static char include_stack[PRISMCC_MAX_INCLUDE_DEPTH][PRISMCC_MAX_PATH];
static uint8_t output_buffer[PRISM_APP_HEADER_SIZE + BCVM_IMAGE_HEADER_SIZE
    + PRISMCC_MAX_CODE_SIZE + PRISMCC_MAX_DATA_SIZE
    + PRISM_DRIVER_ENTRY_TABLE_SIZE];
static PrismCompiler compiler;

typedef struct {
    char path[PRISMCC_MAX_PATH];
    uint32_t start, end, line, next_line;
} SourceSpan;

static SourceSpan source_spans[PRISMCC_MAX_SOURCE_SPANS];
static uint32_t source_span_count;

typedef struct {
    const char* root;
    uint32_t files, bytes;
    int read_error;
} ProjectInput;

static void set_error(char* out, uint32_t capacity, const char* message) {
    uint32_t i = 0;

    if (out == 0 || capacity == 0U) {
        return;
    }

    while (message[i] != '\0' && i + 1U < capacity) {
        out[i] = message[i];
        i++;
    }

    out[i] = '\0';
}

static void set_error_with_line(char* out, uint32_t capacity, uint32_t line, const char* message) {
    char line_text[16];
    uint32_t line_len = 0;
    uint32_t i = 0;

    if (out == 0 || capacity == 0U) {
        return;
    }

    if (line == 0U) {
        set_error(out, capacity, message);
        return;
    }

    do {
        uint32_t digit = line % 10U;
        line_text[line_len++] = (char)('0' + digit);
        line /= 10U;
    } while (line > 0U && line_len < sizeof(line_text));

    if (capacity <= 7U) {
        set_error(out, capacity, message);
        return;
    }

    out[i++] = 'l';
    out[i++] = 'i';
    out[i++] = 'n';
    out[i++] = 'e';
    out[i++] = ' ';

    while (line_len > 0U && i + 1U < capacity) {
        out[i++] = line_text[--line_len];
    }

    if (i + 2U < capacity) {
        out[i++] = ':';
        out[i++] = ' ';
    }

    while (message[0] != '\0' && i + 1U < capacity) {
        out[i] = *message;
        i++;
        message++;
    }

    out[i] = '\0';
}

static int is_alpha(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

static int is_digit(char c) {
    return c >= '0' && c <= '9';
}

static int hex_digit_value(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

static int string_equals(const char* left, const char* right) {
    while (*left != '\0' && *right != '\0') {
        if (*left != *right) {
            return 0;
        }

        left++;
        right++;
    }

    return *left == '\0' && *right == '\0';
}

static uint32_t string_length(const char* text) {
    uint32_t length = 0;

    while (text[length] != '\0') {
        length++;
    }

    return length;
}

static void copy_string(char* destination, const char* source, uint32_t capacity) {
    uint32_t i = 0;

    if (capacity == 0U) {
        return;
    }

    while (source[i] != '\0' && i + 1U < capacity) {
        destination[i] = source[i];
        i++;
    }

    destination[i] = '\0';
}

static void path_directory(const char* absolute_path, char* out, uint32_t out_capacity) {
    uint32_t length = string_length(absolute_path);
    uint32_t end = length;

    if (out_capacity == 0U) {
        return;
    }

    while (end > 0U && absolute_path[end - 1U] != '/') {
        end--;
    }

    if (end == 0U) {
        copy_string(out, "/", out_capacity);
        return;
    }

    if (end >= out_capacity) {
        end = out_capacity - 1U;
    }

    for (uint32_t i = 0; i < end; i++) {
        out[i] = absolute_path[i];
    }

    if (end == 0U) {
        out[0] = '/';
        out[1] = '\0';
        return;
    }

    out[end] = '\0';
}

static int append_source_text(const char* text, uint32_t length, uint32_t* io_output_size, char* out_error, uint32_t out_error_capacity) {
    if (*io_output_size + length >= PRISMCC_MAX_SOURCE_SIZE) {
        set_error(out_error, out_error_capacity, "source too large after include expansion");
        return -1;
    }

    for (uint32_t i = 0; i < length; i++) {
        source_buffer[*io_output_size + i] = text[i];
    }

    *io_output_size += length;
    source_buffer[*io_output_size] = '\0';
    return 0;
}

static int append_source_char(char ch, uint32_t* io_output_size, char* out_error, uint32_t out_error_capacity) {
    return append_source_text(&ch, 1U, io_output_size, out_error, out_error_capacity);
}

static void record_source_span(const char* path, uint32_t line, uint32_t start, uint32_t end) {
    SourceSpan* span = source_span_count == 0U ? 0 : &source_spans[source_span_count - 1U];
    uint32_t path_length = 0U;
    if (start == end) return;
    while (path_length < PRISMCC_MAX_PATH && path[path_length] != '\0') path_length++;
    if (path_length == PRISMCC_MAX_PATH) return;
    if (span == 0 || span->end != start || span->next_line != line
        || !string_equals(span->path, path)) {
        if (source_span_count == PRISMCC_MAX_SOURCE_SPANS) return;
        span = &source_spans[source_span_count++];
        copy_string(span->path, path, sizeof(span->path));
        span->start = start;
        span->line = line;
    }
    span->end = end;
    span->next_line = line;
    for (uint32_t i = start; i < end; i++)
        if (source_buffer[i] == '\n') span->next_line++;
}

static void locate_source(uint32_t offset, uint32_t source_size, PrismCCDiagnostic* diagnostic) {
    if (diagnostic == 0) return;
    for (uint32_t i = 0U; i < source_span_count; i++) {
        const SourceSpan* span = &source_spans[i];
        if (offset >= span->start && (offset < span->end
            || (offset == span->end && offset == source_size))) {
            copy_string(diagnostic->path, span->path, sizeof(diagnostic->path));
            diagnostic->line = span->line;
            diagnostic->column = 1U;
            for (uint32_t pos = span->start; pos < offset; pos++) {
                if (source_buffer[pos] == '\n') {
                    diagnostic->line++;
                    diagnostic->column = 1U;
                } else diagnostic->column++;
            }
            return;
        }
    }
}

static int parse_include_directive(const char* line, uint32_t length, char* out_path, uint32_t out_path_capacity) {
    uint32_t pos = 0;
    char terminator;
    uint32_t out_index = 0;

    while (pos < length && (line[pos] == ' ' || line[pos] == '\t')) {
        pos++;
    }

    if (pos >= length || line[pos] != '#') {
        return 0;
    }

    pos++;
    while (pos < length && (line[pos] == ' ' || line[pos] == '\t')) {
        pos++;
    }

    if (pos + 7U > length
        || line[pos + 0U] != 'i'
        || line[pos + 1U] != 'n'
        || line[pos + 2U] != 'c'
        || line[pos + 3U] != 'l'
        || line[pos + 4U] != 'u'
        || line[pos + 5U] != 'd'
        || line[pos + 6U] != 'e') {
        return -1;
    }

    pos += 7U;
    while (pos < length && (line[pos] == ' ' || line[pos] == '\t')) {
        pos++;
    }

    if (pos >= length) {
        return -1;
    }

    if (line[pos] == '"') {
        terminator = '"';
    } else if (line[pos] == '<') {
        terminator = '>';
    } else {
        return -1;
    }

    pos++;
    while (pos < length && line[pos] != terminator) {
        if (out_index + 1U >= out_path_capacity) {
            return -1;
        }

        out_path[out_index++] = line[pos++];
    }

    if (pos >= length || line[pos] != terminator || out_index == 0U) {
        return -1;
    }

    out_path[out_index] = '\0';
    return 1;
}

static int preprocess_file_recursive(const char* absolute_path,
    uint32_t depth,
    uint32_t* io_output_size,
    char* out_error,
    uint32_t out_error_capacity,
    ProjectInput* project) {
    uint32_t file_size = 0;
    uint32_t line_start = 0;
    uint32_t source_line = 1U;

    if (depth >= PRISMCC_MAX_INCLUDE_DEPTH) {
        set_error(out_error, out_error_capacity, "include nesting too deep");
        return -1;
    }

    for (uint32_t i = 0; i < depth; i++) {
        if (string_equals(include_stack[i], absolute_path)) {
            set_error(out_error, out_error_capacity, "cyclic include detected");
            return -1;
        }
    }

    copy_string(include_stack[depth], absolute_path, sizeof(include_stack[depth]));

    if (project != 0 && ++project->files > PRISMCC_PROJECT_FILES_MAX) {
        set_error(out_error, out_error_capacity, "project include count exceeds 32");
        return -1;
    }
    if (project != 0) {
        uint32_t total;
        if (vfs_read_file_segment(absolute_path, 0U, include_file_buffers[depth],
            PRISMCC_MAX_SOURCE_SIZE, &file_size, &total) != 0) {
            project->read_error = 1;
            set_error(out_error, out_error_capacity, depth == 0U
                ? "cannot read startup source" : "cannot read an included file");
            return -1;
        }
        if (total > PRISMCC_MAX_SOURCE_SIZE - project->bytes || file_size != total) {
            set_error(out_error, out_error_capacity, "startup and includes exceed 32 KiB");
            return -1;
        }
        project->bytes += total;
        for (uint32_t i = 0U; i < file_size; i++) {
            unsigned char c = (unsigned char)include_file_buffers[depth][i];
            if ((c < 32U && c != '\t' && c != '\n' && c != '\r') || c > 126U) {
                set_error(out_error, out_error_capacity, "source contains unsupported bytes");
                return -1;
            }
        }
    } else if (vfs_read_file(absolute_path, include_file_buffers[depth],
        sizeof(include_file_buffers[depth]), &file_size) != 0) {
        set_error(out_error, out_error_capacity, "failed to read include file");
        return -1;
    }

    while (line_start < file_size) {
        uint32_t line_end = line_start;
        int include_result;
        char include_path[PRISMCC_MAX_PATH];

        while (line_end < file_size && include_file_buffers[depth][line_end] != '\n') {
            line_end++;
        }

        include_result = parse_include_directive(&include_file_buffers[depth][line_start],
            line_end - line_start,
            include_path,
            sizeof(include_path));

        if (include_result == 1) {
            char base_dir[PRISMCC_MAX_PATH];
            char resolved_include[PRISMCC_MAX_PATH];

            if (include_path[0] == '/' && project == 0) {
                copy_string(resolved_include, include_path, sizeof(resolved_include));
            } else {
                path_directory(absolute_path, base_dir, sizeof(base_dir));
                if (vfs_normalize_path(base_dir, include_path, resolved_include, sizeof(resolved_include)) != 0) {
                    set_error(out_error, out_error_capacity, "invalid include path");
                    return -1;
                }
            }

            if (project != 0) {
                uint32_t i = 0U;
                while (project->root[i] != '\0' && project->root[i] == resolved_include[i]) i++;
                if (project->root[i] != '\0' || resolved_include[i] != '/') {
                    set_error(out_error, out_error_capacity, "include must remain inside the project");
                    return -1;
                }
            }
            if (preprocess_file_recursive(resolved_include, depth + 1U, io_output_size,
                out_error, out_error_capacity, project) != 0) {
                return -1;
            }

            uint32_t start = *io_output_size;
            if (append_source_char('\n', io_output_size, out_error, out_error_capacity) != 0) {
                return -1;
            }
            record_source_span(absolute_path, source_line, start, *io_output_size);
        } else if (include_result == 0) {
            uint32_t start = *io_output_size;
            if (append_source_text(&include_file_buffers[depth][line_start],
                line_end - line_start,
                io_output_size,
                out_error,
                out_error_capacity) != 0) {
                return -1;
            }

            if (line_end < file_size && include_file_buffers[depth][line_end] == '\n') {
                if (append_source_char('\n', io_output_size, out_error, out_error_capacity) != 0) {
                    return -1;
                }
            }
            record_source_span(absolute_path, source_line, start, *io_output_size);
        } else {
            set_error(out_error, out_error_capacity, "unsupported preprocessor directive");
            return -1;
        }

        if (line_end >= file_size) {
            break;
        }

        line_start = line_end + 1U;
        source_line++;
    }

    return 0;
}

static int token_is_name(TokenType type) {
    return type == TOK_IDENTIFIER || type == TOK_MAIN;
}

static int token_is_integer_type(TokenType type) {
    return type == TOK_INT
        || type == TOK_INT8
        || type == TOK_INT16
        || type == TOK_INT32
        || type == TOK_UINT8
        || type == TOK_UINT16
        || type == TOK_UINT32
        || type == TOK_CHAR_TYPE;
}

static int token_is_decl_type(TokenType type) {
    return token_is_integer_type(type)
        || type == TOK_STRING_TYPE
        || type == TOK_FLOAT_TYPE
        || type == TOK_VOID;
}

static LocalType token_to_local_type(TokenType type) {
    if (type == TOK_STRING_TYPE) {
        return LOCAL_TYPE_STRING;
    }

    if (type == TOK_FLOAT_TYPE || type == TOK_FLOAT_NUMBER) {
        return LOCAL_TYPE_FLOAT;
    }

    if (type == TOK_VOID) {
        return LOCAL_TYPE_VOID;
    }

    return LOCAL_TYPE_INT;
}

static int is_class_type(uint8_t type) {
    return type >= LOCAL_TYPE_CLASS_BASE && type < LOCAL_TYPE_CLASS_BASE + PRISMCC_MAX_CLASSES;
}

static int class_derives_from(const PrismCompiler* compiler, uint8_t child, uint8_t base) {
    while (child != 0xFFU && child < compiler->class_count) {
        if (child == base) return 1;
        child = compiler->classes[child].base;
    }
    return 0;
}

static int class_assignable_to(const PrismCompiler* compiler, uint8_t child, uint8_t target) {
    if (class_derives_from(compiler, child, target)) return 1;
    return child < compiler->class_count && target < compiler->class_count
        && compiler->classes[target].is_interface
        && (compiler->classes[child].interfaces & (1U << target)) != 0U;
}

static int types_compatible(const PrismCompiler* compiler, uint8_t target_type, uint8_t source_type) {
    if (target_type == source_type) {
        return 1;
    }

    if (is_class_type(target_type)) {
        if (source_type == LOCAL_TYPE_NULL) return 1;
        if (is_class_type(source_type))
            return class_assignable_to(compiler, (uint8_t)(source_type - LOCAL_TYPE_CLASS_BASE),
                (uint8_t)(target_type - LOCAL_TYPE_CLASS_BASE));
    }
    if (target_type == (uint8_t)LOCAL_TYPE_FLOAT && source_type == (uint8_t)LOCAL_TYPE_INT) {
        return 1;
    }

    return 0;
}

static TokenType keyword_type(const char* text) {
    if (string_equals(text, "int")) {
        return TOK_INT;
    }

    if (string_equals(text, "int8")) {
        return TOK_INT8;
    }

    if (string_equals(text, "int16")) {
        return TOK_INT16;
    }

    if (string_equals(text, "int32")) {
        return TOK_INT32;
    }

    if (string_equals(text, "uint8")) {
        return TOK_UINT8;
    }

    if (string_equals(text, "uint16")) {
        return TOK_UINT16;
    }

    if (string_equals(text, "uint32")) {
        return TOK_UINT32;
    }

    if (string_equals(text, "float")) {
        return TOK_FLOAT_TYPE;
    }

    if (string_equals(text, "void")) {
        return TOK_VOID;
    }

    if (string_equals(text, "char")) {
        return TOK_CHAR_TYPE;
    }

    if (string_equals(text, "main")) {
        return TOK_MAIN;
    }

    if (string_equals(text, "return")) {
        return TOK_RETURN;
    }

    if (string_equals(text, "print")) {
        return TOK_PRINT;
    }

    if (string_equals(text, "print_int")) {
        return TOK_PRINT_INT;
    }

    if (string_equals(text, "print_char")) {
        return TOK_PRINT_CHAR;
    }

    if (string_equals(text, "print_color")) {
        return TOK_PRINT_COLOR;
    }

    if (string_equals(text, "read_text")) {
        return TOK_READ_TEXT;
    }

    if (string_equals(text, "print_input")) {
        return TOK_PRINT_INPUT;
    }

    if (string_equals(text, "input_int")) {
        return TOK_INPUT_INT;
    }

    if (string_equals(text, "input_len")) {
        return TOK_INPUT_LEN;
    }

    if (string_equals(text, "input_eq")) {
        return TOK_INPUT_EQ;
    }

    if (string_equals(text, "string_len")) {
        return TOK_STRING_LEN;
    }

    if (string_equals(text, "string_eq")) {
        return TOK_STRING_EQ;
    }

    if (string_equals(text, "file_read")) {
        return TOK_FILE_READ;
    }

    if (string_equals(text, "file_write")) {
        return TOK_FILE_WRITE;
    }

    if (string_equals(text, "file_append")) {
        return TOK_FILE_APPEND;
    }

    if (string_equals(text, "file_exists")) {
        return TOK_FILE_EXISTS;
    }

    if (string_equals(text, "set_fullscreen")) {
        return TOK_SET_FULLSCREEN;
    }

    if (string_equals(text, "app_should_quit")) {
        return TOK_APP_SHOULD_QUIT;
    }

    if (string_equals(text, "read_key") || string_equals(text, "app_read_key")) {
        return TOK_APP_READ_KEY;
    }

    if (string_equals(text, "app_wait_key_release")) {
        return TOK_APP_WAIT_KEY_RELEASE;
    }

    if (string_equals(text, "app_exit")) {
        return TOK_APP_EXIT;
    }

    if (string_equals(text, "driver_service_call")) {
        return TOK_DRIVER_SERVICE_CALL;
    }

    if (string_equals(text, "driver_service_find")) {
        return TOK_DRIVER_SERVICE_FIND;
    }

    if (string_equals(text, "draw_pixel")) {
        return TOK_DRAW_PIXEL;
    }

    if (string_equals(text, "driver_serial_write")) {
        return TOK_DRIVER_SERIAL_WRITE;
    }

    if (string_equals(text, "driver_serial_read")) {
        return TOK_DRIVER_SERIAL_READ;
    }

    if (string_equals(text, "driver_io_read8")) {
        return TOK_DRIVER_PORT_READ8;
    }

    if (string_equals(text, "driver_io_write8")) {
        return TOK_DRIVER_PORT_WRITE8;
    }

    if (string_equals(text, "driver_mmio_read32")) {
        return TOK_DRIVER_MMIO_READ32;
    }

    if (string_equals(text, "driver_mmio_write32")) {
        return TOK_DRIVER_MMIO_WRITE32;
    }

    if (string_equals(text, "driver_pci_find")) {
        return TOK_DRIVER_PCI_FIND;
    }

    if (string_equals(text, "driver_pci_read_config32")) {
        return TOK_DRIVER_PCI_READ_CONFIG32;
    }

    if (string_equals(text, "driver_pci_read_bar32")) {
        return TOK_DRIVER_PCI_READ_BAR32;
    }

    if (string_equals(text, "driver_pci_claim")) {
        return TOK_DRIVER_PCI_CLAIM;
    }

    if (string_equals(text, "driver_pci_enable")) {
        return TOK_DRIVER_PCI_ENABLE;
    }

    if (string_equals(text, "driver_pci_disable")) {
        return TOK_DRIVER_PCI_DISABLE;
    }

    if (string_equals(text, "driver_pci_claim_io_bar")) {
        return TOK_DRIVER_PCI_CLAIM_IO_BAR;
    }

    if (string_equals(text, "driver_pci_claim_mmio_bar")) {
        return TOK_DRIVER_PCI_CLAIM_MMIO_BAR;
    }

    if (string_equals(text, "driver_pci_io_read")) {
        return TOK_DRIVER_PCI_IO_READ;
    }

    if (string_equals(text, "driver_pci_io_write")) {
        return TOK_DRIVER_PCI_IO_WRITE;
    }

    if (string_equals(text, "driver_pci_mmio_read32")) {
        return TOK_DRIVER_PCI_MMIO_READ32;
    }

    if (string_equals(text, "driver_pci_mmio_write32")) {
        return TOK_DRIVER_PCI_MMIO_WRITE32;
    }

    if (string_equals(text, "driver_dma_alloc")) {
        return TOK_DRIVER_DMA_ALLOC;
    }

    if (string_equals(text, "driver_dma_alloc_below")) {
        return TOK_DRIVER_DMA_ALLOC_BELOW;
    }

    if (string_equals(text, "driver_dma_phys")) {
        return TOK_DRIVER_DMA_PHYSICAL;
    }

    if (string_equals(text, "driver_dma_read")) {
        return TOK_DRIVER_DMA_READ;
    }

    if (string_equals(text, "driver_dma_write")) {
        return TOK_DRIVER_DMA_WRITE;
    }

    if (string_equals(text, "driver_dma_free")) {
        return TOK_DRIVER_DMA_FREE;
    }

    if (string_equals(text, "driver_should_stop")) {
        return TOK_DRIVER_SHOULD_STOP;
    }

    if (string_equals(text, "driver_state_read")) {
        return TOK_DRIVER_STATE_READ;
    }

    if (string_equals(text, "driver_state_write")) {
        return TOK_DRIVER_STATE_WRITE;
    }

    if (string_equals(text, "driver_pci_subscribe_irq")) {
        return TOK_DRIVER_PCI_SUBSCRIBE_IRQ;
    }

    if (string_equals(text, "driver_irq_read")) {
        return TOK_DRIVER_IRQ_READ;
    }

    if (string_equals(text, "driver_irq_dropped")) {
        return TOK_DRIVER_IRQ_DROPPED;
    }

    if (string_equals(text, "driver_irq_ack")) {
        return TOK_DRIVER_IRQ_ACK;
    }

    if (string_equals(text, "string")) {
        return TOK_STRING_TYPE;
    }

    if (string_equals(text, "if")) {
        return TOK_IF;
    }

    if (string_equals(text, "else")) {
        return TOK_ELSE;
    }

    if (string_equals(text, "while")) {
        return TOK_WHILE;
    }

    if (string_equals(text, "for")) {
        return TOK_FOR;
    }

    if (string_equals(text, "struct")) {
        return TOK_STRUCT;
    }

    if (string_equals(text, "class")) {
        return TOK_CLASS;
    }
    if (string_equals(text, "interface")) return TOK_INTERFACE;
    if (string_equals(text, "where")) return TOK_WHERE;
    if (string_equals(text, "public")) return TOK_PUBLIC;
    if (string_equals(text, "private")) return TOK_PRIVATE;
    if (string_equals(text, "protected")) return TOK_PROTECTED;
    if (string_equals(text, "virtual")) return TOK_VIRTUAL;
    if (string_equals(text, "override")) return TOK_OVERRIDE;
    if (string_equals(text, "abstract")) return TOK_ABSTRACT;
    if (string_equals(text, "static")) return TOK_STATIC;
    if (string_equals(text, "new")) return TOK_NEW;
    if (string_equals(text, "this")) return TOK_THIS;
    if (string_equals(text, "base")) return TOK_BASE;
    if (string_equals(text, "null")) return TOK_NULL;

    if (string_equals(text, "system")) {
        return TOK_SYSTEM;
    }

    return TOK_IDENTIFIER;
}

static void lexer_skip_ws(Lexer* lexer) {
    while (lexer->position < lexer->length) {
        char c = lexer->src[lexer->position];

        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            if (c == '\n') {
                lexer->line++;
            }
            lexer->position++;
            continue;
        }

        if (c == '/' && (lexer->position + 1U) < lexer->length && lexer->src[lexer->position + 1U] == '/') {
            lexer->position += 2U;
            while (lexer->position < lexer->length && lexer->src[lexer->position] != '\n') {
                lexer->position++;
            }
            continue;
        }

        break;
    }
}

static Token lexer_next(Lexer* lexer, const char** out_error) {
    Token token;
    uint32_t text_index = 0;

    token.type = TOK_EOF;
    token.text[0] = '\0';
    token.number = 0;
    lexer_skip_ws(lexer);
    token.line = lexer->line;
    token.offset = lexer->position;

    if (lexer->position >= lexer->length) {
        token.type = TOK_EOF;
        return token;
    }

    {
        char c = lexer->src[lexer->position++];

        if (is_alpha(c)) {
            token.text[text_index++] = c;
            while (lexer->position < lexer->length
                && (is_alpha(lexer->src[lexer->position]) || is_digit(lexer->src[lexer->position]))) {
                if (text_index + 1U >= PRISMCC_MAX_TOKEN_TEXT) {
                    *out_error = "identifier too long";
                    return token;
                }

                token.text[text_index++] = lexer->src[lexer->position++];
            }

            token.text[text_index] = '\0';
            token.type = keyword_type(token.text);
            if (token.type == TOK_IDENTIFIER && lexer->generic_scope != 0U) {
                uint32_t owner = (uint32_t)lexer->generic_scope - 1U;
                if (owner < compiler.class_count && compiler.classes[owner].generic != 0U) {
                    ClassDef* instance = &compiler.classes[owner];
                    GenericType* generic = &compiler.generic_types[instance->generic - 1U];
                    for (uint32_t i = 0U; i < generic->parameter_count; i++) {
                        if (!string_equals(token.text, generic->parameters[i])) continue;
                        uint8_t actual = instance->generic_args[i];
                        if (is_class_type(actual)) {
                            copy_string(token.text, compiler.classes[actual - LOCAL_TYPE_CLASS_BASE].name,
                                sizeof(token.text));
                        } else {
                            const char* replacement = actual == LOCAL_TYPE_INT ? "int"
                                : actual == LOCAL_TYPE_FLOAT ? "float" : "string";
                            copy_string(token.text, replacement, sizeof(token.text));
                            token.type = keyword_type(token.text);
                        }
                        break;
                    }
                }
            }
            return token;
        }

        if (is_digit(c)) {
            if (c == '0'
                && lexer->position < lexer->length
                && (lexer->src[lexer->position] == 'x' || lexer->src[lexer->position] == 'X')) {
                uint32_t value = 0U;
                uint32_t digits = 0U;
                lexer->position++;
                while (lexer->position < lexer->length) {
                    int digit = hex_digit_value(lexer->src[lexer->position]);
                    if (digit < 0) {
                        break;
                    }
                    value = (value << 4) | (uint32_t)digit;
                    lexer->position++;
                    digits++;
                }
                if (digits == 0U) {
                    *out_error = "expected hexadecimal digits";
                    return token;
                }
                token.type = TOK_NUMBER;
                token.number = (int32_t)value;
                return token;
            }

            int32_t value = (int32_t)(c - '0');
            int is_float = 0;
            int32_t frac = 0;
            int frac_digits = 0;
            while (lexer->position < lexer->length && is_digit(lexer->src[lexer->position])) {
                value = value * 10 + (int32_t)(lexer->src[lexer->position] - '0');
                lexer->position++;
            }

            if (lexer->position + 1U < lexer->length
                && lexer->src[lexer->position] == '.'
                && is_digit(lexer->src[lexer->position + 1U])) {
                is_float = 1;
                lexer->position++;

                while (lexer->position < lexer->length && is_digit(lexer->src[lexer->position])) {
                    if (frac_digits < 3) {
                        frac = frac * 10 + (int32_t)(lexer->src[lexer->position] - '0');
                        frac_digits++;
                    }
                    lexer->position++;
                }

                while (frac_digits < 3) {
                    frac *= 10;
                    frac_digits++;
                }
            }

            token.type = is_float ? TOK_FLOAT_NUMBER : TOK_NUMBER;
            token.number = is_float ? (value * PRISMCC_FLOAT_SCALE + frac) : value;
            return token;
        }

        switch (c) {
            case '(': token.type = TOK_LPAREN; return token;
            case ')': token.type = TOK_RPAREN; return token;
            case '[': token.type = TOK_LBRACKET; return token;
            case ']': token.type = TOK_RBRACKET; return token;
            case '{': token.type = TOK_LBRACE; return token;
            case '}': token.type = TOK_RBRACE; return token;
            case ';': token.type = TOK_SEMI; return token;
            case ',': token.type = TOK_COMMA; return token;
            case ':': token.type = TOK_COLON; return token;
            case '.': token.type = TOK_DOT; return token;
            case '+':
                if (lexer->position < lexer->length && lexer->src[lexer->position] == '+') {
                    lexer->position++;
                    token.type = TOK_PLUSPLUS;
                } else {
                    token.type = TOK_PLUS;
                }
                return token;
            case '-':
                if (lexer->position < lexer->length && lexer->src[lexer->position] == '-') {
                    lexer->position++;
                    token.type = TOK_MINUSMINUS;
                } else {
                    token.type = TOK_MINUS;
                }
                return token;
            case '*': token.type = TOK_STAR; return token;
            case '/': token.type = TOK_SLASH; return token;
            case '%': token.type = TOK_PERCENT; return token;
            case '&': token.type = TOK_BIT_AND; return token;
            case '|': token.type = TOK_BIT_OR; return token;
            case '^': token.type = TOK_BIT_XOR; return token;
            case '~': token.type = TOK_BIT_NOT; return token;
            case '=':
                if (lexer->position < lexer->length && lexer->src[lexer->position] == '=') {
                    lexer->position++;
                    token.type = TOK_EQEQ;
                } else {
                    token.type = TOK_ASSIGN;
                }
                return token;
            case '!':
                if (lexer->position < lexer->length && lexer->src[lexer->position] == '=') {
                    lexer->position++;
                    token.type = TOK_NEQ;
                    return token;
                }

                *out_error = "unexpected character";
                return token;
            case '<':
                if (lexer->position < lexer->length && lexer->src[lexer->position] == '<') {
                    lexer->position++;
                    token.type = TOK_SHIFT_LEFT;
                } else if (lexer->position < lexer->length && lexer->src[lexer->position] == '=') {
                    lexer->position++;
                    token.type = TOK_LTE;
                } else {
                    token.type = TOK_LT;
                }
                return token;
            case '>':
                if (lexer->position < lexer->length && lexer->src[lexer->position] == '>') {
                    lexer->position++;
                    token.type = TOK_SHIFT_RIGHT;
                } else if (lexer->position < lexer->length && lexer->src[lexer->position] == '=') {
                    lexer->position++;
                    token.type = TOK_GTE;
                } else {
                    token.type = TOK_GT;
                }
                return token;
            case '"':
                while (lexer->position < lexer->length) {
                    char sc = lexer->src[lexer->position++];

                    if (sc == '"') {
                        token.text[text_index] = '\0';
                        token.type = TOK_STRING;
                        return token;
                    }

                    if (sc == '\\') {
                        if (lexer->position >= lexer->length) {
                            *out_error = "unterminated string";
                            return token;
                        }

                        sc = lexer->src[lexer->position++];
                        if (sc == 'n') {
                            sc = '\n';
                        } else if (sc == 't') {
                            sc = '\t';
                        }
                    }

                    if (text_index + 1U >= PRISMCC_MAX_TOKEN_TEXT) {
                        *out_error = "string too long";
                        return token;
                    }

                    token.text[text_index++] = sc;
                }

                *out_error = "unterminated string";
                return token;
            case '\'': {
                char sc;

                if (lexer->position >= lexer->length) {
                    *out_error = "unterminated char literal";
                    return token;
                }

                if (lexer->src[lexer->position] == '\'') {
                    *out_error = "char literal must contain one character";
                    return token;
                }

                sc = lexer->src[lexer->position++];
                if (sc == '\\') {
                    if (lexer->position >= lexer->length) {
                        *out_error = "unterminated char literal escape";
                        return token;
                    }

                    sc = lexer->src[lexer->position++];
                    if (sc == 'n') {
                        sc = '\n';
                    } else if (sc == 't') {
                        sc = '\t';
                    } else if (sc == '\\') {
                        sc = '\\';
                    } else if (sc == '\'') {
                        sc = '\'';
                    }
                }

                if (lexer->position >= lexer->length || lexer->src[lexer->position] != '\'') {
                    *out_error = "char literal must contain one character";
                    return token;
                }

                lexer->position++;
                token.type = TOK_NUMBER;
                token.number = (int32_t)(uint8_t)sc;
                return token;
            }
            default:
                *out_error = "unexpected character";
                return token;
        }
    }
}

static void next_token(PrismCompiler* compiler) {
    const char* lexer_error = 0;

    compiler->lexer.current = lexer_next(&compiler->lexer, &lexer_error);
    if (lexer_error != 0 && compiler->error == 0) {
        compiler->error = lexer_error;
        compiler->error_has_location = 1U;
    } else if (compiler->application_mode && compiler->error == 0) {
        TokenType type = compiler->lexer.current.type;
        if (compiler->gui_mode && ((type >= TOK_PRINT && type <= TOK_INPUT_EQ) || type == TOK_APP_READ_KEY)) {
            compiler->error = "console input/output is unavailable in GUI Applications; use gui_*";
            compiler->error_has_location = 1U;
        } else if ((type >= TOK_FILE_READ && type <= TOK_DRIVER_IRQ_ACK
                && type != TOK_APP_READ_KEY && type != TOK_APP_EXIT)
            || type == TOK_INPUT_INT) {
            compiler->error = "not available in Application projects; see the Application API reference";
            compiler->error_has_location = 1U;
        }
    }
}

static int expect(PrismCompiler* compiler, TokenType type, const char* message) {
    if (compiler->error != 0) {
        return -1;
    }

    if (compiler->lexer.current.type != type) {
        compiler->error = message;
        compiler->error_has_location = 1U;
        return -1;
    }

    next_token(compiler);
    return 0;
}

static int emit_u8(PrismCompiler* compiler, uint8_t value) {
    if (compiler->code_size >= PRISMCC_MAX_CODE_SIZE) {
        compiler->error = "code buffer full";
        return -1;
    }

    compiler->code[compiler->code_size++] = value;
    return 0;
}

static int emit_u16(PrismCompiler* compiler, uint16_t value) {
    if (emit_u8(compiler, (uint8_t)(value & 0xFFU)) != 0) {
        return -1;
    }

    return emit_u8(compiler, (uint8_t)((value >> 8) & 0xFFU));
}

static int emit_u32(PrismCompiler* compiler, uint32_t value) {
    if (emit_u8(compiler, (uint8_t)(value & 0xFFU)) != 0) {
        return -1;
    }
    if (emit_u8(compiler, (uint8_t)((value >> 8) & 0xFFU)) != 0) {
        return -1;
    }
    if (emit_u8(compiler, (uint8_t)((value >> 16) & 0xFFU)) != 0) {
        return -1;
    }
    return emit_u8(compiler, (uint8_t)((value >> 24) & 0xFFU));
}

static void patch_u32_at(PrismCompiler* compiler, uint32_t offset, uint32_t value) {
    if (offset + 4U > compiler->code_size) {
        compiler->error = "internal patch range error";
        return;
    }

    compiler->code[offset] = (uint8_t)(value & 0xFFU);
    compiler->code[offset + 1U] = (uint8_t)((value >> 8) & 0xFFU);
    compiler->code[offset + 2U] = (uint8_t)((value >> 16) & 0xFFU);
    compiler->code[offset + 3U] = (uint8_t)((value >> 24) & 0xFFU);
}

static int emit_jump_placeholder(PrismCompiler* compiler, uint8_t opcode, uint32_t* out_immediate_offset) {
    if (emit_u8(compiler, opcode) != 0) {
        return -1;
    }

    *out_immediate_offset = compiler->code_size;
    return emit_u32(compiler, 0U);
}

static int add_data(PrismCompiler* compiler, const char* bytes, uint16_t length, uint16_t* out_offset) {
    uint32_t end = compiler->data_size + (uint32_t)length;

    if (end > PRISMCC_MAX_DATA_SIZE) {
        compiler->error = "data section full";
        return -1;
    }

    *out_offset = (uint16_t)compiler->data_size;
    for (uint32_t i = 0; i < (uint32_t)length; i++) {
        compiler->data[compiler->data_size + i] = (uint8_t)bytes[i];
    }

    compiler->data_size = end;
    return 0;
}

static Local* find_local_entry(PrismCompiler* compiler, const char* name) {
    for (uint32_t i = 0; i < compiler->local_count; i++) {
        if (string_equals(compiler->locals[i].name, name)) {
            return &compiler->locals[i];
        }
    }

    return 0;
}

static StructDef* find_struct_def(PrismCompiler* compiler, const char* name) {
    for (uint32_t i = 0; i < compiler->struct_count; i++) {
        if (string_equals(compiler->structs[i].name, name)) {
            return &compiler->structs[i];
        }
    }

    return 0;
}

static int find_class(const PrismCompiler* compiler, const char* name) {
    for (uint32_t i = 0U; i < compiler->class_count; i++)
        if (string_equals(compiler->classes[i].name, name)) return (int)i;
    return -1;
}

static int find_generic_type(const PrismCompiler* compiler, const char* name) {
    for (uint32_t i = 0U; i < compiler->generic_count; i++)
        if (string_equals(compiler->generic_types[i].name, name)) return (int)i;
    return -1;
}

static int starts_generic_type(const PrismCompiler* compiler) {
    if (!token_is_name(compiler->lexer.current.type)
        || find_generic_type(compiler, compiler->lexer.current.text) < 0) return 0;
    Lexer peek = compiler->lexer;
    const char* error = 0;
    Token next = lexer_next(&peek, &error);
    return error == 0 && next.type == TOK_LT;
}

static int instantiate_generic(PrismCompiler* compiler, uint8_t generic, const uint8_t* arguments);

static int class_field_index(const ClassDef* def, const char* name) {
    for (uint32_t i = 0U; i < def->field_count; i++)
        if (string_equals(def->fields[i].name, name)) return (int)i;
    return -1;
}

static int class_property_index(const PrismCompiler* compiler, uint8_t owner, const char* name) {
    uint32_t remaining = compiler->classes[owner].is_interface
        ? compiler->classes[owner].interfaces : 0U;
    while (owner != 0xFFU) {
        for (uint32_t i = 0U; i < compiler->property_count; i++)
            if (compiler->properties[i].owner == owner
                && string_equals(compiler->properties[i].name, name)) return (int)i;
        if (compiler->classes[owner].base != 0xFFU) {
            owner = compiler->classes[owner].base;
        } else {
            owner = 0xFFU;
            for (uint32_t i = 0U; i < compiler->class_count; i++)
                if (remaining & (1U << i)) {
                    remaining &= ~(1U << i);
                    owner = (uint8_t)i;
                    break;
                }
        }
    }
    return -1;
}

static int class_static_field_index(const PrismCompiler* compiler, uint8_t owner, const char* name) {
    while (owner != 0xFFU) {
        for (uint32_t i = 0U; i < compiler->static_field_count; i++)
            if (compiler->static_fields[i].owner == owner
                && string_equals(compiler->static_fields[i].name, name)) return (int)i;
        owner = compiler->classes[owner].base;
    }
    return -1;
}

static int class_accessible(const PrismCompiler* compiler, uint8_t owner, uint8_t access) {
    if (access == CLASS_ACCESS_DEFAULT)
        access = compiler->classes[owner].legacy ? CLASS_ACCESS_PUBLIC : CLASS_ACCESS_PRIVATE;
    if (access == CLASS_ACCESS_PUBLIC) return 1;
    if (compiler->current_class == 0xFFU) return 0;
    if (access == CLASS_ACCESS_PRIVATE) return compiler->current_class == owner;
    return class_derives_from(compiler, compiler->current_class, owner);
}

static int parse_type(PrismCompiler* compiler, uint8_t* result, int allow_void);

static int parse_type_inner(PrismCompiler* compiler, uint8_t* result, int allow_void) {
    TokenType token = compiler->lexer.current.type;
    if (token_is_decl_type(token)) {
        if (token == TOK_VOID && !allow_void) {
            compiler->error = "void is not a value type";
            return -1;
        }
        *result = (uint8_t)token_to_local_type(token);
        next_token(compiler);
        return 0;
    }
    if (token == TOK_CLASS) next_token(compiler);
    if (token_is_name(compiler->lexer.current.type)) {
        int generic = find_generic_type(compiler, compiler->lexer.current.text);
        if (generic >= 0) {
            uint8_t arguments[PRISMCC_MAX_GENERIC_PARAMS], count = 0U;
            int instance;
            next_token(compiler);
            if (expect(compiler, TOK_LT, "expected '<' after generic type") != 0) return -1;
            for (;;) {
                if (count >= PRISMCC_MAX_GENERIC_PARAMS
                    || parse_type(compiler, &arguments[count], 0) != 0) {
                    if (compiler->error == 0) compiler->error = "invalid generic type arguments";
                    return -1;
                }
                count++;
                if (compiler->lexer.current.type != TOK_COMMA) break;
                next_token(compiler);
            }
            if (compiler->lexer.current.type == TOK_SHIFT_RIGHT) {
                compiler->lexer.position--;
                compiler->lexer.current.type = TOK_GT;
            }
            if (expect(compiler, TOK_GT, "expected '>' after generic arguments") != 0) return -1;
            if (count != compiler->generic_types[generic].parameter_count) {
                compiler->error = "wrong number of generic type arguments";
                return -1;
            }
            instance = instantiate_generic(compiler, (uint8_t)generic, arguments);
            if (instance < 0) return -1;
            *result = (uint8_t)(LOCAL_TYPE_CLASS_BASE + instance);
            return 0;
        }
        int index = find_class(compiler, compiler->lexer.current.text);
        if (index >= 0) {
            *result = (uint8_t)(LOCAL_TYPE_CLASS_BASE + index);
            next_token(compiler);
            return 0;
        }
    }
    compiler->error = "unknown type";
    return -1;
}

static int parse_type(PrismCompiler* compiler, uint8_t* result, int allow_void) {
    if (compiler->type_depth >= PRISMCC_PROJECT_NESTING_MAX) {
        compiler->error = "generic type nesting is too deep";
        return -1;
    }
    compiler->type_depth++;
    int status = parse_type_inner(compiler, result, allow_void);
    compiler->type_depth--;
    return status;
}

static int method_signature_equal(const ClassMethod* method, const char* name,
    uint8_t count, const uint8_t* types) {
    if (!string_equals(method->name, name) || method->param_count != count) return 0;
    for (uint32_t i = 0U; i < count; i++)
        if (method->param_types[i] != types[i]) return 0;
    return 1;
}

static int find_declared_method(const PrismCompiler* compiler, uint8_t owner, const char* name,
    uint8_t count, const uint8_t* types) {
    for (uint32_t i = 0U; i < compiler->method_count; i++) {
        const ClassMethod* method = &compiler->methods[i];
        if (method->owner == owner && method_signature_equal(method, name, count, types)) return (int)i;
    }
    return -1;
}

static int find_inherited_method(const PrismCompiler* compiler, uint8_t owner, const char* name,
    uint8_t count, const uint8_t* types) {
    while (owner != 0xFFU) {
        int index = find_declared_method(compiler, owner, name, count, types);
        if (index >= 0 && !(compiler->methods[index].flags & METHOD_CONSTRUCTOR)) return index;
        owner = compiler->classes[owner].base;
    }
    return -1;
}


static int find_struct_field_index(const StructDef* def, const char* field_name) {
    for (uint32_t i = 0; i < def->field_count; i++) {
        if (string_equals(def->fields[i].name, field_name)) {
            return (int)i;
        }
    }

    return -1;
}

static const StructField* find_struct_field(const StructDef* def, const char* field_name) {
    int index = find_struct_field_index(def, field_name);
    if (index < 0) {
        return 0;
    }

    return &def->fields[(uint32_t)index];
}

static int add_struct_def(PrismCompiler* compiler, const char* name, StructDef** out_struct) {
    if (compiler->struct_count >= PRISMCC_MAX_STRUCTS) {
        compiler->error = "too many struct definitions";
        return -1;
    }

    if (find_struct_def(compiler, name) != 0 || find_class(compiler, name) >= 0
        || find_generic_type(compiler, name) >= 0) {
        compiler->error = "duplicate struct definition";
        return -1;
    }

    copy_string(compiler->structs[compiler->struct_count].name,
        name,
        sizeof(compiler->structs[compiler->struct_count].name));
    compiler->structs[compiler->struct_count].field_count = 0;
    *out_struct = &compiler->structs[compiler->struct_count];
    compiler->struct_count++;
    return 0;
}

static int find_local(PrismCompiler* compiler, const char* name) {
    Local* local = find_local_entry(compiler, name);
    return local != 0 ? (int)local->index : -1;
}

static int add_local(PrismCompiler* compiler, const char* name, LocalType type, uint16_t* out_index) {
    if (compiler->local_count >= PRISMCC_MAX_LOCALS) {
        compiler->error = "too many locals";
        return -1;
    }

    if (find_local(compiler, name) >= 0) {
        compiler->error = "duplicate local";
        return -1;
    }

    copy_string(compiler->locals[compiler->local_count].name, name, sizeof(compiler->locals[compiler->local_count].name));
    compiler->locals[compiler->local_count].index = (uint16_t)compiler->local_count;
    compiler->locals[compiler->local_count].type = (uint8_t)type;
    compiler->locals[compiler->local_count].struct_index = 0xFFU;
    compiler->locals[compiler->local_count].array_value_type = (uint8_t)LOCAL_TYPE_INT;
    compiler->locals[compiler->local_count].array_struct_index = 0xFFU;
    *out_index = (uint16_t)compiler->local_count;
    compiler->local_count++;
    return 0;
}

static uint32_t make_literal_string_descriptor(uint16_t offset, uint16_t length) {
    return ((uint32_t)offset << 16) | (uint32_t)length;
}

static int signature_types_equal(const uint8_t* left, const uint8_t* right, uint8_t count) {
    for (uint32_t i = 0; i < count; i++) {
        if (left[i] != right[i]) {
            return 0;
        }
    }

    return 1;
}

static int find_function_overload(PrismCompiler* compiler, const char* name, uint8_t arg_count, const uint8_t* arg_types) {
    for (uint32_t i = 0; i < compiler->function_count; i++) {
        if (!string_equals(compiler->functions[i].name, name)) {
            continue;
        }

        if (compiler->functions[i].param_count != arg_count) {
            continue;
        }

        if (signature_types_equal(compiler->functions[i].param_types, arg_types, arg_count)) {
            return (int)i;
        }
    }

    return -1;
}

static int parameters_more_specific(const PrismCompiler* compiler,
    const uint8_t* left, const uint8_t* right, uint8_t count) {
    int better = 0;
    for (uint32_t i = 0U; i < count; i++) {
        if (left[i] == right[i]) continue;
        if (!types_compatible(compiler, right[i], left[i])) return 0;
        better = 1;
    }
    return better;
}

static int resolve_function_overload(PrismCompiler* compiler, const char* name,
    uint8_t arg_count, const uint8_t* arg_types) {
    int candidates[PRISMCC_MAX_FUNCTIONS], count = 0, best = -1;
    for (uint32_t i = 0U; i < compiler->function_count; i++) {
        FunctionDef* function = &compiler->functions[i];
        int match = 1;
        if (!string_equals(function->name, name) || function->param_count != arg_count) continue;
        for (uint32_t p = 0U; p < arg_count; p++) {
            if (!types_compatible(compiler, function->param_types[p], arg_types[p])
                || (function->param_types[p] == LOCAL_TYPE_FLOAT && arg_types[p] == LOCAL_TYPE_INT)) {
                match = 0;
                break;
            }
        }
        if (match) candidates[count++] = (int)i;
    }
    for (int i = 0; i < count; i++) {
        int dominated = 0;
        for (int j = 0; j < count; j++)
            if (i != j && parameters_more_specific(compiler,
                compiler->functions[candidates[j]].param_types,
                compiler->functions[candidates[i]].param_types, arg_count)) dominated = 1;
        if (!dominated) {
            if (best >= 0) {
                compiler->error = "ambiguous function overload";
                return -1;
            }
            best = candidates[i];
        }
    }
    return best;
}


static int add_function(PrismCompiler* compiler,
    const char* name,
    uint32_t entry_offset,
    uint8_t param_count,
    LocalType return_type,
    const uint8_t* param_types) {
    if (compiler->function_count >= PRISMCC_MAX_FUNCTIONS) {
        compiler->error = "too many functions";
        return -1;
    }

    if (find_function_overload(compiler, name, param_count, param_types) >= 0) {
        compiler->error = "duplicate function signature";
        return -1;
    }

    copy_string(compiler->functions[compiler->function_count].name, name, sizeof(compiler->functions[compiler->function_count].name));
    compiler->functions[compiler->function_count].entry_offset = entry_offset;
    compiler->functions[compiler->function_count].param_count = param_count;
    compiler->functions[compiler->function_count].return_type = (uint8_t)return_type;
    for (uint32_t i = 0; i < param_count; i++) {
        compiler->functions[compiler->function_count].param_types[i] = param_types[i];
    }
    compiler->function_count++;
    return 0;
}

static int add_call_patch(PrismCompiler* compiler,
    const char* callee,
    uint32_t immediate_offset,
    uint8_t arg_count,
    const uint8_t* arg_types,
    int expects_value) {
    if (compiler->call_patch_count >= PRISMCC_MAX_CALL_PATCHES) {
        compiler->error = "too many call sites";
        return -1;
    }

    copy_string(compiler->call_patches[compiler->call_patch_count].callee,
        callee,
        sizeof(compiler->call_patches[compiler->call_patch_count].callee));
    compiler->call_patches[compiler->call_patch_count].code_immediate_offset = immediate_offset;
    compiler->call_patches[compiler->call_patch_count].arg_count = arg_count;
    compiler->call_patches[compiler->call_patch_count].expects_value = expects_value ? 1U : 0U;
    for (uint32_t i = 0; i < arg_count; i++) {
        compiler->call_patches[compiler->call_patch_count].arg_types[i] = arg_types[i];
    }
    compiler->call_patch_count++;
    return 0;
}

static int emit_call_by_name(PrismCompiler* compiler, const char* name, uint8_t arg_count, const uint8_t* arg_types) {
    uint32_t patch_offset;

    if (emit_u8(compiler, BCVM_OP_CALL_ARGS) != 0) {
        return -1;
    }

    patch_offset = compiler->code_size;
    if (emit_u32(compiler, 0U) != 0) {
        return -1;
    }

    if (emit_u8(compiler, arg_count) != 0) {
        return -1;
    }

    return add_call_patch(compiler, name, patch_offset, arg_count, arg_types, 0);
}

static int parse_expression(PrismCompiler* compiler);
static int parse_statement(PrismCompiler* compiler, int* saw_return);

static int enter_syntax(PrismCompiler* compiler) {
    if (!compiler->bounded) return 0;
    if (compiler->nesting == PRISMCC_PROJECT_NESTING_MAX) {
        compiler->error = "project syntax nests too deeply";
        compiler->error_has_location = 1U;
        return -1;
    }
    compiler->nesting++;
    return 0;
}

static int leave_syntax(PrismCompiler* compiler, int result) {
    if (compiler->bounded) compiler->nesting--;
    return result;
}

typedef struct {
    const char* name;
    uint8_t arity, string_arguments, string_result;
} ApplicationCall;

#define APPLICATION_SIGNATURE(id, name, arity, arguments, result) [id] = {#name, arity, arguments, result},
static const ApplicationCall application_calls[] = {
    PRISM_APPLICATION_CALLS(APPLICATION_SIGNATURE)
    PRISM_GUI_CALLS(APPLICATION_SIGNATURE)
};
#undef APPLICATION_SIGNATURE

static int application_call(const char* name) {
    for (uint32_t i = 0U; i < APP_API_CALL_COUNT; i++)
        if (string_equals(name, application_calls[i].name)) return (int)i;
    return -1;
}

static uint8_t guess_expression_type(PrismCompiler* compiler);
static int resolve_method(PrismCompiler* compiler, uint8_t owner, const char* name,
    uint8_t count, const uint8_t* types, int constructor);

static int skip_generic_type_tokens(PrismCompiler* compiler, Lexer* peek, Token* token, const char** error) {
    if (!token_is_name(token->type) || find_generic_type(compiler, token->text) < 0) return 0;
    Lexer scan = *peek;
    Token next = lexer_next(&scan, error);
    if (*error != 0 || next.type != TOK_LT) return 0;
    uint32_t depth = 1U;
    while (depth != 0U && *error == 0) {
        next = lexer_next(&scan, error);
        if (next.type == TOK_EOF) return 0;
        if (next.type == TOK_LT) depth++;
        else if (next.type == TOK_GT) depth--;
        else if (next.type == TOK_SHIFT_RIGHT) {
            if (depth == 1U) {
                scan.position--;
                depth = 0U;
            } else depth -= 2U;
        }
    }
    *peek = scan;
    *token = lexer_next(peek, error);
    return 1;
}

static int infer_call_arguments(PrismCompiler* compiler, Lexer* peek,
    uint8_t* count, uint8_t* types, uint32_t capacity) {
    const char* error = 0;
    Token token = lexer_next(peek, &error);
    *count = 0U;
    while (error == 0 && token.type != TOK_RPAREN && token.type != TOK_EOF) {
        Lexer saved = compiler->lexer;
        uint32_t parentheses = 0U, brackets = 0U;
        if (*count >= capacity) return -1;
        compiler->lexer = *peek;
        compiler->lexer.current = token;
        types[(*count)++] = guess_expression_type(compiler);
        compiler->lexer = saved;
        while (error == 0 && token.type != TOK_EOF) {
            if (skip_generic_type_tokens(compiler, peek, &token, &error)) continue;
            if (parentheses == 0U && brackets == 0U
                && (token.type == TOK_COMMA || token.type == TOK_RPAREN)) break;
            if (token.type == TOK_LPAREN) parentheses++;
            else if (token.type == TOK_RPAREN && parentheses > 0U) parentheses--;
            else if (token.type == TOK_LBRACKET) brackets++;
            else if (token.type == TOK_RBRACKET && brackets > 0U) brackets--;
            token = lexer_next(peek, &error);
        }
        if (token.type != TOK_COMMA) break;
        token = lexer_next(peek, &error);
    }
    return error == 0 && token.type == TOK_RPAREN ? 0 : -1;
}

static uint8_t infer_class_tail(PrismCompiler* compiler, uint8_t result, Lexer* peek, Token following) {
    const char* error = 0;
    while (error == 0 && following.type == TOK_DOT && is_class_type(result)) {
        Token member = lexer_next(peek, &error);
        uint8_t owner = (uint8_t)(result - LOCAL_TYPE_CLASS_BASE);
        int field = class_field_index(&compiler->classes[owner], member.text);
        following = lexer_next(peek, &error);
        if (following.type == TOK_LPAREN) {
            uint8_t count, types[PRISMCC_MAX_METHOD_PARAMS];
            const char* saved_error = compiler->error;
            int method;
            if (infer_call_arguments(compiler, peek, &count, types, PRISMCC_MAX_METHOD_PARAMS) != 0)
                return LOCAL_TYPE_INT;
            method = resolve_method(compiler, owner, member.text, count, types, 0);
            compiler->error = saved_error;
            if (method < 0) return LOCAL_TYPE_INT;
            result = compiler->methods[method].return_type;
            following = lexer_next(peek, &error);
        } else {
            int property = class_property_index(compiler, owner, member.text);
            int static_field = class_static_field_index(compiler, owner, member.text);
            if (field >= 0) result = compiler->classes[owner].fields[field].type;
            else if (property >= 0) result = compiler->properties[property].type;
            else if (static_field >= 0) result = compiler->static_fields[static_field].type;
            else return LOCAL_TYPE_INT;
        }
    }
    return result;
}

static uint8_t guess_primary_type(PrismCompiler* compiler) {
    TokenType type = compiler->lexer.current.type;

    if (type == TOK_NULL) return LOCAL_TYPE_NULL;
    if (starts_generic_type(compiler)) {
        Lexer saved = compiler->lexer, peek;
        uint8_t result;
        if (parse_type(compiler, &result, 0) != 0) {
            compiler->lexer = saved;
            return LOCAL_TYPE_INT;
        }
        peek = compiler->lexer;
        compiler->lexer = saved;
        return infer_class_tail(compiler, result, &peek, peek.current);
    }
    if (type == TOK_LPAREN) {
        Lexer peek = compiler->lexer, saved = compiler->lexer;
        const char* error = 0;
        Token token = lexer_next(&peek, &error);
        uint32_t depth = 1U;
        uint8_t result;
        compiler->lexer = peek;
        compiler->lexer.current = token;
        result = guess_expression_type(compiler);
        compiler->lexer = saved;
        while (depth != 0U && error == 0 && token.type != TOK_EOF) {
            if (token.type == TOK_LPAREN) depth++;
            else if (token.type == TOK_RPAREN) depth--;
            if (depth != 0U) token = lexer_next(&peek, &error);
        }
        token = lexer_next(&peek, &error);
        return infer_class_tail(compiler, result, &peek, token);
    }
    if (type == TOK_NEW) {
        Lexer saved = compiler->lexer, peek;
        const char* error = 0;
        uint8_t result;
        next_token(compiler);
        if (parse_type(compiler, &result, 0) != 0
            || (!is_class_type(result) && result != LOCAL_TYPE_INT && result != LOCAL_TYPE_FLOAT)) {
            compiler->lexer = saved;
            return LOCAL_TYPE_INT;
        }
        peek = compiler->lexer;
        Token following = peek.current;
        compiler->lexer = saved;
        uint8_t count, types[PRISMCC_MAX_METHOD_PARAMS];
        if (following.type != TOK_LPAREN
            || infer_call_arguments(compiler, &peek, &count, types, PRISMCC_MAX_METHOD_PARAMS) != 0)
            return LOCAL_TYPE_INT;
        following = lexer_next(&peek, &error);
        return infer_class_tail(compiler, result, &peek, following);
    }
    if (type == TOK_PLUS || type == TOK_MINUS) {
        Lexer peek = compiler->lexer;
        const char* lexer_error = 0;
        Token next = lexer_next(&peek, &lexer_error);

        if (lexer_error == 0 && next.type == TOK_FLOAT_NUMBER) {
            return (uint8_t)LOCAL_TYPE_FLOAT;
        }
    }

    if (type == TOK_FLOAT_NUMBER) {
        return (uint8_t)LOCAL_TYPE_FLOAT;
    }

    if (type == TOK_STRING || type == TOK_READ_TEXT || type == TOK_FILE_READ) {
        return (uint8_t)LOCAL_TYPE_STRING;
    }

    if (token_is_name(type) || type == TOK_THIS || type == TOK_BASE) {
        Lexer following = compiler->lexer;
        const char* following_error = 0;
        Token after_identifier = lexer_next(&following, &following_error);
        if (compiler->application_mode) {
            int call = application_call(compiler->lexer.current.text);
            if (call >= 0 && application_calls[call].string_result) {
                Lexer peek = compiler->lexer;
                const char* lexer_error = 0;
                if (lexer_next(&peek, &lexer_error).type == TOK_LPAREN && lexer_error == 0)
                    return (uint8_t)LOCAL_TYPE_STRING;
            }
        }
        Local* local = find_local_entry(compiler,
            type == TOK_BASE || type == TOK_THIS ? "this" : compiler->lexer.current.text);
        if (local == 0 && after_identifier.type == TOK_DOT) {
            int owner = find_class(compiler, compiler->lexer.current.text);
            if (owner >= 0) return infer_class_tail(compiler,
                (uint8_t)(LOCAL_TYPE_CLASS_BASE + owner), &following, after_identifier);
        }
        if (local == 0 && following_error == 0 && after_identifier.type == TOK_LPAREN) {
            uint8_t count, types[PRISMCC_MAX_PARAMS], result = LOCAL_TYPE_INT;
            const char* saved_error = compiler->error;
            int resolved = -1;
            if (infer_call_arguments(compiler, &following, &count, types, PRISMCC_MAX_PARAMS) != 0) return result;
            if (compiler->current_class != 0xFFU)
                resolved = resolve_method(compiler, compiler->current_class,
                    compiler->lexer.current.text, count, types, 0);
            if (resolved >= 0) result = compiler->methods[resolved].return_type;
            else {
                compiler->error = saved_error;
                resolved = resolve_function_overload(compiler, compiler->lexer.current.text, count, types);
                if (resolved >= 0) result = compiler->functions[resolved].return_type;
            }
            compiler->error = saved_error;
            after_identifier = lexer_next(&following, &following_error);
            return infer_class_tail(compiler, result, &following, after_identifier);
        }
        if (local == 0 && compiler->current_class != 0xFFU) {
            int field = class_field_index(&compiler->classes[compiler->current_class],
                compiler->lexer.current.text);
            if (field >= 0) return infer_class_tail(compiler,
                compiler->classes[compiler->current_class].fields[field].type, &following, after_identifier);
            int property = class_property_index(compiler, compiler->current_class,
                compiler->lexer.current.text);
            if (property >= 0) return infer_class_tail(compiler,
                compiler->properties[property].type, &following, after_identifier);
            int static_field = class_static_field_index(compiler, compiler->current_class,
                compiler->lexer.current.text);
            if (static_field >= 0) return infer_class_tail(compiler,
                compiler->static_fields[static_field].type, &following, after_identifier);
        }
        if (local != 0) {
            Lexer peek = compiler->lexer;
            const char* lexer_error = 0;
            Token after_name = lexer_next(&peek, &lexer_error);

            if (is_class_type(local->type)) {
                uint8_t result = local->type;
                if (type == TOK_BASE && compiler->current_class != 0xFFU) {
                    uint8_t base = compiler->classes[compiler->current_class].base;
                    if (base != 0xFFU) result = (uint8_t)(LOCAL_TYPE_CLASS_BASE + base);
                }
                return infer_class_tail(compiler, result, &peek, after_name);
            }
            if (lexer_error == 0
                && local->type == (uint8_t)LOCAL_TYPE_ARRAY
                && after_name.type == TOK_LBRACKET) {
                uint32_t depth = 1U;
                while (depth != 0U && lexer_error == 0) {
                    after_name = lexer_next(&peek, &lexer_error);
                    if (after_name.type == TOK_EOF) break;
                    if (after_name.type == TOK_LBRACKET) depth++;
                    else if (after_name.type == TOK_RBRACKET) depth--;
                }
                after_name = lexer_next(&peek, &lexer_error);
                return infer_class_tail(compiler, local->array_value_type, &peek, after_name);
            }

            if (local->type == (uint8_t)LOCAL_TYPE_STRUCT) {
                if (lexer_error == 0 && after_name.type == TOK_DOT) {
                    Token field = lexer_next(&peek, &lexer_error);

                    if (lexer_error == 0 && token_is_name(field.type) && local->struct_index != 0xFFU) {
                        StructDef* def = &compiler->structs[local->struct_index];
                        const StructField* struct_field = find_struct_field(def, field.text);
                        if (struct_field != 0) {
                            return struct_field->type;
                        }
                    }
                }
            }

            return local->type;
        }
    }

    return (uint8_t)LOCAL_TYPE_INT;
}

static uint8_t guess_expression_type(PrismCompiler* compiler) {
    Lexer peek = compiler->lexer;
    Token token = peek.current;
    const char* error = 0;
    uint32_t depth = 0U, brackets = 0U;
    uint8_t result;
    if (compiler->infer_depth >= 32U) {
        compiler->error = "expression type nesting is too deep";
        return LOCAL_TYPE_INT;
    }
    compiler->infer_depth++;
    while (error == 0 && token.type != TOK_EOF) {
        if (skip_generic_type_tokens(compiler, &peek, &token, &error)) continue;
        if (depth == 0U && brackets == 0U) {
            if (token.type == TOK_EQEQ || token.type == TOK_NEQ || token.type == TOK_LT
                || token.type == TOK_LTE || token.type == TOK_GT || token.type == TOK_GTE) {
                compiler->infer_depth--;
                return LOCAL_TYPE_INT;
            }
            if (token.type == TOK_COMMA || token.type == TOK_SEMI || token.type == TOK_RPAREN
                || token.type == TOK_RBRACKET || token.type == TOK_ASSIGN) break;
        }
        if (token.type == TOK_LPAREN) depth++;
        else if (token.type == TOK_RPAREN && depth > 0U) depth--;
        else if (token.type == TOK_LBRACKET) brackets++;
        else if (token.type == TOK_RBRACKET && brackets > 0U) brackets--;
        token = lexer_next(&peek, &error);
    }
    result = guess_primary_type(compiler);
    compiler->infer_depth--;
    return result;
}

static int parse_declaration(PrismCompiler* compiler,
    LocalType type,
    TokenType type_token,
    const char* type_name,
    int expect_semicolon,
    int allow_reuse_existing) {
    char name[PRISMCC_MAX_TOKEN_TEXT];
    uint16_t local_index;
    LocalType effective_type = type;
    uint8_t array_value_type = (uint8_t)type;
    uint16_t array_length = 0;
    Local* existing_local = 0;

    if (expect(compiler, type_token, "expected declaration type") != 0) {
        return -1;
    }

    if (!token_is_name(compiler->lexer.current.type)) {
        compiler->error = type_name;
        return -1;
    }

    copy_string(name, compiler->lexer.current.text, sizeof(name));
    next_token(compiler);

    if (compiler->lexer.current.type == TOK_LBRACKET) {
        next_token(compiler);

        if (compiler->lexer.current.type != TOK_NUMBER || compiler->lexer.current.number <= 0) {
            compiler->error = "array size must be a positive constant";
            return -1;
        }

        array_length = (uint16_t)compiler->lexer.current.number;
        next_token(compiler);

        if (expect(compiler, TOK_RBRACKET, "expected ']' after array size") != 0) {
            return -1;
        }

        effective_type = LOCAL_TYPE_ARRAY;
    }

    if (allow_reuse_existing) {
        existing_local = find_local_entry(compiler, name);
    }

    if (existing_local != 0) {
        if (existing_local->type != (uint8_t)effective_type
            || (effective_type == LOCAL_TYPE_ARRAY && existing_local->array_value_type != array_value_type)) {
            compiler->error = "conflicting local type for reused for variable";
            return -1;
        }

        local_index = existing_local->index;
    } else {
        if (add_local(compiler, name, effective_type, &local_index) != 0) {
            return -1;
        }

        if (effective_type == LOCAL_TYPE_ARRAY) {
            compiler->locals[local_index].array_value_type = array_value_type;
            compiler->locals[local_index].array_struct_index = 0xFFU;
        }
    }

    if (effective_type == LOCAL_TYPE_ARRAY) {
        if (compiler->lexer.current.type == TOK_ASSIGN) {
            compiler->error = "array initializer is not supported yet";
            return -1;
        }

        if (emit_u8(compiler, BCVM_OP_ARR_NEW) != 0 || emit_u16(compiler, array_length) != 0) {
            return -1;
        }
    } else if (compiler->lexer.current.type == TOK_ASSIGN) {
        uint8_t rhs_type;

        next_token(compiler);
        rhs_type = guess_expression_type(compiler);
        if (parse_expression(compiler) != 0) {
            return -1;
        }

        if (!types_compatible(compiler, (uint8_t)effective_type, rhs_type)) {
            compiler->error = "initializer type mismatch";
            return -1;
        }

        if ((uint8_t)effective_type == (uint8_t)LOCAL_TYPE_FLOAT && rhs_type == (uint8_t)LOCAL_TYPE_INT) {
            if (emit_u8(compiler, BCVM_OP_PUSH_I32) != 0
                || emit_u32(compiler, PRISMCC_FLOAT_SCALE) != 0
                || emit_u8(compiler, BCVM_OP_MUL) != 0) {
                return -1;
            }
        }
    } else {
        if (emit_u8(compiler, BCVM_OP_PUSH_I32) != 0 || emit_u32(compiler, 0U) != 0) {
            return -1;
        }
    }

    if (emit_u8(compiler, BCVM_OP_STORE_LOCAL) != 0 || emit_u16(compiler, local_index) != 0) {
        return -1;
    }

    if (expect_semicolon) {
        return expect(compiler, TOK_SEMI, "expected ';' after declaration");
    }

    return 0;
}

static int parse_int_declaration(PrismCompiler* compiler, int expect_semicolon) {
    return parse_declaration(compiler, LOCAL_TYPE_INT, TOK_INT, "expected identifier after int", expect_semicolon, 0);
}

static int parse_char_declaration(PrismCompiler* compiler, int expect_semicolon) {
    return parse_declaration(compiler, LOCAL_TYPE_INT, TOK_CHAR_TYPE, "expected identifier after char", expect_semicolon, 0);
}

static int parse_string_declaration(PrismCompiler* compiler, int expect_semicolon) {
    return parse_declaration(compiler, LOCAL_TYPE_STRING, TOK_STRING_TYPE, "expected identifier after string", expect_semicolon, 0);
}

static int parse_float_declaration(PrismCompiler* compiler, int expect_semicolon) {
    return parse_declaration(compiler, LOCAL_TYPE_FLOAT, TOK_FLOAT_TYPE, "expected identifier after float", expect_semicolon, 0);
}

static int parse_int8_declaration(PrismCompiler* compiler, int expect_semicolon) {
    return parse_declaration(compiler, LOCAL_TYPE_INT, TOK_INT8, "expected identifier after int8", expect_semicolon, 0);
}

static int parse_int16_declaration(PrismCompiler* compiler, int expect_semicolon) {
    return parse_declaration(compiler, LOCAL_TYPE_INT, TOK_INT16, "expected identifier after int16", expect_semicolon, 0);
}

static int parse_int32_declaration(PrismCompiler* compiler, int expect_semicolon) {
    return parse_declaration(compiler, LOCAL_TYPE_INT, TOK_INT32, "expected identifier after int32", expect_semicolon, 0);
}

static int parse_uint8_declaration(PrismCompiler* compiler, int expect_semicolon) {
    return parse_declaration(compiler, LOCAL_TYPE_INT, TOK_UINT8, "expected identifier after uint8", expect_semicolon, 0);
}

static int parse_uint16_declaration(PrismCompiler* compiler, int expect_semicolon) {
    return parse_declaration(compiler, LOCAL_TYPE_INT, TOK_UINT16, "expected identifier after uint16", expect_semicolon, 0);
}

static int parse_uint32_declaration(PrismCompiler* compiler, int expect_semicolon) {
    return parse_declaration(compiler, LOCAL_TYPE_INT, TOK_UINT32, "expected identifier after uint32", expect_semicolon, 0);
}

static int parse_for_int_declaration(PrismCompiler* compiler) {
    return parse_declaration(compiler, LOCAL_TYPE_INT, TOK_INT, "expected identifier after int", 0, 1);
}

static int parse_for_char_declaration(PrismCompiler* compiler) {
    return parse_declaration(compiler, LOCAL_TYPE_INT, TOK_CHAR_TYPE, "expected identifier after char", 0, 1);
}

static int parse_for_string_declaration(PrismCompiler* compiler) {
    return parse_declaration(compiler, LOCAL_TYPE_STRING, TOK_STRING_TYPE, "expected identifier after string", 0, 1);
}

static int parse_for_float_declaration(PrismCompiler* compiler) {
    return parse_declaration(compiler, LOCAL_TYPE_FLOAT, TOK_FLOAT_TYPE, "expected identifier after float", 0, 1);
}

static int parse_for_int8_declaration(PrismCompiler* compiler) {
    return parse_declaration(compiler, LOCAL_TYPE_INT, TOK_INT8, "expected identifier after int8", 0, 1);
}

static int parse_for_int16_declaration(PrismCompiler* compiler) {
    return parse_declaration(compiler, LOCAL_TYPE_INT, TOK_INT16, "expected identifier after int16", 0, 1);
}

static int parse_for_int32_declaration(PrismCompiler* compiler) {
    return parse_declaration(compiler, LOCAL_TYPE_INT, TOK_INT32, "expected identifier after int32", 0, 1);
}

static int parse_for_uint8_declaration(PrismCompiler* compiler) {
    return parse_declaration(compiler, LOCAL_TYPE_INT, TOK_UINT8, "expected identifier after uint8", 0, 1);
}

static int parse_for_uint16_declaration(PrismCompiler* compiler) {
    return parse_declaration(compiler, LOCAL_TYPE_INT, TOK_UINT16, "expected identifier after uint16", 0, 1);
}

static int parse_for_uint32_declaration(PrismCompiler* compiler) {
    return parse_declaration(compiler, LOCAL_TYPE_INT, TOK_UINT32, "expected identifier after uint32", 0, 1);
}

static int parse_struct_variable_declaration(PrismCompiler* compiler, int expect_semicolon) {
    char struct_name[PRISMCC_MAX_TOKEN_TEXT];
    char variable_name[PRISMCC_MAX_TOKEN_TEXT];
    StructDef* def;
    uint16_t local_index;
    uint16_t array_length = 0;
    int is_array = 0;

    if (compiler->lexer.current.type != TOK_STRUCT
        && compiler->lexer.current.type != TOK_CLASS) {
        compiler->error = "expected 'struct' or 'class'";
        return -1;
    }
    next_token(compiler);

    if (!token_is_name(compiler->lexer.current.type)) {
        compiler->error = "expected struct type name";
        return -1;
    }

    copy_string(struct_name, compiler->lexer.current.text, sizeof(struct_name));
    next_token(compiler);

    def = find_struct_def(compiler, struct_name);
    if (def == 0) {
        compiler->error = "unknown struct type";
        return -1;
    }

    if (!token_is_name(compiler->lexer.current.type)) {
        compiler->error = "expected struct variable name";
        return -1;
    }

    copy_string(variable_name, compiler->lexer.current.text, sizeof(variable_name));
    next_token(compiler);

    if (compiler->lexer.current.type == TOK_LBRACKET) {
        next_token(compiler);

        if (compiler->lexer.current.type != TOK_NUMBER || compiler->lexer.current.number <= 0) {
            compiler->error = "array size must be a positive constant";
            return -1;
        }

        array_length = (uint16_t)compiler->lexer.current.number;
        next_token(compiler);

        if (expect(compiler, TOK_RBRACKET, "expected ']' after array size") != 0) {
            return -1;
        }

        is_array = 1;
    }

    if (add_local(compiler, variable_name, is_array ? LOCAL_TYPE_ARRAY : LOCAL_TYPE_STRUCT, &local_index) != 0) {
        return -1;
    }

    compiler->locals[local_index].struct_index = (uint8_t)(def - compiler->structs);
    compiler->locals[local_index].array_value_type = is_array ? (uint8_t)LOCAL_TYPE_STRUCT : (uint8_t)LOCAL_TYPE_INT;
    compiler->locals[local_index].array_struct_index = is_array ? (uint8_t)(def - compiler->structs) : 0xFFU;

    if (compiler->lexer.current.type == TOK_ASSIGN) {
        compiler->error = "struct initializer is not supported yet";
        return -1;
    }

    if (emit_u8(compiler, BCVM_OP_ARR_NEW) != 0 || emit_u16(compiler, is_array ? array_length : def->field_count) != 0) {
        return -1;
    }

    if (emit_u8(compiler, BCVM_OP_STORE_LOCAL) != 0 || emit_u16(compiler, local_index) != 0) {
        return -1;
    }

    if (expect_semicolon) {
        return expect(compiler, TOK_SEMI, "expected ';' after struct declaration");
    }

    return 0;
}

static int skip_balanced(PrismCompiler* compiler, TokenType open, TokenType close) {
    uint32_t depth = 0U;
    do {
        TokenType type = compiler->lexer.current.type;
        if (type == TOK_EOF || compiler->error != 0) {
            compiler->error = "unterminated class member";
            return -1;
        }
        if (type == open) depth++;
        if (type == close) depth--;
        next_token(compiler);
    } while (depth != 0U);
    return 0;
}

static int parse_property(PrismCompiler* compiler, uint8_t owner, const char* name,
    uint8_t type, uint8_t access, uint8_t flags) {
    ClassDef* def = &compiler->classes[owner];
    ClassProperty* property;
    int inherited = def->base == 0xFFU ? -1 : class_property_index(compiler, def->base, name);
    uint8_t backing = 0xFFU, accessor_modifier = 0U, body_kind = 0U;

    int existing = class_property_index(compiler, owner, name);
    if (existing >= 0 && compiler->properties[existing].owner == owner) {
        compiler->error = "invalid or duplicate property";
        return -1;
    }
    if (type == LOCAL_TYPE_VOID || compiler->property_count >= PRISMCC_MAX_PROPERTIES
        || class_field_index(def, name) >= 0
        || class_static_field_index(compiler, owner, name) >= 0
        || existing >= 0
        || ((flags & METHOD_STATIC) && (flags & (METHOD_VIRTUAL | METHOD_OVERRIDE | METHOD_ABSTRACT)))
        || ((flags & METHOD_VIRTUAL) && (flags & (METHOD_OVERRIDE | METHOD_ABSTRACT)))
        || ((flags & METHOD_ABSTRACT) && !def->abstract)
        || ((flags & (METHOD_VIRTUAL | METHOD_ABSTRACT))
            && (access == CLASS_ACCESS_PRIVATE || access == CLASS_ACCESS_DEFAULT))) {
        /* An inherited property may only be redeclared as an override. */
        if (!(inherited >= 0 && (flags & METHOD_OVERRIDE)
            && type != LOCAL_TYPE_VOID && compiler->property_count < PRISMCC_MAX_PROPERTIES
            && class_field_index(def, name) < 0
            && !(flags & (METHOD_VIRTUAL | METHOD_ABSTRACT | METHOD_STATIC)))) {
            compiler->error = "invalid or duplicate property";
            return -1;
        }
    }
    if ((flags & METHOD_OVERRIDE) && inherited < 0) {
        compiler->error = "property override requires a virtual base property";
        return -1;
    }
    for (uint32_t i = 0U; i < compiler->method_count; i++)
        if (compiler->methods[i].owner == owner && string_equals(compiler->methods[i].name, name)) {
            compiler->error = "duplicate class member";
            return -1;
        }
    property = &compiler->properties[compiler->property_count++];
    copy_string(property->name, name, sizeof(property->name));
    property->owner = owner;
    property->type = type;
    property->getter = property->setter = 0xFFU;
    if (expect(compiler, TOK_LBRACE, "expected '{' in property") != 0) return -1;
    while (compiler->lexer.current.type != TOK_RBRACE && compiler->lexer.current.type != TOK_EOF) {
        uint8_t accessor_access = access, setter, method_flags = flags;
        ClassMethod* method;
        int base_method;
        if (compiler->lexer.current.type == TOK_PRIVATE || compiler->lexer.current.type == TOK_PROTECTED
            || compiler->lexer.current.type == TOK_PUBLIC) {
            accessor_access = compiler->lexer.current.type == TOK_PUBLIC ? CLASS_ACCESS_PUBLIC
                : compiler->lexer.current.type == TOK_PRIVATE ? CLASS_ACCESS_PRIVATE : CLASS_ACCESS_PROTECTED;
            if (def->is_interface || accessor_modifier
                || !((access == CLASS_ACCESS_PUBLIC
                        && (accessor_access == CLASS_ACCESS_PRIVATE || accessor_access == CLASS_ACCESS_PROTECTED))
                    || (access == CLASS_ACCESS_PROTECTED && accessor_access == CLASS_ACCESS_PRIVATE))) {
                compiler->error = "invalid property accessor accessibility";
                return -1;
            }
            accessor_modifier = 1U;
            next_token(compiler);
        }
        if (!token_is_name(compiler->lexer.current.type)
            || (!string_equals(compiler->lexer.current.text, "get")
                && !string_equals(compiler->lexer.current.text, "set"))) {
            compiler->error = "expected get or set accessor";
            return -1;
        }
        setter = string_equals(compiler->lexer.current.text, "set");
        if ((setter ? property->setter : property->getter) != 0xFFU
            || compiler->method_count >= PRISMCC_MAX_METHODS) {
            compiler->error = "duplicate accessor or too many methods";
            return -1;
        }
        uint8_t index = (uint8_t)compiler->method_count++;
        if (setter) property->setter = index; else property->getter = index;
        method = &compiler->methods[index];
        method->name[0] = '#';
        method->name[1] = setter ? 's' : 'g';
        copy_string(&method->name[2], name, sizeof(method->name) - 2U);
        method->owner = owner;
        method->access = accessor_access;
        method->flags = method_flags;
        method->return_type = setter ? LOCAL_TYPE_VOID : type;
        method->param_count = setter;
        if (setter) {
            method->param_types[0] = type;
            copy_string(method->param_names[0], "value", sizeof(method->param_names[0]));
        }
        method->root = index;
        method->body.current.type = TOK_EOF;
        method->has_base_arguments = 0U;
        method->auto_field = 0xFFU;
        base_method = find_inherited_method(compiler, def->base, method->name,
            method->param_count, method->param_types);
        if (flags & METHOD_OVERRIDE) {
            if (base_method < 0
                || !(compiler->methods[base_method].flags & (METHOD_VIRTUAL | METHOD_OVERRIDE | METHOD_ABSTRACT))
                || compiler->methods[base_method].return_type != method->return_type
                || compiler->methods[base_method].access != accessor_access) {
                compiler->error = "property override requires compatible virtual accessors";
                return -1;
            }
            method->root = compiler->methods[base_method].root;
        }
        next_token(compiler);
        if (compiler->lexer.current.type == TOK_SEMI) {
            next_token(compiler);
            if (!(flags & METHOD_ABSTRACT)) {
                if (body_kind == 2U) {
                    compiler->error = "cannot mix automatic and explicit accessors";
                    return -1;
                }
                body_kind = 1U;
                if (backing == 0xFFU) {
                    if (flags & METHOD_STATIC) {
                        if (compiler->driver_mode) {
                            compiler->error = "static storage is unavailable in driver packages";
                            return -1;
                        }
                        if (compiler->static_slot_count >= BCVM_STATIC_MAX) {
                            compiler->error = "too many static fields";
                            return -1;
                        }
                        backing = (uint8_t)compiler->static_slot_count++;
                    } else {
                        if (def->field_count >= PRISMCC_MAX_STRUCT_FIELDS) {
                            compiler->error = "too many class fields";
                            return -1;
                        }
                        backing = def->field_count++;
                        def->fields[backing].name[0] = '\0';
                        def->fields[backing].type = type;
                        def->fields[backing].owner = owner;
                        def->fields[backing].access = CLASS_ACCESS_PRIVATE;
                    }
                }
                method->flags |= setter ? METHOD_AUTO_SET : METHOD_AUTO_GET;
                method->auto_field = backing;
            }
        } else {
            if (body_kind == 1U) {
                compiler->error = "cannot mix automatic and explicit accessors";
                return -1;
            }
            if ((flags & METHOD_ABSTRACT) || compiler->lexer.current.type != TOK_LBRACE) {
                compiler->error = "invalid property accessor body";
                return -1;
            }
            body_kind = 2U;
            method->body = compiler->lexer;
            if (skip_balanced(compiler, TOK_LBRACE, TOK_RBRACE) != 0) return -1;
        }
    }
    if (property->getter == 0xFFU && property->setter == 0xFFU) {
        compiler->error = "property requires an accessor";
        return -1;
    }
    if (accessor_modifier && (property->getter == 0xFFU || property->setter == 0xFFU)) {
        compiler->error = "accessor modifier requires both get and set";
        return -1;
    }
    if (flags & METHOD_OVERRIDE) {
        ClassProperty* base = &compiler->properties[inherited];
        if (base->type != type || (base->getter == 0xFFU) != (property->getter == 0xFFU)
            || (base->setter == 0xFFU) != (property->setter == 0xFFU)) {
            compiler->error = "property override must match base accessors";
            return -1;
        }
    }
    return expect(compiler, TOK_RBRACE, "expected '}' after property");
}

static int parse_base_types(PrismCompiler* compiler, uint8_t owner) {
    ClassDef* def = &compiler->classes[owner];
    uint32_t listed = 0U;
    int first = 1;
    if (compiler->lexer.current.type != TOK_COLON) return 0;
    next_token(compiler);
    for (;;) {
        uint8_t base_type;
        if (parse_type(compiler, &base_type, 0) != 0) return -1;
        int base = is_class_type(base_type) ? base_type - LOCAL_TYPE_CLASS_BASE : -1;
        if (base < 0 || base == owner || !compiler->classes[base].defined
            || compiler->classes[base].defining) {
            compiler->error = "base class or interface must be defined first";
            return -1;
        }
        if (listed & (1U << base)) {
            compiler->error = "duplicate base class or interface";
            return -1;
        }
        listed |= 1U << base;
        if (compiler->classes[base].is_interface) {
            def->interfaces |= (1U << base) | compiler->classes[base].interfaces;
        } else {
            if (def->is_interface || !first || def->base != 0xFFU) {
                compiler->error = "only one base class is allowed, before interfaces";
                return -1;
            }
            def->base = (uint8_t)base;
            def->field_count = compiler->classes[base].field_count;
            def->interfaces |= compiler->classes[base].interfaces;
            for (uint32_t i = 0U; i < def->field_count; i++)
                def->fields[i] = compiler->classes[base].fields[i];
        }
        def->legacy = 0U;
        first = 0;
        if (compiler->lexer.current.type != TOK_COMMA) break;
        next_token(compiler);
    }
    return 0;
}

static int skip_generic_header(PrismCompiler* compiler, const ClassDef* def) {
    if (def->generic == 0U) return 0;
    const GenericType* generic = &compiler->generic_types[def->generic - 1U];
    if (expect(compiler, TOK_LT, "expected generic parameters") != 0) return -1;
    for (uint32_t i = 0U; i < generic->parameter_count; i++) {
        if (compiler->lexer.current.type == TOK_EOF) {
            compiler->error = "invalid generic parameters";
            return -1;
        }
        next_token(compiler);
        if (i + 1U < generic->parameter_count
            && expect(compiler, TOK_COMMA, "expected ',' between generic parameters") != 0) return -1;
    }
    return expect(compiler, TOK_GT, "expected '>' after generic parameters");
}

static int parse_generic_constraints(PrismCompiler* compiler, const ClassDef* def) {
    uint32_t seen = 0U;
    while (compiler->lexer.current.type == TOK_WHERE) {
        uint8_t scope = compiler->lexer.generic_scope;
        if (def->generic == 0U) {
            compiler->error = "constraints require a generic type";
            return -1;
        }
        const GenericType* generic = &compiler->generic_types[def->generic - 1U];
        compiler->lexer.generic_scope = 0U;
        next_token(compiler);
        uint32_t parameter;
        for (parameter = 0U; parameter < generic->parameter_count; parameter++)
            if (string_equals(compiler->lexer.current.text, generic->parameters[parameter])) break;
        if (compiler->lexer.current.type != TOK_IDENTIFIER || parameter == generic->parameter_count
            || (seen & (1U << parameter))) {
            compiler->error = "invalid or duplicate generic constraint";
            return -1;
        }
        seen |= 1U << parameter;
        uint8_t actual = def->generic_args[parameter];
        next_token(compiler);
        if (compiler->lexer.current.type != TOK_COLON) {
            compiler->error = "expected ':' in generic constraint";
            return -1;
        }
        compiler->lexer.generic_scope = scope;
        next_token(compiler);
        for (;;) {
            if (compiler->lexer.current.type == TOK_CLASS) {
                if (!is_class_type(actual) && actual != LOCAL_TYPE_STRING) {
                    compiler->error = "generic argument violates class constraint";
                    return -1;
                }
                next_token(compiler);
            } else if (compiler->lexer.current.type == TOK_NEW) {
                next_token(compiler);
                if (expect(compiler, TOK_LPAREN, "expected '(' in new constraint") != 0
                    || expect(compiler, TOK_RPAREN, "expected ')' in new constraint") != 0) return -1;
                if (is_class_type(actual)) {
                    uint8_t owner = (uint8_t)(actual - LOCAL_TYPE_CLASS_BASE);
                    int constructor = find_declared_method(compiler, owner, compiler->classes[owner].name, 0U, 0);
                    if (!compiler->classes[owner].defined || compiler->classes[owner].defining
                        || compiler->classes[owner].abstract || constructor < 0
                        || compiler->methods[constructor].access != CLASS_ACCESS_PUBLIC) {
                        compiler->error = "generic argument violates new() constraint";
                        return -1;
                    }
                } else if (actual != LOCAL_TYPE_INT && actual != LOCAL_TYPE_FLOAT) {
                    compiler->error = "generic argument violates new() constraint";
                    return -1;
                }
            } else {
                uint8_t required;
                if (parse_type(compiler, &required, 0) != 0) return -1;
                if (!is_class_type(required) || !types_compatible(compiler, required, actual)) {
                    compiler->error = "generic argument violates type constraint";
                    return -1;
                }
            }
            if (compiler->lexer.current.type != TOK_COMMA) break;
            next_token(compiler);
        }
    }
    return 0;
}

static int parse_interface_definition(PrismCompiler* compiler, int specialization) {
    ClassDef* def;
    int owner;
    if (expect(compiler, TOK_INTERFACE, "expected 'interface'") != 0) return -1;
    owner = specialization >= 0 ? specialization : find_class(compiler, compiler->lexer.current.text);
    if (!token_is_name(compiler->lexer.current.type) || owner < 0
        || !compiler->classes[owner].is_interface || compiler->classes[owner].defined
        || (specialization >= 0 && !string_equals(compiler->lexer.current.text,
            compiler->generic_types[compiler->classes[owner].generic - 1U].name))) {
        compiler->error = "duplicate or unknown interface definition";
        return -1;
    }
    def = &compiler->classes[owner];
    def->defined = 1U;
    def->defining = 1U;
    def->base = 0xFFU;
    def->field_count = 0U;
    def->abstract = 1U;
    def->legacy = 0U;
    def->interfaces = 0U;
    next_token(compiler);
    if (skip_generic_header(compiler, def) != 0 || parse_base_types(compiler, (uint8_t)owner) != 0
        || parse_generic_constraints(compiler, def) != 0
        || expect(compiler, TOK_LBRACE, "expected '{' in interface") != 0) return -1;
    while (compiler->lexer.current.type != TOK_RBRACE && compiler->lexer.current.type != TOK_EOF) {
        uint8_t return_type;
        char name[32];
        ClassMethod* method;
        if (compiler->lexer.current.type == TOK_PUBLIC) next_token(compiler);
        if (compiler->lexer.current.type == TOK_ABSTRACT) next_token(compiler);
        if (compiler->method_count >= PRISMCC_MAX_METHODS
            || parse_type(compiler, &return_type, 1) != 0
            || !token_is_name(compiler->lexer.current.type)) {
            if (compiler->error == 0) compiler->error = "invalid interface method";
            return -1;
        }
        copy_string(name, compiler->lexer.current.text, sizeof(name));
        next_token(compiler);
        if (compiler->lexer.current.type == TOK_LBRACE) {
            if (parse_property(compiler, (uint8_t)owner, name, return_type,
                CLASS_ACCESS_PUBLIC, METHOD_ABSTRACT) != 0) return -1;
            continue;
        }
        uint32_t method_index = compiler->method_count++;
        method = &compiler->methods[method_index];
        copy_string(method->name, name, sizeof(method->name));
        method->owner = (uint8_t)owner;
        method->access = CLASS_ACCESS_PUBLIC;
        method->flags = METHOD_ABSTRACT;
        method->return_type = return_type;
        method->param_count = 0U;
        method->root = (uint8_t)method_index;
        method->body.current.type = TOK_EOF;
        method->has_base_arguments = 0U;
        if (expect(compiler, TOK_LPAREN, "expected '(' in interface method") != 0) return -1;
        while (compiler->lexer.current.type != TOK_RPAREN) {
            uint32_t p = method->param_count;
            if (p >= PRISMCC_MAX_METHOD_PARAMS
                || parse_type(compiler, &method->param_types[p], 0) != 0
                || !token_is_name(compiler->lexer.current.type)) {
                if (compiler->error == 0) compiler->error = "invalid interface method parameter";
                return -1;
            }
            copy_string(method->param_names[p], compiler->lexer.current.text, sizeof(method->param_names[p]));
            method->param_count++;
            next_token(compiler);
            if (compiler->lexer.current.type != TOK_COMMA) break;
            next_token(compiler);
        }
        if (expect(compiler, TOK_RPAREN, "expected ')' after interface method parameters") != 0
            || expect(compiler, TOK_SEMI, "expected ';' after interface method") != 0) return -1;
        for (uint32_t i = 0U; i < method_index; i++)
            if (compiler->methods[i].owner == owner
                && method_signature_equal(&compiler->methods[i], method->name,
                    method->param_count, method->param_types)) {
                compiler->error = "duplicate interface method";
                return -1;
            }
    }
    if (expect(compiler, TOK_RBRACE, "expected '}' after interface") != 0) return -1;
    if (compiler->lexer.current.type == TOK_SEMI) next_token(compiler);
    for (uint32_t i = 0U; i < compiler->method_count; i++) {
        const ClassMethod* a = &compiler->methods[i];
        if (a->owner != owner && !(def->interfaces & (1U << a->owner))) continue;
        for (uint32_t j = i + 1U; j < compiler->method_count; j++) {
            const ClassMethod* b = &compiler->methods[j];
            if (b->owner != owner && !(def->interfaces & (1U << b->owner))) continue;
            if (method_signature_equal(a, b->name, b->param_count, b->param_types)
                && a->return_type != b->return_type) {
                compiler->error = "conflicting inherited interface methods";
                return -1;
            }
        }
    }
    def->defining = 0U;
    return 0;
}

static int parse_class_definition(PrismCompiler* compiler, int abstract_class, int specialization) {
    ClassDef* def;
    uint8_t owner;
    int has_constructor = 0;

    if (expect(compiler, TOK_CLASS, "expected 'class'") != 0) return -1;
    if (!token_is_name(compiler->lexer.current.type)) {
        compiler->error = "expected class name";
        return -1;
    }
    int declared = specialization >= 0 ? specialization : find_class(compiler, compiler->lexer.current.text);
    if (declared < 0 || compiler->classes[declared].defined
        || find_struct_def(compiler, compiler->lexer.current.text) != 0
        || (specialization >= 0 && !string_equals(compiler->lexer.current.text,
            compiler->generic_types[compiler->classes[declared].generic - 1U].name))) {
        compiler->error = "duplicate or unknown class definition";
        return -1;
    }
    owner = (uint8_t)declared;
    def = &compiler->classes[owner];
    def->defined = 1U;
    def->defining = 1U;
    def->base = 0xFFU;
    def->field_count = 0U;
    def->abstract = abstract_class != 0;
    def->legacy = !abstract_class;
    def->interfaces = 0U;
    next_token(compiler);
    if (skip_generic_header(compiler, def) != 0 || parse_base_types(compiler, owner) != 0
        || parse_generic_constraints(compiler, def) != 0) return -1;
    if (expect(compiler, TOK_LBRACE, "expected '{' in class definition") != 0) return -1;
    while (compiler->lexer.current.type != TOK_RBRACE && compiler->lexer.current.type != TOK_EOF) {
        uint8_t access = CLASS_ACCESS_DEFAULT, flags = 0U, type;
        char name[32];
        int constructor = 0;
        while (compiler->lexer.current.type == TOK_PUBLIC || compiler->lexer.current.type == TOK_PRIVATE
            || compiler->lexer.current.type == TOK_PROTECTED || compiler->lexer.current.type == TOK_STATIC
            || compiler->lexer.current.type == TOK_VIRTUAL || compiler->lexer.current.type == TOK_OVERRIDE
            || compiler->lexer.current.type == TOK_ABSTRACT) {
            uint8_t bit = compiler->lexer.current.type == TOK_VIRTUAL ? METHOD_VIRTUAL
                : compiler->lexer.current.type == TOK_OVERRIDE ? METHOD_OVERRIDE
                : compiler->lexer.current.type == TOK_ABSTRACT ? METHOD_ABSTRACT
                : compiler->lexer.current.type == TOK_STATIC ? METHOD_STATIC : 0U;
            if (bit == 0U) {
                if (access != CLASS_ACCESS_DEFAULT) {
                    compiler->error = "duplicate accessibility modifier";
                    return -1;
                }
                access = compiler->lexer.current.type == TOK_PUBLIC ? CLASS_ACCESS_PUBLIC
                    : compiler->lexer.current.type == TOK_PRIVATE ? CLASS_ACCESS_PRIVATE : CLASS_ACCESS_PROTECTED;
                def->legacy = 0U;
                next_token(compiler);
                continue;
            }
            if (flags & bit) {
                compiler->error = "duplicate method modifier";
                return -1;
            }
            flags |= bit;
            def->legacy = 0U;
            next_token(compiler);
        }
        if (token_is_name(compiler->lexer.current.type)
            && string_equals(compiler->lexer.current.text, def->generic != 0U
                ? compiler->generic_types[def->generic - 1U].name : def->name)) {
            Lexer peek = compiler->lexer;
            const char* error = 0;
            if (lexer_next(&peek, &error).type == TOK_LPAREN && error == 0) constructor = 1;
        }
        if (constructor) {
            type = LOCAL_TYPE_VOID;
            copy_string(name, def->name, sizeof(name));
            next_token(compiler);
            flags |= METHOD_CONSTRUCTOR;
            has_constructor = 1;
        } else {
            if (parse_type(compiler, &type, 1) != 0) return -1;
            if (!token_is_name(compiler->lexer.current.type)) {
                compiler->error = "expected class member name";
                return -1;
            }
            copy_string(name, compiler->lexer.current.text, sizeof(name));
            next_token(compiler);
        }
        if (compiler->lexer.current.type == TOK_LBRACE && !constructor) {
            def->legacy = 0U;
            if (parse_property(compiler, owner, name, type, access, flags) != 0) return -1;
        } else if (compiler->lexer.current.type != TOK_LPAREN) {
            ClassField* field;
            if ((flags & ~METHOD_STATIC) != 0U || type == LOCAL_TYPE_VOID
                || class_field_index(def, name) >= 0 || class_property_index(compiler, owner, name) >= 0
                || class_static_field_index(compiler, owner, name) >= 0) {
                compiler->error = "invalid or duplicate class field";
                return -1;
            }
            if (flags & METHOD_STATIC) {
                ClassStaticField* static_field;
                if (compiler->driver_mode) {
                    compiler->error = "static storage is unavailable in driver packages";
                    return -1;
                }
                if (compiler->static_slot_count >= BCVM_STATIC_MAX) {
                    compiler->error = "too many static fields";
                    return -1;
                }
                static_field = &compiler->static_fields[compiler->static_field_count++];
                copy_string(static_field->name, name, sizeof(static_field->name));
                static_field->type = type;
                static_field->access = access;
                static_field->owner = owner;
                static_field->slot = (uint8_t)compiler->static_slot_count++;
                if (expect(compiler, TOK_SEMI, "expected ';' after static field") != 0) return -1;
                continue;
            }
            if (def->field_count >= PRISMCC_MAX_STRUCT_FIELDS) {
                compiler->error = "too many class fields";
                return -1;
            }
            field = &def->fields[def->field_count++];
            copy_string(field->name, name, sizeof(field->name));
            field->type = type;
            field->access = access;
            field->owner = owner;
            if (expect(compiler, TOK_SEMI, "expected ';' after class field") != 0) return -1;
        } else {
            ClassMethod* method;
            uint32_t method_index = compiler->method_count;
            int inherited;
            def->legacy = 0U;
            if (method_index >= PRISMCC_MAX_METHODS || class_field_index(def, name) >= 0
                || class_property_index(compiler, owner, name) >= 0
                || class_static_field_index(compiler, owner, name) >= 0
                || ((flags & METHOD_CONSTRUCTOR) && (flags & ~METHOD_CONSTRUCTOR))
                || ((flags & METHOD_STATIC) && (flags & (METHOD_VIRTUAL | METHOD_OVERRIDE | METHOD_ABSTRACT)))
                || ((flags & METHOD_VIRTUAL) && (flags & (METHOD_OVERRIDE | METHOD_ABSTRACT)))
                || ((flags & METHOD_ABSTRACT) && !def->abstract)
                || ((flags & (METHOD_VIRTUAL | METHOD_ABSTRACT))
                    && (access == CLASS_ACCESS_PRIVATE || access == CLASS_ACCESS_DEFAULT))) {
                compiler->error = "invalid class method";
                return -1;
            }
            compiler->method_count++;
            method = &compiler->methods[method_index];
            copy_string(method->name, name, sizeof(method->name));
            method->owner = owner;
            method->access = access;
            method->flags = flags;
            method->return_type = type;
            method->param_count = 0U;
            method->root = (uint8_t)method_index;
            method->has_base_arguments = 0U;
            method->body.current.type = TOK_EOF;
            next_token(compiler);
            while (compiler->lexer.current.type != TOK_RPAREN) {
                uint32_t p = method->param_count;
                if (p >= PRISMCC_MAX_METHOD_PARAMS
                    || parse_type(compiler, &method->param_types[p], 0) != 0
                    || !token_is_name(compiler->lexer.current.type)) {
                    if (compiler->error == 0) compiler->error = "invalid method parameter";
                    return -1;
                }
                copy_string(method->param_names[p], compiler->lexer.current.text,
                    sizeof(method->param_names[p]));
                method->param_count++;
                next_token(compiler);
                if (compiler->lexer.current.type != TOK_COMMA) break;
                next_token(compiler);
            }
            if (expect(compiler, TOK_RPAREN, "expected ')' after method parameters") != 0) return -1;
            for (uint32_t i = 0U; i < method_index; i++)
                if (compiler->methods[i].owner == owner
                    && method_signature_equal(&compiler->methods[i], name, method->param_count, method->param_types)) {
                    compiler->error = "duplicate method signature";
                    return -1;
                }
            inherited = find_inherited_method(compiler, def->base, name, method->param_count, method->param_types);
            if (flags & METHOD_OVERRIDE) {
                if (inherited < 0
                    || !(compiler->methods[inherited].flags & (METHOD_VIRTUAL | METHOD_OVERRIDE | METHOD_ABSTRACT))
                    || compiler->methods[inherited].return_type != type
                    || compiler->methods[inherited].access == CLASS_ACCESS_PRIVATE
                    || compiler->methods[inherited].access == CLASS_ACCESS_DEFAULT
                    || access != compiler->methods[inherited].access) {
                    compiler->error = "override requires a compatible virtual base method";
                    return -1;
                }
                method->root = compiler->methods[inherited].root;
            } else if (inherited >= 0 && !(flags & METHOD_CONSTRUCTOR)) {
                compiler->error = "inherited method requires override";
                return -1;
            }
            if (compiler->lexer.current.type == TOK_COLON) {
                if (!constructor) {
                    compiler->error = "only constructors can specify a base initializer";
                    return -1;
                }
                next_token(compiler);
                if (expect(compiler, TOK_BASE, "expected base constructor") != 0
                    || compiler->lexer.current.type != TOK_LPAREN) {
                    if (compiler->error == 0) compiler->error = "expected base constructor arguments";
                    return -1;
                }
                method->has_base_arguments = 1U;
                method->base_arguments = compiler->lexer;
                if (skip_balanced(compiler, TOK_LPAREN, TOK_RPAREN) != 0) return -1;
            }
            if (flags & METHOD_ABSTRACT) {
                if (expect(compiler, TOK_SEMI, "expected ';' after abstract method") != 0) return -1;
            } else {
                if (compiler->lexer.current.type != TOK_LBRACE) {
                    compiler->error = "expected method body";
                    return -1;
                }
                method->body = compiler->lexer;
                if (skip_balanced(compiler, TOK_LBRACE, TOK_RBRACE) != 0) return -1;
            }
        }
    }
    if (expect(compiler, TOK_RBRACE, "expected '}' after class") != 0) return -1;
    if (compiler->lexer.current.type == TOK_SEMI) next_token(compiler);
    if (!has_constructor) {
        ClassMethod* method;
        if (compiler->method_count >= PRISMCC_MAX_METHODS) {
            compiler->error = "too many class methods";
            return -1;
        }
        method = &compiler->methods[compiler->method_count];
        copy_string(method->name, def->name, sizeof(method->name));
        method->owner = owner;
        method->access = CLASS_ACCESS_PUBLIC;
        method->flags = METHOD_CONSTRUCTOR;
        method->return_type = LOCAL_TYPE_VOID;
        method->param_count = 0U;
        method->root = (uint8_t)compiler->method_count;
        method->has_base_arguments = 0U;
        method->body.current.type = TOK_EOF;
        compiler->method_count++;
    }
    def->defining = 0U;
    return 0;
}

static int instantiate_generic(PrismCompiler* compiler, uint8_t generic_index, const uint8_t* arguments) {
    GenericType* generic = &compiler->generic_types[generic_index];
    Lexer saved = compiler->lexer;
    uint32_t owner;
    int result;
    for (owner = 0U; owner < compiler->class_count; owner++) {
        ClassDef* existing = &compiler->classes[owner];
        if (existing->generic != generic_index + 1U) continue;
        uint32_t i;
        for (i = 0U; i < generic->parameter_count; i++)
            if (existing->generic_args[i] != arguments[i]) break;
        if (i == generic->parameter_count) return (int)owner;
    }
    if (compiler->class_count >= PRISMCC_MAX_CLASSES) {
        compiler->error = "too many classes and generic specializations";
        return -1;
    }
    owner = compiler->class_count++;
    ClassDef* def = &compiler->classes[owner];
    def->name[0] = '#';
    def->name[1] = (char)('0' + owner / 10U);
    def->name[2] = (char)('0' + owner % 10U);
    def->name[3] = '\0';
    def->generic = generic_index + 1U;
    def->defined = 0U;
    def->defining = 0U;
    def->is_interface = generic->is_interface;
    def->interfaces = 0U;
    for (uint32_t i = 0U; i < generic->parameter_count; i++) def->generic_args[i] = arguments[i];
    compiler->lexer = generic->declaration;
    compiler->lexer.generic_scope = (uint8_t)(owner + 1U);
    result = generic->is_interface ? parse_interface_definition(compiler, (int)owner)
        : parse_class_definition(compiler, generic->abstract, (int)owner);
    compiler->lexer = saved;
    return result == 0 ? (int)owner : -1;
}

static int parse_struct_definition(PrismCompiler* compiler) {
    char struct_name[PRISMCC_MAX_TOKEN_TEXT];
    StructDef* def;

    if (compiler->lexer.current.type != TOK_STRUCT
        && compiler->lexer.current.type != TOK_CLASS) {
        compiler->error = "expected 'struct' or 'class'";
        return -1;
    }
    next_token(compiler);

    if (!token_is_name(compiler->lexer.current.type)) {
        compiler->error = "expected struct name";
        return -1;
    }

    copy_string(struct_name, compiler->lexer.current.text, sizeof(struct_name));
    next_token(compiler);

    if (add_struct_def(compiler, struct_name, &def) != 0) {
        return -1;
    }

    if (expect(compiler, TOK_LBRACE, "expected '{' in struct definition") != 0) {
        return -1;
    }

    while (compiler->lexer.current.type != TOK_RBRACE && compiler->lexer.current.type != TOK_EOF) {
        TokenType field_type_token = compiler->lexer.current.type;
        LocalType field_type;

        if (!token_is_integer_type(field_type_token)
            && field_type_token != TOK_STRING_TYPE
            && field_type_token != TOK_FLOAT_TYPE) {
            compiler->error = "struct fields must be integer, char, string or float";
            return -1;
        }

        field_type = token_to_local_type(field_type_token);

        next_token(compiler);

        if (!token_is_name(compiler->lexer.current.type)) {
            compiler->error = "expected struct field name";
            return -1;
        }

        if (find_struct_field(def, compiler->lexer.current.text) != 0) {
            compiler->error = "duplicate struct field";
            return -1;
        }

        if (def->field_count >= PRISMCC_MAX_STRUCT_FIELDS) {
            compiler->error = "too many struct fields";
            return -1;
        }

        copy_string(def->fields[def->field_count].name,
            compiler->lexer.current.text,
            sizeof(def->fields[def->field_count].name));
        def->fields[def->field_count].type = (uint8_t)field_type;
        def->field_count++;

        next_token(compiler);

        if (expect(compiler, TOK_SEMI, "expected ';' after struct field") != 0) {
            return -1;
        }
    }

    if (expect(compiler, TOK_RBRACE, "expected '}' after struct fields") != 0) {
        return -1;
    }

    return expect(compiler, TOK_SEMI, "expected ';' after struct definition");
}

static int effective_method(const PrismCompiler* compiler, uint8_t owner, uint8_t root) {
    while (owner != 0xFFU) {
        for (uint32_t i = 0U; i < compiler->method_count; i++)
            if (compiler->methods[i].owner == owner && compiler->methods[i].root == root)
                return (int)i;
        owner = compiler->classes[owner].base;
    }
    return -1;
}

static int interface_implementation(const PrismCompiler* compiler, uint8_t owner, const ClassMethod* required) {
    int method = find_inherited_method(compiler, owner, required->name,
        required->param_count, required->param_types);
    if (method < 0 || compiler->methods[method].return_type != required->return_type
        || compiler->methods[method].access != CLASS_ACCESS_PUBLIC
        || (compiler->methods[method].flags & (METHOD_ABSTRACT | METHOD_STATIC))) return -1;
    return method;
}

static int class_is_abstract(const PrismCompiler* compiler, uint8_t owner) {
    if (compiler->classes[owner].abstract) return 1;
    for (uint32_t i = 0U; i < compiler->method_count; i++) {
        const ClassMethod* method = &compiler->methods[i];
        if (method->root != i || !(method->flags & (METHOD_VIRTUAL | METHOD_ABSTRACT))
            || !class_derives_from(compiler, owner, method->owner)) continue;
        int effective = effective_method(compiler, owner, (uint8_t)i);
        if (effective < 0 || (compiler->methods[effective].flags & METHOD_ABSTRACT)) return 1;
    }
    return 0;
}

static int resolve_method(PrismCompiler* compiler, uint8_t owner, const char* name,
    uint8_t count, const uint8_t* types, int constructor) {
    int candidates[PRISMCC_MAX_METHODS], candidate_count = 0, best = -1;
    uint8_t current = owner;
    uint32_t remaining = compiler->classes[owner].is_interface
        ? compiler->classes[owner].interfaces : 0U;
    while (current != 0xFFU) {
        for (uint32_t i = 0U; i < compiler->method_count; i++) {
            const ClassMethod* method = &compiler->methods[i];
            int matches = 1, hidden = 0;
            if (method->owner != current || !string_equals(method->name, name)
                || method->param_count != count
                || ((method->flags & METHOD_CONSTRUCTOR) != 0U) != (constructor != 0)) continue;
            for (uint32_t j = 0U; j < count; j++) {
                if (!types_compatible(compiler, method->param_types[j], types[j])
                    || (method->param_types[j] == LOCAL_TYPE_FLOAT && types[j] == LOCAL_TYPE_INT)) {
                    matches = 0;
                    break;
                }
            }
            if (!matches) continue;
            for (int j = 0; j < candidate_count; j++)
                if (method_signature_equal(&compiler->methods[candidates[j]], name, count, method->param_types))
                    hidden = 1;
            if (!hidden) candidates[candidate_count++] = (int)i;
        }
        if (constructor) break;
        if (compiler->classes[current].base != 0xFFU) {
            current = compiler->classes[current].base;
        } else {
            current = 0xFFU;
            for (uint32_t i = 0U; i < compiler->class_count; i++)
                if (remaining & (1U << i)) {
                    remaining &= ~(1U << i);
                    current = (uint8_t)i;
                    break;
                }
        }
    }
    for (int i = 0; i < candidate_count; i++) {
        int dominated = 0;
        for (int j = 0; j < candidate_count; j++)
            if (i != j && parameters_more_specific(compiler,
                compiler->methods[candidates[j]].param_types,
                compiler->methods[candidates[i]].param_types, count)) dominated = 1;
        if (!dominated) {
            if (best >= 0) {
                compiler->error = "ambiguous method overload";
                return -1;
            }
            best = candidates[i];
        }
    }
    if (best < 0) {
        compiler->error = "no matching class method";
        return -1;
    }
    if (!class_accessible(compiler, compiler->methods[best].owner, compiler->methods[best].access)) {
        compiler->error = "class member is not accessible";
        return -1;
    }
    return best;
}

static int parse_class_arguments(PrismCompiler* compiler, uint8_t* count, uint8_t* types) {
    *count = 0U;
    if (expect(compiler, TOK_LPAREN, "expected '(' in method call") != 0) return -1;
    while (compiler->lexer.current.type != TOK_RPAREN) {
        if (*count >= PRISMCC_MAX_METHOD_PARAMS) {
            compiler->error = "too many method arguments";
            return -1;
        }
        types[*count] = guess_expression_type(compiler);
        if (parse_expression(compiler) != 0) return -1;
        (*count)++;
        if (compiler->lexer.current.type != TOK_COMMA) break;
        next_token(compiler);
    }
    return expect(compiler, TOK_RPAREN, "expected ')' after method arguments");
}

static int emit_class_call(PrismCompiler* compiler, uint8_t method, int virtual_call) {
    MethodPatch* patch;
    if (compiler->method_patch_count >= PRISMCC_MAX_METHOD_CALLS) {
        compiler->error = "too many method calls";
        return -1;
    }
    if (emit_u8(compiler, BCVM_OP_CALL_ARGS) != 0) return -1;
    patch = &compiler->method_patches[compiler->method_patch_count++];
    patch->offset = compiler->code_size;
    patch->method = method;
    patch->virtual_call = virtual_call != 0;
    if (emit_u32(compiler, 0U) != 0
        || emit_u8(compiler, (uint8_t)(compiler->methods[method].param_count
            + ((compiler->methods[method].flags & METHOD_STATIC) ? 0U : 1U))) != 0) return -1;
    return 0;
}

static int emit_new_class(PrismCompiler* compiler, uint8_t owner, int arguments) {
    uint16_t temporary;
    uint8_t count = 0U, types[PRISMCC_MAX_METHOD_PARAMS];
    int constructor;
    if (class_is_abstract(compiler, owner)) {
        compiler->error = "cannot instantiate an abstract class";
        return -1;
    }
    if (compiler->local_count >= PRISMCC_MAX_LOCALS) {
        compiler->error = "too many locals";
        return -1;
    }
    temporary = (uint16_t)compiler->local_count++;
    compiler->locals[temporary].name[0] = '\0';
    compiler->locals[temporary].index = temporary;
    compiler->locals[temporary].type = (uint8_t)(LOCAL_TYPE_CLASS_BASE + owner);
    if (emit_u8(compiler, BCVM_OP_OBJ_NEW) != 0 || emit_u8(compiler, (uint8_t)(owner + 1U)) != 0
        || emit_u8(compiler, compiler->classes[owner].field_count) != 0
        || emit_u8(compiler, BCVM_OP_STORE_LOCAL) != 0 || emit_u16(compiler, temporary) != 0
        || emit_u8(compiler, BCVM_OP_LOAD_LOCAL) != 0 || emit_u16(compiler, temporary) != 0) return -1;
    if (arguments && parse_class_arguments(compiler, &count, types) != 0) return -1;
    constructor = resolve_method(compiler, owner, compiler->classes[owner].name, count, types, 1);
    if (constructor >= 0 && compiler->methods[constructor].access == CLASS_ACCESS_PROTECTED
        && compiler->current_class != owner) {
        compiler->error = "class constructor is not accessible";
        return -1;
    }
    if (constructor < 0 || emit_class_call(compiler, (uint8_t)constructor, 0) != 0
        || emit_u8(compiler, BCVM_OP_POP) != 0
        || emit_u8(compiler, BCVM_OP_LOAD_LOCAL) != 0 || emit_u16(compiler, temporary) != 0
        || emit_u8(compiler, BCVM_OP_PUSH_I32) != 0 || emit_u32(compiler, 0U) != 0
        || emit_u8(compiler, BCVM_OP_STORE_LOCAL) != 0 || emit_u16(compiler, temporary) != 0) return -1;
    return 0;
}

static int parse_class_declaration(PrismCompiler* compiler, int legacy) {
    int owner;
    uint16_t index;
    uint8_t type, array = 0U;
    uint16_t array_length = 0U;
    char name[32];
    if (legacy) next_token(compiler);
    if (parse_type(compiler, &type, 0) != 0 || !is_class_type(type)) {
        if (compiler->error == 0) compiler->error = "unknown class type";
        return -1;
    }
    owner = type - LOCAL_TYPE_CLASS_BASE;
    if (!token_is_name(compiler->lexer.current.type)) {
        compiler->error = "expected class variable name";
        return -1;
    }
    copy_string(name, compiler->lexer.current.text, sizeof(name));
    next_token(compiler);
    if (compiler->lexer.current.type == TOK_LBRACKET) {
        next_token(compiler);
        if (compiler->lexer.current.type != TOK_NUMBER || compiler->lexer.current.number <= 0
            || compiler->lexer.current.number > 65535) {
            compiler->error = "array size must be a positive constant";
            return -1;
        }
        array = 1U;
        array_length = (uint16_t)compiler->lexer.current.number;
        next_token(compiler);
        if (expect(compiler, TOK_RBRACKET, "expected ']' after array size") != 0) return -1;
    }
    if (add_local(compiler, name, array ? LOCAL_TYPE_ARRAY : (LocalType)type, &index) != 0) return -1;
    if (array) {
        compiler->locals[index].array_value_type = type;
        if (compiler->lexer.current.type == TOK_ASSIGN) {
            compiler->error = "array initializer is not supported";
            return -1;
        }
        if (emit_u8(compiler, BCVM_OP_ARR_NEW) != 0 || emit_u16(compiler, array_length) != 0) return -1;
    } else if (compiler->lexer.current.type == TOK_ASSIGN) {
        uint8_t source;
        next_token(compiler);
        source = guess_expression_type(compiler);
        if (parse_expression(compiler) != 0) return -1;
        if (!types_compatible(compiler, type, source)) {
            compiler->error = "class initializer type mismatch";
            return -1;
        }
    } else if (legacy) {
        if (emit_new_class(compiler, (uint8_t)owner, 0) != 0) return -1;
    } else if (emit_u8(compiler, BCVM_OP_PUSH_I32) != 0 || emit_u32(compiler, 0U) != 0) return -1;
    if (emit_u8(compiler, BCVM_OP_STORE_LOCAL) != 0 || emit_u16(compiler, index) != 0) return -1;
    return expect(compiler, TOK_SEMI, "expected ';' after class declaration");
}

static int parse_class_chain(PrismCompiler* compiler, uint8_t type, const char* first,
    int allow_assignment, int base_call, uint8_t* result, int* assigned) {
    char name[32];
    *assigned = 0;
    for (;;) {
        uint8_t owner;
        int field;
        if (!is_class_type(type)) {
            compiler->error = "member access requires a class instance";
            return -1;
        }
        owner = (uint8_t)(type - LOCAL_TYPE_CLASS_BASE);
        if (first != 0) {
            copy_string(name, first, sizeof(name));
            first = 0;
        } else {
            if (expect(compiler, TOK_DOT, "expected '.' before member") != 0
                || !token_is_name(compiler->lexer.current.type)) {
                if (compiler->error == 0) compiler->error = "expected member name";
                return -1;
            }
            copy_string(name, compiler->lexer.current.text, sizeof(name));
            next_token(compiler);
        }
        if (compiler->lexer.current.type == TOK_LPAREN) {
            uint8_t count, types[PRISMCC_MAX_METHOD_PARAMS];
            int method;
            if (parse_class_arguments(compiler, &count, types) != 0) return -1;
            method = resolve_method(compiler, owner, name, count, types, 0);
            if (method >= 0 && (compiler->methods[method].flags & METHOD_STATIC)) {
                compiler->error = "static member requires a type";
                return -1;
            }
            if (method >= 0 && compiler->methods[method].access == CLASS_ACCESS_PROTECTED
                && compiler->current_class != compiler->methods[method].owner && !base_call
                && !class_derives_from(compiler, owner, compiler->current_class)) {
                compiler->error = "protected member is not accessible on this receiver";
                return -1;
            }
            if (method < 0 || emit_class_call(compiler, (uint8_t)method, !base_call
                    && (compiler->methods[method].flags & (METHOD_VIRTUAL | METHOD_OVERRIDE | METHOD_ABSTRACT))) != 0)
                return -1;
            type = compiler->methods[method].return_type;
        } else {
            ClassField* member;
            field = class_field_index(&compiler->classes[owner], name);
            if (field < 0) {
                int property_index = class_property_index(compiler, owner, name);
                if (property_index < 0) {
                    compiler->error = "unknown class field or property";
                    return -1;
                }
                ClassProperty* property = &compiler->properties[property_index];
                int assigning = compiler->lexer.current.type == TOK_ASSIGN;
                uint8_t method_index = assigning ? property->setter : property->getter;
                if (method_index == 0xFFU) {
                    compiler->error = assigning ? "property has no setter" : "property has no getter";
                    return -1;
                }
                ClassMethod* accessor = &compiler->methods[method_index];
                if (accessor->flags & METHOD_STATIC) {
                    compiler->error = "static member requires a type";
                    return -1;
                }
                if (!class_accessible(compiler, accessor->owner, accessor->access)) {
                    compiler->error = "class member is not accessible";
                    return -1;
                }
                if (accessor->access == CLASS_ACCESS_PROTECTED && compiler->current_class != accessor->owner
                    && !base_call && !class_derives_from(compiler, owner, compiler->current_class)) {
                    compiler->error = "protected member is not accessible on this receiver";
                    return -1;
                }
                type = property->type;
                if (assigning) {
                    uint8_t source;
                    if (!allow_assignment) {
                        compiler->error = "assignment is not an expression";
                        return -1;
                    }
                    next_token(compiler);
                    source = guess_expression_type(compiler);
                    if (parse_expression(compiler) != 0) return -1;
                    if (!types_compatible(compiler, type, source)) {
                        compiler->error = "property assignment type mismatch";
                        return -1;
                    }
                    if (type == LOCAL_TYPE_FLOAT && source == LOCAL_TYPE_INT
                        && (emit_u8(compiler, BCVM_OP_PUSH_I32) != 0
                            || emit_u32(compiler, PRISMCC_FLOAT_SCALE) != 0
                            || emit_u8(compiler, BCVM_OP_MUL) != 0)) return -1;
                }
                if (emit_class_call(compiler, method_index, !base_call
                    && (accessor->flags & (METHOD_VIRTUAL | METHOD_OVERRIDE | METHOD_ABSTRACT))) != 0)
                    return -1;
                if (assigning) {
                    if (emit_u8(compiler, BCVM_OP_POP) != 0) return -1;
                    *assigned = 1;
                    *result = type;
                    return 0;
                }
                base_call = 0;
                if (compiler->lexer.current.type != TOK_DOT) break;
                continue;
            }
            member = &compiler->classes[owner].fields[field];
            if (!class_accessible(compiler, member->owner, member->access)) {
                compiler->error = "class member is not accessible";
                return -1;
            }
            if (member->access == CLASS_ACCESS_PROTECTED && compiler->current_class != member->owner
                && !base_call && !class_derives_from(compiler, owner, compiler->current_class)) {
                compiler->error = "protected member is not accessible on this receiver";
                return -1;
            }
            type = member->type;
            if (compiler->lexer.current.type == TOK_ASSIGN) {
                uint8_t source;
                if (!allow_assignment) {
                    compiler->error = "assignment is not an expression";
                    return -1;
                }
                next_token(compiler);
                source = guess_expression_type(compiler);
                if (parse_expression(compiler) != 0) return -1;
                if (!types_compatible(compiler, type, source)) {
                    compiler->error = "class field assignment type mismatch";
                    return -1;
                }
                if (type == LOCAL_TYPE_FLOAT && source == LOCAL_TYPE_INT
                    && (emit_u8(compiler, BCVM_OP_PUSH_I32) != 0
                        || emit_u32(compiler, PRISMCC_FLOAT_SCALE) != 0
                        || emit_u8(compiler, BCVM_OP_MUL) != 0)) return -1;
                if (emit_u8(compiler, BCVM_OP_OBJ_SET) != 0 || emit_u8(compiler, (uint8_t)field) != 0)
                    return -1;
                *assigned = 1;
                *result = type;
                return 0;
            }
            if (emit_u8(compiler, BCVM_OP_OBJ_GET) != 0 || emit_u8(compiler, (uint8_t)field) != 0)
                return -1;
        }
        base_call = 0;
        if (compiler->lexer.current.type != TOK_DOT) break;
    }
    *result = type;
    return 0;
}

static int parse_static_chain(PrismCompiler* compiler, uint8_t owner, const char* first,
    int allow_assignment, uint8_t* result, int* assigned) {
    char name[32];
    uint8_t type;
    *assigned = 0;
    if (first != 0) copy_string(name, first, sizeof(name));
    else {
        if (expect(compiler, TOK_DOT, "expected '.' before static member") != 0
            || !token_is_name(compiler->lexer.current.type)) {
            if (compiler->error == 0) compiler->error = "expected static member name";
            return -1;
        }
        copy_string(name, compiler->lexer.current.text, sizeof(name));
        next_token(compiler);
    }
    if (compiler->lexer.current.type == TOK_LPAREN) {
        uint8_t count, types[PRISMCC_MAX_METHOD_PARAMS];
        int method;
        if (parse_class_arguments(compiler, &count, types) != 0) return -1;
        method = resolve_method(compiler, owner, name, count, types, 0);
        if (method < 0) return -1;
        if (!(compiler->methods[method].flags & METHOD_STATIC)) {
            compiler->error = "instance member requires an object";
            return -1;
        }
        type = compiler->methods[method].return_type;
        if (emit_class_call(compiler, (uint8_t)method, 0) != 0) return -1;
    } else {
        int field = class_static_field_index(compiler, owner, name);
        int property_index = class_property_index(compiler, owner, name);
        uint8_t access, member_owner, method_index = 0xFFU;
        int assigning = compiler->lexer.current.type == TOK_ASSIGN;
        if (field >= 0) {
            ClassStaticField* member = &compiler->static_fields[field];
            type = member->type;
            access = member->access;
            member_owner = member->owner;
        } else if (property_index >= 0) {
            ClassProperty* property = &compiler->properties[property_index];
            method_index = assigning ? property->setter : property->getter;
            if (method_index == 0xFFU) {
                compiler->error = assigning ? "property has no setter" : "property has no getter";
                return -1;
            }
            ClassMethod* accessor = &compiler->methods[method_index];
            if (!(accessor->flags & METHOD_STATIC)) {
                compiler->error = "instance member requires an object";
                return -1;
            }
            type = property->type;
            access = accessor->access;
            member_owner = accessor->owner;
        } else {
            compiler->error = "unknown static field or property";
            return -1;
        }
        if (!class_accessible(compiler, member_owner, access)) {
            compiler->error = "class member is not accessible";
            return -1;
        }
        if (assigning) {
            uint8_t source;
            if (!allow_assignment) {
                compiler->error = "assignment is not an expression";
                return -1;
            }
            next_token(compiler);
            source = guess_expression_type(compiler);
            if (parse_expression(compiler) != 0) return -1;
            if (!types_compatible(compiler, type, source)) {
                compiler->error = "static member assignment type mismatch";
                return -1;
            }
            if (type == LOCAL_TYPE_FLOAT && source == LOCAL_TYPE_INT
                && (emit_u8(compiler, BCVM_OP_PUSH_I32) != 0
                    || emit_u32(compiler, PRISMCC_FLOAT_SCALE) != 0
                    || emit_u8(compiler, BCVM_OP_MUL) != 0)) return -1;
        }
        if (field >= 0) {
            if (emit_u8(compiler, assigning ? BCVM_OP_STATIC_SET : BCVM_OP_STATIC_GET) != 0
                || emit_u16(compiler, compiler->static_fields[field].slot) != 0) return -1;
        } else {
            if (emit_class_call(compiler, method_index, 0) != 0) return -1;
            if (assigning && emit_u8(compiler, BCVM_OP_POP) != 0) return -1;
        }
        if (assigning) {
            *assigned = 1;
            *result = type;
            return 0;
        }
    }
    if (compiler->lexer.current.type == TOK_DOT)
        return parse_class_chain(compiler, type, 0, allow_assignment, 0, result, assigned);
    *result = type;
    return 0;
}

static int unqualified_static_member(PrismCompiler* compiler, uint8_t owner, const char* name) {
    if (compiler->lexer.current.type == TOK_LPAREN) {
        Lexer peek = compiler->lexer;
        uint8_t count, types[PRISMCC_MAX_METHOD_PARAMS];
        const char* saved_error = compiler->error;
        int method;
        if (infer_call_arguments(compiler, &peek, &count, types, PRISMCC_MAX_METHOD_PARAMS) != 0)
            return 0;
        method = resolve_method(compiler, owner, name, count, types, 0);
        compiler->error = saved_error;
        return method >= 0 && (compiler->methods[method].flags & METHOD_STATIC);
    }
    if (class_static_field_index(compiler, owner, name) >= 0) return 1;
    int property = class_property_index(compiler, owner, name);
    if (property >= 0) {
        uint8_t method = compiler->properties[property].getter != 0xFFU
            ? compiler->properties[property].getter : compiler->properties[property].setter;
        return (compiler->methods[method].flags & METHOD_STATIC) != 0;
    }
    return 0;
}

static int parse_new_expression(PrismCompiler* compiler, int allow_assignment, uint8_t* result, int* assigned) {
    int owner;
    next_token(compiler);
    if (parse_type(compiler, result, 0) != 0) return -1;
    if (!is_class_type(*result)) {
        if (*result != LOCAL_TYPE_INT && *result != LOCAL_TYPE_FLOAT) {
            compiler->error = "type cannot be constructed";
            return -1;
        }
        if (expect(compiler, TOK_LPAREN, "expected '(' after type") != 0
            || expect(compiler, TOK_RPAREN, "expected ')' after value constructor") != 0
            || emit_u8(compiler, BCVM_OP_PUSH_I32) != 0 || emit_u32(compiler, 0U) != 0) return -1;
        *assigned = 0;
        return 0;
    }
    owner = *result - LOCAL_TYPE_CLASS_BASE;
    if (emit_new_class(compiler, (uint8_t)owner, 1) != 0) return -1;
    *result = (uint8_t)(LOCAL_TYPE_CLASS_BASE + owner);
    *assigned = 0;
    if (compiler->lexer.current.type == TOK_DOT)
        return parse_class_chain(compiler, *result, 0, allow_assignment, 0, result, assigned);
    return 0;
}

static int has_class_method(const PrismCompiler* compiler, uint8_t owner, const char* name) {
    while (owner != 0xFFU) {
        for (uint32_t i = 0U; i < compiler->method_count; i++)
            if (compiler->methods[i].owner == owner
                && !(compiler->methods[i].flags & METHOD_CONSTRUCTOR)
                && string_equals(compiler->methods[i].name, name)) return 1;
        owner = compiler->classes[owner].base;
    }
    return 0;
}

static int parse_call_after_name(PrismCompiler* compiler, const char* name, int discard_return, uint8_t* result_type) {
    uint8_t arg_count = 0;
    uint8_t arg_types[PRISMCC_MAX_PARAMS];
    int api = compiler->application_mode ? application_call(name) : -1;
    uint32_t call_offset = compiler->lexer.current.offset;

    if (expect(compiler, TOK_LPAREN, "expected '(' in function call") != 0) {
        return -1;
    }

    if (compiler->lexer.current.type != TOK_RPAREN) {
        while (1) {
            if (arg_count >= PRISMCC_MAX_PARAMS) {
                compiler->error = "too many call arguments";
                return -1;
            }

            arg_types[arg_count] = guess_expression_type(compiler);

            if (parse_expression(compiler) != 0) {
                return -1;
            }

            arg_count++;
            if (compiler->lexer.current.type != TOK_COMMA) {
                break;
            }

            next_token(compiler);
        }
    }

    if (expect(compiler, TOK_RPAREN, "expected ')' after call arguments") != 0) {
        return -1;
    }

    if (api >= 0) {
        const ApplicationCall* call = &application_calls[api];
        if ((api >= APP_API_GUI_TITLE && !compiler->gui_mode) || (api == APP_API_WRITE && compiler->gui_mode))
            compiler->error = "API call is unavailable for this Application type";
        else if (arg_count != call->arity)
            compiler->error = call->arity == 0U ? "Application API call takes no arguments"
                : "wrong number of arguments for Application API call";
        else for (uint32_t i = 0U; i < arg_count; i++) {
            int string = (call->string_arguments & (1U << i)) != 0U;
            if (arg_types[i] != (string ? LOCAL_TYPE_STRING : LOCAL_TYPE_INT)) {
                compiler->error = string ? "Application API call requires a string argument"
                    : "Application API call requires an integer control ID";
                break;
            }
        }
        if (compiler->error != 0) {
            compiler->lexer.current.offset = call_offset;
            compiler->error_has_location = 1U;
            return -1;
        }
        if (emit_u8(compiler, BCVM_OP_APPLICATION) != 0 || emit_u8(compiler, (uint8_t)api) != 0)
            return -1;
        if (result_type != 0) *result_type = call->string_result ? LOCAL_TYPE_STRING : LOCAL_TYPE_INT;
        return discard_return ? emit_u8(compiler, BCVM_OP_POP) : 0;
    }

    if (result_type != 0) {
        int function = resolve_function_overload(compiler, name, arg_count, arg_types);
        if (function < 0) {
            if (compiler->error == 0) compiler->error = "no matching function";
            return -1;
        }
        *result_type = compiler->functions[function].return_type;
    }
    if (emit_call_by_name(compiler, name, arg_count, arg_types) != 0) {
        return -1;
    }

    compiler->call_patches[compiler->call_patch_count - 1U].expects_value = discard_return ? 0U : 1U;

    if (discard_return) {
        return emit_u8(compiler, BCVM_OP_POP);
    }

    return 0;
}

static int parse_assignment_after_name(PrismCompiler* compiler, const char* name) {
    Local* local = find_local_entry(compiler, name);
    uint16_t local_index;
    uint8_t rhs_type;

    if (local == 0) {
        compiler->error = "assignment to unknown identifier";
        return -1;
    }

    if (local->type == (uint8_t)LOCAL_TYPE_ARRAY) {
        compiler->error = "array assignment requires index";
        return -1;
    }

    local_index = local->index;

    if (expect(compiler, TOK_ASSIGN, "expected '=' in assignment") != 0) {
        return -1;
    }

    rhs_type = guess_expression_type(compiler);
    if (parse_expression(compiler) != 0) {
        return -1;
    }

    if (!types_compatible(compiler, local->type, rhs_type)) {
        compiler->error = "assignment type mismatch";
        return -1;
    }

    if (local->type == (uint8_t)LOCAL_TYPE_FLOAT && rhs_type == (uint8_t)LOCAL_TYPE_INT) {
        if (emit_u8(compiler, BCVM_OP_PUSH_I32) != 0
            || emit_u32(compiler, PRISMCC_FLOAT_SCALE) != 0
            || emit_u8(compiler, BCVM_OP_MUL) != 0) {
            return -1;
        }
    }

    if (emit_u8(compiler, BCVM_OP_STORE_LOCAL) != 0 || emit_u16(compiler, local_index) != 0) {
        return -1;
    }

    return 0;
}

static int emit_local_update(PrismCompiler* compiler, Local* local, int delta, int keep_result, int postfix_result) {
    uint8_t op;

    if (local == 0) {
        compiler->error = "assignment to unknown identifier";
        return -1;
    }

    if (local->type != (uint8_t)LOCAL_TYPE_INT) {
        compiler->error = "increment/decrement requires int variable";
        return -1;
    }

    op = (delta >= 0) ? BCVM_OP_ADD : BCVM_OP_SUB;

    if (postfix_result) {
        if (emit_u8(compiler, BCVM_OP_LOAD_LOCAL) != 0 || emit_u16(compiler, local->index) != 0) {
            return -1;
        }
    }

    if (emit_u8(compiler, BCVM_OP_LOAD_LOCAL) != 0 || emit_u16(compiler, local->index) != 0) {
        return -1;
    }

    if (emit_u8(compiler, BCVM_OP_PUSH_I32) != 0 || emit_u32(compiler, 1U) != 0) {
        return -1;
    }

    if (emit_u8(compiler, op) != 0) {
        return -1;
    }

    if (emit_u8(compiler, BCVM_OP_STORE_LOCAL) != 0 || emit_u16(compiler, local->index) != 0) {
        return -1;
    }

    if (keep_result && !postfix_result) {
        if (emit_u8(compiler, BCVM_OP_LOAD_LOCAL) != 0 || emit_u16(compiler, local->index) != 0) {
            return -1;
        }
    }

    return 0;
}

static int parse_prefix_update(PrismCompiler* compiler, int delta) {
    char name[PRISMCC_MAX_TOKEN_TEXT];
    Local* local;

    next_token(compiler);

    if (!token_is_name(compiler->lexer.current.type)) {
        compiler->error = "expected identifier after increment/decrement";
        return -1;
    }

    copy_string(name, compiler->lexer.current.text, sizeof(name));
    next_token(compiler);

    local = find_local_entry(compiler, name);
    return emit_local_update(compiler, local, delta, 1, 0);
}

static int parse_array_store_after_name(PrismCompiler* compiler, const char* name) {
    Local* local = find_local_entry(compiler, name);
    uint8_t rhs_type;

    if (local == 0) {
        compiler->error = "assignment to unknown identifier";
        return -1;
    }

    if (local->type != (uint8_t)LOCAL_TYPE_ARRAY) {
        compiler->error = "indexed assignment requires an array variable";
        return -1;
    }

    if (emit_u8(compiler, BCVM_OP_LOAD_LOCAL) != 0 || emit_u16(compiler, local->index) != 0) {
        return -1;
    }

    if (expect(compiler, TOK_LBRACKET, "expected '[' in array assignment") != 0) {
        return -1;
    }

    if (parse_expression(compiler) != 0) {
        return -1;
    }

    if (expect(compiler, TOK_RBRACKET, "expected ']' after array index") != 0) {
        return -1;
    }

    if (compiler->lexer.current.type == TOK_DOT && is_class_type(local->array_value_type)) {
        uint8_t result;
        int assigned;
        if (emit_u8(compiler, BCVM_OP_ARR_GET) != 0
            || parse_class_chain(compiler, local->array_value_type, 0, 1, 0, &result, &assigned) != 0)
            return -1;
        return assigned ? 0 : emit_u8(compiler, BCVM_OP_POP);
    }

    if (expect(compiler, TOK_ASSIGN, "expected '=' in assignment") != 0) {
        return -1;
    }

    rhs_type = guess_expression_type(compiler);
    if (parse_expression(compiler) != 0) {
        return -1;
    }

    if (!types_compatible(compiler, local->array_value_type, rhs_type)) {
        compiler->error = "array element type mismatch";
        return -1;
    }

    if (local->array_value_type == (uint8_t)LOCAL_TYPE_FLOAT && rhs_type == (uint8_t)LOCAL_TYPE_INT) {
        if (emit_u8(compiler, BCVM_OP_PUSH_I32) != 0
            || emit_u32(compiler, PRISMCC_FLOAT_SCALE) != 0
            || emit_u8(compiler, BCVM_OP_MUL) != 0) {
            return -1;
        }
    }

    return emit_u8(compiler, BCVM_OP_ARR_SET);
}

static int parse_struct_store_after_name(PrismCompiler* compiler, const char* name) {
    Local* local = find_local_entry(compiler, name);
    StructDef* def;
    int field_index;

    if (local == 0) {
        compiler->error = "assignment to unknown identifier";
        return -1;
    }

    if (local->type != (uint8_t)LOCAL_TYPE_STRUCT || local->struct_index == 0xFFU) {
        compiler->error = "field assignment requires a struct variable";
        return -1;
    }

    def = &compiler->structs[local->struct_index];

    if (expect(compiler, TOK_DOT, "expected '.' in field assignment") != 0) {
        return -1;
    }

    if (!token_is_name(compiler->lexer.current.type)) {
        compiler->error = "expected field name";
        return -1;
    }

    field_index = find_struct_field_index(def, compiler->lexer.current.text);
    if (field_index < 0) {
        compiler->error = "unknown struct field";
        return -1;
    }

    next_token(compiler);

    if (expect(compiler, TOK_ASSIGN, "expected '=' in field assignment") != 0) {
        return -1;
    }

    if (emit_u8(compiler, BCVM_OP_LOAD_LOCAL) != 0 || emit_u8(compiler, local->index) != 0) {
        return -1;
    }

    if (emit_u8(compiler, BCVM_OP_PUSH_I32) != 0 || emit_u32(compiler, (uint32_t)field_index) != 0) {
        return -1;
    }

    if (parse_expression(compiler) != 0) {
        return -1;
    }

    return emit_u8(compiler, BCVM_OP_ARR_SET);
}

static int parse_for_clause_item(PrismCompiler* compiler, int allow_declaration) {
    if (compiler->lexer.current.type == TOK_INT) {
        if (!allow_declaration) {
            compiler->error = "for increment does not support declaration";
            return -1;
        }
        return parse_for_int_declaration(compiler);
    }

    if (compiler->lexer.current.type == TOK_CHAR_TYPE) {
        if (!allow_declaration) {
            compiler->error = "for increment does not support declaration";
            return -1;
        }
        return parse_for_char_declaration(compiler);
    }

    if (compiler->lexer.current.type == TOK_STRING_TYPE) {
        if (!allow_declaration) {
            compiler->error = "for increment does not support declaration";
            return -1;
        }
        return parse_for_string_declaration(compiler);
    }

    if (compiler->lexer.current.type == TOK_STRUCT
        || compiler->lexer.current.type == TOK_CLASS) {
        if (!allow_declaration) {
            compiler->error = "for increment does not support declaration";
            return -1;
        }

        return parse_struct_variable_declaration(compiler, 0);
    }

    if (compiler->lexer.current.type == TOK_FLOAT_TYPE) {
        if (!allow_declaration) {
            compiler->error = "for increment does not support declaration";
            return -1;
        }
        return parse_for_float_declaration(compiler);
    }

    if (compiler->lexer.current.type == TOK_INT8) {
        if (!allow_declaration) {
            compiler->error = "for increment does not support declaration";
            return -1;
        }
        return parse_for_int8_declaration(compiler);
    }

    if (compiler->lexer.current.type == TOK_INT16) {
        if (!allow_declaration) {
            compiler->error = "for increment does not support declaration";
            return -1;
        }
        return parse_for_int16_declaration(compiler);
    }

    if (compiler->lexer.current.type == TOK_INT32) {
        if (!allow_declaration) {
            compiler->error = "for increment does not support declaration";
            return -1;
        }
        return parse_for_int32_declaration(compiler);
    }

    if (compiler->lexer.current.type == TOK_UINT8) {
        if (!allow_declaration) {
            compiler->error = "for increment does not support declaration";
            return -1;
        }
        return parse_for_uint8_declaration(compiler);
    }

    if (compiler->lexer.current.type == TOK_UINT16) {
        if (!allow_declaration) {
            compiler->error = "for increment does not support declaration";
            return -1;
        }
        return parse_for_uint16_declaration(compiler);
    }

    if (compiler->lexer.current.type == TOK_UINT32) {
        if (!allow_declaration) {
            compiler->error = "for increment does not support declaration";
            return -1;
        }
        return parse_for_uint32_declaration(compiler);
    }

    if (token_is_name(compiler->lexer.current.type)) {
        char name[PRISMCC_MAX_TOKEN_TEXT];
        Local* local;

        copy_string(name, compiler->lexer.current.text, sizeof(name));
        next_token(compiler);

        local = find_local_entry(compiler, name);

        if (compiler->lexer.current.type == TOK_ASSIGN) {
            return parse_assignment_after_name(compiler, name);
        }

        if (compiler->lexer.current.type == TOK_DOT) {
            return parse_struct_store_after_name(compiler, name);
        }

        if (compiler->lexer.current.type == TOK_LBRACKET) {
            return parse_array_store_after_name(compiler, name);
        }

        if (compiler->lexer.current.type == TOK_LPAREN) {
            return parse_call_after_name(compiler, name, 1, 0);
        }

        if (compiler->lexer.current.type == TOK_PLUSPLUS) {
            next_token(compiler);
            return emit_local_update(compiler, local, 1, 0, 0);
        }

        if (compiler->lexer.current.type == TOK_MINUSMINUS) {
            next_token(compiler);
            return emit_local_update(compiler, local, -1, 0, 0);
        }

        compiler->error = "unsupported for clause item";
        return -1;
    }

    if (parse_expression(compiler) != 0) {
        return -1;
    }

    return emit_u8(compiler, BCVM_OP_POP);
}

static int parse_driver_builtin(PrismCompiler* compiler, TokenType builtin) {
    uint8_t argument_count;

    if (!compiler->driver_mode) {
        compiler->error = "driver hardware APIs are only available in .pdr/.pdrv modules";
        return -1;
    }

    next_token(compiler);
    if (expect(compiler, TOK_LPAREN, "expected '(' after driver API") != 0) {
        return -1;
    }

    switch (builtin) {
        case TOK_DRIVER_SERIAL_READ:
        case TOK_DRIVER_SHOULD_STOP:
        case TOK_DRIVER_IRQ_READ:
        case TOK_DRIVER_IRQ_DROPPED:
        case TOK_DRIVER_IRQ_ACK:
            argument_count = 0U;
            break;
        case TOK_DRIVER_SERIAL_WRITE:
        case TOK_DRIVER_PORT_READ8:
        case TOK_DRIVER_MMIO_READ32:
        case TOK_DRIVER_PCI_CLAIM:
        case TOK_DRIVER_DMA_ALLOC:
        case TOK_DRIVER_DMA_PHYSICAL:
        case TOK_DRIVER_DMA_FREE:
        case TOK_DRIVER_STATE_READ:
        case TOK_DRIVER_PCI_SUBSCRIBE_IRQ:
            argument_count = 1U;
            break;
        case TOK_DRIVER_PORT_WRITE8:
        case TOK_DRIVER_MMIO_WRITE32:
        case TOK_DRIVER_PCI_FIND:
        case TOK_DRIVER_PCI_READ_CONFIG32:
        case TOK_DRIVER_PCI_READ_BAR32:
        case TOK_DRIVER_PCI_ENABLE:
        case TOK_DRIVER_PCI_DISABLE:
        case TOK_DRIVER_PCI_CLAIM_IO_BAR:
        case TOK_DRIVER_PCI_CLAIM_MMIO_BAR:
        case TOK_DRIVER_PCI_MMIO_READ32:
        case TOK_DRIVER_DMA_ALLOC_BELOW:
        case TOK_DRIVER_STATE_WRITE:
            argument_count = 2U;
            break;
        case TOK_DRIVER_PCI_IO_READ:
        case TOK_DRIVER_PCI_MMIO_WRITE32:
        case TOK_DRIVER_DMA_READ:
            argument_count = 3U;
            break;
        case TOK_DRIVER_PCI_IO_WRITE:
        case TOK_DRIVER_DMA_WRITE:
            argument_count = 4U;
            break;
        default:
            compiler->error = "unsupported driver API";
            return -1;
    }

    for (uint8_t argument = 0U; argument < argument_count; ++argument) {
        uint8_t argument_type = guess_expression_type(compiler);
        if (parse_expression(compiler) != 0) {
            return -1;
        }

        if (builtin == TOK_DRIVER_SERIAL_WRITE) {
            if (argument_type != (uint8_t)LOCAL_TYPE_STRING) {
                compiler->error = "driver_serial_write requires a string";
                return -1;
            }
        } else if (argument_type != (uint8_t)LOCAL_TYPE_INT) {
            compiler->error = "driver hardware API arguments must be integers";
            return -1;
        }

        if (argument + 1U < argument_count
            && expect(compiler, TOK_COMMA, "expected ',' between driver API arguments") != 0) {
            return -1;
        }
    }

    if (expect(compiler, TOK_RPAREN, "expected ')' after driver API arguments") != 0) {
        return -1;
    }

    switch (builtin) {
        case TOK_DRIVER_SERIAL_WRITE:
            return emit_u8(compiler, BCVM_OP_DRIVER_SERIAL_WRITE);
        case TOK_DRIVER_SERIAL_READ:
            return emit_u8(compiler, BCVM_OP_DRIVER_SERIAL_READ);
        case TOK_DRIVER_PORT_READ8:
            return emit_u8(compiler, BCVM_OP_DRIVER_PORT_READ8);
        case TOK_DRIVER_PORT_WRITE8:
            return emit_u8(compiler, BCVM_OP_DRIVER_PORT_WRITE8);
        case TOK_DRIVER_MMIO_READ32:
            return emit_u8(compiler, BCVM_OP_DRIVER_MMIO_READ32);
        case TOK_DRIVER_MMIO_WRITE32:
            return emit_u8(compiler, BCVM_OP_DRIVER_MMIO_WRITE32);
        case TOK_DRIVER_SHOULD_STOP:
            return emit_u8(compiler, BCVM_OP_DRIVER_SHOULD_STOP);
        case TOK_DRIVER_PCI_FIND:
            return emit_u8(compiler, BCVM_OP_DRIVER_PCI_FIND);
        case TOK_DRIVER_PCI_READ_CONFIG32:
            return emit_u8(compiler, BCVM_OP_DRIVER_PCI_READ_CONFIG32);
        case TOK_DRIVER_PCI_READ_BAR32:
            return emit_u8(compiler, BCVM_OP_DRIVER_PCI_READ_BAR32);
        case TOK_DRIVER_PCI_CLAIM:
            return emit_u8(compiler, BCVM_OP_DRIVER_PCI_CLAIM);
        case TOK_DRIVER_PCI_ENABLE:
            return emit_u8(compiler, BCVM_OP_DRIVER_PCI_ENABLE);
        case TOK_DRIVER_PCI_DISABLE:
            return emit_u8(compiler, BCVM_OP_DRIVER_PCI_DISABLE);
        case TOK_DRIVER_PCI_CLAIM_IO_BAR:
            return emit_u8(compiler, BCVM_OP_DRIVER_PCI_CLAIM_IO_BAR);
        case TOK_DRIVER_PCI_CLAIM_MMIO_BAR:
            return emit_u8(compiler, BCVM_OP_DRIVER_PCI_CLAIM_MMIO_BAR);
        case TOK_DRIVER_PCI_IO_READ:
            return emit_u8(compiler, BCVM_OP_DRIVER_PCI_IO_READ);
        case TOK_DRIVER_PCI_IO_WRITE:
            return emit_u8(compiler, BCVM_OP_DRIVER_PCI_IO_WRITE);
        case TOK_DRIVER_PCI_MMIO_READ32:
            return emit_u8(compiler, BCVM_OP_DRIVER_PCI_MMIO_READ32);
        case TOK_DRIVER_PCI_MMIO_WRITE32:
            return emit_u8(compiler, BCVM_OP_DRIVER_PCI_MMIO_WRITE32);
        case TOK_DRIVER_DMA_ALLOC:
            return emit_u8(compiler, BCVM_OP_DRIVER_DMA_ALLOC);
        case TOK_DRIVER_DMA_ALLOC_BELOW:
            return emit_u8(compiler, BCVM_OP_DRIVER_DMA_ALLOC_BELOW);
        case TOK_DRIVER_DMA_PHYSICAL:
            return emit_u8(compiler, BCVM_OP_DRIVER_DMA_PHYSICAL);
        case TOK_DRIVER_DMA_READ:
            return emit_u8(compiler, BCVM_OP_DRIVER_DMA_READ);
        case TOK_DRIVER_DMA_WRITE:
            return emit_u8(compiler, BCVM_OP_DRIVER_DMA_WRITE);
        case TOK_DRIVER_DMA_FREE:
            return emit_u8(compiler, BCVM_OP_DRIVER_DMA_FREE);
        case TOK_DRIVER_STATE_READ:
            return emit_u8(compiler, BCVM_OP_DRIVER_STATE_READ);
        case TOK_DRIVER_STATE_WRITE:
            return emit_u8(compiler, BCVM_OP_DRIVER_STATE_WRITE);
        case TOK_DRIVER_PCI_SUBSCRIBE_IRQ:
            return emit_u8(compiler, BCVM_OP_DRIVER_PCI_SUBSCRIBE_IRQ);
        case TOK_DRIVER_IRQ_READ:
            return emit_u8(compiler, BCVM_OP_DRIVER_IRQ_READ);
        case TOK_DRIVER_IRQ_DROPPED:
            return emit_u8(compiler, BCVM_OP_DRIVER_IRQ_DROPPED);
        case TOK_DRIVER_IRQ_ACK:
            return emit_u8(compiler, BCVM_OP_DRIVER_IRQ_ACK);
        default:
            compiler->error = "unsupported driver API";
            return -1;
    }
}

static int builtin_key_value(const char* name, int32_t* value) {
    if (name[0] == 'K' && name[1] == 'E' && name[2] == 'Y' && name[3] == '_'
        && name[5] == '\0') {
        if (name[4] >= 'A' && name[4] <= 'Z') {
            *value = (int32_t)name[4] + ('a' - 'A');
            return 1;
        }
        if (name[4] >= '0' && name[4] <= '9') {
            *value = (int32_t)name[4];
            return 1;
        }
    }

    if (string_equals(name, "KEY_ENTER")) {
        *value = '\n';
    } else if (string_equals(name, "KEY_ESCAPE")) {
        *value = 27;
    } else if (string_equals(name, "KEY_BACKSPACE")) {
        *value = '\b';
    } else if (string_equals(name, "KEY_TAB")) {
        *value = '\t';
    } else if (string_equals(name, "KEY_SPACE")) {
        *value = ' ';
    } else {
        return 0;
    }

    return 1;
}

static int parse_primary(PrismCompiler* compiler) {
    Token token = compiler->lexer.current;

    if (token.type == TOK_NULL) {
        next_token(compiler);
        return emit_u8(compiler, BCVM_OP_PUSH_I32) != 0 ? -1 : emit_u32(compiler, 0U);
    }

    if (token.type == TOK_NEW) {
        int assigned;
        uint8_t result;
        if (parse_new_expression(compiler, 0, &result, &assigned) != 0) return -1;
        if (result == LOCAL_TYPE_VOID) {
            compiler->error = "void method call cannot be used as a value";
            return -1;
        }
        return 0;
    }

    if (token.type == TOK_FILE_READ) {
        uint8_t path_type;

        next_token(compiler);

        if (expect(compiler, TOK_LPAREN, "expected '(' after file_read") != 0) {
            return -1;
        }

        path_type = guess_expression_type(compiler);
        if (parse_expression(compiler) != 0) {
            return -1;
        }

        if (path_type != (uint8_t)LOCAL_TYPE_STRING) {
            compiler->error = "file_read path must be string";
            return -1;
        }

        if (expect(compiler, TOK_RPAREN, "expected ')' after file_read path") != 0) {
            return -1;
        }

        return emit_u8(compiler, BCVM_OP_FILE_READ);
    }

    if (token.type == TOK_FILE_EXISTS) {
        uint8_t path_type;

        next_token(compiler);

        if (expect(compiler, TOK_LPAREN, "expected '(' after file_exists") != 0) {
            return -1;
        }

        path_type = guess_expression_type(compiler);
        if (parse_expression(compiler) != 0) {
            return -1;
        }

        if (path_type != (uint8_t)LOCAL_TYPE_STRING) {
            compiler->error = "file_exists path must be string";
            return -1;
        }

        if (expect(compiler, TOK_RPAREN, "expected ')' after file_exists path") != 0) {
            return -1;
        }

        return emit_u8(compiler, BCVM_OP_FILE_EXISTS);
    }

    if (token.type == TOK_READ_TEXT) {
        next_token(compiler);

        if (expect(compiler, TOK_LPAREN, "expected '(' after read_text") != 0) {
            return -1;
        }

        if (compiler->lexer.current.type != TOK_RPAREN) {
            if (parse_expression(compiler) != 0) {
                return -1;
            }

            if (emit_u8(compiler, BCVM_OP_PRINT_STR_VAL) != 0) {
                return -1;
            }
        }

        if (expect(compiler, TOK_RPAREN, "expected ')' after read_text") != 0) {
            return -1;
        }

        return emit_u8(compiler, BCVM_OP_READ_TEXT);
    }

    if (token.type == TOK_INPUT_LEN) {
        next_token(compiler);

        if (expect(compiler, TOK_LPAREN, "expected '(' after input_len") != 0) {
            return -1;
        }

        if (expect(compiler, TOK_RPAREN, "expected ')' after input_len") != 0) {
            return -1;
        }

        return emit_u8(compiler, BCVM_OP_INPUT_LEN);
    }

    if (token.type == TOK_INPUT_EQ) {
        Token str;
        uint16_t offset;
        uint16_t length;

        next_token(compiler);

        if (expect(compiler, TOK_LPAREN, "expected '(' after input_eq") != 0) {
            return -1;
        }

        if (compiler->lexer.current.type != TOK_STRING) {
            compiler->error = "input_eq requires string literal";
            return -1;
        }

        str = compiler->lexer.current;
        length = (uint16_t)string_length(str.text);
        if (add_data(compiler, str.text, length, &offset) != 0) {
            return -1;
        }

        next_token(compiler);

        if (expect(compiler, TOK_RPAREN, "expected ')' after input_eq") != 0) {
            return -1;
        }

        if (emit_u8(compiler, BCVM_OP_INPUT_EQ) != 0
            || emit_u16(compiler, offset) != 0
            || emit_u16(compiler, length) != 0) {
            return -1;
        }

        return 0;
    }

    if (token.type == TOK_STRING_LEN) {
        next_token(compiler);

        if (expect(compiler, TOK_LPAREN, "expected '(' after string_len") != 0) {
            return -1;
        }

        if (parse_expression(compiler) != 0) {
            return -1;
        }

        if (expect(compiler, TOK_RPAREN, "expected ')' after string_len") != 0) {
            return -1;
        }

        if (emit_u8(compiler, BCVM_OP_STR_LEN) != 0) {
            return -1;
        }

        return 0;
    }

    if (token.type == TOK_STRING_EQ) {
        next_token(compiler);

        if (expect(compiler, TOK_LPAREN, "expected '(' after string_eq") != 0) {
            return -1;
        }

        if (parse_expression(compiler) != 0) {
            return -1;
        }

        if (expect(compiler, TOK_COMMA, "expected ',' in string_eq") != 0) {
            return -1;
        }

        if (parse_expression(compiler) != 0) {
            return -1;
        }

        if (expect(compiler, TOK_RPAREN, "expected ')' after string_eq") != 0) {
            return -1;
        }

        return emit_u8(compiler, BCVM_OP_STR_EQ);
    }

    if (token.type == TOK_INPUT_INT) {
        next_token(compiler);

        if (expect(compiler, TOK_LPAREN, "expected '(' after input_int") != 0) {
            return -1;
        }

        if (expect(compiler, TOK_RPAREN, "expected ')' after input_int") != 0) {
            return -1;
        }

        return emit_u8(compiler, BCVM_OP_READ_INT);
    }

    if (token.type == TOK_APP_SHOULD_QUIT) {
        next_token(compiler);

        if (expect(compiler, TOK_LPAREN, "expected '(' after app_should_quit") != 0) {
            return -1;
        }

        if (expect(compiler, TOK_RPAREN, "expected ')' after app_should_quit") != 0) {
            return -1;
        }

        return emit_u8(compiler, BCVM_OP_APP_SHOULD_QUIT);
    }

    if (token.type == TOK_APP_READ_KEY) {
        if (compiler->driver_mode) {
            compiler->error = "read_key is only available to PrismCC apps";
            return -1;
        }

        next_token(compiler);
        if (expect(compiler, TOK_LPAREN, "expected '(' after read_key") != 0
            || expect(compiler, TOK_RPAREN, "expected ')' after read_key") != 0) {
            return -1;
        }
        return emit_u8(compiler, BCVM_OP_APP_READ_KEY);
    }

    if (token.type == TOK_APP_WAIT_KEY_RELEASE) {
        if (compiler->driver_mode) {
            compiler->error = "app_wait_key_release is only available to PrismCC apps";
            return -1;
        }
        next_token(compiler);
        if (expect(compiler, TOK_LPAREN, "expected '(' after app_wait_key_release") != 0
            || parse_expression(compiler) != 0
            || expect(compiler, TOK_RPAREN, "expected ')' after app_wait_key_release") != 0) {
            return -1;
        }
        return emit_u8(compiler, BCVM_OP_APP_WAIT_KEY_RELEASE);
    }

    if (token.type == TOK_DRIVER_SERVICE_CALL) {
        if (compiler->driver_mode) {
            compiler->error = "driver_service_call is only available to PrismCC apps";
            return -1;
        }

        next_token(compiler);
        if (expect(compiler, TOK_LPAREN, "expected '(' after driver_service_call") != 0) {
            return -1;
        }
        for (uint8_t argument = 0U; argument < 4U; ++argument) {
            if (guess_expression_type(compiler) != (uint8_t)LOCAL_TYPE_INT
                || parse_expression(compiler) != 0) {
                if (compiler->error == 0) {
                    compiler->error = "driver_service_call arguments must be integers";
                }
                return -1;
            }
            if (argument + 1U < 4U
                && expect(compiler, TOK_COMMA,
                    "expected ',' between driver_service_call arguments") != 0) {
                return -1;
            }
        }
        if (expect(compiler, TOK_RPAREN,
                "expected ')' after driver_service_call arguments") != 0) {
            return -1;
        }
        return emit_u8(compiler, BCVM_OP_DRIVER_SERVICE_CALL);
    }

    if (token.type == TOK_DRIVER_SERVICE_FIND) {
        if (compiler->driver_mode) {
            compiler->error = "driver_service_find is only available to PrismCC apps";
            return -1;
        }

        next_token(compiler);
        if (expect(compiler, TOK_LPAREN,
                "expected '(' after driver_service_find") != 0
            || guess_expression_type(compiler) != (uint8_t)LOCAL_TYPE_INT
            || parse_expression(compiler) != 0
            || expect(compiler, TOK_RPAREN,
                "expected ')' after driver_service_find argument") != 0) {
            if (compiler->error == 0) {
                compiler->error = "driver_service_find argument must be an integer";
            }
            return -1;
        }
        return emit_u8(compiler, BCVM_OP_DRIVER_SERVICE_FIND);
    }

    if (token.type == TOK_DRIVER_SERIAL_WRITE
        || token.type == TOK_DRIVER_SERIAL_READ
        || token.type == TOK_DRIVER_PORT_READ8
        || token.type == TOK_DRIVER_PORT_WRITE8
        || token.type == TOK_DRIVER_MMIO_READ32
        || token.type == TOK_DRIVER_MMIO_WRITE32
        || token.type == TOK_DRIVER_PCI_FIND
        || token.type == TOK_DRIVER_PCI_READ_CONFIG32
        || token.type == TOK_DRIVER_PCI_READ_BAR32
        || token.type == TOK_DRIVER_PCI_CLAIM
        || token.type == TOK_DRIVER_PCI_ENABLE
        || token.type == TOK_DRIVER_PCI_DISABLE
        || token.type == TOK_DRIVER_PCI_CLAIM_IO_BAR
        || token.type == TOK_DRIVER_PCI_CLAIM_MMIO_BAR
        || token.type == TOK_DRIVER_PCI_IO_READ
        || token.type == TOK_DRIVER_PCI_IO_WRITE
        || token.type == TOK_DRIVER_PCI_MMIO_READ32
        || token.type == TOK_DRIVER_PCI_MMIO_WRITE32
        || token.type == TOK_DRIVER_DMA_ALLOC
        || token.type == TOK_DRIVER_DMA_ALLOC_BELOW
        || token.type == TOK_DRIVER_DMA_PHYSICAL
        || token.type == TOK_DRIVER_DMA_READ
        || token.type == TOK_DRIVER_DMA_WRITE
        || token.type == TOK_DRIVER_DMA_FREE
        || token.type == TOK_DRIVER_STATE_READ
        || token.type == TOK_DRIVER_STATE_WRITE
        || token.type == TOK_DRIVER_PCI_SUBSCRIBE_IRQ
        || token.type == TOK_DRIVER_IRQ_READ
        || token.type == TOK_DRIVER_IRQ_DROPPED
        || token.type == TOK_DRIVER_IRQ_ACK
        || token.type == TOK_DRIVER_SHOULD_STOP) {
        return parse_driver_builtin(compiler, token.type);
    }

    if (token.type == TOK_NUMBER) {
        if (emit_u8(compiler, BCVM_OP_PUSH_I32) != 0 || emit_u32(compiler, (uint32_t)token.number) != 0) {
            return -1;
        }

        next_token(compiler);
        return compiler->error == 0 ? 0 : -1;
    }

    if (token.type == TOK_FLOAT_NUMBER) {
        if (emit_u8(compiler, BCVM_OP_PUSH_I32) != 0 || emit_u32(compiler, (uint32_t)token.number) != 0) {
            return -1;
        }

        next_token(compiler);
        return compiler->error == 0 ? 0 : -1;
    }

    if (token.type == TOK_STRING) {
        uint16_t offset;
        uint16_t length = (uint16_t)string_length(token.text);
        uint32_t descriptor;

        if (add_data(compiler, token.text, length, &offset) != 0) {
            return -1;
        }

        descriptor = make_literal_string_descriptor(offset, length);
        if (emit_u8(compiler, BCVM_OP_PUSH_I32) != 0 || emit_u32(compiler, descriptor) != 0) {
            return -1;
        }

        next_token(compiler);
        return 0;
    }

    if (starts_generic_type(compiler)) {
        uint8_t type, result;
        int assigned;
        if (parse_type(compiler, &type, 0) != 0 || !is_class_type(type)
            || parse_static_chain(compiler, (uint8_t)(type - LOCAL_TYPE_CLASS_BASE),
                0, 0, &result, &assigned) != 0) return -1;
        if (result == LOCAL_TYPE_VOID) {
            compiler->error = "void method call cannot be used as a value";
            return -1;
        }
        return 0;
    }

    if (token_is_name(token.type) || token.type == TOK_THIS || token.type == TOK_BASE) {
        char name[PRISMCC_MAX_TOKEN_TEXT];
        Local* local;
        int32_t key_value;

        copy_string(name, token.type == TOK_THIS || token.type == TOK_BASE ? "this" : token.text, sizeof(name));
        next_token(compiler);

        if (compiler->lexer.current.type == TOK_LPAREN) {
            if (compiler->current_class != 0xFFU
                && unqualified_static_member(compiler, compiler->current_class, name)) {
                uint8_t result;
                int assigned;
                if (parse_static_chain(compiler, compiler->current_class, name, 0, &result, &assigned) != 0)
                    return -1;
                if (result == LOCAL_TYPE_VOID) {
                    compiler->error = "void method call cannot be used as a value";
                    return -1;
                }
                return 0;
            }
            if (compiler->current_class != 0xFFU && has_class_method(compiler, compiler->current_class, name)) {
                uint8_t result;
                int assigned;
                Local* self = find_local_entry(compiler, "this");
                if (self == 0) {
                    compiler->error = "instance member requires an object";
                    return -1;
                }
                if (emit_u8(compiler, BCVM_OP_LOAD_LOCAL) != 0
                    || emit_u16(compiler, self->index) != 0
                    || parse_class_chain(compiler, (uint8_t)(LOCAL_TYPE_CLASS_BASE + compiler->current_class),
                        name, 0, 0, &result, &assigned) != 0) return -1;
                if (result == LOCAL_TYPE_VOID) {
                    compiler->error = "void method call cannot be used as a value";
                    return -1;
                }
                return 0;
            }
            uint8_t result;
            if (parse_call_after_name(compiler, name, 0, &result) != 0) return -1;
            if (compiler->lexer.current.type == TOK_DOT) {
                int assigned;
                if (parse_class_chain(compiler, result, 0, 0, 0, &result, &assigned) != 0) return -1;
                if (result == LOCAL_TYPE_VOID) {
                    compiler->error = "void method call cannot be used as a value";
                    return -1;
                }
            }
            return 0;
        }

        if (builtin_key_value(name, &key_value)) {
            if (emit_u8(compiler, BCVM_OP_PUSH_I32) != 0
                || emit_u32(compiler, (uint32_t)key_value) != 0) {
                return -1;
            }
            return 0;
        }

        local = find_local_entry(compiler, name);
        if (local == 0) {
            int owner = find_class(compiler, name);
            if (owner >= 0 && compiler->lexer.current.type == TOK_DOT) {
                uint8_t result;
                int assigned;
                if (parse_static_chain(compiler, (uint8_t)owner, 0, 0, &result, &assigned) != 0) return -1;
                if (result == LOCAL_TYPE_VOID) {
                    compiler->error = "void method call cannot be used as a value";
                    return -1;
                }
                return 0;
            }
            if (compiler->current_class != 0xFFU
                && unqualified_static_member(compiler, compiler->current_class, name)) {
                uint8_t result;
                int assigned;
                return parse_static_chain(compiler, compiler->current_class, name, 0, &result, &assigned);
            }
            if (compiler->current_class != 0xFFU
                && (class_field_index(&compiler->classes[compiler->current_class], name) >= 0
                    || class_property_index(compiler, compiler->current_class, name) >= 0)) {
                uint8_t result;
                int assigned;
                Local* self = find_local_entry(compiler, "this");
                if (self == 0) {
                    compiler->error = "instance member requires an object";
                    return -1;
                }
                if (emit_u8(compiler, BCVM_OP_LOAD_LOCAL) != 0
                    || emit_u16(compiler, self->index) != 0
                    || parse_class_chain(compiler, (uint8_t)(LOCAL_TYPE_CLASS_BASE + compiler->current_class),
                        name, 0, 0, &result, &assigned) != 0) return -1;
                return 0;
            }
            compiler->error = "unknown identifier";
            return -1;
        }

        if (compiler->lexer.current.type == TOK_DOT) {
            StructDef* def;
            int field_index;

            if (is_class_type(local->type)) {
                uint8_t result, class_type = local->type;
                int assigned;
                if (token.type == TOK_BASE) {
                    uint8_t base = compiler->classes[compiler->current_class].base;
                    if (base == 0xFFU) {
                        compiler->error = "class has no base class";
                        return -1;
                    }
                    class_type = (uint8_t)(LOCAL_TYPE_CLASS_BASE + base);
                }
                if (emit_u8(compiler, BCVM_OP_LOAD_LOCAL) != 0 || emit_u16(compiler, local->index) != 0
                    || parse_class_chain(compiler, class_type, 0, 0, token.type == TOK_BASE,
                        &result, &assigned) != 0) return -1;
                if (result == LOCAL_TYPE_VOID) {
                    compiler->error = "void method call cannot be used as a value";
                    return -1;
                }
                return 0;
            }
            if (local->type != (uint8_t)LOCAL_TYPE_STRUCT || local->struct_index == 0xFFU) {
                compiler->error = "field access requires a struct variable";
                return -1;
            }

            def = &compiler->structs[local->struct_index];

            next_token(compiler);
            if (!token_is_name(compiler->lexer.current.type)) {
                compiler->error = "expected field name";
                return -1;
            }

            field_index = find_struct_field_index(def, compiler->lexer.current.text);
            if (field_index < 0) {
                compiler->error = "unknown struct field";
                return -1;
            }

            next_token(compiler);

            if (emit_u8(compiler, BCVM_OP_LOAD_LOCAL) != 0 || emit_u16(compiler, local->index) != 0) {
                return -1;
            }

            if (emit_u8(compiler, BCVM_OP_PUSH_I32) != 0 || emit_u32(compiler, (uint32_t)field_index) != 0) {
                return -1;
            }

            return emit_u8(compiler, BCVM_OP_ARR_GET);
        }

        if (compiler->lexer.current.type == TOK_LBRACKET) {
            if (local->type != (uint8_t)LOCAL_TYPE_ARRAY) {
                compiler->error = "indexed access requires an array variable";
                return -1;
            }

            if (emit_u8(compiler, BCVM_OP_LOAD_LOCAL) != 0 || emit_u16(compiler, local->index) != 0) {
                return -1;
            }

            next_token(compiler);
            if (parse_expression(compiler) != 0) {
                return -1;
            }

            if (expect(compiler, TOK_RBRACKET, "expected ']' after array index") != 0) {
                return -1;
            }

            if (emit_u8(compiler, BCVM_OP_ARR_GET) != 0) return -1;
            if (compiler->lexer.current.type == TOK_DOT && is_class_type(local->array_value_type)) {
                uint8_t result;
                int assigned;
                if (parse_class_chain(compiler, local->array_value_type, 0, 0, 0, &result, &assigned) != 0)
                    return -1;
                if (result == LOCAL_TYPE_VOID) {
                    compiler->error = "void method call cannot be used as a value";
                    return -1;
                }
            }
            return 0;
        }

        if (local->type == (uint8_t)LOCAL_TYPE_ARRAY) {
            compiler->error = "array value requires index access";
            return -1;
        }

        if (compiler->lexer.current.type == TOK_PLUSPLUS) {
            next_token(compiler);
            return emit_local_update(compiler, local, 1, 1, 1);
        }

        if (compiler->lexer.current.type == TOK_MINUSMINUS) {
            next_token(compiler);
            return emit_local_update(compiler, local, -1, 1, 1);
        }

        if (emit_u8(compiler, BCVM_OP_LOAD_LOCAL) != 0 || emit_u16(compiler, local->index) != 0) {
            return -1;
        }

        return 0;
    }

    if (token.type == TOK_LPAREN) {
        uint8_t value_type;
        next_token(compiler);
        value_type = guess_expression_type(compiler);
        if (parse_expression(compiler) != 0) {
            return -1;
        }

        if (expect(compiler, TOK_RPAREN, "expected ')' after expression") != 0) return -1;
        if (compiler->lexer.current.type == TOK_DOT && is_class_type(value_type)) {
            uint8_t result;
            int assigned;
            if (parse_class_chain(compiler, value_type, 0, 0, 0, &result, &assigned) != 0) return -1;
            if (result == LOCAL_TYPE_VOID) {
                compiler->error = "void method call cannot be used as a value";
                return -1;
            }
        }
        return 0;
    }

    compiler->error = "invalid expression";
    return -1;
}

static int parse_unary(PrismCompiler* compiler);

static int parse_unary_inner(PrismCompiler* compiler) {
    if (compiler->lexer.current.type == TOK_PLUS) {
        next_token(compiler);
        if (is_class_type(guess_primary_type(compiler)) || guess_primary_type(compiler) == LOCAL_TYPE_NULL) {
            compiler->error = "unary arithmetic requires a number";
            return -1;
        }
        return parse_unary(compiler);
    }

    if (compiler->lexer.current.type == TOK_MINUS) {
        next_token(compiler);
        if (is_class_type(guess_primary_type(compiler)) || guess_primary_type(compiler) == LOCAL_TYPE_NULL) {
            compiler->error = "unary arithmetic requires a number";
            return -1;
        }
        if (parse_unary(compiler) != 0) {
            return -1;
        }

        return emit_u8(compiler, BCVM_OP_NEG);
    }

    if (compiler->lexer.current.type == TOK_BIT_NOT) {
        next_token(compiler);
        if (is_class_type(guess_primary_type(compiler)) || guess_primary_type(compiler) == LOCAL_TYPE_NULL) {
            compiler->error = "bitwise operation requires integers";
            return -1;
        }
        if (parse_unary(compiler) != 0) {
            return -1;
        }
        return emit_u8(compiler, BCVM_OP_BIT_NOT);
    }

    if (compiler->lexer.current.type == TOK_PLUSPLUS) {
        return parse_prefix_update(compiler, 1);
    }

    if (compiler->lexer.current.type == TOK_MINUSMINUS) {
        return parse_prefix_update(compiler, -1);
    }

    return parse_primary(compiler);
}

static int parse_unary(PrismCompiler* compiler) {
    if (enter_syntax(compiler) != 0) return -1;
    return leave_syntax(compiler, parse_unary_inner(compiler));
}

static int parse_term(PrismCompiler* compiler) {
    uint8_t lhs_type = guess_primary_type(compiler);

    if (parse_unary(compiler) != 0) {
        return -1;
    }

    while (compiler->lexer.current.type == TOK_STAR
        || compiler->lexer.current.type == TOK_SLASH
        || compiler->lexer.current.type == TOK_PERCENT) {
        TokenType op = compiler->lexer.current.type;
        uint8_t rhs_type;
        next_token(compiler);

        rhs_type = guess_primary_type(compiler);

        if (parse_unary(compiler) != 0) {
            return -1;
        }

        if (is_class_type(lhs_type) || is_class_type(rhs_type)
            || lhs_type == LOCAL_TYPE_NULL || rhs_type == LOCAL_TYPE_NULL) {
            compiler->error = "arithmetic requires numbers";
            return -1;
        }
        if (lhs_type == (uint8_t)LOCAL_TYPE_FLOAT || rhs_type == (uint8_t)LOCAL_TYPE_FLOAT) {
            if (op == TOK_PERCENT) {
                compiler->error = "float modulo is not supported";
                return -1;
            }

            if (lhs_type != (uint8_t)LOCAL_TYPE_FLOAT || rhs_type != (uint8_t)LOCAL_TYPE_FLOAT) {
                compiler->error = "mixed int/float arithmetic is not supported";
                return -1;
            }

            if (emit_u8(compiler, op == TOK_STAR ? BCVM_OP_FMUL : BCVM_OP_FDIV) != 0) {
                return -1;
            }

            lhs_type = (uint8_t)LOCAL_TYPE_FLOAT;
        } else {
            if (op == TOK_STAR) {
                if (emit_u8(compiler, BCVM_OP_MUL) != 0) {
                    return -1;
                }
            } else if (op == TOK_SLASH) {
                if (emit_u8(compiler, BCVM_OP_DIV) != 0) {
                    return -1;
                }
            } else {
                if (emit_u8(compiler, BCVM_OP_MOD) != 0) {
                    return -1;
                }
            }

            lhs_type = (uint8_t)LOCAL_TYPE_INT;
        }

        if (compiler->error != 0) {
            return -1;
        }
    }

    return compiler->error == 0 ? 0 : -1;
}

static int parse_additive(PrismCompiler* compiler) {
    uint8_t lhs_type = guess_primary_type(compiler);

    if (parse_term(compiler) != 0) {
        return -1;
    }

    while (compiler->lexer.current.type == TOK_PLUS || compiler->lexer.current.type == TOK_MINUS) {
        TokenType op = compiler->lexer.current.type;
        uint8_t rhs_type;
        next_token(compiler);

        rhs_type = guess_primary_type(compiler);

        if (parse_term(compiler) != 0) {
            return -1;
        }

        if (is_class_type(lhs_type) || is_class_type(rhs_type)
            || lhs_type == LOCAL_TYPE_NULL || rhs_type == LOCAL_TYPE_NULL) {
            compiler->error = "arithmetic requires numbers";
            return -1;
        }
        if ((lhs_type == (uint8_t)LOCAL_TYPE_FLOAT || rhs_type == (uint8_t)LOCAL_TYPE_FLOAT)
            && (lhs_type != (uint8_t)LOCAL_TYPE_FLOAT || rhs_type != (uint8_t)LOCAL_TYPE_FLOAT)) {
            compiler->error = "mixed int/float arithmetic is not supported";
            return -1;
        }

        if (emit_u8(compiler, op == TOK_PLUS ? BCVM_OP_ADD : BCVM_OP_SUB) != 0) {
            return -1;
        }

        lhs_type = (lhs_type == (uint8_t)LOCAL_TYPE_FLOAT || rhs_type == (uint8_t)LOCAL_TYPE_FLOAT)
            ? (uint8_t)LOCAL_TYPE_FLOAT
            : (uint8_t)LOCAL_TYPE_INT;
    }

    return compiler->error == 0 ? 0 : -1;
}

static int parse_shift(PrismCompiler* compiler) {
    uint8_t lhs_type = guess_primary_type(compiler);
    if (parse_additive(compiler) != 0) {
        return -1;
    }

    while (compiler->lexer.current.type == TOK_SHIFT_LEFT
        || compiler->lexer.current.type == TOK_SHIFT_RIGHT) {
        TokenType op = compiler->lexer.current.type;
        uint8_t rhs_type;
        next_token(compiler);

        rhs_type = guess_primary_type(compiler);
        if (is_class_type(lhs_type) || is_class_type(rhs_type)
            || lhs_type == LOCAL_TYPE_NULL || rhs_type == LOCAL_TYPE_NULL) {
            compiler->error = "shift requires integers";
            return -1;
        }
        if (parse_additive(compiler) != 0
            || emit_u8(compiler, op == TOK_SHIFT_LEFT
                ? BCVM_OP_SHIFT_LEFT : BCVM_OP_SHIFT_RIGHT) != 0) {
            return -1;
        }
        lhs_type = LOCAL_TYPE_INT;
    }

    return compiler->error == 0 ? 0 : -1;
}

static int parse_relational(PrismCompiler* compiler) {
    uint8_t lhs_type = guess_primary_type(compiler);
    if (parse_shift(compiler) != 0) {
        return -1;
    }

    while (compiler->lexer.current.type == TOK_LT
        || compiler->lexer.current.type == TOK_LTE
        || compiler->lexer.current.type == TOK_GT
        || compiler->lexer.current.type == TOK_GTE) {
        TokenType op = compiler->lexer.current.type;
        uint8_t rhs_type;
        next_token(compiler);

        rhs_type = guess_primary_type(compiler);
        if (is_class_type(lhs_type) || is_class_type(rhs_type)
            || lhs_type == LOCAL_TYPE_NULL || rhs_type == LOCAL_TYPE_NULL) {
            compiler->error = "ordering requires numbers";
            return -1;
        }
        if (parse_shift(compiler) != 0) {
            return -1;
        }
        lhs_type = LOCAL_TYPE_INT;

        if (op == TOK_LT) {
            if (emit_u8(compiler, BCVM_OP_LT) != 0) {
                return -1;
            }
        } else if (op == TOK_LTE) {
            if (emit_u8(compiler, BCVM_OP_LE) != 0) {
                return -1;
            }
        } else if (op == TOK_GT) {
            if (emit_u8(compiler, BCVM_OP_GT) != 0) {
                return -1;
            }
        } else {
            if (emit_u8(compiler, BCVM_OP_GE) != 0) {
                return -1;
            }
        }
    }

    return compiler->error == 0 ? 0 : -1;
}

static int parse_equality(PrismCompiler* compiler) {
    uint8_t lhs_type = guess_primary_type(compiler);
    if (parse_relational(compiler) != 0) {
        return -1;
    }

    while (compiler->lexer.current.type == TOK_EQEQ || compiler->lexer.current.type == TOK_NEQ) {
        TokenType op = compiler->lexer.current.type;
        uint8_t rhs_type;
        next_token(compiler);

        rhs_type = guess_primary_type(compiler);
        if (parse_relational(compiler) != 0) {
            return -1;
        }

        if ((is_class_type(lhs_type) || is_class_type(rhs_type)
                || lhs_type == LOCAL_TYPE_NULL || rhs_type == LOCAL_TYPE_NULL)
            && !types_compatible(compiler, lhs_type, rhs_type)
            && !types_compatible(compiler, rhs_type, lhs_type)) {
            compiler->error = "incompatible reference comparison";
            return -1;
        }
        if (emit_u8(compiler, op == TOK_EQEQ ? BCVM_OP_EQ : BCVM_OP_NE) != 0) {
            return -1;
        }
        lhs_type = LOCAL_TYPE_INT;
    }

    return compiler->error == 0 ? 0 : -1;
}

static int parse_bitwise_and(PrismCompiler* compiler) {
    uint8_t lhs_type = guess_expression_type(compiler);
    if (parse_equality(compiler) != 0) {
        return -1;
    }
    while (compiler->lexer.current.type == TOK_BIT_AND) {
        next_token(compiler);
        uint8_t rhs_type = guess_expression_type(compiler);
        if (is_class_type(lhs_type) || is_class_type(rhs_type)
            || lhs_type == LOCAL_TYPE_NULL || rhs_type == LOCAL_TYPE_NULL) {
            compiler->error = "bitwise operation requires integers";
            return -1;
        }
        if (parse_equality(compiler) != 0 || emit_u8(compiler, BCVM_OP_BIT_AND) != 0) {
            return -1;
        }
        lhs_type = LOCAL_TYPE_INT;
    }
    return compiler->error == 0 ? 0 : -1;
}

static int parse_bitwise_xor(PrismCompiler* compiler) {
    uint8_t lhs_type = guess_expression_type(compiler);
    if (parse_bitwise_and(compiler) != 0) {
        return -1;
    }
    while (compiler->lexer.current.type == TOK_BIT_XOR) {
        next_token(compiler);
        uint8_t rhs_type = guess_expression_type(compiler);
        if (is_class_type(lhs_type) || is_class_type(rhs_type)
            || lhs_type == LOCAL_TYPE_NULL || rhs_type == LOCAL_TYPE_NULL) {
            compiler->error = "bitwise operation requires integers";
            return -1;
        }
        if (parse_bitwise_and(compiler) != 0 || emit_u8(compiler, BCVM_OP_BIT_XOR) != 0) {
            return -1;
        }
        lhs_type = LOCAL_TYPE_INT;
    }
    return compiler->error == 0 ? 0 : -1;
}

static int parse_bitwise_or(PrismCompiler* compiler) {
    uint8_t lhs_type = guess_expression_type(compiler);
    if (parse_bitwise_xor(compiler) != 0) {
        return -1;
    }
    while (compiler->lexer.current.type == TOK_BIT_OR) {
        next_token(compiler);
        uint8_t rhs_type = guess_expression_type(compiler);
        if (is_class_type(lhs_type) || is_class_type(rhs_type)
            || lhs_type == LOCAL_TYPE_NULL || rhs_type == LOCAL_TYPE_NULL) {
            compiler->error = "bitwise operation requires integers";
            return -1;
        }
        if (parse_bitwise_xor(compiler) != 0 || emit_u8(compiler, BCVM_OP_BIT_OR) != 0) {
            return -1;
        }
        lhs_type = LOCAL_TYPE_INT;
    }
    return compiler->error == 0 ? 0 : -1;
}

static int parse_expression(PrismCompiler* compiler) {
    if (enter_syntax(compiler) != 0) return -1;
    return leave_syntax(compiler, parse_bitwise_or(compiler));
}

static int parse_block(PrismCompiler* compiler, int* saw_return) {
    if (expect(compiler, TOK_LBRACE, "expected '{'") != 0) {
        return -1;
    }

    while (compiler->lexer.current.type != TOK_RBRACE && compiler->lexer.current.type != TOK_EOF) {
        if (parse_statement(compiler, saw_return) != 0) {
            return -1;
        }
    }

    return expect(compiler, TOK_RBRACE, "expected '}'");
}

static int parse_if_statement(PrismCompiler* compiler, int* saw_return) {
    uint32_t false_jump;

    next_token(compiler);
    if (expect(compiler, TOK_LPAREN, "expected '(' after if") != 0) {
        return -1;
    }

    if (parse_expression(compiler) != 0) {
        return -1;
    }

    if (expect(compiler, TOK_RPAREN, "expected ')' after if condition") != 0) {
        return -1;
    }

    if (emit_jump_placeholder(compiler, BCVM_OP_JMP_IF_ZERO, &false_jump) != 0) {
        return -1;
    }

    if (parse_statement(compiler, saw_return) != 0) {
        return -1;
    }

    if (compiler->lexer.current.type == TOK_ELSE) {
        uint32_t end_jump;

        if (emit_jump_placeholder(compiler, BCVM_OP_JMP, &end_jump) != 0) {
            return -1;
        }

        patch_u32_at(compiler, false_jump, compiler->code_size);

        next_token(compiler);
        if (parse_statement(compiler, saw_return) != 0) {
            return -1;
        }

        patch_u32_at(compiler, end_jump, compiler->code_size);
        return compiler->error == 0 ? 0 : -1;
    }

    patch_u32_at(compiler, false_jump, compiler->code_size);
    return compiler->error == 0 ? 0 : -1;
}

static int parse_while_statement(PrismCompiler* compiler, int* saw_return) {
    uint32_t cond_offset;
    uint32_t exit_jump;

    next_token(compiler);
    if (expect(compiler, TOK_LPAREN, "expected '(' after while") != 0) {
        return -1;
    }

    cond_offset = compiler->code_size;

    if (parse_expression(compiler) != 0) {
        return -1;
    }

    if (expect(compiler, TOK_RPAREN, "expected ')' after while condition") != 0) {
        return -1;
    }

    if (emit_jump_placeholder(compiler, BCVM_OP_JMP_IF_ZERO, &exit_jump) != 0) {
        return -1;
    }

    if (parse_statement(compiler, saw_return) != 0) {
        return -1;
    }

    if (emit_u8(compiler, BCVM_OP_JMP) != 0 || emit_u32(compiler, cond_offset) != 0) {
        return -1;
    }

    patch_u32_at(compiler, exit_jump, compiler->code_size);
    return compiler->error == 0 ? 0 : -1;
}

static int parse_for_statement(PrismCompiler* compiler, int* saw_return) {
    uint32_t cond_offset;
    uint32_t exit_jump;
    uint32_t body_jump;
    uint32_t inc_offset;
    uint32_t body_offset;

    next_token(compiler);
    if (expect(compiler, TOK_LPAREN, "expected '(' after for") != 0) {
        return -1;
    }

    if (compiler->lexer.current.type != TOK_SEMI) {
        if (parse_for_clause_item(compiler, 1) != 0) {
            return -1;
        }
    }

    if (expect(compiler, TOK_SEMI, "expected ';' after for init") != 0) {
        return -1;
    }

    cond_offset = compiler->code_size;

    if (compiler->lexer.current.type != TOK_SEMI) {
        if (parse_expression(compiler) != 0) {
            return -1;
        }
    } else {
        if (emit_u8(compiler, BCVM_OP_PUSH_I32) != 0 || emit_u32(compiler, 1U) != 0) {
            return -1;
        }
    }

    if (expect(compiler, TOK_SEMI, "expected ';' after for condition") != 0) {
        return -1;
    }

    if (emit_jump_placeholder(compiler, BCVM_OP_JMP_IF_ZERO, &exit_jump) != 0) {
        return -1;
    }

    if (emit_jump_placeholder(compiler, BCVM_OP_JMP, &body_jump) != 0) {
        return -1;
    }

    inc_offset = compiler->code_size;

    if (compiler->lexer.current.type != TOK_RPAREN) {
        if (parse_for_clause_item(compiler, 0) != 0) {
            return -1;
        }
    }

    if (expect(compiler, TOK_RPAREN, "expected ')' after for clauses") != 0) {
        return -1;
    }

    if (emit_u8(compiler, BCVM_OP_JMP) != 0 || emit_u32(compiler, cond_offset) != 0) {
        return -1;
    }

    body_offset = compiler->code_size;
    patch_u32_at(compiler, body_jump, body_offset);

    if (parse_statement(compiler, saw_return) != 0) {
        return -1;
    }

    if (emit_u8(compiler, BCVM_OP_JMP) != 0 || emit_u32(compiler, inc_offset) != 0) {
        return -1;
    }

    patch_u32_at(compiler, exit_jump, compiler->code_size);
    return compiler->error == 0 ? 0 : -1;
}

static int parse_statement_inner(PrismCompiler* compiler, int* saw_return) {
    if (compiler->lexer.current.type == TOK_LBRACE) {
        return parse_block(compiler, saw_return);
    }

    if (compiler->lexer.current.type == TOK_NEW) {
        uint8_t result;
        int assigned;
        if (parse_new_expression(compiler, 1, &result, &assigned) != 0
            || (!assigned && emit_u8(compiler, BCVM_OP_POP) != 0)) return -1;
        return expect(compiler, TOK_SEMI, "expected ';' after class expression");
    }

    if (compiler->lexer.current.type == TOK_INT) {
        return parse_int_declaration(compiler, 1);
    }

    if (compiler->lexer.current.type == TOK_INT8) {
        return parse_int8_declaration(compiler, 1);
    }

    if (compiler->lexer.current.type == TOK_INT16) {
        return parse_int16_declaration(compiler, 1);
    }

    if (compiler->lexer.current.type == TOK_INT32) {
        return parse_int32_declaration(compiler, 1);
    }

    if (compiler->lexer.current.type == TOK_UINT8) {
        return parse_uint8_declaration(compiler, 1);
    }

    if (compiler->lexer.current.type == TOK_UINT16) {
        return parse_uint16_declaration(compiler, 1);
    }

    if (compiler->lexer.current.type == TOK_UINT32) {
        return parse_uint32_declaration(compiler, 1);
    }

    if (compiler->lexer.current.type == TOK_CHAR_TYPE) {
        return parse_char_declaration(compiler, 1);
    }

    if (compiler->lexer.current.type == TOK_FLOAT_TYPE) {
        return parse_float_declaration(compiler, 1);
    }

    if (compiler->lexer.current.type == TOK_STRING_TYPE) {
        return parse_string_declaration(compiler, 1);
    }

    if (compiler->lexer.current.type == TOK_STRUCT) {
        return parse_struct_variable_declaration(compiler, 1);
    }
    if (compiler->lexer.current.type == TOK_CLASS)
        return parse_class_declaration(compiler, 1);
    if (starts_generic_type(compiler)) {
        Lexer saved = compiler->lexer;
        uint8_t type, result;
        int assigned;
        if (parse_type(compiler, &type, 0) != 0) return -1;
        if (compiler->lexer.current.type == TOK_DOT) {
            if (parse_static_chain(compiler, (uint8_t)(type - LOCAL_TYPE_CLASS_BASE),
                    0, 1, &result, &assigned) != 0) return -1;
            if (!assigned && emit_u8(compiler, BCVM_OP_POP) != 0) return -1;
            return expect(compiler, TOK_SEMI, "expected ';' after class member");
        }
        compiler->lexer = saved;
        return parse_class_declaration(compiler, 0);
    }
    if (token_is_name(compiler->lexer.current.type)
        && find_class(compiler, compiler->lexer.current.text) >= 0) {
        Lexer peek = compiler->lexer;
        const char* error = 0;
        if (token_is_name(lexer_next(&peek, &error).type) && error == 0)
            return parse_class_declaration(compiler, 0);
    }

    if (compiler->lexer.current.type == TOK_SYSTEM) {
        uint8_t command_type;

        next_token(compiler);
        if (expect(compiler, TOK_LPAREN, "expected '(' after system") != 0) {
            return -1;
        }

        command_type = guess_expression_type(compiler);
        if (command_type != (uint8_t)LOCAL_TYPE_STRING
            || parse_expression(compiler) != 0) {
            compiler->error = "system command must be a string";
            return -1;
        }

        if (expect(compiler, TOK_RPAREN, "expected ')' after system command") != 0
            || expect(compiler, TOK_SEMI, "expected ';' after system") != 0) {
            return -1;
        }

        return emit_u8(compiler, BCVM_OP_SYSTEM);
    }

    if (compiler->lexer.current.type == TOK_PRINT) {
        uint8_t print_arg_type;

        next_token(compiler);
        if (expect(compiler, TOK_LPAREN, "expected '(' after print") != 0) {
            return -1;
        }

        print_arg_type = guess_expression_type(compiler);

        if (parse_expression(compiler) != 0) {
            return -1;
        }

        if (expect(compiler, TOK_RPAREN, "expected ')' after print argument") != 0) {
            return -1;
        }

        if (expect(compiler, TOK_SEMI, "expected ';' after print") != 0) {
            return -1;
        }

        if (print_arg_type == (uint8_t)LOCAL_TYPE_STRING) {
            if (emit_u8(compiler, BCVM_OP_PRINT_STR_VAL) != 0) {
                return -1;
            }
        } else if (print_arg_type == (uint8_t)LOCAL_TYPE_FLOAT) {
            if (emit_u8(compiler, BCVM_OP_PRINT_FLOAT) != 0) {
                return -1;
            }
        } else {
            if (emit_u8(compiler, BCVM_OP_PRINT_INT) != 0) {
                return -1;
            }
        }

        return emit_u8(compiler, BCVM_OP_PRINT_NL);
    }

    if (compiler->lexer.current.type == TOK_PRINT_INT) {
        next_token(compiler);
        if (expect(compiler, TOK_LPAREN, "expected '(' after print_int") != 0) {
            return -1;
        }

        if (parse_expression(compiler) != 0) {
            return -1;
        }

        if (expect(compiler, TOK_RPAREN, "expected ')' after print_int argument") != 0) {
            return -1;
        }

        if (expect(compiler, TOK_SEMI, "expected ';' after print_int") != 0) {
            return -1;
        }

        if (emit_u8(compiler, BCVM_OP_PRINT_INT) != 0) {
            return -1;
        }

        return emit_u8(compiler, BCVM_OP_PRINT_NL);
    }

    if (compiler->lexer.current.type == TOK_PRINT_CHAR) {
        uint8_t char_arg_type;

        next_token(compiler);
        if (expect(compiler, TOK_LPAREN, "expected '(' after print_char") != 0) {
            return -1;
        }

        char_arg_type = guess_expression_type(compiler);
        if (parse_expression(compiler) != 0) {
            return -1;
        }

        if (char_arg_type != (uint8_t)LOCAL_TYPE_INT) {
            compiler->error = "print_char argument must be int";
            return -1;
        }

        if (expect(compiler, TOK_RPAREN, "expected ')' after print_char argument") != 0) {
            return -1;
        }

        if (expect(compiler, TOK_SEMI, "expected ';' after print_char") != 0) {
            return -1;
        }

        return emit_u8(compiler, BCVM_OP_PRINT_CHAR);
    }

    if (compiler->lexer.current.type == TOK_PRINT_COLOR) {
        uint8_t message_type;

        next_token(compiler);
        if (expect(compiler, TOK_LPAREN, "expected '(' after print_color") != 0) {
            return -1;
        }

        if (parse_expression(compiler) != 0) {
            return -1;
        }

        if (expect(compiler, TOK_COMMA, "expected ',' after color expression") != 0) {
            return -1;
        }

        message_type = guess_expression_type(compiler);

        if (parse_expression(compiler) != 0) {
            return -1;
        }

        if (message_type != (uint8_t)LOCAL_TYPE_STRING) {
            compiler->error = "print_color message must be string";
            return -1;
        }

        if (expect(compiler, TOK_RPAREN, "expected ')' after print_color arguments") != 0) {
            return -1;
        }

        if (expect(compiler, TOK_SEMI, "expected ';' after print_color") != 0) {
            return -1;
        }

        if (emit_u8(compiler, BCVM_OP_PRINT_COLOR_STR_VAL) != 0) {
            return -1;
        }

        return emit_u8(compiler, BCVM_OP_PRINT_NL);
    }

    if (compiler->lexer.current.type == TOK_READ_TEXT) {
        if (parse_expression(compiler) != 0) {
            return -1;
        }

        if (expect(compiler, TOK_SEMI, "expected ';' after read_text") != 0) {
            return -1;
        }

        return emit_u8(compiler, BCVM_OP_POP);
    }

    if (compiler->lexer.current.type == TOK_FILE_WRITE) {
        uint8_t path_type;
        uint8_t text_type;

        next_token(compiler);
        if (expect(compiler, TOK_LPAREN, "expected '(' after file_write") != 0) {
            return -1;
        }

        path_type = guess_expression_type(compiler);
        if (parse_expression(compiler) != 0) {
            return -1;
        }

        if (path_type != (uint8_t)LOCAL_TYPE_STRING) {
            compiler->error = "file_write path must be string";
            return -1;
        }

        if (expect(compiler, TOK_COMMA, "expected ',' after file_write path") != 0) {
            return -1;
        }

        text_type = guess_expression_type(compiler);
        if (parse_expression(compiler) != 0) {
            return -1;
        }

        if (text_type != (uint8_t)LOCAL_TYPE_STRING) {
            compiler->error = "file_write text must be string";
            return -1;
        }

        if (expect(compiler, TOK_RPAREN, "expected ')' after file_write arguments") != 0) {
            return -1;
        }

        if (expect(compiler, TOK_SEMI, "expected ';' after file_write") != 0) {
            return -1;
        }

        if (emit_u8(compiler, BCVM_OP_FILE_WRITE) != 0) {
            return -1;
        }

        return emit_u8(compiler, BCVM_OP_POP);
    }

    if (compiler->lexer.current.type == TOK_FILE_APPEND) {
        uint8_t path_type;
        uint8_t text_type;

        next_token(compiler);
        if (expect(compiler, TOK_LPAREN, "expected '(' after file_append") != 0) {
            return -1;
        }

        path_type = guess_expression_type(compiler);
        if (parse_expression(compiler) != 0) {
            return -1;
        }

        if (path_type != (uint8_t)LOCAL_TYPE_STRING) {
            compiler->error = "file_append path must be string";
            return -1;
        }

        if (expect(compiler, TOK_COMMA, "expected ',' after file_append path") != 0) {
            return -1;
        }

        text_type = guess_expression_type(compiler);
        if (parse_expression(compiler) != 0) {
            return -1;
        }

        if (text_type != (uint8_t)LOCAL_TYPE_STRING) {
            compiler->error = "file_append text must be string";
            return -1;
        }

        if (expect(compiler, TOK_RPAREN, "expected ')' after file_append arguments") != 0) {
            return -1;
        }

        if (expect(compiler, TOK_SEMI, "expected ';' after file_append") != 0) {
            return -1;
        }

        if (emit_u8(compiler, BCVM_OP_FILE_APPEND) != 0) {
            return -1;
        }

        return emit_u8(compiler, BCVM_OP_POP);
    }

    if (compiler->lexer.current.type == TOK_SET_FULLSCREEN) {
        next_token(compiler);
        if (expect(compiler, TOK_LPAREN, "expected '(' after set_fullscreen") != 0) {
            return -1;
        }

        if (parse_expression(compiler) != 0) {
            return -1;
        }

        if (expect(compiler, TOK_RPAREN, "expected ')' after set_fullscreen") != 0) {
            return -1;
        }

        if (expect(compiler, TOK_SEMI, "expected ';' after set_fullscreen") != 0) {
            return -1;
        }

        return emit_u8(compiler, BCVM_OP_SET_FULLSCREEN);
    }

    if (compiler->lexer.current.type == TOK_DRAW_PIXEL) {
        next_token(compiler);
        if (expect(compiler, TOK_LPAREN, "expected '(' after draw_pixel") != 0) {
            return -1;
        }

        if (parse_expression(compiler) != 0) {
            return -1;
        }

        if (expect(compiler, TOK_COMMA, "expected ',' after draw_pixel x") != 0) {
            return -1;
        }

        if (parse_expression(compiler) != 0) {
            return -1;
        }

        if (expect(compiler, TOK_COMMA, "expected ',' after draw_pixel y") != 0) {
            return -1;
        }

        if (parse_expression(compiler) != 0) {
            return -1;
        }

        if (expect(compiler, TOK_RPAREN, "expected ')' after draw_pixel arguments") != 0) {
            return -1;
        }

        if (expect(compiler, TOK_SEMI, "expected ';' after draw_pixel") != 0) {
            return -1;
        }

        return emit_u8(compiler, BCVM_OP_DRAW_PIXEL);
    }

    if (compiler->lexer.current.type == TOK_APP_EXIT) {
        next_token(compiler);
        if (expect(compiler, TOK_LPAREN, "expected '(' after app_exit") != 0) {
            return -1;
        }

        if (expect(compiler, TOK_RPAREN, "expected ')' after app_exit") != 0) {
            return -1;
        }

        if (expect(compiler, TOK_SEMI, "expected ';' after app_exit") != 0) {
            return -1;
        }

        return emit_u8(compiler, BCVM_OP_APP_EXIT);
    }

    if (compiler->lexer.current.type == TOK_PRINT_INPUT) {
        next_token(compiler);

        if (expect(compiler, TOK_LPAREN, "expected '(' after print_input") != 0) {
            return -1;
        }

        if (expect(compiler, TOK_RPAREN, "expected ')' after print_input") != 0) {
            return -1;
        }

        if (expect(compiler, TOK_SEMI, "expected ';' after print_input") != 0) {
            return -1;
        }

        if (emit_u8(compiler, BCVM_OP_PRINT_INPUT) != 0) {
            return -1;
        }

        return emit_u8(compiler, BCVM_OP_PRINT_NL);
    }

    if (compiler->lexer.current.type == TOK_IF) {
        return parse_if_statement(compiler, saw_return);
    }

    if (compiler->lexer.current.type == TOK_WHILE) {
        return parse_while_statement(compiler, saw_return);
    }

    if (compiler->lexer.current.type == TOK_FOR) {
        return parse_for_statement(compiler, saw_return);
    }

    if (compiler->lexer.current.type == TOK_RETURN) {
        uint8_t return_expr_type;

        next_token(compiler);

        if (compiler->current_function_return_type == (uint8_t)LOCAL_TYPE_VOID) {
            if (compiler->lexer.current.type != TOK_SEMI) {
                compiler->error = "void function cannot return a value";
                return -1;
            }

            if (expect(compiler, TOK_SEMI, "expected ';' after return") != 0) {
                return -1;
            }

            if (emit_u8(compiler, BCVM_OP_PUSH_I32) != 0 || emit_u32(compiler, 0U) != 0) {
                return -1;
            }

            if (emit_u8(compiler, BCVM_OP_RET) != 0) {
                return -1;
            }

            *saw_return = 1;
            return 0;
        }

        if (compiler->lexer.current.type == TOK_SEMI) {
            compiler->error = "non-void function must return a value";
            return -1;
        }

        return_expr_type = guess_expression_type(compiler);
        if (parse_expression(compiler) != 0) {
            return -1;
        }

        if (!types_compatible(compiler, compiler->current_function_return_type, return_expr_type)) {
            compiler->error = "return type mismatch";
            return -1;
        }

        if (compiler->current_function_return_type == (uint8_t)LOCAL_TYPE_FLOAT
            && return_expr_type == (uint8_t)LOCAL_TYPE_INT) {
            if (emit_u8(compiler, BCVM_OP_PUSH_I32) != 0
                || emit_u32(compiler, PRISMCC_FLOAT_SCALE) != 0
                || emit_u8(compiler, BCVM_OP_MUL) != 0) {
                return -1;
            }
        }

        if (expect(compiler, TOK_SEMI, "expected ';' after return") != 0) {
            return -1;
        }

        if (emit_u8(compiler, BCVM_OP_RET) != 0) {
            return -1;
        }

        *saw_return = 1;
        return 0;
    }

    if (compiler->lexer.current.type == TOK_PLUSPLUS || compiler->lexer.current.type == TOK_MINUSMINUS) {
        if (parse_expression(compiler) != 0) {
            return -1;
        }

        if (expect(compiler, TOK_SEMI, "expected ';' after increment/decrement") != 0) {
            return -1;
        }

        return emit_u8(compiler, BCVM_OP_POP);
    }

    if (token_is_name(compiler->lexer.current.type) || compiler->lexer.current.type == TOK_THIS
        || compiler->lexer.current.type == TOK_BASE) {
        char name[PRISMCC_MAX_TOKEN_TEXT];
        Local* local;
        TokenType name_token = compiler->lexer.current.type;

        copy_string(name, name_token == TOK_THIS || name_token == TOK_BASE ? "this"
            : compiler->lexer.current.text, sizeof(name));
        next_token(compiler);

        local = find_local_entry(compiler, name);

        if (local == 0 && compiler->lexer.current.type == TOK_DOT) {
            int owner = find_class(compiler, name);
            if (owner >= 0) {
                uint8_t result;
                int assigned;
                if (parse_static_chain(compiler, (uint8_t)owner, 0, 1, &result, &assigned) != 0)
                    return -1;
                if (!assigned && emit_u8(compiler, BCVM_OP_POP) != 0) return -1;
                return expect(compiler, TOK_SEMI, "expected ';' after class member");
            }
        }
        if (local == 0 && compiler->current_class != 0xFFU
            && unqualified_static_member(compiler, compiler->current_class, name)) {
            uint8_t result;
            int assigned;
            if (parse_static_chain(compiler, compiler->current_class, name, 1, &result, &assigned) != 0)
                return -1;
            if (!assigned && emit_u8(compiler, BCVM_OP_POP) != 0) return -1;
            return expect(compiler, TOK_SEMI, "expected ';' after class member");
        }
        if (local == 0 && compiler->current_class != 0xFFU
            && (class_field_index(&compiler->classes[compiler->current_class], name) >= 0
                || class_property_index(compiler, compiler->current_class, name) >= 0
                || has_class_method(compiler, compiler->current_class, name))) {
            Local* self = find_local_entry(compiler, "this");
            uint8_t result;
            int assigned;
            if (self == 0) {
                compiler->error = "instance member requires an object";
                return -1;
            }
            if (emit_u8(compiler, BCVM_OP_LOAD_LOCAL) != 0
                || emit_u16(compiler, self->index) != 0
                || parse_class_chain(compiler, (uint8_t)(LOCAL_TYPE_CLASS_BASE + compiler->current_class),
                    name, 1, 0, &result, &assigned) != 0) return -1;
            if (!assigned && emit_u8(compiler, BCVM_OP_POP) != 0) return -1;
            return expect(compiler, TOK_SEMI, "expected ';' after class member");
        }

        if (compiler->lexer.current.type == TOK_ASSIGN) {
            if (name_token == TOK_THIS || name_token == TOK_BASE) {
                compiler->error = "cannot assign to this or base";
                return -1;
            }
            if (parse_assignment_after_name(compiler, name) != 0) {
                return -1;
            }

            return expect(compiler, TOK_SEMI, "expected ';' after assignment");
        }

        if (compiler->lexer.current.type == TOK_DOT) {
            if (local != 0 && is_class_type(local->type)) {
                uint8_t type = local->type, result;
                int assigned;
                if (name_token == TOK_BASE) {
                    uint8_t base = compiler->classes[compiler->current_class].base;
                    if (base == 0xFFU) {
                        compiler->error = "class has no base class";
                        return -1;
                    }
                    type = (uint8_t)(LOCAL_TYPE_CLASS_BASE + base);
                }
                if (emit_u8(compiler, BCVM_OP_LOAD_LOCAL) != 0 || emit_u16(compiler, local->index) != 0
                    || parse_class_chain(compiler, type, 0, 1, name_token == TOK_BASE,
                        &result, &assigned) != 0) return -1;
                if (!assigned && emit_u8(compiler, BCVM_OP_POP) != 0) return -1;
                return expect(compiler, TOK_SEMI, "expected ';' after class member");
            }
            if (parse_struct_store_after_name(compiler, name) != 0) {
                return -1;
            }

            return expect(compiler, TOK_SEMI, "expected ';' after field assignment");
        }

        if (compiler->lexer.current.type == TOK_LBRACKET) {
            if (parse_array_store_after_name(compiler, name) != 0) {
                return -1;
            }

            return expect(compiler, TOK_SEMI, "expected ';' after array assignment");
        }

        if (compiler->lexer.current.type == TOK_LPAREN) {
            uint8_t result;
            int assigned = 0;
            int api = compiler->application_mode ? application_call(name) : -1;
            if (parse_call_after_name(compiler, name, 0, &result) != 0) return -1;
            if (api < 0) compiler->call_patches[compiler->call_patch_count - 1U].expects_value = 0U;
            if (compiler->lexer.current.type == TOK_DOT
                && parse_class_chain(compiler, result, 0, 1, 0, &result, &assigned) != 0) {
                return -1;
            }
            if (!assigned && emit_u8(compiler, BCVM_OP_POP) != 0) return -1;
            return expect(compiler, TOK_SEMI, "expected ';' after function call");
        }

        if (compiler->lexer.current.type == TOK_PLUSPLUS) {
            next_token(compiler);

            if (emit_local_update(compiler, local, 1, 0, 0) != 0) {
                return -1;
            }

            return expect(compiler, TOK_SEMI, "expected ';' after increment");
        }

        if (compiler->lexer.current.type == TOK_MINUSMINUS) {
            next_token(compiler);

            if (emit_local_update(compiler, local, -1, 0, 0) != 0) {
                return -1;
            }

            return expect(compiler, TOK_SEMI, "expected ';' after decrement");
        }

        compiler->error = "unsupported statement";
        return -1;
    }

    compiler->error = "unsupported statement";
    return -1;
}

static int parse_statement(PrismCompiler* compiler, int* saw_return) {
    if (enter_syntax(compiler) != 0) return -1;
    return leave_syntax(compiler, parse_statement_inner(compiler, saw_return));
}

static int parse_function(PrismCompiler* compiler) {
    char function_name[PRISMCC_MAX_TOKEN_TEXT];
    uint8_t param_types[PRISMCC_MAX_PARAMS] = {0};
    uint8_t param_count = 0;
    int saw_return = 0;
    TokenType return_type = compiler->lexer.current.type;
    uint8_t return_local_type = LOCAL_TYPE_INT;

    if (parse_type(compiler, &return_local_type, 1) != 0) return -1;

    if (!token_is_name(compiler->lexer.current.type)) {
        compiler->error = "expected function name";
        return -1;
    }

    copy_string(function_name, compiler->lexer.current.text, sizeof(function_name));
    if (compiler->application_mode && application_call(function_name) >= 0) {
        compiler->error = "cannot redefine an Application API function";
        compiler->error_has_location = 1U;
        return -1;
    }
    next_token(compiler);

    if (expect(compiler, TOK_LPAREN, "expected '(' after function name") != 0) {
        return -1;
    }

    compiler->local_count = 0;
    compiler->current_function_return_type = (uint8_t)return_local_type;

    if (compiler->lexer.current.type != TOK_RPAREN) {
        while (1) {
            char param_name[PRISMCC_MAX_TOKEN_TEXT];
            uint16_t ignored_index;
            uint8_t param_type;

            if (parse_type(compiler, &param_type, 0) != 0) return -1;

            if (!token_is_name(compiler->lexer.current.type)) {
                compiler->error = "expected parameter name";
                return -1;
            }

            copy_string(param_name, compiler->lexer.current.text, sizeof(param_name));
            next_token(compiler);

            if (param_count == PRISMCC_MAX_PARAMS) {
                compiler->error = "too many function parameters";
                return -1;
            }
            if (add_local(compiler, param_name, (LocalType)param_type, &ignored_index) != 0) {
                return -1;
            }

            param_types[param_count] = (uint8_t)param_type;
            param_count++;
            if (compiler->lexer.current.type != TOK_COMMA) {
                break;
            }

            next_token(compiler);
        }
    }

    if (compiler->application_mode && string_equals(function_name, "main")
        && (return_type != TOK_INT || param_count != 0U || compiler->main_entry != UINT32_MAX)) {
        compiler->error = "Application entry point must be int main()";
        compiler->error_has_location = 1U;
        return -1;
    }
    if (expect(compiler, TOK_RPAREN, "expected ')' after parameter list") != 0) {
        return -1;
    }

    int function_index = find_function_overload(compiler, function_name, param_count, param_types);
    if (function_index < 0 || compiler->functions[function_index].entry_offset != UINT32_MAX) {
        compiler->error = "duplicate or unknown function signature";
        return -1;
    }
    compiler->functions[function_index].entry_offset = compiler->code_size;

    if (string_equals(function_name, "main")) {
        compiler->main_entry = compiler->code_size;
    }

    if (parse_block(compiler, &saw_return) != 0) {
        return -1;
    }

    if (return_local_type == LOCAL_TYPE_VOID || !saw_return) {
        if (emit_u8(compiler, BCVM_OP_PUSH_I32) != 0 || emit_u32(compiler, 0U) != 0 || emit_u8(compiler, BCVM_OP_RET) != 0) {
            return -1;
        }
    }

    return 0;
}

static int resolve_call_patches(PrismCompiler* compiler) {
    for (uint32_t i = 0; i < compiler->call_patch_count; i++) {
        int function_index = resolve_function_overload(compiler,
            compiler->call_patches[i].callee,
            compiler->call_patches[i].arg_count,
            compiler->call_patches[i].arg_types);
        uint32_t function_uindex;

        if (function_index < 0) {
            if (compiler->error == 0) compiler->error = "call to unknown overload";
            return -1;
        }

        function_uindex = (uint32_t)function_index;

        if (compiler->call_patches[i].expects_value != 0U
            && compiler->functions[function_uindex].return_type == (uint8_t)LOCAL_TYPE_VOID) {
            compiler->error = "void function call cannot be used as a value";
            return -1;
        }

        patch_u32_at(compiler,
            compiler->call_patches[i].code_immediate_offset,
            compiler->functions[function_uindex].entry_offset);

        if (compiler->error != 0) {
            return -1;
        }
    }

    return 0;
}

static int collect_classes(PrismCompiler* compiler) {
    Lexer start = compiler->lexer;
    uint32_t depth = 0U;
    int abstract_class = 0;
    while (compiler->lexer.current.type != TOK_EOF && compiler->error == 0) {
        TokenType type = compiler->lexer.current.type;
        if (depth == 0U && type == TOK_ABSTRACT) {
            abstract_class = 1;
            next_token(compiler);
            continue;
        }
        if (depth == 0U && (type == TOK_CLASS || type == TOK_INTERFACE)) {
            Lexer declaration = compiler->lexer;
            next_token(compiler);
            if (!token_is_name(compiler->lexer.current.type)) {
                compiler->error = "expected class or interface name";
                return -1;
            }
            char name[32];
            copy_string(name, compiler->lexer.current.text, sizeof(name));
            next_token(compiler);
            if (find_class(compiler, name) >= 0 || find_generic_type(compiler, name) >= 0) {
                compiler->error = "duplicate class or interface";
                return -1;
            }
            if (compiler->lexer.current.type == TOK_LT) {
                if (compiler->generic_count >= PRISMCC_MAX_GENERIC_TYPES) {
                    compiler->error = "too many generic types";
                    return -1;
                }
                GenericType* generic = &compiler->generic_types[compiler->generic_count++];
                copy_string(generic->name, name, sizeof(generic->name));
                generic->declaration = declaration;
                generic->abstract = abstract_class != 0;
                generic->is_interface = type == TOK_INTERFACE;
                generic->parameter_count = 0U;
                next_token(compiler);
                for (;;) {
                    uint32_t p = generic->parameter_count;
                    if (p >= PRISMCC_MAX_GENERIC_PARAMS || compiler->lexer.current.type != TOK_IDENTIFIER
                        || string_equals(compiler->lexer.current.text, name)) {
                        compiler->error = "invalid generic type parameters";
                        return -1;
                    }
                    for (uint32_t i = 0U; i < p; i++)
                        if (string_equals(generic->parameters[i], compiler->lexer.current.text)) {
                            compiler->error = "duplicate generic type parameter";
                            return -1;
                        }
                    copy_string(generic->parameters[p], compiler->lexer.current.text,
                        sizeof(generic->parameters[p]));
                    generic->parameter_count++;
                    next_token(compiler);
                    if (compiler->lexer.current.type != TOK_COMMA) break;
                    next_token(compiler);
                }
                if (expect(compiler, TOK_GT, "expected '>' after generic parameters") != 0) return -1;
            } else {
                if (compiler->class_count >= PRISMCC_MAX_CLASSES) {
                    compiler->error = "too many classes";
                    return -1;
                }
                ClassDef* def = &compiler->classes[compiler->class_count++];
                copy_string(def->name, name, sizeof(def->name));
                def->base = 0xFFU;
                def->defined = 0U;
                def->defining = 0U;
                def->is_interface = type == TOK_INTERFACE;
                def->generic = 0U;
                def->interfaces = 0U;
            }
            abstract_class = 0;
            while (compiler->lexer.current.type != TOK_LBRACE
                && compiler->lexer.current.type != TOK_EOF) next_token(compiler);
            if (compiler->lexer.current.type != TOK_LBRACE) {
                compiler->error = "expected class or interface body";
                return -1;
            }
            depth = 1U;
            next_token(compiler);
            continue;
        } else if (type == TOK_LBRACE) depth++;
        else if (type == TOK_RBRACE && depth != 0U) depth--;
        if (depth == 0U) abstract_class = 0;
        next_token(compiler);
    }
    if (compiler->error != 0) return -1;
    compiler->lexer = start;
    depth = 0U;
    while (compiler->lexer.current.type != TOK_EOF && compiler->error == 0) {
        TokenType type = compiler->lexer.current.type;
        if (depth == 0U && (type == TOK_CLASS || type == TOK_ABSTRACT || type == TOK_INTERFACE)) {
            int abstract_definition = type == TOK_ABSTRACT;
            if (abstract_definition) next_token(compiler);
            type = compiler->lexer.current.type;
            Lexer peek = compiler->lexer;
            const char* error = 0;
            Token name = lexer_next(&peek, &error);
            if (error == 0 && find_generic_type(compiler, name.text) >= 0) {
                while (compiler->lexer.current.type != TOK_LBRACE
                    && compiler->lexer.current.type != TOK_EOF) next_token(compiler);
                if (compiler->lexer.current.type != TOK_LBRACE
                    || skip_balanced(compiler, TOK_LBRACE, TOK_RBRACE) != 0) return -1;
                if (compiler->lexer.current.type == TOK_SEMI) next_token(compiler);
            } else if (type == TOK_INTERFACE) {
                if (parse_interface_definition(compiler, -1) != 0) return -1;
            } else if (parse_class_definition(compiler, abstract_definition, -1) != 0) return -1;
            continue;
        }
        if (type == TOK_LBRACE) depth++;
        else if (type == TOK_RBRACE && depth != 0U) depth--;
        next_token(compiler);
    }
    if (compiler->error != 0) return -1;
    compiler->lexer = start;
    return 0;
}

static int validate_classes(PrismCompiler* compiler) {
    for (uint32_t i = 0U; i < compiler->class_count; i++) {
        if (!compiler->classes[i].abstract && class_is_abstract(compiler, (uint8_t)i)) {
            compiler->error = "non-abstract class must implement inherited abstract methods";
            return -1;
        }
        if (!compiler->classes[i].abstract) {
            for (uint32_t m = 0U; m < compiler->method_count; m++) {
                const ClassMethod* method = &compiler->methods[m];
                if ((compiler->classes[i].interfaces & (1U << method->owner))
                    && interface_implementation(compiler, (uint8_t)i, method) < 0) {
                    compiler->error = "class must implement all interface methods publicly";
                    return -1;
                }
            }
        }
    }
    return 0;
}

static int collect_functions(PrismCompiler* compiler) {
    Lexer start = compiler->lexer;
    uint32_t depth = 0U;
    while (compiler->lexer.current.type != TOK_EOF && compiler->error == 0) {
        TokenType token = compiler->lexer.current.type;
        if (depth == 0U && (token == TOK_CLASS || token == TOK_INTERFACE || token == TOK_ABSTRACT)) {
            while (compiler->lexer.current.type != TOK_LBRACE
                && compiler->lexer.current.type != TOK_EOF) next_token(compiler);
            if (compiler->lexer.current.type != TOK_LBRACE
                || skip_balanced(compiler, TOK_LBRACE, TOK_RBRACE) != 0) return -1;
            if (compiler->lexer.current.type == TOK_SEMI) next_token(compiler);
            continue;
        }
        if (depth == 0U && (token_is_decl_type(token)
            || (token_is_name(token) && (find_class(compiler, compiler->lexer.current.text) >= 0
                || starts_generic_type(compiler))))) {
            Lexer saved = compiler->lexer;
            uint8_t return_type;
            if (parse_type(compiler, &return_type, 1) != 0) return -1;
            if (token_is_name(compiler->lexer.current.type)) {
                char name[32];
                copy_string(name, compiler->lexer.current.text, sizeof(name));
                next_token(compiler);
                if (compiler->lexer.current.type == TOK_LPAREN) {
                    uint8_t types[PRISMCC_MAX_PARAMS], count = 0U;
                    next_token(compiler);
                    while (compiler->lexer.current.type != TOK_RPAREN) {
                        if (count == PRISMCC_MAX_PARAMS || parse_type(compiler, &types[count], 0) != 0
                            || !token_is_name(compiler->lexer.current.type)) {
                            if (compiler->error == 0) compiler->error = "invalid function parameter";
                            return -1;
                        }
                        count++;
                        next_token(compiler);
                        if (compiler->lexer.current.type != TOK_COMMA) break;
                        next_token(compiler);
                    }
                    if (expect(compiler, TOK_RPAREN, "expected ')' after function parameters") != 0
                        || add_function(compiler, name, UINT32_MAX, count, (LocalType)return_type, types) != 0)
                        return -1;
                    continue;
                }
            }
            compiler->lexer = saved;
        }
        if (token == TOK_LBRACE) depth++;
        else if (token == TOK_RBRACE && depth != 0U) depth--;
        next_token(compiler);
    }
    compiler->lexer = start;
    return compiler->error == 0 ? 0 : -1;
}

static int compile_class_methods(PrismCompiler* compiler) {
    Lexer saved = compiler->lexer;
    for (uint32_t i = 0U; i < compiler->method_count; i++) {
        ClassMethod* method = &compiler->methods[i];
        uint16_t index;
        int saw_return = 0;
        if (method->flags & METHOD_ABSTRACT) continue;
        compiler->current_class = method->owner;
        compiler->local_count = 0U;
        compiler->current_function_return_type = method->return_type;
        method->entry_offset = compiler->code_size;
        if (!(method->flags & METHOD_STATIC)
            && add_local(compiler, "this", (LocalType)(LOCAL_TYPE_CLASS_BASE + method->owner), &index) != 0)
            return -1;
        for (uint32_t p = 0U; p < method->param_count; p++)
            if (add_local(compiler, method->param_names[p], (LocalType)method->param_types[p], &index) != 0)
                return -1;
        if (!(method->flags & METHOD_STATIC)
            && (emit_u8(compiler, BCVM_OP_LOAD_LOCAL) != 0 || emit_u16(compiler, 0U) != 0
                || emit_u8(compiler, BCVM_OP_OBJ_CLASS) != 0 || emit_u8(compiler, BCVM_OP_POP) != 0))
            return -1;
        if (method->flags & (METHOD_AUTO_GET | METHOD_AUTO_SET)) {
            if (method->flags & METHOD_STATIC) {
                if (method->flags & METHOD_AUTO_SET) {
                    if (emit_u8(compiler, BCVM_OP_LOAD_LOCAL) != 0 || emit_u16(compiler, 0U) != 0
                        || emit_u8(compiler, BCVM_OP_STATIC_SET) != 0
                        || emit_u16(compiler, method->auto_field) != 0
                        || emit_u8(compiler, BCVM_OP_PUSH_I32) != 0 || emit_u32(compiler, 0U) != 0)
                        return -1;
                } else if (emit_u8(compiler, BCVM_OP_STATIC_GET) != 0
                    || emit_u16(compiler, method->auto_field) != 0) return -1;
                if (emit_u8(compiler, BCVM_OP_RET) != 0) return -1;
                continue;
            }
            if (emit_u8(compiler, BCVM_OP_LOAD_LOCAL) != 0 || emit_u16(compiler, 0U) != 0)
                return -1;
            if (method->flags & METHOD_AUTO_SET) {
                if (emit_u8(compiler, BCVM_OP_LOAD_LOCAL) != 0 || emit_u16(compiler, 1U) != 0
                    || emit_u8(compiler, BCVM_OP_OBJ_SET) != 0 || emit_u8(compiler, method->auto_field) != 0
                    || emit_u8(compiler, BCVM_OP_PUSH_I32) != 0 || emit_u32(compiler, 0U) != 0)
                    return -1;
            } else if (emit_u8(compiler, BCVM_OP_OBJ_GET) != 0
                || emit_u8(compiler, method->auto_field) != 0) return -1;
            if (emit_u8(compiler, BCVM_OP_RET) != 0) return -1;
            continue;
        }
        if (method->flags & METHOD_CONSTRUCTOR) {
            uint8_t base = compiler->classes[method->owner].base;
            if (base == 0xFFU && method->has_base_arguments) {
                compiler->error = "class has no base constructor";
                return -1;
            }
            if (base != 0xFFU) {
                uint8_t count = 0U, types[PRISMCC_MAX_METHOD_PARAMS];
                int constructor;
                if (emit_u8(compiler, BCVM_OP_LOAD_LOCAL) != 0 || emit_u16(compiler, 0U) != 0) return -1;
                if (method->has_base_arguments) {
                    compiler->lexer = method->base_arguments;
                    if (parse_class_arguments(compiler, &count, types) != 0) return -1;
                }
                constructor = resolve_method(compiler, base, compiler->classes[base].name, count, types, 1);
                if (constructor < 0 || emit_class_call(compiler, (uint8_t)constructor, 0) != 0
                    || emit_u8(compiler, BCVM_OP_POP) != 0) return -1;
            }
        }
        if (method->body.current.type != TOK_EOF) {
            compiler->lexer = method->body;
            if (parse_block(compiler, &saw_return) != 0) return -1;
        }
        if (method->return_type == LOCAL_TYPE_VOID) {
            if (emit_u8(compiler, BCVM_OP_PUSH_I32) != 0 || emit_u32(compiler, 0U) != 0
                || emit_u8(compiler, BCVM_OP_RET) != 0) return -1;
        } else {
            if (!saw_return) {
                compiler->error = "non-void method must return a value";
                return -1;
            }
            if (emit_u8(compiler, BCVM_OP_TRAP) != 0) return -1;
        }
    }
    compiler->current_class = 0xFFU;
    compiler->lexer = saved;
    return 0;
}

static int emit_class_dispatchers(PrismCompiler* compiler) {
    for (uint32_t i = 0U; i < compiler->method_count; i++) {
        ClassMethod* root = &compiler->methods[i];
        int needed = 0;
        if (root->root != i) continue;
        for (uint32_t p = 0U; p < compiler->method_patch_count; p++) {
            MethodPatch* patch = &compiler->method_patches[p];
            if (patch->virtual_call && compiler->methods[patch->method].root == i) needed = 1;
        }
        if (!needed) continue;
        root->dispatch_offset = compiler->code_size;
        for (uint32_t c = 0U; c < compiler->class_count; c++) {
            uint32_t next;
            int effective;
            if (!class_assignable_to(compiler, (uint8_t)c, root->owner)
                || class_is_abstract(compiler, (uint8_t)c)) continue;
            effective = compiler->classes[root->owner].is_interface
                ? interface_implementation(compiler, (uint8_t)c, root)
                : effective_method(compiler, (uint8_t)c, (uint8_t)i);
            if (effective < 0 || (compiler->methods[effective].flags & METHOD_ABSTRACT)) {
                compiler->error = "missing virtual method implementation";
                return -1;
            }
            if (emit_u8(compiler, BCVM_OP_LOAD_LOCAL) != 0 || emit_u16(compiler, 0U) != 0
                || emit_u8(compiler, BCVM_OP_OBJ_CLASS) != 0
                || emit_u8(compiler, BCVM_OP_PUSH_I32) != 0 || emit_u32(compiler, c + 1U) != 0
                || emit_u8(compiler, BCVM_OP_EQ) != 0
                || emit_jump_placeholder(compiler, BCVM_OP_JMP_IF_ZERO, &next) != 0) return -1;
            for (uint32_t p = 0U; p <= root->param_count; p++)
                if (emit_u8(compiler, BCVM_OP_LOAD_LOCAL) != 0 || emit_u16(compiler, (uint16_t)p) != 0)
                    return -1;
            if (emit_u8(compiler, BCVM_OP_CALL_ARGS) != 0
                || emit_u32(compiler, compiler->methods[effective].entry_offset) != 0
                || emit_u8(compiler, (uint8_t)(root->param_count + 1U)) != 0
                || emit_u8(compiler, BCVM_OP_RET) != 0) return -1;
            patch_u32_at(compiler, next, compiler->code_size);
        }
        if (emit_u8(compiler, BCVM_OP_TRAP) != 0) return -1;
    }
    for (uint32_t p = 0U; p < compiler->method_patch_count; p++) {
        MethodPatch* patch = &compiler->method_patches[p];
        ClassMethod* method = &compiler->methods[patch->method];
        if (!patch->virtual_call && (method->flags & METHOD_ABSTRACT)) {
            compiler->error = "abstract method requires virtual dispatch";
            return -1;
        }
        patch_u32_at(compiler, patch->offset, patch->virtual_call
            ? compiler->methods[method->root].dispatch_offset : method->entry_offset);
        if (compiler->error != 0) return -1;
    }
    return 0;
}


static int validate_driver_contract(PrismCompiler* compiler) {
    int init_index = find_function_overload(compiler, "driver_init", 0U, 0);
    int poll_index = find_function_overload(compiler, "driver_poll", 0U, 0);
    int shutdown_index = find_function_overload(compiler, "driver_shutdown", 0U, 0);
    int main_index = find_function_overload(compiler, "main", 0U, 0);
    const uint8_t service_argument_types[3] = {
        (uint8_t)LOCAL_TYPE_INT,
        (uint8_t)LOCAL_TYPE_INT,
        (uint8_t)LOCAL_TYPE_INT
    };

    if (init_index < 0 || poll_index < 0 || shutdown_index < 0 || main_index < 0) {
        compiler->error = "driver packages require driver_init(), driver_poll(), driver_shutdown(), and main()";
        return -1;
    }

    if (compiler->functions[(uint32_t)init_index].return_type != (uint8_t)LOCAL_TYPE_INT) {
        compiler->error = "driver_init() must return int";
        return -1;
    }

    if (compiler->functions[(uint32_t)main_index].return_type != (uint8_t)LOCAL_TYPE_INT) {
        compiler->error = "driver main() must return int";
        return -1;
    }

    for (uint32_t index = 0U; index < compiler->function_count; ++index) {
        const FunctionDef* function = &compiler->functions[index];
        if (!string_equals(function->name, "driver_service")) {
            continue;
        }
        if (function->param_count != 3U
            || !signature_types_equal(function->param_types,
                service_argument_types, 3U)
            || function->return_type != (uint8_t)LOCAL_TYPE_INT) {
            compiler->error = "driver_service must be int driver_service(int operation, int argument0, int argument1)";
            return -1;
        }
    }

    return 0;
}

static int parse_program(PrismCompiler* compiler) {
    int implicit_main_started = 0;
    int explicit_function_seen = 0;

    while (compiler->lexer.current.type != TOK_EOF) {
        if (compiler->lexer.current.type == TOK_CLASS || compiler->lexer.current.type == TOK_ABSTRACT
            || compiler->lexer.current.type == TOK_INTERFACE) {
            if (compiler->lexer.current.type == TOK_ABSTRACT) next_token(compiler);
            while (compiler->lexer.current.type != TOK_LBRACE
                && compiler->lexer.current.type != TOK_EOF) next_token(compiler);
            if (compiler->lexer.current.type != TOK_LBRACE
                || skip_balanced(compiler, TOK_LBRACE, TOK_RBRACE) != 0) {
                if (compiler->error == 0) compiler->error = "invalid class definition";
                return -1;
            }
            if (compiler->lexer.current.type == TOK_SEMI) next_token(compiler);
            continue;
        }
        if (compiler->lexer.current.type == TOK_STRUCT) {
            if (parse_struct_definition(compiler) != 0) {
                return -1;
            }

            continue;
        }

        if (token_is_decl_type(compiler->lexer.current.type)
            || (token_is_name(compiler->lexer.current.type)
                && (find_class(compiler, compiler->lexer.current.text) >= 0
                    || starts_generic_type(compiler)))) {
            Lexer saved_lexer = compiler->lexer;
            uint8_t ignored_type;
            if (parse_type(compiler, &ignored_type, 1) != 0) return -1;
            if (token_is_name(compiler->lexer.current.type)) {
                next_token(compiler);
            }
            if (compiler->lexer.current.type == TOK_LPAREN) {
                compiler->lexer = saved_lexer;
                if (implicit_main_started) {
                    if (emit_u8(compiler, BCVM_OP_PUSH_I32) != 0
                        || emit_u32(compiler, 0U) != 0
                        || emit_u8(compiler, BCVM_OP_RET) != 0) {
                        return -1;
                    }
                    implicit_main_started = 0;
                }
                explicit_function_seen = 1;
                if (parse_function(compiler) != 0) {
                    return -1;
                }
                continue;
            }
            compiler->lexer = saved_lexer;
        }

        if (explicit_function_seen) {
            compiler->error = "top-level statements must precede function definitions";
            return -1;
        }

        if (compiler->application_mode) {
            compiler->error = "Application statements must be inside a function; define int main()";
            compiler->error_has_location = 1U;
            return -1;
        }

        if (!implicit_main_started) {
            compiler->main_entry = compiler->code_size;
            compiler->local_count = 0;
            compiler->current_function_return_type = (uint8_t)LOCAL_TYPE_INT;
            implicit_main_started = 1;
        }

        if (parse_statement(compiler, 0) != 0) {
            return -1;
        }
    }

    if (implicit_main_started) {
        if (emit_u8(compiler, BCVM_OP_PUSH_I32) != 0
            || emit_u32(compiler, 0U) != 0
            || emit_u8(compiler, BCVM_OP_RET) != 0) {
            return -1;
        }
    }

    if (compiler->main_entry == 0xFFFFFFFFU) {
        compiler->error = "missing main function";
        return -1;
    }

    if (compiler->driver_mode && validate_driver_contract(compiler) != 0) {
        return -1;
    }

    if (compile_class_methods(compiler) != 0 || validate_classes(compiler) != 0
        || emit_class_dispatchers(compiler) != 0) return -1;
    return resolve_call_patches(compiler);
}

static void write_u16le(uint8_t* out, uint16_t value) {
    out[0] = (uint8_t)(value & 0xFFU);
    out[1] = (uint8_t)((value >> 8) & 0xFFU);
}

static void write_u32le(uint8_t* out, uint32_t value) {
    out[0] = (uint8_t)(value & 0xFFU);
    out[1] = (uint8_t)((value >> 8) & 0xFFU);
    out[2] = (uint8_t)((value >> 16) & 0xFFU);
    out[3] = (uint8_t)((value >> 24) & 0xFFU);
}

static int path_is_driver_package(const char* path) {
    uint32_t length = string_length(path);
    const char* suffix = ".pdrv";

    if (length >= 4U) {
        const char* short_suffix = ".pdr";
        int matches_short_suffix = 1;

        for (uint32_t index = 0; index < 4U; index++) {
            char actual = path[length - 4U + index];
            if (actual >= 'A' && actual <= 'Z') {
                actual = (char)(actual - 'A' + 'a');
            }
            if (actual != short_suffix[index]) {
                matches_short_suffix = 0;
                break;
            }
        }
        if (matches_short_suffix) {
            return 1;
        }
    }

    if (length < 5U) {
        return 0;
    }

    for (uint32_t index = 0; index < 5U; index++) {
        char actual = path[length - 5U + index];
        char expected = suffix[index];
        if (actual >= 'A' && actual <= 'Z') {
            actual = (char)(actual - 'A' + 'a');
        }
        if (actual != expected) {
            return 0;
        }
    }

    return 1;
}

static int compile_file(const char* input_abs_path, const char* output_abs_path,
    char* out_error, uint32_t out_error_capacity, PrismCCDiagnostic* diagnostic,
    ProjectInput* project, int overwrite, uint32_t* preview_size, uint32_t api_version, int gui) {
    uint32_t source_size = 0;
    uint32_t vm_image_size;
    uint32_t total_size;

    if (diagnostic != 0) {
        diagnostic->path[0] = '\0';
        diagnostic->line = 0U;
        diagnostic->column = 0U;
    }
    if (input_abs_path == 0 || (output_abs_path == 0 && preview_size == 0)) {
        set_error(out_error, out_error_capacity, "invalid compiler paths");
        return PRISMCC_PROJECT_COMPILE_ERROR;
    }
    if ((gui || api_version != 0U) && (api_version != PRISM_APPLICATION_API
        || (output_abs_path != 0 && path_is_driver_package(output_abs_path)))) {
        set_error(out_error, out_error_capacity, "unsupported Application API version or output target");
        return PRISMCC_PROJECT_COMPILE_ERROR;
    }

    source_buffer[0] = '\0';
    source_span_count = 0U;
    if (preprocess_file_recursive(input_abs_path, 0U, &source_size, out_error,
        out_error_capacity, project) != 0) {
        return project != 0 && project->read_error
            ? PRISMCC_PROJECT_READ_ERROR : PRISMCC_PROJECT_COMPILE_ERROR;
    }

    compiler.lexer.src = source_buffer;
    compiler.lexer.length = source_size;
    compiler.lexer.position = 0;
    compiler.lexer.line = 1U;
    compiler.lexer.current.type = TOK_EOF;
    compiler.lexer.generic_scope = 0U;
    compiler.code_size = 0;
    compiler.data_size = 0;
    compiler.local_count = 0;
    compiler.function_count = 0;
    compiler.struct_count = 0;
    compiler.class_count = 0U;
    compiler.generic_count = 0U;
    compiler.method_count = 0U;
    compiler.property_count = 0U;
    compiler.static_field_count = 0U;
    compiler.static_slot_count = 0U;
    compiler.method_patch_count = 0U;
    compiler.current_class = 0xFFU;
    compiler.infer_depth = 0U;
    compiler.type_depth = 0U;
    compiler.call_patch_count = 0;
    compiler.main_entry = 0xFFFFFFFFU;
    compiler.driver_mode = output_abs_path != 0 && path_is_driver_package(output_abs_path);
    compiler.application_mode = api_version != 0U;
    compiler.gui_mode = gui != 0;
    compiler.error = 0;
    compiler.error_has_location = 0U;
    compiler.bounded = project != 0;
    compiler.nesting = 0U;

    next_token(&compiler);

    if (compiler.error == 0 && collect_classes(&compiler) == 0) (void)collect_functions(&compiler);
    if (compiler.error == 0 && parse_program(&compiler) != 0) {
        if (compiler.error == 0) {
            compiler.error = "compile failed";
        }
    }

    if (compiler.error != 0) {
        ERROR_LOG("in-OS prismcc compile failed");
        if (compiler.error_has_location)
            locate_source(compiler.lexer.current.offset, source_size, diagnostic);
        if (diagnostic != 0 && diagnostic->line == 0U)
            set_error(out_error, out_error_capacity, compiler.error);
        else
            set_error_with_line(out_error, out_error_capacity,
                diagnostic != 0 ? diagnostic->line : compiler.lexer.current.line, compiler.error);
        return PRISMCC_PROJECT_COMPILE_ERROR;
    }

    vm_image_size = BCVM_IMAGE_HEADER_SIZE + compiler.code_size + compiler.data_size;
    if (compiler.driver_mode) {
        vm_image_size += PRISM_DRIVER_ENTRY_TABLE_SIZE;
    }
    total_size = PRISM_APP_HEADER_SIZE + vm_image_size;

    write_u32le(&output_buffer[0], PRISM_APP_MAGIC);
    write_u16le(&output_buffer[4], PRISM_APP_FORMAT_VERSION);
    write_u16le(&output_buffer[6], compiler.driver_mode ? PRISM_APP_FLAG_DRIVER
        : compiler.gui_mode ? PRISM_APP_FLAGS_GUI_VM : 0U);
    write_u32le(&output_buffer[8], 0U);
    write_u32le(&output_buffer[12], vm_image_size);
    write_u32le(&output_buffer[16], 0U);

    write_u32le(&output_buffer[PRISM_APP_HEADER_SIZE + 0U], BCVM_MAGIC);
    write_u16le(&output_buffer[PRISM_APP_HEADER_SIZE + 4U],
        compiler.gui_mode ? BCVM_GUI_VERSION : compiler.application_mode ? BCVM_APPLICATION_VERSION : BCVM_VERSION);
    write_u16le(&output_buffer[PRISM_APP_HEADER_SIZE + 6U], (uint16_t)api_version);
    write_u32le(&output_buffer[PRISM_APP_HEADER_SIZE + 8U], compiler.code_size);
    write_u32le(&output_buffer[PRISM_APP_HEADER_SIZE + 12U], compiler.data_size);
    write_u32le(&output_buffer[PRISM_APP_HEADER_SIZE + 16U], compiler.main_entry);

    for (uint32_t i = 0; i < compiler.code_size; i++) {
        output_buffer[PRISM_APP_HEADER_SIZE + BCVM_IMAGE_HEADER_SIZE + i] = compiler.code[i];
    }

    for (uint32_t i = 0; i < compiler.data_size; i++) {
        output_buffer[PRISM_APP_HEADER_SIZE + BCVM_IMAGE_HEADER_SIZE + compiler.code_size + i] = compiler.data[i];
    }

    if (compiler.driver_mode) {
        const uint8_t service_argument_types[3] = {
            (uint8_t)LOCAL_TYPE_INT,
            (uint8_t)LOCAL_TYPE_INT,
            (uint8_t)LOCAL_TYPE_INT
        };
        const int service_index = find_function_overload(&compiler,
            "driver_service", 3U, service_argument_types);
        uint32_t table_offset = PRISM_APP_HEADER_SIZE + BCVM_IMAGE_HEADER_SIZE
            + compiler.code_size + compiler.data_size;
        write_u32le(&output_buffer[table_offset], PRISM_DRIVER_ENTRY_MAGIC);
        write_u32le(&output_buffer[table_offset + 4U],
            compiler.functions[(uint32_t)find_function_overload(&compiler, "driver_init", 0U, 0)].entry_offset);
        write_u32le(&output_buffer[table_offset + 8U],
            compiler.functions[(uint32_t)find_function_overload(&compiler, "driver_poll", 0U, 0)].entry_offset);
        write_u32le(&output_buffer[table_offset + 12U],
            compiler.functions[(uint32_t)find_function_overload(&compiler, "driver_shutdown", 0U, 0)].entry_offset);
        write_u32le(&output_buffer[table_offset + 16U],
            service_index < 0 ? PRISM_DRIVER_SERVICE_NONE
                : compiler.functions[(uint32_t)service_index].entry_offset);
    }

    int written = preview_size != 0 ? 0 : project != 0
        ? vfs_replace_file(output_abs_path, (const char*)output_buffer, total_size, overwrite)
        : vfs_write_file(output_abs_path, (const char*)output_buffer, total_size, 0);
    if (written != 0) {
        set_error(out_error, out_error_capacity, written == 1 && project != 0
            ? "output exists; confirm replacement" : "failed to write app output");
        return written == 1 && project != 0 ? PRISMCC_PROJECT_OUTPUT_EXISTS
            : PRISMCC_PROJECT_OUTPUT_ERROR;
    }

    DEBUG_LOG("in-OS prismcc compile completed");
    set_error(out_error, out_error_capacity, "ok");
    if (preview_size != 0) *preview_size = vm_image_size;
    return 0;
}

int prismcc_compile_project(const char* root, const char* input, const char* output,
    uint32_t api_version, int gui, int overwrite, char* error, uint32_t capacity, PrismCCDiagnostic* diagnostic) {
    ProjectInput project = {root, 0U, 0U, 0};
    return compile_file(input, output, error, capacity, diagnostic, &project, overwrite, 0, api_version, gui);
}

int prismcc_compile_preview(const char* root, const char* input, uint32_t api_version, int gui, const uint8_t** image,
    uint32_t* image_size, char* error, uint32_t capacity, PrismCCDiagnostic* diagnostic) {
    ProjectInput project = {root, 0U, 0U, 0};
    *image = 0;
    *image_size = 0U;
    int result = compile_file(input, 0, error, capacity, diagnostic, &project, 0, image_size, api_version, gui);
    if (result == PRISMCC_PROJECT_OK) *image = output_buffer + PRISM_APP_HEADER_SIZE;
    return result;
}

int prismcc_compile_file_diagnostic(const char* input_abs_path, const char* output_abs_path,
    char* out_error, uint32_t out_error_capacity, PrismCCDiagnostic* diagnostic) {
    return compile_file(input_abs_path, output_abs_path, out_error, out_error_capacity,
        diagnostic, 0, 0, 0, 0U, 0) == PRISMCC_PROJECT_OK ? 0 : -1;
}

int prismcc_compile_file(const char* input_abs_path, const char* output_abs_path,
    char* out_error, uint32_t out_error_capacity) {
    return prismcc_compile_file_diagnostic(input_abs_path, output_abs_path,
        out_error, out_error_capacity, 0);
}
