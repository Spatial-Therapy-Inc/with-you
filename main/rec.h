// TA's lines: up to five short recordings (开场, 中途, 快到了, 结束, 叫醒), each at most 15 s, recorded on the device
// while the side key is held, kept as Opus on the TF card in the app's own directory (never uploaded), played over the
// scene's bed at its moments. The microphone is approved for exactly this (developer platform, 2026-12-01).
//
// The card and the encoder work in a task of their own (devkit app-guide 3: never on the screen's or the audio's task);
// the screen asks and looks at the state.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define REC_LINES 5
#define REC_MAX_S 15

typedef enum { REC_START = 0, REC_MIDDLE, REC_LAST, REC_END, REC_WAKE } rec_line_t;

/** Reserves the recording buffer (and starts the board's audio at 16 kHz: call it before sound_init()), starts the
 *  task, which looks on the card for the lines already there. False when there is no recording at all. */
bool rec_init(void);

/** Bit i set: line i is on the card. */
uint8_t rec_have(void);
/** The task is busy with the card (looking, saving, loading, deleting). */
bool rec_busy(void);

/** The key went down and stayed: the start cue, then the microphones (spec: none of the cue in the recording). False
 *  when they are busy or the card is not there. */
bool rec_start(int line);
/** The key came up: the microphones close, the end cue; the line is encoded and saved (rec_busy until it is). */
void rec_stop(void);
bool rec_recording(void);
/** Seconds recorded so far, and the microphone's level 0..100 (the rim follows it). */
float rec_seconds(void);
uint8_t rec_level(void);

/** Plays line `line` (loaded from the card first) over whatever plays; nothing when it is not there. */
bool rec_play(int line);
bool rec_playing(void);
/** Deletes line `line` from the card. */
void rec_delete(int line);

/** Leaving (yk_app_on_leave): no new work on the card, the work going on waits at most 200 ms. */
void rec_leave(void);
