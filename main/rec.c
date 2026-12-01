#include "rec.h"

#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "yaykit_audio.h"
#include "yaykit_speak.h"
#include "yaykit_tf.h"

static const char *TAG = "with-you";

#define STACK (32 * 1024)     // libopus encodes on the stack; PSRAM (nothing here writes flash)
#define CLIP_MAX (64 * 1024)  // 15 s of 24 kbit/s Opus is about 45 KB, with the 2-byte lengths
#define BITRATE 24000

typedef enum { JOB_SCAN, JOB_SAVE, JOB_PLAY, JOB_DELETE } job_kind_t;
typedef struct {
    job_kind_t kind;
    int line;
} job_t;

static struct {
    QueueHandle_t jobs;
    TaskHandle_t task;
    atomic_uint have;
    atomic_bool busy, leaving, recording;
    int line;           // the line being recorded
    int64_t rec_at;     // when it started (esp_timer, us)
    yk_opus_enc_t *enc;
    uint8_t *clip;      // the line playing (YK_CLIP_OPUS: a 2-byte length before each packet)
    size_t clip_len, out_len;
    uint8_t *out;       // the line being encoded
    yk_clip_t yclip;
} R;

static void file_of(int line, bool tmp, char *path, size_t n) {
    char rel[16];
    snprintf(rel, sizeof(rel), tmp ? "ta%d.tmp" : "ta%d.op", line);
    if (yk_tf_path(rel, path, n) != ESP_OK) path[0] = 0;
}

static void on_packet(const uint8_t *packet, size_t bytes, void *ctx) {
    (void)ctx;
    if (R.out_len + 2 + bytes > CLIP_MAX) return;
    R.out[R.out_len++] = (uint8_t)(bytes & 0xFF);
    R.out[R.out_len++] = (uint8_t)(bytes >> 8);
    memcpy(R.out + R.out_len, packet, bytes);
    R.out_len += bytes;
}

static void scan(void) {
    unsigned have = 0;
    for (int i = 0; i < REC_LINES && !atomic_load(&R.leaving); i++) {
        char path[96];
        file_of(i, false, path, sizeof(path));
        FILE *f = path[0] ? fopen(path, "rb") : NULL;
        if (f) have |= 1u << i, fclose(f);
    }
    atomic_store(&R.have, have);
}

/** The last recording, as Opus, onto the card: written to a temporary file first, so that leaving half way never
 *  leaves half a line under the real name. */
static void save(int line) {
    size_t len = 0;
    float secs = 0;
    bool speech = false;
    const uint8_t *wav = yk_audio_rec_wav(&len, &secs, &speech);
    if (!wav || len <= 44 || secs < .3f) return;  // shorter than 0.3 s is a short press (spec 6): nothing kept
    const int16_t *pcm = (const int16_t *)(wav + 44);
    size_t samples = (len - 44) / 2;
    R.out_len = 0;
    yk_opus_enc_reset(R.enc);
    for (size_t i = 0; i < samples && !atomic_load(&R.leaving); i += 960)
        yk_opus_enc_feed(R.enc, pcm + i, samples - i < 960 ? samples - i : 960, on_packet, NULL);
    static const int16_t silence[960];
    yk_opus_enc_feed(R.enc, silence, 960 - samples % 960, on_packet, NULL);  // the last frame, filled out
    if (atomic_load(&R.leaving) || !R.out_len) return;
    char tmp[96], path[96];
    file_of(line, true, tmp, sizeof(tmp));
    file_of(line, false, path, sizeof(path));
    FILE *f = tmp[0] ? fopen(tmp, "wb") : NULL;
    if (!f) {
        ESP_LOGW(TAG, "line %d: cannot write", line);
        return;
    }
    bool ok = true;
    for (size_t o = 0; o < R.out_len && ok; o += 4096) {  // a little at a time: leaving may cut in
        if (atomic_load(&R.leaving)) ok = false;
        const size_t k = R.out_len - o < 4096 ? R.out_len - o : 4096;
        if (ok && fwrite(R.out + o, 1, k, f) != k) ok = false;
    }
    if (fclose(f) != 0) ok = false;
    if (ok) {
        remove(path);
        ok = rename(tmp, path) == 0;
    }
    if (!ok) remove(tmp);
    if (ok) atomic_fetch_or(&R.have, 1u << line);
    printf("WY_REC saved line=%d seconds=%.1f bytes=%u ok=%d\n", line, secs, (unsigned)R.out_len, ok);
}

static void play(int line) {
    char path[96];
    file_of(line, false, path, sizeof(path));
    FILE *f = path[0] ? fopen(path, "rb") : NULL;
    if (!f) return;
    yk_speak_stop();  // the clip buffer is about to change under the line playing
    R.clip_len = fread(R.clip, 1, CLIP_MAX, f);
    fclose(f);
    if (!R.clip_len) return;
    R.yclip = (yk_clip_t){.format = YK_CLIP_OPUS, .data = R.clip, .bytes = R.clip_len, .samples = 0};
    yk_speak_clip(&R.yclip);
}

static void task(void *arg) {
    (void)arg;
    job_t job;
    for (;;) {
        if (xQueueReceive(R.jobs, &job, portMAX_DELAY) != pdTRUE) continue;
        if (atomic_load(&R.leaving)) continue;
        atomic_store(&R.busy, true);
        if (yk_tf_acquire() == ESP_OK) {  // the card may not be there: then nothing is kept, and nothing is said
            switch (job.kind) {
            case JOB_SCAN: scan(); break;
            case JOB_SAVE: save(job.line); break;
            case JOB_PLAY: play(job.line); break;
            case JOB_DELETE: {
                char path[96];
                file_of(job.line, false, path, sizeof(path));
                if (path[0]) remove(path);
                atomic_fetch_and(&R.have, ~(1u << job.line));
                printf("WY_REC deleted line=%d\n", job.line);
                break;
            }
            }
            yk_tf_release();
        }
        atomic_store(&R.busy, false);
    }
}

static void post(job_kind_t kind, int line) {
    if (!R.jobs || atomic_load(&R.leaving)) return;
    const job_t job = {kind, line};
    xQueueSend(R.jobs, &job, 0);
}

bool rec_init(void) {
    if (R.task) return true;
    if (yk_audio_rec_init(REC_MAX_S) != ESP_OK) {
        ESP_LOGW(TAG, "no recording");
        return false;
    }
    R.enc = yk_opus_enc_create(1, BITRATE);
    R.clip = heap_caps_malloc(CLIP_MAX, MALLOC_CAP_SPIRAM);
    R.out = heap_caps_malloc(CLIP_MAX, MALLOC_CAP_SPIRAM);
    R.jobs = xQueueCreate(6, sizeof(job_t));
    if (!R.enc || !R.clip || !R.out || !R.jobs ||
        xTaskCreatePinnedToCoreWithCaps(task, "wy_rec", STACK, NULL, 4, &R.task, 0, MALLOC_CAP_SPIRAM) != pdPASS) {
        ESP_LOGW(TAG, "no room for TA's lines");
        return false;
    }
    post(JOB_SCAN, 0);
    return true;
}

uint8_t rec_have(void) { return (uint8_t)atomic_load(&R.have); }
bool rec_busy(void) { return atomic_load(&R.busy) || (R.jobs && uxQueueMessagesWaiting(R.jobs)); }

bool rec_start(int line) {
    if (!R.task || atomic_load(&R.recording) || line < 0 || line >= REC_LINES) return false;
    yk_speak_stop();
    yk_speak_chime(YK_CHIME_START);  // returns once heard: the cue stays out of the recording
    if (yk_audio_rec_start() != ESP_OK) return false;
    R.line = line;
    R.rec_at = esp_timer_get_time();
    atomic_store(&R.recording, true);
    printf("WY_REC start line=%d\n", line);
    return true;
}

void rec_stop(void) {
    if (!atomic_load(&R.recording)) return;
    yk_audio_rec_stop();
    atomic_store(&R.recording, false);
    yk_speak_chime(YK_CHIME_END);
    post(JOB_SAVE, R.line);
}

bool rec_recording(void) {
    // It stops by itself at the maximum: then it is saved as if the key came up.
    if (atomic_load(&R.recording) && !yk_audio_rec_running()) rec_stop();
    return atomic_load(&R.recording);
}

float rec_seconds(void) {
    return atomic_load(&R.recording) ? (esp_timer_get_time() - R.rec_at) / 1e6f : 0;
}

uint8_t rec_level(void) { return yk_audio_level(); }

bool rec_play(int line) {
    if (line < 0 || line >= REC_LINES || !(rec_have() & (1u << line))) return false;
    post(JOB_PLAY, line);
    return true;
}

bool rec_playing(void) { return yk_speak_busy(); }

void rec_delete(int line) {
    if (line >= 0 && line < REC_LINES) post(JOB_DELETE, line);
}

void rec_leave(void) {
    atomic_store(&R.leaving, true);
    if (atomic_load(&R.recording)) {
        yk_audio_rec_stop();
        atomic_store(&R.recording, false);
    }
    for (int i = 0; i < 20 && atomic_load(&R.busy); i++) vTaskDelay(pdMS_TO_TICKS(10));  // the whole leave has 400 ms
}
