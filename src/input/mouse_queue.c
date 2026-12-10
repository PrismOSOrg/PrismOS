#include "input/mouse_queue.h"

void mouse_queue_push(MouseQueue* queue, int32_t dx, int32_t dy, uint8_t buttons) {
    uint8_t previous = queue->buttons;
    uint32_t next;
    queue->buttons = buttons;
    if (queue->overflow || (dx == 0 && dy == 0 && buttons == previous)) return;
    next = (queue->head + 1U) % MOUSE_QUEUE_SIZE;
    if (next == queue->tail) {
        queue->overflow = 1U;
        return;
    }
    queue->events[queue->head] = (MouseEvent){dx, dy, buttons};
    queue->head = next;
}

uint8_t mouse_queue_reset(MouseQueue* queue) {
    queue->head = 0U;
    queue->tail = 0U;
    queue->overflow = 0U;
    return queue->buttons;
}

int mouse_queue_pop(MouseQueue* queue, MouseEvent* event) {
    if (queue->overflow) {
        event->dx = 0;
        event->dy = 0;
        event->buttons = mouse_queue_reset(queue);
        return -1;
    }
    if (queue->head == queue->tail) return 0;
    *event = queue->events[queue->tail];
    queue->tail = (queue->tail + 1U) % MOUSE_QUEUE_SIZE;
    return 1;
}
