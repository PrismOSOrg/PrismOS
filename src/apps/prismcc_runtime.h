#ifndef PRISMOS_APPS_PRISMCC_RUNTIME_H
#define PRISMOS_APPS_PRISMCC_RUNTIME_H

#include <stdint.h>

#define PRISMCC_DIAGNOSTIC_PATH_MAX 128U

typedef struct {
    char path[PRISMCC_DIAGNOSTIC_PATH_MAX];
    uint32_t line;
    uint32_t column;
} PrismCCDiagnostic;

/* Locations are 1-based byte positions; zero means unavailable. The compiler
 * reports locations for lexical errors and expected-token errors only. */
int prismcc_compile_file_diagnostic(const char* abs_input_path, const char* abs_output_path,
    char* out_error, uint32_t out_error_capacity, PrismCCDiagnostic* diagnostic);
enum {
    PRISMCC_PROJECT_OK, PRISMCC_PROJECT_COMPILE_ERROR, PRISMCC_PROJECT_READ_ERROR,
    PRISMCC_PROJECT_OUTPUT_ERROR, PRISMCC_PROJECT_OUTPUT_EXISTS
};
int prismcc_compile_project(const char* root, const char* input, const char* output,
    uint32_t api_version, int gui, int overwrite, char* error, uint32_t capacity, PrismCCDiagnostic* diagnostic);
/* Image points to compiler-owned storage until the next compilation. */
int prismcc_compile_preview(const char* root, const char* input, uint32_t api_version, int gui, const uint8_t** image,
    uint32_t* image_size, char* error, uint32_t capacity, PrismCCDiagnostic* diagnostic);
int prismcc_compile_file(const char* abs_input_path, const char* abs_output_path, char* out_error, uint32_t out_error_capacity);

#endif
