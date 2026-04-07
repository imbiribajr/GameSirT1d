#include "t1d_ble_host.h"

#include "board_config.h"

#include <stdbool.h>
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "esp_err.h"
#include "esp_log.h"
#include "host/ble_gatt.h"
#include "host/ble_hs.h"
#include "host/ble_hs_adv.h"
#include "host/ble_hs_mbuf.h"
#include "host/ble_store.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "os/os_mbuf.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

#define T1D_MAX_PACKET_BYTES 128
#define T1D_MAX_SERVICES 24

typedef struct
{
    controller_state_t *state;
    uint8_t own_addr_type;
    uint16_t conn_handle;
    bool nimble_ready;
    bool scanning;
    bool connecting;
    bool connected;
    struct
    {
        uint16_t start_handle;
        uint16_t end_handle;
        uint8_t uuid_type;
    } services[T1D_MAX_SERVICES];
    size_t service_count;
    size_t current_service_index;
} t1d_host_ctx_t;

static const char *TAG = "t1d_ble_host";
static t1d_host_ctx_t s_t1d;

void ble_store_config_init(void);

static void t1d_ble_host_start_scan(void);
static int t1d_ble_host_gap_event(struct ble_gap_event *event, void *arg);
static void t1d_ble_host_discover_next_service_chars(void);
static bool t1d_ble_host_parse_controller_frame(const uint8_t *data, uint16_t len);

static void t1d_ble_host_update_connected(bool connected)
{
    controller_state_t next_state;

    if (s_t1d.state == NULL)
    {
        return;
    }

    next_state = *s_t1d.state;
    next_state.connected = connected;
    controller_state_update(s_t1d.state, &next_state);
}

static void t1d_ble_host_format_addr(const ble_addr_t *addr, char *buffer, size_t buffer_size)
{
    if (addr == NULL || buffer == NULL || buffer_size < 18)
    {
        return;
    }

    snprintf(
        buffer,
        buffer_size,
        "%02X:%02X:%02X:%02X:%02X:%02X",
        addr->val[5],
        addr->val[4],
        addr->val[3],
        addr->val[2],
        addr->val[1],
        addr->val[0]);
}

static bool t1d_ble_host_parse_controller_frame(const uint8_t *data, uint16_t len)
{
    controller_state_t next_state;

    if (s_t1d.state == NULL || data == NULL || len != 20)
    {
        return false;
    }

    if (data[0] == 0xC9)
    {
        return false;
    }

    next_state = *s_t1d.state;

    next_state.l1 = (data[9] & 0x40U) != 0U;
    next_state.l2 = data[7];
    next_state.r1 = (data[9] & 0x80U) != 0U;
    next_state.r2 = data[8];

    next_state.x = (data[9] & 0x08U) != 0U;
    next_state.y = (data[9] & 0x10U) != 0U;
    next_state.a = (data[9] & 0x01U) != 0U;
    next_state.b = (data[9] & 0x02U) != 0U;
    next_state.c1 = (data[10] & 0x04U) != 0U;
    next_state.c2 = (data[10] & 0x08U) != 0U;
    next_state.start = (data[9] & 0x04U) != 0U;

    next_state.dpad_down = (data[11] == 0x05U);
    next_state.dpad_up = (data[11] == 0x01U);
    next_state.dpad_left = (data[11] == 0x07U);
    next_state.dpad_right = (data[11] == 0x03U);

    next_state.left_x = (int16_t)(((uint16_t)data[2] << 2) | ((uint16_t)data[3] >> 6));
    next_state.left_y = (int16_t)((((uint16_t)data[3] & 0x3FU) << 4) | ((uint16_t)data[4] >> 4));
    next_state.right_x = (int16_t)((((uint16_t)data[4] & 0x0FU) << 6) | ((uint16_t)data[5] >> 2));
    next_state.right_y = (int16_t)((((uint16_t)data[5] & 0x03U) << 8) | (uint16_t)data[6]);

    if (controller_state_update(s_t1d.state, &next_state))
    {
        printf(
            "STATE: A=%u B=%u X=%u Y=%u L1=%u R1=%u L2=%u R2=%u C1=%u C2=%u MENU=%u UP=%u DOWN=%u LEFT=%u RIGHT=%u LX=%d LY=%d RX=%d RY=%d\n",
            next_state.a ? 1 : 0,
            next_state.b ? 1 : 0,
            next_state.x ? 1 : 0,
            next_state.y ? 1 : 0,
            next_state.l1 ? 1 : 0,
            next_state.r1 ? 1 : 0,
            next_state.l2,
            next_state.r2,
            next_state.c1 ? 1 : 0,
            next_state.c2 ? 1 : 0,
            next_state.start ? 1 : 0,
            next_state.dpad_up ? 1 : 0,
            next_state.dpad_down ? 1 : 0,
            next_state.dpad_left ? 1 : 0,
            next_state.dpad_right ? 1 : 0,
            next_state.left_x,
            next_state.left_y,
            next_state.right_x,
            next_state.right_y);
    }

    return true;
}

static bool t1d_ble_host_adv_name_contains(const struct ble_hs_adv_fields *fields, const char *needle)
{
    char name[64];
    char needle_lc[32];
    size_t len;
    size_t i;
    size_t needle_len;

    if (fields == NULL || fields->name == NULL || fields->name_len == 0 || needle == NULL)
    {
        return false;
    }

    len = fields->name_len;
    if (len >= sizeof(name))
    {
        len = sizeof(name) - 1;
    }

    memcpy(name, fields->name, len);
    name[len] = '\0';

    for (i = 0; name[i] != '\0'; ++i)
    {
        name[i] = (char)tolower((unsigned char)name[i]);
    }

    needle_len = strlen(needle);
    if (needle_len >= sizeof(needle_lc))
    {
        needle_len = sizeof(needle_lc) - 1;
    }

    memcpy(needle_lc, needle, needle_len);
    needle_lc[needle_len] = '\0';

    for (i = 0; needle_lc[i] != '\0'; ++i)
    {
        needle_lc[i] = (char)tolower((unsigned char)needle_lc[i]);
    }

    return strstr(name, needle_lc) != NULL;
}

static bool t1d_ble_host_addr_matches(const ble_addr_t *addr, const char *expected_addr)
{
    char addr_str[18];
    size_t i;

    if (addr == NULL || expected_addr == NULL || expected_addr[0] == '\0')
    {
        return false;
    }

    t1d_ble_host_format_addr(addr, addr_str, sizeof(addr_str));
    if (strlen(addr_str) != strlen(expected_addr))
    {
        return false;
    }

    for (i = 0; addr_str[i] != '\0'; ++i)
    {
        if (toupper((unsigned char)addr_str[i]) != toupper((unsigned char)expected_addr[i]))
        {
            return false;
        }
    }

    return true;
}

static void t1d_ble_host_reset_connection(void)
{
    s_t1d.connecting = false;
    s_t1d.connected = false;
    s_t1d.conn_handle = BLE_HS_CONN_HANDLE_NONE;
    s_t1d.service_count = 0;
    s_t1d.current_service_index = 0;
    t1d_ble_host_update_connected(false);
}

static int t1d_ble_host_subscribe_notify(uint16_t conn_handle, uint16_t val_handle)
{
    uint16_t cccd_handle = (uint16_t)(val_handle + 1U);
    static const uint8_t enable_notify[2] = {0x01, 0x00};
    int rc;

    rc = ble_gattc_write_flat(conn_handle, cccd_handle, enable_notify, sizeof(enable_notify), NULL, NULL);
    if (rc == 0)
    {
        ESP_LOGI(TAG, "Tentando habilitar notify em val_handle=0x%04X cccd=0x%04X", val_handle, cccd_handle);
    }
    else
    {
        ESP_LOGW(TAG, "Falha ao escrever CCCD para handle 0x%04X; rc=%d", val_handle, rc);
    }

    return rc;
}

static int t1d_ble_host_char_disc_cb(
    uint16_t conn_handle,
    const struct ble_gatt_error *error,
    const struct ble_gatt_chr *chr,
    void *arg)
{
    uint16_t service_start = ((const uint16_t *)arg)[0];

    if (error->status == 0 && chr != NULL)
    {
        ESP_LOGI(
            TAG,
            "Characteristic: svc=0x%04X def=0x%04X val=0x%04X props=0x%02X uuid_type=%u",
            service_start,
            chr->def_handle,
            chr->val_handle,
            chr->properties,
            chr->uuid.u.type);

        if ((chr->properties & BLE_GATT_CHR_F_NOTIFY) != 0U)
        {
            t1d_ble_host_subscribe_notify(conn_handle, chr->val_handle);
        }
        return 0;
    }

    if (error->status == BLE_HS_EDONE)
    {
        ESP_LOGI(TAG, "Fim da descoberta de characteristics para svc=0x%04X", service_start);
        s_t1d.current_service_index++;
        t1d_ble_host_discover_next_service_chars();
        return 0;
    }

    ESP_LOGW(TAG, "Erro na descoberta de characteristics; status=%d", error->status);
    s_t1d.current_service_index++;
    t1d_ble_host_discover_next_service_chars();
    return 0;
}

static void t1d_ble_host_discover_next_service_chars(void)
{
    static uint16_t service_range[2];
    int rc;

    if (!s_t1d.connected || s_t1d.current_service_index >= s_t1d.service_count)
    {
        if (s_t1d.connected)
        {
            ESP_LOGI(TAG, "Fim da enumeracao de characteristics.");
        }
        return;
    }

    service_range[0] = s_t1d.services[s_t1d.current_service_index].start_handle;
    service_range[1] = s_t1d.services[s_t1d.current_service_index].end_handle;

    ESP_LOGI(
        TAG,
        "Descobrindo characteristics do servico %u: 0x%04X..0x%04X",
        (unsigned)s_t1d.current_service_index,
        service_range[0],
        service_range[1]);

    rc = ble_gattc_disc_all_chrs(
        s_t1d.conn_handle,
        service_range[0],
        service_range[1],
        t1d_ble_host_char_disc_cb,
        service_range);
    if (rc != 0)
    {
        ESP_LOGW(TAG, "ble_gattc_disc_all_chrs rc=%d", rc);
        s_t1d.current_service_index++;
        t1d_ble_host_discover_next_service_chars();
    }
}

static int t1d_ble_host_svc_disc_cb(
    uint16_t conn_handle,
    const struct ble_gatt_error *error,
    const struct ble_gatt_svc *service,
    void *arg)
{
    (void)arg;
    (void)conn_handle;

    if (error->status == 0 && service != NULL)
    {
        ESP_LOGI(
            TAG,
            "Service: start=0x%04X end=0x%04X uuid_type=%u",
            service->start_handle,
            service->end_handle,
            service->uuid.u.type);

        if (s_t1d.service_count < T1D_MAX_SERVICES)
        {
            s_t1d.services[s_t1d.service_count].start_handle = service->start_handle;
            s_t1d.services[s_t1d.service_count].end_handle = service->end_handle;
            s_t1d.services[s_t1d.service_count].uuid_type = service->uuid.u.type;
            s_t1d.service_count++;
        }
        return 0;
    }

    if (error->status == BLE_HS_EDONE)
    {
        ESP_LOGI(TAG, "Fim da descoberta de services");
        s_t1d.current_service_index = 0;
        t1d_ble_host_discover_next_service_chars();
        return 0;
    }

    ESP_LOGW(TAG, "Erro na descoberta de services; status=%d", error->status);
    return 0;
}

static void t1d_ble_host_start_scan(void)
{
    int rc;

    if (!s_t1d.nimble_ready || s_t1d.scanning || s_t1d.connecting || s_t1d.connected)
    {
        return;
    }

    #if MYNEWT_VAL(BLE_EXT_ADV)
    struct ble_gap_ext_disc_params ext_disc_params;

    memset(&ext_disc_params, 0, sizeof(ext_disc_params));
    ext_disc_params.passive = 0;
    ext_disc_params.itvl = 0x0010;
    ext_disc_params.window = 0x0010;

    rc = ble_gap_ext_disc(
        s_t1d.own_addr_type,
        0,
        0,
        1,
        0,
        0,
        &ext_disc_params,
        &ext_disc_params,
        t1d_ble_host_gap_event,
        NULL);
    if (rc != 0)
    {
        ESP_LOGE(TAG, "ble_gap_ext_disc failed: rc=%d", rc);
        return;
    }
    #else
    struct ble_gap_disc_params disc_params;

    memset(&disc_params, 0, sizeof(disc_params));
    disc_params.passive = 0;
    disc_params.itvl = 0x0010;
    disc_params.window = 0x0010;
    disc_params.filter_duplicates = 1;

    rc = ble_gap_disc(s_t1d.own_addr_type, BLE_HS_FOREVER, &disc_params, t1d_ble_host_gap_event, NULL);
    if (rc != 0)
    {
        ESP_LOGE(TAG, "ble_gap_disc failed: rc=%d", rc);
        return;
    }
    #endif

    s_t1d.scanning = true;
    ESP_LOGI(TAG, "Scanning BLE por candidatos contendo '%s'...", APP_BT_TARGET_NAME);
}

static void t1d_ble_host_connect_to_peer(const ble_addr_t *addr)
{
    int rc;

    rc = ble_gap_connect(s_t1d.own_addr_type, addr, 30000, NULL, t1d_ble_host_gap_event, NULL);
    if (rc != 0)
    {
        ESP_LOGE(TAG, "ble_gap_connect failed rc=%d", rc);
        s_t1d.connecting = false;
        t1d_ble_host_start_scan();
        return;
    }

    ESP_LOGI(TAG, "Tentando conectar...");
}

static int t1d_ble_host_gap_event(struct ble_gap_event *event, void *arg)
{
    (void)arg;

    switch (event->type)
    {
        case BLE_GAP_EVENT_DISC:
        {
            struct ble_hs_adv_fields fields;
            char name[64] = {0};
            char addr_str[18];
            size_t len;
            int rc;

            memset(&fields, 0, sizeof(fields));
            rc = ble_hs_adv_parse_fields(&fields, event->disc.data, event->disc.length_data);
            if (rc != 0)
            {
                return 0;
            }

            t1d_ble_host_format_addr(&event->disc.addr, addr_str, sizeof(addr_str));

            if (fields.name != NULL && fields.name_len > 0)
            {
                len = fields.name_len < (sizeof(name) - 1U) ? fields.name_len : (sizeof(name) - 1U);
                memcpy(name, fields.name, len);
                name[len] = '\0';
                ESP_LOGI(TAG, "ADV name='%s' addr=%s rssi=%d", name, addr_str, event->disc.rssi);
            }
            else
            {
                ESP_LOGI(TAG, "ADV sem nome addr=%s rssi=%d len=%u", addr_str, event->disc.rssi, event->disc.length_data);
            }

            if (t1d_ble_host_addr_matches(&event->disc.addr, APP_BT_CONNECT_ADDR)
                || t1d_ble_host_adv_name_contains(&fields, APP_BT_TARGET_NAME)
                || t1d_ble_host_adv_name_contains(&fields, APP_BT_TARGET_NAME_ALT))
            {
                ESP_LOGI(TAG, "Encontrado candidato: %s", addr_str);
#if APP_BT_AUTO_CONNECT
                s_t1d.scanning = false;
                s_t1d.connecting = true;
                ble_gap_disc_cancel();
                t1d_ble_host_connect_to_peer(&event->disc.addr);
#else
                if (APP_BT_CONNECT_ADDR[0] != '\0')
                {
                    s_t1d.scanning = false;
                    s_t1d.connecting = true;
                    ble_gap_disc_cancel();
                    t1d_ble_host_connect_to_peer(&event->disc.addr);
                }
#endif
            }
            return 0;
        }

        #if MYNEWT_VAL(BLE_EXT_ADV)
        case BLE_GAP_EVENT_EXT_DISC:
        {
            struct ble_hs_adv_fields fields;
            char name[64] = {0};
            char addr_str[18];
            size_t len;
            int rc;

            memset(&fields, 0, sizeof(fields));
            rc = ble_hs_adv_parse_fields(&fields, event->ext_disc.data, event->ext_disc.length_data);
            if (rc != 0)
            {
                t1d_ble_host_format_addr(&event->ext_disc.addr, addr_str, sizeof(addr_str));
                ESP_LOGI(
                    TAG,
                    "EXT_ADV parse_fail addr=%s rssi=%d data_len=%u props=0x%02X status=%u",
                    addr_str,
                    event->ext_disc.rssi,
                    event->ext_disc.length_data,
                    event->ext_disc.props,
                    event->ext_disc.data_status);
                return 0;
            }

            t1d_ble_host_format_addr(&event->ext_disc.addr, addr_str, sizeof(addr_str));

            if (fields.name != NULL && fields.name_len > 0)
            {
                len = fields.name_len < (sizeof(name) - 1U) ? fields.name_len : (sizeof(name) - 1U);
                memcpy(name, fields.name, len);
                name[len] = '\0';
                ESP_LOGI(
                    TAG,
                    "EXT_ADV name='%s' addr=%s rssi=%d props=0x%02X data_status=%u",
                    name,
                    addr_str,
                    event->ext_disc.rssi,
                    event->ext_disc.props,
                    event->ext_disc.data_status);
            }
            else
            {
                ESP_LOGI(
                    TAG,
                    "EXT_ADV sem nome addr=%s rssi=%d data_len=%u props=0x%02X data_status=%u",
                    addr_str,
                    event->ext_disc.rssi,
                    event->ext_disc.length_data,
                    event->ext_disc.props,
                    event->ext_disc.data_status);
            }

            if (t1d_ble_host_addr_matches(&event->ext_disc.addr, APP_BT_CONNECT_ADDR)
                || t1d_ble_host_adv_name_contains(&fields, APP_BT_TARGET_NAME)
                || t1d_ble_host_adv_name_contains(&fields, APP_BT_TARGET_NAME_ALT))
            {
                ESP_LOGI(TAG, "Encontrado candidato em EXT_ADV: %s", addr_str);
#if APP_BT_AUTO_CONNECT
                s_t1d.scanning = false;
                s_t1d.connecting = true;
                ble_gap_disc_cancel();
                t1d_ble_host_connect_to_peer(&event->ext_disc.addr);
#else
                if (APP_BT_CONNECT_ADDR[0] != '\0')
                {
                    s_t1d.scanning = false;
                    s_t1d.connecting = true;
                    ble_gap_disc_cancel();
                    t1d_ble_host_connect_to_peer(&event->ext_disc.addr);
                }
#endif
            }
            return 0;
        }
        #endif

        case BLE_GAP_EVENT_DISC_COMPLETE:
            s_t1d.scanning = false;
            ESP_LOGI(TAG, "Scan complete; reiniciando scan");
            if (!s_t1d.connected && !s_t1d.connecting)
            {
                t1d_ble_host_start_scan();
            }
            return 0;

        case BLE_GAP_EVENT_CONNECT:
            s_t1d.connecting = false;
            if (event->connect.status == 0)
            {
                int rc;

                s_t1d.connected = true;
                s_t1d.conn_handle = event->connect.conn_handle;
                t1d_ble_host_update_connected(true);
                ESP_LOGI(TAG, "Conectado. conn_handle=%u", s_t1d.conn_handle);

                rc = ble_gattc_disc_all_svcs(s_t1d.conn_handle, t1d_ble_host_svc_disc_cb, NULL);
                if (rc != 0)
                {
                    ESP_LOGE(TAG, "ble_gattc_disc_all_svcs rc=%d", rc);
                }
            }
            else
            {
                ESP_LOGW(TAG, "Falha na conexao status=%d", event->connect.status);
                t1d_ble_host_reset_connection();
                t1d_ble_host_start_scan();
            }
            return 0;

        case BLE_GAP_EVENT_DISCONNECT:
            ESP_LOGW(TAG, "Desconectado. reason=%d", event->disconnect.reason);
            t1d_ble_host_reset_connection();
            t1d_ble_host_start_scan();
            return 0;

        case BLE_GAP_EVENT_NOTIFY_RX:
        {
            uint16_t len = OS_MBUF_PKTLEN(event->notify_rx.om);
            uint8_t buf[T1D_MAX_PACKET_BYTES];
            int rc;

            if (len > sizeof(buf))
            {
                len = sizeof(buf);
            }

            rc = ble_hs_mbuf_to_flat(event->notify_rx.om, buf, len, NULL);
            if (rc == 0)
            {
                t1d_ble_host_parse_controller_frame(buf, len);
            }
            else
            {
                ESP_LOGW(TAG, "ble_hs_mbuf_to_flat rc=%d", rc);
            }
            return 0;
        }

        case BLE_GAP_EVENT_MTU:
            ESP_LOGI(TAG, "MTU updated: conn=%u mtu=%u", event->mtu.conn_handle, event->mtu.value);
            return 0;

        default:
            return 0;
    }
}

static void t1d_ble_host_on_sync(void)
{
    uint8_t addr_val[6] = {0};
    int rc;

    rc = ble_hs_id_infer_auto(0, &s_t1d.own_addr_type);
    if (rc != 0)
    {
        ESP_LOGE(TAG, "ble_hs_id_infer_auto rc=%d", rc);
        return;
    }

    rc = ble_hs_id_copy_addr(s_t1d.own_addr_type, addr_val, NULL);
    if (rc == 0)
    {
        ESP_LOGI(
            TAG,
            "BLE central ready. own_addr=%02X:%02X:%02X:%02X:%02X:%02X",
            addr_val[5],
            addr_val[4],
            addr_val[3],
            addr_val[2],
            addr_val[1],
            addr_val[0]);
    }

    s_t1d.nimble_ready = true;
    t1d_ble_host_start_scan();
}

static void t1d_ble_host_on_reset(int reason)
{
    ESP_LOGE(TAG, "BLE host reset. reason=%d", reason);
}

static void t1d_ble_host_task(void *param)
{
    (void)param;
    ESP_LOGI(TAG, "BLE Host Task Started");
    nimble_port_run();
    nimble_port_freertos_deinit();
}

void t1d_ble_host_init(controller_state_t *state)
{
    int rc;

    memset(&s_t1d, 0, sizeof(s_t1d));
    s_t1d.state = state;
    s_t1d.conn_handle = BLE_HS_CONN_HANDLE_NONE;
    t1d_ble_host_update_connected(false);

    rc = nimble_port_init();
    if (rc != ESP_OK)
    {
        ESP_LOGE(TAG, "Falha ao inicializar NimBLE; rc=%d", rc);
        return;
    }

    ble_svc_gap_init();
    ble_svc_gatt_init();
    ble_hs_cfg.sync_cb = t1d_ble_host_on_sync;
    ble_hs_cfg.reset_cb = t1d_ble_host_on_reset;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;

    rc = ble_svc_gap_device_name_set("esp32-t1d-explorer");
    if (rc != 0)
    {
        ESP_LOGW(TAG, "Falha ao definir nome GAP local; rc=%d", rc);
    }

    ble_store_config_init();
    nimble_port_freertos_init(t1d_ble_host_task);

    ESP_LOGI(TAG, "Host BLE inicializado em modo explorador para o T1d.");
}

void t1d_ble_host_step(controller_state_t *state)
{
    if (state != NULL && s_t1d.state == NULL)
    {
        s_t1d.state = state;
        t1d_ble_host_update_connected(s_t1d.connected);
    }
}
