#include "filesystem/blockdev.h"
#include "filesystem/fat32/fat32.h"
#include "filesystem/partition_manager.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint8_t mbr_sector[BLOCKDEV_SECTOR_SIZE];
static uint8_t volume_boot_sector[BLOCKDEV_SECTOR_SIZE];
static uint32_t drive_sectors = 131072U;
static uint32_t active_start;
static uint32_t active_count;
static uint32_t format_calls;

uint32_t blockdev_device_sector_count(void) {
    return drive_sectors;
}

uint32_t blockdev_sector_count(void) {
    return active_count;
}

int blockdev_set_partition(uint32_t start_sector, uint32_t sector_count) {
    if (sector_count == 0U || start_sector >= drive_sectors
        || sector_count > drive_sectors - start_sector) return -1;
    active_start = start_sector;
    active_count = sector_count;
    return 0;
}

int blockdev_read_sector(uint32_t sector, void* buffer) {
    uint32_t absolute_sector;
    if (buffer == 0 || sector >= active_count) return -1;
    absolute_sector = active_start + sector;
    if (absolute_sector == 0U) memcpy(buffer, mbr_sector, sizeof(mbr_sector));
    else if (absolute_sector == 2048U)
        memcpy(buffer, volume_boot_sector, sizeof(volume_boot_sector));
    else memset(buffer, 0, BLOCKDEV_SECTOR_SIZE);
    return 0;
}

int blockdev_write_sector(uint32_t sector, const void* buffer) {
    uint32_t absolute_sector;
    if (buffer == 0 || sector >= active_count) return -1;
    absolute_sector = active_start + sector;
    if (absolute_sector == 0U) memcpy(mbr_sector, buffer, sizeof(mbr_sector));
    else if (absolute_sector == 2048U)
        memcpy(volume_boot_sector, buffer, sizeof(volume_boot_sector));
    return 0;
}

static void write_u16le(uint8_t* bytes, uint16_t value) {
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8);
}

static void write_u32le(uint8_t* bytes, uint32_t value) {
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8);
    bytes[2] = (uint8_t)(value >> 16);
    bytes[3] = (uint8_t)(value >> 24);
}

int fat32_format_volume(const char* label, uint32_t hidden_sectors) {
    uint8_t boot_sector[BLOCKDEV_SECTOR_SIZE] = {0};
    assert(strcmp(label, "PRISMOS") == 0);
    assert(hidden_sectors == 2048U);
    format_calls++;
    write_u16le(&boot_sector[11], BLOCKDEV_SECTOR_SIZE);
    boot_sector[13] = 1U;
    write_u16le(&boot_sector[14], 32U);
    boot_sector[16] = 2U;
    write_u32le(&boot_sector[32], blockdev_sector_count());
    write_u32le(&boot_sector[36], 1000U);
    write_u32le(&boot_sector[44], 2U);
    boot_sector[510] = 0x55U;
    boot_sector[511] = 0xAAU;
    return blockdev_write_sector(0U, boot_sector);
}

static uint32_t read_u32le(const uint8_t* bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8)
        | ((uint32_t)bytes[2] << 16) | ((uint32_t)bytes[3] << 24);
}

int main(void) {
    partition_info_t partition;
    const uint8_t* entry;

    assert(partition_manager_format_default_disk() == 0);
    assert(format_calls == 1U);
    assert(mbr_sector[510] == 0x55U && mbr_sector[511] == 0xAAU);
    entry = &mbr_sector[446U];
    assert(entry[0] == 0x80U && entry[4] == 0x0CU);
    assert(read_u32le(&entry[8]) == 2048U);
    assert(read_u32le(&entry[12]) == drive_sectors - 2048U);
    assert(partition_manager_count() == 1U);
    assert(partition_manager_get(0U, &partition) == 0);
    assert(partition.valid && partition.is_selected);
    assert(partition.start_sector == 2048U);
    assert(partition.sector_count == drive_sectors - 2048U);

    memset(mbr_sector, 0, sizeof(mbr_sector));
    format_calls = 0U;
    drive_sectors = 2084U;
    assert(partition_manager_format_default_disk() != 0);
    assert(format_calls == 0U);
    assert(mbr_sector[510] == 0U && mbr_sector[511] == 0U);
    puts("partition-manager first-boot tests passed");
    return 0;
}
