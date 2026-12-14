#ifndef PRISMOS_GUI_FILE_DIALOG_H
#define PRISMOS_GUI_FILE_DIALOG_H

#include "apps/gui_user/sdk.h"

enum { FILE_DIALOG_OPEN, FILE_DIALOG_SAVE, FILE_DIALOG_FOLDER };
enum { FILE_DIALOG_ACTIVE, FILE_DIALOG_ACCEPTED, FILE_DIALOG_CANCELLED };

typedef struct {
    GuiDirectory directory;
    char name[GUI_PATH_MAX], result[GUI_PATH_MAX], message[GUI_TEXT_MAX];
    uint32_t cursor, selected, top, visible_rows;
    int mode, focus_name;
} GuiFileDialog;

void file_dialog_begin(GuiFileDialog* dialog, int mode, const char* directory, const char* name);
void file_dialog_scene(GuiFileDialog* dialog, GuiScene* scene, uint32_t width, uint32_t height);
int file_dialog_event(GuiFileDialog* dialog, const GuiEvent* event);

#endif
