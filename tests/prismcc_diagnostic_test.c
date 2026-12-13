#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "apps/prismcc_runtime.h"

static const char* main_source;
static const char* include_source;
static int fail_write;

int vfs_read_file(const char* path, char* out, uint32_t capacity, uint32_t* size) {
    const char* name = strrchr(path, '/');
    const char* source = strcmp(name, "/MAIN.C") == 0 ? main_source :
        strcmp(name, "/INC.H") == 0 ? include_source : 0;
    if (source == 0 || strlen(source) >= capacity) return -1;
    *size = (uint32_t)strlen(source);
    memcpy(out, source, *size + 1U);
    return 0;
}

int vfs_read_file_segment(const char* path, uint32_t offset, char* out, uint32_t capacity,
    uint32_t* size, uint32_t* total) {
    assert(offset == 0U);
    int result = vfs_read_file(path, out, capacity, size);
    if (result == 0) *total = *size;
    return result;
}

int vfs_normalize_path(const char* cwd, const char* input, char* out, uint32_t capacity) {
    if (strcmp(input, "INC.H") != 0 && strcmp(input, "/INC.H") != 0) return -1;
    if (*input == '/' || strcmp(cwd, "/") == 0)
        return snprintf(out, capacity, "/INC.H") < (int)capacity ? 0 : -1;
    return snprintf(out, capacity, "%s/INC.H", cwd) < (int)capacity ? 0 : -1;
}

int vfs_write_file(const char* path, const char* data, uint32_t size, int append) {
    (void)path;
    (void)data;
    (void)size;
    (void)append;
    return fail_write ? -1 : 0;
}

int vfs_replace_file(const char* path, const char* data, uint32_t size, int overwrite) {
    (void)overwrite;
    if (fail_write == 2) return 1;
    return vfs_write_file(path, data, size, 0);
}

void log_write(const char* level, const char* file, int line, const char* message) {
    (void)level;
    (void)file;
    (void)line;
    (void)message;
}

static void expect_location(const char* source, const char* include, const char* path,
    uint32_t line, uint32_t column) {
    PrismCCDiagnostic diagnostic;
    char error[128];
    main_source = source;
    include_source = include;
    assert(prismcc_compile_file_diagnostic("/MAIN.C", "/MAIN.APP", error, sizeof(error),
        &diagnostic) != 0);
    assert(strcmp(diagnostic.path, path) == 0);
    assert(diagnostic.line == line);
    assert(diagnostic.column == column);
    assert(strstr(error, "unexpected character") != 0);
}

int main(void) {
    PrismCCDiagnostic diagnostic;
    char error[128];
    char many_includes[8192];
    uint32_t length = 0U;
    expect_location("int main() {\n\n  @\n}\n", 0, "/MAIN.C", 3U, 3U);
    expect_location("#include \"INC.H\"\nint main() {\n @\n}\n",
        "int helper() { return 1; }\n", "/MAIN.C", 3U, 2U);
    expect_location("#include \"INC.H\"\nint main() { return 0; }\n",
        "\n  @\n", "/INC.H", 2U, 3U);
    main_source = "int main() {\n return 0;\n";
    assert(prismcc_compile_file_diagnostic("/MAIN.C", "/MAIN.APP", error, sizeof(error),
        &diagnostic) != 0);
    assert(strcmp(diagnostic.path, "/MAIN.C") == 0);
    assert(diagnostic.line == 3U && diagnostic.column == 1U);
    main_source = "int main() { return missing; }\n";
    assert(prismcc_compile_file_diagnostic("/MAIN.C", "/MAIN.APP", error, sizeof(error),
        &diagnostic) != 0);
    assert(diagnostic.path[0] == '\0' && diagnostic.line == 0U && diagnostic.column == 0U);
    for (uint32_t i = 0U; i < 260U; i++) {
        const char directive[] = "#include \"INC.H\"\n";
        memcpy(many_includes + length, directive, sizeof(directive) - 1U);
        length += sizeof(directive) - 1U;
    }
    memcpy(many_includes + length, "@\n", 3U);
    main_source = many_includes;
    include_source = "\n";
    assert(prismcc_compile_file_diagnostic("/MAIN.C", "/MAIN.APP", error, sizeof(error),
        &diagnostic) != 0);
    assert(strcmp(error, "unexpected character") == 0);
    assert(diagnostic.path[0] == '\0' && diagnostic.line == 0U && diagnostic.column == 0U);
    main_source = "int main() { return 0; }\n";
    fail_write = 1;
    assert(prismcc_compile_file_diagnostic("/MAIN.C", "/MAIN.APP", error, sizeof(error),
        &diagnostic) != 0);
    assert(strcmp(error, "failed to write app output") == 0);
    assert(diagnostic.path[0] == '\0' && diagnostic.line == 0U && diagnostic.column == 0U);
    fail_write = 0;
    assert(prismcc_compile_file("/MAIN.C", "/MAIN.APP", error, sizeof(error)) == 0);
    const uint8_t* preview;
    uint32_t preview_size;
    fail_write = 1;
    assert(prismcc_compile_preview("/DATA/DEMO", "/DATA/DEMO/MAIN.C", &preview,
        &preview_size, error, sizeof(error), &diagnostic) == PRISMCC_PROJECT_OK);
    assert(preview_size > 4U && memcmp(preview, "BCVM", 4U) == 0);
    fail_write = 0;
    assert(prismcc_compile_project("/DATA/DEMO", "/DATA/DEMO/MAIN.C", "/DATA/DEMO/BUILD.APP",
        0, error, sizeof(error), &diagnostic) == PRISMCC_PROJECT_OK);
    fail_write = 2;
    assert(prismcc_compile_project("/DATA/DEMO", "/DATA/DEMO/MAIN.C", "/DATA/DEMO/BUILD.APP",
        0, error, sizeof(error), &diagnostic) == PRISMCC_PROJECT_OUTPUT_EXISTS);
    fail_write = 1;
    assert(prismcc_compile_project("/DATA/DEMO", "/DATA/DEMO/MAIN.C", "/DATA/DEMO/BUILD.APP",
        1, error, sizeof(error), &diagnostic) == PRISMCC_PROJECT_OUTPUT_ERROR);
    main_source = "#include \"/INC.H\"\nint main() { return 0; }\n";
    assert(prismcc_compile_project("/DATA/DEMO", "/DATA/DEMO/MAIN.C", "/DATA/DEMO/BUILD.APP",
        0, error, sizeof(error), &diagnostic) == PRISMCC_PROJECT_COMPILE_ERROR);
    assert(strcmp(error, "include must remain inside the project") == 0);
    main_source = "#include \"INC.H\"\nint main() { return 0; }\n";
    include_source = 0;
    assert(prismcc_compile_project("/DATA/DEMO", "/DATA/DEMO/MAIN.C", "/DATA/DEMO/BUILD.APP",
        0, error, sizeof(error), &diagnostic) == PRISMCC_PROJECT_READ_ERROR);
    main_source = "int main() { return (((((((((((((1))))))))))))); }\n";
    assert(prismcc_compile_project("/DATA/DEMO", "/DATA/DEMO/MAIN.C", "/DATA/DEMO/BUILD.APP",
        0, error, sizeof(error), &diagnostic) == PRISMCC_PROJECT_COMPILE_ERROR);
    assert(strstr(error, "nests too deeply") != 0);
    puts("prismcc diagnostics: ok");
    return 0;
}
