#include "board_config.h"
#include "controller_state.h"
#include "controller_uart_bridge.h"
#include "t1d_ble_host.h"

#include "esp_err.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "app_main";

void app_main(void)
{
    controller_state_t controller_state;
    esp_err_t ret = nvs_flash_init();

    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND)
    {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    controller_state_init(&controller_state);
    controller_uart_bridge_init();
    t1d_ble_host_init(&controller_state);
    ESP_LOGI(TAG, "Base pronta para integrar o GamerSir T1d via Bluetooth.");

    while (1)
    {
        t1d_ble_host_step(&controller_state);
        controller_uart_bridge_step(&controller_state);
        vTaskDelay(pdMS_TO_TICKS(APP_MAIN_LOOP_DELAY_MS));
    }
}
