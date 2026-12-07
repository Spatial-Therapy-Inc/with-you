#include "ui.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "art.h"
#include "board.h"
#include "cjk_font.h"
#include "esp_heap_caps.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "rec.h"
#include "sound.h"
#include "store.h"
#include "voice.h"
#include "yaykit_app.h"
#include "yaykit_haptic.h"
#include "yaykit_ui.h"
#include "yk_apps.h"
#include "yk_buddy.h"
#include "yk_hint.h"

#define TICK_MS 50
#define NOTE_MS 4000       // a note (the battery) stays this long
#define TIP_MS 4000        // 「点一下只看画面」 after a start
#define DIAL_SHOW_MS 1200  // the dial stays after the finger left
#define NAP_TEXT_MS 8000   // a nap's words go after this
#define NAP_DIM_S 10
#define NAP_DIM_PERCENT 10
#define TAP_MAX_MS 1500
#define TA_CARD WY_SCENES  // the last card on the home page

// The layout every page shares (the prototype's): the picture a little above the middle, the words below it.
#define LINE1_Y 346
#define LINE2_Y 380
#define HINT_Y 412
#define DOTS_Y 440
#define ARC_R 214

typedef enum { PAGE_HOME = 0, PAGE_RUN, PAGE_RING, PAGE_DONE, PAGE_REC } page_t;

static const float PREVIEW[WY_SCENES] = {.5f, .15f, .12f, 0};  // how far each picture is on its home card
static const char *const TA_LABEL_ZH[REC_LINES] = {"开场", "中途", "快到了", "结束", "叫醒"};
static const char *const TA_LABEL_EN[REC_LINES] = {"Start", "Halfway", "Almost", "The end", "Wake up"};
static const char *const TA_EXAMPLE_ZH[REC_LINES] = {"「开始啦，我陪着你」", "「我在呢，放松一点」", "「还有一分钟哦」",
                                                     "「好啦，今天也很好看」", "「该起来啦，睡得好吗」"};
static const char *const TA_EXAMPLE_EN[REC_LINES] = {"\"Here we go, I'm with you\"", "\"I'm here, relax\"",
                                                     "\"One more minute\"", "\"All done, you look lovely\"",
                                                     "\"Time to get up, sleepyhead\""};

static wy_t s_t;
static wy_prefs_t s_prefs;
static wy_week_t s_week;
static bool s_en;
static volatile int s_page;
static int s_card, s_slot;

// The pictures.
static uint8_t *s_bg, *s_base;
static uint16_t *s_frame;
static art_work_t s_work;
static lv_image_dsc_t s_dsc;
static art_slow_t s_slow;
static art_fast_t s_fast;
static int s_kind = -1;
static int64_t s_next_slow, s_next_fast, s_last_fast;

// The screen's objects.
static lv_obj_t *s_screen, *s_img, *s_arc, *s_head, *s_line1, *s_line2, *s_hint, *s_top, *s_mid, *s_pause,
    *s_dial_num, *s_dial_unit, *s_bubble, *s_bubble_text, *s_delete;
static lv_obj_t *s_dots[WY_SCENES + 1], *s_week_dot[7], *s_today, *s_ticks[30], *s_bars[4];
static yk_rim_t *s_rim;
static yk_yay_t *s_yay;
static yk_buddy_pack_t s_buddy;  // the user's buddy's pack, kept for the run: the Yay copies its figure, not its bytes

typedef struct {
    bool active;
    int x0, y0;
    int64_t t0;
    bool dial, dialing, moved, gestured;
} press_t;
static press_t s_press;

static volatile bool s_key_tap, s_key_down, s_key_cancel, s_key_hold, s_key_up, s_face_down, s_face_up, s_lift;
static bool s_woke_by_key, s_asleep, s_dimmed, s_down, s_hide_text, s_dialing;
static int64_t s_input_ms, s_tip_until, s_note_until, s_dial_until, s_text_until, s_bubble_from, s_quiet_check;
static const char *s_note;
static uint32_t s_note_color;
static uint8_t s_batt_told;
static int64_t s_batt_next;
static int s_batt_sim = -1;
static bool s_done_quiet;  // it rang for nobody
static int s_shown_left = -1;

static int64_t now_ms(void) { return esp_timer_get_time() / 1000; }
static int64_t now_s(void) { return (int64_t)time(NULL); }
static bool clock_ok(void) { return now_s() >= YK_APP_TIME_VALID_S; }

static int local_hour(void) {
    int off = 0;
    if (!clock_ok() || !board_pref_tz_offset(&off)) return -1;
    const int64_t local = now_s() + (int64_t)off * 60;
    return (int)((local / 3600) % 24);
}
static bool night(void) {
    const int h = local_hour();
    return h >= 0 && wy_night(h);
}

static const char *run_key(wy_run_t run) {
    static const char *const K[] = {"ready", "running", "paused", "ringing", "done"};
    return run <= WY_DONE ? K[run] : "?";
}
static const char *page_key(void) {
    static const char *const K[] = {"home", "run", "ring", "done", "ta"};
    return K[s_page];
}

static page_t page_of_run(void) {
    switch (s_t.run) {
    case WY_RUNNING:
    case WY_PAUSED: return PAGE_RUN;
    case WY_RINGING: return PAGE_RING;
    case WY_DONE: return PAGE_DONE;
    default: return PAGE_HOME;
    }
}

// ---------------------------------------------------------------- the pictures

static art_kind_t kind_now(void) {
    if (s_page == PAGE_REC) return ART_PEARLS_ARC;
    if (s_page == PAGE_HOME) return s_card == TA_CARD ? ART_PEARLS_ROW : (art_kind_t)s_card;
    return (art_kind_t)s_t.scene;
}

static float progress(void) {
    return s_t.duration_s > 0 ? 1 - wy_left(&s_t, now_s()) / (float)s_t.duration_s : 0;
}

/** What the slow and fast layers show now. */
static void art_state(void) {
    const float t = now_ms() / 1000.f;
    float p = 1;
    if (s_page == PAGE_HOME) p = s_card < TA_CARD ? PREVIEW[s_card] : 0;
    else if (s_page == PAGE_RUN) p = progress();
    // The flower: a little open from the start, opening fastest in the first third, nearly full by seven tenths
    // (linear, it seemed not to open at all for minutes).
    s_slow.open = s_page == PAGE_RUN ? .2f + .8f * (1 - powf(1 - p, 2.2f)) : p;
    s_slow.breathe = s_page == PAGE_RUN && s_t.run == WY_RUNNING ? 1 + .018f * sinf(t * 6.2831853f / 7) : 1;
    s_slow.rot = s_page == PAGE_HOME ? 0 : t * .012f;
    s_slow.glow = s_page == PAGE_RING ? .8f : 0;
    s_slow.steep = p;
    s_slow.reflect = t * .08f;
    float dawn = 0;
    if (s_page == PAGE_RING || s_page == PAGE_DONE) dawn = 1;
    else if (s_page == PAGE_RUN) dawn = fmaxf(0, 1 - wy_left(&s_t, now_s()) / 180.f);
    s_slow.dawn = s_fast.dawn = dawn;
    s_slow.dim = s_page == PAGE_DONE ? .55f : 0;
    s_slow.dial = s_dialing || now_ms() < s_dial_until;
    s_slow.pearls = rec_have();
    s_slow.active = s_page == PAGE_REC ? s_slot : -1;
    s_fast.heat = s_page == PAGE_RING || s_page == PAGE_DONE ? .35f : 1;
    s_fast.t = t;
}

// The drawing is slow on the device (the flower's region about 280 ms), so it happens in a task of its own, low priority,
// into a back buffer; the screen's task copies what is done to the front (a few ms) and asks for the next. Touch and
// keys answer at once meanwhile (spec 1.3: within 100 ms).
typedef struct {
    bool all, slow, fast;
    art_kind_t kind;
    art_slow_t s;
    art_fast_t f;
} art_req_t;
static struct {
    SemaphoreHandle_t lock;
    TaskHandle_t task;
    art_req_t req;            // what to draw next (the latest asked for)
    volatile bool ready;      // a drawing waits in the back buffer
    art_rect_t dirty;         // ... there
    uint16_t *back;
    volatile uint32_t ms_last, ms_max;
} A;

static void art_task(void *arg) {
    (void)arg;
    int drawn = -1;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        for (;;) {
            while (A.ready) vTaskDelay(pdMS_TO_TICKS(5));  // the front has not taken the last one yet
            xSemaphoreTake(A.lock, portMAX_DELAY);
            const art_req_t r = A.req;
            A.req.all = A.req.slow = A.req.fast = false;
            xSemaphoreGive(A.lock);
            if (!r.all && !r.slow && !r.fast) break;
            const int64_t t0 = esp_timer_get_time();
            art_rect_t dirty;
            if (r.all || (int)r.kind != drawn) {
                if ((int)r.kind != drawn) art_background(s_bg, r.kind, &s_work), drawn = r.kind;
                art_slow(s_base, s_bg, r.kind, &r.s, art_full(), &s_work);
                art_fast(A.back, s_base, r.kind, &r.f, art_full(), &s_work);
                dirty = art_full();
            } else {
                dirty = (art_rect_t){0, 0, 0, 0};
                if (r.slow) {
                    dirty = art_slow_rect(r.kind);
                    art_slow(s_base, s_bg, r.kind, &r.s, dirty, &s_work);
                }
                if (r.fast) dirty = art_union(dirty, art_fast_rect(r.kind));
                art_fast(A.back, s_base, r.kind, &r.f, dirty, &s_work);
            }
            const uint32_t ms = (uint32_t)((esp_timer_get_time() - t0) / 1000);
            A.ms_last = ms;
            if (ms > A.ms_max) A.ms_max = ms;
            if (r.all) printf("WY_ART kind=%d ms=%u\n", (int)r.kind, (unsigned)ms);  // only these: `snap` shares the console
            A.dirty = dirty;
            A.ready = true;
        }
    }
}

static void art_request(bool all, bool slow, bool fast) {
    art_state();
    xSemaphoreTake(A.lock, portMAX_DELAY);
    A.req.all |= all, A.req.slow |= slow, A.req.fast |= fast;
    A.req.kind = (art_kind_t)s_kind;
    A.req.s = s_slow;
    A.req.f = s_fast;
    xSemaphoreGive(A.lock);
    xTaskNotifyGive(A.task);
}

/** What the task drew goes to the front, and is shown. In the LVGL task. */
static void art_take(void) {
    if (!A.ready) return;
    const art_rect_t r = A.dirty;
    for (int y = r.y0; y < r.y1; y++)
        memcpy(s_frame + (size_t)y * ART_W + r.x0, A.back + (size_t)y * ART_W + r.x0, (size_t)(r.x1 - r.x0) * 2);
    if (!art_empty(r)) {
        const lv_area_t a = {r.x0, r.y0, r.x1 - 1, r.y1 - 1};
        lv_obj_invalidate_area(s_img, &a);
    }
    A.ready = false;
}

/** Everything again: a new page or scene. */
static void art_all(void) {
    const art_kind_t k = kind_now();
    if ((int)k != s_kind) {
        s_kind = k;
        art_fast_init(&s_fast);
    }
    art_request(true, false, false);
}

/** The slow layer again where it changes (the bloom, the tea, the dawn, the dial's disc). */
static void art_slow_update(void) { art_request(false, true, false); }

static void art_tick(void) {
    art_take();
    if (s_asleep || s_kind < 0) return;
    const int64_t ms = now_ms();
    const art_kind_t k = (art_kind_t)s_kind;
    const bool running = s_page == PAGE_RUN && s_t.run == WY_RUNNING;
    bool fast = false, slow = false;
    // The fast layer: ripples and steam ten times a second, the clouds twice.
    if (!art_empty(art_fast_rect(k)) && ms >= s_next_fast) {
        const float dt = s_last_fast ? (ms - s_last_fast) / 1000.f : 0;
        s_last_fast = ms;
        s_next_fast = ms + (k == ART_NAP ? 500 : 100);
        if (k == ART_FOOT)
            art_water_step(&s_fast, dt, s_page == PAGE_RUN ? progress() : PREVIEW[WY_FOOT],
                           running || s_page == PAGE_HOME, (esp_random() >> 8) / 16777216.f);
        if (k == ART_NAP && s_t.run != WY_PAUSED) art_clouds_step(&s_fast, dt);
        fast = true;
    }
    // The slow layer while it runs: the flower every second, the tea every two, the dawn every three once it comes.
    int period = 0;
    if (running && k == ART_MASK) period = 1000;
    if (running && k == ART_TEA) period = 2000;
    if (running && k == ART_NAP && wy_left(&s_t, now_s()) <= 180) period = 3000;
    if (period && ms >= s_next_slow) {
        s_next_slow = ms + period;
        slow = true;
    }
    if (fast || slow) art_request(false, slow, fast);
}

// ---------------------------------------------------------------- the screen: asleep, dimmed, awake

static void input(void) {
    s_input_ms = now_ms();
    yk_app_input();
    if (s_dimmed) {
        board_brightness_set(yk_app_brightness());
        s_dimmed = false;
    }
}

/** The screen goes dark only with the microphone closed (review F-02: no recording with the screen out). Turning the
 *  device face down while the side key is held on TA's page ends the line there, what was said so far is kept. */
static void sleep_screen(void) {
    if (s_asleep) return;
    if (rec_recording()) {
        rec_stop();
        printf("WY_REC stopped: the screen goes out\n");
    }
    board_display_sleep();
    s_asleep = true;
    printf("WY_SCREEN off page=%s\n", page_key());
}

static void wake_screen(void) {
    if (!s_asleep) return;
    board_display_wake(yk_app_brightness());
    lv_display_trigger_activity(NULL);
    s_asleep = false;
    s_dimmed = false;
    s_next_fast = s_next_slow = 0;
    printf("WY_SCREEN on page=%s\n", page_key());
    input();
}

/** Spec 12: a running timer never puts the screen out, only dims it (a nap: soon and low); recording neither. */
static void screen_idle(void) {
    if (s_asleep || rec_recording()) return;
    const int64_t idle = now_ms() - s_input_ms;
    const bool timing = s_page == PAGE_RUN || s_page == PAGE_RING;
    if (s_page == PAGE_RUN && s_t.scene == WY_NAP && s_t.run == WY_RUNNING && idle >= NAP_DIM_S * 1000) {
        if (!s_dimmed) board_brightness_set(NAP_DIM_PERCENT < yk_app_brightness() ? NAP_DIM_PERCENT : yk_app_brightness());
        s_dimmed = true;
        return;
    }
    const int off_s = yk_app_screen_off_s();
    if (off_s <= 0 || idle < (int64_t)off_s * 1000) return;
    if (timing) {
        if (!s_dimmed && yk_app_brightness() > YK_DIM_PERCENT) board_brightness_set(YK_DIM_PERCENT);
        s_dimmed = true;
    } else {
        sleep_screen();
    }
}

// ---------------------------------------------------------------- words

static void words(lv_obj_t *l, const char *text, int size, uint32_t color, lv_opa_t opa, int cy, int spacing) {
    if (!text || !text[0] || opa == 0) {
        lv_obj_set_hidden(l, true);
        return;
    }
    const lv_font_t *font = cjk_font_get(size);
    if (font) lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_obj_set_style_text_opa(l, opa, 0);
    lv_obj_set_style_text_letter_space(l, spacing, 0);
    if (strcmp(lv_label_get_text(l), text)) lv_label_set_text(l, text);
    lv_obj_set_y(l, cy - (font ? lv_font_get_line_height(font) : size) / 2);
    lv_obj_set_hidden(l, false);
}

static lv_opa_t opa_of(float a) { return (lv_opa_t)(a <= 0 ? 0 : a >= 1 ? 255 : (int)(a * 255)); }

static bool bubble_on(void) { return s_bubble_from && rec_playing(); }

/** The time's line round the edge. Its object is as big as the screen: restyling it redraws nearly everything, even to
 *  the same value, so the opacity is written only when it changes. */
static void show_arc(float frac, bool on, lv_opa_t opa) {
    static int shown_opa = -1;
    lv_obj_set_hidden(s_arc, !on);
    lv_obj_set_hidden(s_head, !on || frac <= .001f);
    if (!on) return;
    if (opa != shown_opa) {
        lv_obj_set_style_arc_opa(s_arc, opa, LV_PART_INDICATOR);
        shown_opa = opa;
    }
    lv_arc_set_value(s_arc, (int)(frac * 1000));
    const float a = (frac * 360 - 90) * 3.14159265f / 180;
    lv_obj_set_pos(s_head, ART_C + (int)lroundf(cosf(a) * ARC_R) - 4, ART_C + (int)lroundf(sinf(a) * ARC_R) - 4);
}

static void show_dial(bool on) {
    const wy_scene_t sc = (wy_scene_t)(s_card < TA_CARD ? s_card : 0);
    const int ticks = wy_ticks(sc), step = wy_step_of(sc, s_prefs.minutes[sc]);
    for (int i = 0; i < 30; i++) {
        lv_obj_set_hidden(s_ticks[i], !on || i >= ticks);
        if (!on || i >= ticks) continue;
        const float a = (-90 + 360.f * (i + .5f) / ticks) * 3.14159265f / 180;
        const bool lit = i < step;
        const int d = lit ? 7 : 4;
        lv_obj_set_size(s_ticks[i], d, d);
        lv_obj_set_pos(s_ticks[i], ART_C + (int)lroundf(cosf(a) * ARC_R) - d / 2, ART_C + (int)lroundf(sinf(a) * ARC_R) - d / 2);
        lv_obj_set_style_bg_opa(s_ticks[i], lit ? 242 : 64, 0);
    }
    char num[8];
    snprintf(num, sizeof(num), "%d", s_prefs.minutes[sc]);
    words(s_dial_num, on ? num : "", YK_SIZE_HERO_MIN, YK_INK, 255, ART_Y, 0);
    words(s_dial_unit, on ? (s_en ? "minutes" : "分钟") : "", YK_SIZE_STATUS, YK_CREAM, 217, ART_Y + 62, 0);
}

static void show_week(bool on) {
    const uint8_t days = wy_week_days(&s_week, s_t.scene, now_s());
    const int today = wy_weekday(now_s());
    for (int i = 0; i < 7; i++) {
        lv_obj_set_hidden(s_week_dot[i], !on);
        if (!on) continue;
        const bool done = days & (1u << i);
        lv_obj_set_style_bg_opa(s_week_dot[i], done ? 242 : 0, 0);
        lv_obj_set_style_border_opa(s_week_dot[i], done ? 0 : 90, 0);
        if (i == today) {
            lv_obj_set_pos(s_today, lv_obj_get_x(s_week_dot[i]) - 6, lv_obj_get_y(s_week_dot[i]) - 6);
        }
    }
    lv_obj_set_hidden(s_today, !on || !clock_ok());
}

/** All the words and objects of the page as it is now. */
static void show(void) {
    const int64_t ms = now_ms();
    // What the tick compares with, on every page: noted on the run page only, the ringing page (0 left) never matched it
    // and was drawn again every tick, the whole screen each time, until the screen's task starved the idle task (the
    // watchdog on a nap's ringing page, review 12-04).
    s_shown_left = wy_left(&s_t, now_s());
    const bool home = s_page == PAGE_HOME, ta_card = home && s_card == TA_CARD;
    const wy_scene_t sc = home ? (wy_scene_t)(s_card < TA_CARD ? s_card : 0) : s_t.scene;
    char buf[64], buf2[64];
    const float b = bubble_on() ? 1 : 0;  // TA speaking: the two lines give way
    lv_obj_set_hidden(s_bubble, !b);
    lv_obj_set_hidden(s_pause, !(s_page == PAGE_RUN && s_t.run == WY_PAUSED));
    lv_obj_set_hidden(s_delete, true);
    words(s_top, "", 18, YK_INK2, 0, 0, 0);
    words(s_mid, "", 24, YK_INK, 0, 0, 0);
    for (int i = 0; i <= WY_SCENES; i++) {
        lv_obj_set_hidden(s_dots[i], !home);
        lv_obj_set_style_bg_opa(s_dots[i], i == s_card ? 242 : 77, 0);
        lv_obj_set_size(s_dots[i], i == s_card ? 7 : 6, i == s_card ? 7 : 6);
    }
    show_week(s_page == PAGE_DONE);
    show_dial(home && !ta_card && (s_dialing || ms < s_dial_until));
    lv_obj_set_hidden(yk_yay_obj(s_yay), s_page != PAGE_DONE);
    if (s_page != PAGE_REC) {
        yk_rim_set(s_rim, YK_RIM_OFF, NULL);
    }
    const bool note = s_note && ms < s_note_until;

    switch (s_page) {
    case PAGE_HOME:
        show_arc(0, false, 0);
        if (ta_card) {
            const int n = __builtin_popcount(rec_have());
            words(s_line1, s_en ? "Their voice" : "TA 的声音", YK_SIZE_HEADING, YK_INK, 255, LINE1_Y, 6);
            if (n) snprintf(buf, sizeof(buf), s_en ? "%d lines recorded" : "录了 %d 句", n);
            words(s_line2, n ? buf : (s_en ? "Nothing yet" : "还没录"), YK_SIZE_STATUS, YK_INK2, 255, LINE2_Y, 0);
            words(s_hint, s_en ? "Tap to record" : "点一下去录", YK_SIZE_STATUS, YK_INK3, 255, HINT_Y, 0);
        } else {
            words(s_line1, wy_scene_name(sc, s_en), YK_SIZE_HEADING, YK_INK, 255, LINE1_Y, 8);
            snprintf(buf, sizeof(buf), s_en ? "%s · %d min" : "%s · %d 分钟", wy_scene_what(sc, s_en), s_prefs.minutes[sc]);
            words(s_line2, buf, YK_SIZE_STATUS, YK_CREAM, 217, LINE2_Y, 0);
            words(s_hint, note ? s_note : (s_en ? "Tap to start" : "点一下开始"), YK_SIZE_STATUS, note ? s_note_color : YK_CREAM,
                  note ? 255 : 128, HINT_Y, 0);
        }
        break;
    case PAGE_RUN: {
        const int left = wy_left(&s_t, now_s());
        show_arc(left / (float)s_t.duration_s, true, 217);
        float a = s_hide_text ? 0 : 1;
        if (sc == WY_NAP) a = ms < s_text_until ? 1 : 0;
        a *= 1 - b;
        wy_left_text(sc, left, s_en, buf, sizeof(buf));
        words(s_line1, wy_scene_name(sc, s_en), YK_SIZE_STATUS, YK_CREAM, opa_of(.9f * a), LINE1_Y, 8);
        words(s_line2, buf, YK_SIZE_SUBTITLE, YK_INK, opa_of(a), LINE2_Y, 0);
        const char *hint = note ? s_note : ms < s_tip_until && sc != WY_NAP ? (s_en ? "Tap for just the picture" : "点一下只看画面") : "";
        words(s_hint, hint, YK_SIZE_STATUS, note ? s_note_color : YK_CREAM, note ? 255 : opa_of(.5f * a), HINT_Y, 0);
        break;
    }
    case PAGE_RING:
        show_arc(1, true, 230);
        words(s_line1, wy_end_line(sc, s_en), YK_SIZE_HEADING, YK_INK, opa_of(1 - b), LINE1_Y, 6);
        words(s_line2, wy_end_sub(sc, s_en), YK_SIZE_STATUS, YK_CREAM, opa_of(.9f * (1 - b)), LINE2_Y, 0);
        words(s_hint, s_en ? "Tap to stop" : "点一下就停", YK_SIZE_STATUS, YK_CREAM, 128, HINT_Y, 0);
        break;
    case PAGE_DONE: {
        show_arc(0, false, 0);
        const int count = wy_week_count(&s_week, sc, now_s());
        if (sc == WY_TEA || !count) snprintf(buf, sizeof(buf), "%s", s_en ? "Done" : sc == WY_TEA ? "歇好了" : "好了");
        else snprintf(buf, sizeof(buf), s_en ? "%d this week" : "这周第 %d 次", count);
        wy_done_line(sc, (s_t.duration_s + 30) / 60, s_en, buf2, sizeof(buf2));
        words(s_line1, buf, YK_SIZE_HEADING, YK_INK, 255, LINE1_Y, 0);
        words(s_line2, buf2, YK_SIZE_STATUS, YK_INK2, 255, LINE2_Y, 0);
        words(s_hint, s_done_quiet ? (s_en ? "It rang while you were away" : "到点时你不在，没再响")
                                   : (s_en ? "Tap to go home" : "点一下回到主页"),
              YK_SIZE_STATUS, YK_INK3, 255, HINT_Y, 0);
        break;
    }
    case PAGE_REC: {
        show_arc(0, false, 0);
        const bool have = rec_have() & (1u << s_slot), recording = rec_recording();
        words(s_top, s_en ? TA_LABEL_EN[s_slot] : TA_LABEL_ZH[s_slot], YK_SIZE_STATUS, YK_INK2, 255, 150, 6);
        words(s_mid, s_en ? TA_EXAMPLE_EN[s_slot] : TA_EXAMPLE_ZH[s_slot], s_en ? YK_SIZE_SUBTITLE_SMALL : YK_SIZE_SUBTITLE,
              YK_INK, 255, 196, 0);
        if (recording) snprintf(buf, sizeof(buf), s_en ? "Listening · %d s" : "在听 · %d 秒", (int)rec_seconds());
        else if (rec_busy()) snprintf(buf, sizeof(buf), "%s", s_en ? "Saving…" : "正在存…");
        else snprintf(buf, sizeof(buf), "%s", s_en ? "Hold the side key and speak" : "按住侧键说一句");
        words(s_line1, buf, YK_SIZE_STATUS, recording ? YK_SAGE_TEXT : YK_CREAM, recording ? 255 : 179, 250, 0);
        words(s_line2, recording ? "" : have ? (s_en ? "Tap to listen" : "点一下试听") : (s_en ? "Something like this" : "比如这样说"),
              YK_SIZE_STATUS, YK_INK3, 255, 286, 0);
        words(s_hint, "", YK_SIZE_STATUS, YK_INK3, 0, HINT_Y, 0);
        lv_obj_set_hidden(s_delete, !have || recording || rec_busy());
        if (recording) {
            yk_rim_set(s_rim, YK_RIM_LISTEN, NULL);  // the screen says it is recording (the approval asks for it)
            yk_rim_level(s_rim, rec_level());
        } else {
            yk_rim_set(s_rim, YK_RIM_OFF, NULL);
        }
        break;
    }
    }
}

// ---------------------------------------------------------------- moving between pages

static void note(const char *text, uint32_t color) {
    s_note = text;
    s_note_color = color;
    s_note_until = now_ms() + NOTE_MS;
}

/** The timer changed: saved, shown, logged (tools follow WY_ lines). */
static void changed(void) {
    wy_note_left(&s_t, now_s());
    store_save_state(&s_t);
    printf("WY_STATE page=%s scene=%s run=%s left=%d runs=%u\n", page_key(), wy_scene_key(s_t.scene), run_key(s_t.run),
           wy_left(&s_t, now_s()), (unsigned)s_t.visit_runs);
    show();
}

static void beds(void) {
    const bool on = s_page == PAGE_RUN && s_t.run == WY_RUNNING;
    const bool nap_ring = s_page == PAGE_RING && s_t.scene == WY_NAP;  // the birds go on while it wakes you
    sound_bed(s_t.scene, on || nap_ring, nap_ring ? 1 : s_slow.dawn);
}

static void go(page_t page) {
    const bool kind_change = page != s_page;
    s_page = page;
    if (page == PAGE_HOME && s_card < TA_CARD && s_t.run == WY_READY) s_card = s_t.scene;
    s_bubble_from = 0;
    beds();
    if (kind_change || kind_now() != s_kind) art_all();
    changed();
}

static void go_home(void) {
    if (s_t.run == WY_DONE) wy_select(&s_t, &s_prefs, s_t.scene);
    s_card = s_t.scene;
    go(PAGE_HOME);
}

/** TA's line for a moment, if it was recorded: the bubble shows while it plays. Not recorded: the built-in guiding
 *  voice for that moment, if there is one (main/voice_clips.c). */
static bool ta_says(wy_moment_t m) {
    int line = -1, at = -1;
    if (m == WY_MOMENT_START) line = REC_START, at = 0;
    else if (m == WY_MOMENT_MIDDLE) line = REC_MIDDLE, at = 1;
    else if (m == WY_MOMENT_LAST) line = REC_LAST, at = 2;
    else if (m == WY_MOMENT_END) {
        line = s_t.scene == WY_NAP && (rec_have() & (1u << REC_WAKE)) ? REC_WAKE : REC_END;
        at = 3;
    }
    if (line < 0) return false;
    if (rec_play(line)) {
        s_bubble_from = now_ms();
        printf("WY_SAY ta line=%d\n", line);
        return true;
    }
    const yk_clip_t *clip = voice_clip(s_t.scene, at, s_en);
    const bool said = clip && yk_speak_clip(clip) == ESP_OK;
    if (said) printf("WY_SAY guide scene=%s at=%d bytes=%u\n", wy_scene_key(s_t.scene), at, (unsigned)clip->bytes);
    return said;
}

/** One run for the platform's records (动态, and 「我的此刻」 in the mini app): into yaykit_app's outbox, which Tikpal
 *  delivers when it is online. Under a minute is not kept. */
static void keep(int32_t kept_s, bool completed) {
    char data[96];
    if (!wy_record_json(s_t.scene, s_t.duration_s, kept_s, completed, data, sizeof(data))) return;
    const esp_err_t err = yk_app_record("withyou.session", data);
    printf("WY_RECORD %s err=%d\n", data, (int)err);
}

static void moment(wy_moment_t m) {
    switch (m) {
    case WY_MOMENT_START:
        sound_fx(FX_START, 0);
        yk_haptic_play(YK_HAPTIC_TICK);  // beside the sound, never instead of it (spec 1.7)
        s_tip_until = now_ms() + TIP_MS;
        s_text_until = now_ms() + NAP_TEXT_MS;
        s_hide_text = false;
        if (!s_prefs.started) {
            s_prefs.started = true;
            store_save_prefs(&s_prefs);
        }
        ta_says(m);
        break;
    case WY_MOMENT_MIDDLE: ta_says(m); break;  // halfway: only TA speaks, if TA recorded it
    case WY_MOMENT_LAST:
        sound_fx(FX_LAST, 0);  // the crystal bowl swells, and the words come over it
        ta_says(m);
        break;
    case WY_MOMENT_END:
        store_save_week(&s_week);
        keep(s_t.duration_s, true);
        // fall through
    case WY_MOMENT_RING: {
        if (!s_down) wake_screen();  // face down: it stays dark, the sound half as loud (spec 6)
        input();
        static const fx_kind_t RING[WY_SCENES] = {FX_RING_MASK, FX_RING_FOOT, FX_RING_TEA, FX_RING_NAP};
        sound_fx(RING[s_t.scene], s_t.rings);
        yk_haptic_play(YK_HAPTIC_NOTIFY);
        if (m == WY_MOMENT_END) ta_says(m);
        if (s_page != PAGE_RING) go(PAGE_RING);
        break;
    }
    case WY_MOMENT_QUIET:
        s_done_quiet = true;
        go(PAGE_DONE);
        break;
    default: break;
    }
    if (m != WY_MOMENT_NONE) printf("WY_MOMENT %d\n", (int)m);
    if (m == WY_MOMENT_START) go(PAGE_RUN);
    else changed();
}

static void ack(void) {
    if (!wy_ack(&s_t)) return;
    sound_fx_stop();
    yk_haptic_stop();
    s_done_quiet = false;
    input();
    go(PAGE_DONE);
}

static void start(wy_scene_t scene, int minutes) {
    s_prefs.scene = (uint8_t)scene;
    store_save_prefs(&s_prefs);
    s_card = scene;
    keep(wy_kept(&s_t, now_s()), false);  // a new run (Tikpal asked for one) drops the one going on
    moment(wy_start(&s_t, scene, minutes, now_s(), clock_ok()));
}

// ---------------------------------------------------------------- touch

static void select_card(int step) {
    const int next = s_card + step;
    if (next < 0 || next > TA_CARD) return;
    s_card = next;
    if (next < TA_CARD) {
        wy_select(&s_t, &s_prefs, (wy_scene_t)next);
        s_prefs.scene = (uint8_t)next;
        store_save_prefs(&s_prefs);
    }
    sound_fx(FX_TICK, 0);
    art_all();
    changed();
}

static void select_slot(int slot) {
    if (slot < 0 || slot >= REC_LINES || slot == s_slot) return;
    s_slot = slot;
    sound_fx(FX_TICK, 0);
    art_slow_update();
    show();
}

static void tap(int x, int y) {
    yk_hint_hide();
    switch (s_page) {
    case PAGE_HOME:
        if (s_card == TA_CARD) {
            const uint8_t have = rec_have();
            s_slot = 0;
            for (int i = 0; i < REC_LINES; i++)
                if (!(have & (1u << i))) { s_slot = i; break; }
            go(PAGE_REC);
        } else {
            start((wy_scene_t)s_card, s_prefs.minutes[s_card]);
        }
        break;
    case PAGE_RUN:
        if (s_t.run == WY_PAUSED) {
            wy_resume(&s_t, now_s(), clock_ok());
            beds();
            changed();
        } else if (s_t.scene == WY_NAP && now_ms() >= s_text_until) {
            s_text_until = now_ms() + 5000;  // a nap's words come back for a moment
            show();
        } else {
            s_hide_text = !s_hide_text;  // just the picture
            show();
        }
        break;
    case PAGE_RING: ack(); break;
    case PAGE_DONE: go_home(); break;
    case PAGE_REC: {
        // A pearl: that line; elsewhere: play the line.
        for (int i = 0; i < REC_LINES; i++) {
            const float a = (140 - i * 25) * 3.14159265f / 180;
            const int px = ART_C + (int)(cosf(a) * 168), py = ART_C + (int)(sinf(a) * 168);
            if (abs(x - px) < 26 && abs(y - py) < 26) {
                select_slot(i);
                return;
            }
        }
        if (rec_play(s_slot)) s_bubble_from = now_ms();
        break;
    }
    }
}

static void dial_to(int x, int y) {
    const wy_scene_t sc = (wy_scene_t)s_card;
    const int minutes = wy_minutes_at(sc, wy_dial_step(wy_angle(x, y), wy_ticks(sc)));
    if (!wy_set_minutes(&s_t, minutes)) return;
    s_prefs.minutes[sc] = (uint8_t)minutes;
    sound_fx(FX_TICK, 0);
    show();
}

static void on_touch(lv_event_t *e) {
    const lv_event_code_t code = lv_event_get_code(e);
    lv_indev_t *indev = lv_indev_active();
    lv_point_t pt = {0};
    if (indev) lv_indev_get_point(indev, &pt);
    switch (code) {
    case LV_EVENT_PRESSED:
        s_press = (press_t){.active = true, .x0 = pt.x, .y0 = pt.y, .t0 = now_ms(),
                            .dial = s_page == PAGE_HOME && s_card < TA_CARD && wy_on_dial(pt.x, pt.y, YK_DIAL_TOUCH)};
        input();
        sound_prepare();
        break;
    case LV_EVENT_PRESSING:
        if (!s_press.active) break;
        if (wy_moved(s_press.x0, s_press.y0, pt.x, pt.y)) {
            s_press.moved = true;
            if (s_press.dial && !s_press.dialing) {
                s_press.dialing = s_dialing = true;
                sound_hold(true);
                art_slow_update();  // the dark disc behind the minutes
            }
        }
        if (s_press.dialing) dial_to(pt.x, pt.y);
        break;
    case LV_EVENT_GESTURE: {
        if (!s_press.active || s_press.dialing) break;
        s_press.gestured = true;
        const lv_dir_t dir = indev ? lv_indev_get_gesture_dir(indev) : LV_DIR_NONE;
        // Left and right change the card (home) or the line (TA); up and down are nothing here (the top edge's
        // pull-down is the system's), and a swipe never leaves the app (spec 6).
        const int step = dir == LV_DIR_LEFT ? 1 : dir == LV_DIR_RIGHT ? -1 : 0;
        if (step && s_page == PAGE_HOME) select_card(step);
        else if (step && s_page == PAGE_REC && !rec_recording()) select_slot(s_slot + step);
        break;
    }
    case LV_EVENT_RELEASED:
    case LV_EVENT_PRESS_LOST:
        if (!s_press.active) break;
        s_press.active = false;
        if (s_press.dialing) {
            s_dialing = false;
            sound_hold(false);
            store_save_prefs(&s_prefs);
            s_dial_until = now_ms() + DIAL_SHOW_MS;
            show();
        } else if (code == LV_EVENT_RELEASED && !s_press.moved && !s_press.gestured &&
                   now_ms() - s_press.t0 < TAP_MAX_MS) {
            tap(pt.x, pt.y);
        }
        break;
    default: break;
    }
}

static void on_delete(lv_event_t *e) {
    (void)e;
    rec_delete(s_slot);
    input();
    show();
}

// ---------------------------------------------------------------- the tick

static void battery_check(void) {
    const int64_t ms = now_ms();
    if (ms < s_batt_next) return;
    s_batt_next = ms + 30000;
    board_battery_t b = {.percent = -1};
    if (s_batt_sim >= 0) b = (board_battery_t){.percent = s_batt_sim};
    else if (board_battery(&b) != ESP_OK) return;
    const int level = wy_battery_alert(&s_batt_told, b.percent, b.charging);
    if (!level) return;
    static char text[40];
    if (s_en) snprintf(text, sizeof(text), "Battery %d%%: time to charge", level);
    else snprintf(text, sizeof(text), "电量 %d%%，记得充电", level);
    note(text, YK_AMBER);
    printf("WY_BATTERY %d\n", level);
    show();
}

static void key_tap(void) {
    input();
    if (s_page == PAGE_RING) {  // whatever the screen was doing: the side key stops the ringing
        s_woke_by_key = false;
        ack();
        return;
    }
    if (s_woke_by_key) {
        s_woke_by_key = false;
        return;
    }
    if (s_asleep) {
        wake_screen();
        return;
    }
    // Spec 6: a short press stops (the timer) or goes back a level; on the home page it puts the screen out.
    switch (s_page) {
    case PAGE_HOME: sleep_screen(); break;
    case PAGE_RUN:
        if (s_t.run == WY_RUNNING) {
            wy_pause(&s_t, now_s());
            beds();
            changed();
        } else {
            keep(wy_kept(&s_t, now_s()), false);
            wy_cancel(&s_t, &s_prefs);
            go_home();
        }
        break;
    case PAGE_DONE: go_home(); break;
    case PAGE_REC:
        s_card = TA_CARD;
        go(PAGE_HOME);
        break;
    default: break;
    }
}

static void tick(lv_timer_t *timer) {
    (void)timer;
    const int64_t ms = now_ms();
    if (s_asleep && yk_apps_is_open()) wake_screen();
    if (s_key_down) {
        s_key_down = false;
        if (s_asleep) {
            wake_screen();
            s_woke_by_key = true;
        }
    }
    if (s_key_cancel) {
        s_key_cancel = false;
        s_woke_by_key = false;
    }
    if (s_key_hold) {
        s_key_hold = false;
        s_woke_by_key = false;
        if (s_page == PAGE_REC && !rec_busy() && rec_start(s_slot)) {
            input();
            show();
        }
    }
    if (s_key_up) {
        s_key_up = false;
        if (rec_recording()) rec_stop();
        show();
    }
    if (s_key_tap) {
        s_key_tap = false;
        key_tap();
    }
    if (s_face_down) {
        s_face_down = false;
        s_down = true;
        printf("WY_FACE down\n");
        sound_quiet(true, night());
        ack();
        sleep_screen();
    }
    if (s_face_up || s_lift) {
        const bool lift = s_lift;
        s_face_up = s_lift = false;
        s_down = false;
        printf("WY_FACE %s\n", lift ? "lift" : "up");
        sound_quiet(false, night());
        wake_screen();
        ack();
    }
    if (ms >= s_quiet_check) {  // the night's half volume follows the clock
        s_quiet_check = ms + 60000;
        sound_quiet(s_down, night());
    }

    const wy_moment_t m = wy_tick(&s_t, now_s(), &s_week);
    if (m != WY_MOMENT_NONE) moment(m);
    // The nap's birds come with the light.
    if (s_page == PAGE_RUN && s_t.scene == WY_NAP && s_t.run == WY_RUNNING && wy_left(&s_t, now_s()) <= 180) {
        s_slow.dawn = 1;
        beds();
    }
    battery_check();
    if (s_page == PAGE_REC && rec_recording() && rec_seconds() >= REC_MAX_S) rec_stop();
    art_tick();
    if (!s_asleep) {
        // The bubble: its bars move while TA speaks.
        if (bubble_on())
            for (int i = 0; i < 4; i++)
                lv_obj_set_height(s_bars[i], 6 + (int)(11 * fabsf(sinf(ms / 1000.f * 9 + i * 1.3f))));
        else if (s_bubble_from && ms - s_bubble_from > 800)
            s_bubble_from = 0;  // played out (a moment's grace for it to start)
        static int64_t next_show;
        if (wy_left(&s_t, now_s()) != s_shown_left || s_page == PAGE_REC || ms >= next_show) {
            next_show = ms + 500;
            show();
        }
    }
    screen_idle();
}

// ---------------------------------------------------------------- start

static lv_obj_t *dot(lv_obj_t *parent, int d, uint32_t color) {
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, d, d);
    lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
    lv_obj_set_clickable(o, false);
    return o;
}

static lv_obj_t *label(lv_obj_t *parent) {
    lv_obj_t *l = yk_ui_label(parent, "", 0, 0, BOARD_LCD_H_RES, YK_SIZE_STATUS, YK_INK);
    lv_obj_set_hidden(l, true);
    return l;
}

/** The user's own buddy on the done page. A Yay on YK_YAY_TRANSPARENT never reads a pack by itself (yk_yay.h: there
 *  yk_yay_buddy stays Pip), but it takes a figure (yk_yay_figure: Yay 0.3's photo face). So the pack of the buddy the user
 *  chose (Mote, Dial, Bloom, or the one made from a photo) is read here, once, at the start (yk_buddy_load is not for the
 *  LVGL task) and kept for the run. Pip, a pack not in the buddy slots, or no memory for it: the built-in Pip stays. */
static void hang_buddy(void) {
    const int buddy = board_pref_buddy();
    if (buddy == BOARD_BUDDY_YAY || buddy == BOARD_BUDDY_WOW || buddy == BOARD_BUDDY_AHA) return;  // Pip: no pack
    const bool read = yk_buddy_load(buddy, &s_buddy);
    const bool hung = read && yk_yay_figure(s_yay, &s_buddy.figure);
    if (read && !hung) yk_buddy_pack_free(&s_buddy);
    printf("WY_BUDDY pref=%d read=%d hung=%d why=%s\n", buddy, (int)read, (int)hung, read ? "-" : s_buddy.why ? s_buddy.why : "?");
}

static void build(void) {
    s_screen = lv_obj_create(NULL);
    lv_obj_set_scrollable(s_screen, false);
    lv_obj_set_style_bg_color(s_screen, lv_color_hex(YK_PAPER), 0);
    s_dsc = (lv_image_dsc_t){.header.magic = LV_IMAGE_HEADER_MAGIC, .header.cf = LV_COLOR_FORMAT_RGB565,
                             .header.w = ART_W, .header.h = ART_W, .header.stride = ART_W * 2,
                             .data_size = ART_BYTES565, .data = (const uint8_t *)s_frame};
    s_img = lv_image_create(s_screen);
    lv_image_set_src(s_img, &s_dsc);
    lv_obj_set_pos(s_img, 0, 0);
    lv_obj_set_clickable(s_img, false);
    s_rim = yk_rim_create(s_screen);

    // The time's line round the edge: cream, thin, the hero's own (spec 5 lets the hero have the edge).
    s_arc = lv_arc_create(s_screen);
    lv_obj_set_size(s_arc, ARC_R * 2 + 3, ARC_R * 2 + 3);
    lv_obj_set_pos(s_arc, ART_C - ARC_R - 1, ART_C - ARC_R - 1);
    lv_arc_set_rotation(s_arc, 270);
    lv_arc_set_bg_angles(s_arc, 0, 360);
    lv_arc_set_range(s_arc, 0, 1000);
    lv_obj_remove_style(s_arc, NULL, LV_PART_KNOB);
    lv_obj_set_clickable(s_arc, false);
    lv_obj_set_style_arc_opa(s_arc, 0, LV_PART_MAIN);
    lv_obj_set_style_arc_width(s_arc, 3, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(s_arc, lv_color_hex(YK_CREAM), LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(s_arc, true, LV_PART_INDICATOR);
    s_head = dot(s_screen, 9, YK_CREAM);

    for (int i = 0; i < 30; i++) s_ticks[i] = dot(s_screen, 4, YK_CREAM);
    for (int i = 0; i <= WY_SCENES; i++) {
        s_dots[i] = dot(s_screen, 6, YK_CREAM);
        lv_obj_set_pos(s_dots[i], ART_C - WY_SCENES * 9 + i * 18 - 3, DOTS_Y - 3);
    }
    for (int i = 0; i < 7; i++) {  // this week, Monday to Sunday, a short arc along the top
        const float a = (-129 + i * 13) * 3.14159265f / 180;
        s_week_dot[i] = dot(s_screen, 12, YK_CREAM);
        lv_obj_set_style_border_width(s_week_dot[i], 1, 0);
        lv_obj_set_style_border_color(s_week_dot[i], lv_color_hex(YK_CREAM), 0);
        lv_obj_set_pos(s_week_dot[i], ART_C + (int)lroundf(cosf(a) * 184) - 6, ART_C + (int)lroundf(sinf(a) * 184) - 6);
    }
    s_today = dot(s_screen, 24, YK_CREAM);
    lv_obj_set_style_bg_opa(s_today, 0, 0);
    lv_obj_set_style_border_width(s_today, 1, 0);
    lv_obj_set_style_border_color(s_today, lv_color_hex(YK_CREAM), 0);
    lv_obj_set_style_border_opa(s_today, 153, 0);
    // The buddy comes at the end only (spec 7: it does not take the picture's place).
    s_yay = yk_yay_create(s_screen, YK_YAY_CORNER, ART_C, ART_Y, YK_YAY_TRANSPARENT);
    lv_obj_set_clickable(yk_yay_obj(s_yay), false);
    hang_buddy();
    yk_yay_pose(s_yay, YK_YAY_DONE, 0);

    s_line1 = label(s_screen), s_line2 = label(s_screen), s_hint = label(s_screen);
    s_top = label(s_screen), s_mid = label(s_screen);
    s_dial_num = label(s_screen), s_dial_unit = label(s_screen);

    // TA speaking: a cream pill where the two lines are, its bars moving.
    s_bubble = lv_obj_create(s_screen);
    lv_obj_remove_style_all(s_bubble);
    lv_obj_set_size(s_bubble, 178, 44);
    lv_obj_set_pos(s_bubble, ART_C - 89, (LINE1_Y + LINE2_Y) / 2 - 22);
    lv_obj_set_style_radius(s_bubble, 22, 0);
    lv_obj_set_style_bg_opa(s_bubble, 240, 0);
    lv_obj_set_style_bg_color(s_bubble, lv_color_hex(YK_CREAM), 0);
    lv_obj_set_clickable(s_bubble, false);
    for (int i = 0; i < 4; i++) {
        s_bars[i] = dot(s_bubble, 4, YK_CORAL);
        lv_obj_set_style_radius(s_bars[i], 2, 0);
        lv_obj_set_width(s_bars[i], 4);
        lv_obj_align(s_bars[i], LV_ALIGN_LEFT_MID, 20 + i * 7, 0);
    }
    s_bubble_text = yk_ui_label(s_bubble, s_en ? "Their voice" : "TA 的声音", 0, 0, 110, YK_SIZE_STATUS, YK_PAPER);
    lv_obj_align(s_bubble_text, LV_ALIGN_LEFT_MID, 54, 0);
    lv_obj_set_hidden(s_bubble, true);

    // Paused: the picture dims, two lines over it.
    s_pause = lv_obj_create(s_screen);
    lv_obj_remove_style_all(s_pause);
    lv_obj_set_size(s_pause, ART_W, ART_W);
    lv_obj_set_style_bg_opa(s_pause, 115, 0);
    lv_obj_set_style_bg_color(s_pause, lv_color_hex(0x000000), 0);
    lv_obj_set_clickable(s_pause, false);
    lv_obj_t *p1 = yk_ui_label(s_pause, s_en ? "Paused" : "已暂停", 0, ART_Y - 18, ART_W, YK_SIZE_HEADING, YK_INK);
    lv_obj_t *p2 = yk_ui_label(s_pause, s_en ? "Tap to go on" : "点一下继续", 0, ART_Y + 26, ART_W, YK_SIZE_STATUS, YK_INK2);
    (void)p1, (void)p2;
    lv_obj_set_hidden(s_pause, true);

    s_delete = yk_ui_button(s_screen, s_en ? "Delete" : "删掉这句", ART_C - 64, 306, 128, 40, on_delete, NULL, YK_PANEL);
    lv_obj_set_hidden(s_delete, true);

    lv_obj_add_event_cb(s_screen, on_touch, LV_EVENT_ALL, NULL);
}

bool ui_start(const ui_config_t *cfg) {
    s_en = cfg->english;
    s_input_ms = now_ms();
    s_bg = heap_caps_malloc(ART_BYTES888, MALLOC_CAP_SPIRAM);
    s_base = heap_caps_malloc(ART_BYTES888, MALLOC_CAP_SPIRAM);
    s_work.rgb = heap_caps_malloc(ART_BYTES888, MALLOC_CAP_SPIRAM);
    s_work.cov = heap_caps_malloc((size_t)ART_W * ART_W, MALLOC_CAP_SPIRAM);
    s_frame = heap_caps_calloc(1, ART_BYTES565, MALLOC_CAP_SPIRAM);
    A.back = heap_caps_calloc(1, ART_BYTES565, MALLOC_CAP_SPIRAM);
    A.lock = xSemaphoreCreateMutex();
    if (!s_bg || !s_base || !s_work.rgb || !s_work.cov || !s_frame || !A.back || !A.lock) return false;
    // Low priority: the screen, the keys and the sound all come first. Its stack is small (the buffers are PSRAM).
    if (xTaskCreatePinnedToCoreWithCaps(art_task, "wy_art", 6144, NULL, 2, &A.task, 1, MALLOC_CAP_SPIRAM) != pdPASS)
        return false;

    const bool saved = store_load(&s_prefs, &s_week, &s_t);
    if (saved && wy_resume_saved(&s_t, &s_prefs, now_s(), clock_ok(), &s_week)) {
        store_save_week(&s_week);  // it ended while the app was away: done, counted, no ringing for nobody
        keep(s_t.duration_s, true);
        s_done_quiet = true;
        printf("WY_AWAY done scene=%s\n", wy_scene_key(s_t.scene));
    }
    s_card = s_t.scene;
    build();
    s_page = page_of_run();
    if (cfg->launch) {
        const wy_scene_t scene = cfg->launch_scene >= 0 ? (wy_scene_t)cfg->launch_scene : (wy_scene_t)s_prefs.scene;
        start(scene, cfg->launch_minutes > 0 ? cfg->launch_minutes : s_prefs.minutes[scene]);
    } else {
        go((page_t)s_page);
    }
    // The first picture before the screen lights (it starts dark: spec 8), at most 1.5 s.
    for (int i = 0; i < 150 && !A.ready; i++) vTaskDelay(pdMS_TO_TICKS(10));
    art_take();
    lv_screen_load(s_screen);
    if (yk_hint_should(YK_HINT_APPS)) yk_hint_show(s_screen, YK_HINT_APPS, NULL);
    lv_timer_create(tick, TICK_MS, NULL);
    return true;
}

// ---------------------------------------------------------------- other tasks

void ui_key_down(void) {
    s_key_down = true;
    sound_prepare();
}
void ui_key_tap(void) { s_key_tap = true; }
void ui_key_cancel(void) { s_key_cancel = true; }
bool ui_key_hold(void) {
    if (s_page != PAGE_REC) return false;  // elsewhere a hold is yaykit_app's (「回到主屏幕说？」)
    s_key_hold = true;
    return true;
}
bool ui_key_up(void) {
    if (s_page != PAGE_REC) return false;
    s_key_up = true;
    return true;
}
void ui_face_down(void) { s_face_down = true; }
void ui_face_up(void) { s_face_up = true; }
void ui_lift(void) { s_lift = true; }

void ui_snapshot(wy_t *out) {
    const bool locked = board_lock(150) == ESP_OK;
    *out = s_t;
    if (locked) board_unlock();
    wy_note_left(out, now_s());
}

void ui_describe(cJSON *reply) {
    const bool locked = board_lock(150) == ESP_OK;
    cJSON_AddStringToObject(reply, "page", page_key());
    cJSON_AddStringToObject(reply, "scene", wy_scene_key(s_t.scene));
    cJSON_AddStringToObject(reply, "run", run_key(s_t.run));
    cJSON_AddNumberToObject(reply, "left", wy_left(&s_t, now_s()));
    cJSON_AddNumberToObject(reply, "minutes", s_t.duration_s / 60);
    cJSON_AddNumberToObject(reply, "card", s_card);
    cJSON_AddNumberToObject(reply, "rings", s_t.rings);
    cJSON_AddNumberToObject(reply, "runs", s_t.visit_runs);
    cJSON_AddNumberToObject(reply, "week", wy_week_count(&s_week, s_t.scene, now_s()));
    cJSON_AddNumberToObject(reply, "lines", rec_have());
    if (locked) board_unlock();
}

int ui_dev(int argc, char **argv) {
    if (argc < 2) goto usage;
    board_lock(-1);
    int rc = 0;
    const char *a = argv[1], *b = argc > 2 ? argv[2] : "";
    if (!strcmp(a, "tap")) {
        input();
        tap(ART_C, ART_C);
    } else if (!strcmp(a, "key")) {
        s_key_tap = true;
    } else if (!strcmp(a, "hold")) {
        if (!ui_key_hold()) printf("WY_DEV hold: not on TA's page\n");
    } else if (!strcmp(a, "up")) {
        ui_key_up();
    } else if (!strcmp(a, "swipe") && (!strcmp(b, "left") || !strcmp(b, "right"))) {
        input();
        const int step = !strcmp(b, "left") ? 1 : -1;
        if (s_page == PAGE_HOME) select_card(step);
        else if (s_page == PAGE_REC) select_slot(s_slot + step);
    } else if (!strcmp(a, "dial") && argc > 2 && s_page == PAGE_HOME && s_card < TA_CARD) {
        if (wy_set_minutes(&s_t, atoi(b))) {
            s_prefs.minutes[s_card] = (uint8_t)(s_t.duration_s / 60);
            store_save_prefs(&s_prefs);
            changed();
        }
    } else if (!strcmp(a, "seconds") && argc > 2) {
        wy_set_left(&s_t, atoi(b), now_s());
        s_next_slow = 0;
        changed();
    } else if (!strcmp(a, "face") && !strcmp(b, "down")) {
        s_face_down = true;
    } else if (!strcmp(a, "face") && !strcmp(b, "up")) {
        s_face_up = true;
    } else if (!strcmp(a, "lift")) {
        s_lift = true;
    } else if (!strcmp(a, "battery") && argc > 2) {
        s_batt_sim = atoi(b);
        s_batt_next = 0;
    } else if (!strcmp(a, "lang") && (!strcmp(b, "zh") || !strcmp(b, "en"))) {
        s_en = !strcmp(b, "en");  // screenshots in either language (the words built once stay as they were)
        show();
    } else if (!strcmp(a, "art")) {
        printf("WY_ART kind=%d last=%u max=%u\n", s_kind, (unsigned)A.ms_last, (unsigned)A.ms_max);
        A.ms_max = 0;
        art_request(true, false, false);  // and the whole picture once more: its time comes as a WY_ART line
    } else {
        rc = 1;
    }
    board_unlock();
    if (!rc) return 0;
usage:
    printf("usage: wy tap | key | hold | up | swipe left|right | dial <minutes> | seconds <n> | face down|up | lift | "
           "battery <percent> | art | lang zh|en\n");
    return 1;
}
