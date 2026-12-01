#include "synth.h"

#include <math.h>
#include <string.h>

enum { NOTE_PIANO = 0, NOTE_BELL, NOTE_CHIME, NOTE_CHIRP, NOTE_TICK, NOTE_BOWL, NOTE_CRYSTAL };

// A sine table: a few notes at once on the speaker task must cost next to nothing.
#define SINE_N 1024
static float SINE[SINE_N + 1];
static bool s_sine;
static void sine_init(void) {
    if (s_sine) return;
    for (int i = 0; i <= SINE_N; i++) SINE[i] = sinf(6.2831853f * i / SINE_N);
    s_sine = true;
}
static inline float sine(float ph) {
    const float x = ph * SINE_N;
    const int i = (int)x;
    const float f = x - i;
    const int j = i & (SINE_N - 1);
    return SINE[j] + (SINE[j + 1] - SINE[j]) * f;
}

static uint32_t rnd(synth_t *s) {  // xorshift32
    uint32_t x = s->rng ? s->rng : 0x9E3779B9u;
    x ^= x << 13, x ^= x >> 17, x ^= x << 5;
    return s->rng = x;
}
static float rnd01(synth_t *s) { return (rnd(s) >> 8) / 16777216.f; }

/** A factor a sample that takes an envelope from 1 down to `to` in `sec`. */
static float fall(uint32_t rate, float sec, float to) { return expf(logf(to) / (sec * rate)); }

static void add(synth_t *s, int type, float f, float amp, float at_s) {
    if (s->notes >= SYNTH_NOTES) {  // the oldest makes room (a bed's note long faded)
        memmove(&s->note[0], &s->note[1], sizeof(s->note[0]) * (SYNTH_NOTES - 1));
        s->notes--;
    }
    synth_note_t *n = &s->note[s->notes++];
    memset(n, 0, sizeof(*n));
    n->type = (uint8_t)type, n->f = f, n->amp = amp;
    n->start = s->t + (uint32_t)(at_s * s->rate);
    n->e[0] = n->e[1] = 1;
    switch (type) {
    case NOTE_PIANO:  // a quick fall to a third, then a long tail
        n->len = (uint32_t)(3.3f * s->rate), n->k[0] = fall(s->rate, .45f, .05f), n->k[1] = fall(s->rate, 3.2f, .001f);
        break;
    case NOTE_BELL:
        n->len = (uint32_t)(4.6f * s->rate), n->k[0] = fall(s->rate, 1.6f, .001f), n->k[1] = fall(s->rate, 4.5f, .001f);
        break;
    case NOTE_CHIME:
        n->len = (uint32_t)(3 * s->rate), n->k[0] = fall(s->rate, 1.4f, .001f), n->k[1] = fall(s->rate, 2.8f, .001f);
        break;
    case NOTE_BOWL:  // a singing bowl: long, its overtones gone before it
        n->len = (uint32_t)(7.5f * s->rate), n->k[0] = fall(s->rate, 3.f, .001f), n->k[1] = fall(s->rate, 7.4f, .001f);
        break;
    case NOTE_CRYSTAL:  // a crystal bowl: almost a pure tone, a very long tail
        n->len = (uint32_t)(6.5f * s->rate), n->k[0] = fall(s->rate, 2.f, .001f), n->k[1] = fall(s->rate, 6.4f, .001f);
        break;
    case NOTE_CHIRP: n->len = (uint32_t)(.11f * s->rate); break;
    default: n->len = (uint32_t)(.03f * s->rate), n->k[0] = fall(s->rate, .025f, .001f); break;
    }
    const uint32_t end = n->start + n->len;
    if (!s->bed && end > s->end) s->end = end;
}

static void start(synth_t *s, float gain, uint32_t rate, uint32_t seed, bool bed) {
    sine_init();
    memset(s, 0, sizeof(*s));
    s->rate = rate ? rate : 16000, s->rng = seed | 1, s->bed = bed;
    s->gain = gain;
    s->g = bed ? 0 : gain;  // a bed fades in; a one-shot is heard at once
}

static const float PENTA[] = {523.25f, 587.33f, 659.25f, 783.99f, 880, 1046.5f, 1174.66f, 1318.51f};
#define PENTA_N (sizeof(PENTA) / sizeof(PENTA[0]))

void synth_fx(synth_t *s, fx_kind_t kind, float gain, uint32_t rate, uint32_t seed, int ring) {
    start(s, gain, rate, seed, false);
    switch (kind) {
    case FX_START: add(s, NOTE_BOWL, 523.25f, .42f, .02f); break;  // one strike of a singing bowl
    case FX_LAST: add(s, NOTE_CRYSTAL, 783.99f, .26f, 0); break;     // a crystal bowl, rising softly
    case FX_TICK: add(s, NOTE_TICK, 2400, .3f, 0); break;
    case FX_RING_MASK: {  // three crystal bowls, one after another: C, E, G
        const float f[3] = {523.25f, 659.25f, 783.99f};
        for (int i = 0; i < 3; i++) add(s, NOTE_CRYSTAL, f[i], .3f, i * .7f);
        add(s, NOTE_BOWL, 1046.5f, .16f, 2.1f);
        break;
    }
    case FX_RING_FOOT: {
        float f[6] = {1760, 1975.53f, 2349.32f, 2637.02f, 3135.96f, 3520};
        for (int i = 5; i > 0; i--) {  // five of the six, in a random order
            const int j = (int)(rnd01(s) * (i + 1));
            const float x = f[i];
            f[i] = f[j], f[j] = x;
        }
        float at = .05f;
        for (int i = 0; i < 5; i++, at += .1f + rnd01(s) * .25f) add(s, NOTE_CHIME, f[i], .2f, at);
        break;
    }
    case FX_RING_TEA:
        add(s, NOTE_BELL, 880, .38f, .05f);
        add(s, NOTE_BELL, 1318.51f, .2f, .75f);
        break;
    case FX_RING_NAP: {
        const float k = .45f + .15f * (ring > 1 ? ring - 1 : 0);  // 渐强: each ring a little louder
        add(s, NOTE_BOWL, 659.25f, .34f * k, .05f);
        add(s, NOTE_CRYSTAL, 987.77f, .16f * k, .6f);
        for (int i = 0; i < 3; i++) add(s, NOTE_CHIRP, 3000 + rnd01(s) * 900, .18f * k, 1.6f + i * .14f);
        break;
    }
    default: break;
    }
}

void synth_piano_bed(synth_t *s, float gain, uint32_t rate, uint32_t seed) {
    start(s, gain, rate, seed, true);
    s->next_note = (uint32_t)(1.2f * s->rate);
}

static float partials(synth_note_t *n, float rate_inv, uint32_t age) {
    float v = 0;
    switch (n->type) {
    case NOTE_PIANO: {
        static const float M[4] = {1, 2, 3, 1.003f}, A[4] = {1, .28f, .07f, .3f};
        for (int p = 0; p < 4; p++) {
            v += A[p] * sine(n->ph[p]);
            n->ph[p] += n->f * M[p] * rate_inv;
            if (n->ph[p] >= 1) n->ph[p] -= 1;
        }
        const float attack = age < 160 ? age / 160.f : 1;  // 10 ms: no click
        v *= attack * (.65f * n->e[0] + .35f * n->e[1]);
        break;
    }
    case NOTE_BELL: {
        static const float M[4] = {1, 2.76f, 5.4f, 8.93f}, A[4] = {1, .45f, .22f, .1f};
        for (int p = 0; p < 4; p++) {
            v += A[p] * sine(n->ph[p]) * (p ? n->e[0] : n->e[1]);
            n->ph[p] += n->f * M[p] * rate_inv;
            if (n->ph[p] >= 1) n->ph[p] -= 1;
        }
        v *= age < 96 ? age / 96.f : 1;
        break;
    }
    case NOTE_CHIME: {
        v = sine(n->ph[0]) * n->e[1] + .15f * sine(n->ph[1]) * n->e[0];
        n->ph[0] += n->f * rate_inv, n->ph[1] += n->f * 2.4f * rate_inv;
        if (n->ph[0] >= 1) n->ph[0] -= 1;
        if (n->ph[1] >= 1) n->ph[1] -= 1;
        v *= age < 64 ? age / 64.f : 1;
        break;
    }
    case NOTE_BOWL: {
        // Each partial twice, a breath apart in pitch: the slow 「嗡」 a struck bowl has. Ratios of a real bowl.
        static const float M[4] = {1, 2.71f, 5.15f}, A[3] = {1, .5f, .22f}, BEAT[3] = {1.1f, 2.3f, 3.1f};
        for (int p = 0; p < 3; p++) {
            const float beat = .5f + .5f * sine(fmodf(age * rate_inv * BEAT[p], 1.f));
            v += A[p] * sine(n->ph[p]) * (p ? n->e[0] : n->e[1]) * (.55f + .45f * beat);
            n->ph[p] += n->f * M[p] * rate_inv;
            if (n->ph[p] >= 1) n->ph[p] -= 1;
        }
        v *= age < 48 ? age / 48.f : 1;  // the mallet: soft
        break;
    }
    case NOTE_CRYSTAL: {
        const float beat = .5f + .5f * sine(fmodf(age * rate_inv * .6f, 1.f));
        v = sine(n->ph[0]) * n->e[1] * (.75f + .25f * beat) + .12f * sine(n->ph[1]) * n->e[0];
        n->ph[0] += n->f * rate_inv, n->ph[1] += n->f * 2.f * rate_inv;
        if (n->ph[0] >= 1) n->ph[0] -= 1;
        if (n->ph[1] >= 1) n->ph[1] -= 1;
        // A crystal bowl swells as it is rubbed, then rings.
        v *= age < 2400 ? age / 2400.f : 1;
        break;
    }
    case NOTE_CHIRP: {  // up and back: a small bird
        const float t = age * rate_inv;
        const float f = t < .04f ? n->f * (1 + .45f * t / .04f) : n->f * (1.45f - .35f * (t - .04f) / .05f);
        v = sine(n->ph[0]);
        n->ph[0] += f * rate_inv;
        if (n->ph[0] >= 1) n->ph[0] -= 1;
        v *= (t < .006f ? t / .006f : 1) * (t > .09f ? 0 : 1 - t / .095f);
        break;
    }
    default:
        v = sine(n->ph[0]) * n->e[0];
        n->ph[0] += n->f * rate_inv;
        if (n->ph[0] >= 1) n->ph[0] -= 1;
        break;
    }
    n->e[0] *= n->k[0];
    n->e[1] *= n->k[1];
    return v * n->amp;
}

bool synth_render(synth_t *s, float *out, size_t len) {
    const float rinv = 1.f / s->rate;
    const float slew = 1 - expf(-1.f / (.6f * s->rate));  // the gain follows in about half a second
    for (size_t i = 0; i < len; i++, s->t++) {
        float v = 0;
        if (s->bed) {
            if (s->t >= s->next_note && s->gain > 0) {  // the next note falls
                add(s, NOTE_PIANO, PENTA[rnd(s) % PENTA_N], .2f + rnd01(s) * .08f, 0);
                if (rnd01(s) < .3f) add(s, NOTE_PIANO, PENTA[rnd(s) % PENTA_N], .13f, .2f);
                s->next_note = s->t + (uint32_t)((2.2f + rnd01(s) * 2.8f) * s->rate);
            }
            v += .03f * sine(s->pad_ph[0]) + .021f * sine(s->pad_ph[1]);  // E and B, held very softly
            s->pad_ph[0] += 329.63f * rinv, s->pad_ph[1] += 493.88f * rinv;
            if (s->pad_ph[0] >= 1) s->pad_ph[0] -= 1;
            if (s->pad_ph[1] >= 1) s->pad_ph[1] -= 1;
        }
        for (int k = 0; k < s->notes; k++) {
            synth_note_t *n = &s->note[k];
            if (s->t < n->start) continue;
            v += partials(n, rinv, s->t - n->start);
        }
        s->g += (s->gain - s->g) * slew;
        out[i] = v * s->g;
    }
    // Notes that played out make room.
    int n = 0;
    for (int k = 0; k < s->notes; k++)
        if (s->t < s->note[k].start + s->note[k].len) s->note[n++] = s->note[k];
    s->notes = n;
    if (s->bed) return !(s->gain <= 0 && s->g < 1e-4f);
    return s->t < s->end;
}
