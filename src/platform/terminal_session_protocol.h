#ifndef PRISMOS_PLATFORM_TERMINAL_SESSION_PROTOCOL_H
#define PRISMOS_PLATFORM_TERMINAL_SESSION_PROTOCOL_H

#include <stdint.h>

#define TERMINAL_SESSION_SYSCALL_NUMBER 5U
#define TERMINAL_SESSION_PATH_MAX 128U

enum {
    TERMINAL_SESSION_OPEN = 1,
    TERMINAL_SESSION_CLOSE,
    TERMINAL_SESSION_SELF
};

typedef struct {
    uint32_t id, pid;
    uint16_t columns, rows;
    char path[TERMINAL_SESSION_PATH_MAX];
} TerminalSessionRequest;

#endif
