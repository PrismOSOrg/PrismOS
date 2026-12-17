#include "input/mouse_queue.h"

static void push(MouseQueue* queue, int32_t dx, int32_t dy, uint8_t buttons, uint8_t absolute) {
    uint8_t previous = queue->buttons;
    uint32_t next;
    queue->buttons = buttons;
    queue->latest_absolute = absolute;
    if (absolute) {
        queue->absolute_x = (uint16_t)dx;
        queue->absolute_y = (uint16_t)dy;
    }
    if (queue->overflow || (!absolute && dx == 0 && dy == 0 && buttons == previous)) return;
    next = (queue->head + 1U) % MOUSE_QUEUE_SIZE;
    if (next == queue->tail) {
        queue->overflow = 1U;
        return;
    }
    queue->events[queue->head] = (MouseEvent){dx, dy, buttons, absolute};
    queue->head = next;
}

void mouse_queue_push(MouseQueue* queue, int32_t dx, int32_t dy, uint8_t buttons) {
    push(queue, dx, dy, buttons, 0U);
}

void mouse_queue_push_absolute(MouseQueue* queue, uint16_t x, uint16_t y, uint8_t buttons) {
    push(queue, x, y, buttons, 1U);
}

uint8_t mouse_queue_reset(MouseQueue* queue) {
    queue->head = 0U;
    queue->tail = 0U;
    queue->overflow = 0U;
    queue->latest_absolute = 0U;
    return queue->buttons;
}

int mouse_queue_pop(MouseQueue* queue, MouseEvent* event) {
    if (queue->overflow) {
        event->absolute = queue->latest_absolute;
        event->dx = event->absolute ? queue->absolute_x : 0;
        event->dy = event->absolute ? queue->absolute_y : 0;
        event->buttons = mouse_queue_reset(queue);
        return -1;
    }
    if (queue->head == queue->tail) return 0;
    *event = queue->events[queue->tail];
    queue->tail = (queue->tail + 1U) % MOUSE_QUEUE_SIZE;
    return 1;
}
