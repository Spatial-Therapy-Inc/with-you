// 此刻 (Moment): a face mask, a foot soak, a tea break or a nap, kept with a picture that changes with the time (a
// flower opens, water grows still, tea deepens, the day dawns), a bed of sound, and the lines someone dear recorded.
// Start-up in the template's order (devkit/docs/app-guide.md 4): NVS (never erased) -> yaykit_app (crash loop guard) ->
// board -> clock, recording (it starts the board's audio at 16 kHz), speaker, vibration -> side key -> motion -> Yaykit
// Link -> launch parameters -> screen -> console -> yk_app_ready(). The timer is main/wy.c, the pictures main/art.c,
// the sounds main/synth.c and main/bed.c (host tested where they can be), TA's lines main/rec.c, the screen main/ui.c.
#include <stdio.h>
#include <string.h>

#include "board.h"
#include "cjk_font.h"
#include "esp_console.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "rec.h"
#include "sdkconfig.h"
#include "sound.h"
#include "store.h"
#include "ui.h"
#include "yaykit_app.h"
#include "yaykit_haptic.h"
#include "yaykit_key.h"
#include "yaykit_link.h"
#include "yaykit_motion.h"
#include "yaykit_ui.h"

#define APP_SLUG "with-you"
static const char *TAG = "with-you";

static bool s_english;

/** Through yaykit_app (yk_app_on_key), in the key task. A press wakes a dark screen at once, before its tap is known
 *  (delay_tap: the tap comes 0.45 s after the release). A short press then stops the ringing, pauses, goes back, or on
 *  the home page puts the screen out (spec 6); a hold records on TA's page (spec 6: 按住说话) and is yaykit_app's
 *  elsewhere (「回到主屏幕说？」); a double click is the app ring's. */
static bool on_key(const yk_key_event_t *ev, void *ctx) {
    (void)ctx;
    switch (ev->type) {
    case YK_KEY_DOWN:
        ui_key_down();
        return false;
    case YK_KEY_TAP:
        ui_key_tap();
        return true;
    case YK_KEY_HOLD:
        ui_key_cancel();  // the press was not a tap: it does not wake the screen as one
        return ui_key_hold();
    case YK_KEY_UP: return ui_key_up();
    case YK_KEY_DOUBLE:
        ui_key_cancel();
        return false;
    default:
        return false;
    }
}

/** In the motion task: only flags (the rules of the callback). Face down: quiet, the screen out, the timer runs on;
 *  turned back or picked up: the screen comes back; either stops a ringing. */
static void on_motion(const yk_motion_event_t *ev, void *ctx) {
    (void)ctx;
    switch (ev->kind) {
    case YK_MOTION_FACE_DOWN: ui_face_down(); break;
    case YK_MOTION_FACE_UP: ui_face_up(); break;
    case YK_MOTION_LIFT: ui_lift(); break;
    default: break;
    }
}

/** Leaving for Tikpal (the app ring, app.exit): the timer for next time, and what the buddy says and draws when it is
 *  back. Runs in a task of yaykit_app's, cut after YK_APP_LEAVE_MS (400 ms): keep it to writing. */
static void on_leave(void *ctx) {
    (void)ctx;
    rec_leave();  // the card first: nothing half written
    wy_t t;
    ui_snapshot(&t);
    store_save_state(&t);
    char sentence[80];
    wy_result_sentence(&t, s_english, sentence, sizeof(sentence));
    if (!sentence[0]) return;  // nothing finished this time: Tikpal just comes back
    const int minutes = wy_visit_minutes(&t);
    char data[96];
    snprintf(data, sizeof(data), "{\"scene\":\"%s\",\"runs\":%u,\"minutes\":%d}", wy_scene_key(t.visit_scene),
             (unsigned)t.visit_runs, minutes);
    yk_summary_t summary;
    yk_summary_init(&summary);
    char value[12];
    snprintf(value, sizeof(value), "%d", minutes);
    yk_summary_stat(&summary, value, s_english ? "minutes" : "分钟");
    if (t.visit_runs > 1) {
        snprintf(value, sizeof(value), "%u", (unsigned)t.visit_runs);
        yk_summary_stat(&summary, value, s_english ? "times" : "次");
    } else if (t.visit_week > 0 && t.visit_scene != WY_TEA) {
        snprintf(value, sizeof(value), "%u", (unsigned)t.visit_week);
        yk_summary_stat(&summary, value, s_english ? "this week" : "本周");
    }
    cJSON *doc = cJSON_Parse(data);
    yk_app_set_result_summary(sentence, &summary, doc);
    cJSON_Delete(doc);
}

static esp_err_t on_command(const char *name, const cJSON *args, cJSON *reply, const char **code, void *ctx) {
    (void)ctx;
    yk_app_input();
    esp_err_t err = yk_app_command(name, args, reply, code);  // app.exit, app.recovery, app.status
    if (err != ESP_ERR_NOT_SUPPORTED) return err;
    if (!strcmp(name, "withyou.status")) {
        ui_describe(reply);
        return ESP_OK;
    }
    *code = "UNKNOWN_COMMAND";
    return ESP_ERR_NOT_SUPPORTED;
}

static int heap_cmd(int argc, char **argv) {
    (void)argc, (void)argv;
    printf("HEAP internal=%u internal_min=%u psram=%u\n", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
           (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
           (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    return 0;
}

static void start_console(void) {
    esp_console_repl_t *repl = NULL;
    esp_console_repl_config_t cfg = ESP_CONSOLE_REPL_CONFIG_DEFAULT();
    cfg.prompt = APP_SLUG ">";
    cfg.task_stack_size = 8192;
    esp_console_dev_usb_serial_jtag_config_t usb = ESP_CONSOLE_DEV_USB_SERIAL_JTAG_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_console_new_repl_usb_serial_jtag(&usb, &cfg, &repl));
    esp_console_register_help_command();
    ESP_ERROR_CHECK(yk_link_register_console());
    ESP_ERROR_CHECK(yk_app_register_console());
    yk_ui_register_snapshot();
    const esp_console_cmd_t heap = {.command = "heap", .help = "available memory", .func = heap_cmd};
    ESP_ERROR_CHECK(esp_console_cmd_register(&heap));
#if CONFIG_YAY_DEV
    const esp_console_cmd_t wy = {.command = "wy",
                                  .help = "wy tap|key|swipe left|right|dial <min>|seconds <n>|face down|up|lift|"
                                          "battery <percent>",
                                  .func = ui_dev};
    ESP_ERROR_CHECK(esp_console_cmd_register(&wy));
#endif
    ESP_ERROR_CHECK(esp_console_start_repl(repl));
}

/** Tikpal's launch parameters (app.json launch.params): {"scene": "mask" | "foot" | "tea" | "nap", "minutes": 15}.
 *  A scene alone: its own length; minutes alone: the scene shown last; neither (opened by name): the home page. */
static void read_launch(ui_config_t *cfg) {
    yk_launch_t launch;
    cfg->launch_scene = -1;
    if (yk_app_launch(&launch) != ESP_OK || !launch.present) return;
    printf("WY_LAUNCH intent=%s params=%s\n", launch.intent, launch.params);
    cJSON *params = cJSON_Parse(launch.params);
    const cJSON *scene = cJSON_GetObjectItemCaseSensitive(params, "scene");
    const cJSON *minutes = cJSON_GetObjectItemCaseSensitive(params, "minutes");
    if (cJSON_IsString(scene)) cfg->launch_scene = wy_scene_from_key(scene->valuestring);
    if (cJSON_IsNumber(minutes) && minutes->valuedouble >= 1)
        cfg->launch_minutes = minutes->valuedouble > WY_MAX_MIN ? WY_MAX_MIN : (int)(minutes->valuedouble + 0.5);
    cfg->launch = cfg->launch_scene >= 0 || cfg->launch_minutes > 0;
    cJSON_Delete(params);
}

void app_main(void) {
    // 1. NVS: never erase it (it is shared with every app and holds the Wi-Fi credentials).
    esp_err_t err = nvs_flash_init();
    if (err != ESP_OK) ESP_LOGE(TAG, "NVS unavailable (%s); running without saved settings", esp_err_to_name(err));
    // 2. yaykit_app first, so that a crash anywhere below counts towards the crash loop guard.
    ESP_ERROR_CHECK(yk_app_start(&(yk_app_config_t){.slug = APP_SLUG, .version = APP_VERSION}));
    yk_app_on_leave(on_leave, NULL);
    // 3. Board and screen (dark until the first frame), the clock, the speaker, the vibration motor; then the side key.
    if (!board_display_start_opts(&(board_display_opts_t){.start_dark = true})) {
        ESP_LOGE(TAG, "display failed");
        return;
    }
    board_rtc_init();  // a timer left running survives leaving for Tikpal only on a real clock
    rec_init();        // before the speaker: it starts the board's audio at 16 kHz, which the speaker then shares
    sound_init();
    if (yk_haptic_init() != ESP_OK) ESP_LOGW(TAG, "no vibration: the sounds alone");
    // delay_tap: the first press of a double click (the app ring) is not a tap.
    ESP_ERROR_CHECK(yk_key_init(&(yk_key_config_t){.delay_tap = true}));
    ESP_ERROR_CHECK(yk_app_on_key(on_key, NULL));
    // Face down, face up, picked up: 56 Hz is enough (no shaking here).
    if (yk_motion_start(&(yk_motion_config_t){.odr_hz = 56, .on_event = on_motion}) != ESP_OK)
        ESP_LOGW(TAG, "no motion sensor: face down does nothing");
    // 4. Yaykit Link: `yk info` and `yk cmd` over USB (BLE stays off until asked for).
    const yk_link_config_t link = {.board = "tikpal-r1", .app_slug = APP_SLUG, .app_version = APP_VERSION,
                                   .layout = "yaykit-v1", .idle_seconds = 90, .on_command = on_command};
    ESP_ERROR_CHECK(yk_link_init(&link));
    // 5. Launch parameters from Tikpal (read once) and the owner's language.
    char locale[16];
    yk_app_locale(locale, sizeof(locale));  // "zh" when none
    s_english = yk_app_english();
    ui_config_t cfg = {.english = s_english};
    read_launch(&cfg);

    // 6. The screen; then confirm the image (the bootloader would roll back an app that never gets here).
    board_lock(-1);
    if (locale[0]) cjk_font_set_language(locale);
    ESP_ERROR_CHECK(cjk_font_init());
    yk_ui_set_english(s_english);
    if (!ui_start(&cfg)) ESP_LOGE(TAG, "no memory for the pictures");
    lv_refr_now(NULL);
    board_brightness_set(yk_app_brightness());  // the device's brightness, capped while the battery is low
    board_unlock();
    // 7. The console, then yk_app_ready(): its banner tells tools the app is up, so the console must already listen.
    start_console();
    yk_app_ready();
}
