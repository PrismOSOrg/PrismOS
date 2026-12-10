#ifndef PRISMOS_PLATFORM_PROCESS_CLIENT_H
#define PRISMOS_PLATFORM_PROCESS_CLIENT_H

#include "platform/process.h"

/* Grow the private heap to this many 4 KiB pages; existing pages are retained. */
static inline int process_grow_heap(uint32_t pages) {
    int result;
    __asm__ volatile ("int $0x80" : "=a"(result)
        : "0"(PROCESS_HEAP_SYSCALL_NUMBER), "b"(pages)
        : "memory", "cc");
    return result;
}

#endif
