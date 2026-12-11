// First-person view: a textured ray caster over the level grid, with floors and ceilings, torch light
// that fades with distance, lit rooms, and monsters / things / party members as billboards.
// Steps and turns are animated over ANIM_MS.
#include <math.h>
#include <string.h>
#include "r3d.h"
#include "gfx.h"
#include "world.h"
#include "sprites.h"
#include "plat.h"

#define ANIM_MS 170
#define MAXW 1024

static float zbuf[MAXW];
static const int DX[4] = {0, 1, 0, -1}, DY[4] = {-1, 0, 1, 0};

// plain colours when there is no asset pack
static const uint16_t flat[TX_COUNT] = {
    RGB(110, 105, 100), RGB(120, 60, 40), RGB(200, 200, 210), RGB(150, 90, 40), RGB(220, 210, 160), RGB(120, 80, 40),
    RGB(70, 70, 75), RGB(100, 90, 80), RGB(150, 120, 80), RGB(150, 120, 80), RGB(150, 120, 80), RGB(150, 120, 80),
    RGB(150, 120, 80), RGB(150, 120, 80), RGB(170, 150, 120), RGB(40, 110, 40), RGB(80, 78, 74), RGB(50, 48, 46),
    RGB(60, 130, 50), RGB(140, 120, 90), RGB(30, 30, 30), RGB(150, 150, 150), RGB(160, 40, 40), RGB(95, 90, 84),
};

static inline uint16_t texel(int tx, int u, int v)
{
    const uint16_t *t = pak_tex(tx);
    if (!t) {
        uint16_t c = flat[tx];
        return ((u ^ v) & 8) ? c : g_mix(c, 0, 40);   // a faint pattern so moving shows
    }
    return t[(u & 63) * 64 + (v & 63)];
}

static int wall_tex(int t)
{
    switch (t) {
    case T_GRANITE: return TX_GRANITE;
    case T_MAGMA: return TX_MAGMA;
    case T_QUARTZ: return TX_QUARTZ;
    case T_MAGMA_T: return TX_MAGMA_T;
    case T_QUARTZ_T: return TX_QUARTZ_T;
    case T_DOOR: return TX_DOOR;
    case T_RUBBLE: return TX_RUBBLE;
    case T_HOUSE: return TX_HOUSE;
    case T_TREE: return TX_TREE;
    case T_PERM: return W.depth == 0 ? TX_HOUSE : TX_PERM;
    default: if (t_shop(t)) return TX_SHOP1 + (t - T_SHOP1);
    }
    return TX_GRANITE;
}

static int floor_tex(int x, int y)
{
    int t = W.map[y][x];
    if (t == T_STAIR_DN) return TX_STAIR_DN;
    if (t == T_STAIR_UP) return TX_STAIR_UP;
    if (t == T_GRASS) return TX_GRASS;
    if (t == T_ROAD) return TX_ROAD;
    if ((W.flag[y][x] & (F_TRAP | F_TFOUND)) == (F_TRAP | F_TFOUND)) return TX_TRAP;
    return (W.flag[y][x] & F_ROOM) ? TX_ROOMFLOOR : TX_FLOOR;
}

// ---- light ----------------------------------------------------------------------------------------------
typedef struct { float x, y, r2; } Light;
static Light lights[MAX_PLAYERS];
static int nlights;
static bool town;

// brightness 0..256 at world point (fx, fy) in cell (cx, cy), seen from distance d; *warm = torch light
static inline int light_at(float fx, float fy, int cx, int cy, float d, int *warm)
{
    int best = 0;
    *warm = 0;
    if (town) return 256 - (int)(d * 3 > 80 ? 80 : d * 3);
    if (cx >= 0 && cy >= 0 && cx < MAP_W && cy < MAP_H && (W.flag[cy][cx] & F_LIT)) {
        float f = 1.0f - d / 22.0f;
        best = (int)(256 * (f < 0.35f ? 0.35f : f));
    }
    for (int i = 0; i < nlights; i++) {
        float dx = fx - lights[i].x, dy = fy - lights[i].y;
        float q = 1.0f - (dx * dx + dy * dy) / lights[i].r2;
        if (q <= 0) continue;
        int v = (int)(q * 256);
        if (v > best) { best = v; *warm = 1; }
    }
    return best;
}

static inline uint16_t shade(uint16_t c, int b, int warm)
{
    if (b >= 256 && !warm) return c;
    if (b <= 0) return 0;
    int r = (c >> 11) * b >> 8, g = ((c >> 5) & 63) * b >> 8, bl = (c & 31) * b >> 8;
    if (warm) { g = g * 220 >> 8; bl = bl * 160 >> 8; }
    return (uint16_t)((r << 11) | (g << 5) | bl);
}

// ---- the view ----------------------------------------------------------------------------------------------
typedef struct { float x, y, dist; int spr; float scale; uint32_t flash; int tint; } Bill;

void r3d_draw(int pid, int vx, int vy, int vw, int vh)
{
    const Player *p = &W.pl[pid];
    uint32_t now = plat_ms();
    float t = p->move_ms ? (float)(now - p->move_ms) / ANIM_MS : 1.0f;
    if (t > 1) t = 1;
    if (t < 0) t = 0;
    float s = t * t * (3 - 2 * t);
    float px = p->px + (p->x - p->px) * s + 0.5f, py = p->py + (p->y - p->py) * s + 0.5f;
    float a0 = atan2f((float)DY[p->pdir], (float)DX[p->pdir]), a1 = atan2f((float)DY[p->dir], (float)DX[p->dir]);
    float da = a1 - a0;
    while (da > 3.14159f) da -= 6.28318f;
    while (da < -3.14159f) da += 6.28318f;
    float ang = a0 + da * s;
    float dirx = cosf(ang), diry = sinf(ang);
    const float FOV = 0.66f;
    float plx = -diry * FOV, ply = dirx * FOV;
    town = W.depth == 0;

    nlights = 0;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        const Player *q = &W.pl[i];
        if (!q->present || q->dead) continue;
        int r = player_light(q);
        if (!r) continue;
        float qx = (i == pid) ? px : q->x + 0.5f, qy = (i == pid) ? py : q->y + 0.5f;
        float rr = r + 1.2f;
        lights[nlights].x = qx; lights[nlights].y = qy; lights[nlights].r2 = rr * rr;
        nlights++;
    }
    // even with no light you can make out the walls right next to you
    if (!nlights) { lights[0].x = px; lights[0].y = py; lights[0].r2 = 1.6f * 1.6f; nlights = 1; }

    g_clip(vx, vy, vw, vh);
    int half = vh / 2;
    float posz = 0.5f * vh;

    if (p->blind) {
        g_fill(vx, vy, vw, vh, 0);
        g_text_c(FN_MED, vx + vw / 2, vy + half - 10, C_DIM, "You can't see!");
        g_clip(0, 0, SCR_W, SCR_H);
        return;
    }

    // floor and ceiling, row by row (the sky in town)
    float rx0 = dirx - plx, ry0 = diry - ply, rx1 = dirx + plx, ry1 = diry + ply;
    for (int y = half + 1; y < vh; y++) {
        float rowd = posz / (y - half);
        float stx = rowd * (rx1 - rx0) / vw, sty = rowd * (ry1 - ry0) / vw;
        float fx = px + rowd * rx0, fy = py + rowd * ry0;
        uint16_t *fl = G + (vy + y) * SCR_W + vx;
        uint16_t *ce = G + (vy + vh - 1 - y) * SCR_W + vx;
        int cbase = town ? 0 : 1;
        for (int x = 0; x < vw; x++, fx += stx, fy += sty) {
            int cx = (int)fx, cy = (int)fy;
            if (cx < 0 || cy < 0 || cx >= MAP_W || cy >= MAP_H) { fl[x] = 0; if (cbase) ce[x] = 0; continue; }
            int u = (int)((fx - cx) * 64), v = (int)((fy - cy) * 64);
            int warm, b = light_at(fx, fy, cx, cy, rowd, &warm);
            fl[x] = b ? shade(texel(floor_tex(cx, cy), u, v), b, warm) : 0;
            if (cbase) ce[x] = b ? shade(texel(TX_CEIL, u, v), b * 3 / 4, warm) : 0;
        }
    }
    if (town) {
        for (int y = 0; y <= half; y++) {
            int k = y * 256 / (half + 1);
            uint16_t c = g_mix(RGB(70, 120, 200), RGB(190, 215, 240), k);
            g_fill(vx, vy + y, vw, 1, c);
        }
    } else g_fill(vx, vy + half, vw, 1, 0);

    // walls, column by column
    for (int x = 0; x < vw; x++) {
        float cam = 2.0f * x / vw - 1;
        float rdx = dirx + plx * cam, rdy = diry + ply * cam;
        int mx = (int)px, my = (int)py;
        float ddx = rdx == 0 ? 1e30f : fabsf(1 / rdx), ddy = rdy == 0 ? 1e30f : fabsf(1 / rdy);
        int stepx, stepy;
        float sdx, sdy;
        if (rdx < 0) { stepx = -1; sdx = (px - mx) * ddx; } else { stepx = 1; sdx = (mx + 1.0f - px) * ddx; }
        if (rdy < 0) { stepy = -1; sdy = (py - my) * ddy; } else { stepy = 1; sdy = (my + 1.0f - py) * ddy; }
        int side = 0, hit = 0, tile = 0;
        for (int guard = 0; guard < 96; guard++) {
            if (sdx < sdy) { sdx += ddx; mx += stepx; side = 0; } else { sdy += ddy; my += stepy; side = 1; }
            if (mx < 0 || my < 0 || mx >= MAP_W || my >= MAP_H) break;
            tile = W.map[my][mx];
            if (t_wall(tile)) { hit = 1; break; }
        }
        float pd = hit ? (side == 0 ? sdx - ddx : sdy - ddy) : 1e9f;
        if (pd < 0.05f) pd = 0.05f;
        zbuf[x] = pd;
        if (!hit) continue;
        float wx = side == 0 ? py + pd * rdy : px + pd * rdx;
        wx -= floorf(wx);
        int u = (int)(wx * 64);
        if ((side == 0 && rdx < 0) || (side == 1 && rdy > 0)) u = 63 - u;
        int lh = (int)(vh / pd);
        int y0 = half - lh / 2, y1 = y0 + lh;
        int ys = y0 < 0 ? 0 : y0, ye = y1 > vh ? vh : y1;
        // light at the face of the wall: take it from the open cell in front of it
        float hx = px + rdx * pd, hy = py + rdy * pd;
        int fcx = side == 0 ? mx - stepx : mx, fcy = side == 1 ? my - stepy : my;
        int warm, b = light_at(hx, hy, fcx, fcy, pd, &warm);
        if (!b && !(W.flag[my][mx] & F_LIT)) { for (int y = ys; y < ye; y++) G[(vy + y) * SCR_W + vx + x] = 0; continue; }
        if (W.flag[my][mx] & F_LIT) { int warm2, b2 = light_at(hx, hy, mx, my, pd, &warm2); if (b2 > b) { b = b2; warm = warm2; } }
        if (side == 1) b = b * 200 >> 8;
        int tx = wall_tex(tile);
        const uint16_t *tex = pak_tex(tx);
        int step = (64 << 16) / (lh ? lh : 1);
        int tpos = (ys - y0) * step;
        uint16_t *dst = G + (vy + ys) * SCR_W + vx + x;
        for (int y = ys; y < ye; y++, dst += SCR_W, tpos += step) {
            int v = (tpos >> 16) & 63;
            uint16_t c = tex ? tex[(u & 63) * 64 + v] : texel(tx, u, v);
            *dst = shade(c, b, warm);
        }
    }

    // billboards: monsters, things on the floor, the rest of the party
    static Bill bl[MAX_MON + MAX_FLOOR + MAX_PLAYERS];
    int nb = 0;
    float ts = (float)(now - (p->move_ms ? p->move_ms : now)) / ANIM_MS;
    if (ts > 1) ts = 1;
    if (ts < 0) ts = 0;
    for (int i = 0; i < MAX_MON; i++) {
        const Monster *m = &W.mon[i];
        if (!m->race || mon_visible(pid, m) != 1) continue;
        Bill *b = &bl[nb++];
        b->x = m->px + (m->x - m->px) * ts + 0.5f; b->y = m->py + (m->y - m->py) * ts + 0.5f;
        b->spr = k_mon[m->race].sprite; b->scale = 0.95f; b->flash = m->hit_ms; b->tint = 0;
        if (k_mon[m->race].flags & (M_DRAGON | M_FINAL)) b->scale = 1.15f;
    }
    for (int i = 0; i < MAX_FLOOR; i++) {
        const FloorItem *f = &W.floor[i];
        if (!f->it.kind || !cell_lit_for(pid, f->x, f->y) || !can_see_cell(p->x, p->y, f->x, f->y)) continue;
        Bill *b = &bl[nb++];
        b->x = f->x + 0.5f; b->y = f->y + 0.5f; b->spr = k_items[f->it.kind].sprite; b->scale = 0.42f; b->flash = 0; b->tint = 0;
    }
    for (int i = 0; i < MAX_PLAYERS; i++) {
        const Player *q = &W.pl[i];
        if (i == pid || !q->present || q->dead) continue;
        Bill *b = &bl[nb++];
        b->x = q->px + (q->x - q->px) * ts + 0.5f; b->y = q->py + (q->y - q->py) * ts + 0.5f;
        b->spr = k_classes[q->cls].sprite; b->scale = 0.9f; b->flash = q->hurt_ms; b->tint = 1;
    }
    for (int i = 0; i < nb; i++) bl[i].dist = (bl[i].x - px) * (bl[i].x - px) + (bl[i].y - py) * (bl[i].y - py);
    for (int i = 1; i < nb; i++) { Bill k = bl[i]; int j = i - 1; while (j >= 0 && bl[j].dist < k.dist) { bl[j + 1] = bl[j]; j--; } bl[j + 1] = k; }
    float inv = 1.0f / (plx * diry - dirx * ply);
    for (int i = 0; i < nb; i++) {
        Bill *b = &bl[i];
        float sx = b->x - px, sy = b->y - py;
        float tx = inv * (diry * sx - dirx * sy), ty = inv * (-ply * sx + plx * sy);
        if (ty < 0.2f) continue;
        int scx = (int)(vw / 2 * (1 + tx / ty));
        int full = (int)(vh / ty);
        int h = (int)(full * b->scale), w = h;
        int floor_y = half + full / 2;
        int top = floor_y - h, left = scx - w / 2;
        if (left > vw || left + w < 0 || h <= 0) continue;
        const uint16_t *spr = pak_spr(b->spr);
        int warm, br = light_at(b->x, b->y, (int)b->x, (int)b->y, sqrtf(b->dist), &warm);
        if (br < 60) br = 60;                           // you only see it because it is in light: keep it readable
        bool flash = b->flash && now - b->flash < 160;
        int step = (SPR_SIZE << 16) / w;
        for (int x = left < 0 ? 0 : left; x < left + w && x < vw; x++) {
            if (ty >= zbuf[x]) continue;
            int u = ((x - left) * step) >> 16;
            int ys = top < 0 ? 0 : top, ye = floor_y > vh ? vh : floor_y;
            int vpos = (ys - top) * step;
            uint16_t *dst = G + (vy + ys) * SCR_W + vx + x;
            for (int y = ys; y < ye; y++, dst += SCR_W, vpos += step) {
                int v = vpos >> 16;
                uint16_t c;
                if (spr) { c = spr[v * SPR_SIZE + u]; if (c == KEY565) continue; }
                else {
                    // no pack: a plain shape
                    int dx = u - SPR_SIZE / 2, dy = v - SPR_SIZE * 2 / 3;
                    if (dx * dx + dy * dy > (SPR_SIZE / 3) * (SPR_SIZE / 3)) continue;
                    c = b->spr >= SPR_FIRST_ITEM ? C_GOLD : b->tint ? C_BLUE : C_RED;
                }
                c = shade(c, br, warm);
                if (flash) c = g_mix(c, b->tint ? C_RED : C_WHITE, 150);
                *dst = c;
            }
        }
    }
    // the screen goes red for a moment when you are hurt
    if (p->hurt_ms && now - p->hurt_ms < 220) g_shade(vx, vy, vw, vh, C_RED, 90 - (int)(now - p->hurt_ms) * 90 / 220);
    g_clip(0, 0, SCR_W, SCR_H);
}

bool r3d_animating(int pid)
{
    const Player *p = &W.pl[pid];
    uint32_t now = plat_ms();
    if (p->move_ms && now - p->move_ms < ANIM_MS + 20) return true;
    if (p->hurt_ms && now - p->hurt_ms < 240) return true;
    for (int i = 0; i < MAX_MON; i++) if (W.mon[i].race && W.mon[i].hit_ms && now - W.mon[i].hit_ms < 180) return true;
    return false;
}
