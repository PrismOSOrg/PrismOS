#include "apps/gui_user/sdk.h"

int gui_call(uint32_t operation, void* value, uint32_t extra) {
    int result;
    __asm__ volatile ("int $0x80" : "=a"(result)
        : "0"(3U), "b"(operation), "c"((uint32_t)(uintptr_t)value), "d"(extra)
        : "memory", "cc");
    return result;
}

void gui_yield(void) {
    __asm__ volatile ("int $0x80" : : "a"(2U) : "memory", "cc");
}

void gui_clear(void* value, uint32_t size) {
    uint8_t* bytes = value;
    for (uint32_t i = 0U; i < size; i++) bytes[i] = 0U;
}

void gui_copy(char* destination, const char* source, uint32_t capacity) {
    uint32_t i = 0U;
    if (capacity == 0U) return;
    while (i + 1U < capacity && source[i] != '\0') {
        destination[i] = source[i];
        i++;
    }
    destination[i] = '\0';
}

void gui_append(char* destination, const char* source, uint32_t capacity) {
    uint32_t i = 0U;
    while (i < capacity && destination[i] != '\0') i++;
    if (i < capacity) gui_copy(destination + i, source, capacity - i);
}

void gui_number(char* output, uint32_t number) {
    char reversed[10];
    uint32_t length = 0U, index = 0U;
    do {
        reversed[length++] = (char)('0' + number % 10U);
        number /= 10U;
    } while (number != 0U);
    while (length > 0U) output[index++] = reversed[--length];
    output[index] = '\0';
}

void gui_component(GuiScene* scene, uint32_t type, uint32_t id,
    uint16_t x, uint16_t y, uint16_t width, uint16_t height, const char* text) {
    GuiComponent* component;
    if (scene->count >= GUI_COMPONENT_MAX) return;
    component = &scene->components[scene->count++];
    component->type = type;
    component->id = id;
    component->x = x;
    component->y = y;
    component->width = width;
    component->height = height;
    gui_copy(component->text, text, sizeof(component->text));
}
