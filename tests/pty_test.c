#include <assert.h>
#include <stdint.h>
#include <string.h>

#include "platform/process.h"
#include "platform/pty.h"
#include "host_pmm_stub.h"

void log_write(const char* level, const char* file, int line, const char* message) {
    (void)level; (void)file; (void)line; (void)message;
}

static uint8_t user_memory[4][2048];

int process_get_info(uint32_t pid, ProcessInfo* info) {
    if (pid == 0U || pid > 4U || info == 0) return -1;
    *info = (ProcessInfo){pid, PROCESS_READY, 0};
    return 0;
}

int process_copy_from(uint32_t pid, void* destination, uint32_t source, uint32_t length) {
    if (pid == 0U || pid > 4U || source > 2048U || length > 2048U - source) return -1;
    memcpy(destination, &user_memory[pid - 1U][source], length);
    return 0;
}

int process_copy_to(uint32_t pid, uint32_t destination, const void* source, uint32_t length) {
    if (pid == 0U || pid > 4U || destination > 2048U || length > 2048U - destination) return -1;
    memcpy(&user_memory[pid - 1U][destination], source, length);
    return 0;
}

static int call(uint32_t pid, uint32_t operation, const PtyRequest* request) {
    memcpy(&user_memory[pid - 1U][0], request, sizeof(*request));
    return pty_dispatch(pid, operation, 0U);
}

int main(void) {
    uint32_t first, second, reused, occupied[12], unavailable;
    uint8_t input[PTY_BUFFER_CAPACITY + 10U], output[PTY_BUFFER_CAPACITY + 10U];
    PtySize size;
    for (uint32_t i = 0U; i < sizeof(input); i++) input[i] = (uint8_t)i;

    assert(pty_create(1U, 1U, 80U, 25U, &first) == PTY_ERROR);
    assert(pty_create(1U, 5U, 80U, 25U, &first) == PTY_ERROR);
    assert(pty_create(1U, 2U, 0U, 25U, &first) == PTY_ERROR);
    assert(pty_create(1U, 2U, 80U, 25U, &first) == 0);
    assert(pty_create(3U, 4U, 100U, 30U, &second) == 0 && first != second);

    assert(pty_write(first, 1U, input, sizeof(input)) == (int)PTY_BUFFER_CAPACITY);
    assert(pty_write(first, 1U, input, 1U) == 0);
    assert(pty_read(second, 4U, output, sizeof(output)) == 0);
    assert(pty_read(first, 3U, output, sizeof(output)) == PTY_ERROR);
    assert(pty_read(first, 2U, output, 700U) == 700);
    assert(memcmp(input, output, 700U) == 0);
    assert(pty_write(first, 1U, input + PTY_BUFFER_CAPACITY, 10U) == 10);
    assert(pty_read(first, 2U, output, sizeof(output)) == (int)(PTY_BUFFER_CAPACITY - 690U));
    assert(memcmp(output, input + 700U, PTY_BUFFER_CAPACITY - 700U) == 0);
    assert(memcmp(output + PTY_BUFFER_CAPACITY - 700U, input + PTY_BUFFER_CAPACITY, 10U) == 0);

    assert(pty_write(first, 2U, (const uint8_t*)"reply", 5U) == 5);
    assert(pty_write(second, 3U, (const uint8_t*)"other", 5U) == 5);
    assert(pty_read(first, 1U, output, sizeof(output)) == 5);
    assert(memcmp(output, "reply", 5U) == 0);
    assert(pty_read(second, 4U, output, sizeof(output)) == 5);
    assert(memcmp(output, "other", 5U) == 0);
    assert(pty_get_size(first, 2U, &size) == 0 && size.columns == 80U && size.rows == 25U);
    assert(pty_resize(first, 2U, 120U, 40U) == PTY_ERROR);
    assert(pty_resize(first, 1U, 120U, 40U) == 0);
    assert(pty_get_size(first, 2U, &size) == 0 && size.columns == 120U
        && size.rows == 40U && size.generation == 2U);
    assert(pty_resize(first, 1U, 120U, 40U) == 0);
    assert(pty_get_size(first, 2U, &size) == 0 && size.generation == 2U);
    assert(pty_get_size(second, 4U, &size) == 0 && size.columns == 100U && size.rows == 30U);
    for (uint32_t i = 0U; i < 12U; i++)
        assert(pty_create(1U, 2U, 80U, 25U, &occupied[i]) == 0);
    pmm_fail_after = 0;
    assert(pty_create(1U, 2U, 80U, 25U, &unavailable) == PTY_ERROR);
    pmm_fail_after = -1;
    for (uint32_t i = 0U; i < 12U; i++)
        assert(pty_close(occupied[i], 1U) == 0 && pty_close(occupied[i], 2U) == 0);

    assert(pty_write(first, 2U, (const uint8_t*)"tail", 4U) == 4);
    pty_close_process(2U);
    assert(pty_write(first, 1U, input, 1U) == PTY_HANGUP);
    assert(pty_read(first, 1U, output, sizeof(output)) == 4);
    assert(memcmp(output, "tail", 4U) == 0);
    assert(pty_read(first, 1U, output, sizeof(output)) == PTY_HANGUP);
    assert(pty_close(first, 2U) == PTY_ERROR);
    assert(pty_close(first, 1U) == 0);
    assert(pty_create(1U, 2U, 80U, 25U, &reused) == 0 && reused != first);
    assert(pty_read(first, 1U, output, sizeof(output)) == PTY_ERROR);
    pty_close_process(1U);
    pty_close_process(2U);
    assert(pty_close(second, 3U) == 0);
    assert(pty_close(second, 4U) == 0);

    assert(pty_create(1U, 2U, 80U, 25U, &first) == 0);
    PtyRequest request = {first, 2047U, 4U, 0U, 0U};
    assert(pty_write(first, 2U, (const uint8_t*)"data", 4U) == 4);
    assert(call(1U, PTY_OP_READ, &request) == PTY_ERROR);
    request.address = 100U;
    assert(call(3U, PTY_OP_READ, &request) == PTY_ERROR);
    assert(call(1U, PTY_OP_READ, &request) == 4);
    assert(memcmp(&user_memory[0][100], "data", 4U) == 0);
    request.address = 2047U;
    assert(call(1U, PTY_OP_WRITE, &request) == PTY_ERROR);
    assert(pty_read(first, 2U, output, sizeof(output)) == 0);
    request.address = 100U;
    memcpy(&user_memory[0][100], input, 300U);
    request.length = 300U;
    assert(call(1U, PTY_OP_WRITE, &request) == 256);
    assert(pty_read(first, 2U, output, sizeof(output)) == 256);
    assert(memcmp(output, input, 256U) == 0);
    assert(call(2U, PTY_OP_GET_SIZE, &request) == 0);
    memcpy(&size, &user_memory[1][100], sizeof(size));
    assert(size.columns == 80U && size.rows == 25U);
    request.columns = 132U;
    request.rows = 40U;
    assert(call(2U, PTY_OP_RESIZE, &request) == PTY_ERROR);
    assert(call(1U, PTY_OP_RESIZE, &request) == 0);
    assert(call(1U, PTY_OP_CLOSE, &request) == 0);
    assert(call(2U, PTY_OP_READ, &request) == PTY_HANGUP);
    assert(call(2U, PTY_OP_CLOSE, &request) == 0);
    assert(pmm_live_allocations == 0U);
    return 0;
}
