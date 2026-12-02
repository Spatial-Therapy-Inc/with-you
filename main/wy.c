#include "wy.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define WY_C 233          // the screen's centre (466 x 466)
#define WY_EDGE 233       // the glass's radius
#define WY_TAP_SLOP 10    // px a finger may move and still tap (devkit app-guide 6)
#define WY_MOMENT_LATE_S 5  // a moment found later than this (the app was away) passes silently

// ---------------------------------------------------------------- scenes and lengths

static const wy_range_t RANGES[WY_SCENES] = {
    [WY_MASK] = {.first = 5, .last = 30, .step = 1, .dflt = 15},
    [WY_FOOT] = {.first = 5, .last = 40, .step = 5, .dflt = 20},
    [WY_TEA] = {.first = 1, .last = 10, .step = 1, .dflt = 3},
    [WY_NAP] = {.first = 10, .last = 60, .step = 5, .dflt = 20},
};
static const char *const KEYS[WY_SCENES] = {"mask", "foot", "tea", "nap"};

static wy_scene_t valid_scene(int scene) { return scene >= 0 && scene < WY_SCENES ? (wy_scene_t)scene : WY_MASK; }

const wy_range_t *wy_range(wy_scene_t scene) { return &RANGES[valid_scene(scene)]; }

int wy_ticks(wy_scene_t scene) {
    const wy_range_t *r = wy_range(scene);
    return (r->last - r->first) / r->step + 1;
}

int wy_step_of(wy_scene_t scene, int minutes) {
    const wy_range_t *r = wy_range(scene);
    if (minutes <= r->first) return 1;
    if (minutes >= r->last) return wy_ticks(scene);
    return (minutes - r->first + r->step / 2) / r->step + 1;
}

int wy_minutes_at(wy_scene_t scene, int step) {
    const wy_range_t *r = wy_range(scene);
    const int ticks = wy_ticks(scene);
    if (step < 1) step = 1;
    if (step > ticks) step = ticks;
    return r->first + (step - 1) * r->step;
}

int wy_scene_from_key(const char *key) {
    if (!key) return -1;
    for (int i = 0; i < WY_SCENES; i++)
        if (!strcmp(key, KEYS[i])) return i;
    return -1;
}

const char *wy_scene_key(wy_scene_t scene) { return KEYS[valid_scene(scene)]; }

static int clamp_minutes(wy_scene_t scene, int minutes) {
    return wy_minutes_at(scene, wy_step_of(scene, minutes));
}

// ---------------------------------------------------------------- prefs and the week

void wy_prefs_default(wy_prefs_t *p) {
    memset(p, 0, sizeof(*p));
    for (int i = 0; i < WY_SCENES; i++) p->minutes[i] = RANGES[i].dflt;
    p->scene = WY_MASK;
}

void wy_prefs_clamp(wy_prefs_t *p) {
    for (int i = 0; i < WY_SCENES; i++) p->minutes[i] = (uint8_t)clamp_minutes((wy_scene_t)i, p->minutes[i]);
    if (p->scene >= WY_SCENES) p->scene = WY_MASK;
}

void wy_week_init(wy_week_t *w) {
    memset(w, 0, sizeof(*w));
    w->week = -1;
}

int32_t wy_week_of(int64_t now_s) {
    // 1970-01-05 was a Monday: day 4 since the epoch.
    int64_t days = now_s / 86400;
    if (now_s < 0 && now_s % 86400) days--;
    int64_t d = days - 4;
    int64_t week = d / 7;
    if (d < 0 && d % 7) week--;
    return (int32_t)week;
}

int wy_week_add(wy_week_t *w, wy_scene_t scene, int64_t now_s) {
    const int32_t week = wy_week_of(now_s);
    if (w->week != week) {
        memset(w->count, 0, sizeof(w->count));
        memset(w->days, 0, sizeof(w->days));
        w->week = week;
    }
    scene = valid_scene(scene);
    if (w->count[scene] < 255) w->count[scene]++;
    w->days[scene] |= (uint8_t)(1u << wy_weekday(now_s));
    return w->count[scene];
}

int wy_weekday(int64_t now_s) {
    int64_t days = now_s / 86400;
    if (now_s < 0 && now_s % 86400) days--;
    const int64_t d = (days - 4) % 7;  // 1970-01-05, a Monday, is day 4
    return (int)(d < 0 ? d + 7 : d);
}

uint8_t wy_week_days(const wy_week_t *w, wy_scene_t scene, int64_t now_s) {
    return w->week == wy_week_of(now_s) ? w->days[valid_scene(scene)] : 0;
}

int wy_week_count(const wy_week_t *w, wy_scene_t scene, int64_t now_s) {
    return w->week == wy_week_of(now_s) ? w->count[valid_scene(scene)] : 0;
}

// ---------------------------------------------------------------- the timer

static void ready(wy_t *t, const wy_prefs_t *prefs, wy_scene_t scene) {
    t->scene = valid_scene(scene);
    t->run = WY_READY;
    t->duration_s = clamp_minutes(t->scene, prefs->minutes[t->scene]) * 60;
    t->left_s = t->duration_s;
    t->end_s = 0;
    t->played = 0;
    t->rings = 0;
    t->next_ring_s = 0;
}

void wy_init(wy_t *t, const wy_prefs_t *prefs, wy_scene_t scene) {
    memset(t, 0, sizeof(*t));
    ready(t, prefs, scene);
}

bool wy_select(wy_t *t, const wy_prefs_t *prefs, wy_scene_t scene) {
    if (t->run != WY_READY && t->run != WY_DONE) return false;
    const bool changed = t->run != WY_READY || t->scene != valid_scene(scene);
    ready(t, prefs, scene);
    return changed;
}

bool wy_set_minutes(wy_t *t, int minutes) {
    if (t->run != WY_READY) return false;
    const int s = clamp_minutes(t->scene, minutes) * 60;
    if (s == t->duration_s) return false;
    t->duration_s = t->left_s = s;
    return true;
}

wy_moment_t wy_start(wy_t *t, wy_scene_t scene, int minutes, int64_t now_s, bool clock_ok) {
    if (minutes < 1) minutes = 1;
    if (minutes > WY_MAX_MIN) minutes = WY_MAX_MIN;
    t->scene = valid_scene(scene);
    t->run = WY_RUNNING;
    t->duration_s = t->left_s = minutes * 60;
    t->end_s = now_s + t->duration_s;
    t->clock_ok = clock_ok;
    t->played = 1u << WY_MOMENT_START;
    t->rings = 0;
    t->next_ring_s = 0;
    return WY_MOMENT_START;
}

void wy_pause(wy_t *t, int64_t now_s) {
    if (t->run != WY_RUNNING) return;
    t->left_s = wy_left(t, now_s);
    t->run = WY_PAUSED;
}

void wy_resume(wy_t *t, int64_t now_s, bool clock_ok) {
    if (t->run != WY_PAUSED) return;
    t->end_s = now_s + t->left_s;
    t->clock_ok = clock_ok;
    t->run = WY_RUNNING;
}

void wy_cancel(wy_t *t, const wy_prefs_t *prefs) {
    if (t->run == WY_RUNNING || t->run == WY_PAUSED) ready(t, prefs, t->scene);
}

bool wy_ack(wy_t *t) {
    if (t->run != WY_RINGING) return false;
    t->run = WY_DONE;
    return true;
}

wy_moment_t wy_tap(wy_t *t, const wy_prefs_t *prefs, int64_t now_s, bool clock_ok) {
    switch (t->run) {
    case WY_READY: return wy_start(t, t->scene, t->duration_s / 60, now_s, clock_ok);
    case WY_RUNNING: wy_pause(t, now_s); break;
    case WY_PAUSED: wy_resume(t, now_s, clock_ok); break;
    case WY_RINGING: wy_ack(t); break;
    case WY_DONE: ready(t, prefs, t->scene); break;
    }
    return WY_MOMENT_NONE;
}

/** The run ended: counted for the visit and the week. */
static void finished(wy_t *t, int64_t now_s, wy_week_t *week) {
    t->visit_runs++;
    t->visit_s += (uint32_t)t->duration_s;
    t->visit_scene = t->scene;
    t->visit_last_s = t->duration_s;
    t->visit_week = (uint8_t)(week && t->clock_ok ? wy_week_add(week, t->scene, now_s) : 0);
}

/** A moment at `at_elapsed` seconds into the run: had once; heard only when it is found on time. */
static bool moment(wy_t *t, wy_moment_t m, int32_t elapsed, int32_t at_elapsed) {
    if (t->played & (1u << m) || elapsed < at_elapsed) return false;
    t->played |= (uint8_t)(1u << m);
    return elapsed - at_elapsed <= WY_MOMENT_LATE_S;
}

wy_moment_t wy_tick(wy_t *t, int64_t now_s, wy_week_t *week) {
    if (t->run == WY_RUNNING) {
        const int32_t left = (int32_t)(t->end_s - now_s);
        if (left <= 0) {
            t->run = WY_RINGING;
            t->left_s = 0;
            t->rings = 1;
            t->next_ring_s = now_s + WY_RING_EVERY_S;
            t->played |= (uint8_t)(1u << WY_MOMENT_END);
            finished(t, now_s, week);
            return WY_MOMENT_END;
        }
        const int32_t elapsed = t->duration_s - left;
        if (t->duration_s >= WY_MIDDLE_MIN_S && moment(t, WY_MOMENT_MIDDLE, elapsed, t->duration_s / 2))
            return WY_MOMENT_MIDDLE;
        if (t->scene != WY_NAP && t->duration_s >= WY_LAST_MIN_S &&
            moment(t, WY_MOMENT_LAST, elapsed, t->duration_s - 60))
            return WY_MOMENT_LAST;
        return WY_MOMENT_NONE;
    }
    if (t->run == WY_RINGING && now_s >= t->next_ring_s) {
        if (t->rings >= WY_RINGS) {
            t->run = WY_DONE;
            return WY_MOMENT_QUIET;
        }
        t->rings++;
        t->next_ring_s = now_s + WY_RING_EVERY_S;
        return WY_MOMENT_RING;
    }
    return WY_MOMENT_NONE;
}

int wy_left(const wy_t *t, int64_t now_s) {
    switch (t->run) {
    case WY_RUNNING: {
        const int64_t left = t->end_s - now_s;
        return left < 0 ? 0 : left > t->duration_s ? t->duration_s : (int)left;
    }
    case WY_READY:
    case WY_PAUSED: return t->left_s;
    default: return 0;
    }
}

int wy_left_permille(const wy_t *t, int64_t now_s) {
    if (t->duration_s <= 0) return 0;
    return (int)((int64_t)wy_left(t, now_s) * 1000 / t->duration_s);
}

void wy_note_left(wy_t *t, int64_t now_s) {
    if (t->run == WY_RUNNING) t->left_s = wy_left(t, now_s);
}

void wy_set_left(wy_t *t, int seconds, int64_t now_s) {
    if (seconds < 0) seconds = 0;
    if (seconds > t->duration_s) seconds = t->duration_s;
    if (t->run == WY_RUNNING) t->end_s = now_s + seconds;
    else if (t->run == WY_PAUSED || t->run == WY_READY) t->left_s = seconds;
}

bool wy_resume_saved(wy_t *t, const wy_prefs_t *prefs, int64_t now_s, bool clock_ok, wy_week_t *week) {
    switch (t->run) {
    case WY_RUNNING:
        if (!t->clock_ok || !clock_ok) {
            t->run = WY_PAUSED;  // left_s: what was left when it was saved
            if (t->left_s <= 0) t->left_s = 1;
            return false;
        }
        if (t->end_s - now_s <= 0) {
            t->left_s = 0;
            t->played |= (uint8_t)(1u << WY_MOMENT_END);
            finished(t, now_s, week);
            t->run = WY_DONE;
            return true;
        }
        return false;
    case WY_RINGING:
    case WY_DONE: ready(t, prefs, t->scene); return false;
    default: return false;
    }
}

// ---------------------------------------------------------------- NVS

static void put32(uint8_t *p, uint32_t v) {
    for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i));
}
static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static void put64(uint8_t *p, uint64_t v) {
    put32(p, (uint32_t)v);
    put32(p + 4, (uint32_t)(v >> 32));
}
static uint64_t get64(const uint8_t *p) { return (uint64_t)get32(p) | (uint64_t)get32(p + 4) << 32; }

#define PREFS_MAGIC 0x50  // 'P'
#define WEEK_MAGIC 0x4B   // 'K'
#define STATE_MAGIC 0x57  // 'W'
#define BLOB_VERSION 2  // 2: the scenes are mask, foot, tea, nap (0.1.0 had a plain timer and the nap third)

size_t wy_prefs_encode(const wy_prefs_t *p, uint8_t *out, size_t size) {
    if (size < WY_PREFS_BLOB) return 0;
    out[0] = PREFS_MAGIC;
    out[1] = BLOB_VERSION;
    memcpy(out + 2, p->minutes, WY_SCENES);
    out[6] = p->scene;
    out[7] = p->started ? 1 : 0;
    return WY_PREFS_BLOB;
}

bool wy_prefs_decode(const uint8_t *in, size_t len, wy_prefs_t *p) {
    wy_prefs_default(p);
    if (len != WY_PREFS_BLOB || in[0] != PREFS_MAGIC || in[1] != BLOB_VERSION) return false;
    memcpy(p->minutes, in + 2, WY_SCENES);
    p->scene = in[6];
    p->started = in[7] & 1;
    wy_prefs_clamp(p);
    return true;
}

size_t wy_week_encode(const wy_week_t *w, uint8_t *out, size_t size) {
    if (size < WY_WEEK_BLOB) return 0;
    out[0] = WEEK_MAGIC;
    put32(out + 1, (uint32_t)w->week);
    memcpy(out + 5, w->count, WY_SCENES);
    memcpy(out + 9, w->days, WY_SCENES);
    return WY_WEEK_BLOB;
}

bool wy_week_decode(const uint8_t *in, size_t len, wy_week_t *w) {
    wy_week_init(w);
    if (len != WY_WEEK_BLOB || in[0] != WEEK_MAGIC) return false;
    w->week = (int32_t)get32(in + 1);
    memcpy(w->count, in + 5, WY_SCENES);
    memcpy(w->days, in + 9, WY_SCENES);
    return true;
}

size_t wy_state_encode(const wy_t *t, uint8_t *out, size_t size) {
    if (size < WY_STATE_BLOB) return 0;
    memset(out, 0, WY_STATE_BLOB);
    out[0] = STATE_MAGIC;
    out[1] = BLOB_VERSION;
    out[2] = (uint8_t)t->scene;
    out[3] = (uint8_t)t->run;
    put32(out + 4, (uint32_t)t->duration_s);
    put64(out + 8, (uint64_t)t->end_s);
    put32(out + 16, (uint32_t)t->left_s);
    out[20] = t->clock_ok ? 1 : 0;
    out[21] = t->played;
    out[22] = t->rings;
    return WY_STATE_BLOB;
}

bool wy_state_decode(const uint8_t *in, size_t len, wy_t *t) {
    if (len != WY_STATE_BLOB || in[0] != STATE_MAGIC || in[1] != BLOB_VERSION) return false;
    if (in[2] >= WY_SCENES || in[3] > WY_DONE) return false;
    const int32_t duration = (int32_t)get32(in + 4), left = (int32_t)get32(in + 16);
    if (duration < 60 || duration > WY_MAX_MIN * 60 || left < 0 || left > duration) return false;
    t->scene = (wy_scene_t)in[2];
    t->run = (wy_run_t)in[3];
    t->duration_s = duration;
    t->end_s = (int64_t)get64(in + 8);
    t->left_s = left;
    t->clock_ok = in[20] & 1;
    t->played = in[21];
    t->rings = in[22];
    t->next_ring_s = 0;
    return true;
}

// ---------------------------------------------------------------- words

void wy_clock_text(int seconds, char *out, size_t size) {
    if (seconds < 0) seconds = 0;
    snprintf(out, size, "%d:%02d", seconds / 60, seconds % 60);  // a timer counts minutes: 60:00, not 1:00:00
}

#define PICK(zh, en) (english ? (en) : (zh))[valid_scene(scene)]

const char *wy_scene_name(wy_scene_t scene, bool english) {
    static const char *const ZH[WY_SCENES] = {"花开时光", "静水时光", "一盏茶", "云眠"};
    static const char *const EN[WY_SCENES] = {"Self Care", "Unwind", "Tea Time", "Nap"};
    return PICK(ZH, EN);
}

const char *wy_scene_what(wy_scene_t scene, bool english) {
    static const char *const ZH[WY_SCENES] = {"敷面膜", "泡脚", "茶歇", "午休"};
    static const char *const EN[WY_SCENES] = {"Face mask", "Foot soak", "Tea break", "Nap"};
    return PICK(ZH, EN);
}

const char *wy_end_line(wy_scene_t scene, bool english) {
    static const char *const ZH[WY_SCENES] = {"花开好了", "水静了", "茶好了", "醒醒啦"};
    static const char *const EN[WY_SCENES] = {"In full bloom", "Still water", "Tea's ready", "Wake up"};
    return PICK(ZH, EN);
}

const char *wy_end_sub(wy_scene_t scene, bool english) {
    static const char *const ZH[WY_SCENES] = {"轻轻揭下面膜", "擦干脚，别着凉", "趁热喝一口", "慢慢坐起来"};
    static const char *const EN[WY_SCENES] = {"Peel the mask off", "Dry your feet", "Drink it warm", "Sit up slowly"};
    return PICK(ZH, EN);
}

void wy_left_text(wy_scene_t scene, int seconds, bool english, char *out, size_t size) {
    scene = valid_scene(scene);
    if (seconds < 0) seconds = 0;
    const int minutes = (seconds + 59) / 60;
    if (scene == WY_TEA && seconds <= 60) {
        snprintf(out, size, english ? "%d seconds to go" : "还要 %d 秒", seconds);
    } else if (seconds <= 60) {
        snprintf(out, size, "%s", english ? "Last minute" : "最后 1 分钟");
    } else if (scene == WY_TEA) {
        snprintf(out, size, english ? "%d minutes to go" : "还要 %d 分钟", minutes);
    } else if (scene == WY_NAP) {
        snprintf(out, size, english ? "%d minutes of sleep left" : "还能睡 %d 分钟", minutes);
    } else {
        snprintf(out, size, english ? "%d minutes left" : "还剩 %d 分钟", minutes);
    }
}

void wy_done_line(wy_scene_t scene, int minutes, bool english, char *out, size_t size) {
    static const char *const ZH[WY_SCENES] = {"敷了 %d 分钟面膜", "泡了 %d 分钟脚", "喝了杯茶，歇了 %d 分钟", "睡了 %d 分钟"};
    static const char *const EN[WY_SCENES] = {"A %d-minute face mask", "A %d-minute foot soak", "A %d-minute tea break",
                                              "A %d-minute nap"};
    snprintf(out, size, PICK(ZH, EN), minutes);
}

int wy_visit_minutes(const wy_t *t) { return (int)(t->visit_s / 60); }

int32_t wy_kept(const wy_t *t, int64_t now_s) {
    if (t->run != WY_RUNNING && t->run != WY_PAUSED) return 0;
    return t->duration_s - wy_left(t, now_s);
}

bool wy_record_json(wy_scene_t scene, int32_t planned_s, int32_t kept_s, bool completed, char *out, size_t size) {
    if (!size) return false;
    out[0] = 0;
    if (completed || kept_s > planned_s) kept_s = planned_s;
    if (planned_s <= 0 || kept_s < 60) return false;
    const int n = snprintf(out, size, "{\"scene\":\"%s\",\"minutes\":%d,\"planned\":%d,\"completed\":%s}",
                           wy_scene_key(scene), (int)((kept_s + 30) / 60), (int)((planned_s + 30) / 60),
                           completed ? "true" : "false");
    if (n > 0 && (size_t)n < size) return true;
    out[0] = 0;
    return false;
}

void wy_result_sentence(const wy_t *t, bool english, char *out, size_t size) {
    if (!size) return;
    out[0] = 0;
    if (t->visit_runs == 0) return;
    if (t->visit_runs > 1) {
        if (english) snprintf(out, size, "%u moments, %d minutes in all", (unsigned)t->visit_runs, wy_visit_minutes(t));
        else snprintf(out, size, "陪了你 %u 次，共 %d 分钟", (unsigned)t->visit_runs, wy_visit_minutes(t));
        return;
    }
    wy_done_line(t->visit_scene, (t->visit_last_s + 30) / 60, english, out, size);
    const size_t n = strlen(out);
    if (n + 1 >= size || t->visit_week == 0 || t->visit_scene == WY_TEA) return;
    if (english) snprintf(out + n, size - (size_t)n, ", %u this week", (unsigned)t->visit_week);
    else snprintf(out + n, size - (size_t)n, "，这周第 %u 次", (unsigned)t->visit_week);
}

int wy_battery_alert(uint8_t *told, int percent, bool charging) {
    if (charging) *told = 0;
    if (charging || percent < 0) return 0;
    if (percent <= 10 && !(*told & 2)) {
        *told |= 3;  // straight to 10 %: 15 % is not said after it
        return 10;
    }
    if (percent <= 15 && !(*told & 1)) {
        *told |= 1;
        return 15;
    }
    return 0;
}

bool wy_night(int hour) { return hour >= 22 || hour < 7; }

// ---------------------------------------------------------------- touch

bool wy_on_dial(int x, int y, int band) {
    const int dx = x - WY_C, dy = y - WY_C, r = WY_EDGE - band;
    return dx * dx + dy * dy >= r * r;
}

float wy_angle(int x, int y) {
    float deg = atan2f((float)(x - WY_C), (float)(WY_C - y)) * 57.29578f;  // radians to degrees
    return deg < 0 ? deg + 360.0f : deg;
}

int wy_dial_step(float angle, int ticks) {
    if (ticks < 1) return 1;
    const int step = 1 + (int)(angle * (float)ticks / 360.0f);
    return step < 1 ? 1 : step > ticks ? ticks : step;
}

bool wy_moved(int x0, int y0, int x, int y) {
    const int dx = x - x0, dy = y - y0;
    return dx * dx + dy * dy > WY_TAP_SLOP * WY_TAP_SLOP;
}
