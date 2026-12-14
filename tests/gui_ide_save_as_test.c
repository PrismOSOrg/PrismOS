#include <assert.h>
#include <stdio.h>
#include <string.h>

#define _start ide_app_test_start
#include "apps/gui_user/ide.c"
#undef _start

static int write_result;
static GuiIdeWrite written;

int gui_call(uint32_t operation, void* value, uint32_t extra) {
    (void)extra;
    assert(operation == GUI_SERVICE_IDE_WRITE);
    written = *(GuiIdeWrite*)value;
    return write_result;
}
void gui_copy(char* dst, const char* src, uint32_t capacity) {
    if (capacity != 0U) snprintf(dst, capacity, "%s", src);
}
void gui_append(char* dst, const char* src, uint32_t capacity) {
    size_t n = strlen(dst);
    if (n < capacity) gui_copy(dst + n, src, capacity - (uint32_t)n);
}

int main(void) {
    static Ide ide;
    Document* d = &ide.tabs[0];
    ide.active = 0U;
    strcpy(d->path, "/DATA/PROJ/MAIN.C");
    strcpy(d->text, "a\nb");
    d->length = 3U;
    d->crlf = 1;
    d->revision = 2U;
    d->saved = 1U;
    strcpy(ide.file_dialog.result, "/DATA/PROJ/COPY.C");

    write_result = 1;
    save_as(&ide, 0U);
    assert(ide.prompt == PROMPT_SAVE_AS_OVERWRITE && written.overwrite == 0U);
    assert(strcmp(d->path, "/DATA/PROJ/MAIN.C") == 0 && dirty(d));
    assert(written.size == 4U && memcmp(written.data, "a\r\nb", 4U) == 0);

    write_result = -1;
    save_as(&ide, 1U);
    assert(strcmp(d->path, "/DATA/PROJ/MAIN.C") == 0 && dirty(d));
    write_result = 0;
    save_as(&ide, 1U);
    assert(written.overwrite == 1U && strcmp(d->path, "/DATA/PROJ/COPY.C") == 0 && !dirty(d));

    strcpy(ide.file_dialog.result, "/DATA/PROJ/OTHER.C");
    strcpy(ide.tabs[1].path, "/DATA/PROJ/OTHER.C");
    written.size = 999U;
    save_as(&ide, 0U);
    assert(written.size == 999U && strcmp(d->path, "/DATA/PROJ/COPY.C") == 0);
    strcpy(ide.file_dialog.result, "/OUTSIDE.C");
    save_as(&ide, 0U);
    assert(written.size == 999U && strcmp(d->path, "/DATA/PROJ/COPY.C") == 0);
    return 0;
}
