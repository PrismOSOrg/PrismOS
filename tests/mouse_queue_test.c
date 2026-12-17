#include "input/mouse_queue.h"

#include <assert.h>
#include <stdio.h>

int main(void) {
    MouseQueue queue = {0};
    MouseEvent event;

    mouse_queue_push(&queue, 0, 0, 0U);
    assert(mouse_queue_pop(&queue, &event) == 0);
    mouse_queue_push(&queue, 10, -5, MOUSE_BUTTON_LEFT);
    mouse_queue_push(&queue, 0, 0, 0U);
    mouse_queue_push(&queue, 0, 0, MOUSE_BUTTON_LEFT);
    mouse_queue_push(&queue, 0, 0, 0U);
    assert(mouse_queue_pop(&queue, &event) == 1);
    assert(event.dx == 10 && event.dy == -5 && event.buttons == MOUSE_BUTTON_LEFT);
    assert(mouse_queue_pop(&queue, &event) == 1 && event.buttons == 0U);
    assert(mouse_queue_pop(&queue, &event) == 1 && event.buttons == MOUSE_BUTTON_LEFT);
    assert(mouse_queue_pop(&queue, &event) == 1 && event.buttons == 0U);
    assert(mouse_queue_pop(&queue, &event) == 0);

    mouse_queue_push(&queue, 0, 0, MOUSE_BUTTON_LEFT);
    assert(mouse_queue_reset(&queue) == MOUSE_BUTTON_LEFT);
    assert(mouse_queue_pop(&queue, &event) == 0);
    mouse_queue_push(&queue, 0, 0, 0U);
    assert(mouse_queue_pop(&queue, &event) == 1 && event.buttons == 0U);

    mouse_queue_push_absolute(&queue, 0U, 0U, 0U);
    mouse_queue_push_absolute(&queue, 65535U, 32768U, MOUSE_BUTTON_LEFT);
    mouse_queue_push_absolute(&queue, 65535U, 32768U, 0U);
    assert(mouse_queue_pop(&queue, &event) == 1 && event.absolute
        && event.dx == 0 && event.dy == 0 && event.buttons == 0U);
    assert(mouse_queue_pop(&queue, &event) == 1 && event.absolute
        && event.dx == 65535 && event.dy == 32768 && event.buttons == MOUSE_BUTTON_LEFT);
    assert(mouse_queue_pop(&queue, &event) == 1 && event.absolute && event.buttons == 0U);

    for (uint32_t i = 0U; i < MOUSE_QUEUE_SIZE; i++) {
        mouse_queue_push(&queue, 1, 0, 0U);
    }
    mouse_queue_push(&queue, 0, 0, MOUSE_BUTTON_LEFT);
    assert(mouse_queue_pop(&queue, &event) == -1);
    assert(event.dx == 0 && event.dy == 0 && event.buttons == MOUSE_BUTTON_LEFT
        && !event.absolute);
    assert(mouse_queue_pop(&queue, &event) == 0);
    mouse_queue_push(&queue, 0, 0, 0U);
    assert(mouse_queue_pop(&queue, &event) == 1 && event.buttons == 0U);
    for (uint32_t i = 0U; i < MOUSE_QUEUE_SIZE; i++) {
        mouse_queue_push_absolute(&queue, (uint16_t)i, (uint16_t)i, 0U);
    }
    mouse_queue_push_absolute(&queue, 60000U, 40000U, MOUSE_BUTTON_LEFT);
    assert(mouse_queue_pop(&queue, &event) == -1 && event.absolute
        && event.dx == 60000 && event.dy == 40000 && event.buttons == MOUSE_BUTTON_LEFT);
    assert(mouse_queue_pop(&queue, &event) == 0);
    puts("Mouse queue tests passed");
    return 0;
}
