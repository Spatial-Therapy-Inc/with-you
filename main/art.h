// The pictures of 此刻, drawn in pure C (no ESP-IDF, no LVGL; test/render_art.c draws them on a computer): the
// flower that opens, the water that grows still, the tea that deepens, the clouds and the dawn of a nap, the pearls of
// TA's lines. Colours come only from the round-screen spec's palette (yk_round.h), mixed with each other.
//
// Three layers, so that what moves is small (round-screen spec 11):
//   background  bg888    once per scene: the ground's gradient, the water's sheen and still rings, the dark band at the
//                        bottom where the words go
//   slow layer  base888  bg888 and what changes in seconds: the flower's bloom, the tea's colour, the dawn, a dimmed
//                        screen, the disc behind the dial's minutes; redrawn inside art_slow_rect()
//   fast layer  frame565 base888 and what moves: ripples and steam, the tea's steam, the clouds; redrawn inside
//                        art_fast_rect(), packed to RGB565 (dithered, so the gradients have no bands) for the screen
// Every buffer is the whole 466 x 466 screen; RGB888 is 3 bytes a pixel, RGB565 native order (LVGL's).
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ART_W 466
#define ART_C 233
#define ART_Y 196  // the picture's centre: a little above the middle, the words below it
#define ART_BYTES888 ((size_t)ART_W * ART_W * 3)
#define ART_BYTES565 ((size_t)ART_W * ART_W * 2)
#define ART_PEARLS 5

typedef enum { ART_MASK = 0, ART_FOOT, ART_TEA, ART_NAP, ART_PEARLS_ROW, ART_PEARLS_ARC, ART_KINDS } art_kind_t;

typedef struct {
    int16_t x0, y0, x1, y1;  // [x0, x1) x [y0, y1); empty when x1 <= x0
} art_rect_t;

/** What the slow layer shows. */
typedef struct {
    float open;     // the flower: 0 a bud .. 1 in full bloom (as it is to look: the caller eases the time)
    float breathe;  // the flower's size, about 1 (± 0.018, seven seconds a breath)
    float rot;      // the flower's slow turn, radians
    float glow;     // the flower's light when the time is up, 0..1
    float steep;    // the tea: 0 pale .. 1 deep
    float reflect;  // the light on the tea, radians round the cup
    float dawn;     // the nap: 0 night .. 1 the warm light that wakes
    float dim;      // the done page: 0..1 towards the paper
    bool dial;      // a dark disc behind the minutes while the edge is turned
    uint8_t pearls; // TA's lines: bit i set = line i recorded
    int8_t active;  // the line being recorded or chosen (ART_PEARLS_ARC), -1: none
} art_slow_t;

#define ART_RIPPLES 8
typedef struct {
    float r, e;  // radius, px; how strong, 0..1
} art_ripple_t;
typedef struct {
    float x, y, s, v;  // where, how big, how fast (px a second)
} art_cloud_t;

/** What the fast layer shows. */
typedef struct {
    float t;       // seconds, for the steam's sway
    float heat;    // the tea's steam, 0..1
    float dawn;    // the nap's clouds brighten with the dawn
    art_ripple_t ripple[ART_RIPPLES];
    int ripples;
    float next_ripple;  // seconds to the next one
    art_cloud_t cloud[4];
} art_fast_t;

/** Scratch the drawing needs (the caller's: PSRAM on the device): ART_BYTES888 and ART_W * ART_W bytes. */
typedef struct {
    uint8_t *rgb;  // a region of the screen being drawn
    uint8_t *cov;  // the strokes' coverage in it
} art_work_t;

art_rect_t art_full(void);
art_rect_t art_union(art_rect_t a, art_rect_t b);
bool art_empty(art_rect_t r);
/** Where the slow layer can change for `kind` (the dial's disc included). */
art_rect_t art_slow_rect(art_kind_t kind);
/** Where the fast layer moves for `kind`; empty when nothing does. */
art_rect_t art_fast_rect(art_kind_t kind);

void art_fast_init(art_fast_t *f);
/** The water: ripples grow; a new one now and then, fewer and fainter as `p` (0..1) goes on; none when not `active`.
 *  `rnd` is 0..1, the caller's randomness (host tests pass a fixed one). */
void art_water_step(art_fast_t *f, float dt, float p, bool active, float rnd);
/** The clouds drift; out at the right, back in at the left. */
void art_clouds_step(art_fast_t *f, float dt);

/** The whole background of `kind` into bg888. */
void art_background(uint8_t *bg888, art_kind_t kind, art_work_t *w);
/** base888 = bg888 and the slow layer, inside `clip`. */
void art_slow(uint8_t *base888, const uint8_t *bg888, art_kind_t kind, const art_slow_t *s, art_rect_t clip,
              art_work_t *w);
/** frame565 = base888 and the fast layer, inside `clip`, packed for the screen. */
void art_fast(uint16_t *frame565, const uint8_t *base888, art_kind_t kind, const art_fast_t *f, art_rect_t clip,
              art_work_t *w);

#ifdef __cplusplus
}
#endif
