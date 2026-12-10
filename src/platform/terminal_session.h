#ifndef PRISMOS_PLATFORM_TERMINAL_SESSION_H
#define PRISMOS_PLATFORM_TERMINAL_SESSION_H

#include <stdint.h>

/* The owner is the terminal process; the new process owns the slave end.
 * The returned session ID is also the PTY ID. */
int terminal_session_open(uint32_t owner, const uint8_t* image, uint32_t size,
    uint32_t entry_offset, uint16_t columns, uint16_t rows,
    uint32_t* session_id, uint32_t* child_pid);
int terminal_session_close(uint32_t owner, uint32_t session_id);
int terminal_session_close_owner(uint32_t owner);
int terminal_session_for_child(uint32_t child, uint32_t* session_id);
int32_t terminal_session_dispatch(uint32_t pid, uint32_t operation, uint32_t request_address);

#endif
