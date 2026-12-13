#include "apps/application_api.h"
#include "filesystem/vfs.h"

#define DATA_PATH_MAX 128U

static const char marker[] = "PRISM-DATA 1\n";
#define MARKER_SIZE (sizeof(marker) - 1U)
#define RECORD_MAX (MARKER_SIZE + PRISM_APPLICATION_TEXT_MAX)

int application_text_valid(const char* text, uint32_t length) {
    for (uint32_t i = 0U; i < length; i++)
        if (text[i] != '\n' && (text[i] < ' ' || text[i] > '~')) return 0;
    return 1;
}

static int data_path(const char* package, char path[DATA_PATH_MAX], uint32_t* dir_end) {
    if (package == 0 || package[0] != '/') return 0;
    uint32_t leaf = 1U, end = 1U;
    while (end < DATA_PATH_MAX && package[end] != '\0') {
        if (package[end] == '/') {
            if (end == leaf || (package[leaf] == '.'
                && (end - leaf == 1U || (end - leaf == 2U && package[leaf + 1U] == '.'))))
                return 0;
            leaf = end + 1U;
        }
        end++;
    }
    if (end == DATA_PATH_MAX || end - leaf < 5U || end - leaf > 12U
        || package[end - 4U] != '.') return 0;
    const char* suffix = package + end - 3U;
    if ((suffix[0] != 'A' && suffix[0] != 'a') || (suffix[1] != 'P' && suffix[1] != 'p')
        || (suffix[2] != 'P' && suffix[2] != 'p')) return 0;
    for (uint32_t i = leaf; i < end - 4U; i++) {
        char c = package[i];
        if (!(c >= 'A' && c <= 'Z') && !(c >= 'a' && c <= 'z')
            && !(c >= '0' && c <= '9') && c != '_' && c != '-') return 0;
    }
    static const char directory[] = "APPDATA";
    if (end + sizeof(directory) >= DATA_PATH_MAX) return 0;
    for (uint32_t i = 0U; i < leaf; i++) path[i] = package[i];
    uint32_t pos = leaf;
    for (uint32_t i = 0U; i < sizeof(directory) - 1U; i++) path[pos++] = directory[i];
    *dir_end = pos;
    path[pos++] = '/';
    for (uint32_t i = leaf; i < end - 4U; i++) path[pos++] = package[i];
    for (uint32_t i = 0U; i < sizeof(".DAT"); i++) path[pos++] = ".DAT"[i];
    return 1;
}

static int32_t read_record(const char* path, char record[RECORD_MAX]) {
    uint32_t size, total;
    if (vfs_read_file_segment(path, 0U, record, RECORD_MAX, &size, &total) != 0
        || size != total || size < MARKER_SIZE) return PRISM_APP_STORAGE_ERROR;
    for (uint32_t i = 0U; i < MARKER_SIZE; i++)
        if (record[i] != marker[i]) return PRISM_APP_STORAGE_ERROR;
    uint32_t length = size - MARKER_SIZE;
    return application_text_valid(record + MARKER_SIZE, length)
        ? (int32_t)length : PRISM_APP_STORAGE_ERROR;
}

int32_t application_data_load(const char* package, char* text) {
    char path[DATA_PATH_MAX], record[RECORD_MAX];
    uint32_t dir_end;
    if (!data_path(package, path, &dir_end)) return PRISM_APP_UNAVAILABLE;
    int32_t length = read_record(path, record);
    for (int32_t i = 0; i < length; i++) text[i] = record[MARKER_SIZE + (uint32_t)i];
    return length;
}

int32_t application_data_save(const char* package, const char* text, uint32_t length) {
    char path[DATA_PATH_MAX], record[RECORD_MAX];
    uint32_t dir_end;
    int directory;
    if (!data_path(package, path, &dir_end)) return PRISM_APP_UNAVAILABLE;
    if (length > PRISM_APPLICATION_TEXT_MAX) return PRISM_APP_LIMIT;
    if (!application_text_valid(text, length)) return PRISM_APP_INVALID;
    path[dir_end] = '\0';
    if (vfs_path_is_dir(path, &directory) == 0) {
        if (!directory) return PRISM_APP_STORAGE_ERROR;
    } else if (vfs_mkdir(path) != 0) return PRISM_APP_STORAGE_ERROR;
    path[dir_end] = '/';

    for (uint32_t i = 0U; i < MARKER_SIZE; i++) record[i] = marker[i];
    for (uint32_t i = 0U; i < length; i++) record[MARKER_SIZE + i] = text[i];
    uint32_t size = MARKER_SIZE + length;
    int written = vfs_replace_file(path, record, size, 0);
    if (written == 1) {
        char existing[RECORD_MAX];
        if (read_record(path, existing) < 0) return PRISM_APP_STORAGE_ERROR;
        written = vfs_replace_file(path, record, size, 1);
    }
    return written == 0 ? (int32_t)length : PRISM_APP_STORAGE_ERROR;
}
