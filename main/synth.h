// The sounds of 此刻 that are played rather than recorded, in pure C (test/render_sound.c writes them as WAV on a
// computer): the flower's piano (pentatonic notes falling now and then over a soft held chord), and the short ones,
// healing ones: a singing bowl struck at the start, a crystal bowl for the last minute, the dial's tick, and each scene's
// ring (three crystal bowls, wind chimes, a ceramic bowl, a singing bowl with birds). Everything is above 200 Hz: the
// small speaker plays nothing lower (round-screen spec 10).
//
// One synth_t is one yaykit_speak effect voice: its render callback calls synth_render() on the speaker task. A
// one-shot ends by itself; the piano bed plays until its gain is set to 0, then fades out and ends.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    FX_START = 0,   // a singing bowl, struck once: it started
    FX_LAST,        // a crystal bowl swelling: a minute left
    FX_TICK,        // the dial's 「嗒」, a scene changing
    FX_RING_MASK,   // three crystal bowls, then a small singing bowl
    FX_RING_FOOT,   // wind chimes
    FX_RING_TEA,    // a ceramic bowl, twice
    FX_RING_NAP,    // a singing bowl, a crystal bowl and birds, louder each time it rings
    FX_KINDS,
} fx_kind_t;

#define SYNTH_NOTES 12
#define SYNTH_PARTIALS 4

typedef struct {
    uint8_t type;
    float f, amp;
    uint32_t start, len;           // samples from the voice's start
    float ph[SYNTH_PARTIALS];      // phases, 0..1
    float e[2], k[2];              // two decaying envelopes (fast, slow) and their factors a sample
} synth_note_t;

typedef struct {
    synth_note_t note[SYNTH_NOTES];
    int notes;
    uint32_t rate, t, end;  // samples a second, rendered so far; a one-shot ends after `end`
    volatile float gain;    // set from any task; the sound follows it smoothly (the bed fades in and out with it)
    float g;
    uint32_t rng;
    bool bed;               // the flower's piano bed rather than a one-shot
    uint32_t next_note;
    float pad_ph[2];
} synth_t;

/** A one-shot. `ring` counts the rings so far (1 for the first): the nap's grows louder with it. */
void synth_fx(synth_t *s, fx_kind_t kind, float gain, uint32_t rate, uint32_t seed, int ring);
/** The flower's piano bed, fading in to `gain`. */
void synth_piano_bed(synth_t *s, float gain, uint32_t rate, uint32_t seed);
/** `n` samples into `out` (overwritten; -1..1). False when it is over: a one-shot played out, a bed faded to nothing
 *  after its gain was set to 0. */
bool synth_render(synth_t *s, float *out, size_t n);

#ifdef __cplusplus
}
#endif
