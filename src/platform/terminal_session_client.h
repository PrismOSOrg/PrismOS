#ifndef PRISMOS_PLATFORM_TERMINAL_SESSION_CLIENT_H
#define PRISMOS_PLATFORM_TERMINAL_SESSION_CLIENT_H

#include "platform/terminal_session_protocol.h"

static inline int terminal_session_call(uint32_t operation, TerminalSessionRequest* request) {
    int result;
    __asm__ volatile ("int $0x80" : "=a"(result)
        : "0"(TERMINAL_SESSION_SYSCALL_NUMBER), "b"(operation),
          "c"((uint32_t)(uintptr_t)request)
        : "memory", "cc");
    return result;
}

#endif
