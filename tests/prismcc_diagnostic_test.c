#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "apps/prismcc_runtime.h"
#include "apps/app_format.h"
#include "apps/application_api.h"
#include "apps/ide_model.h"

static const char* main_source;
static const char* include_source;
static int fail_write;
static uint8_t package_header[PRISM_APP_HEADER_SIZE + BCVM_IMAGE_HEADER_SIZE];

int vfs_read_file(const char* path, char* out, uint32_t capacity, uint32_t* size) {
    const char* name = strrchr(path, '/');
    const char* source = strcmp(name, "/MAIN.C") == 0 ? main_source :
        strcmp(name, "/INC.H") == 0 || strcmp(name, "/" IDE_GUI_LAYOUT) == 0 ? include_source :
        strcmp(name, "/" IDE_GUI_LIBRARY) == 0 ? ide_gui_library : 0;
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
    if (strcmp(input, IDE_GUI_LAYOUT) == 0 || strcmp(input, IDE_GUI_LIBRARY) == 0)
        return snprintf(out, capacity, "%s%s%s", cwd, cwd[strlen(cwd) - 1U] == '/' ? "" : "/", input)
            < (int)capacity ? 0 : -1;
    if (strcmp(input, "INC.H") != 0 && strcmp(input, "/INC.H") != 0) return -1;
    if (*input == '/' || strcmp(cwd, "/") == 0)
        return snprintf(out, capacity, "/INC.H") < (int)capacity ? 0 : -1;
    return snprintf(out, capacity, "%s/INC.H", cwd) < (int)capacity ? 0 : -1;
}

int vfs_write_file(const char* path, const char* data, uint32_t size, int append) {
    (void)append;
    if (!fail_write && size >= sizeof(package_header)) {
        assert(strstr(path, ".APP") != 0);
        memcpy(package_header, data, sizeof(package_header));
    }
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
    assert(prismcc_compile_preview("/DATA/DEMO", "/DATA/DEMO/MAIN.C", 0U, 0, &preview,
        &preview_size, error, sizeof(error), &diagnostic) == PRISMCC_PROJECT_OK);
    assert(preview_size > 4U && memcmp(preview, "BCVM", 4U) == 0);
    fail_write = 0;
    assert(prismcc_compile_project("/DATA/DEMO", "/DATA/DEMO/MAIN.C", "/DATA/DEMO/BUILD.APP",
        0U, 0, 0, error, sizeof(error), &diagnostic) == PRISMCC_PROJECT_OK);
    assert(package_header[PRISM_APP_HEADER_SIZE + 4U] == BCVM_VERSION);
    fail_write = 2;
    assert(prismcc_compile_project("/DATA/DEMO", "/DATA/DEMO/MAIN.C", "/DATA/DEMO/BUILD.APP",
        0U, 0, 0, error, sizeof(error), &diagnostic) == PRISMCC_PROJECT_OUTPUT_EXISTS);
    fail_write = 1;
    assert(prismcc_compile_project("/DATA/DEMO", "/DATA/DEMO/MAIN.C", "/DATA/DEMO/BUILD.APP",
        0U, 0, 1, error, sizeof(error), &diagnostic) == PRISMCC_PROJECT_OUTPUT_ERROR);
    main_source = "#include \"/INC.H\"\nint main() { return 0; }\n";
    assert(prismcc_compile_project("/DATA/DEMO", "/DATA/DEMO/MAIN.C", "/DATA/DEMO/BUILD.APP",
        0U, 0, 0, error, sizeof(error), &diagnostic) == PRISMCC_PROJECT_COMPILE_ERROR);
    assert(strcmp(error, "include must remain inside the project") == 0);
    main_source = "#include \"INC.H\"\nint main() { return 0; }\n";
    include_source = 0;
    assert(prismcc_compile_project("/DATA/DEMO", "/DATA/DEMO/MAIN.C", "/DATA/DEMO/BUILD.APP",
        0U, 0, 0, error, sizeof(error), &diagnostic) == PRISMCC_PROJECT_READ_ERROR);
    main_source = "int main() { return (((((((((((((1))))))))))))); }\n";
    assert(prismcc_compile_project("/DATA/DEMO", "/DATA/DEMO/MAIN.C", "/DATA/DEMO/BUILD.APP",
        0U, 0, 0, error, sizeof(error), &diagnostic) == PRISMCC_PROJECT_COMPILE_ERROR);
    assert(strstr(error, "nests too deeply") != 0);

    fail_write = 0;
    main_source = ide_application_starter;
    assert(prismcc_compile_project("/DATA/DEMO", "/DATA/DEMO/MAIN.C", "/DATA/DEMO/PROGRAM.APP",
        PRISM_APPLICATION_API, 0, 0, error, sizeof(error), &diagnostic) == PRISMCC_PROJECT_OK);
    assert(package_header[PRISM_APP_HEADER_SIZE + 4U] == BCVM_APPLICATION_VERSION);
    assert(package_header[PRISM_APP_HEADER_SIZE + 6U] == PRISM_APPLICATION_API);
    assert(prismcc_compile_file("/MAIN.C", "/MAIN.APP", error, sizeof(error)) != 0);
    fail_write = 1;
    assert(prismcc_compile_preview("/DATA/DEMO", "/DATA/DEMO/MAIN.C", PRISM_APPLICATION_API, 0,
        &preview, &preview_size, error, sizeof(error), &diagnostic) == PRISMCC_PROJECT_OK);
    assert(preview[4] == BCVM_APPLICATION_VERSION && preview[6] == PRISM_APPLICATION_API);
    assert(prismcc_compile_preview("/DATA/DEMO", "/DATA/DEMO/MAIN.C", 99U, 0,
        &preview, &preview_size, error, sizeof(error), &diagnostic) == PRISMCC_PROJECT_COMPILE_ERROR);
    const char* bad_apps[] = {"int main() {\n    return app_data_save(123);\n}\n",
        "int main() {\n    return file_exists(\"/MAIN.C\");\n}\n",
        "int main(int arg) { return arg; }\n"};
    const char* messages[] = {"string argument", "not available", "int main()"};
    for (uint32_t i = 0U; i < sizeof(bad_apps) / sizeof(bad_apps[0]); i++) {
        main_source = bad_apps[i];
        assert(prismcc_compile_preview("/DATA/DEMO", "/DATA/DEMO/MAIN.C", PRISM_APPLICATION_API, 0,
            &preview, &preview_size, error, sizeof(error), &diagnostic) == PRISMCC_PROJECT_COMPILE_ERROR);
        assert(strstr(error, messages[i]) != 0 && diagnostic.line == (i < 2U ? 2U : 1U));
    }

    fail_write = 0;
    main_source = ide_gui_starter;
    include_source = ide_gui_layout;
    assert(prismcc_compile_project("/DATA/DEMO", "/DATA/DEMO/MAIN.C", "/DATA/DEMO/WINDOW.APP",
        PRISM_APPLICATION_API, 1, 0, error, sizeof(error), &diagnostic) == PRISMCC_PROJECT_OK);
    assert(package_header[6] == PRISM_APP_FLAGS_GUI_VM);
    assert(package_header[PRISM_APP_HEADER_SIZE + 4U] == BCVM_GUI_VERSION);
    assert(prismcc_compile_preview("/DATA/DEMO", "/DATA/DEMO/MAIN.C", PRISM_APPLICATION_API, 0,
        &preview, &preview_size, error, sizeof(error), &diagnostic) == PRISMCC_PROJECT_COMPILE_ERROR);
    assert(strstr(error, "unavailable for this Application type"));
    include_source = "void build_ui() { gui_button(\"not an ID\", \"Button\"); }\n";
    assert(prismcc_compile_preview("/DATA/DEMO", "/DATA/DEMO/MAIN.C", PRISM_APPLICATION_API, 1,
        &preview, &preview_size, error, sizeof(error), &diagnostic) == PRISMCC_PROJECT_COMPILE_ERROR);
    assert(strstr(error, "integer control ID") && !strcmp(diagnostic.path, "/DATA/DEMO/" IDE_GUI_LAYOUT));
    puts("prismcc diagnostics: ok");
    return 0;
}
