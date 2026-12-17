#ifndef PRISMOS_MOUSE_QUEUE_H
#define PRISMOS_MOUSE_QUEUE_H

#include "input/mouse.h"

#define MOUSE_QUEUE_SIZE 128U

typedef struct {
    MouseEvent events[MOUSE_QUEUE_SIZE];
    uint32_t head;
    uint32_t tail;
    uint8_t buttons;
    uint8_t overflow;
    uint8_t latest_absolute;
    uint16_t absolute_x;
    uint16_t absolute_y;
} MouseQueue;

void mouse_queue_push(MouseQueue* queue, int32_t dx, int32_t dy, uint8_t buttons);
void mouse_queue_push_absolute(MouseQueue* queue, uint16_t x, uint16_t y, uint8_t buttons);
int mouse_queue_pop(MouseQueue* queue, MouseEvent* event);
uint8_t mouse_queue_reset(MouseQueue* queue);

#endif
