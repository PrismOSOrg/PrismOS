#ifndef PRISMOS_APPS_PACKAGE_API_H
#define PRISMOS_APPS_PACKAGE_API_H

#include <stdint.h>

#define PACKAGE_API_MAX_ITEMS 64U

typedef struct {
    char id[33];
    char version[33];
    char description[121];
    uint32_t size;
    char sha256[65];
} package_api_release_t;

typedef struct {
    char id[33];
    char version[33];
    uint32_t download_starts;
    uint32_t bytes_served;
    char last_requested_utc[40];
} package_api_download_stat_t;

enum {
    PACKAGE_API_OK = 0,
    PACKAGE_API_ERROR_NETWORK = -20,
    PACKAGE_API_ERROR_PROTOCOL = -21,
    PACKAGE_API_ERROR_STORAGE = -22,
    PACKAGE_API_ERROR_NOT_AUTHENTICATED = -23,
    PACKAGE_API_ERROR_SESSION_EXPIRED = -24,
    PACKAGE_API_ERROR_RATE_LIMITED = -25,
    PACKAGE_API_ERROR_NOT_FOUND = -26,
    PACKAGE_API_ERROR_CONFLICT = -27,
    PACKAGE_API_ERROR_LIMIT = -28,
    PACKAGE_API_ERROR_REJECTED = -29,
    PACKAGE_API_ERROR_INVALID_INPUT = -30,
    PACKAGE_API_ERROR_ACCOUNT_REJECTED = -31,
    PACKAGE_API_ERROR_AUTH_FAILED = -32
};

int package_api_is_signed_in(void);
void package_api_clear_session(void);
int package_api_get_username(char* username, uint32_t capacity);
int package_api_validate_session(void);
int package_api_fetch_chunk(const char* path, uint8_t* buffer, uint32_t capacity,
    uint32_t* out_length);
int package_api_register(const char* username, const char* password);
int package_api_login(const char* username, const char* password);
int package_api_logout(void);
int package_api_get_favorites(package_api_release_t* entries, uint32_t capacity,
    uint32_t* out_count);
int package_api_set_favorite(const char* id, const char* version, int favorite);
int package_api_upload(const char* path, const char* id, const char* version,
    const char* description);
int package_api_get_releases(package_api_release_t* entries, uint32_t capacity,
    uint32_t* out_count);
int package_api_update_release_description(const char* id, const char* version,
    const char* description);
int package_api_get_my_downloads(package_api_download_stat_t* entries,
    uint32_t capacity, uint32_t* out_count);
int package_api_get_download_stats(package_api_download_stat_t* entries,
    uint32_t capacity, uint32_t* out_count);
const char* package_api_error_text(int error);

#endif
