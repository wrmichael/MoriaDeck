#pragma once
#include <stdbool.h>
// One lock around the game: the screen task and the web server both take it.
void app_lock(void);
void app_unlock(void);
bool audio_start(void);
void web_start(void);
