#ifndef _INPUT_H
#define _INPUT_H

#include <stdint.h>

#define BUTTON_A      (1 << 0)
#define BUTTON_B      (1 << 1)
#define BUTTON_SELECT (1 << 2)
#define BUTTON_START  (1 << 3)
#define BUTTON_UP     (1 << 4)
#define BUTTON_DOWN   (1 << 5)
#define BUTTON_LEFT   (1 << 6)
#define BUTTON_RIGHT  (1 << 7)

struct input {
    uint8_t state;
    uint8_t shift;
    bool strobe;
};

void input_update(struct input* input, uint8_t button, bool pressed);

uint8_t input_read(struct input* input);
void input_write(struct input* input, uint8_t data);

#endif /* _INPUT_H */
