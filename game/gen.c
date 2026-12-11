// Level generation: the town (six shops and the stairs down) and the dungeon levels below it.
// Like Moria, a level is made new every time the party arrives; nothing is kept when you leave.
#include <stdlib.h>
#include <string.h>
#include "world.h"
#include "sprites.h"

World W;

// ---- random numbers (xorshift32; seeded per game, saved with it) ----------------------------------
uint32_t rnd32(void)
{
    uint32_t x = W.seed_rng ? W.seed_rng : 0x9E3779B9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    W.seed_rng = x;
    return x;
}
int rnd(int n) { return n <= 1 ? 0 : (int)(rnd32() % (uint32_t)n); }
int dice(int n, int s) { int t = 0; for (int i = 0; i < n; i++) t += 1 + rnd(s > 0 ? s : 1); return t; }

static void fill(int x0, int y0, int x1, int y1, int t)
{
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++)
            if (x >= 0 && y >= 0 && x < MAP_W && y < MAP_H) W.map[y][x] = (uint8_t)t;
}

static bool free_floor(int x, int y)
{
    if (x <= 0 || y <= 0 || x >= MAP_W - 1 || y >= MAP_H - 1) return false;
    int t = W.map[y][x];
    if (t != T_FLOOR && t != T_GRASS && t != T_ROAD) return false;
    for (int i = 0; i < MAX_MON; i++) if (W.mon[i].race && W.mon[i].x == x && W.mon[i].y == y) return false;
    for (int i = 0; i < MAX_PLAYERS; i++) if (W.pl[i].present && W.pl[i].x == x && W.pl[i].y == y) return false;
    return true;
}

static bool random_floor(int *ox, int *oy)
{
    for (int tries = 0; tries < 4000; tries++) {
        int x = 1 + rnd(MAP_W - 2), y = 1 + rnd(MAP_H - 2);
        if (free_floor(x, y)) { *ox = x; *oy = y; return true; }
    }
    return false;
}

// ---- items ------------------------------------------------------------------------------------------
Item make_item(int kind, int depth)
{
    Item it = {0};
    it.kind = (uint8_t)kind;
    it.num = 1;
    const ItemKind *k = &k_items[kind];
    switch (k->cls) {
    case IC_WEAPON: case IC_DIGGER:
        if (depth > 0 && rnd(100) < 10 + depth) {          // magic weapon
            it.tohit = (int8_t)(rnd(3 + depth / 3) + 1);
            it.todam = (int8_t)(rnd(3 + depth / 3) + 1);
            if (rnd(100) < 8) { it.tohit = -it.tohit; it.todam = -it.todam; }
        }
        break;
    case IC_BODY: case IC_SHIELD: case IC_HELM: case IC_GLOVES: case IC_BOOTS: case IC_CLOAK:
        if (depth > 0 && rnd(100) < 10 + depth) it.toac = (int8_t)(rnd(3 + depth / 4) + 1);
        break;
    case IC_LIGHT: it.pval = kind == 0 ? 0 : (k->ac >= 3 ? 7500 : 4000); break;
    case IC_WAND: it.pval = 4 + rnd(8); break;
    case IC_RING:
        if (k->effect == E_R_PROT) it.toac = (int8_t)(4 + rnd(4 + depth / 4));
        else if (k->effect == E_R_DAM) it.todam = (int8_t)(2 + rnd(3 + depth / 5));
        else if (k->effect == E_R_ACC) it.tohit = (int8_t)(3 + rnd(4 + depth / 4));
        break;
    case IC_FOOD: case IC_FLASK: case IC_POTION: case IC_SCROLL:
        if (rnd(4) == 0) it.num = (uint8_t)(1 + rnd(3));
        break;
    }
    return it;
}

static int pick_item_kind(int depth)
{
    for (int tries = 0; tries < 200; tries++) {
        int k = 2 + rnd(k_n_items - 2);
        int lv = k_items[k].level;
        if (lv > depth + 3 && rnd(6) != 0) continue;          // out of depth: rare
        if (lv > depth + 10) continue;
        if (k_items[k].cost == 0 && rnd(2)) continue;         // bad potions and scrolls: less often
        return k;
    }
    return 2;
}

static void place_item(int x, int y, Item it)
{
    for (int i = 0; i < MAX_FLOOR; i++)
        if (!W.floor[i].it.kind) { W.floor[i].it = it; W.floor[i].x = (uint8_t)x; W.floor[i].y = (uint8_t)y; return; }
}

static int kind_by_name(const char *n)
{
    for (int i = 0; i < k_n_items; i++) if (!strcmp(k_items[i].name, n)) return i;
    return 2;
}

static void place_gold(int x, int y, int depth)
{
    Item g = {0};
    g.kind = 1; g.num = 1;
    g.pval = dice(2, 8 + depth * 6) + depth * 4;
    place_item(x, y, g);
}

// ---- monsters -----------------------------------------------------------------------------------------
static bool unique_alive(int race)
{
    for (int i = 0; i < MAX_MON; i++) if (W.mon[i].race == race) return true;
    return false;
}

int gen_monster(int depth, int x, int y, bool asleep)
{
    int slot = -1;
    for (int i = 0; i < MAX_MON; i++) if (!W.mon[i].race) { slot = i; break; }
    if (slot < 0) return -1;
    int race = 0;
    for (int tries = 0; tries < 300 && !race; tries++) {
        int r = 1 + rnd(k_n_mon - 1);
        const MonRace *m = &k_mon[r];
        if (depth == 0) { if (!(m->flags & M_TOWN)) continue; }
        else {
            if (m->flags & M_TOWN) continue;
            if (m->flags & M_FINAL) continue;                 // the Balrog is placed by itself
            int lv = depth + (rnd(20) == 0 ? 5 + rnd(5) : 0); // now and then a monster from deeper down
            if (m->level > lv) continue;
            if (m->level < depth - 20 && rnd(3)) continue;    // keep the shallow ones out of the depths
            if (rnd(m->rarity) != 0) continue;
            if ((m->flags & M_UNIQUE) && (unique_alive(r) || W.balrog_dead)) continue;
        }
        race = r;
    }
    if (!race) return -1;
    Monster *mo = &W.mon[slot];
    memset(mo, 0, sizeof *mo);
    mo->race = (uint8_t)race;
    mo->x = mo->px = (uint8_t)x; mo->y = mo->py = (uint8_t)y;
    const MonRace *m = &k_mon[race];
    int hp = (m->flags & M_UNIQUE) ? m->hd * m->hs : dice(m->hd, m->hs);
    mo->hp = mo->maxhp = (int16_t)(hp > 32000 ? 32000 : hp);
    mo->sleep = asleep && m->sleep ? (uint8_t)(m->sleep / 2 + rnd(m->sleep + 1)) : 0;
    // friends
    if ((m->flags & M_GROUP) && depth > 0) {
        int n = 2 + rnd(4);
        for (int i = 0; i < n; i++) {
            int nx = x + rnd(5) - 2, ny = y + rnd(5) - 2;
            if (!free_floor(nx, ny)) continue;
            int s = -1;
            for (int j = 0; j < MAX_MON; j++) if (!W.mon[j].race) { s = j; break; }
            if (s < 0) break;
            W.mon[s] = *mo;
            W.mon[s].x = W.mon[s].px = (uint8_t)nx; W.mon[s].y = W.mon[s].py = (uint8_t)ny;
            int h = dice(m->hd, m->hs);
            W.mon[s].hp = W.mon[s].maxhp = (int16_t)(h > 32000 ? 32000 : h);
        }
    }
    return slot;
}

static void place_monster_kind(int race, int x, int y)
{
    for (int i = 0; i < MAX_MON; i++)
        if (!W.mon[i].race) {
            Monster *mo = &W.mon[i];
            memset(mo, 0, sizeof *mo);
            mo->race = (uint8_t)race;
            mo->x = mo->px = (uint8_t)x; mo->y = mo->py = (uint8_t)y;
            int hp = k_mon[race].hd * k_mon[race].hs;
            mo->hp = mo->maxhp = (int16_t)(hp > 32000 ? 32000 : hp);
            return;
        }
}

// ---- shops ----------------------------------------------------------------------------------------------
static const char *const shop_stock[6][16] = {
    {"Ration of Food", "Strip of Beef Jerky", "Pint of Fine Wine", "Wooden Torch", "Brass Lantern",
     "Flask of Oil", "Cloak", "Shovel", "Pick", "Scroll of Word of Recall", "Potion of Cure Light Wounds", 0},
    {"Soft Leather Armour", "Hard Leather Armour", "Leather Scale Mail", "Chain Mail", "Small Leather Shield",
     "Small Metal Shield", "Hard Leather Cap", "Metal Cap", "Iron Helm", "Leather Gloves", "Gauntlets",
     "Soft Leather Boots", "Hard Leather Boots", "Robe", 0},
    {"Dagger", "Main Gauche", "Rapier", "Short Sword", "Spear", "Cutlass", "Tulwar", "Broad Sword",
     "Long Sword", "Battle Axe", "Awl-Pike", "Bastard Sword", "Lance", 0},
    {"Mace", "War Hammer", "Morning Star", "Lead-Filled Mace", "Potion of Cure Light Wounds",
     "Potion of Cure Serious Wounds", "Scroll of Blessing", "Scroll of Word of Recall", "Robe", 0},
    {"Potion of Cure Light Wounds", "Potion of Cure Serious Wounds", "Potion of Cure Critical Wounds",
     "Potion of Speed", "Potion of Heroism", "Potion of Resist Heat", "Potion of Resist Cold",
     "Scroll of Phase Door", "Scroll of Word of Recall", "Scroll of Magic Mapping",
     "Scroll of Treasure Detection", "Scroll of Monster Detection", "Scroll of Light", "Scroll of Teleportation", 0},
    {"Wand of Magic Missile", "Wand of Stinking Cloud", "Wand of Lightning Bolts", "Ring of Protection",
     "Ring of Resist Fire", "Ring of Accuracy", "Ring of Damage", "Scroll of Enchant Weapon To-Hit",
     "Scroll of Enchant Weapon To-Dam", "Scroll of Enchant Armour", 0},
};

void gen_restock_shops(void)
{
    for (int s = 0; s < 6; s++) {
        Shop *sh = &W.shop[s];
        sh->n = 0;
        for (int i = 0; i < 16 && shop_stock[s][i]; i++)
            if (i < 4 || rnd(4) != 0) sh->kind[sh->n++] = (uint8_t)kind_by_name(shop_stock[s][i]);
    }
}

// ---- the town -------------------------------------------------------------------------------------------
static void gen_town(void)
{
    fill(0, 0, MAP_W - 1, MAP_H - 1, T_PERM);
    // a 40 x 24 town inside the wall, grass with roads
    const int X0 = 12, Y0 = 20, X1 = 51, Y1 = 43;
    fill(X0, Y0, X1, Y1, T_GRASS);
    for (int y = Y0; y <= Y1; y++) for (int x = X0; x <= X1; x++) W.flag[y][x] |= F_LIT | F_SEEN;
    fill(X0, 31, X1, 32, T_ROAD);
    fill(31, Y0, 32, Y1, T_ROAD);
    // six shops, three above the road and three below; each has a door facing the road
    static const int sx[3] = {15, 25, 36};
    for (int i = 0; i < 6; i++) {
        int bx = sx[i % 3] + rnd(3), by = i < 3 ? 22 + rnd(2) : 35 + rnd(2);
        int bw = 7, bh = 5;
        fill(bx, by, bx + bw - 1, by + bh - 1, T_HOUSE);
        int dx = bx + 2 + rnd(3);
        int dy = i < 3 ? by + bh - 1 : by;
        W.map[dy][dx] = (uint8_t)(T_SHOP1 + i);
        // a path from the door to the road
        int step = i < 3 ? 1 : -1;
        for (int y = dy + step; y >= Y0 && y <= Y1 && W.map[y][dx] == T_GRASS; y += step) W.map[y][dx] = T_ROAD;
    }
    // trees
    for (int n = 0; n < 26; n++) {
        int x = X0 + rnd(X1 - X0 + 1), y = Y0 + rnd(Y1 - Y0 + 1);
        if (W.map[y][x] == T_GRASS && W.map[y][x + 1] != T_HOUSE && W.map[y][x - 1] != T_HOUSE) W.map[y][x] = T_TREE;
    }
    // the stairs down, by the crossroads
    W.map[33][30] = T_STAIR_DN;
    for (int i = 0; i < 6; i++) {
        int x, y;
        if (random_floor(&x, &y)) gen_monster(0, x, y, true);
    }
}

// ---- dungeon levels ----------------------------------------------------------------------------------------
typedef struct { int x0, y0, x1, y1, cx, cy; } Room;

static void tunnel(int x0, int y0, int x1, int y1)
{
    int x = x0, y = y0;
    bool xfirst = rnd(2);
    int guard = 0;
    while ((x != x1 || y != y1) && guard++ < 400) {
        bool movex = (x != x1) && (y == y1 || (xfirst ^ (rnd(6) == 0)));
        if (movex) x += x1 > x ? 1 : -1; else y += y1 > y ? 1 : -1;
        if (x <= 0 || y <= 0 || x >= MAP_W - 1 || y >= MAP_H - 1) break;
        int t = W.map[y][x];
        if (t == T_GRANITE || t == T_MAGMA || t == T_QUARTZ || t == T_MAGMA_T || t == T_QUARTZ_T) {
            // a door where the tunnel meets a room
            bool room = (W.flag[y][x] & F_ROOM) != 0;
            W.map[y][x] = room ? (rnd(3) ? T_DOOR : T_OPEN) : T_FLOOR;
            W.flag[y][x] &= (uint8_t)~F_ROOM;
        }
    }
}

static void vein(int t, int treasure_t, int len)
{
    int x = 2 + rnd(MAP_W - 4), y = 2 + rnd(MAP_H - 4);
    int dx = rnd(3) - 1, dy = rnd(3) - 1;
    if (!dx && !dy) dx = 1;
    for (int i = 0; i < len; i++) {
        for (int k = 0; k < 3; k++) {
            int vx = x + rnd(3) - 1, vy = y + rnd(3) - 1;
            if (vx > 0 && vy > 0 && vx < MAP_W - 1 && vy < MAP_H - 1 && W.map[vy][vx] == T_GRANITE)
                W.map[vy][vx] = (uint8_t)(rnd(12) == 0 ? treasure_t : t);
        }
        x += dx; y += dy;
        if (rnd(4) == 0) { dx = rnd(3) - 1; dy = rnd(3) - 1; if (!dx && !dy) dy = 1; }
        if (x < 2 || y < 2 || x >= MAP_W - 2 || y >= MAP_H - 2) break;
    }
}

static void gen_dungeon(int depth)
{
    fill(0, 0, MAP_W - 1, MAP_H - 1, T_GRANITE);
    for (int i = 0; i < 3 + rnd(3); i++) vein(T_MAGMA, T_MAGMA_T, 30 + rnd(40));
    for (int i = 0; i < 2 + rnd(2); i++) vein(T_QUARTZ, T_QUARTZ_T, 20 + rnd(30));
    Room rooms[16];
    int nr = 0;
    for (int tries = 0; tries < 300 && nr < 14; tries++) {
        int w = 4 + rnd(9), h = 3 + rnd(6);
        int x0 = 2 + rnd(MAP_W - w - 4), y0 = 2 + rnd(MAP_H - h - 4);
        bool clash = false;
        for (int i = 0; i < nr && !clash; i++)
            if (x0 - 2 <= rooms[i].x1 && x0 + w + 1 >= rooms[i].x0 && y0 - 2 <= rooms[i].y1 && y0 + h + 1 >= rooms[i].y0) clash = true;
        if (clash) continue;
        Room *r = &rooms[nr++];
        r->x0 = x0; r->y0 = y0; r->x1 = x0 + w - 1; r->y1 = y0 + h - 1;
        r->cx = x0 + w / 2; r->cy = y0 + h / 2;
        bool lit = rnd(depth + 1) < 12;                 // deeper levels are darker, as in Moria
        for (int y = r->y0 - 1; y <= r->y1 + 1; y++)
            for (int x = r->x0 - 1; x <= r->x1 + 1; x++) {
                bool inside = x >= r->x0 && x <= r->x1 && y >= r->y0 && y <= r->y1;
                if (inside) W.map[y][x] = T_FLOOR; else W.map[y][x] = T_GRANITE;
                W.flag[y][x] |= F_ROOM | (lit ? F_LIT : 0);
            }
        // pillars in some big rooms
        if (w >= 8 && h >= 5 && rnd(3) == 0)
            for (int y = r->y0 + 1; y < r->y1; y += 2)
                for (int x = r->x0 + 1; x < r->x1; x += 3) W.map[y][x] = T_GRANITE;
    }
    for (int i = 1; i < nr; i++) tunnel(rooms[i - 1].cx, rooms[i - 1].cy, rooms[i].cx, rooms[i].cy);
    for (int i = 0; i < nr / 3; i++) { int a = rnd(nr), b = rnd(nr); if (a != b) tunnel(rooms[a].cx, rooms[a].cy, rooms[b].cx, rooms[b].cy); }
    // inner room cells are floor; clear F_ROOM from the walls left around rooms so later tunnels make doors
    for (int y = 0; y < MAP_H; y++)
        for (int x = 0; x < MAP_W; x++)
            if (x == 0 || y == 0 || x == MAP_W - 1 || y == MAP_H - 1) W.map[y][x] = T_PERM;
    // rubble in corridors now and then
    for (int n = 0; n < 4 + rnd(5); n++) {
        int x, y;
        if (random_floor(&x, &y) && !(W.flag[y][x] & F_ROOM)) W.map[y][x] = T_RUBBLE;
    }
    // stairs
    int ndown = depth < MAX_DEPTH ? 1 + rnd(2) : 0, nup = 1 + rnd(2);
    for (int i = 0; i < ndown + nup; i++) {
        int x, y;
        if (random_floor(&x, &y)) W.map[y][x] = i < ndown ? T_STAIR_DN : T_STAIR_UP;
    }
    // traps
    for (int n = 0; n < depth / 3 + rnd(4); n++) {
        int x, y;
        if (random_floor(&x, &y)) W.flag[y][x] |= F_TRAP;
    }
    // things on the floor
    for (int n = 0; n < 9 + rnd(6); n++) {
        int x, y;
        if (!random_floor(&x, &y)) break;
        if (rnd(3) == 0) place_gold(x, y, depth);
        else place_item(x, y, make_item(pick_item_kind(depth), depth));
    }
    // monsters, asleep at first
    int nm = 12 + depth / 3 + rnd(6);
    for (int n = 0; n < nm; n++) {
        int x, y;
        if (random_floor(&x, &y)) gen_monster(depth, x, y, true);
    }
    if (depth == MAX_DEPTH && !W.balrog_dead) {
        for (int r = 1; r < k_n_mon; r++)
            if (k_mon[r].flags & M_FINAL) {
                int x, y;
                if (random_floor(&x, &y)) place_monster_kind(r, x, y);
            }
    }
}

void gen_level(int depth)
{
    memset(W.map, 0, sizeof W.map);
    memset(W.flag, 0, sizeof W.flag);
    memset(W.mon, 0, sizeof W.mon);
    memset(W.floor, 0, sizeof W.floor);
    W.depth = depth;
    W.level_id++;
    W.map_ver++;
    if (depth == 0) { gen_town(); gen_restock_shops(); }
    else gen_dungeon(depth);
}

// Stand the party on (or next to) stairs: down=true means we came down, so stand near an up staircase.
void gen_place_party(bool down)
{
    int want = W.depth == 0 ? T_STAIR_DN : (down ? T_STAIR_UP : T_STAIR_DN);
    int sx = -1, sy = -1;
    for (int y = 0; y < MAP_H && sx < 0; y++)
        for (int x = 0; x < MAP_W; x++) if (W.map[y][x] == want) { sx = x; sy = y; break; }
    if (sx < 0) random_floor(&sx, &sy);
    for (int i = 0; i < MAX_PLAYERS; i++) {
        Player *p = &W.pl[i];
        if (!p->active || p->dead || !p->present) continue;
        p->present = false;                              // so free_floor ignores this player's old spot
        int bx = sx, by = sy;
        bool ok = free_floor(bx, by) || (W.map[by][bx] == want && !(i > 0));
        for (int r = 1; !ok && r < 6; r++)
            for (int dy = -r; dy <= r && !ok; dy++)
                for (int dx = -r; dx <= r && !ok; dx++)
                    if (free_floor(sx + dx, sy + dy) || W.map[sy + dy][sx + dx] == want) {
                        bool taken = false;
                        for (int j = 0; j < i; j++) if (W.pl[j].present && W.pl[j].x == sx + dx && W.pl[j].y == sy + dy) taken = true;
                        if (!taken) { bx = sx + dx; by = sy + dy; ok = true; }
                    }
        p->x = p->px = (uint8_t)bx; p->y = p->py = (uint8_t)by;
        // face an open direction
        static const int ddx[4] = {0, 1, 0, -1}, ddy[4] = {-1, 0, 1, 0};
        p->dir = 0;
        for (int d = 0; d < 4; d++) if (!t_wall(W.map[by + ddy[d]][bx + ddx[d]])) { p->dir = (uint8_t)d; break; }
        p->pdir = p->dir;
        p->present = true;
        // the monsters right next to the stairs get a moment to notice
        for (int m = 0; m < MAX_MON; m++)
            if (W.mon[m].race && abs(W.mon[m].x - bx) <= 1 && abs(W.mon[m].y - by) <= 1) W.mon[m].race = 0;
    }
}
