// The default guiding lines (tools/make_voice.py from assets/voice/script.json; Qwen TTS): played when TA
// has not recorded that line. Generated: do not edit.
#include "voice.h"

static const yk_clip_t *const CLIPS[VOICE_SCENES][VOICE_MOMENTS][2] = {
    {{NULL, NULL}, {NULL, NULL}, {NULL, NULL}, {NULL, NULL}},
    {{NULL, NULL}, {NULL, NULL}, {NULL, NULL}, {NULL, NULL}},
    {{NULL, NULL}, {NULL, NULL}, {NULL, NULL}, {NULL, NULL}},
    {{NULL, NULL}, {NULL, NULL}, {NULL, NULL}, {NULL, NULL}},
};

const yk_clip_t *voice_clip(int scene, int moment, bool english) {
    if (scene < 0 || scene >= VOICE_SCENES || moment < 0 || moment >= VOICE_MOMENTS) return NULL;
    return CLIPS[scene][moment][english ? 1 : 0];
}
