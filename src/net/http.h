#ifndef PRISMOS_NET_HTTP_H
#define PRISMOS_NET_HTTP_H

#include <stdint.h>

#define HTTP_MAX_BODY_SIZE 8192U
#define HTTP_CONTENT_TYPE_SIZE 64U
#define HTTP_MAX_HEADERS 16U

typedef enum {
    HTTP_METHOD_GET = 0,
    HTTP_METHOD_POST,
    HTTP_METHOD_PUT,
    HTTP_METHOD_DELETE
} http_method_t;

typedef struct {
    const char* name;
    const char* value;
} http_header_t;

/*
 * The callback must return 0 and set *out_length to the number of bytes read.
 * It is called only while bytes remain, with capacity no greater than the
 * remaining Content-Length. Returning zero bytes before the declared length
 * is an error.
 */
typedef int (*http_body_read_fn)(void* context, uint8_t* buffer,
    uint32_t capacity, uint32_t* out_length);

typedef struct {
    uint16_t status_code;
    uint32_t body_length;
    uint8_t* body;
    uint32_t body_capacity;
    char content_type[HTTP_CONTENT_TYPE_SIZE];
} http_response_t;

typedef struct {
    http_method_t method;
    const http_header_t* headers;
    uint32_t header_count;
    const uint8_t* body;
    uint32_t body_length;
    http_body_read_fn body_read;
    void* body_context;
} http_request_t;

/* HTTP/1.0 request over TCP. HTTPS/TLS is intentionally not included. */
int http_request(const char* hostname, const char* path, uint16_t port,
    uint32_t timeout_ms, const http_request_t* request, http_response_t* response);

/* HTTP/1.0 GET over TCP. HTTPS/TLS is intentionally not included. */
int http_get(const char* hostname, const char* path, uint16_t port,
    uint32_t timeout_ms, http_response_t* response);

#endif
