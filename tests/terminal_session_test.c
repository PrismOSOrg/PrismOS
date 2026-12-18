#include <assert.h>
#include <stdint.h>
#include <string.h>

#include "apps/app_loader.h"
#include "platform/process.h"
#include "platform/pty.h"
#include "platform/terminal_session.h"
#include "platform/terminal_session_protocol.h"
#include "host_pmm_stub.h"

static ProcessInfo processes[32];
static uint32_t next_pid = 1U;
static uint8_t user_memory[32][512];
static int copy_to_count, fail_copy_to_at;
static uint16_t image_flags = PRISM_APP_FLAG_TERMINAL;

void log_write(const char* level, const char* file, int line, const char* message) {
    (void)level; (void)file; (void)line; (void)message;
}

int process_create(const uint8_t* image, uint32_t size, uint32_t entry_offset, uint32_t* pid) {
    if (image == 0 || size == 0U || entry_offset >= size || pid == 0 || next_pid >= 32U) return -1;
    *pid = next_pid++;
    processes[*pid] = (ProcessInfo){*pid, PROCESS_READY, 0};
    return 0;
}

int process_get_info(uint32_t pid, ProcessInfo* info) {
    if (pid == 0U || pid >= 32U || processes[pid].state == PROCESS_FREE || info == 0) return -1;
    *info = processes[pid];
    return 0;
}

int process_kill(uint32_t pid) {
    if (pid == 0U || pid >= 32U || processes[pid].state == PROCESS_FREE) return -1;
    if (terminal_session_close_owner(pid) != 0) return -1;
    pty_close_process(pid);
    processes[pid].state = PROCESS_FREE;
    return 0;
}

int process_copy_from(uint32_t pid, void* destination, uint32_t source, uint32_t length) {
    if (pid == 0U || pid >= 32U || source > 512U || length > 512U - source) return -1;
    memcpy(destination, &user_memory[pid][source], length);
    return 0;
}

int process_copy_to(uint32_t pid, uint32_t destination, const void* source, uint32_t length) {
    copy_to_count++;
    if ((fail_copy_to_at && copy_to_count == fail_copy_to_at)
        || pid == 0U || pid >= 32U || destination > 512U || length > 512U - destination) return -1;
    memcpy(&user_memory[pid][destination], source, length);
    return 0;
}

int vfs_normalize_path(const char* cwd, const char* input, char* output, uint32_t capacity) {
    (void)cwd;
    if (strcmp(input, "/APPS/SHELL.APP") != 0 || capacity < strlen(input) + 1U) return -1;
    strcpy(output, input);
    return 0;
}

int app_loader_load_image(const char* path, app_loader_image_t* image) {
    static const uint8_t program[] = {0x90U};
    if (strcmp(path, "/APPS/SHELL.APP") != 0) return -1;
    *image = (app_loader_image_t){program, sizeof(program), 0U, {0}};
    image->header.flags = image_flags;
    return 0;
}

static int session_call(uint32_t pid, uint32_t operation, TerminalSessionRequest* request) {
    int result;
    memcpy(user_memory[pid], request, sizeof(*request));
    result = terminal_session_dispatch(pid, operation, 0U);
    memcpy(request, user_memory[pid], sizeof(*request));
    return result;
}

int main(void) {
    const uint8_t program[] = {0x90U};
    uint32_t owner1, owner2, session1, session2, child1, child2, unused;
    uint32_t occupied[12], children[12];
    uint8_t byte;
    ProcessInfo info;
    assert(process_create(program, sizeof(program), 0U, &owner1) == 0);
    assert(process_create(program, sizeof(program), 0U, &owner2) == 0);
    assert(terminal_session_open(owner1, program, sizeof(program), 0U, 80U, 25U,
        &session1, &child1) == 0);
    assert(terminal_session_open(owner2, program, sizeof(program), 0U, 100U, 30U,
        &session2, &child2) == 0);
    assert(session1 != session2 && child1 != child2);
    assert(pty_write(session1, child1, (const uint8_t*)"A", 1U) == 1);
    assert(pty_write(session2, child2, (const uint8_t*)"B", 1U) == 1);
    assert(terminal_session_close(owner2, session1) == -1);
    assert(process_kill(owner1) == 0);
    assert(process_get_info(child1, &info) == -1);
    assert(process_get_info(child2, &info) == 0);
    assert(pty_read(session2, owner2, &byte, 1U) == 1 && byte == 'B');
    assert(pty_write(session2, child2, (const uint8_t*)"C", 1U) == 1);
    assert(process_kill(child2) == 0);
    assert(pty_read(session2, owner2, &byte, 1U) == 1 && byte == 'C');
    assert(pty_read(session2, owner2, &byte, 1U) == PTY_HANGUP);
    assert(terminal_session_close(owner2, session2) == 0);

    assert(process_create(program, sizeof(program), 0U, &owner1) == 0);
    assert(terminal_session_open(owner1, program, sizeof(program), 0U, 80U, 25U,
        &session1, &child1) == 0);
    assert(pty_close(session1, owner1) == 0);
    assert(terminal_session_close(owner1, session1) == 0);
    assert(process_get_info(child1, &info) == -1);

    for (uint32_t i = 0U; i < 12U; i++)
        assert(terminal_session_open(owner1, program, sizeof(program), 0U, 80U, 25U,
            &occupied[i], &children[i]) == 0);
    assert(terminal_session_close_owner(owner1) == 0);
    for (uint32_t i = 0U; i < 12U; i++)
        assert(process_get_info(children[i], &info) == -1);
    uint32_t failed_child = next_pid;
    pmm_fail_after = 1;
    assert(terminal_session_open(owner1, program, sizeof(program), 0U, 80U, 25U,
        &unused, &child1) == -1);
    pmm_fail_after = -1;
    assert(process_get_info(failed_child, &info) == -1);

    TerminalSessionRequest request = {0U, 0U, 80U, 25U, "/APPS/SHELL.APP"};
    TerminalSessionRequest child_request = {0};
    copy_to_count = 0;
    assert(session_call(owner1, TERMINAL_SESSION_OPEN, &request) == 0);
    assert(request.id != 0U && process_get_info(request.pid, &info) == 0);
    assert(session_call(request.pid, TERMINAL_SESSION_SELF, &child_request) == 0);
    assert(child_request.id == request.id && child_request.pid == request.pid);
    assert(session_call(owner2, TERMINAL_SESSION_CLOSE, &request) == -1);
    assert(session_call(owner1, TERMINAL_SESSION_CLOSE, &request) == 0);
    assert(process_get_info(request.pid, &info) == -1);

    image_flags = PRISM_APP_FLAG_GUI;
    failed_child = next_pid;
    assert(session_call(owner1, TERMINAL_SESSION_OPEN, &request) == -1);
    assert(next_pid == failed_child);
    image_flags = PRISM_APP_FLAG_TERMINAL;
    fail_copy_to_at = 2;
    copy_to_count = 0;
    assert(session_call(owner1, TERMINAL_SESSION_OPEN, &request) == -1);
    assert(process_get_info(failed_child, &info) == -1);
    fail_copy_to_at = 0;
    assert(process_kill(owner1) == 0);
    assert(process_kill(owner2) == 0);
    assert(pmm_live_allocations == 0U);
    return 0;
}
