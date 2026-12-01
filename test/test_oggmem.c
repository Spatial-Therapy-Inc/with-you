// Host tests for main/oggmem.c with the real beds (assets/sounds/*.opus): every packet is read, the loop starts again at
// the first audio packet, and what is not Ogg Opus mono is refused.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../main/oggmem.h"

static int s_fail;
#define CHECK(c)                                                \
    do {                                                        \
        if (!(c)) {                                             \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            s_fail++;                                           \
        }                                                       \
    } while (0)

static uint8_t *load(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    *len = (size_t)ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *p = malloc(*len);
    if (fread(p, 1, *len, f) != *len) { free(p); p = NULL; }
    fclose(f);
    return p;
}

/** Opus's TOC byte says how long a packet is: 20 ms for these files. */
static int frame_ms(uint8_t toc) {
    const int config = toc >> 3;
    static const int silk[4] = {10, 20, 40, 60}, celt[4] = {25, 50, 100, 200};  // CELT in tenths of a ms
    if (config < 12) return silk[config & 3];
    if (config < 16) return (config & 1) ? 20 : 10;
    return celt[config & 3] / 10;
}

int main(void) {
    static const char *const files[] = {"water-stream", "calming-rain", "wind-blowing", "birds-in-forest"};
    for (size_t i = 0; i < sizeof(files) / sizeof(files[0]); i++) {
        char path[256];
        snprintf(path, sizeof(path), "../assets/sounds/%s.opus", files[i]);
        size_t len = 0;
        uint8_t *data = load(path, &len);
        CHECK(data != NULL);
        if (!data) continue;
        oggmem_t o;
        CHECK(oggmem_begin(&o, data, len));
        uint8_t pkt[OGGMEM_PACKET_MAX], first[OGGMEM_PACKET_MAX];
        int n, packets = 0, first_len = 0, ms = 0;
        size_t bytes = 0;
        while ((n = oggmem_next(&o, pkt, sizeof(pkt))) > 0) {
            if (!packets) memcpy(first, pkt, (size_t)(first_len = n));
            packets++, bytes += (size_t)n, ms += frame_ms(pkt[0]);
        }
        CHECK(n == 0);  // the end, not broken
        CHECK(packets > 100);
        oggmem_rewind(&o);
        n = oggmem_next(&o, pkt, sizeof(pkt));
        CHECK(n == first_len && !memcmp(pkt, first, (size_t)n));  // the loop starts at the first audio packet
        printf("%-16s %5d packets, %6zu bytes, %5.1f s\n", files[i], packets, bytes, ms / 1000.f);

        // Broken: cut in the middle of a page.
        CHECK(oggmem_begin(&o, data, len / 2));
        while ((n = oggmem_next(&o, pkt, sizeof(pkt))) > 0) {}
        CHECK(n == 0 || n == -1);
        free(data);
    }
    oggmem_t o;
    static const uint8_t junk[64] = "not an ogg file at all";
    CHECK(!oggmem_begin(&o, junk, sizeof(junk)));
    if (s_fail) {
        printf("test_oggmem: %d failed\n", s_fail);
        return 1;
    }
    printf("test_oggmem: ok\n");
    return 0;
}
