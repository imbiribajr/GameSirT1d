#include "controller_uart_bridge.h"

#include "board_config.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "driver/uart.h"
#include "esp_log.h"

typedef struct
{
    bool left;
    bool right;
    bool rotate;
    bool down;
} fpga_input_state_t;

static const char *TAG = "controller_uart";
static uint32_t s_last_sequence = 0;
static fpga_input_state_t s_last_fpga_state;

static int16_t controller_uart_bridge_axis_center(void)
{
    return 512;
}

static bool controller_uart_bridge_axis_negative_active(int16_t value, bool was_active)
{
    if (value < APP_FPGA_AXIS_LOW_THRESHOLD)
    {
        return true;
    }

    if (was_active && value < controller_uart_bridge_axis_center())
    {
        return true;
    }

    return false;
}

static bool controller_uart_bridge_axis_positive_active(int16_t value, bool was_active)
{
    if (value > APP_FPGA_AXIS_HIGH_THRESHOLD)
    {
        return true;
    }

    if (was_active && value > controller_uart_bridge_axis_center())
    {
        return true;
    }

    return false;
}

static bool controller_uart_bridge_is_left(const controller_state_t *state)
{
    const bool right_stick_left = controller_uart_bridge_axis_negative_active(state->right_x, s_last_fpga_state.left);

    return state->x || state->dpad_left || right_stick_left;
}

static bool controller_uart_bridge_is_right(const controller_state_t *state)
{
    const bool right_stick_right = controller_uart_bridge_axis_positive_active(state->right_x, s_last_fpga_state.right);

    return state->b || state->dpad_right || right_stick_right;
}

static bool controller_uart_bridge_is_rotate(const controller_state_t *state)
{
    const bool right_stick_up = controller_uart_bridge_axis_negative_active(state->right_y, s_last_fpga_state.rotate);

    return state->y || state->dpad_up || right_stick_up;
}

static bool controller_uart_bridge_is_down(const controller_state_t *state)
{
    const bool right_stick_down = controller_uart_bridge_axis_positive_active(state->right_y, s_last_fpga_state.down);

    return state->a || state->dpad_down || right_stick_down;
}

static void controller_uart_bridge_send_char(char ch)
{
    uart_write_bytes(APP_FPGA_UART_PORT, &ch, 1);
}

static void controller_uart_bridge_emit_edge(bool current, bool previous, char pressed_ch, char released_ch)
{
    if (current == previous)
    {
        return;
    }

    controller_uart_bridge_send_char(current ? pressed_ch : released_ch);
}

void controller_uart_bridge_init(void)
{
    const uart_config_t uart_config = {
        .baud_rate = APP_FPGA_UART_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };

    memset(&s_last_fpga_state, 0, sizeof(s_last_fpga_state));
    s_last_sequence = 0;

    ESP_ERROR_CHECK(uart_driver_install(APP_FPGA_UART_PORT, 256, 0, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(APP_FPGA_UART_PORT, &uart_config));
    ESP_ERROR_CHECK(uart_set_pin(APP_FPGA_UART_PORT, APP_FPGA_UART_TX_PIN, APP_FPGA_UART_RX_PIN, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));

    ESP_LOGI(
        TAG,
        "UART bridge pronta em %d bps, TX=GPIO%d RX=GPIO%d.",
        APP_FPGA_UART_BAUD,
        APP_FPGA_UART_TX_PIN,
        APP_FPGA_UART_RX_PIN);
}

void controller_uart_bridge_step(const controller_state_t *state)
{
    fpga_input_state_t next_fpga_state;

    if (state == NULL || state->sequence == s_last_sequence)
    {
        return;
    }

    next_fpga_state.left = controller_uart_bridge_is_left(state);
    next_fpga_state.right = controller_uart_bridge_is_right(state);
    next_fpga_state.rotate = controller_uart_bridge_is_rotate(state);
    next_fpga_state.down = controller_uart_bridge_is_down(state);

    controller_uart_bridge_emit_edge(next_fpga_state.left, s_last_fpga_state.left, 'L', 'l');
    controller_uart_bridge_emit_edge(next_fpga_state.right, s_last_fpga_state.right, 'R', 'r');
    controller_uart_bridge_emit_edge(next_fpga_state.rotate, s_last_fpga_state.rotate, 'U', 'u');
    controller_uart_bridge_emit_edge(next_fpga_state.down, s_last_fpga_state.down, 'D', 'd');

    s_last_fpga_state = next_fpga_state;
    s_last_sequence = state->sequence;
}
