#ifndef PRISMOS_PLATFORM_PROCESS_H
#define PRISMOS_PLATFORM_PROCESS_H

#include <stdint.h>
#include "filesystem/volume_context.h"

#define PROCESS_DATA_ADDRESS 0x403FB000U
#define PROCESS_DATA_SIZE 4096U
#define PROCESS_IMAGE_ADDRESS 0x40100000U
#define PROCESS_HEAP_ADDRESS 0x40200000U
#define PROCESS_HEAP_MAX_PAGES 256U
#define PROCESS_HEAP_SYSCALL_NUMBER 6U
#define PROCESS_MAX 12U
#define PROCESS_PID_LIMIT 0x80000000U /* Upper half is reserved for non-process desktop tasks. */

typedef enum {
    PROCESS_FREE = 0,
    PROCESS_READY,
    PROCESS_RUNNING,
    PROCESS_EXITED
} ProcessState;

typedef struct {
    uint32_t pid;
    ProcessState state;
    int32_t exit_status;
} ProcessInfo;

typedef int32_t (*ProcessServiceHandler)(uint32_t pid, uint32_t operation,
    uint32_t argument1, uint32_t argument2);

/* The image is a position-dependent 32-bit x86 binary. Its entry point is
 * relative to PROCESS_IMAGE_ADDRESS. Its private writable data page is at
 * PROCESS_DATA_ADDRESS. */
int process_create(const uint8_t* image, uint32_t size, uint32_t entry_offset, uint32_t* pid);
int process_get_info(uint32_t pid, ProcessInfo* info);
int process_get_info_at(uint32_t index, ProcessInfo* info);
int process_kill(uint32_t pid);
/* Run at most one ready process until exit, yield or a timer interrupt. */
int process_schedule(void);
int process_self_test(void);
void process_set_service_handler(ProcessServiceHandler handler);
int32_t process_dispatch_service(uint32_t pid, uint32_t operation, uint32_t argument1, uint32_t argument2);
int process_copy_from(uint32_t pid, void* destination, uint32_t source, uint32_t length);
int process_copy_to(uint32_t pid, uint32_t destination, const void* source, uint32_t length);
int process_heap_expand(uint32_t pid, uint32_t pages);
volume_context_t* process_volume_context(uint32_t pid);

#endif
