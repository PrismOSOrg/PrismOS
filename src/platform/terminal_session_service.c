#include "platform/terminal_session.h"

#include "apps/app_loader.h"
#include "debug/log.h"
#include "filesystem/vfs.h"
#include "platform/process.h"
#include "platform/terminal_session_protocol.h"

static int valid_path(const char* path) {
    if (path[0] != '/') return 0;
    for (uint32_t i = 0U; i < TERMINAL_SESSION_PATH_MAX; i++) {
        unsigned char c = (unsigned char)path[i];
        if (c == 0U) return 1;
        if (c < 32U || c > 126U) return 0;
    }
    return 0;
}

int32_t terminal_session_dispatch(uint32_t pid, uint32_t operation, uint32_t address) {
    TerminalSessionRequest request;
    if (process_copy_from(pid, &request, address, sizeof(request)) != 0) return -1;
    if (operation == TERMINAL_SESSION_CLOSE) return terminal_session_close(pid, request.id);
    if (operation == TERMINAL_SESSION_SELF) {
        if (terminal_session_for_child(pid, &request.id) != 0) return -1;
        request.pid = pid;
        return process_copy_to(pid, address, &request, sizeof(request));
    }
    if (operation == TERMINAL_SESSION_OPEN) {
        app_loader_image_t image;
        char path[TERMINAL_SESSION_PATH_MAX];
        if (!valid_path(request.path) || request.columns == 0U || request.rows == 0U
            || process_copy_to(pid, address, &request, sizeof(request)) != 0
            || vfs_normalize_path("/", request.path, path, sizeof(path)) != 0
            || app_loader_load_image(path, &image) != 0
            || image.header.flags != PRISM_APP_FLAG_TERMINAL
            || terminal_session_open(pid, image.image, image.image_size, image.entry_offset,
                request.columns, request.rows, &request.id, &request.pid) != 0) return -1;
        if (process_copy_to(pid, address, &request, sizeof(request)) == 0) return 0;
        if (terminal_session_close(pid, request.id) != 0)
            ERROR_LOG("could not roll back terminal session after failed response");
        return -1;
    }
    return -1;
}
