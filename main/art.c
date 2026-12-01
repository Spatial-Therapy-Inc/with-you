#include "art.h"

#include <math.h>
#include <string.h>

#define TAU 6.2831853f

// ---------------------------------------------------------------- colours (yk_round.h's palette)

typedef struct {
    float r, g, b;
} rgb_t;

static const rgb_t PAPER = {23, 28, 25}, BLACK = {0, 0, 0}, CREAM = {243, 230, 200}, ROSE = {185, 138, 166},
                   TERRA = {183, 101, 74}, OLIVE = {128, 139, 79}, TAN = {205, 177, 142}, AMBER = {227, 168, 87},
                   SAGE = {159, 179, 140}, WHITE = {255, 255, 255};

static rgb_t mixc(rgb_t a, rgb_t b, float t) {
    return (rgb_t){a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}
static inline float clampf(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
static inline float smooth01(float x) {
    x = clampf(x, 0, 1);
    return x * x * (3 - 2 * x);
}

// ---------------------------------------------------------------- rectangles

art_rect_t art_full(void) { return (art_rect_t){0, 0, ART_W, ART_W}; }
bool art_empty(art_rect_t r) { return r.x1 <= r.x0 || r.y1 <= r.y0; }
static art_rect_t rect(int x0, int y0, int x1, int y1) { return (art_rect_t){x0, y0, x1, y1}; }
art_rect_t art_union(art_rect_t a, art_rect_t b) {
    if (art_empty(a)) return b;
    if (art_empty(b)) return a;
    return rect(a.x0 < b.x0 ? a.x0 : b.x0, a.y0 < b.y0 ? a.y0 : b.y0, a.x1 > b.x1 ? a.x1 : b.x1,
                a.y1 > b.y1 ? a.y1 : b.y1);
}
static art_rect_t inter(art_rect_t a, art_rect_t b) {
    art_rect_t r = rect(a.x0 > b.x0 ? a.x0 : b.x0, a.y0 > b.y0 ? a.y0 : b.y0, a.x1 < b.x1 ? a.x1 : b.x1,
                        a.y1 < b.y1 ? a.y1 : b.y1);
    return r;
}

#define DIAL_R 120
#define CUP_Y (ART_Y + 4)

art_rect_t art_slow_rect(art_kind_t kind) {
    const art_rect_t dial = rect(ART_C - DIAL_R - 2, ART_Y - DIAL_R - 2, ART_C + DIAL_R + 2, ART_Y + DIAL_R + 2);
    switch (kind) {
    case ART_MASK: return art_union(rect(40, 4, 426, 390), dial);  // the flower and its glow
    case ART_FOOT: return dial;
    case ART_TEA: return art_union(rect(ART_C - 110, CUP_Y - 110, ART_C + 110, CUP_Y + 110), dial);
    default: return art_full();
    }
}

art_rect_t art_fast_rect(art_kind_t kind) {
    switch (kind) {
    case ART_FOOT: return rect(14, 104, 452, 330);   // the ripples and the steam on both sides
    case ART_TEA: return rect(186, 24, 280, CUP_Y - 104);  // the steam over the cup
    case ART_NAP: return rect(0, 70, ART_W, 352);    // the clouds
    default: return rect(0, 0, 0, 0);
    }
}

// ---------------------------------------------------------------- a canvas: part of the screen in RGB888

typedef struct {
    uint8_t *p;      // the pixel at (ox, oy)
    int ox, oy, w;   // where the buffer starts on the screen, its width in pixels
    art_rect_t clip; // drawing stays inside this (and inside the buffer)
} cv_t;

static inline uint8_t *at(const cv_t *c, int x, int y) { return c->p + ((size_t)(y - c->oy) * c->w + (x - c->ox)) * 3; }

static inline void put(uint8_t *d, rgb_t c) {
    d[0] = (uint8_t)clampf(c.r + .5f, 0, 255);
    d[1] = (uint8_t)clampf(c.g + .5f, 0, 255);
    d[2] = (uint8_t)clampf(c.b + .5f, 0, 255);
}
static inline void blend(uint8_t *d, rgb_t c, float a) {
    if (a <= 0) return;
    if (a > 1) a = 1;
    put(d, (rgb_t){d[0] + (c.r - d[0]) * a, d[1] + (c.g - d[1]) * a, d[2] + (c.b - d[2]) * a});
}
/** Screen: lighter where it lies, as light through petals. */
static inline void screen(uint8_t *d, rgb_t c, float a) {
    if (a <= 0) return;
    if (a > 1) a = 1;
    put(d, (rgb_t){d[0] + a * (c.r - d[0] * c.r / 255.f), d[1] + a * (c.g - d[1] * c.g / 255.f),
                   d[2] + a * (c.b - d[2] * c.b / 255.f)});
}

/** The pixels of a shape's box [x0, x1] x [y0, y1] inside the clip. False when none. */
static bool span(const cv_t *c, float x0, float y0, float x1, float y1, int *ix0, int *iy0, int *ix1, int *iy1) {
    *ix0 = (int)floorf(x0) < c->clip.x0 ? c->clip.x0 : (int)floorf(x0);
    *iy0 = (int)floorf(y0) < c->clip.y0 ? c->clip.y0 : (int)floorf(y0);
    *ix1 = (int)ceilf(x1) + 1 > c->clip.x1 ? c->clip.x1 : (int)ceilf(x1) + 1;
    *iy1 = (int)ceilf(y1) + 1 > c->clip.y1 ? c->clip.y1 : (int)ceilf(y1) + 1;
    return *ix1 > *ix0 && *iy1 > *iy0;
}

typedef struct {
    float at;
    rgb_t c;
    float a;
} stop_t;

static void ramp(const stop_t *s, int n, float t, rgb_t *c, float *a) {
    if (t <= s[0].at) { *c = s[0].c; *a = s[0].a; return; }
    for (int i = 1; i < n; i++) {
        if (t <= s[i].at) {
            const float k = (t - s[i - 1].at) / (s[i].at - s[i - 1].at);
            *c = mixc(s[i - 1].c, s[i].c, k);
            *a = s[i - 1].a + (s[i].a - s[i - 1].a) * k;
            return;
        }
    }
    *c = s[n - 1].c;
    *a = s[n - 1].a;
}

/** A radial gradient round (cx, cy) out to R (squashed by sy vertically: a flat sheen). `set`: the colour replaces
 *  what is there (a ground); else it is blended with the stop's alpha, only within R. */
static void radial(cv_t *c, float cx, float cy, float R, float sy, const stop_t *s, int n, bool set) {
    int x0, y0, x1, y1;
    if (set) {
        x0 = c->clip.x0, y0 = c->clip.y0, x1 = c->clip.x1, y1 = c->clip.y1;
    } else if (!span(c, cx - R, cy - R * sy, cx + R, cy + R * sy, &x0, &y0, &x1, &y1)) {
        return;
    }
    for (int y = y0; y < y1; y++) {
        const float dy = (y + .5f - cy) / sy;
        uint8_t *d = at(c, x0, y);
        for (int x = x0; x < x1; x++, d += 3) {
            const float dx = x + .5f - cx, t = sqrtf(dx * dx + dy * dy) / R;
            if (!set && t >= 1) continue;
            rgb_t col;
            float a;
            ramp(s, n, t, &col, &a);
            if (set) put(d, col);
            else blend(d, col, a);
        }
    }
}

/** A linear gradient from (ax, ay) to (bx, by), replacing what is there. */
static void linear(cv_t *c, float ax, float ay, float bx, float by, const stop_t *s, int n) {
    const float vx = bx - ax, vy = by - ay, l2 = vx * vx + vy * vy;
    for (int y = c->clip.y0; y < c->clip.y1; y++) {
        uint8_t *d = at(c, c->clip.x0, y);
        for (int x = c->clip.x0; x < c->clip.x1; x++, d += 3) {
            rgb_t col;
            float a;
            ramp(s, n, ((x + .5f - ax) * vx + (y + .5f - ay) * vy) / l2, &col, &a);
            put(d, col);
        }
    }
}

/** The dark band at the bottom, where the words go: from nothing at y0 to `a` of the paper at the bottom. */
static void band(cv_t *c, int y0, float a) {
    for (int y = y0 > c->clip.y0 ? y0 : c->clip.y0; y < c->clip.y1; y++) {
        const float k = a * (y + .5f - y0) / (ART_W - y0);
        uint8_t *d = at(c, c->clip.x0, y);
        for (int x = c->clip.x0; x < c->clip.x1; x++, d += 3) blend(d, PAPER, k);
    }
}

static void dim(cv_t *c, rgb_t to, float k) {
    if (k <= 0) return;
    for (int y = c->clip.y0; y < c->clip.y1; y++) {
        uint8_t *d = at(c, c->clip.x0, y);
        for (int x = c->clip.x0; x < c->clip.x1; x++, d += 3) blend(d, to, k);
    }
}

/** A filled, anti-aliased disc. */
static void disc(cv_t *c, float cx, float cy, float r, rgb_t col, float a) {
    int x0, y0, x1, y1;
    if (!span(c, cx - r - 1, cy - r - 1, cx + r + 1, cy + r + 1, &x0, &y0, &x1, &y1)) return;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) {
            const float dx = x + .5f - cx, dy = y + .5f - cy, cov = clampf(r - sqrtf(dx * dx + dy * dy) + .5f, 0, 1);
            if (cov > 0) blend(at(c, x, y), col, a * cov);
        }
}

// ---------------------------------------------------------------- strokes: coverage, then one colour

typedef struct {
    uint8_t *p;
    art_rect_t r;  // the screen region it covers
    int w;
} cov_t;

static cov_t cov_begin(uint8_t *buf, art_rect_t r) {
    cov_t b = {buf, r, r.x1 - r.x0};
    memset(buf, 0, (size_t)b.w * (r.y1 - r.y0));
    return b;
}
/** A soft dot: thin lines are dots half a pixel apart; overlapping dots keep the larger coverage. */
static void cov_dot(cov_t *b, float x, float y, float rad, float a) {
    const int x0 = (int)floorf(x - rad - 1) < b->r.x0 ? b->r.x0 : (int)floorf(x - rad - 1);
    const int y0 = (int)floorf(y - rad - 1) < b->r.y0 ? b->r.y0 : (int)floorf(y - rad - 1);
    const int x1 = (int)ceilf(x + rad + 1) > b->r.x1 ? b->r.x1 : (int)ceilf(x + rad + 1);
    const int y1 = (int)ceilf(y + rad + 1) > b->r.y1 ? b->r.y1 : (int)ceilf(y + rad + 1);
    for (int py = y0; py < y1; py++) {
        uint8_t *row = b->p + (size_t)(py - b->r.y0) * b->w;
        for (int px = x0; px < x1; px++) {
            const float dx = px + .5f - x, dy = py + .5f - y;
            const float w = clampf(rad + .5f - sqrtf(dx * dx + dy * dy), 0, 1);
            const int v = (int)(a * w * 255 + .5f);
            if (v > row[px - b->r.x0]) row[px - b->r.x0] = (uint8_t)(v > 255 ? 255 : v);
        }
    }
}
static void cov_line(cov_t *b, float x0, float y0, float x1, float y1, float rad, float a) {
    const float len = sqrtf((x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0));
    const int n = (int)(len / .5f) + 1;
    for (int i = 0; i <= n; i++) {
        const float t = (float)i / n;
        cov_dot(b, x0 + (x1 - x0) * t, y0 + (y1 - y0) * t, rad, a);
    }
}
static void cov_ellipse(cov_t *b, float cx, float cy, float rx, float ry, float rad, float a) {
    if (a <= 0 || rx < 1) return;
    const float per = 3.14159265f * (3 * (rx + ry) - sqrtf((3 * rx + ry) * (rx + 3 * ry)));
    const int n = (int)(per / .6f) + 8;
    for (int i = 0; i < n; i++) {
        const float t = TAU * i / n;
        const float x = cx + rx * cosf(t), y = cy + ry * sinf(t);
        if (x + rad + 1 < b->r.x0 || x - rad - 1 > b->r.x1 || y + rad + 1 < b->r.y0 || y - rad - 1 > b->r.y1) continue;
        cov_dot(b, x, y, rad, a);
    }
}
static void cov_apply(cv_t *c, const cov_t *b, rgb_t col) {
    const art_rect_t r = inter(b->r, c->clip);
    for (int y = r.y0; y < r.y1; y++) {
        const uint8_t *row = b->p + (size_t)(y - b->r.y0) * b->w;
        uint8_t *d = at(c, r.x0, y);
        for (int x = r.x0; x < r.x1; x++, d += 3) {
            const uint8_t v = row[x - b->r.x0];
            if (v) blend(d, col, v / 255.f);
        }
    }
}

// ---------------------------------------------------------------- the flower (花开时光)

/** One petal: an ellipse from the centre outwards at `ang` (clockwise from up), lit from inside, screened over what is
 *  below so that where petals lie on each other it is lighter, with a faint edge. */
static void petal(cv_t *c, float cx, float cy, float ang, float len, float wid, float alpha) {
    const float ca = cosf(ang), sa = sinf(ang), hw = wid / 2, hl = len / 2, minr = hw < hl ? hw : hl;
    // The box: the petal's four corners on the screen.
    float bx0 = 1e9f, by0 = 1e9f, bx1 = -1e9f, by1 = -1e9f;
    const float corners[4][2] = {{-hw, 0}, {hw, 0}, {-hw, -len}, {hw, -len}};
    for (int i = 0; i < 4; i++) {
        const float x = cx + corners[i][0] * ca - corners[i][1] * sa, y = cy + corners[i][0] * sa + corners[i][1] * ca;
        bx0 = fminf(bx0, x), by0 = fminf(by0, y), bx1 = fmaxf(bx1, x), by1 = fmaxf(by1, y);
    }
    int x0, y0, x1, y1;
    if (!span(c, bx0 - 1, by0 - 1, bx1 + 1, by1 + 1, &x0, &y0, &x1, &y1)) return;
    const stop_t lit[] = {{0, CREAM, alpha * 1.15f}, {.6f, mixc(ROSE, CREAM, .5f), alpha * .7f}, {1, ROSE, 0}};
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) {
            const float dx = x + .5f - cx, dy = y + .5f - cy;
            const float lx = dx * ca + dy * sa, ly = -dx * sa + dy * ca;  // the petal's own frame, up is outwards
            const float ex = lx / hw, ey = (ly + hl) / hl, q = ex * ex + ey * ey;
            if (q > 1.2f) continue;
            const float e = (1 - sqrtf(q)) * minr;  // px inside the edge
            const float cov = clampf(e + .5f, 0, 1);
            uint8_t *d = at(c, x, y);
            if (cov > 0) {
                const float gy = ly + len * .3f;
                rgb_t col;
                float a;
                ramp(lit, 3, sqrtf(lx * lx + gy * gy) / (len * .6f), &col, &a);
                screen(d, col, a * cov);
            }
            const float edge = 1 - fabsf(e);
            if (edge > 0) screen(d, CREAM, .2f * edge);
        }
}

static void flower(cv_t *c, const art_slow_t *s) {
    const float open = clampf(s->open, 0, 1), br = s->breathe > 0 ? s->breathe : 1;  // the curve is the caller's
    for (int i = 0; i < 6; i++)
        petal(c, ART_C, ART_Y, s->rot + i * TAU / 6, (54 + 98 * open) * br, (32 + 52 * open) * br, .5f);
    for (int i = 0; i < 5; i++)
        petal(c, ART_C, ART_Y, -s->rot * 1.3f + TAU / 10 + i * TAU / 5, (36 + 64 * open) * br, (24 + 36 * open) * br,
              .46f * (.35f + .65f * open));
    const float r = 26 + 22 * open;
    const stop_t heart[] = {{0, CREAM, .75f}, {1, CREAM, 0}};
    radial(c, ART_C, ART_Y, r, 1, heart, 2, false);
    if (open > .45f) {
        const float k = (open - .45f) / .55f;
        for (int i = 0; i < 12; i++) {
            const float a = i * TAU / 12 + s->rot * 2, rr = 9 + 9 * open;
            disc(c, ART_C + cosf(a) * rr, ART_Y + sinf(a) * rr, 1.8f, AMBER, .85f * k);
        }
    }
    if (s->glow > 0) {
        const stop_t glow[] = {{0, CREAM, .3f * s->glow}, {1, CREAM, 0}};
        radial(c, ART_C, ART_Y, 190, 1, glow, 2, false);
    }
}

// ---------------------------------------------------------------- the tea (一盏茶)

static void tea(cv_t *c, const art_slow_t *s, art_work_t *w) {
    const float k = smooth01(s->steep);
    const rgb_t light = mixc(mixc(TAN, CREAM, .3f), mixc(AMBER, TERRA, .5f), k);
    const rgb_t dark = mixc(mixc(TAN, PAPER, .45f), mixc(TERRA, PAPER, .5f), k);
    const float cx = ART_C, cy = CUP_Y, r = 98, gx = cx - 18, gy = cy - 22;
    int x0, y0, x1, y1;
    if (span(c, cx - r - 1, cy - r - 1, cx + r + 1, cy + r + 1, &x0, &y0, &x1, &y1))
        for (int y = y0; y < y1; y++)
            for (int x = x0; x < x1; x++) {
                const float dx = x + .5f - cx, dy = y + .5f - cy;
                const float cov = clampf(r - sqrtf(dx * dx + dy * dy) + .5f, 0, 1);
                if (cov <= 0) continue;
                const float ex = x + .5f - gx, ey = y + .5f - gy;
                blend(at(c, x, y), mixc(light, dark, clampf((sqrtf(ex * ex + ey * ey) - 8) / 122, 0, 1)), .97f * cov);
            }
    // The light on the tea: a soft streak going slowly round.
    const float a = s->reflect, rx = 24, ry = 8, hx = cx + cosf(a) * 46, hy = cy + sinf(a) * 46, ca = cosf(a),
                sa = sinf(a);
    if (span(c, hx - rx - 1, hy - rx - 1, hx + rx + 1, hy + rx + 1, &x0, &y0, &x1, &y1))
        for (int y = y0; y < y1; y++)
            for (int x = x0; x < x1; x++) {
                const float dx = x + .5f - hx, dy = y + .5f - hy, lx = dx * ca + dy * sa, ly = -dx * sa + dy * ca;
                const float q = sqrtf((lx / rx) * (lx / rx) + (ly / ry) * (ly / ry));
                const float cov = clampf((1 - q) * ry + .5f, 0, 1);
                if (cov > 0) blend(at(c, x, y), CREAM, .12f * cov);
            }
    // The cup's rim.
    cov_t b = cov_begin(w->cov, inter(rect((int)(cx - 110), (int)(cy - 110), (int)(cx + 110), (int)(cy + 110)), c->clip));
    if (!art_empty(b.r)) {
        cov_ellipse(&b, cx, cy, 105, 105, 1, .6f);
        cov_apply(c, &b, CREAM);
    }
}

// ---------------------------------------------------------------- the nap (云眠)

static void moon(cv_t *c, float alpha) {
    if (alpha <= 0) return;
    const float cx = 330, cy = 100, r = 16, ox = 338, oy = 94, r2 = 15;
    int x0, y0, x1, y1;
    if (!span(c, cx - r - 1, cy - r - 1, cx + r + 1, cy + r + 1, &x0, &y0, &x1, &y1)) return;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) {
            const float dx = x + .5f - cx, dy = y + .5f - cy, ex = x + .5f - ox, ey = y + .5f - oy;
            const float in = clampf(r - sqrtf(dx * dx + dy * dy) + .5f, 0, 1);
            const float out = clampf(r2 - sqrtf(ex * ex + ey * ey) + .5f, 0, 1);
            if (in * (1 - out) > 0) blend(at(c, x, y), CREAM, alpha * in * (1 - out));
        }
}

static void dawn(cv_t *c, float d) {
    if (d <= 0) return;
    const stop_t glow[] = {{0, mixc(AMBER, CREAM, .35f), .78f * d}, {.55f, TERRA, .3f * d}, {1, TERRA, 0}};
    radial(c, ART_C, 560, 540, 1, glow, 3, false);
}

static const float CLOUD_PARTS[5][3] = {{0, 0, 34}, {30, -12, 28}, {58, 2, 30}, {24, 12, 26}, {-26, 8, 22}};

static void clouds(cv_t *c, const art_fast_t *f) {
    const float a = .07f + .12f * clampf(f->dawn, 0, 1);
    for (int i = 0; i < 4; i++) {
        const art_cloud_t *k = &f->cloud[i];
        for (int j = 0; j < 5; j++) {
            const stop_t puff[] = {{0, CREAM, a}, {1, CREAM, 0}};
            radial(c, k->x + CLOUD_PARTS[j][0] * k->s, k->y + CLOUD_PARTS[j][1] * k->s, CLOUD_PARTS[j][2] * k->s, 1, puff,
                   2, false);
        }
    }
}

// ---------------------------------------------------------------- TA's pearls

static void pearl(cv_t *c, art_work_t *w, float x, float y, bool done, bool active) {
    const stop_t halo[] = {{0, CREAM, done ? .22f : .06f}, {1, CREAM, 0}};
    radial(c, x, y, 34, 1, halo, 2, false);
    if (done) {
        int x0, y0, x1, y1;
        const float r = 13;
        if (span(c, x - r - 1, y - r - 1, x + r + 1, y + r + 1, &x0, &y0, &x1, &y1)) {
            const stop_t pearl_lit[] = {{0, WHITE, 1}, {.5f, CREAM, 1}, {1, mixc(CREAM, ROSE, .45f), 1}};
            for (int py = y0; py < y1; py++)
                for (int px = x0; px < x1; px++) {
                    const float dx = px + .5f - x, dy = py + .5f - y;
                    const float cov = clampf(r - sqrtf(dx * dx + dy * dy) + .5f, 0, 1);
                    if (cov <= 0) continue;
                    const float lx = px + .5f - (x - 4), ly = py + .5f - (y - 4);
                    rgb_t col;
                    float a;
                    ramp(pearl_lit, 3, sqrtf(lx * lx + ly * ly) / 15, &col, &a);
                    blend(at(c, px, py), col, cov);
                }
        }
    }
    cov_t b = cov_begin(w->cov, inter(rect((int)x - 20, (int)y - 20, (int)x + 21, (int)y + 21), c->clip));
    if (art_empty(b.r)) return;
    if (!done) {
        cov_ellipse(&b, x, y, 12, 12, .75f, .35f);
        cov_apply(c, &b, CREAM);
    }
    if (active) {
        b = cov_begin(w->cov, b.r);
        cov_ellipse(&b, x, y, 17, 17, 1, .95f);
        cov_apply(c, &b, SAGE);
    }
}

static void pearls(cv_t *c, art_work_t *w, const art_slow_t *s, bool arc) {
    for (int i = 0; i < ART_PEARLS; i++) {
        float x, y;
        if (arc) {  // the recording page: along the bottom, left to right
            const float a = (140 - i * 25) * TAU / 360;
            x = ART_C + cosf(a) * 168, y = ART_C + sinf(a) * 168;
        } else {  // the card on the home page: a gentle curve where the picture is
            x = ART_C + (i - 2) * 46, y = ART_Y + 10 * (i - 2) * (i - 2);
        }
        pearl(c, w, x, y, s->pearls & (1u << i), arc && s->active == i);
    }
}

// ---------------------------------------------------------------- the layers

void art_background(uint8_t *bg888, art_kind_t kind, art_work_t *w) {
    cv_t c = {bg888, 0, 0, ART_W, art_full()};
    switch (kind) {
    case ART_MASK: {
        const stop_t g[] = {{0, mixc(ROSE, CREAM, .62f), 1}, {.26f, mixc(ROSE, CREAM, .2f), 1},
                            {.6f, mixc(ROSE, PAPER, .32f), 1}, {1, mixc(ROSE, PAPER, .8f), 1}};
        radial(&c, ART_C, ART_Y, 330, 1, g, 4, true);
        band(&c, 290, .6f);
        break;
    }
    case ART_FOOT: {
        const stop_t g[] = {{0, mixc(OLIVE, PAPER, .72f), 1}, {.55f, mixc(SAGE, OLIVE, .5f), 1}, {1, mixc(SAGE, CREAM, .12f), 1}};
        linear(&c, 40, 20, 430, 440, g, 3);
        const stop_t sheen[] = {{0, CREAM, .3f}, {.5f, CREAM, .1f}, {1, CREAM, 0}};
        radial(&c, ART_C, 246, 220, .34f, sheen, 3, false);
        const stop_t vignette[] = {{0, PAPER, 0}, {.62f, PAPER, 0}, {1, PAPER, .6f}};
        radial(&c, ART_C, ART_C, 240, 1, vignette, 3, false);
        band(&c, 290, .55f);
        cov_t b = cov_begin(w->cov, rect(0, 150, ART_W, 330));  // the water's still rings
        for (int i = 1; i <= 6; i++) cov_ellipse(&b, ART_C, 246, i * 34, i * 34 * .3f, .65f, .3f - i * .035f);
        cov_apply(&c, &b, CREAM);
        break;
    }
    case ART_TEA: {
        const stop_t g[] = {{0, mixc(TAN, TERRA, .3f), 1}, {.5f, mixc(TERRA, PAPER, .45f), 1}, {1, mixc(TERRA, PAPER, .84f), 1}};
        radial(&c, ART_C, ART_Y, 300, 1, g, 3, true);
        band(&c, 290, .5f);
        cov_t b = cov_begin(w->cov, rect(ART_C - 140, CUP_Y - 140, ART_C + 140, CUP_Y + 140));  // the saucer
        cov_ellipse(&b, ART_C, CUP_Y, 136, 136, .6f, .2f);
        cov_apply(&c, &b, CREAM);
        break;
    }
    case ART_NAP: {
        const stop_t g[] = {{0, BLACK, 1}, {1, BLACK, 1}};
        radial(&c, ART_C, ART_C, 300, 1, g, 2, true);
        const stop_t warm[] = {{0, mixc(BLACK, TERRA, .07f), 1}, {1, mixc(BLACK, TERRA, .07f), 0}};
        radial(&c, ART_C, ART_Y - 40, 260, 1, warm, 2, false);
        break;
    }
    default: {
        const stop_t g[] = {{0, PAPER, 1}, {1, PAPER, 1}};
        radial(&c, ART_C, ART_C, 300, 1, g, 2, true);
        const stop_t glow[] = {{0, SAGE, .14f}, {1, SAGE, 0}};
        radial(&c, ART_C, ART_C + 30, 230, 1, glow, 2, false);
        break;
    }
    }
}

void art_slow(uint8_t *base888, const uint8_t *bg888, art_kind_t kind, const art_slow_t *s, art_rect_t clip,
              art_work_t *w) {
    clip = inter(clip, art_full());
    if (art_empty(clip)) return;
    for (int y = clip.y0; y < clip.y1; y++) {
        const size_t o = ((size_t)y * ART_W + clip.x0) * 3;
        memcpy(base888 + o, bg888 + o, (size_t)(clip.x1 - clip.x0) * 3);
    }
    cv_t c = {base888, 0, 0, ART_W, clip};
    switch (kind) {
    case ART_MASK: flower(&c, s); break;
    case ART_TEA: tea(&c, s, w); break;
    case ART_NAP:
        dawn(&c, s->dawn);
        moon(&c, .6f * (1 - clampf(s->dawn, 0, 1)));
        break;
    case ART_PEARLS_ROW: pearls(&c, w, s, false); break;
    case ART_PEARLS_ARC: pearls(&c, w, s, true); break;
    default: break;
    }
    if (s->dial) {
        const stop_t disc_dark[] = {{0, PAPER, .6f}, {1, PAPER, 0}};
        radial(&c, ART_C, ART_Y, DIAL_R, 1, disc_dark, 2, false);
    }
    dim(&c, PAPER, s->dim);
}

// ---------------------------------------------------------------- the fast layer

void art_fast_init(art_fast_t *f) {
    memset(f, 0, sizeof(*f));
    const art_cloud_t clouds0[4] = {{60, 132, 1.1f, 4}, {300, 206, 1.4f, 2.6f}, {180, 288, .9f, 3.4f}, {-60, 250, 1.2f, 3}};
    memcpy(f->cloud, clouds0, sizeof(clouds0));
    f->heat = 1;
}

#define RIPPLE_MAX 214
void art_water_step(art_fast_t *f, float dt, float p, bool active, float rnd) {
    int n = 0;
    for (int i = 0; i < f->ripples; i++) {
        f->ripple[i].r += dt * 24;
        if (f->ripple[i].r <= RIPPLE_MAX) f->ripple[n++] = f->ripple[i];
    }
    f->ripples = n;
    if (!active) return;
    f->next_ripple -= dt;
    if (f->next_ripple <= 0 && f->ripples < ART_RIPPLES) {
        f->ripple[f->ripples++] = (art_ripple_t){4, 1 - .75f * clampf(p, 0, 1)};
        f->next_ripple = 2.2f + 4.5f * clampf(p, 0, 1) + rnd * 1.2f;
    }
}

void art_clouds_step(art_fast_t *f, float dt) {
    for (int i = 0; i < 4; i++) {
        f->cloud[i].x += f->cloud[i].v * dt;
        if (f->cloud[i].x > 560) f->cloud[i].x = -140;
    }
}

static void water(cv_t *c, const art_fast_t *f, art_work_t *w) {
    cov_t b = cov_begin(w->cov, c->clip);
    for (int i = 0; i < f->ripples; i++) {
        const art_ripple_t *r = &f->ripple[i];
        cov_ellipse(&b, ART_C, 246, r->r, r->r * .3f, .9f, (1 - r->r / RIPPLE_MAX) * .75f * r->e);
    }
    const float x0s[2] = {ART_C - 112, ART_C + 106};
    for (int k = 0; k < 2; k++) {  // a little warm steam on both sides
        const float ph = f->t * .35f + k * 1.7f, a = .16f + .05f * sinf(ph);
        float px = 0, py = 0;
        for (int s = 0; s <= 16; s++) {
            const float y = 246 - 26 - s * 6.5f, x = x0s[k] + sinf(ph + s * .32f) * 9 * (s / 16.f);
            if (s) cov_line(&b, px, py, x, y, 1.2f, a);
            px = x, py = y;
        }
    }
    cov_apply(c, &b, CREAM);
}

static void steam(cv_t *c, const art_fast_t *f, art_work_t *w) {
    cov_t b = cov_begin(w->cov, c->clip);
    for (int i = 0; i < 2; i++) {
        const float x0 = ART_C - 16 + i * 32, ph = f->t * .5f + i * 2.1f, a = (.32f + .08f * sinf(ph * 1.3f)) * f->heat;
        float px = 0, py = 0;
        for (int s = 0; s <= 11; s++) {
            const float y = CUP_Y - 112 - s * 4.6f, x = x0 + sinf(ph + s * .42f) * (4 + s * .8f) * (i ? 1 : -1);
            if (s) cov_line(&b, px, py, x, y, 1.1f, a);
            px = x, py = y;
        }
    }
    cov_apply(c, &b, CREAM);
}

static const uint8_t BAYER[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};

void art_fast(uint16_t *frame565, const uint8_t *base888, art_kind_t kind, const art_fast_t *f, art_rect_t clip,
              art_work_t *w) {
    clip = inter(clip, art_full());
    if (art_empty(clip)) return;
    const int cw = clip.x1 - clip.x0;
    for (int y = clip.y0; y < clip.y1; y++)
        memcpy(w->rgb + (size_t)(y - clip.y0) * cw * 3, base888 + ((size_t)y * ART_W + clip.x0) * 3, (size_t)cw * 3);
    cv_t c = {w->rgb, clip.x0, clip.y0, cw, clip};
    const art_rect_t moving = inter(art_fast_rect(kind), clip);
    if (!art_empty(moving)) {
        cv_t m = c;
        m.clip = moving;
        if (kind == ART_FOOT) water(&m, f, w);
        else if (kind == ART_TEA) steam(&m, f, w);
        else if (kind == ART_NAP) clouds(&m, f);
    }
    // Into RGB565, ordered dither: 32 levels of red and blue would band across a whole gradient otherwise.
    for (int y = clip.y0; y < clip.y1; y++) {
        const uint8_t *s = w->rgb + (size_t)(y - clip.y0) * cw * 3;
        uint16_t *d = frame565 + (size_t)y * ART_W + clip.x0;
        for (int x = clip.x0; x < clip.x1; x++, s += 3) {
            const int k = BAYER[(y & 3) * 4 + (x & 3)] * 255;
            const int r = (s[0] * 31 * 16 + k) / 4080, g = (s[1] * 63 * 16 + k) / 4080, b = (s[2] * 31 * 16 + k) / 4080;
            *d++ = (uint16_t)((r > 31 ? 31 : r) << 11 | (g > 63 ? 63 : g) << 5 | (b > 31 ? 31 : b));
        }
    }
}
