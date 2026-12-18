#include "platform/terminal_session.h"

#include "debug/log.h"
#include "memory/paging.h"
#include "memory/pmm.h"
#include "platform/process.h"
#include "platform/pty.h"

typedef struct TerminalSession {
    uint32_t id, owner, child;
    struct TerminalSession* next;
} TerminalSession;

static TerminalSession* sessions;

int terminal_session_open(uint32_t owner, const uint8_t* image, uint32_t size,
    uint32_t entry_offset, uint16_t columns, uint16_t rows,
    uint32_t* session_id, uint32_t* child_pid) {
    TerminalSession* session;
    ProcessInfo info;
    uint32_t child, id;
    if (session_id == 0 || child_pid == 0 || columns == 0U || rows == 0U
        || process_get_info(owner, &info) != 0
        || (info.state != PROCESS_READY && info.state != PROCESS_RUNNING)) return -1;
    session = pmm_alloc_pages_below(1U, PAGING_KERNEL_IDENTITY_LIMIT);
    if (session == 0) {
        ERROR_LOG("terminal session allocation failed");
        return -1;
    }
    if (process_create(image, size, entry_offset, &child) != 0) {
        pmm_free_page(session);
        return -1;
    }
    if (pty_create(owner, child, columns, rows, &id) != 0) {
        if (process_kill(child) != 0) ERROR_LOG("could not release terminal child after PTY failure");
        pmm_free_page(session);
        return -1;
    }
    *session = (TerminalSession){id, owner, child, sessions};
    sessions = session;
    *session_id = id;
    *child_pid = child;
    return 0;
}

int terminal_session_close(uint32_t owner, uint32_t session_id) {
    TerminalSession* session = 0;
    ProcessInfo info;
    if (owner == 0U || session_id == 0U) return -1;
    for (TerminalSession* current = sessions; current != 0; current = current->next) {
        if (current->id == session_id && current->owner == owner) {
            session = current;
            break;
        }
    }
    if (session == 0) return -1;
    if (process_get_info(session->child, &info) == 0 && process_kill(session->child) != 0) return -1;
    if (pty_endpoint_open(session_id, owner) && pty_close(session_id, owner) != 0) return -1;
    TerminalSession** link = &sessions;
    while (*link != session) link = &(*link)->next;
    *link = session->next;
    pmm_free_page(session);
    return 0;
}

int terminal_session_close_owner(uint32_t owner) {
    if (owner == 0U) return -1;
    for (;;) {
        TerminalSession* session = sessions;
        while (session != 0 && session->owner != owner) session = session->next;
        if (session == 0) return 0;
        if (terminal_session_close(owner, session->id) != 0) return -1;
    }
}

int terminal_session_for_child(uint32_t child, uint32_t* session_id) {
    if (child == 0U || session_id == 0) return -1;
    for (TerminalSession* session = sessions; session != 0; session = session->next) {
        if (session->child == child) {
            *session_id = session->id;
            return 0;
        }
    }
    return -1;
}
