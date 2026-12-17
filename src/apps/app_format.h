#ifndef PRISMOS_APPS_APP_FORMAT_H
#define PRISMOS_APPS_APP_FORMAT_H

#include <stdint.h>

#define PRISM_APP_MAGIC 0x50524953U /* 'PRIS' */
#define PRISM_APP_FORMAT_VERSION 1U
#define PRISM_APP_FLAG_DRIVER 0x0001U
#define PRISM_APP_FLAG_GUI 0x0002U
#define PRISM_APP_FLAG_TERMINAL 0x0004U
#define PRISM_APP_FLAG_GUI_VM 0x0008U
#define PRISM_APP_FLAGS_GUI_VM (PRISM_APP_FLAG_GUI | PRISM_APP_FLAG_GUI_VM)

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t flags;
    uint32_t entry_offset;
    uint32_t image_size;
    uint32_t reserved;
} prism_app_header_t;

#define PRISM_APP_HEADER_SIZE 20U
#define PRISM_APP_ICON_MAGIC 0x4E4F4349U
#define PRISM_APP_ICON_SIZE 44U

#define BCVM_MAGIC 0x4D564342U /* 'BCVM' */
#define BCVM_MIN_COMPATIBLE_VERSION 2U
#define BCVM_VERSION 4U
#define BCVM_APPLICATION_VERSION 5U
#define BCVM_GUI_VERSION 6U
#define BCVM_CODE_MAX (48U * 1024U)
#define BCVM_DATA_MAX (16U * 1024U)
#define BCVM_IMAGE_HEADER_SIZE 20U
#define BCVM_GUI_IMAGE_MAX (BCVM_IMAGE_HEADER_SIZE + BCVM_CODE_MAX + BCVM_DATA_MAX)
#define PRISM_DRIVER_ENTRY_MAGIC 0x52564450U /* 'PDVR' */
#define PRISM_DRIVER_ENTRY_LEGACY_SIZE 16U
#define PRISM_DRIVER_ENTRY_TABLE_SIZE 20U
#define PRISM_DRIVER_SERVICE_NONE 0xFFFFFFFFU

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t reserved;
    uint32_t code_size;
    uint32_t data_size;
    uint32_t entry_offset;
} bcvm_image_header_t;

enum {
    BCVM_OP_PUSH_I32 = 0x01,
    BCVM_OP_LOAD_LOCAL = 0x02,
    BCVM_OP_STORE_LOCAL = 0x03,
    BCVM_OP_ADD = 0x04,
    BCVM_OP_SUB = 0x05,
    BCVM_OP_MUL = 0x06,
    BCVM_OP_DIV = 0x07,
    BCVM_OP_PRINT_STR = 0x08,
    BCVM_OP_PRINT_INT = 0x09,
    BCVM_OP_PRINT_NL = 0x0A,
    BCVM_OP_POP = 0x0B,
    BCVM_OP_RET = 0x0C,
    BCVM_OP_HALT = 0x0D,
    BCVM_OP_NEG = 0x0E,
    BCVM_OP_JMP = 0x0F,
    BCVM_OP_JMP_IF_ZERO = 0x10,
    BCVM_OP_EQ = 0x11,
    BCVM_OP_NE = 0x12,
    BCVM_OP_LT = 0x13,
    BCVM_OP_LE = 0x14,
    BCVM_OP_GT = 0x15,
    BCVM_OP_GE = 0x16,
    BCVM_OP_CALL = 0x17,
    BCVM_OP_CALL_ARGS = 0x18,
    BCVM_OP_READ_INT = 0x19,
    BCVM_OP_PRINT_COLOR_STR = 0x1A,
    BCVM_OP_READ_TEXT = 0x1B,
    BCVM_OP_PRINT_INPUT = 0x1C,
    BCVM_OP_INPUT_LEN = 0x1D,
    BCVM_OP_INPUT_EQ = 0x1E,
    BCVM_OP_PRINT_STR_VAL = 0x1F,
    BCVM_OP_STR_LEN = 0x20,
    BCVM_OP_STR_EQ = 0x21,
    BCVM_OP_PRINT_COLOR_STR_VAL = 0x22,
    BCVM_OP_ARR_NEW = 0x23,
    BCVM_OP_ARR_GET = 0x24,
    BCVM_OP_ARR_SET = 0x25,
    BCVM_OP_FILE_READ = 0x26,
    BCVM_OP_FILE_WRITE = 0x27,
    BCVM_OP_FILE_APPEND = 0x28,
    BCVM_OP_FILE_EXISTS = 0x29,
    BCVM_OP_MOD = 0x2A,
    BCVM_OP_SET_FULLSCREEN = 0x2B,
    BCVM_OP_APP_SHOULD_QUIT = 0x2C,
    BCVM_OP_APP_EXIT = 0x2D,
    BCVM_OP_DRAW_PIXEL = 0x2E,
    BCVM_OP_PRINT_CHAR = 0x2F,
    BCVM_OP_FMUL = 0x30,
    BCVM_OP_FDIV = 0x31,
    BCVM_OP_PRINT_FLOAT = 0x32,
    BCVM_OP_DRIVER_SERIAL_WRITE = 0x33,
    BCVM_OP_DRIVER_SERIAL_READ = 0x34,
    BCVM_OP_DRIVER_PORT_READ8 = 0x35,
    BCVM_OP_DRIVER_PORT_WRITE8 = 0x36,
    BCVM_OP_DRIVER_MMIO_READ32 = 0x37,
    BCVM_OP_DRIVER_MMIO_WRITE32 = 0x38,
    BCVM_OP_DRIVER_SHOULD_STOP = 0x39,
    BCVM_OP_DRIVER_PCI_FIND = 0x3A,
    BCVM_OP_DRIVER_PCI_READ_CONFIG32 = 0x3B,
    BCVM_OP_DRIVER_PCI_READ_BAR32 = 0x3C,
    BCVM_OP_BIT_AND = 0x3D,
    BCVM_OP_BIT_OR = 0x3E,
    BCVM_OP_BIT_XOR = 0x3F,
    BCVM_OP_BIT_NOT = 0x40,
    BCVM_OP_SHIFT_LEFT = 0x41,
    BCVM_OP_SHIFT_RIGHT = 0x42,
    BCVM_OP_DRIVER_PCI_CLAIM = 0x43,
    BCVM_OP_DRIVER_PCI_ENABLE = 0x44,
    BCVM_OP_DRIVER_PCI_CLAIM_IO_BAR = 0x45,
    BCVM_OP_DRIVER_PCI_IO_READ = 0x46,
    BCVM_OP_DRIVER_PCI_IO_WRITE = 0x47,
    BCVM_OP_DRIVER_DMA_ALLOC = 0x48,
    BCVM_OP_DRIVER_DMA_PHYSICAL = 0x49,
    BCVM_OP_DRIVER_DMA_READ = 0x4A,
    BCVM_OP_DRIVER_DMA_WRITE = 0x4B,
    BCVM_OP_DRIVER_DMA_FREE = 0x4C,
    BCVM_OP_DRIVER_PCI_DISABLE = 0x4D,
    BCVM_OP_DRIVER_PCI_CLAIM_MMIO_BAR = 0x4E,
    BCVM_OP_DRIVER_PCI_MMIO_READ32 = 0x4F,
    BCVM_OP_DRIVER_PCI_MMIO_WRITE32 = 0x50,
    BCVM_OP_DRIVER_DMA_ALLOC_BELOW = 0x51,
    BCVM_OP_DRIVER_STATE_READ = 0x52,
    BCVM_OP_DRIVER_STATE_WRITE = 0x53,
    BCVM_OP_DRIVER_PCI_SUBSCRIBE_IRQ = 0x54,
    BCVM_OP_DRIVER_IRQ_READ = 0x55,
    BCVM_OP_DRIVER_IRQ_DROPPED = 0x56,
    BCVM_OP_DRIVER_IRQ_ACK = 0x57,
    BCVM_OP_APP_READ_KEY = 0x58,
    BCVM_OP_DRIVER_SERVICE_CALL = 0x59,
    BCVM_OP_DRIVER_SERVICE_FIND = 0x5A,
    BCVM_OP_APP_WAIT_KEY_RELEASE = 0x5B,
    BCVM_OP_SYSTEM = 0x5C,
    BCVM_OP_APPLICATION = 0x5D,
    /*
     * Managed object values are opaque, nonzero 32-bit handles. NEW takes
     * u8 class_id (1..32), u8 field_count (0..16), and pushes a zero-filled
     * object. GET takes a u8 index and replaces the object with its field;
     * SET takes a u8 index and pops value then object. CLASS replaces an
     * object with its class_id. Invalid handles, indices and exhaustion fault.
     * TRAP has no immediate and unconditionally faults.
     */
    BCVM_OP_OBJ_NEW = 0x5E,
    BCVM_OP_OBJ_GET = 0x5F,
    BCVM_OP_OBJ_SET = 0x60,
    BCVM_OP_OBJ_CLASS = 0x61,
    BCVM_OP_TRAP = 0x62,
    /* GET/SET take a u16 slot and access zero-initialized per-VM storage. */
    BCVM_OP_STATIC_GET = 0x63,
    BCVM_OP_STATIC_SET = 0x64,
};

#define BCVM_STATIC_MAX 128U

static inline int bcvm_restricted_opcode(uint8_t opcode) {
    return (opcode >= BCVM_OP_DRIVER_SERIAL_WRITE && opcode <= BCVM_OP_DRIVER_PCI_READ_BAR32)
        || (opcode >= BCVM_OP_DRIVER_PCI_CLAIM && opcode <= BCVM_OP_DRIVER_IRQ_ACK)
        || (opcode >= BCVM_OP_FILE_READ && opcode <= BCVM_OP_FILE_EXISTS)
        || opcode == BCVM_OP_SYSTEM || opcode == BCVM_OP_SET_FULLSCREEN
        || opcode == BCVM_OP_DRAW_PIXEL || opcode == BCVM_OP_APP_WAIT_KEY_RELEASE
        || opcode == BCVM_OP_DRIVER_SERVICE_CALL || opcode == BCVM_OP_DRIVER_SERVICE_FIND;
}

#endif
