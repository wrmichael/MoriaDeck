#pragma once
#include <stdbool.h>
#include <stdint.h>
void ui_start(uint32_t now);
// Feed the touch state; true when a new frame should be drawn (then set the target and call ui_draw).
bool ui_step(uint32_t now, bool down, int x, int y);
void ui_draw(void);
bool ui_running(void);
void ui_reloaded(void);
const char *ui_where(void);     // e.g. "game/map", for the log
