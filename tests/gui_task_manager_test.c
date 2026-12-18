#include <assert.h>
#include <stdio.h>
#include <string.h>

#define _start task_manager_app_start
#include "apps/gui_user/task_manager.c"
#undef _start

static GuiScene presented;
static uint32_t task_count = 9U;

int gui_call(uint32_t operation, void* value, uint32_t extra) {
    (void)extra;
    if (operation == GUI_SERVICE_PRESENT) {
        presented = *(GuiScene*)value;
        return 0;
    }
    if (operation == GUI_SERVICE_TASK_INFO) {
        GuiTaskInfo* task = value;
        if (task->index >= task_count) return -1;
        task->pid = task->index + 1U;
        snprintf(task->name, sizeof(task->name), "Task%u", task->pid);
        snprintf(task->id, sizeof(task->id), "app");
        return 0;
    }
    return -1;
}

void gui_yield(void) {}
void gui_clear(void* value, uint32_t size) { memset(value, 0, size); }
void gui_copy(char* destination, const char* source, uint32_t capacity) {
    if (capacity != 0U) snprintf(destination, capacity, "%s", source);
}
void gui_append(char* destination, const char* source, uint32_t capacity) {
    uint32_t length = (uint32_t)strlen(destination);
    if (length < capacity) gui_copy(destination + length, source, capacity - length);
}
void gui_number(char* output, uint32_t number) { sprintf(output, "%u", number); }
void gui_component(GuiScene* scene, uint32_t type, uint32_t id,
    uint16_t x, uint16_t y, uint16_t width, uint16_t height, const char* text) {
    assert(scene->count < GUI_COMPONENT_MAX);
    GuiComponent* c = &scene->components[scene->count++];
    *c = (GuiComponent){.type = type, .id = id, .x = x, .y = y, .width = width, .height = height};
    gui_copy(c->text, text, sizeof(c->text));
}

static int has_component(uint32_t id) {
    for (uint32_t i = 0U; i < presented.count; i++)
        if (presented.components[i].id == id) return 1;
    return 0;
}

int main(void) {
    TaskManager state = {0};
    render(&state);
    assert(state.rows[0] == 1U && state.rows[3] == 4U);
    assert(!has_component(4U) && has_component(5U));
    state.offset = 4U;
    render(&state);
    assert(state.rows[0] == 5U && state.rows[3] == 8U);
    assert(has_component(4U) && has_component(5U));
    state.offset = 8U;
    render(&state);
    assert(state.rows[0] == 9U && state.rows[1] == 0U);
    assert(has_component(4U) && !has_component(5U));
    task_count = 3U;
    render(&state);
    assert(state.offset == 0U && state.rows[0] == 1U && state.rows[3] == 0U);
    assert(!has_component(4U) && !has_component(5U));
    return 0;
}
