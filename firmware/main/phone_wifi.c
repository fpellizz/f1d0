#include "phone_wifi.h"

#include <string.h>

#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_net_stack.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/etharp.h"
#include "lwip/ip4_addr.h"
#include "net.h"
#include "settings.h"

static const char *TAG = "phone_wifi";

#define REPLY_WAIT_MS 3000

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static bool s_near;
static uint32_t s_ip;       /* network byte order, 0 = unknown */

typedef struct {
    uint32_t ip;            /* in: address to query / out: address found */
    uint8_t mac[6];         /* in: MAC to look for / out: MAC found */
    bool found;
} arp_ctx_t;

static struct netif *sta_netif(void)
{
    esp_netif_t *n = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    return n ? esp_netif_get_netif_impl(n) : NULL;
}

/* The callbacks below run in the lwIP thread (esp_netif_tcpip_exec) */

static esp_err_t do_request(void *arg)
{
    arp_ctx_t *c = arg;
    struct netif *nif = sta_netif();
    if (!nif) {
        return ESP_ERR_INVALID_STATE;
    }
    ip4_addr_t a = {.addr = c->ip};
    return etharp_request(nif, &a) == ERR_OK ? ESP_OK : ESP_FAIL;
}

static esp_err_t do_lookup_ip(void *arg)
{
    arp_ctx_t *c = arg;
    struct netif *nif = sta_netif();
    if (!nif) {
        return ESP_ERR_INVALID_STATE;
    }
    ip4_addr_t a = {.addr = c->ip};
    struct eth_addr *eth = NULL;
    const ip4_addr_t *found = NULL;
    c->found = etharp_find_addr(nif, &a, &eth, &found) >= 0 && eth;
    if (c->found) {
        memcpy(c->mac, eth->addr, 6);
    }
    return ESP_OK;
}

static esp_err_t do_lookup_mac(void *arg)
{
    arp_ctx_t *c = arg;
    struct netif *nif = sta_netif();
    c->found = false;
    for (size_t i = 0; i < ARP_TABLE_SIZE; i++) {
        ip4_addr_t *ip;
        struct netif *n;
        struct eth_addr *eth;
        if (etharp_get_entry(i, &ip, &n, &eth) && n == nif && memcmp(eth->addr, c->mac, 6) == 0) {
            c->ip = ip->addr;
            c->found = true;
            break;
        }
    }
    return ESP_OK;
}

static void set_state(bool near, uint32_t ip)
{
    portENTER_CRITICAL(&s_lock);
    const bool changed = near != s_near;
    s_near = near;
    if (ip) {
        s_ip = ip;
    }
    portEXIT_CRITICAL(&s_lock);
    if (changed) {
        ESP_LOGI(TAG, "phone %s", near ? "on Wi-Fi" : "gone from Wi-Fi");
    }
}

static void poll_task(void *arg)
{
    (void)arg;
    for (;;) {
        settings_t cfg;
        settings_get(&cfg);
        net_status_t net;
        net_get(&net);
        if (!cfg.has_phone || net.state != NET_CONNECTED) {
            set_state(false, 0);
            vTaskDelay(pdMS_TO_TICKS(PHONE_WIFI_POLL_MS));
            continue;
        }
        portENTER_CRITICAL(&s_lock);
        const uint32_t ip = s_ip ? s_ip : cfg.phone_ip;
        portEXIT_CRITICAL(&s_lock);

        arp_ctx_t c = {.ip = ip};
        esp_netif_tcpip_exec(do_request, &c);
        vTaskDelay(pdMS_TO_TICKS(REPLY_WAIT_MS));

        /* by MAC: also follows the phone if DHCP gave it another address */
        memcpy(c.mac, cfg.phone_mac, 6);
        esp_netif_tcpip_exec(do_lookup_mac, &c);
        set_state(c.found, c.found ? c.ip : 0);
        vTaskDelay(pdMS_TO_TICKS(PHONE_WIFI_POLL_MS - REPLY_WAIT_MS));
    }
}

esp_err_t phone_wifi_start(void)
{
    settings_t cfg;
    settings_get(&cfg);
    s_ip = cfg.has_phone ? cfg.phone_ip : 0;
    return xTaskCreate(poll_task, "phone_wifi", 3072, NULL, 3, NULL) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

esp_err_t phone_wifi_register(uint32_t ip)
{
    arp_ctx_t c = {.ip = ip};
    esp_err_t err = esp_netif_tcpip_exec(do_lookup_ip, &c);
    if (err != ESP_OK) {
        return err;
    }
    if (!c.found) {
        return ESP_ERR_NOT_FOUND;
    }
    settings_t cfg;
    settings_get(&cfg);
    cfg.has_phone = true;
    cfg.phone_ip = ip;
    memcpy(cfg.phone_mac, c.mac, 6);
    err = settings_set(&cfg);
    if (err == ESP_OK) {
        ip4_addr_t a = {.addr = ip};
        ESP_LOGI(TAG, "phone registered at %s", ip4addr_ntoa(&a));
        set_state(true, ip);
    }
    return err;
}

esp_err_t phone_wifi_forget(void)
{
    settings_t cfg;
    settings_get(&cfg);
    cfg.has_phone = false;
    cfg.phone_ip = 0;
    memset(cfg.phone_mac, 0, 6);
    portENTER_CRITICAL(&s_lock);
    s_ip = 0;
    portEXIT_CRITICAL(&s_lock);
    set_state(false, 0);
    return settings_set(&cfg);
}

void phone_wifi_get(phone_wifi_t *out)
{
    settings_t cfg;
    settings_get(&cfg);
    portENTER_CRITICAL(&s_lock);
    out->near = s_near;
    const uint32_t ip = s_ip;
    portEXIT_CRITICAL(&s_lock);
    out->set = cfg.has_phone;
    out->ip[0] = '\0';
    if (cfg.has_phone && ip) {
        ip4_addr_t a = {.addr = ip};
        ip4addr_ntoa_r(&a, out->ip, sizeof(out->ip));
    }
}
