#include "apps/gui_user/sdk.h"
#include "input/keyboard.h"

typedef struct {
    char app_id[GUI_APP_ID_MAX];
    char message[GUI_TEXT_MAX];
    uint32_t selected;
    uint32_t rows[4];
    int input_active;
} TaskManager;

static void render(TaskManager* state) {
    GuiScene scene;
    GuiTaskInfo task;
    char text[GUI_TEXT_MAX], number[11];
    gui_clear(&scene, sizeof(scene));
    gui_component(&scene, GUI_COMPONENT_LABEL, 0U, 12, 10, 490, 24, "Running applications");
    for (uint32_t i = 0U; i < 4U; i++) {
        gui_clear(&task, sizeof(task));
        task.index = i;
        state->rows[i] = 0U;
        if (gui_call(GUI_SERVICE_TASK_INFO, &task, 0U) != 0) continue;
        state->rows[i] = task.pid;
        gui_number(number, task.pid);
        gui_copy(text, task.pid == state->selected ? "> " : "  ", sizeof(text));
        gui_append(text, number, sizeof(text));
        gui_append(text, "  ", sizeof(text));
        gui_append(text, task.name, sizeof(text));
        gui_append(text, " (", sizeof(text));
        gui_append(text, task.id, sizeof(text));
        gui_append(text, ")", sizeof(text));
        gui_component(&scene, GUI_COMPONENT_ROW, 100U + i, 12, (uint16_t)(42U + i * 32U),
            490, 28, text);
    }
    gui_component(&scene, GUI_COMPONENT_LABEL, 0U, 12, 188, 490, 20, "Application ID");
    gui_component(&scene, GUI_COMPONENT_INPUT, 1U, 12, 212, 260, 32, state->app_id);
    gui_component(&scene, GUI_COMPONENT_BUTTON, 2U, 280, 212, 100, 32, "Open");
    gui_component(&scene, GUI_COMPONENT_BUTTON, 3U, 390, 212, 112, 32, "Close task");
    gui_component(&scene, GUI_COMPONENT_LABEL, 0U, 12, 258, 490, 24, state->message);
    (void)gui_call(GUI_SERVICE_PRESENT, &scene, 0U);
}

__attribute__((section(".entry"), noreturn))
void _start(void) {
    TaskManager state;
    GuiEvent event;
    gui_clear(&state, sizeof(state));
    gui_copy(state.message, "Select a task or enter an application ID.", sizeof(state.message));
    render(&state);
    for (;;) {
        int result = gui_call(GUI_SERVICE_POLL, &event, 0U);
        if (result > 0) {
            if (event.type == GUI_EVENT_CLICK) {
                if (event.id == 1U) state.input_active = 1;
                else if (event.id == 2U) {
                    if (gui_call(GUI_SERVICE_TASK_OPEN, state.app_id, 0U) == 0)
                        gui_copy(state.message, "Application opened.", sizeof(state.message));
                    else gui_copy(state.message, "Could not open application ID.", sizeof(state.message));
                } else if (event.id == 3U) {
                    if (state.selected == 0U)
                        gui_copy(state.message, "Select a running task.", sizeof(state.message));
                    else {
                        int closed = gui_call(GUI_SERVICE_TASK_CLOSE, 0, state.selected);
                        if (closed == 0) state.selected = 0U;
                        gui_copy(state.message, closed == 0 ? "Task closed." : closed == 1
                            ? "Close requested; check the app window." : "Could not close task.", sizeof(state.message));
                    }
                } else if (event.id >= 100U && event.id < 104U) {
                    state.selected = state.rows[event.id - 100U];
                    state.input_active = 0;
                }
            } else if (event.type == GUI_EVENT_KEY && state.input_active) {
                uint32_t length = 0U;
                while (state.app_id[length] != '\0') length++;
                if (event.key_type == KEY_EVENT_BACKSPACE && length > 0U) state.app_id[length - 1U] = '\0';
                else if (event.key_type == KEY_EVENT_CHARACTER
                    && ((event.character >= 'a' && event.character <= 'z')
                        || (event.character >= '0' && event.character <= '9'))
                    && length + 1U < sizeof(state.app_id)) {
                    state.app_id[length] = event.character;
                    state.app_id[length + 1U] = '\0';
                } else if (event.key_type == KEY_EVENT_ENTER) {
                    if (gui_call(GUI_SERVICE_TASK_OPEN, state.app_id, 0U) == 0)
                        gui_copy(state.message, "Application opened.", sizeof(state.message));
                    else gui_copy(state.message, "Could not open application ID.", sizeof(state.message));
                }
            }
            render(&state);
        }
        gui_yield();
    }
}
