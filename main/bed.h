// The recorded beds under a scene (Ogg Opus built into the firmware, from Tikpal's ambient library): water for the foot
// soak, rain for the tea, wind for the nap and birds as it wakes. A task decodes them into a ring of PCM; an effect
// voice of yaykit_speak plays the ring, so a line TA recorded (an utterance) still plays over it, the bed 6 dB down.
// One bed at a time, looping; changing it fades the one playing out first.
#pragma once

#include <stdbool.h>

typedef enum { BED_NONE = -1, BED_WATER = 0, BED_RAIN, BED_WIND, BED_BIRDS, BED_KINDS } bed_t;

/** After the speaker started. False when the decoder or its memory could not be had: the app goes on without beds. */
bool bed_init(void);
/** Plays `which` (looping) at `gain` (0..1), fading in; the bed playing fades out first. BED_NONE: fades out. */
void bed_play(bed_t which, float gain);
/** The loudness of the bed playing, followed smoothly (face down: 0, at night: half). */
void bed_gain(float gain);
/** The bed playing now (BED_NONE when none or fading out to none). */
bed_t bed_now(void);
