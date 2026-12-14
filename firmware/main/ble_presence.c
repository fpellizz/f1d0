#include "ble_presence.h"

#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "friends.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "psa/crypto.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

/*
 * Threading model: every NimBLE call and all peer/IRK state live on the NimBLE
 * host task. Other tasks only post events to its queue (pairing, forget) and
 * read the public snapshot under s_lock.
 *
 * Presence matching, in order of cost:
 *   1. identity address match (public / static random, or an RPA already
 *      resolved by the controller: NimBLE loads bonded IRKs into the
 *      controller resolving list at sync, reports then carry type *_ID);
 *   2. last matched RPA cache;
 *   3. host-side ah() over each bonded IRK, with a small negative cache so a
 *      stranger's RPA costs one AES per IRK only once per rotation.
 */

static const char *TAG = "ble";

#define DEV_NAME            "F1d0"
#define PEERS_MAX           4
#define NEG_CACHE_SIZE      8
/* Passive scan, 30 ms every 300 ms (units of 0.625 ms): 10 % radio duty leaves
 * the shared 2.4 GHz RF to Wi-Fi 90 % of the time under the coex arbiter, yet
 * a phone advertising every 0.1-2 s is still caught several times a minute,
 * far inside BLE_PRESENCE_TIMEOUT_MS. */
#define SCAN_ITVL           480
#define SCAN_WINDOW         48
#define SWEEP_MS            5000
#define RSSI_EMA_SHIFT      2       /* smoothed += (new - smoothed) / 4 */
/* F1d0 beacon for friends (non-connectable): 1 s normally, 100 ms for a few seconds
 * after an announcement, so a friend scanning 10 % of the time hears it quickly */
#define BEACON_ITVL         1600
#define BEACON_ITVL_BURST   160
#define BURST_MS            8000        /* fast beacons after an announcement or a message (= MSG_MS) */

typedef struct {
    ble_addr_t id_addr;             /* identity address (public / static random) */
    bool has_irk;
    psa_key_id_t key;               /* AES-128 key, IRK in MSB-first order */
} peer_t;

/* host task only */
static peer_t s_peers[PEERS_MAX];
static int s_npeers;
static uint8_t s_own_addr_type;
static ble_addr_t s_last_rpa;       /* last RPA that matched a bonded peer */
static ble_addr_t s_neg[NEG_CACHE_SIZE];
static int s_neg_next;
static bool s_announced;            /* "first match" logged, waiting for "lost" */
static bool s_pairing_pending;      /* pairing requested before host sync */
static int16_t s_rssi_q4;           /* smoothed RSSI, x16 fixed point */
static volatile bool s_paused;      /* scanning paused (firmware update needs the radio) */
static bool s_started;              /* ble_presence_init() done */

static struct ble_npl_event s_ev_pair, s_ev_forget, s_ev_beacon;
static struct ble_npl_callout s_co_pair_end, s_co_sweep, s_co_burst_end;
static volatile bool s_burst_req;   /* set by other tasks with s_ev_beacon */
static bool s_burst;                /* host task */
static SemaphoreHandle_t s_forget_done, s_forget_mutex;
static int s_forget_rc;

/* shared with other tasks */
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static ble_presence_t s_state;
static uint32_t s_pair_seconds;
static bool s_inited;

static int gap_event(struct ble_gap_event *ev, void *arg);

/* ---- RPA core (host-tested against the Core spec sample) ---- */

/* Core spec Vol 3 Part H 2.2.2: ah(k, r) = e(k, 0^104 || r) mod 2^24, with e()
 * operating on MSB-first blocks. NimBLE keeps IRKs and addresses LSB-first:
 * the key is reversed on import, prand = val[5..3], hash = val[2..0]. */
static bool irk_import(const uint8_t irk_le[16], psa_key_id_t *out)
{
    uint8_t k[16];
    for (int i = 0; i < 16; i++) {
        k[i] = irk_le[15 - i];
    }
    psa_key_attributes_t a = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&a, PSA_KEY_TYPE_AES);
    psa_set_key_bits(&a, 128);
    psa_set_key_usage_flags(&a, PSA_KEY_USAGE_ENCRYPT);
    psa_set_key_algorithm(&a, PSA_ALG_ECB_NO_PADDING);
    psa_status_t st = psa_import_key(&a, k, sizeof(k), out);
    memset(k, 0, sizeof(k));
    return st == PSA_SUCCESS;
}

static bool rpa_resolves(psa_key_id_t key, const uint8_t val[6])
{
    uint8_t in[16] = {0}, out[16];
    size_t olen = 0;
    in[13] = val[5];
    in[14] = val[4];
    in[15] = val[3];
    if (psa_cipher_encrypt(key, PSA_ALG_ECB_NO_PADDING, in, sizeof(in),
                           out, sizeof(out), &olen) != PSA_SUCCESS || olen != 16) {
        return false;
    }
    return out[13] == val[2] && out[14] == val[1] && out[15] == val[0];
}

/* ---- end RPA core ---- */

/* Core spec Vol 3 Part H Appendix D.7 sample, run once on target */
static bool rpa_self_test(void)
{
    /* IRK 0xec0234a357c8ad05341010a60a397d9b, LSB-first */
    static const uint8_t irk[16] = {0x9b, 0x7d, 0x39, 0x0a, 0xa6, 0x10, 0x10, 0x34,
                                    0x05, 0xad, 0xc8, 0x57, 0xa3, 0x34, 0x02, 0xec};
    /* prand 0x708194, hash 0x0dfbaa -> address 70:81:94:0d:fb:aa */
    static const uint8_t rpa[6] = {0xaa, 0xfb, 0x0d, 0x94, 0x81, 0x70};
    psa_key_id_t key;
    if (!irk_import(irk, &key)) {
        return false;
    }
    bool ok = rpa_resolves(key, rpa);
    psa_destroy_key(key);
    return ok;
}

static bool is_rpa(const ble_addr_t *a)
{
    return a->type == BLE_ADDR_RANDOM && (a->val[5] & 0xC0) == 0x40;
}

static int collect_peer(int obj_type, union ble_store_value *val, void *cookie)
{
    (void)obj_type;
    (void)cookie;
    const struct ble_store_value_sec *sec = &val->sec;
    if (s_npeers >= PEERS_MAX) {
        return 1;   /* stop iterating */
    }
    peer_t *p = &s_peers[s_npeers];
    p->id_addr = sec->peer_addr;
    p->has_irk = sec->irk_present && irk_import(sec->irk, &p->key);
    s_npeers++;
    return 0;
}

static void refresh_peers(void)
{
    for (int i = 0; i < s_npeers; i++) {
        if (s_peers[i].has_irk) {
            psa_destroy_key(s_peers[i].key);
        }
    }
    memset(s_peers, 0, sizeof(s_peers));
    s_npeers = 0;
    ble_store_iterate(BLE_STORE_OBJ_TYPE_PEER_SEC, collect_peer, NULL);

    memset(&s_last_rpa, 0, sizeof(s_last_rpa));
    memset(s_neg, 0, sizeof(s_neg));

    int irks = 0;
    for (int i = 0; i < s_npeers; i++) {
        irks += s_peers[i].has_irk;
    }
    portENTER_CRITICAL(&s_lock);
    s_state.bonded = (uint8_t)s_npeers;
    portEXIT_CRITICAL(&s_lock);
    ESP_LOGI(TAG, "bonded peers: %d (%d with IRK)", s_npeers, irks);
}

static bool addr_is_peer(const ble_addr_t *a)
{
    /* *_ID types (2/3) are controller-resolved identities: compare on bit 0 */
    for (int i = 0; i < s_npeers; i++) {
        if ((a->type & 1) == (s_peers[i].id_addr.type & 1) &&
            memcmp(a->val, s_peers[i].id_addr.val, 6) == 0) {
            return true;
        }
    }
    if (!is_rpa(a)) {
        return false;
    }
    if (ble_addr_cmp(a, &s_last_rpa) == 0) {
        return true;
    }
    for (int i = 0; i < NEG_CACHE_SIZE; i++) {
        if (ble_addr_cmp(a, &s_neg[i]) == 0) {
            return false;
        }
    }
    for (int i = 0; i < s_npeers; i++) {
        if (s_peers[i].has_irk && rpa_resolves(s_peers[i].key, a->val)) {
            s_last_rpa = *a;
            return true;
        }
    }
    s_neg[s_neg_next] = *a;
    s_neg_next = (s_neg_next + 1) % NEG_CACHE_SIZE;
    return false;
}

static void on_adv(const ble_addr_t *addr, int8_t rssi, const uint8_t *data, uint8_t len)
{
    friends_on_adv(data, len, rssi);        /* other F1d0 boards: any address */
    if (s_npeers == 0 || rssi == 127 || !addr_is_peer(addr)) {
        return;
    }
    bool first = !s_announced;
    if (first) {
        s_rssi_q4 = (int16_t)(rssi * 16);
        s_announced = true;
    } else {
        s_rssi_q4 += (int16_t)((rssi * 16 - s_rssi_q4) >> RSSI_EMA_SHIFT);
    }
    portENTER_CRITICAL(&s_lock);
    s_state.last_seen_us = esp_timer_get_time();
    s_state.rssi = (int8_t)(s_rssi_q4 / 16);
    portEXIT_CRITICAL(&s_lock);
    if (first) {
        ESP_LOGI(TAG, "phone seen: %02x:%02x:%02x:%02x:%02x:%02x type %d rssi %d",
                 addr->val[5], addr->val[4], addr->val[3], addr->val[2],
                 addr->val[1], addr->val[0], addr->type, rssi);
    }
}

static void scan_start(void)
{
    if (s_paused) {
        return;
    }
    struct ble_gap_disc_params p = {
        .itvl = SCAN_ITVL,
        .window = SCAN_WINDOW,
        .filter_policy = BLE_HCI_SCAN_FILT_NO_WL,
        .passive = 1,
        .filter_duplicates = 0,     /* RPA reports must repeat for RSSI / last seen */
    };
    int rc = ble_gap_disc(s_own_addr_type, BLE_HS_FOREVER, &p, gap_event, NULL);
    if (rc != 0 && rc != BLE_HS_EALREADY) {
        ESP_LOGW(TAG, "scan start failed: %d", rc);
    }
}

/* ---- pairing window ---- */

static int chr_access(uint16_t conn, uint16_t attr, struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn;
    (void)attr;
    (void)arg;
    static const char msg[] = "F1d0 bonded";
    if (ctxt->op != BLE_GATT_ACCESS_OP_READ_CHR) {
        return BLE_ATT_ERR_UNLIKELY;
    }
    return os_mbuf_append(ctxt->om, msg, sizeof(msg) - 1) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
}

/* f1d00001-6a1b-4c3e-9d2f-5e8b7c6a4d30 (service), ...0002... (characteristic) */
static const ble_uuid128_t SVC_UUID = BLE_UUID128_INIT(
    0x30, 0x4d, 0x6a, 0x7c, 0x8b, 0x5e, 0x2f, 0x9d, 0x3e, 0x4c, 0x1b, 0x6a, 0x01, 0x00, 0xd0, 0xf1);
static const ble_uuid128_t CHR_UUID = BLE_UUID128_INIT(
    0x30, 0x4d, 0x6a, 0x7c, 0x8b, 0x5e, 0x2f, 0x9d, 0x3e, 0x4c, 0x1b, 0x6a, 0x02, 0x00, 0xd0, 0xf1);

static const struct ble_gatt_svc_def s_svcs[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &SVC_UUID.u,
        .characteristics = (struct ble_gatt_chr_def[]) {
            {
                .uuid = &CHR_UUID.u,
                .access_cb = chr_access,
                .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_READ_ENC,
            },
            {0},
        },
    },
    {0},
};

static bool pairing_active(void);

/* the friends beacon, whenever the pairing window is closed */
static void beacon_start(void)
{
    if (pairing_active() || !ble_hs_synced()) {
        return;
    }
    if (ble_gap_adv_active()) {
        ble_gap_adv_stop();
    }
    uint8_t data[BLE_HS_ADV_MAX_SZ];
    const uint8_t len = friends_beacon(data, sizeof(data));
    int rc = ble_gap_adv_set_data(data, len);
    if (rc == 0) {
        const uint16_t itvl = s_burst ? BEACON_ITVL_BURST : BEACON_ITVL;
        struct ble_gap_adv_params p = {
            .conn_mode = BLE_GAP_CONN_MODE_NON,
            .disc_mode = BLE_GAP_DISC_MODE_NON,
            .itvl_min = itvl,
            .itvl_max = itvl + itvl / 8,
        };
        rc = ble_gap_adv_start(s_own_addr_type, NULL, BLE_HS_FOREVER, &p, gap_event, NULL);
    }
    if (rc != 0 && rc != BLE_HS_EALREADY) {
        ESP_LOGW(TAG, "beacon start failed: %d", rc);
    }
}

static void on_beacon(struct ble_npl_event *ev)
{
    (void)ev;
    if (s_burst_req) {
        s_burst_req = false;
        s_burst = true;
        ble_npl_callout_reset(&s_co_burst_end, ble_npl_time_ms_to_ticks32(BURST_MS));
    }
    beacon_start();
}

static void on_burst_end(struct ble_npl_event *ev)
{
    (void)ev;
    s_burst = false;
    beacon_start();
}

static void adv_start(void)
{
    if (ble_gap_adv_active()) {
        ble_gap_adv_stop();                 /* the beacon gives way to the pairing window */
    }
    struct ble_hs_adv_fields f = {0};
    f.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    f.name = (const uint8_t *)DEV_NAME;
    f.name_len = sizeof(DEV_NAME) - 1;
    f.name_is_complete = 1;
    f.uuids128 = &SVC_UUID;
    f.num_uuids128 = 1;
    f.uuids128_is_complete = 1;
    int rc = ble_gap_adv_set_fields(&f);
    if (rc == 0) {
        struct ble_gap_adv_params p = {
            .conn_mode = BLE_GAP_CONN_MODE_UND,
            .disc_mode = BLE_GAP_DISC_MODE_GEN,
        };
        rc = ble_gap_adv_start(s_own_addr_type, NULL, BLE_HS_FOREVER, &p, gap_event, NULL);
    }
    if (rc != 0 && rc != BLE_HS_EALREADY) {
        ESP_LOGW(TAG, "adv start failed: %d", rc);
    }
}

static bool pairing_active(void)
{
    portENTER_CRITICAL(&s_lock);
    bool on = s_state.pairing;
    portEXIT_CRITICAL(&s_lock);
    return on;
}

static void pairing_stop(const char *why)
{
    if (!pairing_active()) {
        return;
    }
    ble_npl_callout_stop(&s_co_pair_end);
    if (ble_gap_adv_active()) {
        ble_gap_adv_stop();
    }
    portENTER_CRITICAL(&s_lock);
    s_state.pairing = false;
    portEXIT_CRITICAL(&s_lock);
    ESP_LOGI(TAG, "pairing window closed (%s)", why);
    beacon_start();
}

static void on_pair_end(struct ble_npl_event *ev)
{
    (void)ev;
    pairing_stop("timeout");
}

static void on_pair_req(struct ble_npl_event *ev)
{
    (void)ev;
    if (!ble_hs_synced()) {
        s_pairing_pending = true;
        return;
    }
    portENTER_CRITICAL(&s_lock);
    uint32_t secs = s_pair_seconds;
    s_state.pairing = true;
    portEXIT_CRITICAL(&s_lock);
    ble_npl_callout_reset(&s_co_pair_end, ble_npl_time_ms_to_ticks32(secs * 1000));
    if (ble_gap_conn_active() == 0) {   /* 1 link max: advertise when free */
        adv_start();
    }
    ESP_LOGI(TAG, "pairing window open for %lu s, advertising as \"%s\"",
             (unsigned long)secs, DEV_NAME);
}

static void on_forget(struct ble_npl_event *ev)
{
    (void)ev;
    s_forget_rc = ble_store_clear();
    refresh_peers();
    s_announced = false;
    portENTER_CRITICAL(&s_lock);
    s_state.last_seen_us = 0;
    s_state.rssi = 0;
    portEXIT_CRITICAL(&s_lock);
    ESP_LOGI(TAG, "all bonds deleted (rc %d)", s_forget_rc);
    xSemaphoreGive(s_forget_done);
}

static void on_sweep(struct ble_npl_event *ev)
{
    (void)ev;
    int64_t last;
    portENTER_CRITICAL(&s_lock);
    last = s_state.last_seen_us;
    portEXIT_CRITICAL(&s_lock);
    if (s_announced && esp_timer_get_time() - last > (int64_t)BLE_PRESENCE_TIMEOUT_MS * 1000) {
        s_announced = false;
        ESP_LOGI(TAG, "phone lost (not seen for %d s)", BLE_PRESENCE_TIMEOUT_MS / 1000);
    }
    ble_npl_callout_reset(&s_co_sweep, ble_npl_time_ms_to_ticks32(SWEEP_MS));
}

/* ---- GAP ---- */

static int gap_event(struct ble_gap_event *ev, void *arg)
{
    (void)arg;
    struct ble_gap_conn_desc d;

    switch (ev->type) {
    case BLE_GAP_EVENT_DISC:
        on_adv(&ev->disc.addr, ev->disc.rssi, ev->disc.data, ev->disc.length_data);
        return 0;
#if MYNEWT_VAL(BLE_EXT_ADV)
    case BLE_GAP_EVENT_EXT_DISC:
        on_adv(&ev->ext_disc.addr, ev->ext_disc.rssi, ev->ext_disc.data, ev->ext_disc.length_data);
        return 0;
#endif
    case BLE_GAP_EVENT_DISC_COMPLETE:
        scan_start();
        return 0;

    case BLE_GAP_EVENT_CONNECT:
        if (ev->connect.status != 0) {
            if (pairing_active()) {
                adv_start();
            } else {
                beacon_start();
            }
            return 0;
        }
        beacon_start();                     /* connectable advertising ended with the link */
        ESP_LOGI(TAG, "connected (handle %d), requesting security", ev->connect.conn_handle);
        ble_gap_security_initiate(ev->connect.conn_handle);
        return 0;

    case BLE_GAP_EVENT_DISCONNECT:
        ESP_LOGI(TAG, "disconnected (reason 0x%x)", ev->disconnect.reason);
        if (pairing_active()) {
            adv_start();
        } else {
            beacon_start();
        }
        scan_start();
        return 0;

    case BLE_GAP_EVENT_ADV_COMPLETE:
        if (pairing_active()) {
            adv_start();
        } else {
            beacon_start();
        }
        return 0;

    case BLE_GAP_EVENT_ENC_CHANGE:
        if (ev->enc_change.status == 0 &&
            ble_gap_conn_find(ev->enc_change.conn_handle, &d) == 0 && d.sec_state.bonded) {
            ESP_LOGI(TAG, "new bond: %02x:%02x:%02x:%02x:%02x:%02x (id type %d)",
                     d.peer_id_addr.val[5], d.peer_id_addr.val[4], d.peer_id_addr.val[3],
                     d.peer_id_addr.val[2], d.peer_id_addr.val[1], d.peer_id_addr.val[0],
                     d.peer_id_addr.type);
            refresh_peers();
            pairing_stop("bonded");
        } else {
            ESP_LOGW(TAG, "encryption failed: %d", ev->enc_change.status);
        }
        return 0;

    case BLE_GAP_EVENT_REPEAT_PAIRING:
        /* phone lost its keys: drop ours and let it pair again */
        if (ble_gap_conn_find(ev->repeat_pairing.conn_handle, &d) == 0) {
            ble_store_util_delete_peer(&d.peer_id_addr);
        }
        return BLE_GAP_REPEAT_PAIRING_RETRY;

    default:
        return 0;
    }
}

static void on_reset(int reason)
{
    ESP_LOGW(TAG, "host reset, reason %d", reason);
}

static void on_sync(void)
{
    int rc = ble_hs_util_ensure_addr(0);
    if (rc == 0) {
        rc = ble_hs_id_infer_auto(0, &s_own_addr_type);
    }
    if (rc != 0) {
        ESP_LOGE(TAG, "no usable BLE address: %d", rc);
        return;
    }
    refresh_peers();
    scan_start();
    beacon_start();
    if (s_pairing_pending) {
        s_pairing_pending = false;
        on_pair_req(NULL);
    }
}

static void host_task(void *param)
{
    (void)param;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

void ble_store_config_init(void);

esp_err_t ble_presence_init(void)
{
    if (s_inited) {
        return ESP_ERR_INVALID_STATE;
    }
    if (psa_crypto_init() != PSA_SUCCESS || !rpa_self_test()) {
        ESP_LOGE(TAG, "AES / RPA self-test failed");
        return ESP_FAIL;
    }
    s_forget_done = xSemaphoreCreateBinary();
    s_forget_mutex = xSemaphoreCreateMutex();
    if (!s_forget_done || !s_forget_mutex) {
        return ESP_ERR_NO_MEM;
    }

    esp_err_t err = nimble_port_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nimble_port_init: %s", esp_err_to_name(err));
        return err;
    }

    ble_hs_cfg.reset_cb = on_reset;
    s_started = true;
    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;  /* full: drop oldest bond */
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_NO_INPUT_OUTPUT;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_mitm = 0;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;

    ble_svc_gap_init();
    ble_svc_gatt_init();
    int rc = ble_gatts_count_cfg(s_svcs);
    if (rc == 0) {
        rc = ble_gatts_add_svcs(s_svcs);
    }
    if (rc == 0) {
        rc = ble_svc_gap_device_name_set(DEV_NAME);
    }
    if (rc != 0) {
        ESP_LOGE(TAG, "GATT setup failed: %d", rc);
        nimble_port_deinit();
        return ESP_FAIL;
    }
    ble_store_config_init();    /* NVS-backed with CONFIG_BT_NIMBLE_NVS_PERSIST */

    struct ble_npl_eventq *q = nimble_port_get_dflt_eventq();
    ble_npl_event_init(&s_ev_pair, on_pair_req, NULL);
    ble_npl_event_init(&s_ev_forget, on_forget, NULL);
    ble_npl_callout_init(&s_co_pair_end, q, on_pair_end, NULL);
    ble_npl_callout_init(&s_co_sweep, q, on_sweep, NULL);
    ble_npl_event_init(&s_ev_beacon, on_beacon, NULL);
    ble_npl_callout_init(&s_co_burst_end, q, on_burst_end, NULL);
    ble_npl_callout_reset(&s_co_sweep, ble_npl_time_ms_to_ticks32(SWEEP_MS));

    s_inited = true;
    nimble_port_freertos_init(host_task);
    ESP_LOGI(TAG, "init ok: passive scan %d/%d ms, RPA self-test passed",
             SCAN_WINDOW * 625 / 1000, SCAN_ITVL * 625 / 1000);
    return ESP_OK;
}

esp_err_t ble_presence_start_pairing(uint32_t seconds)
{
    if (!s_inited) {
        return ESP_ERR_INVALID_STATE;
    }
    if (seconds == 0 || seconds > 600) {
        return ESP_ERR_INVALID_ARG;
    }
    portENTER_CRITICAL(&s_lock);
    s_pair_seconds = seconds;
    portEXIT_CRITICAL(&s_lock);
    ble_npl_eventq_put(nimble_port_get_dflt_eventq(), &s_ev_pair);
    return ESP_OK;
}

esp_err_t ble_presence_forget_all(void)
{
    if (!s_inited) {
        return ESP_ERR_INVALID_STATE;
    }
    xSemaphoreTake(s_forget_mutex, portMAX_DELAY);
    xSemaphoreTake(s_forget_done, 0);   /* drop a stale give from a timed-out call */
    ble_npl_eventq_put(nimble_port_get_dflt_eventq(), &s_ev_forget);
    bool done = xSemaphoreTake(s_forget_done, pdMS_TO_TICKS(2000)) == pdTRUE;
    int rc = s_forget_rc;
    xSemaphoreGive(s_forget_mutex);
    if (!done) {
        return ESP_ERR_TIMEOUT;
    }
    return rc == 0 ? ESP_OK : ESP_FAIL;
}

void ble_presence_get(ble_presence_t *out)
{
    portENTER_CRITICAL(&s_lock);
    *out = s_state;
    portEXIT_CRITICAL(&s_lock);
    out->near = out->last_seen_us != 0 &&
                esp_timer_get_time() - out->last_seen_us < (int64_t)BLE_PRESENCE_TIMEOUT_MS * 1000;
}

void ble_presence_pause(bool pause)
{
    if (!s_started || pause == s_paused) {
        return;
    }
    s_paused = pause;
    if (!ble_hs_synced()) {
        return;     /* on_sync starts the scan (or not) by itself */
    }
    if (pause) {
        ble_gap_disc_cancel();
    } else {
        scan_start();
    }
    ESP_LOGI(TAG, "scan %s", pause ? "paused" : "resumed");
}

void ble_presence_beacon_update(bool burst)
{
    if (!s_inited) {
        return;                             /* setup mode: no BLE */
    }
    if (burst) {
        s_burst_req = true;
    }
    ble_npl_eventq_put(nimble_port_get_dflt_eventq(), &s_ev_beacon);
}
