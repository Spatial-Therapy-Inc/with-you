#include "bed.h"

#include <math.h>
#include <stdatomic.h>
#include <string.h>

#include "decoder/impl/esp_opus_dec.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "oggmem.h"
#include "yaykit_speak.h"

static const char *TAG = "with-you";

// The beds, built in (main/CMakeLists.txt EMBED_FILES).
extern const uint8_t water_start[] asm("_binary_water_stream_opus_start");
extern const uint8_t water_end[] asm("_binary_water_stream_opus_end");
extern const uint8_t rain_start[] asm("_binary_calming_rain_opus_start");
extern const uint8_t rain_end[] asm("_binary_calming_rain_opus_end");
extern const uint8_t wind_start[] asm("_binary_wind_blowing_opus_start");
extern const uint8_t wind_end[] asm("_binary_wind_blowing_opus_end");
extern const uint8_t birds_start[] asm("_binary_birds_in_forest_opus_start");
extern const uint8_t birds_end[] asm("_binary_birds_in_forest_opus_end");

#define RING (16000)        // one second of PCM at 16 kHz
#define FRAME_MAX (2880)    // the longest Opus packet, 120 ms at 24 kHz (16 kHz needs less)
#define STACK (16 * 1024)   // libopus decodes on the stack (yaykit_speak gives its decoder the same)
#define FADE_S .8f          // in and out

static struct {
    int16_t *ring;
    atomic_uint w, r;        // written and read, counting samples (they wrap; the ring holds w - r)
    atomic_int want;         // the bed asked for (BED_NONE: none)
    atomic_int playing;      // the bed in the ring (the task's)
    atomic_bool flush, flushed;  // the task asks the voice to drop the ring once it is quiet; the voice says it did
    volatile float gain;     // asked for
    float g;                 // heard (the speaker task's)
    atomic_bool voice;       // an effect voice is playing the ring
    yk_sfx_id_t id;
    void *dec;
    TaskHandle_t task;
    oggmem_t ogg;
    uint8_t pkt[OGGMEM_PACKET_MAX];
    int16_t pcm[FRAME_MAX];
} B = {.want = BED_NONE, .playing = BED_NONE};

static bool open_bed(int which) {
    static const uint8_t *const start[BED_KINDS] = {water_start, rain_start, wind_start, birds_start};
    static const uint8_t *const end[BED_KINDS] = {water_end, rain_end, wind_end, birds_end};
    if (which < 0 || which >= BED_KINDS) return false;
    if (!oggmem_begin(&B.ogg, start[which], (size_t)(end[which] - start[which]))) {
        ESP_LOGE(TAG, "bed %d is not Ogg Opus mono", which);
        return false;
    }
    esp_opus_dec_reset(B.dec);
    return true;
}

/** The effect voice, on the speaker task: the ring at the gain asked for (zeros when it ran dry). Must not block. */
static bool render(float *out, size_t n, const yk_sfx_block_t *blk, void *ctx) {
    (void)blk, (void)ctx;
    const int want = atomic_load(&B.want), playing = atomic_load(&B.playing);
    // Fading out when the bed is to change (or stop), in when the ring holds the one asked for.
    const float target = want != BED_NONE && want == playing && !atomic_load(&B.flush) ? B.gain : 0;
    const float step = 1.f / (FADE_S * 16000);
    unsigned w = atomic_load(&B.w), r = atomic_load(&B.r);
    for (size_t i = 0; i < n; i++) {
        B.g += B.g < target ? fminf(step, target - B.g) : -fminf(step, B.g - target);
        float v = 0;
        if (r != w) v = B.ring[r++ % RING] / 32768.f;
        out[i] = v * B.g;
    }
    atomic_store(&B.r, r);
    if (B.g <= 0 && atomic_load(&B.flush)) {  // quiet: what is in the ring may go
        atomic_store(&B.r, atomic_load(&B.w));
        atomic_store(&B.flush, false);
        atomic_store(&B.flushed, true);
    }
    if (B.g <= 0 && target <= 0 && atomic_load(&B.want) == BED_NONE) {
        atomic_store(&B.voice, false);
        bool no = false;
        // A bed asked for meanwhile: this voice carries on, unless bed_play() already started another.
        if (atomic_load(&B.want) != BED_NONE && atomic_compare_exchange_strong(&B.voice, &no, true)) return true;
        return false;
    }
    return true;
}

static void ensure_voice(void) {
    bool no = false;
    if (!atomic_compare_exchange_strong(&B.voice, &no, true)) return;
    const yk_sfx_opts_t opts = {.gain = 1, .no_duck = false};  // under TA's lines, 6 dB down
    B.id = yk_sfx_play_synth(render, NULL, &opts);
    if (B.id <= 0) {
        atomic_store(&B.voice, false);
        ESP_LOGW(TAG, "no voice for the bed (%d)", B.id);
    }
}

/** Decodes the bed asked for into the ring, looping; changes beds once the voice faded and dropped the ring. */
static void task(void *arg) {
    (void)arg;
    for (;;) {
        const int want = atomic_load(&B.want), playing = atomic_load(&B.playing);
        if (want != playing) {
            if (playing != BED_NONE && !atomic_load(&B.flushed)) {
                atomic_store(&B.flush, true);  // the voice fades out, then drops what it had
                if (!atomic_load(&B.voice)) {  // nothing playing it: drop it here
                    atomic_store(&B.r, atomic_load(&B.w));
                    atomic_store(&B.flush, false);
                    atomic_store(&B.flushed, true);
                }
                vTaskDelay(pdMS_TO_TICKS(20));
                continue;
            }
            atomic_store(&B.flushed, false);
            atomic_store(&B.playing, want != BED_NONE && open_bed(want) ? want : BED_NONE);
            continue;
        }
        const unsigned w = atomic_load(&B.w), used = w - atomic_load(&B.r);
        if (playing == BED_NONE || RING - used < FRAME_MAX) {
            vTaskDelay(pdMS_TO_TICKS(playing == BED_NONE ? 50 : 30));
            continue;
        }
        int len = oggmem_next(&B.ogg, B.pkt, sizeof(B.pkt));
        if (len == 0) {  // the end: round again
            oggmem_rewind(&B.ogg);
            len = oggmem_next(&B.ogg, B.pkt, sizeof(B.pkt));
        }
        if (len <= 0) {
            ESP_LOGE(TAG, "bed %d broken", playing);
            atomic_store(&B.playing, BED_NONE);
            atomic_store(&B.want, BED_NONE);
            continue;
        }
        esp_audio_dec_in_raw_t raw = {.buffer = B.pkt, .len = (uint32_t)len};
        esp_audio_dec_out_frame_t frame = {.buffer = (uint8_t *)B.pcm, .len = sizeof(B.pcm)};
        esp_audio_dec_info_t info;
        if (esp_opus_dec_decode(B.dec, &raw, &frame, &info) != ESP_AUDIO_ERR_OK) continue;
        const unsigned k = frame.decoded_size / sizeof(int16_t);
        for (unsigned i = 0; i < k; i++) B.ring[(w + i) % RING] = B.pcm[i];
        atomic_store(&B.w, w + k);
    }
}

bool bed_init(void) {
    if (B.task) return true;
    B.ring = heap_caps_calloc(RING, sizeof(int16_t), MALLOC_CAP_SPIRAM);
    esp_opus_dec_cfg_t oc = ESP_OPUS_DEC_CONFIG_DEFAULT();
    oc.sample_rate = yk_speak_rate() ? yk_speak_rate() : 16000;  // libopus decodes straight to the speaker's rate
    oc.channel = 1;
    if (!B.ring || esp_opus_dec_open(&oc, sizeof(oc), &B.dec) != ESP_AUDIO_ERR_OK) {
        ESP_LOGE(TAG, "no bed decoder");
        return false;
    }
    if (xTaskCreatePinnedToCoreWithCaps(task, "wy_bed", STACK, NULL, 5, &B.task, 0, MALLOC_CAP_SPIRAM) != pdPASS) {
        ESP_LOGE(TAG, "no bed task");
        return false;
    }
    return true;
}

void bed_play(bed_t which, float gain) {
    if (!B.task) return;
    B.gain = gain;
    atomic_store(&B.want, which);
    if (which != BED_NONE) ensure_voice();
}

void bed_gain(float gain) { B.gain = gain; }

bed_t bed_now(void) { return (bed_t)atomic_load(&B.want); }
