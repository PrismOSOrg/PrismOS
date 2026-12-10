#ifndef PRISMOS_PLATFORM_PTY_CLIENT_H
#define PRISMOS_PLATFORM_PTY_CLIENT_H

#include "platform/pty_protocol.h"

static inline int pty_call(uint32_t operation, const PtyRequest* request) {
    int result;
    __asm__ volatile ("int $0x80" : "=a"(result)
        : "0"(PTY_SYSCALL_NUMBER), "b"(operation), "c"((uint32_t)(uintptr_t)request)
        : "memory", "cc");
    return result;
}

#endif
