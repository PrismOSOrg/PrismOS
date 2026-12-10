#include "platform/filesystem_protocol.h"
#include "platform/filesystem_service.h"
#include "filesystem/vfs.h"
#include "filesystem/volume_context.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static FilesystemRequest user;
static int copy_error, writes;
static uint32_t write_drive;
static volume_context_t active, contexts[2];
static char last_path[FILESYSTEM_PATH_MAX];

int process_copy_from(uint32_t pid, void* destination, uint32_t source, uint32_t size) {
    (void)pid; (void)source;
    if (size != sizeof(user)) return -1;
    memcpy(destination, &user, size);
    return 0;
}

int process_copy_to(uint32_t pid, uint32_t destination, const void* source, uint32_t size) {
    (void)pid; (void)destination;
    if (copy_error || size != sizeof(user)) return -1;
    memcpy(&user, source, size);
    return 0;
}

volume_context_t* process_volume_context(uint32_t pid) {
    return pid >= 1U && pid <= 2U ? &contexts[pid - 1U] : 0;
}
void volume_context_capture(volume_context_t* context) { *context = active; }
void volume_context_restore(const volume_context_t* context) { active = *context; }
uint32_t blockdev_drive_count(void) { return 2U; }
uint32_t blockdev_current_drive(void) { return active.blockdev.drive; }
int blockdev_select_drive(uint32_t drive) {
    if (drive >= 2U) return -1;
    active.blockdev.drive = drive;
    return 0;
}
int partition_manager_init(void) { return 0; }
uint32_t partition_manager_count(void) { return 0U; }
int partition_manager_get(uint32_t index, partition_info_t* info) {
    (void)index; (void)info;
    return -1;
}
int partition_manager_get_selected_index(uint32_t* index) { *index = 1U; return 0; }
int partition_manager_select(uint32_t index) { return index == 1U ? 0 : -1; }
int vfs_init(void) { return 0; }
int vfs_get_volume_label(char* label, uint32_t capacity) {
    if (capacity < 2U) return -1;
    strcpy(label, "V");
    return 0;
}

int vfs_normalize_path(const char* cwd, const char* path, char* out, uint32_t capacity) {
    int n = path[0] == '/' ? snprintf(out, capacity, "%s", path)
        : snprintf(out, capacity, "%s/%s", cwd, path);
    return n >= 0 && (uint32_t)n < capacity ? 0 : -1;
}

int vfs_path_is_dir(const char* path, int* directory) {
    (void)path;
    *directory = 1;
    return 0;
}

int vfs_list(const char* path, vfs_list_visitor_t visitor, void* context) {
    (void)path;
    for (uint32_t i = 0U; i < 10U; i++) {
        vfs_entry_t entry;
        memset(&entry, 0xAA, sizeof(entry));
        snprintf(entry.name, sizeof(entry.name), "F%u", i);
        entry.is_directory = 0U;
        entry.size = i;
        if (visitor(&entry, context) != 0) return -1;
    }
    return 0;
}

int vfs_read_file_segment(const char* path, uint32_t offset, char* data,
    uint32_t capacity, uint32_t* size, uint32_t* total) {
    (void)path; (void)offset; (void)data; (void)capacity; (void)size; (void)total;
    return -1;
}
int vfs_touch(const char* path) { (void)path; writes++; return 0; }
int vfs_mkdir(const char* path) { return vfs_touch(path); }
int vfs_rm(const char* path) { return vfs_touch(path); }
int vfs_rmdir(const char* path) { return vfs_touch(path); }
int vfs_write_file(const char* path, const char* text, uint32_t size, int append) {
    (void)text; (void)size; (void)append;
    snprintf(last_path, sizeof(last_path), "%s", path);
    write_drive = active.blockdev.drive;
    writes++;
    return 0;
}

int main(void) {
    strcpy(user.cwd, "/DATA");
    strcpy(user.path, "FILE.TXT");
    user.size = 3U;
    memcpy(user.data, "abc", 3U);
    assert(filesystem_dispatch(1U, FILESYSTEM_WRITE, 0U) == 0);
    assert(writes == 1 && strcmp(last_path, "/DATA/FILE.TXT") == 0);
    assert(strcmp(user.path, "/DATA/FILE.TXT") == 0);

    user.size = FILESYSTEM_DATA_MAX + 1U;
    assert(filesystem_dispatch(1U, FILESYSTEM_WRITE, 0U) == -1 && writes == 1);
    copy_error = 1;
    assert(filesystem_dispatch(1U, FILESYSTEM_TOUCH, 0U) == -1 && writes == 1);
    copy_error = 0;
    memset(user.path, 'A', sizeof(user.path));
    assert(filesystem_dispatch(1U, FILESYSTEM_TOUCH, 0U) == -1 && writes == 1);

    strcpy(user.path, "/");
    user.offset = 7U;
    assert(filesystem_dispatch(1U, FILESYSTEM_LIST, 0U) == 0);
    assert(user.count == 3U && user.total == 10U);
    assert(strcmp(user.entries[0].name, "F7") == 0);
    for (uint32_t i = 3U; i < sizeof(user.entries[0].name); i++) assert(user.entries[0].name[i] == 0);
    user.offset = 1U;
    assert(filesystem_dispatch(1U, FILESYSTEM_SELECT_DRIVE, 0U) == 0);
    assert(active.blockdev.drive == 0U && contexts[0].blockdev.drive == 1U);
    strcpy(user.path, "FILE.TXT");
    user.size = 3U;
    assert(filesystem_dispatch(1U, FILESYSTEM_WRITE, 0U) == 0 && write_drive == 1U);
    assert(filesystem_dispatch(2U, FILESYSTEM_WRITE, 0U) == 0 && write_drive == 0U);
    assert(active.blockdev.drive == 0U);
    user.offset = 9U;
    assert(filesystem_dispatch(1U, FILESYSTEM_SELECT_DRIVE, 0U) == -1);
    assert(contexts[0].blockdev.drive == 1U && active.blockdev.drive == 0U);
    return 0;
}
