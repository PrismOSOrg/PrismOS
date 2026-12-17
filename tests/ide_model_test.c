#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "apps/ide_model.h"

static void manifests(void) {
    const char valid[] = "PRISMIDE 1\r\nNAME=DEMO\r\nSOURCE=START.C\r\nTARGET=PDR";
    IdeProject project;
    assert(ide_manifest_parse(valid, sizeof(valid) - 1U, &project) == IDE_MANIFEST_OK);
    assert(!strcmp(project.name, "DEMO") && !strcmp(project.source, "START.C"));
    assert(project.target == IDE_TARGET_PDR && project.api_version == 0U);
    char saved[IDE_MANIFEST_MAX];
    uint32_t length = ide_manifest_format(saved, &project);
    assert(length == strlen(saved));
    assert(!strcmp(saved, "PRISMIDE 1\nNAME=DEMO\nSOURCE=START.C\nTARGET=PDR\n"));
    const char application[] = "PRISMIDE 1\nNAME=DEMO\nSOURCE=MAIN.C\nTARGET=APPLICATION\nAPI=1\n";
    assert(ide_manifest_parse(application, sizeof(application) - 1U, &project) == IDE_MANIFEST_OK);
    assert(project.target == IDE_TARGET_APPLICATION && project.api_version == 1U);
    assert(ide_manifest_format(saved, &project) == sizeof(application) - 1U && !strcmp(saved, application));
    const char newer[] = "PRISMIDE 1\nNAME=DEMO\nSOURCE=MAIN.C\nTARGET=APPLICATION\nAPI=2";
    assert(ide_manifest_parse(newer, sizeof(newer) - 1U, &project) == IDE_MANIFEST_UNSUPPORTED_API);
    const char gui[] = "PRISMIDE 1\nNAME=DEMO\nSOURCE=MAIN.C\nTARGET=GUI\nAPI=1\n";
    assert(ide_manifest_parse(gui, sizeof(gui) - 1U, &project) == IDE_MANIFEST_OK);
    assert(project.target == IDE_TARGET_GUI && project.api_version == 1U);
    assert(ide_manifest_format(saved, &project) == sizeof(gui) - 1U && !strcmp(saved, gui));
    const char* invalid[] = {
        "PRISMIDE 2\nNAME=DEMO\nSOURCE=MAIN.C\nTARGET=APP",
        "PRISMIDE 1\nNAME=DEMO\nSOURCE=../MAIN.C\nTARGET=APP",
        "PRISMIDE 1\nNAME=DEMO\nSOURCE=MAIN.H\nTARGET=APP",
        "PRISMIDE 1\nNAME=DEMO\nSOURCE=MAIN.C\nTARGET=GUI",
        "PRISMIDE 1\nNAME=DEMO\nSOURCE=MAIN.C\nTARGET=APPLICATION",
        "PRISMIDE 1\nNAME=DEMO\nSOURCE=MAIN.C\nTARGET=APPLICATION\nAPI=1\nEXTRA=1",
        "PRISMIDE 1\nNAME=DEMO\nSOURCE=MAIN.C\nTARGET=APP\nAPI=1",
        "PRISMIDE 1\nNAME=DEMO\nSOURCE=MAIN.C\nTARGET=PDR\nEXTRA=1",
        "PRISMIDE 1\nNAME=DEMO\nSOURCE=MAIN.C\nTARGET=APP\r"
    };
    for (uint32_t i = 0U; i < sizeof(invalid) / sizeof(invalid[0]); i++)
        assert(ide_manifest_parse(invalid[i], strlen(invalid[i]), &project) == IDE_MANIFEST_INVALID);
    const char recent[] = IDE_RECENT_PREFIX "DEMO\n";
    char name[9];
    assert(ide_recent_parse(recent, sizeof(recent) - 1U, name) && !strcmp(name, "DEMO"));
    const char bad_recent[] = IDE_RECENT_PREFIX "../DEMO\n";
    assert(!ide_recent_parse(bad_recent, sizeof(bad_recent) - 1U, name));
}

static void paths_and_text(void) {
    char path[GUI_PATH_MAX];
    assert(ide_path("/DATA/FIRST", 1));
    assert(ide_join(path, "/DATA/FIRST/INC", "LIB-1.H"));
    assert(!strcmp(path, "/DATA/FIRST/INC/LIB-1.H"));
    assert(!ide_path("/DATA/FIRST/../ELSE", 0) && !ide_path("/DATA/FIRST//MAIN.C", 0));
    assert(!ide_path("/DATA/FIRST/INC", 1) && !ide_path("/DATA/X.Y", 1));
    assert(!ide_path("/DESKTOP/IDE.C", 0) && !ide_path("/DATA/FIRST/", 0));
    assert(!ide_join(path, "/DATA/GAME", "TOOLONGGG.C"));
    assert(!ide_join(path, "/DATA/GAME", "A.LONG"));

    static char raw[IDE_SOURCE_MAX + 1U], text[IDE_SOURCE_MAX + 1U];
    uint32_t length;
    int crlf;
    memset(raw, 'x', sizeof(raw));
    assert(ide_text_decode(text, raw, sizeof(raw), &length, &crlf) == IDE_TEXT_TOO_LARGE);
    assert(ide_text_decode(text, raw, sizeof(raw) - 1U, &length, &crlf) == IDE_TEXT_OK);
    assert(length == IDE_SOURCE_MAX && text[length] == '\0' && !crlf);
    assert(ide_text_decode(text, "a\r\nb", 4U, &length, &crlf) == IDE_TEXT_OK);
    assert(length == 3U && crlf && !strcmp(text, "a\nb"));
    assert(ide_text_decode(text, "\t\r\n", 3U, &length, &crlf) == IDE_TEXT_OK);
    assert(length == 2U && crlf && !strcmp(text, "\t\n"));
    assert(ide_text_decode(text, "", 0U, &length, &crlf) == IDE_TEXT_OK && length == 0U);
    assert(ide_text_decode(text, "a\0b", 3U, &length, &crlf) == IDE_TEXT_UNSUPPORTED);
    assert(ide_text_decode(text, "a\nb\r\n", 5U, &length, &crlf) == IDE_TEXT_MIXED_EOL);
}

static void lexical_tokens(void) {
    const char text[] = "int integer 0xABC 1.55 \"a\\\"b\" // foo\nreturn";
    const int expected[] = {IDE_KEYWORD, IDE_SPACE, IDE_IDENTIFIER, IDE_SPACE, IDE_NUMBER,
        IDE_SPACE, IDE_NUMBER, IDE_SPACE, IDE_STRING, IDE_SPACE, IDE_COMMENT, IDE_SPACE, IDE_KEYWORD};
    uint32_t i = 0U;
    for (uint32_t j = 0U; j < sizeof(expected) / sizeof(expected[0]); j++) {
        int kind;
        uint32_t length = ide_token(text + i, (sizeof(text) - 1U) - i, &kind);
        assert(length != 0U && kind == expected[j]);
        i += length;
    }
    assert(i == sizeof(text) - 1U);
    const char* oop[] = {"interface", "where", "public", "private", "protected", "virtual",
        "override", "abstract", "static", "new", "this", "base", "null", "get", "set"};
    for (uint32_t j = 0U; j < sizeof(oop) / sizeof(oop[0]); j++) {
        int kind;
        uint32_t length = ide_token(oop[j], strlen(oop[j]), &kind);
        assert(length == strlen(oop[j]) && kind == IDE_KEYWORD);
    }
    const char* builtins[] = {"string_len", "input_eq", "driver_dma_alloc_below",
        "app_data_save", "gui_set_text"};
    for (uint32_t j = 0U; j < sizeof(builtins) / sizeof(builtins[0]); j++) {
        int kind;
        assert(ide_token(builtins[j], strlen(builtins[j]), &kind) == strlen(builtins[j]));
        assert(kind == IDE_BUILTIN);
    }
    int kind;
    assert(ide_token("#include \"PRISMGUI.H\"", 21U, &kind) == 8U && kind == IDE_DIRECTIVE);
    assert(ide_token("// class GuiWindow", 18U, &kind) == 18U && kind == IDE_COMMENT);
    assert(ide_token("\"interface\"", 11U, &kind) == 11U && kind == IDE_STRING);
    assert(ide_token("gui_set_text_extra", 18U, &kind) == 18U && kind == IDE_IDENTIFIER);
}

int main(void) {
    manifests();
    paths_and_text();
    lexical_tokens();
    puts("PrismIDE model tests passed");
}
