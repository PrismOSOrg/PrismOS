#include "filesystem/volume_context.h"

void volume_context_capture(volume_context_t* context) {
    blockdev_context_capture(&context->blockdev);
    fat32_context_capture(&context->fat32);
    partition_context_capture(&context->partitions);
}

void volume_context_restore(const volume_context_t* context) {
    blockdev_context_restore(&context->blockdev);
    fat32_context_restore(&context->fat32);
    partition_context_restore(&context->partitions);
}
