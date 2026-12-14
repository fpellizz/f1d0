#include "netwatch.h"

#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "net.h"
#include "nvs.h"
#include "ota.h"
#include "ping/ping_sock.h"

static const char *TAG = "netwatch";

#define CHECK_EVERY_MS  60000
#define PINGS           3
#define NETWATCH_FAILS  3       /* checks in a row without an answer -> rejoin (about 3 min) */

static TaskHandle_t s_task;
static volatile bool s_restart;
static volatile uint32_t s_rejoins;

/* "this router answers pings" is remembered across restarts: a link that is dead right after
 * boot is then caught too (before, the check armed only after a first answer) */
#define NVS_ARMED "nw_armed"

static bool load_armed(void)
{
    nvs_handle_t h;
    uint8_t v = 0;
    if (nvs_open("f1d0", NVS_READONLY, &h) == ESP_OK) {
        nvs_get_u8(h, NVS_ARMED, &v);
        nvs_close(h);
    }
    return v != 0;
}

static void save_armed(void)
{
    nvs_handle_t h;
    if (nvs_open("f1d0", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u8(h, NVS_ARMED, 1);
        nvs_commit(h);
        nvs_close(h);
    }
}

static void on_end(esp_ping_handle_t h, void *arg)
{
    (void)h;
    xTaskNotifyGive((TaskHandle_t)arg);
}

/* Ping the default gateway: true if it answered at least once */
static bool router_answers(void)
{
    esp_netif_t *sta = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    esp_netif_ip_info_t ip;
    if (!sta || esp_netif_get_ip_info(sta, &ip) != ESP_OK || ip.gw.addr == 0) {
        return false;
    }
    esp_ping_config_t cfg = ESP_PING_DEFAULT_CONFIG();
    cfg.target_addr.type = IPADDR_TYPE_V4;
    cfg.target_addr.u_addr.ip4.addr = ip.gw.addr;
    cfg.count = PINGS;
    cfg.interval_ms = 1000;
    cfg.timeout_ms = 1000;
    cfg.task_stack_size = 2560;
    esp_ping_callbacks_t cbs = {.on_ping_end = on_end, .cb_args = xTaskGetCurrentTaskHandle()};
    esp_ping_handle_t h;
    if (esp_ping_new_session(&cfg, &cbs, &h) != ESP_OK) {
        return true;                /* cannot tell (low memory): do not punish the link */
    }
    ulTaskNotifyTake(pdTRUE, 0);
    esp_ping_start(h);
    ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(PINGS * 1000 + 3000));
    esp_ping_stop(h);
    uint32_t replies = 0;
    esp_ping_get_profile(h, ESP_PING_PROF_REPLY, &replies, sizeof(replies));
    esp_ping_delete_session(h);
    return replies > 0;
}

static void watch_task(void *arg)
{
    (void)arg;
    bool armed = load_armed();  /* the router has answered at least once (now or before a restart) */
    if (armed) {
        ESP_LOGI(TAG, "health check armed (router answered before)");
    }
    int fails = 0;
    bool rejoined = false;      /* a rejoin was tried and the router has not answered since */
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(CHECK_EVERY_MS));
        net_status_t net;
        net_get(&net);
        if (net.state != NET_CONNECTED || ota_busy()) {
            fails = 0;          /* not connected: the normal retry logic is in charge */
            continue;
        }
        if (router_answers()) {
            if (!armed) {
                ESP_LOGI(TAG, "router answers: health check armed");
                save_armed();
            } else if (fails) {
                ESP_LOGI(TAG, "router answers again after %d failed check(s)", fails);
            }
            armed = true;
            fails = 0;
            rejoined = false;
            continue;
        }
        if (!armed) {
            continue;
        }
        fails++;
        ESP_LOGW(TAG, "router not answering (%d/%d)", fails, NETWATCH_FAILS);
        if (fails < NETWATCH_FAILS) {
            continue;
        }
        fails = 0;
        if (!rejoined) {
            rejoined = true;
            s_rejoins++;
            ESP_LOGW(TAG, "link looks dead: rejoining the Wi-Fi (rejoin #%lu)", (unsigned long)s_rejoins);
            esp_wifi_disconnect();  /* the disconnect handler in net.c reconnects */
        } else {
            ESP_LOGE(TAG, "still dead after a rejoin: restarting");
            s_restart = true;
        }
    }
}

esp_err_t netwatch_start(void)
{
    if (s_task) {
        return ESP_OK;
    }
    return xTaskCreate(watch_task, "netwatch", 3072, NULL, 2, &s_task) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

bool netwatch_wants_restart(void)
{
    return s_restart;
}

uint32_t netwatch_rejoins(void)
{
    return s_rejoins;
}
