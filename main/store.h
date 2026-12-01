// What is kept in NVS (the app's own namespace yk_withyou; never erased): the lengths and the scene shown last, this
// week's counts, and the timer as it was left.
#pragma once

#include <stdbool.h>

#include "wy.h"

/** Reads all three. `t` is first made ready on the saved scene; true when a saved timer was read into it. */
bool store_load(wy_prefs_t *prefs, wy_week_t *week, wy_t *t);
void store_save_prefs(const wy_prefs_t *prefs);
void store_save_week(const wy_week_t *week);
void store_save_state(const wy_t *t);
