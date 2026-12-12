// MoriaDeck rules: moving, fighting, magic, items, shops, monsters and the turn clock.
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include "world.h"
#include "sprites.h"
#include "plat.h"

static const int DX[4] = {0, 1, 0, -1}, DY[4] = {-1, 0, 1, 0};
static int iabs(int v) { return v < 0 ? -v : v; }
static int imax(int a, int b) { return a > b ? a : b; }
static int imin(int a, int b) { return a < b ? a : b; }
static int dist(int x0, int y0, int x1, int y1) { return imax(iabs(x0 - x1), iabs(y0 - y1)); }

// ---- messages ---------------------------------------------------------------------------------------
static void msg_to(Player *p, const char *s)
{
    if (!p->active) return;
    snprintf(p->msg[p->msg_seq % MSG_N], MSG_LEN, "%s", s);
    p->msg_seq++;
}

void game_msg(int pid, const char *fmt, ...)
{
    char b[MSG_LEN];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    if (b[0] >= 'a' && b[0] <= 'z') b[0] = (char)(b[0] - 32);
    if (pid < 0) { for (int i = 0; i < MAX_PLAYERS; i++) if (W.pl[i].active && W.pl[i].present) msg_to(&W.pl[i], b); }
    else msg_to(&W.pl[pid], b);
}

static const char *mname(const Monster *m) { return k_mon[m->race].name; }
static const char *the(const Monster *m, char *b, int n)
{
    if (k_mon[m->race].flags & M_UNIQUE) snprintf(b, n, "%s", mname(m));
    else snprintf(b, n, "the %s", mname(m));
    return b;
}

// ---- stats ----------------------------------------------------------------------------------------------
int stat_bonus_hit(int s) { return s <= 5 ? -3 : s <= 7 ? -2 : s <= 9 ? -1 : s <= 14 ? 0 : s <= 16 ? 1 : s <= 17 ? 2 : s <= 18 ? 3 : s <= 20 ? 4 : 5; }
int stat_bonus_dam(int s) { return s <= 5 ? -2 : s <= 7 ? -1 : s <= 15 ? 0 : s <= 16 ? 1 : s <= 17 ? 2 : s <= 18 ? 3 : s <= 20 ? 5 : 7; }
static int con_hp(int s) { return s <= 6 ? -1 : s <= 15 ? 0 : s <= 17 ? 1 : s <= 19 ? 2 : 3; }
const char *stat_str(int v, char *b) { sprintf(b, "%d", v); return b; }

static int ring_eff(const Player *p, int e) { return p->eq[EQ_RING].kind && k_items[p->eq[EQ_RING].kind].effect == e; }

int player_ac(const Player *p)
{
    int ac = 0;
    for (int i = 0; i < EQ_MAX; i++) {
        const Item *it = &p->eq[i];
        if (!it->kind) continue;
        int c = k_items[it->kind].cls;
        if (c != IC_LIGHT && c != IC_WEAPON && c != IC_DIGGER) ac += k_items[it->kind].ac;
        ac += it->toac;
    }
    ac += stat_bonus_hit(p->stat[ST_DEX]) * 2;
    if (p->blessed) ac += 5;
    return ac < 0 ? 0 : ac;
}

int player_light(const Player *p)
{
    const Item *l = &p->eq[EQ_LIGHT];
    if (!l->kind || l->pval <= 0) return 0;
    return k_items[l->kind].ac;
}

int player_blows(const Player *p)
{
    const Item *w = &p->eq[EQ_WEAPON];
    int wt = w->kind ? k_items[w->kind].weight : 0;
    int b = 1;
    if (p->stat[ST_STR] >= 16 && p->stat[ST_DEX] >= 15) b = 2;
    if (p->lvl >= 20 && k_classes[p->cls].bth >= 56 && p->stat[ST_DEX] >= 18) b = 3;
    if (wt >= 200 && p->stat[ST_STR] < 17) b = 1;
    return b;
}

int exp_needed(const Player *p)
{
    int f = k_races[p->race].expfact + k_classes[p->cls].expfact;
    int l = p->lvl - 1;
    if (l > 49) l = 49;
    return (int)((int64_t)k_exp_table[l] * f / 100);
}

static void calc_mana(Player *p)
{
    int magic = k_classes[p->cls].magic;
    if (magic == MAGIC_NONE) { p->mmp = p->cmp = 0; return; }
    int s = magic == MAGIC_ARCANE ? p->stat[ST_INT] : p->stat[ST_WIS];
    int first = 99;
    for (int i = 0; i < k_n_spells; i++) if (k_spells[i].magic == magic && k_spells[i].level[p->cls] < first) first = k_spells[i].level[p->cls];
    int lv = p->lvl - first + 1;
    int m = lv <= 0 ? 0 : lv * (2 + imax(0, stat_bonus_hit(s) + 1)) / 2 + 1;
    p->mmp = (int16_t)m;
    if (p->cmp > m) p->cmp = (int16_t)m;
}

int player_spell_ok(const Player *p, int sp)
{
    if (sp < 0 || sp >= k_n_spells) return 0;
    const Spell *s = &k_spells[sp];
    return s->magic == k_classes[p->cls].magic && s->level[p->cls] <= p->lvl;
}

// ---- items -----------------------------------------------------------------------------------------------
const char *item_name(const Item *it, char *b, int n)
{
    const ItemKind *k = &k_items[it->kind];
    char x[48] = "";
    switch (k->cls) {
    case IC_GOLD: snprintf(b, n, "%ld gold pieces", (long)it->pval); return b;
    case IC_WEAPON: case IC_DIGGER:
        if (it->tohit || it->todam) snprintf(x, sizeof x, " (%dd%d) (%+d,%+d)", k->dd, k->ds, it->tohit, it->todam);
        else snprintf(x, sizeof x, " (%dd%d)", k->dd, k->ds);
        break;
    case IC_BODY: case IC_SHIELD: case IC_HELM: case IC_GLOVES: case IC_BOOTS: case IC_CLOAK:
        if (it->toac) snprintf(x, sizeof x, " [%d,%+d]", k->ac, it->toac); else snprintf(x, sizeof x, " [%d]", k->ac);
        break;
    case IC_LIGHT: snprintf(x, sizeof x, " (%ld turns)", (long)it->pval); break;
    case IC_WAND: snprintf(x, sizeof x, " (%ld charges)", (long)it->pval); break;
    case IC_RING:
        if (it->toac) snprintf(x, sizeof x, " [%+d]", it->toac);
        else if (it->tohit) snprintf(x, sizeof x, " (%+d)", it->tohit);
        else if (it->todam) snprintf(x, sizeof x, " (%+d)", it->todam);
        break;
    }
    if (it->num > 1) snprintf(b, n, "%d x %s%s", it->num, k->name, x);
    else snprintf(b, n, "%s%s", k->name, x);
    return b;
}

int item_price(const Item *it, bool selling)
{
    const ItemKind *k = &k_items[it->kind];
    if (!k->cost) return 0;
    int v = k->cost + (it->tohit + it->todam + it->toac) * 100;
    if (k->cls == IC_WAND) v = v * (int)(it->pval + 2) / 10;
    if (k->cls == IC_LIGHT && it->pval <= 0) v = 0;
    if (v < 1) v = selling ? 0 : 1;
    return selling ? v / 2 : v;
}

static bool stackable(const Item *a, const Item *b)
{
    int c = k_items[a->kind].cls;
    return a->kind == b->kind && (c == IC_POTION || c == IC_SCROLL || c == IC_FOOD || c == IC_FLASK ||
           (c == IC_LIGHT && a->pval == b->pval));
}

static bool give(Player *p, Item it)
{
    for (int i = 0; i < INV_MAX; i++)
        if (p->inv[i].kind && stackable(&p->inv[i], &it) && p->inv[i].num + it.num <= 99) { p->inv[i].num += it.num; return true; }
    for (int i = 0; i < INV_MAX; i++)
        if (!p->inv[i].kind) { p->inv[i] = it; return true; }
    return false;
}

static void inv_use_one(Player *p, int i)
{
    if (--p->inv[i].num == 0) {
        memmove(&p->inv[i], &p->inv[i + 1], sizeof(Item) * (INV_MAX - i - 1));
        memset(&p->inv[INV_MAX - 1], 0, sizeof(Item));
    }
}

static void drop_at(int x, int y, Item it)
{
    for (int i = 0; i < MAX_FLOOR; i++)
        if (!W.floor[i].it.kind) { W.floor[i].it = it; W.floor[i].x = (uint8_t)x; W.floor[i].y = (uint8_t)y; return; }
}

static int eq_slot(int cls)
{
    switch (cls) {
    case IC_WEAPON: case IC_DIGGER: return EQ_WEAPON;
    case IC_BODY: return EQ_BODY;
    case IC_SHIELD: return EQ_SHIELD;
    case IC_HELM: return EQ_HELM;
    case IC_GLOVES: return EQ_GLOVES;
    case IC_BOOTS: return EQ_BOOTS;
    case IC_CLOAK: return EQ_CLOAK;
    case IC_LIGHT: return EQ_LIGHT;
    case IC_RING: return EQ_RING;
    }
    return -1;
}

// ---- seeing ------------------------------------------------------------------------------------------------
bool can_see_cell(int x0, int y0, int x1, int y1)
{
    int dx = iabs(x1 - x0), dy = -iabs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, e = dx + dy;
    int x = x0, y = y0;
    for (int guard = 0; guard < 128; guard++) {
        if (x == x1 && y == y1) return true;
        if ((x != x0 || y != y0) && t_wall(W.map[y][x])) return false;
        int e2 = 2 * e;
        if (e2 >= dy) { e += dy; x += sx; }
        if (e2 <= dx) { e += dx; y += sy; }
    }
    return false;
}

bool cell_lit_for(int pid, int x, int y)
{
    (void)pid;
    if (W.flag[y][x] & F_LIT) return true;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        const Player *q = &W.pl[i];
        if (!q->present || q->dead) continue;
        int r = player_light(q);
        if (r > 0 && dist(q->x, q->y, x, y) <= r) return true;
    }
    return false;
}

int mon_visible(int pid, const Monster *m)
{
    const Player *p = &W.pl[pid];
    if (!m->race || !p->present) return 0;
    if (m->detect_until > 0 && m->detect_until >= W.turn) return 2;   // detected: shown on the map
    if (p->blind) return 0;
    if (dist(p->x, p->y, m->x, m->y) > 20) return 0;
    if (!cell_lit_for(pid, m->x, m->y)) return 0;
    return can_see_cell(p->x, p->y, m->x, m->y) ? 1 : 0;
}

static void mark_seen(void)
{
    for (int i = 0; i < MAX_PLAYERS; i++) {
        Player *p = &W.pl[i];
        if (!p->present || p->dead || p->blind) continue;
        int r = 12;
        for (int y = imax(0, p->y - r); y <= imin(MAP_H - 1, p->y + r); y++)
            for (int x = imax(0, p->x - r); x <= imin(MAP_W - 1, p->x + r); x++) {
                if (W.flag[y][x] & F_SEEN) continue;
                bool lit = (W.flag[y][x] & F_LIT) || dist(p->x, p->y, x, y) <= imax(1, player_light(p));
                if (!lit) continue;
                if (can_see_cell(p->x, p->y, x, y)) { W.flag[y][x] |= F_SEEN; W.map_ver++; }
            }
    }
}

// ---- monsters ------------------------------------------------------------------------------------------------
static Monster *mon_at(int x, int y)
{
    for (int i = 0; i < MAX_MON; i++) if (W.mon[i].race && W.mon[i].x == x && W.mon[i].y == y) return &W.mon[i];
    return NULL;
}
static Player *pl_at(int x, int y)
{
    for (int i = 0; i < MAX_PLAYERS; i++) if (W.pl[i].present && !W.pl[i].dead && W.pl[i].x == x && W.pl[i].y == y) return &W.pl[i];
    return NULL;
}
static int pid_of(const Player *p) { return (int)(p - W.pl); }

static void check_level(Player *p)
{
    while (p->lvl < 50 && p->exp >= exp_needed(p)) {
        p->lvl++;
        int hd = k_races[p->race].hitdie + k_classes[p->cls].hitdie;
        int gain = imax(1, dice(1, hd) + con_hp(p->stat[ST_CON]));
        p->mhp += (int16_t)gain;
        p->chp += (int16_t)gain;
        calc_mana(p);
        game_msg(pid_of(p), "Welcome to level %d.", p->lvl);
        plat_sound(SND_LEVEL);
        for (int s = 0; s < k_n_spells; s++)
            if (k_spells[s].magic == k_classes[p->cls].magic && k_spells[s].level[p->cls] == p->lvl)
                game_msg(pid_of(p), "You can now cast %s.", k_spells[s].name);
    }
    if (p->lvl > p->max_lvl) p->max_lvl = p->lvl;
    if (p->exp > p->max_exp) p->max_exp = p->exp;
}

static void mon_drop(Monster *m)
{
    const MonRace *r = &k_mon[m->race];
    int n = (r->flags & M_UNIQUE) ? 2 : (rnd(100) < 40 ? 1 : 0);
    if (r->flags & M_DRAGON) n++;
    int depth = imax(W.depth, r->level);
    for (int i = 0; i < n; i++) {
        if ((r->flags & M_GOLD) && (!(r->flags & M_ITEM) || rnd(2))) {
            Item g = {0}; g.kind = 1; g.num = 1; g.pval = dice(2, 8 + depth * 6) + depth * 5;
            drop_at(m->x, m->y, g);
        } else if (r->flags & M_ITEM) {
            int k;
            for (int t = 0; t < 50; t++) {
                k = 2 + rnd(k_n_items - 2);
                if (k_items[k].level <= depth + 5 && k_items[k].cost) break;
            }
            drop_at(m->x, m->y, make_item(k, depth + 5));
        }
    }
}

static void kill_mon(Player *by, Monster *m)
{
    char b[64];
    const MonRace *r = &k_mon[m->race];
    if (by) {
        game_msg(pid_of(by), "You have %s %s.", (r->flags & (M_UNDEAD | M_NEVER_MOVE)) ? "destroyed" : "slain", the(m, b, sizeof b));
        int32_t xp = (int32_t)((int64_t)r->exp * r->level / imax(1, by->lvl));
        if (xp < 1 && r->exp) xp = 1;
        by->exp += xp;
        // the rest of the party learns a little too
        for (int i = 0; i < MAX_PLAYERS; i++) {
            Player *q = &W.pl[i];
            if (q != by && q->present && !q->dead) { q->exp += xp / 3; check_level(q); }
        }
        check_level(by);
    }
    if (r->flags & M_FINAL) {
        W.balrog_dead = true;
        game_msg(-1, "*** The Balrog of Moria is dead! ***");
        for (int i = 0; i < MAX_PLAYERS; i++) if (W.pl[i].present && !W.pl[i].dead) W.pl[i].winner = true;
        plat_sound(SND_WIN);
    }
    mon_drop(m);
    m->race = 0;
}

static void hurt_mon(Player *by, Monster *m, int dam, const char *how)
{
    char b[64];
    m->hp -= (int16_t)imin(dam, 32000);
    m->sleep = 0;
    m->hit_ms = W.now_ms;
    if (m->hp < 0) { kill_mon(by, m); return; }
    if (how && by) game_msg(pid_of(by), "%s %s.", the(m, b, sizeof b), how);
    if (!(k_mon[m->race].flags & (M_UNDEAD | M_FINAL | M_NEVER_MOVE)) && m->hp < m->maxhp / 8 && rnd(3) == 0) {
        m->afraid = (uint8_t)(10 + rnd(10));
        if (by) game_msg(pid_of(by), "%s flees in terror!", the(m, b, sizeof b));
    }
}

// ---- player harm ---------------------------------------------------------------------------------------------
static void hurt_player(Player *p, int dam, const char *by)
{
    if (p->dead || dam <= 0) return;
    p->chp -= (int16_t)imin(dam, 32000);
    p->hurt_ms = W.now_ms;
    p->resting = p->digging = false;
    plat_sound(SND_HURT);
    if (p->chp < 0) {
        p->dead = true;
        snprintf(p->killed_by, sizeof p->killed_by, "%s", by);
        game_msg(pid_of(p), "You die.");
        game_msg(-1, "%s was killed by %s.", p->name, by);
        plat_sound(SND_DIE);
    } else if (p->chp < p->mhp / 5) {
        game_msg(pid_of(p), "*** LOW HITPOINT WARNING! ***");
    }
}

static int resist(const Player *p, int elem, int dam)
{
    if (elem == 1 && (p->rfire || ring_eff(p, E_R_FIRE))) return dam / 3;
    if (elem == 2 && p->rcold) return dam / 3;
    return dam;
}

static void teleport_player(Player *p, int range)
{
    for (int t = 0; t < 500; t++) {
        int x = p->x + rnd(range * 2 + 1) - range, y = p->y + rnd(range * 2 + 1) - range;
        if (x <= 0 || y <= 0 || x >= MAP_W - 1 || y >= MAP_H - 1) continue;
        if (t_wall(W.map[y][x]) || mon_at(x, y) || pl_at(x, y)) continue;
        if (dist(p->x, p->y, x, y) < range / 3) continue;
        p->x = p->px = (uint8_t)x; p->y = p->py = (uint8_t)y;
        return;
    }
}

// ---- melee ---------------------------------------------------------------------------------------------------------
static void player_attack(Player *p, Monster *m)
{
    char b[64];
    const Item *w = &p->eq[EQ_WEAPON];
    const MonRace *r = &k_mon[m->race];
    int skill = k_classes[p->cls].bth + k_races[p->race].bth + p->lvl * k_classes[p->cls].bth_lvl / 10 +
                (w->tohit + stat_bonus_hit(p->stat[ST_DEX]) + (p->blessed ? 5 : 0) + (p->hero ? 12 : 0)) * 3;
    if (ring_eff(p, E_R_ACC)) skill += p->eq[EQ_RING].tohit * 3;
    if (m->sleep) skill += 20;
    int blows = player_blows(p);
    for (int i = 0; i < blows && m->race; i++) {
        if (rnd(100) >= 95 || (rnd(100) >= 5 && rnd(imax(1, skill)) <= r->ac * 3 / 4)) {
            game_msg(pid_of(p), "You miss %s.", the(m, b, sizeof b));
            plat_sound(SND_MISS);
            continue;
        }
        int dam = w->kind ? dice(k_items[w->kind].dd, k_items[w->kind].ds) : dice(1, 2);
        int wt = w->kind ? k_items[w->kind].weight : 10;
        if (rnd(5000) < wt + 5 * w->tohit + 3 * p->lvl) {
            dam *= 2 + (rnd(3) == 0);
            game_msg(pid_of(p), "It was a great hit!");
        }
        dam += w->todam + stat_bonus_dam(p->stat[ST_STR]);
        if (ring_eff(p, E_R_DAM)) dam += p->eq[EQ_RING].todam;
        if (dam < 1) dam = 1;
        plat_sound(SND_HIT);
        game_msg(pid_of(p), "You hit %s.", the(m, b, sizeof b));
        hurt_mon(p, m, dam, NULL);
    }
}

static void mon_attack(Monster *m, Player *p)
{
    char b[64], bb[64];
    const MonRace *r = &k_mon[m->race];
    int pid = pid_of(p);
    the(m, b, sizeof b);
    for (int i = 0; i < 3 && m->race && !p->dead; i++) {
        const Attack *a = &r->att[i];
        if (!a->type) break;
        int power = 60 + r->level * 3;
        int ac = player_ac(p);
        if (rnd(100) >= 5 && (rnd(100) < 5 || rnd(power) <= ac * 3 / 4)) {
            game_msg(pid, "%s misses you.", b);
            continue;
        }
        int dam = dice(a->dn, a->ds);
        const char *verb = "hits";
        switch (a->type) {
        case A_BITE: verb = "bites"; break;
        case A_CLAW: verb = "claws"; break;
        case A_STING: verb = "stings"; break;
        case A_TOUCH: verb = "touches"; break;
        }
        if (a->type <= A_TOUCH) dam -= dam * imin(ac, 240) / 400;
        snprintf(bb, sizeof bb, "%s", r->name);
        switch (a->type) {
        case A_POISON:
            game_msg(pid, "%s bites you. You feel very sick.", b);
            p->poisoned += (int16_t)(dam + rnd(dam + 1) + 2);
            break;
        case A_PARALYZE:
            if (ring_eff(p, E_R_FREE) || rnd(100) < p->lvl + 5) game_msg(pid, "%s gazes at you, but you resist.", b);
            else if (!p->paralyzed) { game_msg(pid, "%s gazes at you. You are paralysed!", b); p->paralyzed = (int16_t)(3 + rnd(4)); }
            break;
        case A_CONFUSE: game_msg(pid, "%s releases spores. You feel confused.", b); p->confused += (int16_t)(3 + rnd(4)); break;
        case A_BLIND: game_msg(pid, "%s gazes at you. You are blind!", b); p->blind += (int16_t)(4 + rnd(4)); break;
        case A_FIRE: dam = resist(p, 1, dam); game_msg(pid, "%s burns you.", b); break;
        case A_COLD: dam = resist(p, 2, dam); game_msg(pid, "%s freezes you.", b); break;
        case A_ACID: game_msg(pid, "%s covers you with acid.", b); break;
        case A_ELEC: game_msg(pid, "%s shocks you.", b); break;
        case A_DRAIN_STR:
            game_msg(pid, "%s touches you. You feel weaker.", b);
            if (p->stat[ST_STR] > 3) p->stat[ST_STR]--;
            break;
        case A_EXP:
            game_msg(pid, "%s touches you. You feel your life draining away!", b);
            p->exp -= imin(p->exp, dam * 10 + p->exp / 50);
            break;
        case A_EAT_GOLD: {
            if (p->gold <= 0 || rnd(100) < p->stat[ST_DEX] * 2) { game_msg(pid, "%s tries to steal your gold, but you grab hold of your purse.", b); dam = 0; break; }
            int32_t take = imax(1, (int)(p->gold / 10 + rnd(25)));
            if (take > p->gold) take = p->gold;
            p->gold -= take;
            game_msg(pid, "Your purse feels lighter. %s vanishes!", b);
            m->race = 0;
            return;
        }
        default: game_msg(pid, "%s %s you.", b, verb); break;
        }
        hurt_player(p, dam, bb);
    }
}

// ---- spells, wands and breath -----------------------------------------------------------------------------------
// Bolts and balls fly in the direction the caster faces, to the first monster or wall.
static Monster *first_in_line(const Player *p, int *ex, int *ey)
{
    int x = p->x, y = p->y;
    for (int i = 0; i < 18; i++) {
        int nx = x + DX[p->dir], ny = y + DY[p->dir];
        if (t_wall(W.map[ny][nx])) break;
        x = nx; y = ny;
        Monster *m = mon_at(x, y);
        if (m) { *ex = x; *ey = y; return m; }
    }
    *ex = x; *ey = y;
    return NULL;
}

static bool elem_hurts(const Monster *m, int elem)
{
    uint16_t f = k_mon[m->race].flags;
    if (elem == 6) return (f & M_UNDEAD) != 0;
    if (elem == 7) return (f & M_EVIL) != 0;
    return true;
}

static void fire_bolt(Player *p, int dam, int elem, bool ball, const char *what)
{
    int ex, ey;
    Monster *m = first_in_line(p, &ex, &ey);
    plat_sound(SND_SPELL);
    if (!ball) {
        if (!m) { game_msg(pid_of(p), "The %s hits nothing.", what); return; }
        if (elem == 5 && (k_mon[m->race].flags & M_EVIL)) dam *= 2;
        hurt_mon(p, m, dam, "is hit");
        return;
    }
    int hits = 0;
    for (int i = 0; i < MAX_MON; i++) {
        Monster *t = &W.mon[i];
        if (!t->race || dist(t->x, t->y, ex, ey) > 1) continue;
        int d = (t->x == ex && t->y == ey) ? dam : dam / 2;
        if (elem == 5 && (k_mon[t->race].flags & M_EVIL)) d *= 2;
        hits++;
        hurt_mon(p, t, d, "is caught in the blast");
    }
    if (!hits) game_msg(pid_of(p), "The %s explodes harmlessly.", what);
}

static void light_room(Player *p)
{
    if (W.flag[p->y][p->x] & F_ROOM) {
        // flood the room
        static uint8_t qx[MAP_W * MAP_H], qy[MAP_W * MAP_H];
        int h = 0, t = 0;
        qx[t] = p->x; qy[t++] = p->y;
        W.flag[p->y][p->x] |= F_LIT;
        while (h < t) {
            int x = qx[h], y = qy[h++];
            for (int dy = -1; dy <= 1; dy++)
                for (int dx = -1; dx <= 1; dx++) {
                    int nx = x + dx, ny = y + dy;
                    if (nx < 0 || ny < 0 || nx >= MAP_W || ny >= MAP_H) continue;
                    if (!(W.flag[ny][nx] & F_ROOM) || (W.flag[ny][nx] & F_LIT)) continue;
                    W.flag[ny][nx] |= F_LIT;
                    if (!t_wall(W.map[ny][nx]) && t < MAP_W * MAP_H) { qx[t] = (uint8_t)nx; qy[t++] = (uint8_t)ny; }
                }
        }
    } else {
        for (int y = p->y - 2; y <= p->y + 2; y++)
            for (int x = p->x - 2; x <= p->x + 2; x++)
                if (x >= 0 && y >= 0 && x < MAP_W && y < MAP_H) W.flag[y][x] |= F_LIT;
    }
    W.map_ver++;
    game_msg(pid_of(p), "You are surrounded by a white light.");
}

static void map_area(Player *p, int r)
{
    for (int y = imax(0, p->y - r); y <= imin(MAP_H - 1, p->y + r); y++)
        for (int x = imax(0, p->x - r); x <= imin(MAP_W - 1, p->x + r); x++) {
            bool show = !t_wall(W.map[y][x]) || W.map[y][x] == T_DOOR || t_treasure(W.map[y][x]);
            for (int d = 0; d < 4 && !show; d++) {
                int nx = x + DX[d], ny = y + DY[d];
                if (nx >= 0 && ny >= 0 && nx < MAP_W && ny < MAP_H && !t_wall(W.map[ny][nx])) show = true;
            }
            if (show) W.flag[y][x] |= F_SEEN;
        }
    W.map_ver++;
}

static void detect_monsters(Player *p, bool evil_only)
{
    int n = 0;
    for (int i = 0; i < MAX_MON; i++) {
        Monster *m = &W.mon[i];
        if (!m->race || dist(m->x, m->y, p->x, p->y) > 30) continue;
        if (evil_only && !(k_mon[m->race].flags & M_EVIL)) continue;
        m->detect_until = W.turn + 2;
        n++;
    }
    game_msg(pid_of(p), n ? "You sense the presence of monsters!" : "You sense no monsters.");
}

static void dispel(Player *p, int dam, int elem)
{
    int n = 0;
    for (int i = 0; i < MAX_MON; i++) {
        Monster *m = &W.mon[i];
        if (!m->race || !mon_visible(pid_of(p), m) || !elem_hurts(m, elem)) continue;
        n++;
        hurt_mon(p, m, dam, "shudders");
    }
    if (!n) game_msg(pid_of(p), "Nothing happens.");
}

static void cure(Player *p, int hp, bool cut)
{
    p->chp = (int16_t)imin(p->mhp, p->chp + hp);
    if (cut) { p->blind = 0; p->confused = 0; }
    game_msg(pid_of(p), "You feel better.");
}

// Party travel: stairs, recall, trap doors.
static void party_go(int depth, bool down)
{
    if (W.pending_depth >= 0) return;
    if (depth < 0) depth = 0;
    if (depth > MAX_DEPTH) depth = MAX_DEPTH;
    W.pending_depth = depth;
    W.pending_down = down;
}

static void do_effect(Player *p, int eff, const Item *it)
{
    int pid = pid_of(p);
    switch (eff) {
    case E_CLW: cure(p, dice(2, 8) + 10, false); break;
    case E_CSW: cure(p, dice(4, 8) + 15, true); break;
    case E_CCW: cure(p, dice(6, 8) + 30, true); p->poisoned = 0; break;
    case E_HEAL: cure(p, 300, true); p->poisoned = 0; break;
    case E_MANA: p->cmp = p->mmp; game_msg(pid, "Your feel your head clear."); break;
    case E_SPEED: p->fast += (int16_t)(20 + rnd(20)); game_msg(pid, "You feel yourself moving faster!"); break;
    case E_HERO: p->hero += (int16_t)(25 + rnd(25)); p->chp = (int16_t)imin(p->mhp, p->chp + 10); game_msg(pid, "You feel like a hero!"); break;
    case E_RES_FIRE: p->rfire += (int16_t)(20 + rnd(20)); game_msg(pid, "You feel safe from flame."); break;
    case E_RES_COLD: p->rcold += (int16_t)(20 + rnd(20)); game_msg(pid, "You feel safe from cold."); break;
    case E_RESTORE: for (int s = 0; s < ST_N; s++) p->stat[s] = p->stat_max[s]; game_msg(pid, "You feel your abilities return."); break;
    case E_GAIN_STR: case E_GAIN_INT: case E_GAIN_WIS: case E_GAIN_DEX: case E_GAIN_CON: {
        int s = eff - E_GAIN_STR;
        if (p->stat_max[s] < 25) p->stat_max[s]++;
        p->stat[s] = p->stat_max[s];
        game_msg(pid, "You feel your %s rise!", k_stat_names[s]);
        calc_mana(p);
        break;
    }
    case E_GAIN_EXP: p->exp += imax(1000, p->exp / 2); game_msg(pid, "You feel more experienced."); check_level(p); break;
    case E_POISON: game_msg(pid, "You feel very sick."); p->poisoned += (int16_t)(10 + rnd(10)); break;
    case E_CONFUSE: game_msg(pid, "Hey! This is good stuff! * Hick! *"); p->confused += (int16_t)(10 + rnd(10)); break;
    case E_SLEEP:
        if (ring_eff(p, E_R_FREE)) game_msg(pid, "You stay awake.");
        else { game_msg(pid, "You fall asleep."); p->paralyzed += (int16_t)(4 + rnd(4)); }
        break;
    case E_PHASE: teleport_player(p, 10); game_msg(pid, "You feel yourself yanked sideways."); break;
    case E_TELEPORT: teleport_player(p, 40); game_msg(pid, "You feel yourself yanked away."); break;
    case E_RECALL:
        if (p->recall) { p->recall = 0; game_msg(pid, "A tension leaves the air around you."); }
        else { p->recall = (int16_t)(15 + rnd(20)); game_msg(pid, "The air about you becomes charged..."); }
        break;
    case E_MAPPING: map_area(p, 30); game_msg(pid, "You sense your surroundings."); break;
    case E_DET_GOLD: {
        int n = 0;
        for (int y = 0; y < MAP_H; y++) for (int x = 0; x < MAP_W; x++)
            if (t_treasure(W.map[y][x]) && dist(x, y, p->x, p->y) <= 30) { W.flag[y][x] |= F_SEEN; n++; }
        for (int i = 0; i < MAX_FLOOR; i++)
            if (W.floor[i].it.kind == 1 && dist(W.floor[i].x, W.floor[i].y, p->x, p->y) <= 30) { W.flag[W.floor[i].y][W.floor[i].x] |= F_SEEN; n++; }
        W.map_ver++;
        game_msg(pid, n ? "You sense the presence of treasure!" : "You sense no treasure.");
        break;
    }
    case E_DET_MON: detect_monsters(p, false); break;
    case E_LIGHT: light_room(p); break;
    case E_ENCH_HIT: case E_ENCH_DAM: {
        Item *w = &p->eq[EQ_WEAPON];
        if (!w->kind) { game_msg(pid, "You feel a strange tingle, then nothing."); break; }
        int8_t *v = eff == E_ENCH_HIT ? &w->tohit : &w->todam;
        if (*v < 10 || rnd(*v) == 0) { (*v)++; game_msg(pid, "Your weapon glows faintly!"); }
        else game_msg(pid, "The enchantment fails.");
        break;
    }
    case E_ENCH_AC: {
        int slots[6] = {EQ_BODY, EQ_SHIELD, EQ_HELM, EQ_GLOVES, EQ_BOOTS, EQ_CLOAK}, n = 0, pick = -1;
        for (int i = 0; i < 6; i++) if (p->eq[slots[i]].kind && rnd(++n) == 0) pick = slots[i];
        if (pick < 0) { game_msg(pid, "You feel a strange tingle, then nothing."); break; }
        if (p->eq[pick].toac < 10 || rnd(p->eq[pick].toac) == 0) { p->eq[pick].toac++; game_msg(pid, "Your armour glows faintly!"); }
        else game_msg(pid, "The enchantment fails.");
        break;
    }
    case E_BLESS: p->blessed += (int16_t)(12 + rnd(12)); game_msg(pid, "You feel righteous!"); break;
    case E_AGGRAVATE:
        for (int i = 0; i < MAX_MON; i++) W.mon[i].sleep = 0;
        game_msg(pid, "There is a high pitched humming noise.");
        break;
    case E_DESTRUCT:
        for (int y = imax(1, p->y - 15); y <= imin(MAP_H - 2, p->y + 15); y++)
            for (int x = imax(1, p->x - 15); x <= imin(MAP_W - 2, p->x + 15); x++) {
                if (dist(x, y, p->x, p->y) <= 1) continue;
                if (W.map[y][x] == T_PERM || W.map[y][x] == T_STAIR_DN || W.map[y][x] == T_STAIR_UP) continue;
                Monster *m = mon_at(x, y);
                if (m && !(k_mon[m->race].flags & M_FINAL)) m->race = 0;
                if (pl_at(x, y)) continue;
                int r = rnd(100);
                W.map[y][x] = (uint8_t)(r < 20 ? T_GRANITE : r < 40 ? T_MAGMA : r < 50 ? T_QUARTZ : T_FLOOR);
                W.flag[y][x] &= (uint8_t)~(F_SEEN | F_LIT);
            }
        W.map_ver++;
        game_msg(pid, "There is a searing blast of light!");
        p->blind += (int16_t)(10 + rnd(10));
        break;
    case E_FOOD: {
        int k = it ? it->kind : 0;
        const char *n = k ? k_items[k].name : "";
        int f = !strcmp(n, "Ration of Food") ? 5000 : !strcmp(n, "Elvish Waybread") ? 7500 : !strcmp(n, "Slime Mold") ? 2500 :
                !strcmp(n, "Pint of Fine Wine") ? 400 : 1500;
        p->food = (int16_t)imin(15000, imax(0, p->food) + f);
        if (!strcmp(n, "Elvish Waybread")) { p->poisoned = 0; cure(p, dice(4, 8), false); }
        else if (!strcmp(n, "Pint of Fine Wine")) cure(p, dice(2, 4), false);
        game_msg(pid, "That tastes good.");
        break;
    }
    }
}

static void cast(Player *p, int sp)
{
    int pid = pid_of(p);
    if (k_classes[p->cls].magic == MAGIC_NONE) { game_msg(pid, "You cannot cast spells."); return; }
    if (!player_spell_ok(p, sp)) { game_msg(pid, "You don't know that spell."); return; }
    const Spell *s = &k_spells[sp];
    if (p->blind || p->confused) { game_msg(pid, "You are too confused to cast."); return; }
    if (p->cmp < s->mana) { game_msg(pid, "You do not have enough mana to cast %s.", s->name); return; }
    p->cmp -= s->mana;
    int st = s->magic == MAGIC_ARCANE ? p->stat[ST_INT] : p->stat[ST_WIS];
    int fail = 30 - 3 * (p->lvl - s->level[p->cls]) - 3 * stat_bonus_hit(st);
    fail = imax(5, imin(95, fail));
    if (rnd(100) < fail) { game_msg(pid, "You failed to concentrate hard enough!"); return; }
    int dam = dice(s->dn, s->ds);
    switch (s->type) {
    case SP_BOLT: fire_bolt(p, dam + (sp == 0 ? p->lvl / 4 : 0), s->elem, false, s->name); break;
    case SP_BALL: fire_bolt(p, dam + p->lvl / 2, s->elem, true, s->name); break;
    case SP_HEAL: cure(p, dam, s->dn >= 6); break;
    case SP_DETECT: detect_monsters(p, s->magic == MAGIC_DIVINE); break;
    case SP_PHASE: do_effect(p, E_PHASE, NULL); break;
    case SP_TELEPORT: do_effect(p, E_TELEPORT, NULL); break;
    case SP_LIGHT: light_room(p); break;
    case SP_BLESS: do_effect(p, E_BLESS, NULL); break;
    case SP_MAP: do_effect(p, E_MAPPING, NULL); break;
    case SP_CURE: p->poisoned = 0; game_msg(pid, "You feel the poison leave you."); break;
    case SP_SPEED: p->fast += (int16_t)(10 + rnd(10) + p->lvl); game_msg(pid, "You feel yourself moving faster!"); break;
    case SP_DISPEL: dispel(p, dam, s->elem); break;
    }
}

static void use_item(Player *p, int i)
{
    int pid = pid_of(p);
    if (i < 0 || i >= INV_MAX || !p->inv[i].kind) return;
    Item it = p->inv[i];
    const ItemKind *k = &k_items[it.kind];
    char b[80];
    switch (k->cls) {
    case IC_POTION:
        game_msg(pid, "You drink the %s.", k->name + 10);
        inv_use_one(p, i);
        do_effect(p, k->effect, &it);
        break;
    case IC_SCROLL:
        if (p->blind) { game_msg(pid, "You can't see to read."); return; }
        if (p->confused) { game_msg(pid, "You are too confused to read."); return; }
        inv_use_one(p, i);
        do_effect(p, k->effect, &it);
        break;
    case IC_FOOD:
        inv_use_one(p, i);
        do_effect(p, E_FOOD, &it);
        break;
    case IC_FLASK: {
        Item *l = &p->eq[EQ_LIGHT];
        if (!l->kind || k_items[l->kind].ac < 3) { game_msg(pid, "You need a lantern to fill."); return; }
        l->pval = imin(15000, (int)l->pval + 7500);
        inv_use_one(p, i);
        game_msg(pid, "Your lantern is full.");
        break;
    }
    case IC_WAND: {
        if (p->inv[i].pval <= 0) { game_msg(pid, "The wand has no charges left."); return; }
        p->inv[i].pval--;
        int elem = k->effect == E_W_FIRE ? 1 : k->effect == E_W_COLD ? 2 : k->effect == E_W_ELEC ? 3 : k->effect == E_W_STINK ? 4 : 0;
        fire_bolt(p, dice(k->dd, k->ds), elem, k->effect == E_W_STINK, k->name + 8);
        break;
    }
    default: {
        int slot = eq_slot(k->cls);
        if (slot < 0) { game_msg(pid, "You can't use that."); return; }
        Item old = p->eq[slot];
        p->eq[slot] = it;
        p->eq[slot].num = 1;
        inv_use_one(p, i);
        if (old.kind) give(p, old);
        game_msg(pid, "You are %s %s.", slot == EQ_WEAPON ? "wielding" : slot == EQ_LIGHT ? "using" : "wearing", item_name(&p->eq[slot], b, sizeof b));
        if (it.num > 1) {             // a stack of torches: put the rest back
            Item rest = it; rest.num = it.num - 1;
            (void)rest;
        }
        break;
    }
    }
}

// ---- moving --------------------------------------------------------------------------------------------------------------
static void pickup(Player *p)
{
    char b[80];
    for (int i = 0; i < MAX_FLOOR; i++) {
        FloorItem *f = &W.floor[i];
        if (!f->it.kind || f->x != p->x || f->y != p->y) continue;
        if (f->it.kind == 1) {
            p->gold += f->it.pval;
            game_msg(pid_of(p), "You have found %ld gold pieces.", (long)f->it.pval);
            plat_sound(SND_GOLD);
            f->it.kind = 0;
        } else if (give(p, f->it)) {
            game_msg(pid_of(p), "You have %s.", item_name(&f->it, b, sizeof b));
            f->it.kind = 0;
        } else {
            game_msg(pid_of(p), "You see %s. Your pack is full.", item_name(&f->it, b, sizeof b));
        }
    }
}

static void trap(Player *p)
{
    int pid = pid_of(p);
    W.flag[p->y][p->x] &= (uint8_t)~(F_TRAP | F_TFOUND);
    switch (rnd(6)) {
    case 0: game_msg(pid, "You fall into a pit!"); hurt_player(p, dice(2, 6), "a pit"); break;
    case 1: game_msg(pid, "A small dart hits you!"); hurt_player(p, dice(1, 4), "a dart trap");
        if (p->stat[ST_STR] > 3 && rnd(2)) { p->stat[ST_STR]--; game_msg(pid, "You feel weaker."); } break;
    case 2: game_msg(pid, "You hit a teleport trap!"); teleport_player(p, 40); break;
    case 3: game_msg(pid, "You are enveloped in flames!"); hurt_player(p, resist(p, 1, dice(4, 6)), "a fire trap"); break;
    case 4:
        if (ring_eff(p, E_R_FREE)) game_msg(pid, "A cloud of gas surrounds you, but you are not affected.");
        else { game_msg(pid, "A cloud of gas surrounds you. You fall asleep."); p->paralyzed += (int16_t)(3 + rnd(5)); }
        break;
    case 5:
        if (W.depth < MAX_DEPTH) { game_msg(-1, "%s fell through a trap door! The party follows.", p->name); hurt_player(p, dice(2, 8), "a trap door"); party_go(W.depth + 1, true); }
        break;
    }
}

static void enter_cell(Player *p, int nx, int ny)
{
    p->x = (uint8_t)nx; p->y = (uint8_t)ny;
    pickup(p);
    int t = W.map[ny][nx];
    if (t == T_STAIR_DN) game_msg(pid_of(p), "There is a staircase down here.");
    if (t == T_STAIR_UP) game_msg(pid_of(p), "There is a staircase up here.");
    if (W.flag[ny][nx] & F_TRAP) {
        if ((W.flag[ny][nx] & F_TFOUND) && rnd(100) < 40 + p->stat[ST_DEX] * 2 + p->lvl) {
            W.flag[ny][nx] &= (uint8_t)~(F_TRAP | F_TFOUND);
            game_msg(pid_of(p), "You have disarmed the trap.");
        } else trap(p);
    }
}

// Returns false (and says why) when the step cannot even be tried, so a bump into a wall costs no turn.
static bool step_ok(Player *p, int d, bool say)
{
    int nx = p->x + DX[d], ny = p->y + DY[d];
    int t = W.map[ny][nx];
    if (mon_at(nx, ny) || pl_at(nx, ny) || t == T_DOOR || t == T_RUBBLE || t_shop(t)) return true;
    if (t_wall(t)) {
        if (say) game_msg(pid_of(p), t_treasure(t) ? "There is a mineral vein with treasure in the way." :
                         t == T_MAGMA || t == T_QUARTZ ? "There is a mineral vein in the way." :
                         t == T_TREE ? "There is a tree in the way." : "There is a wall in the way.");
        return false;
    }
    return true;
}

static void move_player(Player *p, int d)
{
    int pid = pid_of(p);
    if (p->confused && rnd(2)) { d = rnd(4); game_msg(pid, "You are confused."); if (!step_ok(p, d, false)) return; }
    int nx = p->x + DX[d], ny = p->y + DY[d];
    int t = W.map[ny][nx];
    Monster *m = mon_at(nx, ny);
    if (m) {
        if (p->afraid) { game_msg(pid, "You are too afraid to attack!"); return; }
        player_attack(p, m);
        return;
    }
    Player *q = pl_at(nx, ny);
    if (q) {                                       // swap places with a friend
        q->px = q->x; q->py = q->y; q->move_ms = W.now_ms;
        q->x = p->x; q->y = p->y;
        game_msg(pid, "You swap places with %s.", q->name);
        enter_cell(p, nx, ny);
        return;
    }
    if (t == T_DOOR) {
        W.map[ny][nx] = T_OPEN;
        W.map_ver++;
        plat_sound(SND_DOOR);
        game_msg(pid, "You open the door.");
        return;
    }
    if (t == T_RUBBLE) { game_msg(pid, "There is rubble in the way. Dig to clear it."); return; }
    if (t_shop(t)) {
        p->shop = (int8_t)(t - T_SHOP1);
        game_msg(pid, "You enter the %s.", k_shop_names[p->shop]);
        plat_sound(SND_DOOR);
        return;
    }
    if (t_wall(t)) return;
    enter_cell(p, nx, ny);
}

static void dig(Player *p)
{
    int pid = pid_of(p);
    int nx = p->x + DX[p->dir], ny = p->y + DY[p->dir];
    int t = W.map[ny][nx];
    if (nx != p->dig_x || ny != p->dig_y) { p->dig_progress = 0; p->dig_x = (uint8_t)nx; p->dig_y = (uint8_t)ny; }
    int need = t == T_RUBBLE ? 200 : t == T_MAGMA || t == T_MAGMA_T ? 1000 : t == T_QUARTZ || t == T_QUARTZ_T ? 2000 :
               t == T_GRANITE ? 6000 : 0;
    if (!need) { game_msg(pid, t == T_PERM || t == T_HOUSE || t_shop(t) ? "This seems to be permanent rock." : "There is nothing to dig here."); p->digging = false; return; }
    const Item *w = &p->eq[EQ_WEAPON];
    int power = 20 + stat_bonus_dam(p->stat[ST_STR]) * 10 + p->stat[ST_STR] * 3;
    if (w->kind && k_items[w->kind].cls == IC_DIGGER) power += k_items[w->kind].ac * 60;
    else if (w->kind) power += (k_items[w->kind].dd * k_items[w->kind].ds) * 2;
    p->dig_progress += (int16_t)(power + rnd(power));
    if (p->dig_progress < need) {
        if (!p->digging) game_msg(pid, t == T_RUBBLE ? "You dig in the rubble." : "You tunnel into the %s.",
                                  t == T_GRANITE ? "granite wall" : t == T_MAGMA || t == T_MAGMA_T ? "magma vein" : "quartz vein");
        p->digging = true;
        return;
    }
    p->digging = false;
    p->dig_progress = 0;
    W.map[ny][nx] = T_FLOOR;
    W.flag[ny][nx] |= F_SEEN;
    W.map_ver++;
    if (t == T_RUBBLE) {
        game_msg(pid, "You have removed the rubble.");
        if (rnd(10) == 0) drop_at(nx, ny, make_item(2 + rnd(k_n_items - 2) % 20, W.depth));
    } else if (t_treasure(t)) {
        Item g = {0}; g.kind = 1; g.num = 1; g.pval = dice(3, 20 + W.depth * 8) + W.depth * 10;
        drop_at(nx, ny, g);
        game_msg(pid, "You have found something!");
    } else game_msg(pid, "You have finished the tunnel.");
}

static void search(Player *p)
{
    int n = 0;
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++) {
            int x = p->x + dx, y = p->y + dy;
            if ((W.flag[y][x] & F_TRAP) && !(W.flag[y][x] & F_TFOUND) && rnd(100) < 30 + k_races[p->race].srh * 3 + p->lvl) {
                W.flag[y][x] |= F_TFOUND;
                n++;
            }
        }
    W.map_ver += n > 0;
    game_msg(pid_of(p), n ? "You have found a trap." : "You search and find nothing.");
}

// ---- shops --------------------------------------------------------------------------------------------------------------------
static bool shop_buys(int s, int kind)
{
    int c = k_items[kind].cls;
    for (int i = 0; i < W.shop[s].n; i++) if (k_items[W.shop[s].kind[i]].cls == c) return true;
    return false;
}

static void buy(Player *p, int i)
{
    int pid = pid_of(p);
    if (p->shop < 0 || i < 0 || i >= W.shop[p->shop].n) return;
    Item it = make_item(W.shop[p->shop].kind[i], 0);
    it.num = 1;
    it.tohit = it.todam = 0;
    if (k_items[it.kind].cls != IC_RING) it.toac = 0;
    int price = item_price(&it, false);
    char b[80];
    if (p->gold < price) { game_msg(pid, "You do not have enough gold for that."); return; }
    if (!give(p, it)) { game_msg(pid, "You cannot carry that many items."); return; }
    p->gold -= price;
    plat_sound(SND_GOLD);
    game_msg(pid, "You bought %s for %d gold.", item_name(&it, b, sizeof b), price);
}

static void sell(Player *p, int i)
{
    int pid = pid_of(p);
    if (p->shop < 0 || i < 0 || i >= INV_MAX || !p->inv[i].kind) return;
    Item it = p->inv[i];
    it.num = 1;
    if (!shop_buys(p->shop, it.kind)) { game_msg(pid, "I do not buy such items."); return; }
    int price = item_price(&it, true);
    if (price <= 0) { game_msg(pid, "That is worthless to me."); return; }
    char b[80];
    inv_use_one(p, i);
    p->gold += price;
    plat_sound(SND_GOLD);
    game_msg(pid, "You sold %s for %d gold.", item_name(&it, b, sizeof b), price);
}

// ---- monster turns ------------------------------------------------------------------------------------------------------------
static Player *nearest_player(const Monster *m, int *d)
{
    Player *best = NULL;
    int bd = 999;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        Player *p = &W.pl[i];
        if (!p->present || p->dead) continue;
        int dd = dist(p->x, p->y, m->x, m->y);
        if (dd < bd) { bd = dd; best = p; }
    }
    *d = bd;
    return best;
}

static bool mon_can_enter(const Monster *m, int x, int y)
{
    if (x <= 0 || y <= 0 || x >= MAP_W - 1 || y >= MAP_H - 1) return false;
    int t = W.map[y][x];
    if (t == T_DOOR) return (k_mon[m->race].flags & M_OPEN_DOOR) != 0;
    if (t_wall(t)) return false;
    return !mon_at(x, y);
}

static bool mon_step(Monster *m, int d)
{
    int nx = m->x + DX[d], ny = m->y + DY[d];
    Player *p = pl_at(nx, ny);
    if (p) { mon_attack(m, p); return true; }
    if (!mon_can_enter(m, nx, ny)) return false;
    if (W.map[ny][nx] == T_DOOR) { W.map[ny][nx] = T_OPEN; W.map_ver++; return true; }
    m->x = (uint8_t)nx; m->y = (uint8_t)ny;
    return true;
}

static void mon_spell(Monster *m, Player *p)
{
    const MonRace *r = &k_mon[m->race];
    int n = 0;
    for (int i = 0; i < 3; i++) if (r->spells[i]) n++;
    if (!n) return;
    int s = r->spells[rnd(n)];
    char b[64];
    the(m, b, sizeof b);
    int pid = pid_of(p);
    int hp = m->hp > 0 ? m->hp : 1;
    switch (s) {
    case S_MISSILE: game_msg(pid, "%s casts a magic missile.", b); hurt_player(p, dice(2, 4), r->name); break;
    case S_FIRE_BOLT: game_msg(pid, "%s casts a fire bolt.", b); hurt_player(p, resist(p, 1, dice(9, 8)), r->name); break;
    case S_COLD_BOLT: game_msg(pid, "%s casts a frost bolt.", b); hurt_player(p, resist(p, 2, dice(6, 8)), r->name); break;
    case S_BR_FIRE: game_msg(pid, "%s breathes fire.", b); hurt_player(p, resist(p, 1, imin(1600, hp / 3)), r->name); break;
    case S_BR_COLD: game_msg(pid, "%s breathes frost.", b); hurt_player(p, resist(p, 2, imin(1600, hp / 3)), r->name); break;
    case S_BR_POIS: game_msg(pid, "%s breathes gas.", b); hurt_player(p, imin(800, hp / 3), r->name); p->poisoned += 10; break;
    case S_BR_ELEC: game_msg(pid, "%s breathes lightning.", b); hurt_player(p, imin(1600, hp / 3), r->name); break;
    case S_BR_ACID: game_msg(pid, "%s breathes acid.", b); hurt_player(p, imin(1600, hp / 3), r->name); break;
    case S_BLIND: game_msg(pid, "%s casts a spell, burning your eyes!", b); if (rnd(100) > p->lvl + 10) p->blind += (int16_t)(4 + rnd(4)); break;
    case S_CONF: game_msg(pid, "%s creates a mesmerising illusion.", b); if (rnd(100) > p->lvl + 10) p->confused += (int16_t)(4 + rnd(4)); break;
    case S_HEAL: if (m->hp < m->maxhp) { m->hp = (int16_t)imin(m->maxhp, m->hp + r->level * 6); game_msg(pid, "%s looks healthier.", b); } break;
    case S_BLINK: {
        for (int t = 0; t < 30; t++) {
            int x = m->x + rnd(11) - 5, y = m->y + rnd(11) - 5;
            if (mon_can_enter(m, x, y) && W.map[y][x] != T_DOOR && !pl_at(x, y)) { m->x = m->px = (uint8_t)x; m->y = m->py = (uint8_t)y; break; }
        }
        game_msg(pid, "%s blinks away.", b);
        break;
    }
    case S_SCARE: game_msg(pid, "%s casts a fearful illusion.", b); if (rnd(100) > p->lvl + 10 && !p->hero) p->afraid += (int16_t)(3 + rnd(4)); break;
    case S_DRAIN:
        game_msg(pid, "%s draws psychic energy from you.", b);
        p->cmp = (int16_t)imax(0, p->cmp - dice(2, 6));
        hurt_player(p, dice(2, 8), r->name);
        break;
    }
}

static void mon_act(Monster *m)
{
    const MonRace *r = &k_mon[m->race];
    int d;
    Player *p = nearest_player(m, &d);
    if (!p) return;
    if (m->sleep) {
        if (d < 15) {
            int noise = 1 + (15 - d) / 3 - imax(0, k_races[p->race].stl);
            if (p->resting) noise /= 2;
            if (noise > 0 && rnd(3) != 0) m->sleep = (uint8_t)imax(0, m->sleep - noise);
        }
        return;
    }
    if (m->confused) m->confused--;
    if (m->afraid) m->afraid--;
    bool adj = (iabs(p->x - m->x) + iabs(p->y - m->y)) == 1;
    if (r->flags & M_NEVER_MOVE) {
        if (adj) mon_attack(m, p);
        return;
    }
    bool sees = d <= 20 && can_see_cell(m->x, m->y, p->x, p->y);
    if (sees && r->spell_freq && rnd(r->spell_freq) == 0 && !adj) { mon_spell(m, p); return; }
    if (sees && r->spell_freq && adj && rnd(r->spell_freq * 2) == 0) { mon_spell(m, p); return; }
    // town folk and erratic movers wander; confused ones stumble
    if (m->confused || ((r->flags & M_ERRATIC) && rnd(100) < 50) || ((r->flags & M_TOWN) && rnd(100) < 70) || d > 30) {
        int dd = rnd(4);
        if (adj && (r->flags & M_TOWN) && rnd(2)) { mon_attack(m, p); return; }
        mon_step(m, dd);
        return;
    }
    if (adj && !m->afraid) {
        for (int k = 0; k < 4; k++)
            if (m->x + DX[k] == p->x && m->y + DY[k] == p->y) { mon_step(m, k); return; }
    }
    // step toward (or away from, when afraid) the player: try the two directions that close the most distance
    int dx = p->x - m->x, dy = p->y - m->y;
    if (m->afraid) { dx = -dx; dy = -dy; }
    int pref[4], n = 0;
    int hx = dx > 0 ? 1 : 3, hy = dy > 0 ? 2 : 0;
    if (iabs(dx) >= iabs(dy)) { if (dx) pref[n++] = hx; if (dy) pref[n++] = hy; }
    else { if (dy) pref[n++] = hy; if (dx) pref[n++] = hx; }
    for (int k = 0; k < 4; k++) {
        bool have = false;
        for (int j = 0; j < n; j++) if (pref[j] == k) have = true;
        if (!have && rnd(3) == 0) pref[n++] = k;
    }
    for (int j = 0; j < n; j++) {
        int nx = m->x + DX[pref[j]], ny = m->y + DY[pref[j]];
        Player *q = pl_at(nx, ny);
        if (q && m->afraid) continue;
        if (mon_step(m, pref[j])) return;
    }
}

static void monsters_turn(void)
{
    for (int i = 0; i < MAX_MON; i++) {
        Monster *m = &W.mon[i];
        if (!m->race) continue;
        m->px = m->x; m->py = m->y;
        int sp = k_mon[m->race].speed;
        m->energy += (int16_t)(sp >= 0 ? 10 + sp : 10 + sp / 2);
        while (m->energy >= 10 && m->race) {
            m->energy -= 10;
            mon_act(m);
        }
    }
    // new monsters arrive now and then
    if (W.depth > 0 && rnd(250) == 0) {
        for (int t = 0; t < 50; t++) {
            int x = 1 + rnd(MAP_W - 2), y = 1 + rnd(MAP_H - 2);
            if (t_wall(W.map[y][x]) || mon_at(x, y) || pl_at(x, y)) continue;
            bool near = false;
            for (int k = 0; k < MAX_PLAYERS; k++) if (W.pl[k].present && dist(W.pl[k].x, W.pl[k].y, x, y) < 15) near = true;
            if (near) continue;
            gen_monster(W.depth, x, y, false);
            break;
        }
    }
}

// ---- upkeep each turn -------------------------------------------------------------------------------------------------------
static bool disturbed(int pid)
{
    for (int i = 0; i < MAX_MON; i++) if (W.mon[i].race && !W.mon[i].sleep && mon_visible(pid, &W.mon[i]) == 1 && !(k_mon[W.mon[i].race].flags & M_NEVER_MOVE)) return true;
    return false;
}

static void upkeep(Player *p)
{
    int pid = pid_of(p);
    p->turns++;
    // timers
#define DOWN(f, msg) if (p->f > 0 && --p->f == 0 && msg) game_msg(pid, msg)
    DOWN(blind, "You can see again.");
    DOWN(confused, "You feel less confused now.");
    DOWN(afraid, "You feel bolder now.");
    DOWN(paralyzed, "You can move again.");
    DOWN(fast, "You feel yourself slow down.");
    DOWN(blessed, "The prayer has expired.");
    DOWN(hero, "The heroism wears off.");
    DOWN(rfire, "You feel less safe from flame.");
    DOWN(rcold, "You feel less safe from cold.");
    if (p->poisoned > 0) {
        p->poisoned--;
        if (p->turns % 2 == 0) hurt_player(p, 1, "poison");
        if (!p->poisoned) game_msg(pid, "You feel better.");
    }
    // food
    if (W.depth > 0 || p->turns % 4 == 0) p->food--;
    if (p->food == 500) game_msg(pid, "You are getting hungry.");
    if (p->food == 100) game_msg(pid, "You are getting weak from hunger.");
    if (p->food < 0 && p->turns % 10 == 0) hurt_player(p, 1, "starvation");
    // light
    Item *l = &p->eq[EQ_LIGHT];
    if (l->kind && l->pval > 0 && W.depth > 0) {
        l->pval--;
        if (l->pval == 100) game_msg(pid, "Your light is growing faint.");
        if (l->pval == 0) { game_msg(pid, "Your light has gone out!"); W.map_ver++; }
    }
    // regeneration
    if (!p->poisoned && p->food > 0) {
        int rate = (p->resting ? 4 : 1) * (ring_eff(p, E_R_REGEN) ? 2 : 1);
        p->regen_acc = (uint8_t)(p->regen_acc + rate);
        if (p->regen_acc >= 8 && p->chp < p->mhp) { p->chp = (int16_t)imin(p->mhp, p->chp + imax(1, p->mhp / 60)); p->regen_acc = 0; }
        p->mregen_acc = (uint8_t)(p->mregen_acc + rate);
        if (p->mregen_acc >= 10 && p->cmp < p->mmp) { p->cmp = (int16_t)imin(p->mmp, p->cmp + imax(1, p->mmp / 30)); p->mregen_acc = 0; }
    }
    if (p->resting && ((p->chp >= p->mhp && p->cmp >= p->mmp && !p->blind && !p->confused && !p->poisoned) || disturbed(pid))) {
        p->resting = false;
        game_msg(pid, disturbed(pid) ? "You stop resting: something is near." : "You feel rested.");
    }
    if (p->digging && disturbed(pid)) p->digging = false;
    // recall
    if (p->recall > 0 && --p->recall == 0) {
        if (W.depth > 0) { game_msg(-1, "%s's recall activates: the party is pulled upwards!", p->name); party_go(0, false); }
        else {
            int d = imax(1, p->max_depth);
            game_msg(-1, "%s's recall activates: the party is pulled downwards!", p->name);
            party_go(d, true);
        }
    }
}

// ---- the turn clock ------------------------------------------------------------------------------------------------------------------
static bool free_action(Player *p, int act, int arg)
{
    int pid = pid_of(p);
    switch (act) {
    case ACT_TURNL: case ACT_TURNR:
        p->pdir = p->dir;
        p->px = p->x; p->py = p->y;
        p->dir = (uint8_t)((p->dir + (act == ACT_TURNL ? 3 : 1)) & 3);
        p->move_ms = W.now_ms;
        return true;
    case ACT_LEAVE_SHOP: p->shop = -1; return true;
    case ACT_BUY: buy(p, arg); return true;
    case ACT_SELL: sell(p, arg); return true;
    case ACT_STAIRS: {
        int t = W.map[p->y][p->x];
        if (t != T_STAIR_DN && t != T_STAIR_UP) { game_msg(pid, "There are no stairs here."); return true; }
        return false;
    }
    case ACT_FWD: case ACT_BACK: case ACT_SLEFT: case ACT_SRIGHT: {
        int d = (p->dir + (act == ACT_BACK ? 2 : act == ACT_SLEFT ? 3 : act == ACT_SRIGHT ? 1 : 0)) & 3;
        return !step_ok(p, d, true) && !p->confused;
    }
    case ACT_CAST:
        if (!player_spell_ok(p, arg)) { game_msg(pid, "You don't know that spell."); return true; }
        if (p->cmp < k_spells[arg].mana) { game_msg(pid, "You do not have enough mana."); return true; }
        return false;
    case ACT_REST:
        if (p->chp >= p->mhp && p->cmp >= p->mmp && !p->blind && !p->confused && !p->poisoned) { game_msg(pid, "You are already rested."); return true; }
        if (disturbed(pid)) { game_msg(pid, "You cannot rest with monsters nearby!"); return true; }
        return false;
    case ACT_WEAR: case ACT_USE:
        if (arg < 0 || arg >= INV_MAX || !p->inv[arg].kind) return true;
        // in a shop (or anywhere in town) using things takes no time
        if (p->shop >= 0) { use_item(p, arg); return true; }
        return false;
    case ACT_TAKEOFF:
        if (arg < 0 || arg >= EQ_MAX || !p->eq[arg].kind) return true;
        if (p->shop >= 0 || W.depth == 0) {
            if (give(p, p->eq[arg])) { char b[80]; game_msg(pid, "You take off %s.", item_name(&p->eq[arg], b, sizeof b)); memset(&p->eq[arg], 0, sizeof(Item)); }
            else game_msg(pid, "Your pack is full.");
            return true;
        }
        return false;
    }
    return false;
}

void game_queue(int pid, int act, int arg)
{
    if (pid < 0 || pid >= MAX_PLAYERS) return;
    Player *p = &W.pl[pid];
    if (!p->active || !p->present || p->dead || act <= ACT_NONE || act >= ACT_COUNT) return;
    p->resting = false;
    p->digging = false;
    if (free_action(p, act, arg)) return;
    if (p->shop >= 0) return;                         // leave the shop first
    p->act = (uint8_t)act;
    p->act_arg = (uint8_t)arg;
    p->has_act = true;
    if (!W.first_act_ms) W.first_act_ms = W.now_ms ? W.now_ms : 1;
}

static void do_action(Player *p)
{
    int pid = pid_of(p);
    char b[80];
    if (p->paralyzed) return;
    int act = p->act, arg = p->act_arg;
    if (p->resting) act = ACT_REST;
    else if (p->digging) act = ACT_DIG;
    else if (!p->has_act) return;
    switch (act) {
    case ACT_FWD: move_player(p, p->dir); break;
    case ACT_BACK: move_player(p, (p->dir + 2) & 3); break;
    case ACT_SLEFT: move_player(p, (p->dir + 3) & 3); break;
    case ACT_SRIGHT: move_player(p, (p->dir + 1) & 3); break;
    case ACT_STAIRS: {
        int t = W.map[p->y][p->x];
        if (t == T_STAIR_DN) { game_msg(-1, "%s leads the party down the stairs.", p->name); party_go(W.depth + 1, true); }
        else if (t == T_STAIR_UP) { game_msg(-1, "%s leads the party up the stairs.", p->name); party_go(W.depth - 1, false); }
        break;
    }
    case ACT_REST: p->resting = true; break;
    case ACT_DIG: dig(p); break;
    case ACT_SEARCH: search(p); break;
    case ACT_CAST: cast(p, arg); break;
    case ACT_USE: case ACT_WEAR: use_item(p, arg); break;
    case ACT_TAKEOFF:
        if (give(p, p->eq[arg])) { game_msg(pid, "You take off %s.", item_name(&p->eq[arg], b, sizeof b)); memset(&p->eq[arg], 0, sizeof(Item)); }
        else game_msg(pid, "Your pack is full.");
        break;
    case ACT_DROP:
        if (arg < INV_MAX && p->inv[arg].kind) {
            drop_at(p->x, p->y, p->inv[arg]);
            game_msg(pid, "You drop %s.", item_name(&p->inv[arg], b, sizeof b));
            memmove(&p->inv[arg], &p->inv[arg + 1], sizeof(Item) * (INV_MAX - arg - 1));
            memset(&p->inv[INV_MAX - 1], 0, sizeof(Item));
        }
        break;
    case ACT_WAIT: break;
    }
}

static void change_level(void)
{
    int depth = W.pending_depth;
    bool down = W.pending_down;
    W.pending_depth = -1;
    gen_level(depth);
    for (int i = 0; i < MAX_PLAYERS; i++) {
        Player *p = &W.pl[i];
        p->shop = -1;
        p->resting = p->digging = false;
        p->recall = 0;
        if (p->present && !p->dead && depth > p->max_depth) p->max_depth = (int16_t)depth;
    }
    gen_place_party(down);
    mark_seen();
    if (depth == 0) game_msg(-1, "You are in the town of Moria.");
    else game_msg(-1, "You enter a maze of down staircases. (%d ft)", depth * 50);
    if (depth == MAX_DEPTH && !W.balrog_dead) game_msg(-1, "You feel the presence of an ancient evil...");
    plat_sound(SND_STAIRS);
    uint32_t t0 = plat_ms();
    plat_autosave();
    if (plat_ms() - t0 > 300) plat_log('W', "saving the game took %lu ms", (unsigned long)(plat_ms() - t0));
}

static void resolve_turn(void)
{
    int n_present = 0, n_fast = 0;
    W.turn++;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        Player *p = &W.pl[i];
        if (!p->present || p->dead) continue;
        n_present++;
        p->px = p->x; p->py = p->y; p->pdir = p->dir;
        p->move_ms = W.now_ms;
        if (p->fast || ring_eff(p, E_R_SPEED)) n_fast++;
    }
    for (int i = 0; i < MAX_PLAYERS; i++) {
        Player *p = &W.pl[i];
        if (!p->present || p->dead) continue;
        do_action(p);
        p->has_act = false;
        if (W.pending_depth >= 0) break;
    }
    // a hasted party (everyone fast) gets every other turn free of monsters
    bool skip = n_fast == n_present && (W.turn & 1);
    if (W.pending_depth < 0 && !skip) {
        for (int i = 0; i < MAX_MON; i++) W.mon[i].px = W.mon[i].x, W.mon[i].py = W.mon[i].y;
        monsters_turn();
    }
    for (int i = 0; i < MAX_PLAYERS; i++) {
        Player *p = &W.pl[i];
        if (p->present && !p->dead) upkeep(p);
        p->has_act = false;
    }
    if (W.pending_depth >= 0) change_level();
    else mark_seen();
    W.first_act_ms = 0;
    if (W.turn % 200 == 0) plat_autosave();
}

void game_update(uint32_t now_ms)
{
    W.now_ms = now_ms;
    if (!W.started) return;
    int n = 0, ready = 0, auto_n = 0;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        Player *p = &W.pl[i];
        if (!p->present || p->dead) continue;
        n++;
        bool automatic = p->resting || p->digging || p->paralyzed;
        if (p->has_act || automatic) ready++;
        if (automatic) auto_n++;
    }
    if (!n) return;
    if (ready == n) {
        // solo resting: run several turns at once so a rest does not take minutes
        int reps = (n == 1 && auto_n == 1) ? 6 : 1;
        for (int r = 0; r < reps; r++) {
            resolve_turn();
            bool still = false;
            for (int i = 0; i < MAX_PLAYERS; i++) if (W.pl[i].present && !W.pl[i].dead && (W.pl[i].resting || W.pl[i].digging || W.pl[i].paralyzed)) still = true;
            if (!still) break;
        }
        return;
    }
    // with several players, a turn waits for the slow ones only so long
    if (n > 1 && W.first_act_ms && now_ms - W.first_act_ms >= TURN_MS) resolve_turn();
}

// ---- players and the party ----------------------------------------------------------------------------------------------------------
void game_init(uint32_t seed)
{
    memset(&W, 0, sizeof W);
    W.seed_rng = seed ? seed : 12345;
    W.pending_depth = -1;
    for (int i = 0; i < MAX_PLAYERS; i++) W.pl[i].shop = -1;
}

static int kind_named(const char *n)
{
    for (int i = 0; i < k_n_items; i++) if (!strcmp(k_items[i].name, n)) return i;
    return 0;
}

static void equip_named(Player *p, int slot, const char *n)
{
    int k = kind_named(n);
    if (!k) return;
    p->eq[slot] = make_item(k, 0);
    p->eq[slot].num = 1;
    p->eq[slot].tohit = p->eq[slot].todam = p->eq[slot].toac = 0;
}
static void give_named(Player *p, const char *n, int num)
{
    int k = kind_named(n);
    if (!k) return;
    Item it = make_item(k, 0);
    it.num = (uint8_t)num;
    give(p, it);
}

int game_new_player(int slot, const char *name, int race, int cls, uint32_t token)
{
    if (slot < 0 || slot >= MAX_PLAYERS) return -1;
    Player *p = &W.pl[slot];
    memset(p, 0, sizeof *p);
    p->active = true;
    p->token = token;
    snprintf(p->name, sizeof p->name, "%s", name && name[0] ? name : "Adventurer");
    p->race = (uint8_t)(race % k_n_races);
    p->cls = (uint8_t)(cls % k_n_classes);
    p->shop = -1;
    for (int s = 0; s < ST_N; s++) {
        int v = 5 + dice(3, 4) + k_races[p->race].adj[s] + k_classes[p->cls].adj[s];
        if (v < 3) v = 3;
        if (v > 18) v = 18;
        p->stat[s] = p->stat_max[s] = (int16_t)v;
    }
    p->lvl = p->max_lvl = 1;
    p->mhp = p->chp = (int16_t)imax(5, k_races[p->race].hitdie + k_classes[p->cls].hitdie + con_hp(p->stat[ST_CON]) * 2);
    p->food = 4000;
    p->gold = 200 + rnd(400);
    p->max_depth = 0;
    calc_mana(p);
    p->cmp = p->mmp;
    switch (p->cls) {
    case 0: equip_named(p, EQ_WEAPON, "Broad Sword"); equip_named(p, EQ_BODY, "Soft Leather Armour"); give_named(p, "Potion of Cure Light Wounds", 2); break;
    case 1: equip_named(p, EQ_WEAPON, "Dagger"); equip_named(p, EQ_BODY, "Robe"); give_named(p, "Scroll of Phase Door", 3); break;
    case 2: equip_named(p, EQ_WEAPON, "Mace"); equip_named(p, EQ_BODY, "Soft Leather Armour"); give_named(p, "Potion of Cure Light Wounds", 2); break;
    case 3: equip_named(p, EQ_WEAPON, "Main Gauche"); equip_named(p, EQ_BODY, "Soft Leather Armour"); give_named(p, "Scroll of Phase Door", 2); break;
    case 4: equip_named(p, EQ_WEAPON, "Short Sword"); equip_named(p, EQ_BODY, "Soft Leather Armour"); give_named(p, "Potion of Cure Light Wounds", 1); break;
    case 5: equip_named(p, EQ_WEAPON, "Short Sword"); equip_named(p, EQ_BODY, "Soft Leather Armour"); give_named(p, "Potion of Cure Light Wounds", 2); break;
    }
    equip_named(p, EQ_LIGHT, "Wooden Torch");
    give_named(p, "Ration of Food", 4);
    give_named(p, "Wooden Torch", 2);
    // joining a game already under way: stand next to the party
    if (W.started) {
        p->present = true;
        int leader = -1;
        for (int i = 0; i < MAX_PLAYERS; i++) if (i != slot && W.pl[i].present && !W.pl[i].dead) { leader = i; break; }
        if (leader >= 0) {
            p->x = W.pl[leader].x; p->y = W.pl[leader].y;
            for (int d = 0; d < 4; d++) {
                int nx = p->x + DX[d], ny = p->y + DY[d];
                if (!t_wall(W.map[ny][nx]) && !mon_at(nx, ny) && !pl_at(nx, ny)) { p->x = (uint8_t)nx; p->y = (uint8_t)ny; break; }
            }
            p->px = p->x; p->py = p->y;
        } else gen_place_party(true);
        game_msg(-1, "%s the %s %s joins the party.", p->name, k_races[p->race].name, k_classes[p->cls].name);
    }
    return slot;
}

void game_start(void)
{
    W.started = true;
    for (int i = 0; i < MAX_PLAYERS; i++) if (W.pl[i].active && !W.pl[i].dead && (i == 0 || W.pl[i].present)) W.pl[i].present = true;
    gen_level(0);
    gen_place_party(true);
    mark_seen();
    game_msg(-1, "You are in the town of Moria. The stairs lead down into the mines.");
}

void party_leave(int pid)
{
    Player *p = &W.pl[pid];
    if (!p->present) return;
    p->present = false;
    p->has_act = false;
    game_msg(-1, "%s has left the party for now.", p->name);
}

// ---- saving: the whole world, one file, plain writes (never stdio on the board's card) ------------------------------------------------
#define SAVE_MAGIC 0x4D4F5231u    // "MOR1"
bool game_save(const char *path)
{
    char tmp[128];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return false;
    uint32_t hdr[2] = {SAVE_MAGIC, (uint32_t)sizeof W};
    bool ok = plat_write(fd, hdr, sizeof hdr) == (int)sizeof hdr && plat_write(fd, &W, sizeof W) == (int)sizeof W;
    fsync(fd);
    close(fd);
    if (!ok) { unlink(tmp); return false; }
    unlink(path);
    return rename(tmp, path) == 0;
}

bool game_load(const char *path)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0) return false;
    uint32_t hdr[2];
    static World tmpw;
    bool ok = read(fd, hdr, sizeof hdr) == (int)sizeof hdr && hdr[0] == SAVE_MAGIC && hdr[1] == sizeof W &&
              read(fd, &tmpw, sizeof tmpw) == (int)sizeof tmpw;
    close(fd);
    if (!ok) return false;
    W = tmpw;
    // web players come back when their browsers do
    for (int i = 1; i < MAX_PLAYERS; i++) { W.pl[i].present = false; W.pl[i].has_act = false; }
    for (int i = 0; i < MAX_PLAYERS; i++) W.pl[i].shop = -1;
    W.first_act_ms = 0;
    W.pending_depth = -1;
    return true;
}
