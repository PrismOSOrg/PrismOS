#include "apps/package_api.h"

#include <stdint.h>

#include "apps/app_format.h"
#include "apps/package_manager.h"
#include "filesystem/vfs.h"
#include "net/http.h"
#include "util/sha256.h"

#define PACKAGE_API_TOKEN_CAPACITY 512U
#define PACKAGE_API_RESPONSE_CAPACITY HTTP_MAX_BODY_SIZE
#define PACKAGE_API_MAX_UPLOAD_SIZE 65536U
#define PACKAGE_API_TIMEOUT_MS 15000U
#define PACKAGE_API_UPLOAD_CHUNK_SIZE 4096U

static char access_token[PACKAGE_API_TOKEN_CAPACITY];
static char signed_in_username[25];
static uint8_t response_body[PACKAGE_API_RESPONSE_CAPACITY];
static uint8_t upload_buffer[PACKAGE_API_UPLOAD_CHUNK_SIZE];

static void clear_response(void);

static uint32_t string_length(const char* text) {
    uint32_t length = 0U;
    if (text == 0) return 0U;
    while (text[length] != '\0') length++;
    return length;
}

static void string_copy(char* destination, uint32_t capacity, const char* source) {
    uint32_t index = 0U;
    if (capacity == 0U) return;
    while (source[index] != '\0' && index + 1U < capacity) {
        destination[index] = source[index];
        index++;
    }
    destination[index] = '\0';
}

static int bytes_equal(const uint8_t* bytes, uint32_t length, const char* text) {
    uint32_t text_size = string_length(text);
    if (length != text_size) return 0;
    for (uint32_t i = 0U; i < length; i++) if (bytes[i] != (uint8_t)text[i]) return 0;
    return 1;
}

static int parse_decimal(const uint8_t* text, uint32_t length, uint32_t* out_value) {
    uint32_t value = 0U;
    if (length == 0U || out_value == 0) return -1;
    for (uint32_t i = 0U; i < length; i++) {
        if (text[i] < '0' || text[i] > '9') return -1;
        uint32_t digit = (uint32_t)(text[i] - '0');
        if (value > (0xFFFFFFFFU - digit) / 10U) return -1;
        value = value * 10U + digit;
    }
    *out_value = value;
    return 0;
}

static int package_segment_valid(const char* text, uint32_t max_length) {
    uint32_t length = string_length(text);
    if (length == 0U || length > max_length
        || !((text[0] >= 'A' && text[0] <= 'Z') || (text[0] >= 'a' && text[0] <= 'z')
            || (text[0] >= '0' && text[0] <= '9'))) return 0;
    for (uint32_t i = 1U; i < length; i++) {
        char c = text[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')
            || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-')) return 0;
    }
    return 1;
}

static int username_valid(const char* username) {
    uint32_t length = string_length(username);
    return length >= 3U && length <= 24U && package_segment_valid(username, 24U);
}

static int bearer_token_valid(const char* token) {
    if (token[0] == '\0') return 0;
    for (uint32_t i = 0U; token[i] != '\0'; i++) {
        char c = token[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
            || (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_'
            || c == '~' || c == '+' || c == '/' || c == '='))
            return 0;
    }
    return 1;
}

static int description_valid(const char* description) {
    if (description == 0 || string_length(description) > 120U) return 0;
    for (uint32_t i = 0U; description[i] != '\0'; i++) {
        uint8_t c = (uint8_t)description[i];
        if (c < 32U || c == 127U) return 0;
    }
    return 1;
}

static void clear_session(void) {
    for (uint32_t i = 0U; i < sizeof(access_token); i++) access_token[i] = '\0';
    for (uint32_t i = 0U; i < sizeof(signed_in_username); i++) signed_in_username[i] = '\0';
}

void package_api_clear_session(void) {
    clear_session();
}

int package_api_is_signed_in(void) {
    return access_token[0] != '\0';
}

int package_api_get_username(char* username, uint32_t capacity) {
    if (!package_api_is_signed_in()) return PACKAGE_API_ERROR_NOT_AUTHENTICATED;
    if (username == 0 || capacity <= string_length(signed_in_username))
        return PACKAGE_API_ERROR_LIMIT;
    string_copy(username, capacity, signed_in_username);
    return PACKAGE_API_OK;
}

static int map_http_error(int result) {
    if (result == -1 || result == -2 || result == -3 || result == -4 || result == -5)
        return PACKAGE_API_ERROR_NETWORK;
    if (result == -6) return PACKAGE_API_ERROR_LIMIT;
    return PACKAGE_API_ERROR_PROTOCOL;
}

static int map_status(uint16_t status) {
    if (status == 400U || status == 415U) return PACKAGE_API_ERROR_REJECTED;
    if (status == 401U) return PACKAGE_API_ERROR_REJECTED;
    if (status == 404U) return PACKAGE_API_ERROR_NOT_FOUND;
    if (status == 409U) return PACKAGE_API_ERROR_CONFLICT;
    if (status == 413U || status == 507U) return PACKAGE_API_ERROR_LIMIT;
    if (status == 429U) return PACKAGE_API_ERROR_RATE_LIMITED;
    return PACKAGE_API_ERROR_NETWORK;
}

static int send_request(http_method_t method, const char* path,
    const http_header_t* headers, uint32_t header_count, const uint8_t* body,
    uint32_t body_length, http_body_read_fn body_read, void* body_context,
    int authenticated, uint16_t* out_status, uint32_t* out_body_length) {
    char hostname[254];
    uint16_t port = 0U;
    http_request_t request = {0};
    http_response_t response = {0};
    http_header_t all_headers[HTTP_MAX_HEADERS];
    char auth_value[PACKAGE_API_TOKEN_CAPACITY + 8U];
    uint32_t all_count = 0U;
    int result;

    if (out_status == 0 || out_body_length == 0) return PACKAGE_API_ERROR_PROTOCOL;
    if (authenticated && !package_api_is_signed_in())
        return PACKAGE_API_ERROR_NOT_AUTHENTICATED;
    result = package_manager_get_repository(hostname, sizeof(hostname), &port);
    if (result != PACKAGE_MANAGER_OK)
        return result == PACKAGE_MANAGER_ERROR_STORAGE
            ? PACKAGE_API_ERROR_STORAGE : PACKAGE_API_ERROR_PROTOCOL;
    if (authenticated) {
        static const char bearer[] = "Bearer ";
        uint32_t token_length = string_length(access_token);
        for (uint32_t i = 0U; i < sizeof(bearer) - 1U; i++) auth_value[i] = bearer[i];
        for (uint32_t i = 0U; i < token_length; i++) auth_value[sizeof(bearer) - 1U + i] = access_token[i];
        auth_value[sizeof(bearer) - 1U + token_length] = '\0';
        all_headers[all_count++] = (http_header_t){"Authorization", auth_value};
    }
    if (header_count > HTTP_MAX_HEADERS - all_count) return PACKAGE_API_ERROR_LIMIT;
    for (uint32_t i = 0U; i < header_count; i++) all_headers[all_count++] = headers[i];

    request.method = method;
    request.headers = all_count != 0U ? all_headers : 0;
    request.header_count = all_count;
    request.body = body;
    request.body_length = body_length;
    request.body_read = body_read;
    request.body_context = body_context;
    response.body = response_body;
    response.body_capacity = sizeof(response_body);
    result = http_request(hostname, path, port, PACKAGE_API_TIMEOUT_MS, &request, &response);
    if (result != 0) return map_http_error(result);
    *out_status = response.status_code;
    *out_body_length = response.body_length;
    if (response.status_code < 200U || response.status_code >= 300U) {
        int error = map_status(response.status_code);
        if (response.status_code == 401U) {
            if (authenticated) {
                clear_session();
                error = PACKAGE_API_ERROR_SESSION_EXPIRED;
            }
        }
        return error;
    }
    return PACKAGE_API_OK;
}

static int append_json_char(char* output, uint32_t capacity, uint32_t* length, char c) {
    if (*length + 1U >= capacity) return -1;
    output[(*length)++] = c;
    output[*length] = '\0';
    return 0;
}

static int append_json_string(char* output, uint32_t capacity, uint32_t* length,
    const char* value) {
    if (append_json_char(output, capacity, length, '"') != 0) return -1;
    for (uint32_t i = 0U; value[i] != '\0'; i++) {
        uint8_t c = (uint8_t)value[i];
        if (c == '"' || c == '\\') {
            if (append_json_char(output, capacity, length, '\\') != 0
                || append_json_char(output, capacity, length, (char)c) != 0) return -1;
        } else if (c == '\b' || c == '\f' || c == '\n' || c == '\r' || c == '\t') {
            const char escaped = c == '\b' ? 'b' : c == '\f' ? 'f'
                : c == '\n' ? 'n' : c == '\r' ? 'r' : 't';
            if (append_json_char(output, capacity, length, '\\') != 0
                || append_json_char(output, capacity, length, escaped) != 0) return -1;
        } else if (c < 32U) {
            static const char digits[] = "0123456789abcdef";
            const char encoded[] = {'\\', 'u', '0', '0', digits[c >> 4], digits[c & 0x0FU]};
            for (uint32_t j = 0U; j < sizeof(encoded); j++)
                if (append_json_char(output, capacity, length, encoded[j]) != 0) return -1;
        } else if (append_json_char(output, capacity, length, (char)c) != 0) return -1;
    }
    return append_json_char(output, capacity, length, '"');
}

static int make_credentials_json(const char* username, const char* password,
    char* output, uint32_t capacity, uint32_t* out_length) {
    uint32_t length = 0U;
    output[0] = '\0';
    if (append_json_char(output, capacity, &length, '{') != 0
        || append_json_string(output, capacity, &length, "username") != 0
        || append_json_char(output, capacity, &length, ':') != 0
        || append_json_string(output, capacity, &length, username) != 0
        || append_json_char(output, capacity, &length, ',') != 0
        || append_json_string(output, capacity, &length, "password") != 0
        || append_json_char(output, capacity, &length, ':') != 0
        || append_json_string(output, capacity, &length, password) != 0
        || append_json_char(output, capacity, &length, '}') != 0) return -1;
    *out_length = length;
    return 0;
}

static int json_skip_space(const uint8_t* json, uint32_t length, uint32_t* cursor) {
    while (*cursor < length && (json[*cursor] == ' ' || json[*cursor] == '\t'
        || json[*cursor] == '\r' || json[*cursor] == '\n')) (*cursor)++;
    return 0;
}

static int json_hex(uint8_t c, uint32_t* value) {
    if (c >= '0' && c <= '9') *value = c - '0';
    else if (c >= 'a' && c <= 'f') *value = c - 'a' + 10U;
    else if (c >= 'A' && c <= 'F') *value = c - 'A' + 10U;
    else return -1;
    return 0;
}

static int json_emit_utf8(uint32_t codepoint, char* output, uint32_t capacity,
    uint32_t* output_length) {
    if (codepoint == 0U || codepoint > 0x10FFFFU
        || (codepoint >= 0xD800U && codepoint <= 0xDFFFU)) return -1;
    if (codepoint < 0x80U) {
        if (*output_length + 1U >= capacity) return -1;
        output[(*output_length)++] = (char)codepoint;
    } else if (codepoint < 0x800U) {
        if (*output_length + 2U >= capacity) return -1;
        output[(*output_length)++] = (char)(0xC0U | (codepoint >> 6));
        output[(*output_length)++] = (char)(0x80U | (codepoint & 0x3FU));
    } else if (codepoint < 0x10000U) {
        if (*output_length + 3U >= capacity) return -1;
        output[(*output_length)++] = (char)(0xE0U | (codepoint >> 12));
        output[(*output_length)++] = (char)(0x80U | ((codepoint >> 6) & 0x3FU));
        output[(*output_length)++] = (char)(0x80U | (codepoint & 0x3FU));
    } else {
        if (*output_length + 4U >= capacity) return -1;
        output[(*output_length)++] = (char)(0xF0U | (codepoint >> 18));
        output[(*output_length)++] = (char)(0x80U | ((codepoint >> 12) & 0x3FU));
        output[(*output_length)++] = (char)(0x80U | ((codepoint >> 6) & 0x3FU));
        output[(*output_length)++] = (char)(0x80U | (codepoint & 0x3FU));
    }
    return 0;
}

static int json_read_string(const uint8_t* json, uint32_t length, uint32_t* cursor,
    char* output, uint32_t capacity) {
    uint32_t output_length = 0U;
    if (*cursor >= length || json[(*cursor)++] != '"') return -1;
    while (*cursor < length && json[*cursor] != '"') {
        uint8_t c = json[(*cursor)++];
        if (c < 32U) return -1;
        if (c == '\\') {
            if (*cursor >= length) return -1;
            c = json[(*cursor)++];
            if (c == '"' || c == '\\' || c == '/') {
            } else if (c == 'b') c = '\b';
            else if (c == 'f') c = '\f';
            else if (c == 'n') c = '\n';
            else if (c == 'r') c = '\r';
            else if (c == 't') c = '\t';
            else if (c == 'u') {
                uint32_t codepoint = 0U;
                for (uint32_t i = 0U; i < 4U; i++) {
                    uint32_t nibble;
                    if (*cursor >= length || json_hex(json[(*cursor)++], &nibble) != 0) return -1;
                    codepoint = (codepoint << 4) | nibble;
                }
                if (codepoint >= 0xD800U && codepoint <= 0xDBFFU) {
                    if (length - *cursor < 6U || json[*cursor] != '\\' || json[*cursor + 1U] != 'u')
                        return -1;
                    *cursor += 2U;
                    uint32_t low = 0U;
                    for (uint32_t i = 0U; i < 4U; i++) {
                        uint32_t nibble;
                        if (json_hex(json[(*cursor)++], &nibble) != 0) return -1;
                        low = (low << 4) | nibble;
                    }
                    if (low < 0xDC00U || low > 0xDFFFU) return -1;
                    codepoint = 0x10000U + ((codepoint - 0xD800U) << 10)
                        + (low - 0xDC00U);
                } else if (codepoint >= 0xDC00U && codepoint <= 0xDFFFU) return -1;
                if (output != 0 && json_emit_utf8(codepoint, output, capacity, &output_length) != 0)
                    return -1;
                continue;
            } else return -1;
        }
        if (output != 0) {
            if (output_length + 1U >= capacity) return -1;
            output[output_length++] = (char)c;
        }
    }
    if (*cursor >= length || json[(*cursor)++] != '"') return -1;
    if (output != 0) output[output_length] = '\0';
    return 0;
}

static int json_skip_value(const uint8_t* json, uint32_t length, uint32_t* cursor,
    uint32_t depth) {
    if (depth > 12U) return -1;
    json_skip_space(json, length, cursor);
    if (*cursor >= length) return -1;
    if (json[*cursor] == '"') return json_read_string(json, length, cursor, 0, 0U);
    if (json[*cursor] == '{') {
        (*cursor)++;
        json_skip_space(json, length, cursor);
        if (*cursor < length && json[*cursor] == '}') { (*cursor)++; return 0; }
        for (;;) {
            if (json_read_string(json, length, cursor, 0, 0U) != 0) return -1;
            json_skip_space(json, length, cursor);
            if (*cursor >= length || json[(*cursor)++] != ':') return -1;
            if (json_skip_value(json, length, cursor, depth + 1U) != 0) return -1;
            json_skip_space(json, length, cursor);
            if (*cursor >= length) return -1;
            if (json[(*cursor)++] == '}') return 0;
            if (json[*cursor - 1U] != ',') return -1;
            json_skip_space(json, length, cursor);
        }
    }
    if (json[*cursor] == '[') {
        (*cursor)++;
        json_skip_space(json, length, cursor);
        if (*cursor < length && json[*cursor] == ']') { (*cursor)++; return 0; }
        for (;;) {
            if (json_skip_value(json, length, cursor, depth + 1U) != 0) return -1;
            json_skip_space(json, length, cursor);
            if (*cursor >= length) return -1;
            if (json[(*cursor)++] == ']') return 0;
            if (json[*cursor - 1U] != ',') return -1;
            json_skip_space(json, length, cursor);
        }
    }
    if (json[*cursor] == 't' && length - *cursor >= 4U
        && bytes_equal(&json[*cursor], 4U, "true")) { *cursor += 4U; return 0; }
    if (json[*cursor] == 'f' && length - *cursor >= 5U
        && bytes_equal(&json[*cursor], 5U, "false")) { *cursor += 5U; return 0; }
    if (json[*cursor] == 'n' && length - *cursor >= 4U
        && bytes_equal(&json[*cursor], 4U, "null")) { *cursor += 4U; return 0; }
    if (json[*cursor] == '-') (*cursor)++;
    if (*cursor >= length) return -1;
    if (json[*cursor] == '0') {
        (*cursor)++;
        if (*cursor < length && json[*cursor] >= '0' && json[*cursor] <= '9') return -1;
    } else if (json[*cursor] >= '1' && json[*cursor] <= '9') {
        do { (*cursor)++; }
        while (*cursor < length && json[*cursor] >= '0' && json[*cursor] <= '9');
    } else return -1;
    if (*cursor < length && json[*cursor] == '.') {
        (*cursor)++;
        if (*cursor >= length || json[*cursor] < '0' || json[*cursor] > '9') return -1;
        while (*cursor < length && json[*cursor] >= '0' && json[*cursor] <= '9') (*cursor)++;
    }
    if (*cursor < length && (json[*cursor] == 'e' || json[*cursor] == 'E')) {
        (*cursor)++;
        if (*cursor < length && (json[*cursor] == '+' || json[*cursor] == '-')) (*cursor)++;
        if (*cursor >= length || json[*cursor] < '0' || json[*cursor] > '9') return -1;
        while (*cursor < length && json[*cursor] >= '0' && json[*cursor] <= '9') (*cursor)++;
    }
    return 0;
}

static int json_object_field(const uint8_t* json, uint32_t length,
    const char* field, uint32_t* out_start, uint32_t* out_end) {
    uint32_t cursor = 0U;
    uint8_t found = 0U;
    uint32_t field_start = 0U, field_end = 0U;
    json_skip_space(json, length, &cursor);
    if (cursor >= length || json[cursor++] != '{') return -1;
    json_skip_space(json, length, &cursor);
    while (cursor < length && json[cursor] != '}') {
        char key[64];
        uint32_t key_length = 0U;
        if (json_read_string(json, length, &cursor, key, sizeof(key)) != 0) return -1;
        key_length = string_length(key);
        json_skip_space(json, length, &cursor);
        if (cursor >= length || json[cursor++] != ':') return -1;
        json_skip_space(json, length, &cursor);
        uint32_t value_start = cursor;
        if (json_skip_value(json, length, &cursor, 1U) != 0) return -1;
        if (key_length == string_length(field)) {
            uint32_t i = 0U;
            while (i < key_length && key[i] == field[i]) i++;
            if (i == key_length) {
                if (found) return -1;
                field_start = value_start;
                field_end = cursor;
                found = 1U;
            }
        }
        json_skip_space(json, length, &cursor);
        if (cursor < length && json[cursor] == ',') {
            cursor++;
            json_skip_space(json, length, &cursor);
            if (cursor >= length || json[cursor] == '}') return -1;
        }
        else if (cursor < length && json[cursor] == '}') break;
        else return -1;
    }
    if (cursor >= length || json[cursor++] != '}') return -1;
    json_skip_space(json, length, &cursor);
    if (cursor != length || !found) return -1;
    *out_start = field_start;
    *out_end = field_end;
    return 0;
}

static int json_object_string(const uint8_t* json, uint32_t length,
    const char* field, char* output, uint32_t capacity) {
    uint32_t start, end;
    if (json_object_field(json, length, field, &start, &end) != 0
        || start >= end || json[start] != '"') return -1;
    return json_read_string(json, end, &start, output, capacity);
}

int package_api_validate_session(void) {
    uint16_t status = 0U;
    uint32_t body_length = 0U;
    char username[25];
    int result = send_request(HTTP_METHOD_GET, "/api/v1/auth/me", 0, 0U,
        0, 0U, 0, 0, 1, &status, &body_length);
    if (result != PACKAGE_API_OK) return result;
    if (status != 200U || json_object_string(response_body, body_length,
            "username", username, sizeof(username)) != 0
        || !username_valid(username)
        || !bytes_equal((const uint8_t*)username, string_length(username), signed_in_username))
        return PACKAGE_API_ERROR_PROTOCOL;
    return PACKAGE_API_OK;
}

int package_api_fetch_chunk(const char* path, uint8_t* buffer, uint32_t capacity,
    uint32_t* out_length) {
    uint16_t status = 0U;
    uint32_t length = 0U;
    if (path == 0 || buffer == 0 || capacity == 0U || out_length == 0)
        return PACKAGE_API_ERROR_PROTOCOL;
    *out_length = 0U;
    clear_response();
    int result = send_request(HTTP_METHOD_GET, path, 0, 0U, 0, 0U, 0, 0,
        package_api_is_signed_in(), &status, &length);
    if (result != PACKAGE_API_OK) return result;
    if (status != 200U) return PACKAGE_API_ERROR_PROTOCOL;
    if (length > capacity) return PACKAGE_API_ERROR_LIMIT;
    for (uint32_t i = 0U; i < length; i++) buffer[i] = response_body[i];
    *out_length = length;
    return PACKAGE_API_OK;
}

static int json_object_uint(const uint8_t* json, uint32_t length,
    const char* field, uint32_t* out_value) {
    uint32_t start, end;
    if (json_object_field(json, length, field, &start, &end) != 0)
        return -1;
    return parse_decimal(&json[start], end - start, out_value);
}

static int json_object_string_or_null(const uint8_t* json, uint32_t length,
    const char* field, char* output, uint32_t capacity) {
    uint32_t start, end;
    if (json_object_field(json, length, field, &start, &end) != 0) return -1;
    if (bytes_equal(&json[start], end - start, "null")) {
        if (capacity != 0U) output[0] = '\0';
        return 0;
    }
    return json_object_string(json, length, field, output, capacity);
}

static int json_find_array(const uint8_t* json, uint32_t length,
    uint32_t* out_start, uint32_t* out_end) {
    uint32_t cursor = 0U;
    json_skip_space(json, length, &cursor);
    if (cursor >= length || json[cursor] != '[') return -1;
    *out_start = cursor;
    if (json_skip_value(json, length, &cursor, 0U) != 0) return -1;
    json_skip_space(json, length, &cursor);
    if (cursor != length) return -1;
    *out_end = cursor;
    return 0;
}

static int json_array_next_object(const uint8_t* json, uint32_t end,
    uint32_t* cursor, uint32_t* out_start, uint32_t* out_end) {
    json_skip_space(json, end, cursor);
    if (*cursor < end && json[*cursor] == '[') (*cursor)++;
    json_skip_space(json, end, cursor);
    if (*cursor >= end || json[*cursor] == ']') return 0;
    *out_start = *cursor;
    if (json[*cursor] != '{' || json_skip_value(json, end, cursor, 0U) != 0) return -1;
    *out_end = *cursor;
    json_skip_space(json, end, cursor);
    if (*cursor < end && json[*cursor] == ',') (*cursor)++;
    else if (*cursor < end && json[*cursor] != ']') return -1;
    return 1;
}

static void clear_response(void) {
    for (uint32_t i = 0U; i < sizeof(response_body); i++) response_body[i] = 0U;
}

static int authenticate(const char* path, const char* username, const char* password,
    uint16_t expected_status) {
    char request_body[400];
    char token_type[16];
    uint32_t request_length = 0U, response_length = 0U;
    uint32_t expires_in = 0U;
    uint16_t status = 0U;
    http_header_t headers[] = {{"Content-Type", "application/json"}};
    if (!username_valid(username) || password == 0
        || string_length(password) < 12U || string_length(password) > 128U
        || make_credentials_json(username, password, request_body,
            sizeof(request_body), &request_length) != 0)
        return PACKAGE_API_ERROR_INVALID_INPUT;
    clear_response();
    int result = send_request(HTTP_METHOD_POST, path, headers, 1U,
        (const uint8_t*)request_body, request_length, 0, 0, 0, &status, &response_length);
    for (uint32_t i = 0U; i < sizeof(request_body); i++) request_body[i] = '\0';
    if (result != PACKAGE_API_OK) {
        clear_response();
        if (expected_status == 200U && status == 401U)
            return PACKAGE_API_ERROR_AUTH_FAILED;
        if (expected_status == 201U && status == 400U)
            return PACKAGE_API_ERROR_ACCOUNT_REJECTED;
        return result;
    }
    if (status != expected_status || response_length == 0U
        || json_object_string(response_body, response_length, "accessToken",
            access_token, sizeof(access_token)) != 0
        || json_object_string(response_body, response_length, "tokenType",
            token_type, sizeof(token_type)) != 0
        || json_object_string(response_body, response_length, "username",
            signed_in_username, sizeof(signed_in_username)) != 0
        || json_object_uint(response_body, response_length, "expiresIn", &expires_in) != 0
        || expires_in != 43200U
        || !bytes_equal((const uint8_t*)token_type, string_length(token_type), "Bearer")
        || !bearer_token_valid(access_token) || !username_valid(signed_in_username)) {
        clear_session();
        clear_response();
        return PACKAGE_API_ERROR_PROTOCOL;
    }
    clear_response();
    return PACKAGE_API_OK;
}

int package_api_register(const char* username, const char* password) {
    clear_session();
    return authenticate("/api/v1/auth/register", username, password, 201U);
}

int package_api_login(const char* username, const char* password) {
    clear_session();
    return authenticate("/api/v1/auth/login", username, password, 200U);
}

int package_api_logout(void) {
    uint16_t status = 0U;
    uint32_t body_length = 0U;
    int result = send_request(HTTP_METHOD_POST, "/api/v1/auth/logout", 0, 0U,
        0, 0U, 0, 0, 1, &status, &body_length);
    if (result == PACKAGE_API_OK || result == PACKAGE_API_ERROR_SESSION_EXPIRED)
        clear_session();
    if (result == PACKAGE_API_OK && status != 204U) return PACKAGE_API_ERROR_PROTOCOL;
    return result;
}

static int build_package_route(char* path, uint32_t capacity, const char* prefix,
    const char* id, const char* version) {
    uint32_t length = 0U;
    const char* parts[] = {prefix, id, "/", version};
    for (uint32_t i = 0U; i < 4U; i++) {
        for (uint32_t j = 0U; parts[i][j] != '\0'; j++) {
            if (length + 1U >= capacity) return -1;
            path[length++] = parts[i][j];
        }
    }
    path[length] = '\0';
    return 0;
}

int package_api_set_favorite(const char* id, const char* version, int favorite) {
    char path[128];
    uint16_t status = 0U;
    uint32_t body_length = 0U;
    if (!package_segment_valid(id, 32U) || !package_segment_valid(version, 32U)
        || build_package_route(path, sizeof(path), "/api/v1/users/me/favorites/",
            id, version) != 0)
        return PACKAGE_API_ERROR_PROTOCOL;
    int result = send_request(favorite ? HTTP_METHOD_PUT : HTTP_METHOD_DELETE, path,
        0, 0U, 0, 0U, 0, 0, 1, &status, &body_length);
    return result == PACKAGE_API_OK && status != 204U
        ? PACKAGE_API_ERROR_PROTOCOL : result;
}

static int parse_release_object(const uint8_t* json, uint32_t length,
    package_api_release_t* entry, int include_hash) {
    uint32_t size = 0U;
    if (json_object_string(json, length, "id", entry->id, sizeof(entry->id)) != 0
        || json_object_string(json, length, "version", entry->version, sizeof(entry->version)) != 0
        || json_object_string(json, length, "description", entry->description,
            sizeof(entry->description)) != 0
        || json_object_uint(json, length, "size", &size) != 0
        || !package_segment_valid(entry->id, 32U)
        || !package_segment_valid(entry->version, 32U)
        || !description_valid(entry->description)) return -1;
    entry->size = size;
    entry->sha256[0] = '\0';
    if (include_hash) {
        if (json_object_string(json, length, "sha256",
                entry->sha256, sizeof(entry->sha256)) != 0
            || string_length(entry->sha256) != 64U) return -1;
        for (uint32_t i = 0U; i < 64U; i++) {
            char c = entry->sha256[i];
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return -1;
        }
    }
    return 0;
}

static int parse_release_array(uint32_t response_length, package_api_release_t* entries,
    uint32_t capacity, uint32_t* out_count, int include_hash) {
    uint32_t array_start, array_end;
    if (entries == 0 || out_count == 0 || capacity > PACKAGE_API_MAX_ITEMS
        || json_find_array(response_body, response_length,
            &array_start, &array_end) != 0) return PACKAGE_API_ERROR_PROTOCOL;
    uint32_t cursor = array_start, count = 0U, object_start, object_end;
    while (1) {
        int next = json_array_next_object(response_body, array_end, &cursor,
            &object_start, &object_end);
        if (next == 0) break;
        if (next < 0 || count >= capacity
            || parse_release_object(&response_body[object_start],
                object_end - object_start, &entries[count], include_hash) != 0)
            return PACKAGE_API_ERROR_PROTOCOL;
        count++;
    }
    *out_count = count;
    return PACKAGE_API_OK;
}

int package_api_get_favorites(package_api_release_t* entries, uint32_t capacity,
    uint32_t* out_count) {
    uint16_t status = 0U;
    uint32_t length = 0U;
    if (entries == 0 || out_count == 0 || capacity > PACKAGE_API_MAX_ITEMS)
        return PACKAGE_API_ERROR_PROTOCOL;
    *out_count = 0U;
    clear_response();
    int result = send_request(HTTP_METHOD_GET, "/api/v1/users/me/favorites", 0, 0U,
        0, 0U, 0, 0, 1, &status, &length);
    if (result != PACKAGE_API_OK) return result;
    if (status != 200U) return PACKAGE_API_ERROR_PROTOCOL;
    uint32_t array_start, array_end, cursor, object_start, object_end, count = 0U;
    if (json_find_array(response_body, length, &array_start, &array_end) != 0)
        return PACKAGE_API_ERROR_PROTOCOL;
    cursor = array_start;
    while (1) {
        int next = json_array_next_object(response_body, array_end, &cursor,
            &object_start, &object_end);
        if (next == 0) break;
        if (next < 0 || count >= capacity
            || json_object_string(&response_body[object_start], object_end - object_start,
                "id", entries[count].id, sizeof(entries[count].id)) != 0
            || json_object_string(&response_body[object_start], object_end - object_start,
                "version", entries[count].version, sizeof(entries[count].version)) != 0
            || json_object_string(&response_body[object_start], object_end - object_start,
                "description", entries[count].description,
                sizeof(entries[count].description)) != 0
            || !package_segment_valid(entries[count].id, 32U)
            || !package_segment_valid(entries[count].version, 32U)
            || !description_valid(entries[count].description))
            return PACKAGE_API_ERROR_PROTOCOL;
        entries[count].size = 0U;
        entries[count].sha256[0] = '\0';
        count++;
    }
    *out_count = count;
    return PACKAGE_API_OK;
}

typedef struct {
    const char* path;
    uint32_t offset;
    uint32_t size;
    uint8_t failed;
    sha256_context_t hash;
} UploadReader;

static int upload_read(void* context, uint8_t* buffer, uint32_t capacity,
    uint32_t* out_length) {
    UploadReader* reader = (UploadReader*)context;
    uint32_t total_size = 0U;
    int result = vfs_read_file_segment(reader->path, reader->offset, (char*)buffer,
        capacity, out_length, &total_size);
    if (result != 0 || total_size != reader->size || *out_length == 0U) {
        reader->failed = 1U;
        return -1;
    }
    sha256_update(&reader->hash, buffer, *out_length);
    reader->offset += *out_length;
    return 0;
}

static uint32_t read_u32le(const uint8_t* bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8)
        | ((uint32_t)bytes[2] << 16) | ((uint32_t)bytes[3] << 24);
}

static uint16_t read_u16le(const uint8_t* bytes) {
    return (uint16_t)(bytes[0] | ((uint16_t)bytes[1] << 8));
}

static int uploaded_app_valid(const uint8_t* header, uint32_t size) {
    if (size < PRISM_APP_HEADER_SIZE || read_u32le(header) != PRISM_APP_MAGIC
        || read_u16le(header + 4U) != PRISM_APP_FORMAT_VERSION
        || (read_u16le(header + 6U) & PRISM_APP_FLAG_DRIVER) != 0U)
        return 0;
    uint32_t image_size = read_u32le(header + 12U);
    uint32_t entry_offset = read_u32le(header + 8U);
    return image_size == size - PRISM_APP_HEADER_SIZE && image_size != 0U
        && entry_offset < image_size;
}

static int digest_matches(const uint8_t digest[32], const char* expected) {
    static const char digits[] = "0123456789abcdef";
    for (uint32_t i = 0U; i < 32U; i++) {
        if (expected[i * 2U] != digits[digest[i] >> 4]
            || expected[i * 2U + 1U] != digits[digest[i] & 0x0FU]) return 0;
    }
    return 1;
}

int package_api_upload(const char* path, const char* id, const char* version,
    const char* description) {
    static const char endpoint[] = "/api/v1/uploads";
    uint32_t read_length = 0U, file_size = 0U, response_length = 0U;
    uint16_t status = 0U;
    uint8_t header[PRISM_APP_HEADER_SIZE];
    UploadReader reader = {0};
    char description_header[121];
    http_header_t headers[5];
    uint32_t header_count = 0U;
    if (!package_api_is_signed_in()) return PACKAGE_API_ERROR_NOT_AUTHENTICATED;
    if (path == 0 || !package_segment_valid(id, 32U)
        || !package_segment_valid(version, 32U)
        || (description != 0 && !description_valid(description)))
        return PACKAGE_API_ERROR_REJECTED;
    if (vfs_read_file_segment(path, 0U, (char*)upload_buffer, 1U,
            &read_length, &file_size) != 0)
        return PACKAGE_API_ERROR_STORAGE;
    if (file_size == 0U) return PACKAGE_API_ERROR_REJECTED;
    if (read_length != 1U) return PACKAGE_API_ERROR_STORAGE;
    if (file_size > PACKAGE_API_MAX_UPLOAD_SIZE) return PACKAGE_API_ERROR_LIMIT;
    if (vfs_read_file_segment(path, 0U, (char*)header, sizeof(header),
            &read_length, &file_size) != 0 || read_length != sizeof(header)
        || !uploaded_app_valid(header, file_size))
        return PACKAGE_API_ERROR_REJECTED;

    headers[header_count++] = (http_header_t){"Content-Type", "application/octet-stream"};
    headers[header_count++] = (http_header_t){"X-Package-Id", id};
    headers[header_count++] = (http_header_t){"X-Package-Version", version};
    if (description != 0 && description[0] != '\0') {
        string_copy(description_header, sizeof(description_header), description);
        headers[header_count++] = (http_header_t){"X-Package-Description", description_header};
    }
    reader.path = path;
    reader.size = file_size;
    sha256_init(&reader.hash);
    clear_response();
    int result = send_request(HTTP_METHOD_POST, endpoint, headers, header_count,
        0, file_size, upload_read, &reader, 1, &status, &response_length);
    if (reader.failed) return PACKAGE_API_ERROR_STORAGE;
    if (result != PACKAGE_API_OK) return result;
    if (status != 201U) return PACKAGE_API_ERROR_PROTOCOL;
    char returned_id[33], returned_version[33], returned_hash[65];
    uint32_t returned_size = 0U;
    uint8_t digest[32];
    sha256_final(&reader.hash, digest);
    if (json_object_string(response_body, response_length, "id",
            returned_id, sizeof(returned_id)) != 0
        || json_object_string(response_body, response_length, "version",
            returned_version, sizeof(returned_version)) != 0
        || json_object_string(response_body, response_length, "sha256",
            returned_hash, sizeof(returned_hash)) != 0
        || json_object_uint(response_body, response_length, "size", &returned_size) != 0
        || string_length(returned_hash) != 64U || returned_size != file_size
        || !bytes_equal((const uint8_t*)returned_id, string_length(returned_id), id)
        || !bytes_equal((const uint8_t*)returned_version, string_length(returned_version), version)
        || !digest_matches(digest, returned_hash))
        return PACKAGE_API_ERROR_PROTOCOL;
    return PACKAGE_API_OK;
}

int package_api_get_releases(package_api_release_t* entries, uint32_t capacity,
    uint32_t* out_count) {
    uint16_t status = 0U;
    uint32_t length = 0U;
    if (entries == 0 || out_count == 0 || capacity > PACKAGE_API_MAX_ITEMS)
        return PACKAGE_API_ERROR_PROTOCOL;
    *out_count = 0U;
    clear_response();
    int result = send_request(HTTP_METHOD_GET, "/api/v1/users/me/releases", 0, 0U,
        0, 0U, 0, 0, 1, &status, &length);
    if (result != PACKAGE_API_OK) return result;
    if (status != 200U) return PACKAGE_API_ERROR_PROTOCOL;
    return parse_release_array(length, entries, capacity, out_count, 1);
}

int package_api_update_release_description(const char* id, const char* version,
    const char* description) {
    char path[128];
    char body[256];
    uint32_t body_length = 0U;
    uint16_t status = 0U;
    uint32_t response_length = 0U;
    if (!package_segment_valid(id, 32U) || !package_segment_valid(version, 32U)
        || !description_valid(description)
        || build_package_route(path, sizeof(path), "/api/v1/users/me/releases/",
            id, version) != 0) return PACKAGE_API_ERROR_REJECTED;
    uint32_t length = 0U;
    body[0] = '\0';
    if (append_json_char(body, sizeof(body), &length, '{') != 0
        || append_json_string(body, sizeof(body), &length, "description") != 0
        || append_json_char(body, sizeof(body), &length, ':') != 0
        || append_json_string(body, sizeof(body), &length, description) != 0
        || append_json_char(body, sizeof(body), &length, '}') != 0)
        return PACKAGE_API_ERROR_LIMIT;
    body_length = length;
    http_header_t headers[] = {{"Content-Type", "application/json"}};
    clear_response();
    int result = send_request(HTTP_METHOD_PUT, path, headers, 1U,
        (const uint8_t*)body, body_length, 0, 0, 1, &status, &response_length);
    for (uint32_t i = 0U; i < sizeof(body); i++) body[i] = '\0';
    if (result == PACKAGE_API_OK) {
        package_api_release_t updated;
        if (status != 200U || parse_release_object(response_body, response_length,
                &updated, 1) != 0
            || !bytes_equal((const uint8_t*)updated.id, string_length(updated.id), id)
            || !bytes_equal((const uint8_t*)updated.version,
                string_length(updated.version), version)
            || !bytes_equal((const uint8_t*)updated.description,
                string_length(updated.description), description))
            return PACKAGE_API_ERROR_PROTOCOL;
    }
    return result;
}

static int parse_stats_array(uint32_t response_length, package_api_download_stat_t* entries,
    uint32_t capacity, uint32_t* out_count) {
    uint32_t array_start, array_end;
    if (entries == 0 || out_count == 0 || capacity > PACKAGE_API_MAX_ITEMS
        || json_find_array(response_body, response_length,
            &array_start, &array_end) != 0) return PACKAGE_API_ERROR_PROTOCOL;
    uint32_t cursor = array_start, count = 0U, object_start, object_end;
    while (1) {
        int next = json_array_next_object(response_body, array_end, &cursor,
            &object_start, &object_end);
        if (next == 0) break;
        package_api_download_stat_t* entry;
        if (next < 0 || count >= capacity) return PACKAGE_API_ERROR_PROTOCOL;
        entry = &entries[count];
        if (json_object_string(&response_body[object_start], object_end - object_start,
                "id", entry->id, sizeof(entry->id)) != 0
            || json_object_string(&response_body[object_start], object_end - object_start,
                "version", entry->version, sizeof(entry->version)) != 0
            || json_object_uint(&response_body[object_start], object_end - object_start,
                "downloadStarts", &entry->download_starts) != 0
            || json_object_uint(&response_body[object_start], object_end - object_start,
                "bytesServed", &entry->bytes_served) != 0
            || json_object_string_or_null(&response_body[object_start],
                object_end - object_start, "lastRequestedUtc",
                entry->last_requested_utc, sizeof(entry->last_requested_utc)) != 0
            || !package_segment_valid(entry->id, 32U)
            || !package_segment_valid(entry->version, 32U)
            || !description_valid(entry->last_requested_utc))
            return PACKAGE_API_ERROR_PROTOCOL;
        count++;
    }
    *out_count = count;
    return PACKAGE_API_OK;
}

static int get_stats(const char* path, int authenticated,
    package_api_download_stat_t* entries, uint32_t capacity, uint32_t* out_count) {
    uint16_t status = 0U;
    uint32_t length = 0U;
    if (entries == 0 || out_count == 0 || capacity > PACKAGE_API_MAX_ITEMS)
        return PACKAGE_API_ERROR_PROTOCOL;
    *out_count = 0U;
    clear_response();
    int result = send_request(HTTP_METHOD_GET, path, 0, 0U, 0, 0U,
        0, 0, authenticated, &status, &length);
    if (result != PACKAGE_API_OK) return result;
    if (status != 200U) return PACKAGE_API_ERROR_PROTOCOL;
    return parse_stats_array(length, entries, capacity, out_count);
}

int package_api_get_my_downloads(package_api_download_stat_t* entries,
    uint32_t capacity, uint32_t* out_count) {
    return get_stats("/api/v1/users/me/downloads", 1, entries, capacity, out_count);
}

int package_api_get_download_stats(package_api_download_stat_t* entries,
    uint32_t capacity, uint32_t* out_count) {
    return get_stats("/api/v1/stats/downloads", 0, entries, capacity, out_count);
}

const char* package_api_error_text(int error) {
    switch (error) {
        case PACKAGE_API_OK: return "Completed successfully.";
        case PACKAGE_API_ERROR_NETWORK: return "Package API request failed; verify the server and network.";
        case PACKAGE_API_ERROR_PROTOCOL: return "Package API response was invalid.";
        case PACKAGE_API_ERROR_STORAGE: return "Unable to read the selected file or repository configuration.";
        case PACKAGE_API_ERROR_NOT_AUTHENTICATED: return "Sign in to the package repository first.";
        case PACKAGE_API_ERROR_SESSION_EXPIRED: return "Session expired; sign in again.";
        case PACKAGE_API_ERROR_RATE_LIMITED: return "Too many sign-in attempts; wait before retrying.";
        case PACKAGE_API_ERROR_NOT_FOUND: return "The requested package or release was not found.";
        case PACKAGE_API_ERROR_CONFLICT: return "That package version already exists.";
        case PACKAGE_API_ERROR_LIMIT: return "The request exceeds an OS or repository limit.";
        case PACKAGE_API_ERROR_REJECTED: return "The server rejected the request; check the entered metadata.";
        case PACKAGE_API_ERROR_INVALID_INPUT: return "Username must be 3-24 allowed characters; password must be 12-128 characters.";
        case PACKAGE_API_ERROR_ACCOUNT_REJECTED: return "Registration failed: username may already be taken or the account fields are invalid.";
        case PACKAGE_API_ERROR_AUTH_FAILED: return "Sign-in failed: username or password is incorrect.";
        default: return "Package API operation failed.";
    }
}
