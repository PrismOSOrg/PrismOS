#ifndef PRISMOS_PLATFORM_PTY_H
#define PRISMOS_PLATFORM_PTY_H

#include <stdint.h>

#include "platform/pty_protocol.h"

#define PTY_MAX 8U
#define PTY_BUFFER_CAPACITY 1024U

/* Operations must be serialized in kernel context, not called from interrupts.
 * A zero-byte transfer means the queue is empty/full; callers must retry
 * unwritten data. PTY_HANGUP means the peer has closed, after queued input
 * has been drained. */
int pty_create(uint32_t master_pid, uint32_t slave_pid, uint16_t columns,
    uint16_t rows, uint32_t* id);
int pty_read(uint32_t id, uint32_t pid, uint8_t* output, uint32_t capacity);
int pty_peek(uint32_t id, uint32_t pid, uint8_t* output, uint32_t capacity);
int pty_write(uint32_t id, uint32_t pid, const uint8_t* input, uint32_t length);
int pty_get_size(uint32_t id, uint32_t pid, PtySize* size);
int pty_resize(uint32_t id, uint32_t pid, uint16_t columns, uint16_t rows);
int pty_endpoint_open(uint32_t id, uint32_t pid);
int pty_close(uint32_t id, uint32_t pid);
void pty_close_process(uint32_t pid);
int32_t pty_dispatch(uint32_t pid, uint32_t operation, uint32_t request_address);

#endif
