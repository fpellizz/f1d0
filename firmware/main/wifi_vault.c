#include "wifi_vault.h"

#include <string.h>

#include "bootloader_random.h"
#include "esp_check.h"
#include "esp_efuse.h"
#include "esp_efuse_table.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"
#include "psa/crypto.h"

static const char *TAG = "vault";
static const char *NS = "f1d0v";

#define SECRET_LEN  32
#define NONCE_LEN   12
#define TAG_LEN     16
#define BLOB_VER    1

typedef struct {
    char ssid[33];
    uint8_t len;                            /* password length (0 = open network) */
    uint8_t nonce[NONCE_LEN];
    uint8_t data[VAULT_PASS_MAX + TAG_LEN]; /* ciphertext || GCM tag */
} entry_t;

typedef struct {
    uint8_t version;
    uint8_t count;
    entry_t e[VAULT_MAX];                   /* most recently used first */
} blob_t;

static blob_t s_blob;
static psa_key_id_t s_key;
static bool s_ready;
static SemaphoreHandle_t s_mutex;

static esp_err_t derive_key(const uint8_t secret[SECRET_LEN])
{
    /* key = SHA-256(label || secret from flash || eFuse unique ID || MAC): the last two are not in the flash */
    static const char label[] = "f1d0-wifi-vault-v1";
    uint8_t buf[sizeof(label) + SECRET_LEN + 16 + 6];
    size_t n = 0;
    memcpy(buf, label, sizeof(label));
    n += sizeof(label);
    memcpy(buf + n, secret, SECRET_LEN);
    n += SECRET_LEN;
    uint8_t uid[16] = {0};
    esp_efuse_read_field_blob(ESP_EFUSE_OPTIONAL_UNIQUE_ID, uid, sizeof(uid) * 8);
    bool uid_set = false;
    for (size_t i = 0; i < sizeof(uid); i++) {
        uid_set |= uid[i] != 0;
    }
    if (!uid_set) {
        ESP_LOGW(TAG, "no eFuse unique ID: the key depends on the flash secret and the MAC only");
    }
    memcpy(buf + n, uid, sizeof(uid));
    n += sizeof(uid);
    esp_efuse_mac_get_default(buf + n);
    n += 6;

    uint8_t key[32];
    size_t key_len = 0;
    psa_status_t st = psa_hash_compute(PSA_ALG_SHA_256, buf, n, key, sizeof(key), &key_len);
    memset(buf, 0, sizeof(buf));
    if (st != PSA_SUCCESS) {
        return ESP_FAIL;
    }
    psa_key_attributes_t attr = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&attr, PSA_KEY_TYPE_AES);
    psa_set_key_bits(&attr, 256);
    psa_set_key_usage_flags(&attr, PSA_KEY_USAGE_ENCRYPT | PSA_KEY_USAGE_DECRYPT);
    psa_set_key_algorithm(&attr, PSA_ALG_GCM);
    st = psa_import_key(&attr, key, sizeof(key), &s_key);
    memset(key, 0, sizeof(key));
    return st == PSA_SUCCESS ? ESP_OK : ESP_FAIL;
}

static esp_err_t save(void)
{
    nvs_handle_t h;
    ESP_RETURN_ON_ERROR(nvs_open(NS, NVS_READWRITE, &h), TAG, "open");
    esp_err_t err = nvs_set_blob(h, "nets", &s_blob, sizeof(s_blob));
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    return err;
}

static int find(const char *ssid)
{
    for (int i = 0; i < s_blob.count; i++) {
        if (strcmp(s_blob.e[i].ssid, ssid) == 0) {
            return i;
        }
    }
    return -1;
}

/* move entry i to the front */
static void promote(int i)
{
    if (i <= 0) {
        return;
    }
    const entry_t e = s_blob.e[i];
    memmove(&s_blob.e[1], &s_blob.e[0], (size_t)i * sizeof(entry_t));
    s_blob.e[0] = e;
}

esp_err_t vault_init(void)
{
    s_mutex = xSemaphoreCreateMutex();
    ESP_RETURN_ON_FALSE(s_mutex, ESP_ERR_NO_MEM, TAG, "mutex");
    ESP_RETURN_ON_FALSE(psa_crypto_init() == PSA_SUCCESS, ESP_FAIL, TAG, "psa init");

    nvs_handle_t h;
    ESP_RETURN_ON_ERROR(nvs_open(NS, NVS_READWRITE, &h), TAG, "open");
    uint8_t secret[SECRET_LEN];
    size_t len = sizeof(secret);
    esp_err_t kerr = nvs_get_blob(h, "k", secret, &len);
    if (kerr != ESP_OK && kerr != ESP_ERR_NVS_NOT_FOUND) {
        /* never replace an existing key on a read error: every saved password would be lost */
        nvs_close(h);
        ESP_LOGE(TAG, "cannot read the key: %s", esp_err_to_name(kerr));
        return kerr;
    }
    if (kerr == ESP_ERR_NVS_NOT_FOUND || len != sizeof(secret)) {
        /* first run: the RF is still off, enable the hardware entropy source explicitly */
        bootloader_random_enable();
        esp_fill_random(secret, sizeof(secret));
        bootloader_random_disable();
        esp_err_t err = nvs_set_blob(h, "k", secret, sizeof(secret));
        if (err == ESP_OK) {
            err = nvs_commit(h);
        }
        if (err != ESP_OK) {
            nvs_close(h);
            memset(secret, 0, sizeof(secret));
            ESP_LOGE(TAG, "cannot store the key: %s", esp_err_to_name(err));
            return err;
        }
        ESP_LOGI(TAG, "new key created");
    }
    len = sizeof(s_blob);
    if (nvs_get_blob(h, "nets", &s_blob, &len) != ESP_OK || len != sizeof(s_blob) || s_blob.version != BLOB_VER ||
        s_blob.count > VAULT_MAX) {
        memset(&s_blob, 0, sizeof(s_blob));
        s_blob.version = BLOB_VER;
    }
    nvs_close(h);

    const esp_err_t err = derive_key(secret);
    memset(secret, 0, sizeof(secret));
    ESP_RETURN_ON_ERROR(err, TAG, "key");
    s_ready = true;
    ESP_LOGI(TAG, "%u saved network(s)", s_blob.count);
    return ESP_OK;
}

esp_err_t vault_put(const char *ssid, const char *pass)
{
    const size_t plen = strlen(pass);
    ESP_RETURN_ON_FALSE(s_ready && ssid[0] && strlen(ssid) < 33 && plen <= VAULT_PASS_MAX, ESP_ERR_INVALID_ARG,
                        TAG, "bad entry");
    entry_t e = {0};
    strlcpy(e.ssid, ssid, sizeof(e.ssid));
    e.len = (uint8_t)plen;
    esp_fill_random(e.nonce, sizeof(e.nonce));
    size_t out_len = 0;
    const psa_status_t st = psa_aead_encrypt(s_key, PSA_ALG_GCM, e.nonce, sizeof(e.nonce), (const uint8_t *)e.ssid,
                                             strlen(e.ssid), (const uint8_t *)pass, plen, e.data, sizeof(e.data),
                                             &out_len);
    ESP_RETURN_ON_FALSE(st == PSA_SUCCESS && out_len == plen + TAG_LEN, ESP_FAIL, TAG, "encrypt (%d)", (int)st);

    xSemaphoreTake(s_mutex, portMAX_DELAY);
    int i = find(ssid);
    if (i < 0) {
        i = s_blob.count < VAULT_MAX ? s_blob.count++ : VAULT_MAX - 1;   /* full: replace the oldest */
    }
    s_blob.e[i] = e;
    promote(i);
    const esp_err_t err = save();
    xSemaphoreGive(s_mutex);
    ESP_LOGI(TAG, "saved \"%s\" (%u saved)", ssid, s_blob.count);
    return err;
}

bool vault_get(const char *ssid, char *pass, size_t size)
{
    if (!s_ready || !ssid[0]) {
        return false;
    }
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    const int i = find(ssid);
    entry_t e;
    if (i >= 0) {
        e = s_blob.e[i];
    }
    xSemaphoreGive(s_mutex);
    if (i < 0 || e.len > VAULT_PASS_MAX || size <= e.len) {
        return false;
    }
    size_t out_len = 0;
    const psa_status_t st = psa_aead_decrypt(s_key, PSA_ALG_GCM, e.nonce, sizeof(e.nonce), (const uint8_t *)e.ssid,
                                             strlen(e.ssid), e.data, (size_t)e.len + TAG_LEN, (uint8_t *)pass,
                                             size - 1, &out_len);
    if (st != PSA_SUCCESS || out_len != e.len) {
        ESP_LOGW(TAG, "cannot decrypt \"%s\" (%d)", ssid, (int)st);
        pass[0] = '\0';
        return false;
    }
    pass[out_len] = '\0';
    return true;
}

void vault_touch(const char *ssid)
{
    if (!s_ready) {
        return;
    }
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    const int i = find(ssid);
    if (i > 0) {
        promote(i);
        save();
    }
    xSemaphoreGive(s_mutex);
}

esp_err_t vault_forget(const char *ssid)
{
    if (!s_ready) {
        return ESP_ERR_INVALID_STATE;
    }
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    const int i = find(ssid);
    esp_err_t err = ESP_ERR_NOT_FOUND;
    if (i >= 0) {
        memmove(&s_blob.e[i], &s_blob.e[i + 1], (size_t)(s_blob.count - i - 1) * sizeof(entry_t));
        s_blob.count--;
        memset(&s_blob.e[s_blob.count], 0, sizeof(entry_t));
        err = save();
    }
    xSemaphoreGive(s_mutex);
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "forgot \"%s\"", ssid);
    }
    return err;
}

int vault_count(void)
{
    return s_ready ? s_blob.count : 0;
}

int vault_list(char ssids[][33], int max)
{
    if (!s_ready) {
        return 0;
    }
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    int n = 0;
    for (; n < s_blob.count && n < max; n++) {
        strlcpy(ssids[n], s_blob.e[n].ssid, 33);
    }
    xSemaphoreGive(s_mutex);
    return n;
}
