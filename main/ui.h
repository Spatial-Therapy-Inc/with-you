// The screen of 此刻 and what drives it (the prototype: https://claude.ai/artifact/2oDiWpppmb61GUbKAuW5Fx).
//   Home    a card per scene (the picture, its name, what it is for and how long), and TA's card last; a swipe left
//           or right changes the card, turning along the edge changes the minutes, a tap starts (or opens TA's page)
//   Run     the picture changes with the time, the line round the edge is what is left; a tap hides the words; the
//           side key pauses (paused: the side key ends, a tap goes on)
//   Ring    the scene's ending, again every 30 s for 3 minutes, until a tap, the side key, picking it up or turning it
//           face down
//   Done    this week's days, what was done; a tap goes home
//   TA      five pearls, one for each line TA can record: hold the side key and speak (the rim listens), let go;
//           a tap plays the line, swipes change it, 「删掉这句」 deletes it
// The pictures are main/art.c, drawn into PSRAM and shown as one image; words, the time's line and the dial are LVGL
// objects over it. Everything runs in the LVGL task (a 50 ms timer); the key and motion tasks only set flags.
#pragma once

#include <stdbool.h>

#include "cJSON.h"
#include "wy.h"

typedef struct {
    bool english;
    bool launch;         // Tikpal asked for a run (a scene or minutes in its params): start it now
    int launch_scene;    // -1: the scene shown last
    int launch_minutes;  // 0: the scene's own length
} ui_config_t;

/** Builds and loads the screen; the timer carries on from what NVS held. Under board_lock(). False when the pictures'
 *  memory could not be had. */
bool ui_start(const ui_config_t *cfg);

/** From the key task (yk_app_on_key). The return says whether the event was used. */
void ui_key_down(void);
void ui_key_tap(void);
void ui_key_cancel(void);
bool ui_key_hold(void);  // TA's page: records while held
bool ui_key_up(void);
/** From the motion task: face down, turned back, picked up. */
void ui_face_down(void);
void ui_face_up(void);
void ui_lift(void);

/** For the wrap-up before leaving (yaykit_app's task): the timer as it is now, what is left noted. */
void ui_snapshot(wy_t *out);
/** `yk cmd withyou.status`. */
void ui_describe(cJSON *reply);

/** Development (`wy …` on the console, CONFIG_YAY_DEV): tap, key, hold, up, swipe left|right, dial <minutes>,
 *  seconds <n>, face down|up, lift, battery <percent>, art (how long the pictures take). */
int ui_dev(int argc, char **argv);
