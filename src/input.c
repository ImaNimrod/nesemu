#include "input.h"

uint8_t input_read(struct input* input) {
    if (input->strobe) {
        return input->state & 1;
    }

    uint8_t result = input->shift & (1 << 0);

    input->shift >>= 1;
    input->shift |= (1 << 7);

    return result;
}

void input_write(struct input* input, uint8_t data) {
    bool strobe = data & (1 << 0);

    if (input->strobe && !strobe) {
        input->shift = input->state;
    }

    input->strobe = strobe;
}
