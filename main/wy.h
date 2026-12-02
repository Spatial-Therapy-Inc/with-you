// 此刻 (Moment): the timer in pure C (no ESP-IDF; host tested by test/run.sh). Four scenes (花开时光 a face mask,
// 静水时光 a foot soak, 一盏茶 a tea break, 云眠 a nap), each with its own length; ready, running, paused, ringing when
// the time is up (again every WY_RING_EVERY_S until it is acknowledged, WY_RINGS times at most), done. The moments along
// the way (start, halfway, the last minute, the end) are where the lines TA recorded play, or a soft sound.
// The state is kept in NVS so that leaving for Tikpal and coming back carries on by the wall clock (only one firmware
// runs at a time: while Tikpal runs, nothing here does).
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { WY_MASK = 0, WY_FOOT, WY_TEA, WY_NAP, WY_SCENES } wy_scene_t;
typedef enum { WY_READY = 0, WY_RUNNING, WY_PAUSED, WY_RINGING, WY_DONE } wy_run_t;

typedef enum {
    WY_MOMENT_NONE = 0,
    WY_MOMENT_START,   // it started
    WY_MOMENT_MIDDLE,  // halfway (runs of WY_MIDDLE_MIN_S and longer)
    WY_MOMENT_LAST,    // a minute left (runs of WY_LAST_MIN_S and longer; not while napping)
    WY_MOMENT_END,     // time is up: ringing
    WY_MOMENT_RING,    // ringing again (nobody acknowledged it yet)
    WY_MOMENT_QUIET,   // rang WY_RINGS times unanswered: done, quietly
} wy_moment_t;

#define WY_RING_EVERY_S 30
#define WY_RINGS 6           // 3 minutes of ringing at most
#define WY_MIDDLE_MIN_S 240  // a halfway moment only for runs this long
#define WY_LAST_MIN_S 180    // a last-minute moment only for runs this long
#define WY_MAX_MIN 120       // what a launch may ask for at most

// ---------------------------------------------------------------- scenes and lengths

/** The scene's own minutes, what the dial offers: first, last, step; and the default. */
typedef struct {
    uint8_t first, last, step, dflt;
} wy_range_t;
const wy_range_t *wy_range(wy_scene_t scene);
/** Steps on the dial for the scene (1..ticks). */
int wy_ticks(wy_scene_t scene);
/** The step showing `minutes` (the nearest; 1..ticks). */
int wy_step_of(wy_scene_t scene, int minutes);
/** The minutes at `step` (clamped to 1..ticks). */
int wy_minutes_at(wy_scene_t scene, int step);

/** "mask", "foot", "tea", "nap" (app.json launch.params.scene): the scene, or -1. */
int wy_scene_from_key(const char *key);
const char *wy_scene_key(wy_scene_t scene);

// ---------------------------------------------------------------- what is kept between visits

typedef struct {
    uint8_t minutes[WY_SCENES];  // the length chosen for each scene
    uint8_t scene;               // the scene shown last
    bool started;                // started once: the home page's tip is not needed any more
} wy_prefs_t;

void wy_prefs_default(wy_prefs_t *p);
/** Brings every field into its range (a value read from NVS). */
void wy_prefs_clamp(wy_prefs_t *p);

/** This week's count per scene (a week starts on Monday, by the device's clock). */
typedef struct {
    int32_t week;  // weeks since 1970-01-05 (a Monday); -1: none yet
    uint8_t count[WY_SCENES];
    uint8_t days[WY_SCENES];  // bit 0 Monday .. bit 6 Sunday: the days of this week it was done
} wy_week_t;

void wy_week_init(wy_week_t *w);
/** The week `now_s` falls in. */
int32_t wy_week_of(int64_t now_s);
/** One more `scene` done at `now_s`: a new week starts the counts over. The scene's count now (1..255). */
int wy_week_add(wy_week_t *w, wy_scene_t scene, int64_t now_s);
/** How many `scene` this week (0 when `w` is another week's). */
int wy_week_count(const wy_week_t *w, wy_scene_t scene, int64_t now_s);
/** The days of this week `scene` was done (bit 0 Monday), 0 when `w` is another week's. */
uint8_t wy_week_days(const wy_week_t *w, wy_scene_t scene, int64_t now_s);
/** Today: 0 Monday .. 6 Sunday. */
int wy_weekday(int64_t now_s);

// ---------------------------------------------------------------- the timer

typedef struct {
    wy_scene_t scene;
    wy_run_t run;
    int32_t duration_s;  // this run's length
    int64_t end_s;       // RUNNING: when it ends; RINGING, DONE: when it ended
    int32_t left_s;      // READY, PAUSED: what is left; RUNNING: what was left when it was last noted
    bool clock_ok;       // end_s is on a real clock (RTC or network), so it still holds after a restart
    uint8_t played;      // moments already had this run (bits: 1 << WY_MOMENT_*)
    uint8_t rings;       // RINGING: rings so far
    int64_t next_ring_s; // RINGING: when it rings again
    // This visit (from opening the app to leaving it): what the buddy says when Tikpal is back.
    uint16_t visit_runs;      // runs finished
    uint32_t visit_s;         // their minutes, in seconds
    wy_scene_t visit_scene;   // the last one finished
    int32_t visit_last_s;     // ... and its length
    uint8_t visit_week;       // ... and how many of that scene this week (0: the clock is not known)
} wy_t;

/** Ready on `scene` with its length from `prefs`. The visit's counts start at 0. */
void wy_init(wy_t *t, const wy_prefs_t *prefs, wy_scene_t scene);
/** Ready on another scene (READY or DONE only: while a run goes on nothing changes). True when it changed. */
bool wy_select(wy_t *t, const wy_prefs_t *prefs, wy_scene_t scene);
/** A new length for the scene shown (READY only). */
bool wy_set_minutes(wy_t *t, int minutes);

/** Starts `scene` now for `minutes` (1..WY_MAX_MIN), whatever was going on: WY_MOMENT_START. */
wy_moment_t wy_start(wy_t *t, wy_scene_t scene, int minutes, int64_t now_s, bool clock_ok);
/** A tap: READY starts (WY_MOMENT_START), RUNNING pauses, PAUSED goes on, RINGING is acknowledged (done), DONE is
 *  ready again on the same scene. */
wy_moment_t wy_tap(wy_t *t, const wy_prefs_t *prefs, int64_t now_s, bool clock_ok);
void wy_pause(wy_t *t, int64_t now_s);
void wy_resume(wy_t *t, int64_t now_s, bool clock_ok);
/** Stops a run that is not over (PAUSED or RUNNING): ready again, nothing counted. */
void wy_cancel(wy_t *t, const wy_prefs_t *prefs);
/** Ringing, and someone heard it (a tap, the side key, picked up, turned face down): done. True when it was ringing. */
bool wy_ack(wy_t *t);

/** Every few hundred ms while the app runs: the moment that came, if one did. WY_MOMENT_END counts the run for the
 *  visit and, on a real clock, the week (`week` may be NULL); visit_week is then this week's count for its scene. */
wy_moment_t wy_tick(wy_t *t, int64_t now_s, wy_week_t *week);

int wy_left(const wy_t *t, int64_t now_s);
/** What is left, 0..1000 (the rim's countdown). */
int wy_left_permille(const wy_t *t, int64_t now_s);
/** Before saving: left_s holds what is left now (the fallback when the clock cannot be trusted later). */
void wy_note_left(wy_t *t, int64_t now_s);
/** Development: `seconds` left in the run as it stands. */
void wy_set_left(wy_t *t, int seconds, int64_t now_s);

/** Coming back (state read from NVS into a `t` from wy_init): a run goes on by the clock. Ended while the app was
 *  away: counted and DONE (never rings for nobody): true. The clock then or now not to be trusted: PAUSED with what was
 *  left. Left ringing or done: ready again on that scene (it was counted then). */
bool wy_resume_saved(wy_t *t, const wy_prefs_t *prefs, int64_t now_s, bool clock_ok, wy_week_t *week);

// ---------------------------------------------------------------- NVS

#define WY_PREFS_BLOB 8
#define WY_WEEK_BLOB 13
#define WY_STATE_BLOB 24

size_t wy_prefs_encode(const wy_prefs_t *p, uint8_t *out, size_t size);
/** False (and the defaults) when the blob is not one of ours. */
bool wy_prefs_decode(const uint8_t *in, size_t len, wy_prefs_t *p);
size_t wy_week_encode(const wy_week_t *w, uint8_t *out, size_t size);
bool wy_week_decode(const uint8_t *in, size_t len, wy_week_t *w);
/** The scene, run, length, end, left, clock, moments and rings (not the visit). */
size_t wy_state_encode(const wy_t *t, uint8_t *out, size_t size);
/** Into `t`: false, and `t` left as it was, when the blob is not one of ours. */
bool wy_state_decode(const uint8_t *in, size_t len, wy_t *t);

// ---------------------------------------------------------------- words

/** "15:00", "120:00": minutes and seconds however long. */
void wy_clock_text(int seconds, char *out, size_t size);
/** The scene's title: 「花开时光」「静水时光」「一盏茶」「云眠」 / Self Care, Unwind, Tea Time, Nap. */
const char *wy_scene_name(wy_scene_t scene, bool english);
/** What it is for: 「敷面膜」「泡脚」「茶歇」「午休」 / Face mask, Foot soak, Tea break, Nap. */
const char *wy_scene_what(wy_scene_t scene, bool english);
/** The ringing page's two lines (each at most 8 characters, spec 1): 「花开好了」 over 「轻轻揭下面膜」, 「水静了」 over
 *  「擦干脚，别着凉」, 「茶好了」 over 「趁热喝一口」, 「醒醒啦」 over 「慢慢坐起来」. */
const char *wy_end_line(wy_scene_t scene, bool english);
const char *wy_end_sub(wy_scene_t scene, bool english);
/** What is left, in words under the picture: 「还剩 12 分钟」, the tea 「还要 2 分钟」 and in its last minute 「还要 40
 *  秒」, the nap 「还能睡 18 分钟」; the last minute of the others 「最后 1 分钟」. */
void wy_left_text(wy_scene_t scene, int seconds, bool english, char *out, size_t size);
/** What was done: 「敷了 15 分钟面膜」「泡了 20 分钟脚」「喝了杯茶，歇了 3 分钟」「睡了 20 分钟」. */
void wy_done_line(wy_scene_t scene, int minutes, bool english, char *out, size_t size);
/** What the buddy says when Tikpal is back: wy_done_line and, but for the tea, 「，这周第 3 次」 / ", 3 this week".
 *  More runs: 「陪了你 2 次，共 35 分钟」. Empty when nothing was finished this visit. */
void wy_result_sentence(const wy_t *t, bool english, char *out, size_t size);
/** Whole minutes finished this visit. */
int wy_visit_minutes(const wy_t *t);
/** Seconds a running or paused run has kept so far (what wy_cancel is about to drop); 0 for the others. */
int32_t wy_kept(const wy_t *t, int64_t now_s);
/** The record of one run for the platform (yk_app_record "withyou.session", app.json's records): the scene, the
 *  minutes kept, the minutes it was set to, whether it ran to the end, as JSON in `out`. False (and `out` empty) when
 *  there is nothing worth keeping: stopped within its first minute, or `out` too small. */
bool wy_record_json(wy_scene_t scene, int32_t planned_s, int32_t kept_s, bool completed, char *out, size_t size);

/** Low battery (round-screen spec 9): told once at 15 % and once at 10 % of a discharge; plugged in, it starts over.
 *  `told` keeps what was said (start at 0). Returns the level to tell now, 15 or 10, else 0. */
int wy_battery_alert(uint8_t *told, int percent, bool charging);
/** Spec 10: 22:00 to 7:00 the sounds are half as loud. */
bool wy_night(int hour);

// ---------------------------------------------------------------- touch (spec 6)

/** A press here is on the dial: within `band` px of the glass's edge (YK_DIAL_TOUCH). */
bool wy_on_dial(int x, int y, int band);
/** Degrees clockwise from 12 o'clock, 0..360. */
float wy_angle(int x, int y);
/** The dial's step at `angle` of `ticks` steps: 1..ticks, the ring filled clockwise from the top up to the finger. */
int wy_dial_step(float angle, int ticks);
/** The finger moved too far from where it went down for a tap. */
bool wy_moved(int x0, int y0, int x, int y);

#ifdef __cplusplus
}
#endif
