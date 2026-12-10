#include "platform/terminal_session.h"

#include "debug/log.h"
#include "platform/process.h"
#include "platform/pty.h"

typedef struct {
    uint32_t id, owner, child;
} TerminalSession;

static TerminalSession sessions[PTY_MAX];

int terminal_session_open(uint32_t owner, const uint8_t* image, uint32_t size,
    uint32_t entry_offset, uint16_t columns, uint16_t rows,
    uint32_t* session_id, uint32_t* child_pid) {
    TerminalSession* session = 0;
    ProcessInfo info;
    uint32_t child, id;
    if (session_id == 0 || child_pid == 0 || columns == 0U || rows == 0U
        || process_get_info(owner, &info) != 0
        || (info.state != PROCESS_READY && info.state != PROCESS_RUNNING)) return -1;
    for (uint32_t i = 0U; i < PTY_MAX; i++) {
        if (sessions[i].id == 0U) {
            session = &sessions[i];
            break;
        }
    }
    if (session == 0 || process_create(image, size, entry_offset, &child) != 0) return -1;
    if (pty_create(owner, child, columns, rows, &id) != 0) {
        if (process_kill(child) != 0) ERROR_LOG("could not release terminal child after PTY failure");
        return -1;
    }
    *session = (TerminalSession){id, owner, child};
    *session_id = id;
    *child_pid = child;
    return 0;
}

int terminal_session_close(uint32_t owner, uint32_t session_id) {
    TerminalSession* session = 0;
    ProcessInfo info;
    if (owner == 0U || session_id == 0U) return -1;
    for (uint32_t i = 0U; i < PTY_MAX; i++) {
        if (sessions[i].id == session_id && sessions[i].owner == owner) {
            session = &sessions[i];
            break;
        }
    }
    if (session == 0) return -1;
    if (process_get_info(session->child, &info) == 0 && process_kill(session->child) != 0) return -1;
    if (pty_endpoint_open(session_id, owner) && pty_close(session_id, owner) != 0) return -1;
    *session = (TerminalSession){0};
    return 0;
}

int terminal_session_close_owner(uint32_t owner) {
    int result = 0;
    if (owner == 0U) return -1;
    for (uint32_t i = 0U; i < PTY_MAX; i++) {
        if (sessions[i].owner == owner
            && terminal_session_close(owner, sessions[i].id) != 0) result = -1;
    }
    return result;
}

int terminal_session_for_child(uint32_t child, uint32_t* session_id) {
    if (child == 0U || session_id == 0) return -1;
    for (uint32_t i = 0U; i < PTY_MAX; i++) {
        if (sessions[i].id != 0U && sessions[i].child == child) {
            *session_id = sessions[i].id;
            return 0;
        }
    }
    return -1;
}
