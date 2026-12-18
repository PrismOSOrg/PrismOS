#include <stdlib.h>

#include "memory/pmm.h"

static int pmm_fail_after = -1;
static unsigned int pmm_live_allocations;

void* pmm_alloc_pages_below(size_t count, uint64_t limit) {
    (void)limit;
    if (pmm_fail_after == 0) return 0;
    if (pmm_fail_after > 0) pmm_fail_after--;
    void* memory = malloc(count * 4096U);
    if (memory != 0) pmm_live_allocations++;
    return memory;
}

void pmm_free_pages(void* memory, size_t count) {
    (void)count;
    if (memory != 0) {
        pmm_live_allocations--;
        free(memory);
    }
}

void pmm_free_page(void* memory) {
    pmm_free_pages(memory, 1U);
}
