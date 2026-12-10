#include "platform/pty.h"

#include "platform/process.h"

int32_t pty_dispatch(uint32_t pid, uint32_t operation, uint32_t request_address) {
    PtyRequest request;
    uint8_t bytes[PTY_TRANSFER_MAX];
    int result;
    if (process_copy_from(pid, &request, request_address, sizeof(request)) != 0) return PTY_ERROR;
    switch (operation) {
        case PTY_OP_READ:
            if (request.length > sizeof(bytes)) request.length = sizeof(bytes);
            result = pty_peek(request.id, pid, bytes, request.length);
            if (result <= 0) return result;
            if (process_copy_to(pid, request.address, bytes, (uint32_t)result) != 0) return PTY_ERROR;
            return pty_read(request.id, pid, bytes, (uint32_t)result);
        case PTY_OP_WRITE:
            if (request.length > sizeof(bytes)) request.length = sizeof(bytes);
            if (request.length != 0U
                && process_copy_from(pid, bytes, request.address, request.length) != 0) return PTY_ERROR;
            return pty_write(request.id, pid, bytes, request.length);
        case PTY_OP_GET_SIZE: {
            PtySize size;
            result = pty_get_size(request.id, pid, &size);
            if (result != 0) return result;
            return process_copy_to(pid, request.address, &size, sizeof(size));
        }
        case PTY_OP_RESIZE:
            return pty_resize(request.id, pid, request.columns, request.rows);
        case PTY_OP_CLOSE:
            return pty_close(request.id, pid);
        default:
            return PTY_ERROR;
    }
}
