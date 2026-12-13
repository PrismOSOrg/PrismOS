#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "filesystem/blockdev.h"
#include "filesystem/fat32/fat32.h"

#define SECTORS 128U

static uint8_t disk[SECTORS][BLOCKDEV_SECTOR_SIZE];
static uint32_t fail_sector = UINT32_MAX, skips;
static int late_error;

uint32_t blockdev_sector_count(void) { return SECTORS; }

int blockdev_read_sector(uint32_t sector, void* out) {
    if (sector >= SECTORS) return -1;
    memcpy(out, disk[sector], BLOCKDEV_SECTOR_SIZE);
    return 0;
}

int blockdev_write_sector(uint32_t sector, const void* data) {
    if (sector >= SECTORS) return -1;
    if (sector == fail_sector && skips-- == 0U) {
        fail_sector = UINT32_MAX;
        if (late_error) memcpy(disk[sector], data, BLOCKDEV_SECTOR_SIZE);
        return -1;
    }
    memcpy(disk[sector], data, BLOCKDEV_SECTOR_SIZE);
    return 0;
}

void log_write(const char* level, const char* file, int line, const char* message) {
    (void)level;
    (void)file;
    (void)line;
    (void)message;
}

static void setup(void) {
    uint8_t* bpb = disk[0];
    bpb[12] = 2U;
    bpb[13] = bpb[14] = bpb[16] = bpb[36] = 1U;
    bpb[32] = SECTORS;
    bpb[44] = 2U;
    bpb[510] = 0x55U;
    bpb[511] = 0xAAU;
    memset(disk[1], 0xFF, 12U); /* FAT entries 0, 1 and the root cluster. */
    assert(fat32_mount() == 0);
}

static void expect_file(const char* expected, uint32_t size) {
    char actual[1025];
    uint32_t length;
    assert(fat32_read_file("/SOURCE.C", actual, sizeof(actual), &length) == 0);
    assert(length == size && !memcmp(actual, expected, size));
}

int main(void) {
    char data[1024];
    uint32_t total, used, free, before;
    setup();
    memset(data, 'x', sizeof(data));
    assert(fat32_replace_file("/SOURCE.C", "old", 3U, 0) == 0);
    assert(fat32_get_space(&total, &before, &free) == 0);
    assert(fat32_replace_file("/SOURCE.C", data, sizeof(data), 0) == 1);
    expect_file("old", 3U);
    fail_sector = 5U; /* Second staged data cluster after initialization. */
    skips = 1U;
    assert(fat32_replace_file("/SOURCE.C", data, sizeof(data), 1) == -1);
    expect_file("old", 3U);
    fail_sector = 2U; /* Root directory update. */
    skips = 0U;
    assert(fat32_replace_file("/SOURCE.C", data, sizeof(data), 1) == -1);
    expect_file("old", 3U);
    assert(fat32_get_space(&total, &used, &free) == 0 && before == used);
    fail_sector = 2U;
    skips = 0U;
    late_error = 1;
    assert(fat32_replace_file("/SOURCE.C", data, sizeof(data), 1) == -1);
    expect_file(data, sizeof(data)); /* Referenced data survives an ambiguous commit. */
    assert(fat32_replace_file("/SOURCE.C", "", 0U, 1) == 0);
    expect_file("", 0U);
    assert(fat32_replace_file("/SOURCE.C", "source", 6U, 1) == 0);
    assert(fat32_replace_file("/TAKEN.C", "other", 5U, 0) == 0);
    assert(fat32_rename("/SOURCE.C", "TAKEN.C") == -1);
    expect_file("source", 6U);
    assert(fat32_rename("/SOURCE.C", "RENAMED.C") == 0);
    char temp[10];
    uint32_t length;
    assert(fat32_read_file("/SOURCE.C", temp, sizeof(temp), &length) == -1);
    assert(fat32_read_file("/RENAMED.C", temp, sizeof(temp), &length) == 0
        && length == 6U && !memcmp(temp, "source", 6U));
    puts("FAT32 staged replacement tests passed");
}
