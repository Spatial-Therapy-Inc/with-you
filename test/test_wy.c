// Host tests for main/wy.c: the scenes and their lengths, a run from start to done, the moments, the rings, leaving and
// coming back, the week, NVS blobs, the words and the dial.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../main/wy.h"

static int s_fail;
#define CHECK(c)                                                         \
    do {                                                                 \
        if (!(c)) {                                                      \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);          \
            s_fail++;                                                    \
        }                                                                \
    } while (0)

#define DAY 86400LL
#define MONDAY (4 * DAY + 2000 * 7 * DAY)  // a Monday, 00:00 (1970-01-05 plus 2000 weeks)
#define T0 (MONDAY + 9 * 3600)             // that Monday, 09:00

static void test_ranges(void) {
    CHECK(wy_ticks(WY_MASK) == 26);
    CHECK(wy_ticks(WY_FOOT) == 8);
    CHECK(wy_ticks(WY_NAP) == 11);
    CHECK(wy_ticks(WY_TEA) == 10);
    for (int s = 0; s < WY_SCENES; s++) {
        const wy_range_t *r = wy_range((wy_scene_t)s);
        CHECK(wy_minutes_at((wy_scene_t)s, 1) == r->first);
        CHECK(wy_minutes_at((wy_scene_t)s, wy_ticks((wy_scene_t)s)) == r->last);
        CHECK(wy_minutes_at((wy_scene_t)s, wy_step_of((wy_scene_t)s, r->dflt)) == r->dflt);
        for (int step = 1; step <= wy_ticks((wy_scene_t)s); step++)
            CHECK(wy_step_of((wy_scene_t)s, wy_minutes_at((wy_scene_t)s, step)) == step);
    }
    CHECK(wy_minutes_at(WY_FOOT, wy_step_of(WY_FOOT, 22)) == 20);  // the nearest step
    CHECK(wy_minutes_at(WY_FOOT, wy_step_of(WY_FOOT, 23)) == 25);
    CHECK(wy_minutes_at(WY_NAP, 0) == 10);
    CHECK(wy_minutes_at(WY_NAP, 99) == 60);
    CHECK(wy_scene_from_key("nap") == WY_NAP);
    CHECK(wy_scene_from_key("tea") == WY_TEA);
    CHECK(wy_scene_from_key("timer") == -1);  // 0.1.0's plain timer is gone
    CHECK(wy_scene_from_key("bath") == -1);
    CHECK(wy_scene_from_key(NULL) == -1);
    CHECK(!strcmp(wy_scene_key(WY_FOOT), "foot"));
}

static void test_prefs(void) {
    wy_prefs_t p;
    wy_prefs_default(&p);
    CHECK(p.minutes[WY_MASK] == 15 && p.minutes[WY_FOOT] == 20 && p.minutes[WY_NAP] == 20 && p.minutes[WY_TEA] == 3);
    p.minutes[WY_FOOT] = 3;
    p.minutes[WY_NAP] = 200;
    p.scene = 9;
    wy_prefs_clamp(&p);
    CHECK(p.minutes[WY_FOOT] == 5 && p.minutes[WY_NAP] == 60 && p.scene == WY_MASK);

    uint8_t blob[WY_PREFS_BLOB];
    p.minutes[WY_MASK] = 18;
    p.scene = WY_NAP;
    p.started = true;
    CHECK(wy_prefs_encode(&p, blob, sizeof(blob)) == WY_PREFS_BLOB);
    wy_prefs_t q;
    CHECK(wy_prefs_decode(blob, sizeof(blob), &q));
    CHECK(q.minutes[WY_MASK] == 18 && q.scene == WY_NAP && q.started);
    blob[0] = 0;
    CHECK(!wy_prefs_decode(blob, sizeof(blob), &q));
    CHECK(q.minutes[WY_MASK] == 15);  // the defaults
}

static void test_run(void) {
    wy_prefs_t p;
    wy_prefs_default(&p);
    wy_week_t w;
    wy_week_init(&w);
    wy_t t;
    wy_init(&t, &p, WY_MASK);
    CHECK(t.run == WY_READY && t.duration_s == 900 && wy_left(&t, T0) == 900 && wy_left_permille(&t, T0) == 1000);

    // The dial only while ready.
    CHECK(wy_set_minutes(&t, 20));
    CHECK(!wy_set_minutes(&t, 20));
    CHECK(t.duration_s == 1200);
    CHECK(wy_set_minutes(&t, 15));

    CHECK(wy_tap(&t, &p, T0, true) == WY_MOMENT_START);
    CHECK(t.run == WY_RUNNING && wy_left(&t, T0 + 100) == 800);
    CHECK(!wy_set_minutes(&t, 25));
    CHECK(!wy_select(&t, &p, WY_FOOT));  // no other scene while it runs
    CHECK(wy_tick(&t, T0 + 100, &w) == WY_MOMENT_NONE);

    // Paused: the time stops; going on: from what was left.
    wy_tap(&t, &p, T0 + 200, true);
    CHECK(t.run == WY_PAUSED && wy_left(&t, T0 + 500) == 700);
    wy_tap(&t, &p, T0 + 500, true);
    CHECK(t.run == WY_RUNNING && wy_left(&t, T0 + 500) == 700);
    // Started at T0, 300 s paused: halfway (450 s in) is at T0 + 750, a minute left at T0 + 1140, the end at T0 + 1200.
    CHECK(wy_tick(&t, T0 + 749, &w) == WY_MOMENT_NONE);
    CHECK(wy_tick(&t, T0 + 750, &w) == WY_MOMENT_MIDDLE);
    CHECK(wy_tick(&t, T0 + 751, &w) == WY_MOMENT_NONE);  // once
    CHECK(wy_tick(&t, T0 + 1140, &w) == WY_MOMENT_LAST);
    CHECK(wy_tick(&t, T0 + 1141, &w) == WY_MOMENT_NONE);
    CHECK(wy_tick(&t, T0 + 1200, &w) == WY_MOMENT_END);
    CHECK(t.run == WY_RINGING && wy_left(&t, T0 + 1200) == 0 && wy_left_permille(&t, T0 + 1200) == 0);
    CHECK(t.visit_runs == 1 && t.visit_s == 900 && t.visit_scene == WY_MASK && t.visit_week == 1);
    CHECK(wy_week_count(&w, WY_MASK, T0 + 1200) == 1);

    // Rings every 30 s, six in all, then done quietly.
    CHECK(wy_tick(&t, T0 + 1229, &w) == WY_MOMENT_NONE);
    int rings = 1;
    for (int64_t s = T0 + 1230; s < T0 + 1200 + 400; s++) {
        const wy_moment_t m = wy_tick(&t, s, &w);
        if (m == WY_MOMENT_RING) rings++;
        if (m == WY_MOMENT_QUIET) {
            CHECK(s == T0 + 1200 + WY_RINGS * WY_RING_EVERY_S);
            break;
        }
    }
    CHECK(rings == WY_RINGS);
    CHECK(t.run == WY_DONE);
    CHECK(t.visit_runs == 1);  // counted once

    // Done, a tap: ready again on the same scene, its own length.
    wy_tap(&t, &p, T0 + 2000, true);
    CHECK(t.run == WY_READY && t.scene == WY_MASK && t.duration_s == 900);

    // Acknowledged while ringing.
    wy_start(&t, WY_TEA, 2, T0 + 3000, true);
    CHECK(wy_tick(&t, T0 + 3060, &w) == WY_MOMENT_NONE);  // 2 minutes: no halfway, no last minute
    CHECK(wy_tick(&t, T0 + 3120, &w) == WY_MOMENT_END);
    CHECK(wy_ack(&t) && t.run == WY_DONE);
    CHECK(!wy_ack(&t));
    CHECK(wy_tick(&t, T0 + 3200, &w) == WY_MOMENT_NONE);
    CHECK(t.visit_runs == 2 && wy_visit_minutes(&t) == 17);
    CHECK(wy_week_count(&w, WY_TEA, T0) == 1 && wy_week_count(&w, WY_MASK, T0) == 1);
}

static void test_moments(void) {
    wy_week_t w;
    wy_week_init(&w);
    wy_t t;
    wy_prefs_t p;
    wy_prefs_default(&p);
    wy_init(&t, &p, WY_NAP);
    // A nap: halfway, but no last-minute moment (do not wake the sleeper early).
    wy_start(&t, WY_NAP, 20, T0, true);
    int middle = 0, last = 0;
    for (int64_t s = T0; s < T0 + 1199; s++) {
        const wy_moment_t m = wy_tick(&t, s, &w);
        middle += m == WY_MOMENT_MIDDLE;
        last += m == WY_MOMENT_LAST;
    }
    CHECK(middle == 1 && last == 0);
    // Three minutes: a last minute, no halfway (shorter than WY_MIDDLE_MIN_S).
    wy_start(&t, WY_FOOT, 3, T0, true);
    middle = last = 0;
    for (int64_t s = T0; s < T0 + 179; s++) {
        const wy_moment_t m = wy_tick(&t, s, &w);
        middle += m == WY_MOMENT_MIDDLE;
        last += m == WY_MOMENT_LAST;
    }
    CHECK(middle == 0 && last == 1);
    // Found late (the app was away past it): passes without a sound, once.
    wy_start(&t, WY_MASK, 10, T0, true);
    CHECK(wy_tick(&t, T0 + 400, &w) == WY_MOMENT_NONE);  // 100 s late: had, silently
    CHECK(t.played & (1u << WY_MOMENT_MIDDLE));
    CHECK(wy_tick(&t, T0 + 401, &w) == WY_MOMENT_NONE);
    CHECK(wy_tick(&t, T0 + 545, &w) == WY_MOMENT_LAST);  // 5 s late: still heard
}

static void test_cancel_and_launch(void) {
    wy_prefs_t p;
    wy_prefs_default(&p);
    p.minutes[WY_FOOT] = 30;
    wy_t t;
    wy_init(&t, &p, WY_MASK);
    CHECK(wy_select(&t, &p, WY_FOOT));
    CHECK(!wy_select(&t, &p, WY_FOOT));
    CHECK(t.duration_s == 1800);
    wy_start(&t, WY_FOOT, 30, T0, true);
    wy_pause(&t, T0 + 60);
    wy_cancel(&t, &p);
    CHECK(t.run == WY_READY && t.duration_s == 1800 && t.visit_runs == 0);
    // What a launch asks for, whatever the scene's dial offers (1..120).
    CHECK(wy_start(&t, WY_TEA, 90, T0, true) == WY_MOMENT_START);
    CHECK(t.duration_s == 90 * 60);
    wy_start(&t, WY_TEA, 500, T0, true);
    CHECK(t.duration_s == WY_MAX_MIN * 60);
    wy_start(&t, WY_TEA, 0, T0, true);
    CHECK(t.duration_s == 60);
}

static void test_week(void) {
    CHECK(wy_week_of(4 * DAY) == 0);
    CHECK(wy_week_of(4 * DAY - 1) == -1);
    CHECK(wy_week_of(MONDAY) == wy_week_of(MONDAY + 7 * DAY - 1));
    CHECK(wy_week_of(MONDAY + 7 * DAY) == wy_week_of(MONDAY) + 1);
    wy_week_t w;
    wy_week_init(&w);
    CHECK(wy_week_count(&w, WY_MASK, T0) == 0);
    CHECK(wy_week_add(&w, WY_MASK, T0) == 1);
    CHECK(wy_week_add(&w, WY_MASK, T0 + 3 * DAY) == 2);
    CHECK(wy_week_add(&w, WY_FOOT, T0 + 6 * DAY) == 1);
    CHECK(wy_weekday(T0) == 0 && wy_weekday(T0 + 3 * DAY) == 3 && wy_weekday(T0 + 6 * DAY) == 6);
    CHECK(wy_weekday(4 * DAY - 1) == 6);  // 1970-01-04 was a Sunday
    CHECK(wy_week_days(&w, WY_MASK, T0) == 0x09);  // Monday and Thursday
    CHECK(wy_week_days(&w, WY_FOOT, T0) == 0x40);  // Sunday
    CHECK(wy_week_count(&w, WY_MASK, T0 + 6 * DAY) == 2);
    CHECK(wy_week_count(&w, WY_MASK, T0 + 7 * DAY) == 0);  // next Monday
    CHECK(wy_week_add(&w, WY_MASK, T0 + 7 * DAY) == 1);
    CHECK(wy_week_count(&w, WY_FOOT, T0 + 7 * DAY) == 0);

    uint8_t blob[WY_WEEK_BLOB];
    CHECK(wy_week_encode(&w, blob, sizeof(blob)) == WY_WEEK_BLOB);
    wy_week_t v;
    CHECK(wy_week_decode(blob, sizeof(blob), &v));
    CHECK(v.week == w.week && v.count[WY_MASK] == 1 && v.days[WY_MASK] == w.days[WY_MASK]);
    CHECK(!wy_week_decode(blob, 3, &v) && v.week == -1);

    // Not counted for the week when the clock is not known.
    wy_prefs_t p;
    wy_prefs_default(&p);
    wy_t t;
    wy_init(&t, &p, WY_MASK);
    wy_week_init(&w);
    wy_start(&t, WY_MASK, 5, 1000, false);
    CHECK(wy_tick(&t, 1300, &w) == WY_MOMENT_END);
    CHECK(t.visit_runs == 1 && t.visit_week == 0 && w.week == -1);
}

static void test_saved(void) {
    wy_prefs_t p;
    wy_prefs_default(&p);
    wy_week_t w;
    wy_week_init(&w);
    wy_t t, u;
    uint8_t blob[WY_STATE_BLOB];

    // Left running; back before the end: still running, by the clock.
    wy_init(&t, &p, WY_MASK);
    wy_start(&t, WY_NAP, 20, T0, true);
    wy_tick(&t, T0 + 600, &w);  // the halfway moment
    wy_note_left(&t, T0 + 610);
    CHECK(wy_state_encode(&t, blob, sizeof(blob)) == WY_STATE_BLOB);
    wy_init(&u, &p, WY_MASK);
    CHECK(wy_state_decode(blob, sizeof(blob), &u));
    CHECK(u.scene == WY_NAP && u.run == WY_RUNNING && u.duration_s == 1200 && u.left_s == 590);
    CHECK(u.played & (1u << WY_MOMENT_MIDDLE));
    CHECK(!wy_resume_saved(&u, &p, T0 + 700, true, &w));
    CHECK(u.run == WY_RUNNING && wy_left(&u, T0 + 700) == 500 && u.visit_runs == 0);

    // Back after the end: done and counted, no ringing for nobody.
    wy_init(&u, &p, WY_MASK);
    wy_state_decode(blob, sizeof(blob), &u);
    CHECK(wy_resume_saved(&u, &p, T0 + 5000, true, &w));
    CHECK(u.run == WY_DONE && u.visit_runs == 1 && u.visit_scene == WY_NAP && u.visit_week == 1);

    // The clock not to be trusted: paused with what was left when it was saved.
    wy_init(&u, &p, WY_MASK);
    wy_state_decode(blob, sizeof(blob), &u);
    CHECK(!wy_resume_saved(&u, &p, 5000, false, &w));
    CHECK(u.run == WY_PAUSED && wy_left(&u, 5000) == 590);

    // Left ringing: ready again on that scene.
    wy_start(&t, WY_FOOT, 5, T0, true);
    wy_tick(&t, T0 + 300, &w);
    CHECK(t.run == WY_RINGING);
    wy_state_encode(&t, blob, sizeof(blob));
    wy_init(&u, &p, WY_MASK);
    wy_state_decode(blob, sizeof(blob), &u);
    CHECK(!wy_resume_saved(&u, &p, T0 + 400, true, &w));
    CHECK(u.run == WY_READY && u.scene == WY_FOOT && u.duration_s == 1200);

    // Not ours.
    blob[0] = 'X';
    CHECK(!wy_state_decode(blob, sizeof(blob), &u));
    wy_state_encode(&t, blob, sizeof(blob));
    blob[2] = 7;  // no such scene
    CHECK(!wy_state_decode(blob, sizeof(blob), &u));
    CHECK(!wy_state_decode(blob, 10, &u));
}

static void test_words(void) {
    char text[96];
    wy_clock_text(900, text, sizeof(text));
    CHECK(!strcmp(text, "15:00"));
    wy_clock_text(7199, text, sizeof(text));
    CHECK(!strcmp(text, "119:59"));
    wy_clock_text(-3, text, sizeof(text));
    CHECK(!strcmp(text, "0:00"));
    CHECK(!strcmp(wy_scene_name(WY_FOOT, false), "静水时光"));
    CHECK(!strcmp(wy_scene_what(WY_FOOT, false), "泡脚"));
    CHECK(!strcmp(wy_scene_name(WY_TEA, true), "Tea Time"));
    CHECK(!strcmp(wy_end_line(WY_MASK, false), "花开好了"));
    CHECK(!strcmp(wy_end_sub(WY_NAP, false), "慢慢坐起来"));
    wy_left_text(WY_MASK, 721, false, text, sizeof(text));
    CHECK(!strcmp(text, "还剩 13 分钟"));
    wy_left_text(WY_MASK, 60, false, text, sizeof(text));
    CHECK(!strcmp(text, "最后 1 分钟"));
    wy_left_text(WY_TEA, 130, false, text, sizeof(text));
    CHECK(!strcmp(text, "还要 3 分钟"));
    wy_left_text(WY_TEA, 40, false, text, sizeof(text));
    CHECK(!strcmp(text, "还要 40 秒"));
    wy_left_text(WY_NAP, 1080, false, text, sizeof(text));
    CHECK(!strcmp(text, "还能睡 18 分钟"));
    wy_left_text(WY_NAP, 1080, true, text, sizeof(text));
    CHECK(!strcmp(text, "18 minutes of sleep left"));
    wy_done_line(WY_TEA, 3, false, text, sizeof(text));
    CHECK(!strcmp(text, "喝了杯茶，歇了 3 分钟"));

    wy_prefs_t p;
    wy_prefs_default(&p);
    wy_t t;
    wy_init(&t, &p, WY_MASK);
    wy_result_sentence(&t, false, text, sizeof(text));
    CHECK(text[0] == 0);  // nothing finished: nothing to say
    t.visit_runs = 1;
    t.visit_s = 900;
    t.visit_last_s = 900;
    t.visit_scene = WY_MASK;
    t.visit_week = 3;
    wy_result_sentence(&t, false, text, sizeof(text));
    CHECK(!strcmp(text, "敷了 15 分钟面膜，这周第 3 次"));
    wy_result_sentence(&t, true, text, sizeof(text));
    CHECK(!strcmp(text, "A 15-minute face mask, 3 this week"));
    t.visit_week = 0;
    wy_result_sentence(&t, false, text, sizeof(text));
    CHECK(!strcmp(text, "敷了 15 分钟面膜"));
    t.visit_scene = WY_TEA;
    t.visit_last_s = 180;
    t.visit_week = 2;  // a tea break does not count the week aloud
    wy_result_sentence(&t, false, text, sizeof(text));
    CHECK(!strcmp(text, "喝了杯茶，歇了 3 分钟"));
    t.visit_runs = 2;
    t.visit_s = 2100;
    wy_result_sentence(&t, false, text, sizeof(text));
    CHECK(!strcmp(text, "陪了你 2 次，共 35 分钟"));
    wy_result_sentence(&t, true, text, sizeof(text));
    CHECK(!strcmp(text, "2 moments, 35 minutes in all"));
    char small[8];
    wy_result_sentence(&t, false, small, sizeof(small));  // cut, never past the end
    CHECK(strlen(small) < sizeof(small));
}

static void test_battery_night(void) {
    uint8_t told = 0;
    CHECK(wy_battery_alert(&told, 50, false) == 0);
    CHECK(wy_battery_alert(&told, 15, false) == 15);
    CHECK(wy_battery_alert(&told, 14, false) == 0);
    CHECK(wy_battery_alert(&told, 10, false) == 10);
    CHECK(wy_battery_alert(&told, 9, false) == 0);
    CHECK(wy_battery_alert(&told, 9, true) == 0 && told == 0);
    CHECK(wy_battery_alert(&told, 8, false) == 10);
    CHECK(wy_battery_alert(&told, 14, false) == 0);  // after 10 %, 15 % is not said
    CHECK(wy_night(22) && wy_night(0) && wy_night(6));
    CHECK(!wy_night(7) && !wy_night(13) && !wy_night(21));
}

static void test_dial(void) {
    CHECK(wy_on_dial(233, 5, 65));
    CHECK(wy_on_dial(460, 233, 65));
    CHECK(!wy_on_dial(233, 233, 65));
    CHECK(!wy_on_dial(233, 100, 65));
    CHECK(wy_angle(233, 0) < 0.5f);
    const float right = wy_angle(466, 233), bottom = wy_angle(233, 466), left = wy_angle(0, 233);
    CHECK(right > 89.5f && right < 90.5f);
    CHECK(bottom > 179.5f && bottom < 180.5f);
    CHECK(left > 269.5f && left < 270.5f);
    CHECK(wy_dial_step(0, 26) == 1);
    CHECK(wy_dial_step(359.9f, 26) == 26);
    CHECK(wy_dial_step(180, 8) == 5);
    CHECK(wy_dial_step(10, 0) == 1);
    CHECK(!wy_moved(100, 100, 108, 104));
    CHECK(wy_moved(100, 100, 111, 100));
}

static void test_record(void) {
    char j[96];
    CHECK(wy_record_json(WY_MASK, 900, 0, true, j, sizeof(j)));
    CHECK(!strcmp(j, "{\"scene\":\"mask\",\"minutes\":15,\"planned\":15,\"completed\":true}"));
    CHECK(wy_record_json(WY_FOOT, 1200, 500, false, j, sizeof(j)));
    CHECK(!strcmp(j, "{\"scene\":\"foot\",\"minutes\":8,\"planned\":20,\"completed\":false}"));
    CHECK(wy_record_json(WY_NAP, 1200, 5000, false, j, sizeof(j)) && strstr(j, "\"minutes\":20,"));
    CHECK(!wy_record_json(WY_TEA, 180, 59, false, j, sizeof(j)) && !j[0]);  // stopped in its first minute
    CHECK(!wy_record_json(WY_NAP, 1200, 900, false, j, 10) && !j[0]);       // too small
    wy_prefs_t p;
    wy_prefs_default(&p);
    wy_t t;
    wy_init(&t, &p, WY_MASK);
    CHECK(wy_kept(&t, 1000) == 0);
    wy_start(&t, WY_MASK, 15, 1000, true);
    CHECK(wy_kept(&t, 1125) == 125);
    wy_pause(&t, 1125);
    CHECK(wy_kept(&t, 9000) == 125);
}

int main(void) {
    test_record();
    test_ranges();
    test_prefs();
    test_run();
    test_moments();
    test_cancel_and_launch();
    test_week();
    test_saved();
    test_words();
    test_battery_night();
    test_dial();
    if (s_fail) {
        printf("test_wy: %d failed\n", s_fail);
        return 1;
    }
    printf("test_wy: ok\n");
    return 0;
}
