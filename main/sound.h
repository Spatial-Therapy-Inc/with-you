// What is heard in 此刻 (round-screen spec 10): each scene's bed (the flower's piano, played; water, rain, wind and
// birds, recorded), the short sounds (a start, the last minute, the dial's tick, each scene's ring) and, over them, the
// lines TA recorded (rec.h). All of it at the device's volume; face down silences the bed and halves the rest, so does
// the night (22:00 to 7:00) the whole of it.
#pragma once

#include <stdbool.h>

#include "synth.h"
#include "wy.h"

/** Starts the speaker (16 kHz: the microphones share it) and the beds. False when there is no sound: the app goes on
 *  silently. */
bool sound_init(void);

/** The scene's bed: on when it runs, off otherwise (fades). `dawn` (0..1) turns the nap's wind into birds. */
void sound_bed(wy_scene_t scene, bool on, float dawn);
/** Face down (the bed is silent, the rest half as loud), night (all half as loud). */
void sound_quiet(bool face_down, bool night);

/** A short sound; `ring` counts the rings (the nap's grows louder). */
void sound_fx(fx_kind_t kind, int ring);
/** Every short sound stops (it rang and someone heard). */
void sound_fx_stop(void);

/** A press may be followed by a sound: opens the amplifier now, so its 300 ms warm-up is not heard. */
void sound_prepare(void);
/** While the dial turns: the amplifier stays on, so ticks are not lost to its warm-up. */
void sound_hold(bool on);
