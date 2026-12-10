#include "platform/filesystem_service.h"

#include "filesystem/vfs.h"
#include "filesystem/volume_context.h"
#include "platform/filesystem_protocol.h"
#include "platform/process.h"

static int valid_path(const char* path) {
    for (uint32_t i = 0U; i < FILESYSTEM_PATH_MAX; i++) {
        unsigned char c = (unsigned char)path[i];
        if (c == 0U) return 1;
        if (c < 32U || c > 126U) return 0;
    }
    return 0;
}

static int list_entry(const vfs_entry_t* entry, void* context) {
    FilesystemRequest* request = context;
    if (entry->name[0] == '.' && (entry->name[1] == '\0'
        || (entry->name[1] == '.' && entry->name[2] == '\0'))) return 0;
    if (request->total >= request->offset && request->count < FILESYSTEM_ENTRIES_MAX) {
        FilesystemEntry* result = &request->entries[request->count++];
        uint32_t i = 0U;
        while (i + 1U < sizeof(result->name) && entry->name[i] != '\0') {
            result->name[i] = entry->name[i];
            i++;
        }
        result->name[i] = '\0';
        while (++i < sizeof(result->name)) result->name[i] = '\0';
        result->directory = entry->is_directory;
        result->size = entry->size;
    }
    request->total++;
    return 0;
}

int32_t filesystem_dispatch(uint32_t pid, uint32_t operation, uint32_t address) {
    FilesystemRequest request;
    char normalized[FILESYSTEM_PATH_MAX];
    volume_context_t previous, before;
    volume_context_t* context;
    int result = -1;
    if (process_copy_from(pid, &request, address, sizeof(request)) != 0
        || process_copy_to(pid, address, &request, sizeof(request)) != 0
        || request.cwd[0] != '/' || !valid_path(request.cwd) || !valid_path(request.path)
        || vfs_normalize_path(request.cwd, request.path, normalized, sizeof(normalized)) != 0)
        return -1;
    for (uint32_t i = 0U; i < sizeof(request.path); i++) {
        request.path[i] = normalized[i];
        if (normalized[i] == '\0') break;
    }
    context = process_volume_context(pid);
    if (context == 0) return -1;
    volume_context_capture(&previous);
    volume_context_restore(context);
    switch (operation) {
        case FILESYSTEM_NORMALIZE:
            result = 0;
            break;
        case FILESYSTEM_STAT: {
            int directory;
            result = vfs_path_is_dir(normalized, &directory);
            if (result == 0) request.directory = (uint32_t)directory;
            break;
        }
        case FILESYSTEM_LIST:
            request.count = request.total = 0U;
            result = vfs_list(normalized, list_entry, &request);
            break;
        case FILESYSTEM_READ:
            result = vfs_read_file_segment(normalized, request.offset, (char*)request.data,
                sizeof(request.data), &request.size, &request.total);
            break;
        case FILESYSTEM_TOUCH: result = vfs_touch(normalized); break;
        case FILESYSTEM_MKDIR: result = vfs_mkdir(normalized); break;
        case FILESYSTEM_REMOVE: result = vfs_rm(normalized); break;
        case FILESYSTEM_RMDIR: result = vfs_rmdir(normalized); break;
        case FILESYSTEM_WRITE:
        case FILESYSTEM_APPEND:
            if (request.size <= sizeof(request.data))
                result = vfs_write_file(normalized, (const char*)request.data,
                    request.size, operation == FILESYSTEM_APPEND);
            break;
        case FILESYSTEM_VOLUME_INFO:
            request.total = blockdev_drive_count();
            request.directory = blockdev_current_drive();
            request.size = 0U;
            (void)partition_manager_get_selected_index(&request.size);
            result = vfs_get_volume_label((char*)request.data, sizeof(request.data));
            break;
        case FILESYSTEM_SELECT_DRIVE:
            volume_context_capture(&before);
            if (blockdev_select_drive(request.offset) == 0
                && partition_manager_init() == 0 && vfs_init() == 0) result = 0;
            else volume_context_restore(&before);
            break;
        case FILESYSTEM_SELECT_PARTITION:
            volume_context_capture(&before);
            if (partition_manager_select(request.offset) == 0 && vfs_init() == 0) result = 0;
            else volume_context_restore(&before);
            break;
        case FILESYSTEM_LIST_PARTITIONS:
            request.count = partition_manager_count();
            if (request.count > 4U) break;
            result = 0;
            for (uint32_t i = 0U; i < request.count; i++) {
                partition_info_t partition;
                FilesystemPartition* output = &request.partitions[i];
                if (partition_manager_get(i, &partition) != 0) { result = -1; break; }
                output->slot = i + 1U;
                output->sectors = partition.sector_count;
                output->type = partition.type;
                output->valid = partition.valid;
                output->selected = partition.is_selected;
            }
            break;
        default: break;
    }
    volume_context_capture(context);
    volume_context_restore(&previous);
    if (result != 0) return -1;
    return process_copy_to(pid, address, &request, sizeof(request));
}
