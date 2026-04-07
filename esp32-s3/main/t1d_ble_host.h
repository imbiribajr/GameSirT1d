#ifndef T1D_BLE_HOST_H
#define T1D_BLE_HOST_H

#include "controller_state.h"

void t1d_ble_host_init(controller_state_t *state);
void t1d_ble_host_step(controller_state_t *state);

#endif
