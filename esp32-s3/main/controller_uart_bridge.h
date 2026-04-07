#ifndef CONTROLLER_UART_BRIDGE_H
#define CONTROLLER_UART_BRIDGE_H

#include "controller_state.h"

void controller_uart_bridge_init(void);
void controller_uart_bridge_step(const controller_state_t *state);

#endif
