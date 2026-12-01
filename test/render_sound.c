// Writes the synthesized sounds of main/synth.c as WAV files (16 kHz mono, as the speaker plays them) into the folder
// given, to listen to on a computer: test/render.sh calls it. The recorded beds (assets/sounds/*.opus) play as they are.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../main/synth.h"

#define RATE 16000
static const char *dir;

static void wav(const char *name, synth_t *s, float seconds) {
    const size_t n = (size_t)(seconds * RATE);
    int16_t *pcm = calloc(n, sizeof(int16_t));
    float block[320];
    size_t done = 0;
    bool more = true;
    float peak = 0;
    while (done < n && more) {
        const size_t k = n - done < 320 ? n - done : 320;
        more = synth_render(s, block, k);
        for (size_t i = 0; i < k; i++) {
            float v = block[i];
            if (v > peak) peak = v;
            if (-v > peak) peak = -v;
            v = v > 1 ? 1 : v < -1 ? -1 : v;
            pcm[done + i] = (int16_t)(v * 32767);
        }
        done += k;
    }
    char path[512];
    snprintf(path, sizeof(path), "%s/%s.wav", dir, name);
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); exit(1); }
    const uint32_t data = (uint32_t)(done * 2), riff = 36 + data, fmt = 16, rate = RATE, byterate = RATE * 2;
    const uint16_t pcm_fmt = 1, ch = 1, align = 2, bits = 16;
    fwrite("RIFF", 1, 4, f); fwrite(&riff, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&fmt, 4, 1, f);
    fwrite(&pcm_fmt, 2, 1, f); fwrite(&ch, 2, 1, f); fwrite(&rate, 4, 1, f); fwrite(&byterate, 4, 1, f);
    fwrite(&align, 2, 1, f); fwrite(&bits, 2, 1, f); fwrite("data", 1, 4, f); fwrite(&data, 4, 1, f);
    fwrite(pcm, 2, done, f);
    fclose(f);
    free(pcm);
    printf("%-16s %5.1f s  peak %.2f\n", name, done / (float)RATE, peak);
}

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: render_sound <folder>\n"); return 2; }
    dir = argv[1];
    static synth_t s;
    synth_piano_bed(&s, 1, RATE, 7);
    wav("piano-bed", &s, 40);
    static const char *const names[FX_KINDS] = {"fx-start", "fx-last", "fx-tick", "ring-mask", "ring-foot", "ring-tea",
                                                "ring-nap"};
    for (int k = 0; k < FX_KINDS; k++) {
        synth_fx(&s, (fx_kind_t)k, 1, RATE, 11 + k, 1);
        wav(names[k], &s, 6);
    }
    synth_fx(&s, FX_RING_NAP, 1, RATE, 3, 6);
    wav("ring-nap-6th", &s, 6);
    return 0;
}
