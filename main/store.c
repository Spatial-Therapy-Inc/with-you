#include "store.h"

#include "esp_log.h"
#include "nvs.h"

static const char *TAG = "with-you";
static const char *NS = "yk_withyou";

bool store_load(wy_prefs_t *prefs, wy_week_t *week, wy_t *t) {
    wy_prefs_default(prefs);
    wy_week_init(week);
    uint8_t blob[WY_STATE_BLOB];
    nvs_handle_t h;
    bool state = false;
    if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK) {
        wy_init(t, prefs, (wy_scene_t)prefs->scene);  // the first time: no namespace yet
        return false;
    }
    size_t len = sizeof(blob);
    if (nvs_get_blob(h, "prefs", blob, &len) == ESP_OK) wy_prefs_decode(blob, len, prefs);
    len = sizeof(blob);
    if (nvs_get_blob(h, "week", blob, &len) == ESP_OK) wy_week_decode(blob, len, week);
    wy_init(t, prefs, (wy_scene_t)prefs->scene);
    len = sizeof(blob);
    if (nvs_get_blob(h, "state", blob, &len) == ESP_OK) state = wy_state_decode(blob, len, t);
    nvs_close(h);
    return state;
}

static void put(const char *key, const uint8_t *blob, size_t len) {
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &h);
    if (err == ESP_OK) {
        err = nvs_set_blob(h, key, blob, len);
        if (err == ESP_OK) err = nvs_commit(h);
        nvs_close(h);
    }
    if (err != ESP_OK) ESP_LOGW(TAG, "saving %s: %s", key, esp_err_to_name(err));  // never erased: runs on without it
}

void store_save_prefs(const wy_prefs_t *prefs) {
    uint8_t blob[WY_PREFS_BLOB];
    put("prefs", blob, wy_prefs_encode(prefs, blob, sizeof(blob)));
}

void store_save_week(const wy_week_t *week) {
    uint8_t blob[WY_WEEK_BLOB];
    put("week", blob, wy_week_encode(week, blob, sizeof(blob)));
}

void store_save_state(const wy_t *t) {
    uint8_t blob[WY_STATE_BLOB];
    put("state", blob, wy_state_encode(t, blob, sizeof(blob)));
}
