#include "ble_presence.h"

#include <string.h>

#include "ble_app.h"
#include "settings.h"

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
#define TICK_MS             1000        /* host-task tick: app status, deadlines ... */
#define SWEEP_TICKS         5           /* ... and every 5 s the presence sweep */
#define RSSI_EMA_SHIFT      2       /* smoothed += (new - smoothed) / 4 */
/* F1d0 beacon for friends (non-connectable): 1 s normally, 100 ms for a few seconds
 * after an announcement, so a friend scanning 10 % of the time hears it quickly */
#define BEACON_ITVL         1600
#define BEACON_ITVL_BURST   160
#define BURST_MS            8000        /* fast beacons after an announcement or a message (= MSG_MS) */
#define CODE_MS             30000       /* Numeric Comparison: no button press within this = reject */
#define STRANGERS_MAX       5           /* unknown peers connecting per minute ... */
#define STRANGERS_BLOCK_MS  60000       /* ... before the beacon stays non-connectable this long */
#define ENC_DEADLINE_MS     15000       /* outside the window a link must be encrypted by then */

typedef struct {
    ble_addr_t id_addr;             /* identity address (public / static random) */
    bool has_irk;
    psa_key_id_t key;               /* AES-128 key, IRK in MSB-first order */
} peer_t;

/* app service f1d00010-6a1b-4c3e-9d2f-5e8b7c6a4d30, advertised in the scan response */
static const ble_uuid128_t APP_SVC_UUID = BLE_UUID128_INIT(
    0x30, 0x4d, 0x6a, 0x7c, 0x8b, 0x5e, 0x2f, 0x9d, 0x3e, 0x4c, 0x1b, 0x6a, 0x10, 0x00, 0xd0, 0xf1);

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

/* the NimBLE port has a small fixed pool of callouts / events (8 callouts shared with the host):
 * one 1 s tick serves every slow deadline, s_ev_beacon also carries the pairing-code answer */
static struct ble_npl_event s_ev_pair, s_ev_forget, s_ev_beacon;
static struct ble_npl_callout s_co_pair_end, s_co_tick, s_co_burst_end;
static int64_t s_code_deadline_us, s_unblock_us, s_enc_deadline_us;
static volatile bool s_code_req;        /* an answer is waiting (set with s_ev_beacon) */
static uint16_t s_conn = BLE_HS_CONN_HANDLE_NONE;  /* the one link (MAX_CONNECTIONS = 1) */
static uint16_t s_code_conn = BLE_HS_CONN_HANDLE_NONE;  /* waiting for the Numeric Comparison answer */
static volatile bool s_code_accept;     /* the answer */
static int64_t s_strangers_since_us;
static int s_strangers;
static bool s_blocked;                  /* too many strangers: beacon not connectable for a while */
static uint8_t s_own_addr[6];
static volatile bool s_own_addr_ok;
static bool s_forget_one;               /* s_ev_forget: one peer (s_forget_addr) or all */
static ble_addr_t s_forget_addr;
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

/* the GAP name (pairing dialogs, scan responses) is the pet's name */
static void gap_name(char *out, size_t size)
{
    settings_t cfg;
    settings_get(&cfg);
    memset(cfg.pass, 0, sizeof(cfg.pass));
    strlcpy(out, cfg.name[0] ? cfg.name : DEV_NAME, size);
    if (strcmp(ble_svc_gap_device_name(), out) != 0) {
        ble_svc_gap_device_name_set(out);
    }
}

/* scan response: the app service UUID and as much of the name as fits */
static void set_scan_rsp(void)
{
    char name[24];
    gap_name(name, sizeof(name));
    struct ble_hs_adv_fields r = {0};
    r.uuids128 = &APP_SVC_UUID;
    r.num_uuids128 = 1;
    r.uuids128_is_complete = 1;
    const size_t room = BLE_HS_ADV_MAX_SZ - 18 - 2;
    const size_t len = strlen(name);
    r.name = (const uint8_t *)name;
    r.name_len = len > room ? room : len;
    r.name_is_complete = len <= room;
    const int rc = ble_gap_adv_rsp_set_fields(&r);
    if (rc != 0) {
        ESP_LOGW(TAG, "scan response: %d", rc);
    }
}

/*
 * The friends beacon, whenever the pairing window is closed. Connectable (ADV_IND, same data)
 * when a companion app is paired and the one link is free, so the phone reconnects within a
 * second or two; unknown peers are dropped at CONNECT (no accept list: see the README).
 */
static void adv_start(void);

static void beacon_start(void)
{
    if (!ble_hs_synced()) {
        return;
    }
    if (pairing_active()) {
        adv_start();                        /* the pairing advertising carries the beacon too */
        return;
    }
    if (ble_gap_adv_active()) {
        ble_gap_adv_stop();
    }
    const bool connectable = ble_app_count() > 0 && s_conn == BLE_HS_CONN_HANDLE_NONE && !s_paused && !s_blocked;
    uint8_t data[BLE_HS_ADV_MAX_SZ];
    const uint8_t len = friends_beacon(data, sizeof(data));
    int rc = ble_gap_adv_set_data(data, len);
    if (rc == 0 && connectable) {
        set_scan_rsp();
    }
    if (rc == 0) {
        const uint16_t itvl = s_burst ? BEACON_ITVL_BURST : BEACON_ITVL;
        struct ble_gap_adv_params p = {
            .conn_mode = connectable ? BLE_GAP_CONN_MODE_UND : BLE_GAP_CONN_MODE_NON,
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

static void code_answer(bool accept);

static void on_beacon(struct ble_npl_event *ev)
{
    (void)ev;
    if (s_code_req) {
        s_code_req = false;
        code_answer(s_code_accept);
    }
    if (s_burst_req) {
        s_burst_req = false;
        s_burst = true;
        ble_npl_callout_reset(&s_co_burst_end, ble_npl_time_ms_to_ticks32(BURST_MS));
    }
    char name[24];
    gap_name(name, sizeof(name));           /* the pet may have a new name */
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
    if (s_conn != BLE_HS_CONN_HANDLE_NONE) {
        return;                             /* 1 link max: advertise when it is free */
    }
    /* flags + the friends beacon (a ball pass or a play invitation must not stop while the
     * window is open); the app service UUID goes in the scan response */
    uint8_t data[BLE_HS_ADV_MAX_SZ] = {2, 0x01, BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP};
    const uint8_t len = 3 + friends_beacon(data + 3, sizeof(data) - 3);
    int rc = ble_gap_adv_set_data(data, len);
    if (rc == 0) {
        set_scan_rsp();
        /* 100-150 ms: found within a second, gentler on the Wi-Fi than the 30 ms default */
        struct ble_gap_adv_params p = {
            .conn_mode = BLE_GAP_CONN_MODE_UND,
            .disc_mode = BLE_GAP_DISC_MODE_GEN,
            .itvl_min = BEACON_ITVL_BURST,
            .itvl_max = BEACON_ITVL_BURST * 3 / 2,
        };
        rc = ble_gap_adv_start(s_own_addr_type, NULL, BLE_HS_FOREVER, &p, gap_event, NULL);
    }
    if (rc != 0 && rc != BLE_HS_EALREADY) {
        ESP_LOGW(TAG, "adv start failed: %d", rc);
    }
}

static void adv_restart(void)
{
    if (pairing_active()) {
        adv_start();
    } else {
        beacon_start();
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
    ble_app_window_closed();                /* the QR secret dies with the window */
    ESP_LOGI(TAG, "pairing window closed (%s)", why);
    beacon_start();
}

void ble_presence_window_close(const char *why)
{
    pairing_stop(why);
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
    adv_start();
    ESP_LOGI(TAG, "pairing window open for %lu s", (unsigned long)secs);
}

/* ---- Numeric Comparison: the code on the display, the BOOT button says "yes" ---- */

static void code_clear(void)
{
    s_code_conn = BLE_HS_CONN_HANDLE_NONE;
    s_code_deadline_us = 0;
    portENTER_CRITICAL(&s_lock);
    s_state.code = -1;
    portEXIT_CRITICAL(&s_lock);
}

static void code_answer(bool accept)
{
    if (s_code_conn == BLE_HS_CONN_HANDLE_NONE) {
        return;
    }
    struct ble_sm_io io = {.action = BLE_SM_IOACT_NUMCMP, .numcmp_accept = accept};
    const int rc = ble_sm_inject_io(s_code_conn, &io);
    ESP_LOGI(TAG, "numeric comparison %s (rc %d)", accept ? "confirmed" : "rejected", rc);
    code_clear();
}

/* ---- peers ---- */

static void drop_peer(const ble_addr_t *a)
{
    struct ble_gap_conn_desc d;
    if (s_conn != BLE_HS_CONN_HANDLE_NONE && ble_gap_conn_find(s_conn, &d) == 0 &&
        (d.peer_id_addr.type & 1) == (a->type & 1) && memcmp(d.peer_id_addr.val, a->val, 6) == 0) {
        ble_gap_terminate(s_conn, BLE_ERR_REM_USER_CONN_TERM);
    }
    ble_store_util_delete_peer(a);
    ble_app_forget(a->type, a->val);
    refresh_peers();
}

void ble_presence_drop_peer(uint8_t type, const uint8_t val[6])
{
    ble_addr_t a = {.type = type};
    memcpy(a.val, val, 6);
    drop_peer(&a);
}

static void on_forget(struct ble_npl_event *ev)
{
    (void)ev;
    if (s_forget_one) {
        drop_peer(&s_forget_addr);
        s_forget_rc = 0;
        ESP_LOGI(TAG, "one bond deleted");
    } else {
        if (s_conn != BLE_HS_CONN_HANDLE_NONE) {
            ble_gap_terminate(s_conn, BLE_ERR_REM_USER_CONN_TERM);
        }
        s_forget_rc = ble_store_clear();
        ble_app_clear();                    /* app records are useless without their bonds */
        refresh_peers();
        ESP_LOGI(TAG, "all bonds deleted (rc %d)", s_forget_rc);
    }
    s_announced = false;
    portENTER_CRITICAL(&s_lock);
    s_state.last_seen_us = 0;
    s_state.rssi = 0;
    portEXIT_CRITICAL(&s_lock);
    xSemaphoreGive(s_forget_done);
    beacon_start();                         /* no apps left: not connectable any more */
}

/* a bonded peer on the link is a phone that is here */
static void seen_connected(void)
{
    int8_t rssi = 0;
    if (s_conn == BLE_HS_CONN_HANDLE_NONE || ble_gap_conn_rssi(s_conn, &rssi) != 0 || rssi == 127) {
        return;
    }
    struct ble_gap_conn_desc d;
    if (ble_gap_conn_find(s_conn, &d) != 0 || !d.sec_state.bonded) {
        return;
    }
    if (!s_announced) {
        s_rssi_q4 = (int16_t)(rssi * 16);
        s_announced = true;
        ESP_LOGI(TAG, "phone connected, rssi %d", rssi);
    } else {
        s_rssi_q4 += (int16_t)((rssi * 16 - s_rssi_q4) >> RSSI_EMA_SHIFT);
    }
    portENTER_CRITICAL(&s_lock);
    s_state.last_seen_us = esp_timer_get_time();
    s_state.rssi = (int8_t)(s_rssi_q4 / 16);
    portEXIT_CRITICAL(&s_lock);
}

static void sweep(void)
{
    seen_connected();
    int64_t last;
    portENTER_CRITICAL(&s_lock);
    last = s_state.last_seen_us;
    portEXIT_CRITICAL(&s_lock);
    if (s_announced && esp_timer_get_time() - last > (int64_t)BLE_PRESENCE_TIMEOUT_MS * 1000) {
        s_announced = false;
        ESP_LOGI(TAG, "phone lost (not seen for %d s)", BLE_PRESENCE_TIMEOUT_MS / 1000);
    }
}

static void on_tick(struct ble_npl_event *ev)
{
    (void)ev;
    static int n;
    const int64_t now = esp_timer_get_time();
    if (s_code_deadline_us && now > s_code_deadline_us) {
        code_answer(false);                 /* nobody pressed the button */
    }
    struct ble_gap_conn_desc d;
    if (s_enc_deadline_us && now > s_enc_deadline_us) {
        s_enc_deadline_us = 0;
        /* a peer with a known address but without the keys (spoofed, or it forgot the bond and
         * the window is closed) must not keep the only link busy */
        if (s_conn != BLE_HS_CONN_HANDLE_NONE && !pairing_active() && ble_gap_conn_find(s_conn, &d) == 0 &&
            !d.sec_state.encrypted) {
            ESP_LOGW(TAG, "link not encrypted in time: dropped");
            ble_gap_terminate(s_conn, BLE_ERR_REM_USER_CONN_TERM);
        }
    }
    if (s_blocked && now > s_unblock_us) {
        s_blocked = false;
        beacon_start();
    }
    ble_app_tick();
    if (++n >= SWEEP_TICKS) {
        n = 0;
        sweep();
    }
    ble_npl_callout_reset(&s_co_tick, ble_npl_time_ms_to_ticks32(TICK_MS));
}

/* outside the pairing window only bonded peers may stay connected */
static bool admit(uint16_t conn)
{
    struct ble_gap_conn_desc d;
    if (ble_gap_conn_find(conn, &d) != 0) {
        return false;
    }
    if (pairing_active() || addr_is_peer(&d.peer_id_addr) || addr_is_peer(&d.peer_ota_addr)) {
        return true;
    }
    const int64_t now = esp_timer_get_time();
    if (now - s_strangers_since_us > 60 * 1000000LL) {
        s_strangers_since_us = now;
        s_strangers = 0;
    }
    if (++s_strangers > STRANGERS_MAX && !s_blocked) {
        s_blocked = true;
        s_unblock_us = now + STRANGERS_BLOCK_MS * 1000LL;
        ESP_LOGW(TAG, "too many unknown peers: not connectable for %d s", STRANGERS_BLOCK_MS / 1000);
    }
    ESP_LOGI(TAG, "unknown peer dropped");
    ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM);
    return false;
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
            adv_restart();
            return 0;
        }
        s_conn = ev->connect.conn_handle;
        if (!admit(s_conn)) {
            return 0;                       /* DISCONNECT follows */
        }
        ble_app_on_connect(s_conn);
        s_enc_deadline_us = esp_timer_get_time() + ENC_DEADLINE_MS * 1000LL;
        beacon_start();                     /* connectable advertising ended with the link */
        /* a bonded phone gets a Security Request so the link is encrypted at once. A new phone
         * starts pairing itself (the app's createBond, or a read of a protected characteristic):
         * Android ignores a peripheral's Security Request while it is about to bond, and both
         * sides then wait 30 s for each other (SMP timeout) */
        if (ble_gap_conn_find(s_conn, &d) == 0 && (addr_is_peer(&d.peer_id_addr) || addr_is_peer(&d.peer_ota_addr))) {
            ESP_LOGI(TAG, "connected (handle %d), requesting security", s_conn);
            ble_gap_security_initiate(s_conn);
        } else {
            ESP_LOGI(TAG, "connected (handle %d), new peer: waiting for it to pair", s_conn);
        }
        return 0;

    case BLE_GAP_EVENT_DISCONNECT:
        ESP_LOGI(TAG, "disconnected (reason 0x%x)", ev->disconnect.reason);
        if (ev->disconnect.conn.conn_handle == s_code_conn) {
            code_clear();
        }
        ble_app_on_disconnect(ev->disconnect.conn.conn_handle);
        s_conn = BLE_HS_CONN_HANDLE_NONE;
        /* a bonded phone that lost its keys (app reinstalled, bond forgotten on the phone) cannot
         * re-pair over the old bond (the hardened NimBLE SM refuses it before the link is
         * encrypted): inside the pairing window its stale bond goes, so the next try is fresh */
        if (pairing_active() && !ev->disconnect.conn.sec_state.encrypted &&
            ev->disconnect.reason == BLE_HS_HCI_ERR(BLE_ERR_AUTH_FAIL) && addr_is_peer(&ev->disconnect.conn.peer_id_addr)) {
            ESP_LOGW(TAG, "pairing failed over an old bond: bond dropped, try again");
            ble_store_util_delete_peer(&ev->disconnect.conn.peer_id_addr);
            ble_app_forget(ev->disconnect.conn.peer_id_addr.type, ev->disconnect.conn.peer_id_addr.val);
            refresh_peers();
        }
        adv_restart();
        scan_start();
        return 0;

    case BLE_GAP_EVENT_ADV_COMPLETE:
        adv_restart();
        return 0;

    case BLE_GAP_EVENT_PASSKEY_ACTION:
        if (ev->passkey.params.action == BLE_SM_IOACT_NUMCMP) {
            if (!pairing_active()) {
                struct ble_sm_io io = {.action = BLE_SM_IOACT_NUMCMP, .numcmp_accept = 0};
                ble_sm_inject_io(ev->passkey.conn_handle, &io);
                ESP_LOGW(TAG, "pairing request outside the window: rejected");
                return 0;
            }
            s_code_conn = ev->passkey.conn_handle;
            portENTER_CRITICAL(&s_lock);
            s_state.code = (int32_t)ev->passkey.params.numcmp;
            portEXIT_CRITICAL(&s_lock);
            s_code_deadline_us = esp_timer_get_time() + CODE_MS * 1000LL;
            ESP_LOGI(TAG, "numeric comparison: code on the display, waiting for the button");
        } else {
            ESP_LOGW(TAG, "unsupported pairing action %d", ev->passkey.params.action);
        }
        return 0;

    case BLE_GAP_EVENT_ENC_CHANGE:
        if (ev->enc_change.conn_handle == s_code_conn) {
            code_clear();
        }
        if (ev->enc_change.status == 0 && ble_gap_conn_find(ev->enc_change.conn_handle, &d) == 0 &&
            d.sec_state.bonded) {
            const bool known = addr_is_peer(&d.peer_id_addr);
            refresh_peers();                /* new bond, or new keys after a repeat pairing */
            if (!known) {
                ESP_LOGI(TAG, "new bond: %02x:%02x:%02x:%02x:%02x:%02x (id type %d, %s)",
                         d.peer_id_addr.val[5], d.peer_id_addr.val[4], d.peer_id_addr.val[3],
                         d.peer_id_addr.val[2], d.peer_id_addr.val[1], d.peer_id_addr.val[0],
                         d.peer_id_addr.type, d.sec_state.authenticated ? "authenticated" : "just works");
            }
            if (!known) {
                /* new keys: an old app record for this address must be earned again (QR proof) */
                ble_app_forget(d.peer_id_addr.type, d.peer_id_addr.val);
            }
            ble_app_on_encrypted(ev->enc_change.conn_handle);
            /* the app flow closes the window after the QR proof; the old flow on the bond */
            if (!known && !ble_app_secret_active()) {
                pairing_stop("bonded");
            }
            seen_connected();
        } else if (ev->enc_change.status != 0) {
            ESP_LOGW(TAG, "encryption failed: %d", ev->enc_change.status);
        }
        return 0;

    case BLE_GAP_EVENT_REPEAT_PAIRING:
        /* the phone lost its keys: only inside the pairing window may it replace them */
        if (!pairing_active()) {
            ESP_LOGW(TAG, "repeat pairing outside the window: ignored");
            return BLE_GAP_REPEAT_PAIRING_IGNORE;
        }
        if (ble_gap_conn_find(ev->repeat_pairing.conn_handle, &d) == 0) {
            ble_store_util_delete_peer(&d.peer_id_addr);
        }
        return BLE_GAP_REPEAT_PAIRING_RETRY;

    case BLE_GAP_EVENT_SUBSCRIBE:
        ble_app_on_subscribe(ev->subscribe.conn_handle, ev->subscribe.attr_handle, ev->subscribe.cur_notify);
        return 0;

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
    if (ble_hs_id_copy_addr(s_own_addr_type & 1, s_own_addr, NULL) == 0) {
        s_own_addr_ok = true;
        ESP_LOGI(TAG, "own address %02x:%02x:%02x:%02x:%02x:%02x (type %d)", s_own_addr[5], s_own_addr[4],
                 s_own_addr[3], s_own_addr[2], s_own_addr[1], s_own_addr[0], s_own_addr_type);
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
    /* LESC Numeric Comparison: the code on the display, the BOOT button as "yes" */
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_DISPLAY_YESNO;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_mitm = 1;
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
        rc = ble_app_register();
    }
    if (rc == 0) {
        char name[24];
        gap_name(name, sizeof(name));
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
    ble_npl_callout_init(&s_co_tick, q, on_tick, NULL);
    ble_npl_event_init(&s_ev_beacon, on_beacon, NULL);
    ble_npl_callout_init(&s_co_burst_end, q, on_burst_end, NULL);
    portENTER_CRITICAL(&s_lock);
    s_state.code = -1;
    portEXIT_CRITICAL(&s_lock);
    ble_npl_callout_reset(&s_co_tick, ble_npl_time_ms_to_ticks32(TICK_MS));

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
    s_forget_one = false;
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

esp_err_t ble_presence_forget_peer(uint8_t type, const uint8_t val[6])
{
    if (!s_inited) {
        return ESP_ERR_INVALID_STATE;
    }
    xSemaphoreTake(s_forget_mutex, portMAX_DELAY);
    xSemaphoreTake(s_forget_done, 0);
    s_forget_one = true;
    s_forget_addr.type = type;
    memcpy(s_forget_addr.val, val, 6);
    ble_npl_eventq_put(nimble_port_get_dflt_eventq(), &s_ev_forget);
    bool done = xSemaphoreTake(s_forget_done, pdMS_TO_TICKS(2000)) == pdTRUE;
    xSemaphoreGive(s_forget_mutex);
    return done ? ESP_OK : ESP_ERR_TIMEOUT;
}

void ble_presence_code_reply(bool accept)
{
    if (!s_inited) {
        return;
    }
    s_code_accept = accept;
    s_code_req = true;
    ble_npl_eventq_put(nimble_port_get_dflt_eventq(), &s_ev_beacon);
}

bool ble_presence_ready(void)
{
    return s_inited;
}

bool ble_presence_own_addr(uint8_t out[6])
{
    if (!s_own_addr_ok) {
        return false;
    }
    memcpy(out, s_own_addr, 6);
    return true;
}
