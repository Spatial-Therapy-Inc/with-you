// Reads the Opus packets of an Ogg Opus file that is already in memory (the beds, built into the firmware), one at a
// time, looping. Mono only (the speaker is mono). Plain C, host tested with the real files (test/test_oggmem.c).
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const uint8_t *p;
    size_t len;
    size_t next_page;   // where the page after this one starts
    size_t data;        // where the next segment's bytes are
    const uint8_t *seg; // this page's lacing values
    int nseg, iseg;
    // where the first audio packet starts, for the loop
    size_t a_next_page, a_data;
    const uint8_t *a_seg;
    int a_nseg, a_iseg;
} oggmem_t;

#define OGGMEM_PACKET_MAX 1500  // an Opus packet is at most 1275 bytes

/** Starts reading `data`: checks the OpusHead (one channel) and OpusTags packets and skips them. False when it is not
 *  Ogg Opus with one mono stream. */
bool oggmem_begin(oggmem_t *o, const uint8_t *data, size_t len);
/** From the first audio packet again (the loop). */
void oggmem_rewind(oggmem_t *o);
/** Copies the next audio packet into `out` and returns its length; 0 at the end; -1 when the data is broken or a
 *  packet does not fit in `cap`. */
int oggmem_next(oggmem_t *o, uint8_t *out, size_t cap);

#ifdef __cplusplus
}
#endif
