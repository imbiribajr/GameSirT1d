#include "controller_state.h"

#include <string.h>

void controller_state_init(controller_state_t *state)
{
    memset(state, 0, sizeof(*state));
}

bool controller_state_update(controller_state_t *state, const controller_state_t *next_state)
{
    if (memcmp(state, next_state, sizeof(*state)) == 0)
    {
        return false;
    }

    *state = *next_state;
    state->sequence++;
    return true;
}
