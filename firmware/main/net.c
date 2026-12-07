#include "net.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "captive_dns.h"
#include "dhcpserver/dhcpserver.h"
#include "esp_check.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mdns.h"
#include "settings.h"

static const char *TAG = "net";

#define FALLBACK_AP_MS      45000   /* station not connected by then -> also open the setup AP */
#define RETRY_MIN_MS        2000
#define RETRY_MAX_MS        30000

static net_status_t s_st;
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static esp_timer_handle_t s_retry_timer;
static esp_timer_handle_t s_fallback_timer;
static uint32_t s_retry_ms = RETRY_MIN_MS;
static bool s_sta_enabled;
static void (*s_on_connected)(void);
static esp_netif_t *s_ap_netif;
static bool s_dns_started;
static volatile int s_ap_clients;   /* phones on the setup AP: while > 0 the station stops scanning */

static void set_ap(bool on)
{
    /* setup-only mode keeps the station interface up (idle) so it can scan for networks */
    wifi_mode_t mode = (on || !s_sta_enabled) ? WIFI_MODE_APSTA : WIFI_MODE_STA;
    esp_wifi_set_mode(mode);
    if (on) {
        wifi_config_t ap = {
            .ap = {
                .channel = 1,
                .max_connection = 2,
                .authmode = WIFI_AUTH_WPA2_PSK,
                .pmf_cfg = {.required = false},
            },
        };
        strlcpy((char *)ap.ap.ssid, s_st.ap_ssid, sizeof(ap.ap.ssid));
        ap.ap.ssid_len = strlen(s_st.ap_ssid);
        strlcpy((char *)ap.ap.password, s_st.ap_pass, sizeof(ap.ap.password));
        esp_wifi_set_config(WIFI_IF_AP, &ap);
        if (!s_dns_started) {
            s_dns_started = captive_dns_start() == ESP_OK;
        }
    }
    portENTER_CRITICAL(&s_lock);
    s_st.ap_on = on;
    portEXIT_CRITICAL(&s_lock);
    if (on) {
        /* per-boot setup password: also on the serial console, for whoever holds the board */
        ESP_LOGI(TAG, "setup AP on: ssid=%s pass=%s", s_st.ap_ssid, s_st.ap_pass);
    } else {
        ESP_LOGI(TAG, "setup AP off");
    }
}

static void retry_cb(void *arg)
{
    (void)arg;
    if (s_ap_clients > 0) {
        /* a join attempt scans every channel and takes the AP off its channel for seconds:
         * the phone on the setup AP would lose the page. Wait until it leaves. */
        esp_timer_start_once(s_retry_timer, RETRY_MAX_MS * 1000ULL);
        return;
    }
    esp_wifi_connect();
}

static void fallback_cb(void *arg)
{
    (void)arg;
    net_status_t st;
    net_get(&st);
    if (st.state != NET_CONNECTED && !st.ap_on) {
        ESP_LOGW(TAG, "station still not connected, opening setup AP");
        set_ap(true);
    }
}

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        if (s_sta_enabled) {
            esp_wifi_connect();
        }
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED && s_sta_enabled) {
        const wifi_event_sta_disconnected_t *e = data;
        portENTER_CRITICAL(&s_lock);
        const bool was_up = s_st.state == NET_CONNECTED;
        s_st.state = NET_CONNECTING;
        s_st.ip[0] = '\0';
        portEXIT_CRITICAL(&s_lock);
        portENTER_CRITICAL(&s_lock);
        s_st.last_reason = e->reason;
        portEXIT_CRITICAL(&s_lock);
        ESP_LOGW(TAG, "%s \"%.*s\": reason %d (%s)", was_up ? "disconnected from" : "cannot join",
                 e->ssid_len, (const char *)e->ssid, e->reason, net_reason_text(e->reason));
        if (was_up) {
            esp_timer_start_once(s_fallback_timer, FALLBACK_AP_MS * 1000ULL);
        }
        esp_timer_stop(s_retry_timer);
        esp_timer_start_once(s_retry_timer, s_retry_ms * 1000ULL);
        s_retry_ms = s_retry_ms * 2 > RETRY_MAX_MS ? RETRY_MAX_MS : s_retry_ms * 2;
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *e = data;
        portENTER_CRITICAL(&s_lock);
        s_st.state = NET_CONNECTED;
        s_st.last_reason = 0;
        snprintf(s_st.ip, sizeof(s_st.ip), IPSTR, IP2STR(&e->ip_info.ip));
        portEXIT_CRITICAL(&s_lock);
        ESP_LOGI(TAG, "connected, ip=%s", s_st.ip);
        s_retry_ms = RETRY_MIN_MS;
        esp_timer_stop(s_fallback_timer);
        if (s_st.ap_on) {
            set_ap(false);
        }
        if (s_on_connected) {
            s_on_connected();
        }
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_AP_STACONNECTED) {
        s_ap_clients++;
        ESP_LOGI(TAG, "client joined the setup AP (%d connected)", s_ap_clients);
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_AP_STADISCONNECTED) {
        const wifi_event_ap_stadisconnected_t *e = data;
        if (s_ap_clients > 0) {
            s_ap_clients--;
        }
        ESP_LOGI(TAG, "client left the setup AP (reason %d, %d connected)", e->reason, s_ap_clients);
    } else if (base == IP_EVENT && id == IP_EVENT_ASSIGNED_IP_TO_CLIENT) {
        const ip_event_assigned_ip_to_client_t *e = data;
        ESP_LOGI(TAG, "setup AP client got " IPSTR, IP2STR(&e->ip));
    }
}

static void on_time_sync(struct timeval *tv)
{
    (void)tv;
    portENTER_CRITICAL(&s_lock);
    s_st.time_synced = true;
    portEXIT_CRITICAL(&s_lock);
    const time_t now = time(NULL);
    struct tm t;
    localtime_r(&now, &t);
    ESP_LOGI(TAG, "time synced: %04d-%02d-%02d %02d:%02d", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday,
             t.tm_hour, t.tm_min);
}

static void make_ap_credentials(void)
{
    uint8_t mac[6];
    esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
    snprintf(s_st.ap_ssid, sizeof(s_st.ap_ssid), "F1d0-%02X%02X", mac[4], mac[5]);
    /* no 0/O/1/l/I: it is read off a tiny screen */
    static const char alphabet[] = "abcdefghjkmnpqrstuvwxyz23456789";
    for (int i = 0; i < 8; i++) {
        s_st.ap_pass[i] = alphabet[esp_random() % (sizeof(alphabet) - 1)];
    }
    s_st.ap_pass[8] = '\0';
}

const char *net_reason_text(uint8_t reason)
{
    switch (reason) {
    case 0: return "";
    case WIFI_REASON_NO_AP_FOUND:
    case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
    case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD:
    case WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD:
        return "rete non trovata (solo 2.4 GHz)";
    case WIFI_REASON_AUTH_FAIL:
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_MIC_FAILURE:
        return "password errata?";
    case WIFI_REASON_ASSOC_FAIL:
    case WIFI_REASON_CONNECTION_FAIL:
        return "connessione rifiutata";
    case WIFI_REASON_BEACON_TIMEOUT:
        return "segnale perso";
    default:
        return "errore Wi-Fi";
    }
}

void net_apply_tz(void)
{
    settings_t cfg;
    settings_get(&cfg);
    setenv("TZ", cfg.tz, 1);
    tzset();
}

esp_err_t net_start(void (*on_connected)(void))
{
    s_on_connected = on_connected;
    settings_t cfg;
    settings_get(&cfg);
    net_apply_tz();
    make_ap_credentials();

    ESP_RETURN_ON_ERROR(esp_netif_init(), TAG, "netif");
    ESP_RETURN_ON_ERROR(esp_event_loop_create_default(), TAG, "event loop");
    esp_netif_create_default_wifi_sta();
    s_ap_netif = esp_netif_create_default_wifi_ap();
    /* DHCP on the setup AP hands out 192.168.4.1 as DNS server (captive portal) */
    esp_netif_dhcps_stop(s_ap_netif);
    dhcps_offer_t offer_dns = OFFER_DNS;
    esp_netif_dhcps_option(s_ap_netif, ESP_NETIF_OP_SET, ESP_NETIF_DOMAIN_NAME_SERVER, &offer_dns,
                           sizeof(offer_dns));
    esp_netif_dns_info_t dns = {.ip.type = ESP_IPADDR_TYPE_V4};
    dns.ip.u_addr.ip4.addr = ESP_IP4TOADDR(192, 168, 4, 1);
    esp_netif_set_dns_info(s_ap_netif, ESP_NETIF_DNS_MAIN, &dns);
    esp_netif_dhcps_start(s_ap_netif);

    const wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_RETURN_ON_ERROR(esp_wifi_init(&init), TAG, "wifi init");
    ESP_RETURN_ON_ERROR(esp_wifi_set_storage(WIFI_STORAGE_RAM), TAG, "storage");
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_ASSIGNED_IP_TO_CLIENT, on_event, NULL));

    const esp_timer_create_args_t retry = {.callback = retry_cb, .name = "wifi_retry"};
    const esp_timer_create_args_t fallback = {.callback = fallback_cb, .name = "wifi_fallback"};
    ESP_ERROR_CHECK(esp_timer_create(&retry, &s_retry_timer));
    ESP_ERROR_CHECK(esp_timer_create(&fallback, &s_fallback_timer));

    s_sta_enabled = cfg.ssid[0] != '\0';
    s_st.state = s_sta_enabled ? NET_CONNECTING : NET_SETUP;
    if (s_sta_enabled) {
        wifi_config_t sta = {
            .sta = {
                .threshold.authmode = cfg.pass[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN,
                .sae_pwe_h2e = WPA3_SAE_PWE_BOTH,
            },
        };
        strlcpy((char *)sta.sta.ssid, cfg.ssid, sizeof(sta.sta.ssid));
        strlcpy((char *)sta.sta.password, cfg.pass, sizeof(sta.sta.password));
        ESP_LOGI(TAG, "joining \"%s\" (password %s, %u chars)", cfg.ssid, cfg.pass[0] ? "set" : "none",
                 (unsigned)strlen(cfg.pass));
        ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
        ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &sta));
        esp_timer_start_once(s_fallback_timer, FALLBACK_AP_MS * 1000ULL);
    }
    set_ap(!s_sta_enabled);
    ESP_RETURN_ON_ERROR(esp_wifi_start(), TAG, "wifi start");

    esp_sntp_config_t sntp = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    sntp.sync_cb = on_time_sync;
    ESP_RETURN_ON_ERROR(esp_netif_sntp_init(&sntp), TAG, "sntp");

    if (mdns_init() == ESP_OK) {
        mdns_hostname_set("f1d0");
        mdns_instance_name_set("F1d0 desktop buddy");
        mdns_service_add(NULL, "_http", "_tcp", 80, NULL, 0);
    } else {
        ESP_LOGW(TAG, "mdns init failed");
    }

    ESP_LOGI(TAG, "started: %s", s_sta_enabled ? "station" : "setup AP only");
    return ESP_OK;
}

int net_scan(net_ap_t *out, int max)
{
    const wifi_scan_config_t cfg = {.show_hidden = false};
    esp_err_t err = ESP_FAIL;
    /* a pending station (re)connect makes the scan fail with a state error: stop retrying meanwhile */
    esp_timer_stop(s_retry_timer);
    for (int attempt = 0; attempt < 3 && err != ESP_OK; attempt++) {
        err = esp_wifi_scan_start(&cfg, true);
        if (err != ESP_OK) {
            vTaskDelay(pdMS_TO_TICKS(700));
        }
    }
    net_status_t st;
    net_get(&st);
    if (s_sta_enabled && st.state != NET_CONNECTED) {
        esp_timer_start_once(s_retry_timer, RETRY_MIN_MS * 1000ULL);
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "scan failed: %s", esp_err_to_name(err));
        return -1;
    }

    uint16_t n = 20;
    wifi_ap_record_t *recs = calloc(n, sizeof(*recs));
    if (!recs) {
        esp_wifi_clear_ap_list();
        return -1;
    }
    esp_wifi_scan_get_ap_records(&n, recs);
    int count = 0;
    for (int i = 0; i < n; i++) {   /* records come sorted by RSSI: keep the first of each SSID */
        const char *ssid = (const char *)recs[i].ssid;
        bool dup = ssid[0] == '\0';
        for (int j = 0; j < count && !dup; j++) {
            dup = strcmp(out[j].ssid, ssid) == 0;
        }
        if (dup || count >= max) {
            continue;
        }
        strlcpy(out[count].ssid, ssid, sizeof(out[count].ssid));
        out[count].rssi = recs[i].rssi;
        out[count].channel = recs[i].primary;
        out[count].open = recs[i].authmode == WIFI_AUTH_OPEN;
        count++;
    }
    free(recs);
    ESP_LOGI(TAG, "scan: %d networks", count);
    return count;
}

void net_get(net_status_t *out)
{
    portENTER_CRITICAL(&s_lock);
    *out = s_st;
    portEXIT_CRITICAL(&s_lock);
    if (out->state == NET_CONNECTED) {
        wifi_ap_record_t ap;
        if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
            out->rssi = ap.rssi;
        }
    }
}
