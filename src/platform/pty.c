#include "platform/pty.h"

#include "debug/log.h"
#include "memory/paging.h"
#include "memory/pmm.h"
#include "platform/process.h"

#define PTY_PAGE_SIZE 4096U
#define PTY_PAGES ((sizeof(Pty) + PTY_PAGE_SIZE - 1U) / PTY_PAGE_SIZE)

typedef struct {
    uint8_t bytes[PTY_BUFFER_CAPACITY];
    uint32_t head, count;
} PtyQueue;

typedef struct Pty {
    uint32_t id, master_pid, slave_pid;
    PtySize size;
    PtyQueue to_master, to_slave;
    struct Pty* next;
} Pty;

static Pty* ptys;
static uint32_t next_id = 1U;

static Pty* find_pty(uint32_t id) {
    if (id == 0U) return 0;
    for (Pty* pty = ptys; pty != 0; pty = pty->next) {
        if (pty->id == id) return pty;
    }
    return 0;
}

static int live_process(uint32_t pid) {
    ProcessInfo info;
    return pid != 0U && process_get_info(pid, &info) == 0
        && (info.state == PROCESS_READY || info.state == PROCESS_RUNNING);
}

int pty_create(uint32_t master_pid, uint32_t slave_pid, uint16_t columns,
    uint16_t rows, uint32_t* id) {
    Pty* pty;
    if (id == 0 || columns == 0U || rows == 0U || master_pid == slave_pid
        || !live_process(master_pid) || !live_process(slave_pid)) return PTY_ERROR;
    pty = pmm_alloc_pages_below(PTY_PAGES, PAGING_KERNEL_IDENTITY_LIMIT);
    if (pty == 0) {
        ERROR_LOG("PTY allocation failed");
        return PTY_ERROR;
    }
    if (next_id == 0U) next_id = 1U;
    uint32_t first_id = next_id;
    while (find_pty(next_id) != 0) {
        if (++next_id == 0U) next_id = 1U;
        if (next_id == first_id) {
            ERROR_LOG("PTY identifier space exhausted");
            pmm_free_pages(pty, PTY_PAGES);
            return PTY_ERROR;
        }
    }
    *pty = (Pty){0};
    pty->id = next_id++;
    pty->master_pid = master_pid;
    pty->slave_pid = slave_pid;
    pty->size = (PtySize){columns, rows, 1U};
    pty->next = ptys;
    ptys = pty;
    *id = pty->id;
    return 0;
}

static int read_queue(uint32_t id, uint32_t pid, uint8_t* output, uint32_t capacity, int consume) {
    Pty* pty = find_pty(id);
    PtyQueue* queue;
    uint32_t count;
    int peer_open;
    if (pty == 0 || pid == 0U || (output == 0 && capacity != 0U)) return PTY_ERROR;
    if (pid == pty->master_pid) {
        queue = &pty->to_master;
        peer_open = pty->slave_pid != 0U;
    } else if (pid == pty->slave_pid) {
        queue = &pty->to_slave;
        peer_open = pty->master_pid != 0U;
    } else return PTY_ERROR;
    if (capacity == 0U) return 0;
    if (queue->count == 0U) return peer_open ? 0 : PTY_HANGUP;
    count = capacity < queue->count ? capacity : queue->count;
    for (uint32_t i = 0U; i < count; i++)
        output[i] = queue->bytes[(queue->head + i) % PTY_BUFFER_CAPACITY];
    if (consume) {
        queue->head = (queue->head + count) % PTY_BUFFER_CAPACITY;
        queue->count -= count;
    }
    return (int)count;
}

int pty_read(uint32_t id, uint32_t pid, uint8_t* output, uint32_t capacity) {
    return read_queue(id, pid, output, capacity, 1);
}

int pty_peek(uint32_t id, uint32_t pid, uint8_t* output, uint32_t capacity) {
    return read_queue(id, pid, output, capacity, 0);
}

int pty_write(uint32_t id, uint32_t pid, const uint8_t* input, uint32_t length) {
    Pty* pty = find_pty(id);
    PtyQueue* queue;
    uint32_t count;
    int peer_open;
    if (pty == 0 || pid == 0U || (input == 0 && length != 0U)) return PTY_ERROR;
    if (pid == pty->master_pid) {
        queue = &pty->to_slave;
        peer_open = pty->slave_pid != 0U;
    } else if (pid == pty->slave_pid) {
        queue = &pty->to_master;
        peer_open = pty->master_pid != 0U;
    } else return PTY_ERROR;
    if (length == 0U) return 0;
    if (!peer_open) return PTY_HANGUP;
    count = PTY_BUFFER_CAPACITY - queue->count;
    if (count > length) count = length;
    for (uint32_t i = 0U; i < count; i++)
        queue->bytes[(queue->head + queue->count + i) % PTY_BUFFER_CAPACITY] = input[i];
    queue->count += count;
    return (int)count;
}

int pty_get_size(uint32_t id, uint32_t pid, PtySize* size) {
    Pty* pty = find_pty(id);
    if (pty == 0 || pid == 0U || size == 0
        || (pid != pty->master_pid && pid != pty->slave_pid)) return PTY_ERROR;
    *size = pty->size;
    return 0;
}

int pty_resize(uint32_t id, uint32_t pid, uint16_t columns, uint16_t rows) {
    Pty* pty = find_pty(id);
    if (pty == 0 || pid == 0U || pid != pty->master_pid
        || columns == 0U || rows == 0U) return PTY_ERROR;
    if (pty->size.columns != columns || pty->size.rows != rows) {
        pty->size.columns = columns;
        pty->size.rows = rows;
        if (++pty->size.generation == 0U) pty->size.generation++;
    }
    return 0;
}

int pty_endpoint_open(uint32_t id, uint32_t pid) {
    Pty* pty = find_pty(id);
    return pty != 0 && pid != 0U && (pid == pty->master_pid || pid == pty->slave_pid);
}

int pty_close(uint32_t id, uint32_t pid) {
    Pty* pty = find_pty(id);
    if (pty == 0 || pid == 0U) return PTY_ERROR;
    if (pid == pty->master_pid) {
        pty->master_pid = 0U;
        pty->to_master.count = 0U;
    } else if (pid == pty->slave_pid) {
        pty->slave_pid = 0U;
        pty->to_slave.count = 0U;
    } else return PTY_ERROR;
    if (pty->master_pid == 0U && pty->slave_pid == 0U) {
        Pty** link = &ptys;
        while (*link != pty) link = &(*link)->next;
        *link = pty->next;
        pmm_free_pages(pty, PTY_PAGES);
    }
    return 0;
}

void pty_close_process(uint32_t pid) {
    if (pid == 0U) return;
    for (Pty* pty = ptys; pty != 0;) {
        Pty* next = pty->next;
        if (pty->master_pid == pid || pty->slave_pid == pid)
            (void)pty_close(pty->id, pid);
        pty = next;
    }
}
