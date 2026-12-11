#pragma once
#include <stdbool.h>
// Draw player pid's first-person view into the frame (G) at vx, vy, vw x vh.
void r3d_draw(int pid, int vx, int vy, int vw, int vh);
bool r3d_animating(int pid);      // still moving: keep drawing frames
