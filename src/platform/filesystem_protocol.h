#ifndef PRISMOS_PLATFORM_FILESYSTEM_PROTOCOL_H
#define PRISMOS_PLATFORM_FILESYSTEM_PROTOCOL_H

#include <stdint.h>

#define FILESYSTEM_SYSCALL_NUMBER 7U
#define FILESYSTEM_PATH_MAX 128U
#define FILESYSTEM_DATA_MAX 256U
#define FILESYSTEM_ENTRIES_MAX 8U

enum {
    FILESYSTEM_NORMALIZE = 1,
    FILESYSTEM_STAT,
    FILESYSTEM_LIST,
    FILESYSTEM_READ,
    FILESYSTEM_TOUCH,
    FILESYSTEM_MKDIR,
    FILESYSTEM_REMOVE,
    FILESYSTEM_RMDIR,
    FILESYSTEM_WRITE,
    FILESYSTEM_APPEND,
    FILESYSTEM_VOLUME_INFO,
    FILESYSTEM_SELECT_DRIVE,
    FILESYSTEM_SELECT_PARTITION,
    FILESYSTEM_LIST_PARTITIONS
};

typedef struct {
    char name[13];
    uint8_t directory;
    uint32_t size;
} FilesystemEntry;

typedef struct {
    uint32_t slot, sectors;
    uint8_t type, valid, selected;
} FilesystemPartition;

typedef struct {
    char cwd[FILESYSTEM_PATH_MAX], path[FILESYSTEM_PATH_MAX];
    uint32_t offset, size, total, directory, count;
    FilesystemEntry entries[FILESYSTEM_ENTRIES_MAX];
    FilesystemPartition partitions[4];
    uint8_t data[FILESYSTEM_DATA_MAX];
} FilesystemRequest;

#endif
