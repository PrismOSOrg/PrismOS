#ifndef PRISMOS_PLATFORM_PTY_PROTOCOL_H
#define PRISMOS_PLATFORM_PTY_PROTOCOL_H

#include <stdint.h>

#define PTY_SYSCALL_NUMBER 4U
#define PTY_TRANSFER_MAX 256U
#define PTY_ERROR (-1)
#define PTY_HANGUP (-2)

enum {
    PTY_OP_READ = 1,
    PTY_OP_WRITE,
    PTY_OP_GET_SIZE,
    PTY_OP_RESIZE,
    PTY_OP_CLOSE
};

typedef struct {
    uint32_t id;
    uint32_t address;
    uint32_t length;
    uint16_t columns, rows;
} PtyRequest;

typedef struct {
    uint16_t columns, rows;
    uint32_t generation;
} PtySize;

#endif
