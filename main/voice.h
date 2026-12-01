// The default guiding lines, built in (main/voice_clips.c, made by tools/make_voice.py): a soft voice at the start,
// halfway, the last minute and the end of each scene, played when TA has not recorded that line.
#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "yaykit_speak.h"

#define VOICE_SCENES 4   // wy_scene_t's order: mask, foot, tea, nap
#define VOICE_MOMENTS 4  // start, middle, last, end

/** The line for `scene` at `moment` in the account's language, or NULL when there is none (the nap's halfway). */
const yk_clip_t *voice_clip(int scene, int moment, bool english);
