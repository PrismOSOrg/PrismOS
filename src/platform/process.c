#include "platform/process.h"
#include "platform/pty.h"
#include "platform/terminal_session.h"

#include "debug/log.h"
#include "memory/paging.h"
#include "memory/pmm.h"
#include "platform/user_mode.h"
#include "platform/io.h"

#define PAGE_SIZE 4096U
#define PROCESS_IMAGE_MAX (64U * 1024U)
#define PROCESS_USER_STACK_PAGES 4U
#define PROCESS_KERNEL_STACK_PAGES 2U
#define PROCESS_PHYSICAL_LIMIT 0x04000000ULL
#define PROCESS_STACK_BASE (PROCESS_DATA_ADDRESS + PAGE_SIZE)

typedef struct {
    ProcessInfo info;
    paging_user_space_t space;
    user_mode_context_t mode;
    volume_context_t volume;
    void* image;
    void* data;
    void* user_stack;
    void* kernel_stack;
    void* heap[PROCESS_HEAP_MAX_PAGES];
    uint32_t heap_pages;
    uint32_t image_pages;
    uint32_t entry;
    uint8_t has_space;
} Process;

static Process processes[PROCESS_MAX];
static uint32_t next_pid = 1U;
static uint32_t schedule_cursor;
static int expected_test_fault;
static ProcessServiceHandler service_handler;

extern uint8_t __user_vm_start;
extern uint8_t __user_vm_end;
extern uint8_t __user_vm_load_start;

static void zero_bytes(void* memory, uint32_t size) {
    uint8_t* bytes = (uint8_t*)memory;
    for (uint32_t i = 0U; i < size; i++) bytes[i] = 0U;
}

static void release_resources(Process* process) {
    if (process->has_space != 0U) paging_user_space_destroy(&process->space);
    if (process->image != 0) pmm_free_pages(process->image, process->image_pages);
    if (process->data != 0) pmm_free_page(process->data);
    if (process->user_stack != 0) pmm_free_pages(process->user_stack, PROCESS_USER_STACK_PAGES);
    if (process->kernel_stack != 0) pmm_free_pages(process->kernel_stack, PROCESS_KERNEL_STACK_PAGES);
    for (uint32_t i = 0U; i < process->heap_pages; i++) pmm_free_page(process->heap[i]);
    process->heap_pages = 0U;
    process->has_space = 0U;
    process->image = 0;
    process->data = 0;
    process->user_stack = 0;
    process->kernel_stack = 0;
}

static Process* find_process(uint32_t pid) {
    for (uint32_t i = 0U; i < PROCESS_MAX; i++) {
        if (processes[i].info.state != PROCESS_FREE && processes[i].info.pid == pid) return &processes[i];
    }
    return 0;
}

int process_create(const uint8_t* image, uint32_t size, uint32_t entry_offset, uint32_t* pid) {
    Process* process = 0;
    uint32_t code_start = (uint32_t)(uintptr_t)&__user_vm_start;
    uint32_t code_end = (uint32_t)(uintptr_t)&__user_vm_end;
    uint32_t code_load = (uint32_t)(uintptr_t)&__user_vm_load_start;
    uint32_t pages;

    if (image == 0 || pid == 0 || size == 0U || size > PROCESS_IMAGE_MAX
        || entry_offset >= size || !user_mode_isolation_available()
        || code_start != PAGING_USER_BASE || code_end <= code_start
        || (code_end & (PAGE_SIZE - 1U)) != 0U) {
        ERROR_LOG("process creation rejected invalid image or unavailable isolation");
        return -1;
    }
    pages = (size + PAGE_SIZE - 1U) / PAGE_SIZE;
    if (code_end > PROCESS_IMAGE_ADDRESS
        || pages > (PROCESS_HEAP_ADDRESS - PROCESS_IMAGE_ADDRESS) / PAGE_SIZE) {
        ERROR_LOG("process image exceeds the user address space");
        return -1;
    }
    for (uint32_t i = 0U; i < PROCESS_MAX; i++) {
        if (processes[i].info.state == PROCESS_FREE) {
            process = &processes[i];
            break;
        }
    }
    if (process == 0) {
        ERROR_LOG("process limit reached");
        return -1;
    }
    zero_bytes(process, sizeof(*process));
    volume_context_capture(&process->volume);
    process->image_pages = pages;
    process->image = pmm_alloc_pages_below(pages, PROCESS_PHYSICAL_LIMIT);
    process->data = pmm_alloc_pages_below(1U, PROCESS_PHYSICAL_LIMIT);
    process->user_stack = pmm_alloc_pages_below(PROCESS_USER_STACK_PAGES, PROCESS_PHYSICAL_LIMIT);
    process->kernel_stack = pmm_alloc_pages_below(PROCESS_KERNEL_STACK_PAGES, PROCESS_PHYSICAL_LIMIT);
    if (process->image == 0 || process->data == 0 || process->user_stack == 0
        || process->kernel_stack == 0 || paging_user_space_create(&process->space) != 0) {
        ERROR_LOG("process allocation failed");
        release_resources(process);
        return -1;
    }
    process->has_space = 1U;
    zero_bytes(process->image, pages * PAGE_SIZE);
    zero_bytes(process->data, PAGE_SIZE);
    zero_bytes(process->user_stack, PROCESS_USER_STACK_PAGES * PAGE_SIZE);
    zero_bytes(process->kernel_stack, PROCESS_KERNEL_STACK_PAGES * PAGE_SIZE);
    for (uint32_t i = 0U; i < size; i++) ((uint8_t*)process->image)[i] = image[i];

    for (uint32_t offset = 0U; offset < code_end - code_start; offset += PAGE_SIZE) {
        if (paging_user_space_map(&process->space, code_start + offset, code_load + offset, 0U) != 0) goto map_failed;
    }
    for (uint32_t i = 0U; i < pages; i++) {
        if (paging_user_space_map(&process->space, PROCESS_IMAGE_ADDRESS + i * PAGE_SIZE,
                (uint32_t)(uintptr_t)process->image + i * PAGE_SIZE, 0U) != 0) goto map_failed;
    }
    if (paging_user_space_map(&process->space, PROCESS_DATA_ADDRESS,
            (uint32_t)(uintptr_t)process->data, PAGING_FLAG_READ_WRITE) != 0) goto map_failed;
    for (uint32_t i = 0U; i < PROCESS_USER_STACK_PAGES; i++) {
        if (paging_user_space_map(&process->space, PROCESS_STACK_BASE + i * PAGE_SIZE,
                (uint32_t)(uintptr_t)process->user_stack + i * PAGE_SIZE, PAGING_FLAG_READ_WRITE) != 0) goto map_failed;
    }
    for (;;) {
        if (next_pid >= PROCESS_PID_LIMIT) next_pid = 1U;
        if (find_process(next_pid) == 0) break;
        next_pid++;
    }
    process->info.pid = next_pid++;
    process->info.state = PROCESS_READY;
    process->entry = PROCESS_IMAGE_ADDRESS + entry_offset;
    process->mode.process_enabled = 1U;
    process->mode.process_id = process->info.pid;
    *pid = process->info.pid;
    return 0;

map_failed:
    ERROR_LOG("process address-space mapping failed");
    release_resources(process);
    return -1;
}

int process_get_info(uint32_t pid, ProcessInfo* info) {
    Process* process = find_process(pid);
    if (process == 0 || info == 0) return -1;
    *info = process->info;
    return 0;
}

int process_get_info_at(uint32_t index, ProcessInfo* info) {
    if (index >= PROCESS_MAX || info == 0 || processes[index].info.state == PROCESS_FREE) return -1;
    *info = processes[index].info;
    return 0;
}

void process_set_service_handler(ProcessServiceHandler handler) {
    service_handler = handler;
}

int32_t process_dispatch_service(uint32_t pid, uint32_t operation, uint32_t argument1, uint32_t argument2) {
    if (service_handler == 0) return -1;
    return service_handler(pid, operation, argument1, argument2);
}

int process_copy_from(uint32_t pid, void* destination, uint32_t source, uint32_t length) {
    Process* process = find_process(pid);
    if (process == 0 || process->info.state != PROCESS_RUNNING) return -1;
    return paging_user_space_copy_from(&process->space, destination, source, length);
}

int process_copy_to(uint32_t pid, uint32_t destination, const void* source, uint32_t length) {
    Process* process = find_process(pid);
    if (process == 0 || process->info.state != PROCESS_RUNNING) return -1;
    return paging_user_space_copy_to(&process->space, destination, source, length);
}

int process_heap_expand(uint32_t pid, uint32_t pages) {
    Process* process = find_process(pid);
    uint32_t previous;
    if (process == 0 || process->info.state != PROCESS_RUNNING
        || pages > PROCESS_HEAP_MAX_PAGES || pages < process->heap_pages) return -1;
    previous = process->heap_pages;
    while (process->heap_pages < pages) {
        void* page = pmm_alloc_pages_below(1U, PROCESS_PHYSICAL_LIMIT);
        if (page == 0) goto rollback;
        zero_bytes(page, PAGE_SIZE);
        if (paging_user_space_map(&process->space,
                PROCESS_HEAP_ADDRESS + process->heap_pages * PAGE_SIZE,
                (uint32_t)(uintptr_t)page, PAGING_FLAG_READ_WRITE) != 0) {
            pmm_free_page(page);
            goto rollback;
        }
        process->heap[process->heap_pages++] = page;
    }
    return 0;

rollback:
    while (process->heap_pages > previous) {
        uint32_t index = process->heap_pages - 1U;
        if (paging_user_space_unmap(&process->space, PROCESS_HEAP_ADDRESS + index * PAGE_SIZE) != 0) {
            ERROR_LOG("could not roll back process heap mapping");
            return -1;
        }
        pmm_free_page(process->heap[index]);
        process->heap[index] = 0;
        process->heap_pages--;
    }
    return -1;
}

volume_context_t* process_volume_context(uint32_t pid) {
    Process* process = find_process(pid);
    return process != 0 && process->info.state == PROCESS_RUNNING ? &process->volume : 0;
}

int process_kill(uint32_t pid) {
    Process* process = find_process(pid);
    if (process == 0 || process->info.state == PROCESS_RUNNING) return -1;
    if (terminal_session_close_owner(pid) != 0) {
        ERROR_LOG("could not close owned terminal sessions");
        return -1;
    }
    pty_close_process(pid);
    release_resources(process);
    zero_bytes(process, sizeof(*process));
    return 0;
}

int process_schedule(void) {
    for (uint32_t i = 0U; i < PROCESS_MAX; i++) {
        Process* process = &processes[schedule_cursor];
        int status;
        uint32_t previous_cr0;
        schedule_cursor = (schedule_cursor + 1U) % PROCESS_MAX;
        if (process->info.state != PROCESS_READY) continue;
        if (paging_user_space_activate(&process->space) != 0) {
            ERROR_LOG("process address space activation failed");
            if (terminal_session_close_owner(process->info.pid) != 0)
                ERROR_LOG("could not close owned terminal sessions");
            pty_close_process(process->info.pid);
            release_resources(process);
            process->info.exit_status = -1;
            process->info.state = PROCESS_EXITED;
            return -1;
        }
        process->info.state = PROCESS_RUNNING;
        previous_cr0 = read_cr0();
        write_cr0(previous_cr0 | 0x08U);
        if (process->mode.suspended != 0U) {
            status = user_mode_resume(&process->mode, &process->space,
                (uint32_t)(uintptr_t)process->kernel_stack + PROCESS_KERNEL_STACK_PAGES * PAGE_SIZE);
        } else {
            status = user_mode_enter(&process->mode, &process->space, process->entry,
                PROCESS_STACK_BASE + PROCESS_USER_STACK_PAGES * PAGE_SIZE - 16U,
                (uint32_t)(uintptr_t)process->kernel_stack + PROCESS_KERNEL_STACK_PAGES * PAGE_SIZE);
        }
        write_cr0(previous_cr0);
        paging_kernel_space_activate();
        if (process->mode.suspended != 0U) {
            process->info.state = PROCESS_READY;
        } else {
            if (status == -2 && !expected_test_fault) {
                ERROR_LOG("process terminated after a user-mode exception");
            }
            if (terminal_session_close_owner(process->info.pid) != 0)
                ERROR_LOG("could not close owned terminal sessions");
            pty_close_process(process->info.pid);
            release_resources(process);
            process->info.exit_status = status;
            process->info.state = PROCESS_EXITED;
        }
        return 1;
    }
    return 0;
}

int process_self_test(void) {
    static const uint8_t counter[] = {
        0xA1U, 0x00U, 0xB0U, 0x3FU, 0x40U, 0x40U,
        0xA3U, 0x00U, 0xB0U, 0x3FU, 0x40U, 0xEBU, 0xF3U
    };
    static const uint8_t exit_program[] = {
        0xB8U, 1U, 0U, 0U, 0U, 0xBBU, 42U, 0U, 0U, 0U, 0xCDU, 0x80U
    };
    static const uint8_t fault_program[] = {0xA1U, 0U, 0U, 0x10U, 0U};
    static const uint8_t floating_point_program[] = {0xD9U, 0xEEU};
    static const uint8_t yield_program[] = {
        0xB8U, 2U, 0U, 0U, 0U, 0xCDU, 0x80U,
        0xB8U, 1U, 0U, 0U, 0U, 0xBBU, 43U, 0U, 0U, 0U, 0xCDU, 0x80U
    };
    static const uint8_t pty_writer[] = {
        0xB8U, TERMINAL_SESSION_SYSCALL_NUMBER, 0U, 0U, 0U,
        0xBBU, TERMINAL_SESSION_SELF, 0U, 0U, 0U,
        0xB9U, 0x80U, 0xB0U, 0x3FU, 0x40U, 0xCDU, 0x80U,
        0xA1U, 0x80U, 0xB0U, 0x3FU, 0x40U,
        0xA3U, 0U, 0xB0U, 0x3FU, 0x40U,
        0xB8U, PTY_SYSCALL_NUMBER, 0U, 0U, 0U, 0xBBU, PTY_OP_WRITE, 0U, 0U, 0U,
        0xB9U, 0U, 0xB0U, 0x3FU, 0x40U, 0xCDU, 0x80U,
        0x89U, 0xC3U, 0xB8U, 1U, 0U, 0U, 0U, 0xCDU, 0x80U
    };
    static const uint8_t heap_program[] = {
        0xB8U, PROCESS_HEAP_SYSCALL_NUMBER, 0U, 0U, 0U, 0xBBU, 2U, 0U, 0U, 0U, 0xCDU, 0x80U,
        0xC7U, 0x05U, 0U, 0U, 0x20U, 0x40U, 0x78U, 0x56U, 0x34U, 0x12U,
        0xC7U, 0x05U, 0U, 0x10U, 0x20U, 0x40U, 0xF0U, 0xDEU, 0xBCU, 0x9AU,
        0xB8U, 2U, 0U, 0U, 0U, 0xCDU, 0x80U,
        0xB8U, 1U, 0U, 0U, 0U, 0xBBU, 44U, 0U, 0U, 0U, 0xCDU, 0x80U
    };
    static const uint8_t heap_invalid[] = {
        0xB8U, PROCESS_HEAP_SYSCALL_NUMBER, 0U, 0U, 0U, 0xBBU, 1U, 1U, 0U, 0U, 0xCDU, 0x80U,
        0x89U, 0xC3U, 0xB8U, 1U, 0U, 0U, 0U, 0xCDU, 0x80U
    };
    uint32_t a = 0U, b = 0U, value, pty_id;
    uint32_t free_pages = pmm_get_stats()->free_pages;
    Process* first;
    Process* second;
    ProcessInfo info;
    PtyRequest* request;
    uint8_t received[2];
    int result = -1;

    if (process_create(counter, sizeof(counter), 0U, &a) != 0
        || process_create(counter, sizeof(counter), 0U, &b) != 0) goto done;
    first = find_process(a);
    second = find_process(b);
    if (process_schedule() != 1 || first->info.state != PROCESS_READY
        || *(uint32_t*)first->data == 0U || *(uint32_t*)second->data != 0U) goto done;
    value = *(uint32_t*)first->data;
    if (process_schedule() != 1 || *(uint32_t*)second->data == 0U
        || *(uint32_t*)first->data != value) goto done;
    if (process_schedule() != 1 || *(uint32_t*)first->data <= value) goto done;
    if (process_kill(a) != 0 || process_kill(b) != 0) goto done;
    a = 0U; b = 0U;
    if (process_create(exit_program, sizeof(exit_program), 0U, &a) != 0
        || process_schedule() != 1 || process_get_info(a, &info) != 0
        || info.state != PROCESS_EXITED || info.exit_status != 42) goto done;
    if (process_kill(a) != 0) goto done;
    a = 0U;
    if (process_create(yield_program, sizeof(yield_program), 0U, &a) != 0
        || process_schedule() != 1 || process_get_info(a, &info) != 0
        || info.state != PROCESS_READY || process_schedule() != 1
        || process_get_info(a, &info) != 0 || info.state != PROCESS_EXITED
        || info.exit_status != 43 || process_kill(a) != 0) goto done;
    a = 0U;
    expected_test_fault = 1;
    if (process_create(fault_program, sizeof(fault_program), 0U, &a) != 0
        || process_schedule() != 1 || process_get_info(a, &info) != 0
        || info.state != PROCESS_EXITED || info.exit_status != -2) goto done;
    if (process_kill(a) != 0) goto done;
    a = 0U;
    if (process_create(floating_point_program, sizeof(floating_point_program), 0U, &a) != 0
        || process_schedule() != 1 || process_get_info(a, &info) != 0
        || info.state != PROCESS_EXITED || info.exit_status != -2) goto done;
    if (process_kill(a) != 0) goto done;
    a = 0U;
    expected_test_fault = 0;
    if (process_create(counter, sizeof(counter), 0U, &b) != 0
        || terminal_session_open(b, pty_writer, sizeof(pty_writer), 0U,
            80U, 25U, &pty_id, &a) != 0) goto done;
    first = find_process(a);
    request = (PtyRequest*)first->data;
    *request = (PtyRequest){0U, PROCESS_DATA_ADDRESS + 64U, 2U, 0U, 0U};
    ((uint8_t*)first->data)[64] = 'O';
    ((uint8_t*)first->data)[65] = 'K';
    for (uint32_t attempt = 0U; attempt < PROCESS_MAX && first->info.state != PROCESS_EXITED; attempt++) {
        if (process_schedule() != 1) goto done;
    }
    if (process_get_info(a, &info) != 0 || info.state != PROCESS_EXITED || info.exit_status != 2
        || pty_read(pty_id, b, received, sizeof(received)) != 2
        || received[0] != 'O' || received[1] != 'K'
        || pty_read(pty_id, b, received, sizeof(received)) != PTY_HANGUP) goto done;
    if (terminal_session_close(b, pty_id) != 0) goto done;
    a = 0U;
    if (terminal_session_open(b, counter, sizeof(counter), 0U, 80U, 25U, &pty_id, &a) != 0
        || process_kill(b) != 0 || process_get_info(a, &info) == 0) goto done;
    a = 0U; b = 0U;
    if (process_create(heap_program, sizeof(heap_program), 0U, &a) != 0
        || process_create(heap_program, sizeof(heap_program), 0U, &b) != 0
        || process_schedule() != 1 || process_schedule() != 1) goto done;
    first = find_process(a);
    second = find_process(b);
    if (first->info.state != PROCESS_READY || second->info.state != PROCESS_READY
        || first->heap_pages != 2U || second->heap_pages != 2U
        || first->heap[0] == second->heap[0]
        || *(uint32_t*)first->heap[0] != 0x12345678U || *(uint32_t*)first->heap[1] != 0x9ABCDEF0U
        || *(uint32_t*)second->heap[0] != 0x12345678U || *(uint32_t*)second->heap[1] != 0x9ABCDEF0U)
        goto done;
    *(uint32_t*)first->heap[0] = 0U;
    if (*(uint32_t*)second->heap[0] != 0x12345678U
        || process_kill(a) != 0 || process_kill(b) != 0) goto done;
    a = 0U; b = 0U;
    if (process_create(heap_invalid, sizeof(heap_invalid), 0U, &a) != 0
        || process_schedule() != 1 || process_get_info(a, &info) != 0
        || info.state != PROCESS_EXITED || info.exit_status != -1) goto done;
    result = 0;
done:
    expected_test_fault = 0;
    if (a != 0U && find_process(a) != 0) (void)process_kill(a);
    if (b != 0U && find_process(b) != 0) (void)process_kill(b);
    if (pmm_get_stats()->free_pages != free_pages) return -1;
    return result;
}
