#include "net/http.h"

#include "debug/log.h"
#include "interrupts/interrupts.h"
#include "net/dns.h"
#include "net/network.h"
#include "net/tcp.h"

#define HTTP_REQUEST_CAPACITY 2048U
#define HTTP_HEADER_CAPACITY 2048U
#define HTTP_RAW_RESPONSE_CAPACITY (HTTP_MAX_BODY_SIZE + HTTP_HEADER_CAPACITY)
#define HTTP_IO_CHUNK_SIZE 512U

typedef struct {
    uint32_t header_end;
    uint32_t content_length;
    uint8_t have_content_length;
    uint8_t chunked;
    uint8_t bodyless;
} HttpResponseHeaders;

static uint8_t raw_response[HTTP_RAW_RESPONSE_CAPACITY];

static uint32_t string_length(const char* text) {
    uint32_t length = 0U;
    while (text[length] != '\0') length++;
    return length;
}

static int http_append(char* destination, uint32_t capacity, uint32_t* length,
    const char* source, uint32_t source_length) {
    if (source_length >= capacity - *length) return -1;
    for (uint32_t index = 0U; index < source_length; index++) {
        destination[(*length)++] = source[index];
    }
    destination[*length] = '\0';
    return 0;
}

static int http_append_text(char* destination, uint32_t capacity, uint32_t* length,
    const char* text) {
    return http_append(destination, capacity, length, text, string_length(text));
}

static int http_valid_host(const char* hostname) {
    uint32_t length = string_length(hostname);
    if (length == 0U || length > 253U) return 0;
    for (uint32_t index = 0U; index < length; index++) {
        char character = hostname[index];
        if (!((character >= 'a' && character <= 'z')
            || (character >= 'A' && character <= 'Z')
            || (character >= '0' && character <= '9')
            || character == '.' || character == '-')) {
            return 0;
        }
    }
    return 1;
}

static int http_valid_path(const char* path) {
    if (path == 0 || path[0] != '/') return 0;
    for (uint32_t index = 0U; path[index] != '\0'; index++) {
        uint8_t character = (uint8_t)path[index];
        if (character < 33U || character > 126U) return 0;
    }
    return 1;
}

static char http_lower(char value) {
    return value >= 'A' && value <= 'Z' ? (char)(value - 'A' + 'a') : value;
}

static int http_equal_case(const uint8_t* data, uint32_t length, const char* text) {
    uint32_t text_length = string_length(text);
    if (length != text_length) return 0;
    for (uint32_t index = 0U; index < length; index++) {
        if (http_lower((char)data[index]) != http_lower(text[index])) return 0;
    }
    return 1;
}

static int http_contains_case(const uint8_t* data, uint32_t length, const char* text) {
    uint32_t text_length = string_length(text);
    if (text_length > length) return 0;
    for (uint32_t start = 0U; start + text_length <= length; start++) {
        uint32_t index = 0U;
        while (index < text_length
            && http_lower((char)data[start + index]) == http_lower(text[index])) {
            index++;
        }
        if (index == text_length) return 1;
    }
    return 0;
}

static int http_find_header_end(const uint8_t* data, uint32_t length, uint32_t* offset) {
    for (uint32_t index = 0U; index + 3U < length; index++) {
        if (data[index] == '\r' && data[index + 1U] == '\n'
            && data[index + 2U] == '\r' && data[index + 3U] == '\n') {
            *offset = index + 4U;
            return 0;
        }
    }
    return -1;
}

static int http_parse_decimal(const uint8_t* data, uint32_t length, uint32_t* value) {
    uint32_t result = 0U;
    uint32_t index = 0U;
    while (index < length && (data[index] == ' ' || data[index] == '\t')) index++;
    if (index == length || data[index] < '0' || data[index] > '9') return -1;
    for (; index < length && data[index] >= '0' && data[index] <= '9'; index++) {
        uint32_t digit = (uint32_t)(data[index] - '0');
        if (result > (0xFFFFFFFFU - digit) / 10U) return -1;
        result = result * 10U + digit;
    }
    while (index < length && (data[index] == ' ' || data[index] == '\t')) index++;
    if (index != length) return -1;
    *value = result;
    return 0;
}

static int http_parse_status(const uint8_t* data, uint32_t length, uint16_t* status) {
    uint32_t cursor = 0U;
    if (length < 12U || data[0U] != 'H' || data[1U] != 'T' || data[2U] != 'T'
        || data[3U] != 'P' || data[4U] != '/') return -1;
    while (cursor < length && data[cursor] != ' ') cursor++;
    while (cursor < length && data[cursor] == ' ') cursor++;
    if (cursor + 3U > length || data[cursor] < '0' || data[cursor] > '9'
        || data[cursor + 1U] < '0' || data[cursor + 1U] > '9'
        || data[cursor + 2U] < '0' || data[cursor + 2U] > '9') return -1;
    *status = (uint16_t)((data[cursor] - '0') * 100U
        + (data[cursor + 1U] - '0') * 10U + data[cursor + 2U] - '0');
    return 0;
}

static int http_parse_headers(const uint8_t* raw, uint32_t raw_length,
    http_response_t* response, HttpResponseHeaders* headers) {
    uint32_t header_end;
    uint32_t status_line_end = 0U;
    if (http_find_header_end(raw, raw_length, &header_end) != 0) return 1;
    headers->header_end = header_end;
    headers->content_length = 0U;
    headers->have_content_length = 0U;
    headers->chunked = 0U;
    headers->bodyless = 0U;
    while (status_line_end + 1U < header_end - 4U
        && !(raw[status_line_end] == '\r' && raw[status_line_end + 1U] == '\n')) {
        status_line_end++;
    }
    if (http_parse_status(raw, status_line_end, &response->status_code) != 0) return -1;
    headers->bodyless = (uint8_t)(response->status_code < 200U
        || response->status_code == 204U || response->status_code == 304U);

    response->content_type[0] = '\0';
    for (uint32_t line = status_line_end + 2U; line + 1U < header_end - 2U;) {
        uint32_t line_end = line;
        uint32_t colon = line;
        while (line_end + 1U < header_end - 2U
            && !(raw[line_end] == '\r' && raw[line_end + 1U] == '\n')) line_end++;
        if (line_end == line) break;
        while (colon < line_end && raw[colon] != ':') colon++;
        if (colon == line || colon == line_end) return -1;
        uint32_t value = colon + 1U;
        while (value < line_end && (raw[value] == ' ' || raw[value] == '\t')) value++;
        uint32_t value_end = line_end;
        while (value_end > value && (raw[value_end - 1U] == ' ' || raw[value_end - 1U] == '\t')) {
            value_end--;
        }
        if (http_equal_case(&raw[line], colon - line, "Content-Length")) {
            uint32_t parsed_length;
            if (http_parse_decimal(&raw[value], value_end - value, &parsed_length) != 0
                || (headers->have_content_length && parsed_length != headers->content_length)) {
                return -1;
            }
            headers->content_length = parsed_length;
            headers->have_content_length = 1U;
        } else if (http_equal_case(&raw[line], colon - line, "Transfer-Encoding")) {
            headers->chunked = (uint8_t)http_contains_case(&raw[value],
                value_end - value, "chunked");
        } else if (http_equal_case(&raw[line], colon - line, "Content-Type")) {
            uint32_t copy_length = value_end - value;
            if (copy_length >= sizeof(response->content_type)) {
                copy_length = sizeof(response->content_type) - 1U;
            }
            for (uint32_t index = 0U; index < copy_length; index++) {
                response->content_type[index] = (char)raw[value + index];
            }
            response->content_type[copy_length] = '\0';
        }
        line = line_end + 2U;
    }
    return 0;
}

/* Returns 0 when complete, 1 when more bytes are needed, -1 for malformed,
 * and -2 when the decoded body exceeds the caller's buffer. */
static int http_decode_chunks(const uint8_t* input, uint32_t input_length,
    uint8_t* output, uint32_t output_capacity, uint32_t* output_length) {
    uint32_t cursor = 0U;
    uint32_t written = 0U;
    while (1) {
        uint32_t chunk_size = 0U;
        uint32_t digits = 0U;
        uint32_t line_end = cursor;
        while (line_end + 1U < input_length
            && !(input[line_end] == '\r' && input[line_end + 1U] == '\n')) line_end++;
        if (line_end + 1U >= input_length) return 1;
        while (cursor < line_end && input[cursor] != ';') {
            uint8_t character = input[cursor++];
            uint32_t value;
            if (character >= '0' && character <= '9') value = character - '0';
            else if (character >= 'a' && character <= 'f') value = character - 'a' + 10U;
            else if (character >= 'A' && character <= 'F') value = character - 'A' + 10U;
            else return -1;
            if (chunk_size > (0xFFFFFFFFU - value) / 16U) return -1;
            chunk_size = chunk_size * 16U + value;
            digits++;
        }
        if (digits == 0U) return -1;
        cursor = line_end + 2U;
        if (chunk_size == 0U) {
            while (1) {
                uint32_t trailer_end = cursor;
                while (trailer_end + 1U < input_length
                    && !(input[trailer_end] == '\r' && input[trailer_end + 1U] == '\n')) {
                    trailer_end++;
                }
                if (trailer_end + 1U >= input_length) return 1;
                if (trailer_end == cursor) {
                    *output_length = written;
                    return 0;
                }
                for (uint32_t index = cursor; index < trailer_end; index++) {
                    if (input[index] < 32U && input[index] != '\t') return -1;
                }
                cursor = trailer_end + 2U;
            }
        }
        if (chunk_size > input_length - cursor
            || input_length - cursor - chunk_size < 2U) return 1;
        if (chunk_size > output_capacity - written) return -2;
        for (uint32_t index = 0U; index < chunk_size; index++) {
            output[written++] = input[cursor++];
        }
        if (input[cursor] != '\r' || input[cursor + 1U] != '\n') return -1;
        cursor += 2U;
    }
}

static int http_decode_response(const uint8_t* raw, uint32_t raw_length,
    http_response_t* response, HttpResponseHeaders* headers) {
    uint32_t body_offset = headers->header_end;
    uint32_t body_available = raw_length - body_offset;
    response->body_length = 0U;
    if (headers->bodyless) return 0;
    if (headers->chunked) {
        return http_decode_chunks(&raw[body_offset], body_available, response->body,
            response->body_capacity, &response->body_length);
    }
    if (headers->have_content_length) {
        if (headers->content_length > response->body_capacity) return -2;
        if (headers->content_length > body_available) return 1;
        body_available = headers->content_length;
    } else if (body_available > response->body_capacity) {
        return -2;
    }
    for (uint32_t index = 0U; index < body_available; index++) {
        response->body[index] = raw[body_offset + index];
    }
    response->body_length = body_available;
    return 0;
}

static int http_header_name_valid(const char* name) {
    if (name == 0 || name[0] == '\0') return 0;
    for (uint32_t index = 0U; name[index] != '\0'; index++) {
        uint8_t character = (uint8_t)name[index];
        if (!((character >= 'a' && character <= 'z')
            || (character >= 'A' && character <= 'Z')
            || (character >= '0' && character <= '9')
            || character == '!' || character == '#' || character == '$'
            || character == '%' || character == '&' || character == '\''
            || character == '*' || character == '+' || character == '-'
            || character == '.' || character == '^' || character == '_'
            || character == '`' || character == '|' || character == '~')) return 0;
        if (index >= 255U) return 0;
    }
    return 1;
}

static int http_header_value_valid(const char* value) {
    if (value == 0) return 0;
    for (uint32_t index = 0U; value[index] != '\0'; index++) {
        uint8_t character = (uint8_t)value[index];
        if ((character < 32U && character != '\t') || character == 127U) return 0;
        if (index >= 1023U) return 0;
    }
    return 1;
}

static int http_reserved_header(const char* name) {
    uint32_t length = string_length(name);
    return http_equal_case((const uint8_t*)name, length, "Host")
        || http_equal_case((const uint8_t*)name, length, "Content-Length")
        || http_equal_case((const uint8_t*)name, length, "Transfer-Encoding")
        || http_equal_case((const uint8_t*)name, length, "Connection");
}

static int http_has_user_agent(const http_request_t* request) {
    for (uint32_t index = 0U; index < request->header_count; index++) {
        if (http_equal_case((const uint8_t*)request->headers[index].name,
            string_length(request->headers[index].name), "User-Agent")) return 1;
    }
    return 0;
}

static int http_build_request(const char* hostname, const char* path, uint16_t port,
    const http_request_t* request, char* output, uint32_t capacity, uint32_t* output_length) {
    static const char* const methods[] = {"GET", "POST", "PUT", "DELETE"};
    char port_text[6];
    uint32_t length = 0U;
    uint32_t port_length = 0U;
    uint32_t value = port;
    output[0] = '\0';
    if (request->method < HTTP_METHOD_GET || request->method > HTTP_METHOD_DELETE) return -1;
    if (http_append_text(output, capacity, &length, methods[request->method]) != 0
        || http_append_text(output, capacity, &length, " ") != 0
        || http_append_text(output, capacity, &length, path) != 0
        || http_append_text(output, capacity, &length, " HTTP/1.0\r\nHost: ") != 0
        || http_append_text(output, capacity, &length, hostname) != 0) return -1;
    if (port != 80U) {
        do {
            port_text[port_length++] = (char)('0' + value % 10U);
            value /= 10U;
        } while (value != 0U);
        for (uint32_t left = 0U, right = port_length - 1U; left < right; left++, right--) {
            char temporary = port_text[left];
            port_text[left] = port_text[right];
            port_text[right] = temporary;
        }
        port_text[port_length] = '\0';
        if (http_append_text(output, capacity, &length, ":") != 0
            || http_append(output, capacity, &length, port_text, port_length) != 0) return -1;
    }
    if (http_append_text(output, capacity, &length, "\r\n") != 0) return -1;
    for (uint32_t index = 0U; index < request->header_count; index++) {
        const http_header_t* header = &request->headers[index];
        if (!http_header_name_valid(header->name) || !http_header_value_valid(header->value)
            || http_reserved_header(header->name)
            || http_append_text(output, capacity, &length, header->name) != 0
            || http_append_text(output, capacity, &length, ": ") != 0
            || http_append_text(output, capacity, &length, header->value) != 0
            || http_append_text(output, capacity, &length, "\r\n") != 0) return -1;
    }
    if (!http_has_user_agent(request)
        && http_append_text(output, capacity, &length, "User-Agent: PrismOS/0.1\r\n") != 0) return -1;
    if (http_append_text(output, capacity, &length, "Connection: close\r\nContent-Length: ") != 0) return -1;
    char content_length[11];
    uint32_t digits = 0U;
    value = request->body_length;
    do {
        content_length[digits++] = (char)('0' + value % 10U);
        value /= 10U;
    } while (value != 0U);
    for (uint32_t left = 0U, right = digits - 1U; left < right; left++, right--) {
        char temporary = content_length[left];
        content_length[left] = content_length[right];
        content_length[right] = temporary;
    }
    if (http_append(output, capacity, &length, content_length, digits) != 0
        || http_append_text(output, capacity, &length, "\r\n\r\n") != 0) return -1;
    *output_length = length;
    return 0;
}

static int http_send_bytes(const uint8_t* data, uint32_t length, uint32_t timeout_ms) {
    while (length != 0U) {
        uint16_t part_length = (uint16_t)(length > HTTP_IO_CHUNK_SIZE
            ? HTTP_IO_CHUNK_SIZE : length);
        if (tcp_send(data, part_length, timeout_ms) != 0) return -1;
        data += part_length;
        length -= part_length;
    }
    return 0;
}

static int http_send_body(const http_request_t* request, uint32_t timeout_ms) {
    uint8_t chunk[HTTP_IO_CHUNK_SIZE];
    uint32_t sent = 0U;
    while (sent < request->body_length) {
        uint32_t capacity = request->body_length - sent;
        uint32_t length;
        if (capacity > sizeof(chunk)) capacity = sizeof(chunk);
        if (request->body_read != 0) {
            length = 0U;
            if (request->body_read(request->body_context, chunk, capacity, &length) != 0
                || length == 0U || length > capacity) return -1;
            if (http_send_bytes(chunk, length, timeout_ms) != 0) return -1;
        } else {
            length = capacity;
            if (http_send_bytes(&request->body[sent], length, timeout_ms) != 0) return -1;
        }
        sent += length;
    }
    return 0;
}

int http_request(const char* hostname, const char* path, uint16_t port,
    uint32_t timeout_ms, const http_request_t* request, http_response_t* response) {
    network_interface_t* interface = network_default_interface();
    uint8_t destination[4];
    char request_headers[HTTP_REQUEST_CAPACITY];
    uint32_t request_length = 0U;
    uint32_t raw_length = 0U;
    uint32_t started;
    int result;

    if (hostname == 0 || request == 0 || response == 0 || response->body == 0
        || response->body_capacity == 0U || port == 0U || timeout_ms == 0U
        || request->header_count > HTTP_MAX_HEADERS
        || (request->header_count != 0U && request->headers == 0)
        || (request->body_length != 0U && (request->body == 0) == (request->body_read == 0))
        || !http_valid_host(hostname) || !http_valid_path(path)
        || interface == 0 || !interface->link_up) return -1;
    response->status_code = 0U;
    response->body_length = 0U;
    response->content_type[0] = '\0';
    if (http_build_request(hostname, path, port, request, request_headers,
        sizeof(request_headers), &request_length) != 0) return -1;
    if (dns_resolve_ipv4(hostname, timeout_ms, destination) != 0) {
        DEBUG_LOG("http: DNS lookup failed");
        return -2;
    }
    if (tcp_connect(destination, port, timeout_ms) != 0) {
        DEBUG_LOG("http: TCP connection failed");
        return -3;
    }
    if (http_send_bytes((const uint8_t*)request_headers, request_length, timeout_ms) != 0
        || http_send_body(request, timeout_ms) != 0) {
        (void)tcp_close(1000U);
        DEBUG_LOG("http: request transmission failed");
        return -4;
    }

    started = system_uptime_ms();
    while (raw_length < sizeof(raw_response)) {
        uint8_t chunk[HTTP_IO_CHUNK_SIZE];
        uint16_t chunk_length = 0U;
        uint32_t elapsed = system_uptime_ms() - started;
        if (elapsed >= timeout_ms) {
            (void)tcp_close(1000U);
            return -5;
        }
        result = tcp_read_wait(chunk, sizeof(chunk), &chunk_length, timeout_ms - elapsed);
        if (result == -2) break;
        if (result != 0) {
            (void)tcp_close(1000U);
            return -5;
        }
        if (chunk_length > sizeof(raw_response) - raw_length) {
            (void)tcp_close(1000U);
            return -6;
        }
        for (uint32_t index = 0U; index < chunk_length; index++) {
            raw_response[raw_length++] = chunk[index];
        }
        HttpResponseHeaders headers;
        result = http_parse_headers(raw_response, raw_length, response, &headers);
        if (result < 0) {
            (void)tcp_close(1000U);
            return -7;
        }
        if (result == 0) {
            result = http_decode_response(raw_response, raw_length, response, &headers);
            if (result == -2) {
                (void)tcp_close(1000U);
                return -6;
            }
            if (result < 0) {
                (void)tcp_close(1000U);
                return -7;
            }
            if (headers.bodyless || (headers.have_content_length && result == 0)
                || (headers.chunked && result == 0)) {
                (void)tcp_close(1000U);
                return 0;
            }
        }
    }
    (void)tcp_close(1000U);
    if (raw_length == sizeof(raw_response)) return -6;
    HttpResponseHeaders headers;
    result = http_parse_headers(raw_response, raw_length, response, &headers);
    if (result != 0) return -7;
    result = http_decode_response(raw_response, raw_length, response, &headers);
    if (result == 1) return -5;
    if (result == -2) return -6;
    if (result != 0) return -7;
    return 0;
}

int http_get(const char* hostname, const char* path, uint16_t port,
    uint32_t timeout_ms, http_response_t* response) {
    http_request_t request;
    request.method = HTTP_METHOD_GET;
    request.headers = 0;
    request.header_count = 0U;
    request.body = 0;
    request.body_length = 0U;
    request.body_read = 0;
    request.body_context = 0;
    return http_request(hostname, path, port, timeout_ms, &request, response);
}
