#ifndef PRISMOS_MOUSE_H
#define PRISMOS_MOUSE_H

#include <stdint.h>

/* Initialize the PS/2 mouse after interrupts_init() and before keyboard_init(). */
int mouse_init(void);

#define MOUSE_BUTTON_LEFT   0x01U
#define MOUSE_BUTTON_RIGHT  0x02U
#define MOUSE_BUTTON_MIDDLE 0x04U

typedef struct {
    int32_t dx;
    int32_t dy;
    uint8_t buttons;
    /* Absolute events use dx/dy as unsigned 0..65535 screen coordinates. */
    uint8_t absolute;
} MouseEvent;

/* Discard pending events and return the current button state. */
uint8_t mouse_reset_events(void);

/* Return 1 for an event, 0 if empty, or -1 after an overflow. On overflow,
 * pending events are discarded; event contains the current buttons and, when
 * available, the latest absolute position for resynchronization. */
int mouse_poll_event(MouseEvent* event);

#endif
