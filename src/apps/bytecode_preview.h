#ifndef PRISMOS_APPS_BYTECODE_PREVIEW_H
#define PRISMOS_APPS_BYTECODE_PREVIEW_H

#include <stdint.h>

#define BCVM_PREVIEW_OUTPUT_MAX 4096U
#define BCVM_PREVIEW_INPUT_MAX 127U

enum {
    BCVM_PREVIEW_RUNNING, BCVM_PREVIEW_TEXT, BCVM_PREVIEW_INTEGER, BCVM_PREVIEW_KEY,
    BCVM_PREVIEW_EXITED, BCVM_PREVIEW_STOPPED, BCVM_PREVIEW_FAULT,
    BCVM_PREVIEW_STEP_LIMIT, BCVM_PREVIEW_UNSUPPORTED
};

typedef struct {
    uint32_t state, length, truncated;
    int32_t exit_code;
    char output[BCVM_PREVIEW_OUTPUT_MAX + 1U];
} BcvmPreview;

typedef struct {
    uint32_t length;
    char data[BCVM_PREVIEW_INPUT_MAX];
} BcvmPreviewInput;

#endif
