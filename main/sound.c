#include "sound.h"

#include "bed.h"
#include "esp_log.h"
#include "esp_random.h"
#include "yaykit_speak.h"

static const char *TAG = "with-you";

#define FX_SLOTS 4
#define BED_GAIN .55f    // the recorded beds sit under everything
#define PIANO_GAIN 1.f

static bool s_ready, s_down, s_night;
static synth_t s_fx[FX_SLOTS];
static yk_sfx_id_t s_fx_id[FX_SLOTS];
static int s_fx_next;
static synth_t s_piano;
static yk_sfx_id_t s_piano_id;
static bool s_piano_on;

static bool render(float *out, size_t n, const yk_sfx_block_t *blk, void *ctx) {
    (void)blk;
    return synth_render((synth_t *)ctx, out, n);
}

bool sound_init(void) {
    const esp_err_t err = yk_speak_init_cfg(&(yk_speak_config_t){0});
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "no sound (%s)", esp_err_to_name(err));
        return false;
    }
    s_ready = true;
    bed_init();
    return true;
}

static float loud(void) { return s_night ? .5f : 1.f; }
static float bed_level(void) { return s_down ? 0 : BED_GAIN * loud(); }

void sound_bed(wy_scene_t scene, bool on, float dawn) {
    if (!s_ready) return;
    // The flower's piano is played; the others are recordings.
    const bool piano = on && scene == WY_MASK;
    if (piano && (!s_piano_on || !yk_sfx_playing(s_piano_id))) {
        if (s_piano_id > 0) yk_sfx_stop(s_piano_id, 0);  // still fading out: its state is about to start over
        synth_piano_bed(&s_piano, (s_down ? 0 : PIANO_GAIN) * loud(), yk_speak_rate(), esp_random());
        s_piano_id = yk_sfx_play_synth(render, &s_piano, &(yk_sfx_opts_t){.gain = 1, .no_duck = false});
    } else if (piano) {
        s_piano.gain = (s_down ? 0 : PIANO_GAIN) * loud();
    } else if (s_piano_on) {
        s_piano.gain = 0;  // fades out and ends by itself
    }
    s_piano_on = piano;
    bed_t want = BED_NONE;
    if (on && scene == WY_FOOT) want = BED_WATER;
    if (on && scene == WY_TEA) want = BED_RAIN;
    if (on && scene == WY_NAP) want = dawn > 0 ? BED_BIRDS : BED_WIND;  // the birds come with the light
    if (want != bed_now()) bed_play(want, bed_level());
    else bed_gain(bed_level());
}

void sound_quiet(bool face_down, bool night) {
    s_down = face_down, s_night = night;
    if (!s_ready) return;
    bed_gain(bed_level());
    if (s_piano_on) s_piano.gain = (s_down ? 0 : PIANO_GAIN) * loud();
}

void sound_fx(fx_kind_t kind, int ring) {
    if (!s_ready) return;
    const int i = s_fx_next;
    s_fx_next = (s_fx_next + 1) % FX_SLOTS;
    if (s_fx_id[i] > 0) yk_sfx_stop(s_fx_id[i], 0);  // its state is about to be reused
    const float gain = (s_down ? .5f : 1.f) * loud();  // face down: half as loud (spec 6)
    synth_fx(&s_fx[i], kind, gain, yk_speak_rate(), esp_random(), ring);
    s_fx_id[i] = yk_sfx_play_synth(render, &s_fx[i], &(yk_sfx_opts_t){.gain = 1, .no_duck = true});
}

void sound_fx_stop(void) {
    if (!s_ready) return;
    for (int i = 0; i < FX_SLOTS; i++)
        if (s_fx_id[i] > 0) yk_sfx_stop(s_fx_id[i], 80), s_fx_id[i] = 0;
}

void sound_prepare(void) {
    if (s_ready) yk_speak_prepare();
}

void sound_hold(bool on) {
    if (s_ready) yk_speak_hold_amp(on);
}
