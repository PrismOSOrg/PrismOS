#ifndef PRISMOS_KEYBOARD_H
#define PRISMOS_KEYBOARD_H

#include <stdint.h>

typedef enum {
    KEY_EVENT_NONE = 0,
    KEY_EVENT_CHARACTER,
    KEY_EVENT_ENTER,
    KEY_EVENT_BACKSPACE,
    KEY_EVENT_DELETE,
    KEY_EVENT_LEFT,
    KEY_EVENT_RIGHT,
    KEY_EVENT_UP,
    KEY_EVENT_DOWN,
    KEY_EVENT_HOME,
    KEY_EVENT_END,
    KEY_EVENT_COPY,
    KEY_EVENT_PASTE,
    KEY_EVENT_PAGE_UP,
    KEY_EVENT_PAGE_DOWN,
} KeyEventType;

#define KEY_MOD_SHIFT 0x01U
#define KEY_MOD_CTRL  0x02U
#define KEY_MOD_ALT   0x04U

typedef struct {
    KeyEventType type;
    char character;
    uint8_t modifiers;
} KeyEvent;

/* Registers the keyboard IRQ handler (IRQ1) and unmasks the IRQ line.
 * Must be called after interrupts_init(). */
void keyboard_init(void);

/* Block until a key event is available, then return it.
 * With interrupt-driven input this uses 'hlt' to sleep between interrupts
 * instead of busy-polling the hardware port. */
KeyEvent keyboard_read_event(void);

/* Return the next queued event if available, otherwise KEY_EVENT_NONE. */
KeyEvent keyboard_poll_event(void);

/* Inspect the next queued event without consuming it. Serial input is not
 * polled by this function. */
KeyEvent keyboard_peek_event(void);

/* Return whether a physical key matching this translated character is held. */
int keyboard_key_pressed(char character);

#endif