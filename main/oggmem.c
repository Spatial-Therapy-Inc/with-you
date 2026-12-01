#include "oggmem.h"

#include <string.h>

/** Takes the page at next_page: false at the end or when it is not a whole Ogg page. */
static bool page(oggmem_t *o) {
    const size_t at = o->next_page;
    if (at + 27 > o->len || memcmp(o->p + at, "OggS", 4) != 0) return false;
    const int n = o->p[at + 26];
    if (at + 27 + (size_t)n > o->len) return false;
    size_t body = 0;
    for (int i = 0; i < n; i++) body += o->p[at + 27 + i];
    if (at + 27 + n + body > o->len) return false;
    o->seg = o->p + at + 27, o->nseg = n, o->iseg = 0;
    o->data = at + 27 + n;
    o->next_page = o->data + body;
    return true;
}

int oggmem_next(oggmem_t *o, uint8_t *out, size_t cap) {
    size_t got = 0;
    for (;;) {
        if (o->iseg >= o->nseg) {
            if (!page(o)) return got ? -1 : 0;  // a packet cut off by the end is broken
            continue;
        }
        const int l = o->seg[o->iseg++];
        if (got + (size_t)l > cap) return -1;
        memcpy(out + got, o->p + o->data, (size_t)l);
        o->data += (size_t)l, got += (size_t)l;
        if (l < 255) {
            if (got) return (int)got;  // a packet ends with a lacing value under 255 (an empty one is skipped)
        }
    }
}

bool oggmem_begin(oggmem_t *o, const uint8_t *data, size_t len) {
    memset(o, 0, sizeof(*o));
    o->p = data, o->len = len;
    uint8_t pkt[OGGMEM_PACKET_MAX];
    int n = oggmem_next(o, pkt, sizeof(pkt));
    if (n < 19 || memcmp(pkt, "OpusHead", 8) != 0 || pkt[9] != 1) return false;  // version, channels: one
    n = oggmem_next(o, pkt, sizeof(pkt));
    if (n < 8 || memcmp(pkt, "OpusTags", 8) != 0) return false;
    o->a_next_page = o->next_page, o->a_data = o->data, o->a_seg = o->seg, o->a_nseg = o->nseg, o->a_iseg = o->iseg;
    return true;
}

void oggmem_rewind(oggmem_t *o) {
    o->next_page = o->a_next_page, o->data = o->a_data, o->seg = o->a_seg, o->nseg = o->a_nseg, o->iseg = o->a_iseg;
}
