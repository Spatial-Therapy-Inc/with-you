// Draws every picture of main/art.c on the computer, the way the round screen will show it (RGB565, dithered), as PPM
// files in the folder given: test/render.sh turns them into PNG to compare with the prototype. Also says how long each
// layer took here (not the device's time: measure that with `./kit` on the real thing).
#define _POSIX_C_SOURCE 200112L  // clock_gettime and CLOCK_MONOTONIC on Linux, snprintf still on macOS (GitHub's Check builds this too)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../main/art.h"

static uint8_t *bg, *base, *rgb, *cov;
static uint16_t *frame;
static art_work_t work;
static const char *dir;

static double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1e3 + ts.tv_nsec / 1e6;
}

static void save(const char *name) {
    char path[512];
    snprintf(path, sizeof(path), "%s/%s.ppm", dir, name);
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); exit(1); }
    fprintf(f, "P6\n%d %d\n255\n", ART_W, ART_W);
    for (int y = 0; y < ART_W; y++)
        for (int x = 0; x < ART_W; x++) {
            const int dx = x - ART_C, dy = y - ART_C;
            const uint16_t v = dx * dx + dy * dy <= ART_C * ART_C ? frame[y * ART_W + x] : 0;  // the glass is round
            const uint8_t px[3] = {(uint8_t)((v >> 11) * 255 / 31), (uint8_t)(((v >> 5) & 63) * 255 / 63), (uint8_t)((v & 31) * 255 / 31)};
            fwrite(px, 1, 3, f);
        }
    fclose(f);
}

static void draw(const char *name, art_kind_t kind, const art_slow_t *s, const art_fast_t *f) {
    double t0 = now_ms();
    art_background(bg, kind, &work);
    double t1 = now_ms();
    art_slow(base, bg, kind, s, art_full(), &work);
    double t2 = now_ms();
    art_fast(frame, base, kind, f, art_full(), &work);
    double t3 = now_ms();
    // The periodic updates the screen does: the slow rect, the fast rect.
    art_slow(base, bg, kind, s, art_slow_rect(kind), &work);
    art_fast(frame, base, kind, f, art_slow_rect(kind), &work);
    double t4 = now_ms();
    art_fast(frame, base, kind, f, art_fast_rect(kind), &work);
    double t5 = now_ms();
    printf("%-14s background %5.1f ms  slow(full) %5.1f  fast(full) %5.1f  slow update %5.1f  fast update %5.1f\n", name,
           t1 - t0, t2 - t1, t3 - t2, t4 - t3, t5 - t4);
    save(name);
}

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: render_art <folder>\n"); return 2; }
    dir = argv[1];
    bg = malloc(ART_BYTES888), base = malloc(ART_BYTES888), rgb = malloc(ART_BYTES888), cov = malloc(ART_W * ART_W);
    frame = malloc(ART_BYTES565);
    work = (art_work_t){rgb, cov};
    art_fast_t f;
    art_fast_init(&f);

    art_slow_t s = {.open = .5f, .breathe = 1};
    draw("mask-home", ART_MASK, &s, &f);
    s.dial = true;
    draw("mask-dial", ART_MASK, &s, &f);
    s = (art_slow_t){.open = .8f, .breathe = 1.018f, .rot = .4f};
    draw("mask-run", ART_MASK, &s, &f);
    s = (art_slow_t){.open = 1, .breathe = 1, .rot = .6f, .glow = .8f};
    draw("mask-ring", ART_MASK, &s, &f);
    s.glow = 0, s.dim = .55f;
    draw("mask-done", ART_MASK, &s, &f);

    for (int i = 0; i < 100; i++) art_water_step(&f, .1f, .1f, true, (i % 7) / 7.f);
    f.t = 3;
    s = (art_slow_t){0};
    draw("foot-run", ART_FOOT, &s, &f);
    art_fast_init(&f);
    for (int i = 0; i < 100; i++) art_water_step(&f, .1f, .95f, true, (i % 5) / 5.f);
    draw("foot-late", ART_FOOT, &s, &f);

    art_fast_init(&f);
    f.t = 2;
    s = (art_slow_t){.steep = .1f, .reflect = .8f};
    draw("tea-start", ART_TEA, &s, &f);
    s.steep = .95f, s.reflect = 2.4f;
    draw("tea-late", ART_TEA, &s, &f);

    art_fast_init(&f);
    s = (art_slow_t){.dawn = 0};
    draw("nap-run", ART_NAP, &s, &f);
    art_clouds_step(&f, 30);
    s.dawn = f.dawn = .75f;
    draw("nap-dawn", ART_NAP, &s, &f);

    s = (art_slow_t){.pearls = 0x07, .active = -1};
    draw("pearls-row", ART_PEARLS_ROW, &s, &f);
    s.active = 3;
    draw("pearls-arc", ART_PEARLS_ARC, &s, &f);
    return 0;
}
