#ifndef CONTROLLER_STATE_H
#define CONTROLLER_STATE_H

#include <stdbool.h>
#include <stdint.h>

typedef struct
{
    bool a;
    bool b;
    bool x;
    bool y;
    bool l1;
    bool r1;
    bool c1;
    bool c2;
    bool select;
    bool start;
    bool home;
    bool l3;
    bool r3;
    bool dpad_up;
    bool dpad_down;
    bool dpad_left;
    bool dpad_right;
    uint8_t l2;
    uint8_t r2;
    int16_t left_x;
    int16_t left_y;
    int16_t right_x;
    int16_t right_y;
    bool connected;
    uint32_t sequence;
} controller_state_t;

void controller_state_init(controller_state_t *state);
bool controller_state_update(controller_state_t *state, const controller_state_t *next_state);

#endif
