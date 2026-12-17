#ifndef PRISMOS_APPS_IDE_MODEL_H
#define PRISMOS_APPS_IDE_MODEL_H

#include "apps/gui_protocol.h"

#define IDE_MANIFEST "PROJECT.PRJ"
#define IDE_GUI_LAYOUT "LAYOUT.H"
#define IDE_GUI_LIBRARY "PRISMGUI.H"
#define IDE_MANIFEST_MAX 96U
#define IDE_SOURCE_MAX GUI_FILE_SEGMENT_SIZE
#define IDE_PROJECT_BASE "/DATA/"
#define IDE_RECENT_PATH "/DATA/IDERECNT.DAT"
#define IDE_RECENT_PREFIX "PRISMIDE-RECENT 1\n"

enum { IDE_TARGET_APP, IDE_TARGET_PDR, IDE_TARGET_APPLICATION, IDE_TARGET_GUI };
enum { IDE_MANIFEST_INVALID, IDE_MANIFEST_OK, IDE_MANIFEST_UNSUPPORTED_API };
enum { IDE_TEXT_OK, IDE_TEXT_TOO_LARGE, IDE_TEXT_UNSUPPORTED, IDE_TEXT_MIXED_EOL };
enum { IDE_SPACE, IDE_IDENTIFIER, IDE_KEYWORD, IDE_STRING, IDE_NUMBER, IDE_COMMENT, IDE_OPERATOR,
    IDE_BUILTIN, IDE_DIRECTIVE };

typedef struct {
    char name[9], source[13];
    uint32_t target, api_version;
} IdeProject;

uint32_t ide_length(const char* text);
int ide_equal(const char* a, const char* b);
void ide_upper(char* text);
int ide_name(const char* name, int folder);
int ide_source(const char* name);
const char* ide_leaf(const char* path);
int ide_path(const char* path, int root_only);
int ide_join(char out[GUI_PATH_MAX], const char* parent, const char* name);
int ide_manifest_parse(const char* text, uint32_t size, IdeProject* project);
uint32_t ide_manifest_format(char out[IDE_MANIFEST_MAX], const IdeProject* project);
int ide_recent_parse(const char* data, uint32_t size, char name[9]);
int ide_text_decode(char* out, const char* raw, uint32_t size, uint32_t* length, int* crlf);
uint32_t ide_token(const char* text, uint32_t available, int* kind);
int ide_ident(char c);
extern const char* const ide_keywords[];
extern const char* const ide_builtins[];
extern const char ide_application_starter[];
extern const char ide_gui_starter[], ide_gui_layout[], ide_gui_library[];

#endif
