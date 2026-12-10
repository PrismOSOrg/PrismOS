#ifndef PRISMOS_PLATFORM_FILESYSTEM_CLIENT_H
#define PRISMOS_PLATFORM_FILESYSTEM_CLIENT_H

#include "platform/filesystem_protocol.h"

static inline int filesystem_call(uint32_t operation, FilesystemRequest* request) {
    int result;
    __asm__ volatile ("int $0x80" : "=a"(result)
        : "0"(FILESYSTEM_SYSCALL_NUMBER), "b"(operation),
          "c"((uint32_t)(uintptr_t)request)
        : "memory", "cc");
    return result;
}

#endif
