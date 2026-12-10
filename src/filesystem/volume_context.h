#ifndef PRISMOS_FILESYSTEM_VOLUME_CONTEXT_H
#define PRISMOS_FILESYSTEM_VOLUME_CONTEXT_H

#include "filesystem/blockdev.h"
#include "filesystem/fat32/fat32.h"
#include "filesystem/partition_manager.h"

typedef struct {
    blockdev_context_t blockdev;
    fat32_context_t fat32;
    partition_context_t partitions;
} volume_context_t;

/* Context switches are serialized in kernel context and are not IRQ-safe. */
void volume_context_capture(volume_context_t* context);
void volume_context_restore(const volume_context_t* context);

#endif
