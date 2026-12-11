#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "driver/i2c_master.h"
#define BOARD_W 1024
#define BOARD_H 600
bool board_display_start(void);
uint16_t *board_backbuffer(void);      // the buffer not on screen: draw here, then board_flip()
void board_flip(void);
void board_copy_front_to_back(void);
void board_backlight(int percent);
bool board_touch(int *x, int *y);      // true while a finger is down
i2c_master_bus_handle_t board_i2c(void);
