// JSON API for browser players, character files, saved games, Wi-Fi and the log.
//
//   GET  /api/info                         game running?  who is in the party
//   GET  /api/data                         races, classes, spells, items, monsters, shops (static)
//   GET  /api/join?tok=&name=&race=&cls=   make or resume this browser's character -> {pid}
//   GET  /api/state?pid=&tok=&mv=&ms=      what this player sees (the map only when mv is old)
//   GET  /api/act?pid=&tok=&a=&n=          a move (a = fwd back sleft sright turnl turnr stairs rest dig
//                                          search cast use wear takeoff drop buy sell leave wait)
//   GET  /api/leave?pid=&tok=              this browser is going away
//   GET  /api/char?pid=&tok=               download the character (JSON), to take to another MoriaDeck
//   POST /api/import?tok=                  bring a character file in: joins the party
//   GET  /api/save   POST /api/save        the saved game (only while nobody plays from a browser)
//   GET  /api/wifi   POST /api/wifi        home network;  GET /api/scan  nearby networks
//   GET  /log.txt                          the card's log
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include "webapi.h"
#include "world.h"
#include "plat.h"
#include "sprites.h"
#include "gfx.h"
#include <sys/stat.h>

// ---- a small JSON writer --------------------------------------------------------------------------------
typedef struct { char *b; int n, max; } J;
static void jraw(J *j, const char *s) { while (*s && j->n < j->max - 1) j->b[j->n++] = *s++; j->b[j->n] = 0; }
static void jf(J *j, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
#include <stdarg.h>
static void jf(J *j, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int k = vsnprintf(j->b + j->n, j->max - j->n, fmt, ap);
    va_end(ap);
    if (k > 0) j->n = j->n + k < j->max - 1 ? j->n + k : j->max - 1;
}
static void jstr(J *j, const char *s)
{
    jraw(j, "\"");
    for (; *s && j->n < j->max - 8; s++) {
        if (*s == '"' || *s == '\\') { j->b[j->n++] = '\\'; j->b[j->n++] = *s; }
        else if ((unsigned char)*s < 32) jf(j, "\\u%04x", *s);
        else j->b[j->n++] = *s;
    }
    j->b[j->n] = 0;
    jraw(j, "\"");
}

// ---- query strings -------------------------------------------------------------------------------------------
static bool qget(const char *q, const char *key, char *out, int n)
{
    if (!q) return false;
    int kl = (int)strlen(key);
    for (const char *p = q; *p; ) {
        if (!strncmp(p, key, kl) && p[kl] == '=') {
            p += kl + 1;
            int i = 0;
            while (*p && *p != '&' && i < n - 1) {
                if (*p == '+') { out[i++] = ' '; p++; }
                else if (*p == '%' && p[1] && p[2]) { char h[3] = {p[1], p[2], 0}; out[i++] = (char)strtol(h, NULL, 16); p += 3; }
                else out[i++] = *p++;
            }
            out[i] = 0;
            return true;
        }
        const char *a = strchr(p, '&');
        if (!a) break;
        p = a + 1;
    }
    return false;
}
static long qint(const char *q, const char *key, long def) { char b[24]; return qget(q, key, b, sizeof b) ? strtol(b, NULL, 10) : def; }

static void error(WebResp *r, J *j, int status, const char *msg)
{
    r->status = status;
    j->n = 0;
    jraw(j, "{\"error\":"); jstr(j, msg); jraw(j, "}");
}

static int auth(const char *q)
{
    int pid = (int)qint(q, "pid", -1);
    char t[24] = "0";
    qget(q, "tok", t, sizeof t);
    uint32_t tok = (uint32_t)strtoul(t, NULL, 10);
    if (pid < 1 || pid >= MAX_PLAYERS || !W.pl[pid].active || W.pl[pid].token != tok || !tok) return -1;
    return pid;
}

static int web_players(void)
{
    int n = 0;
    for (int i = 1; i < MAX_PLAYERS; i++) if (W.pl[i].present && !W.pl[i].dead) n++;
    return n;
}

// ---- static data ------------------------------------------------------------------------------------------------
static void api_data(J *j)
{
    jraw(j, "{\"races\":[");
    for (int i = 0; i < k_n_races; i++) { if (i) jraw(j, ","); jstr(j, k_races[i].name); }
    jraw(j, "],\"classes\":[");
    for (int i = 0; i < k_n_classes; i++) { if (i) jraw(j, ","); jf(j, "[\"%s\",%d,%d]", k_classes[i].name, k_classes[i].magic, k_classes[i].sprite); }
    jraw(j, "],\"spells\":[");
    for (int i = 0; i < k_n_spells; i++) {
        const Spell *s = &k_spells[i];
        if (i) jraw(j, ",");
        jf(j, "[\"%s\",%d,%d,[%d,%d,%d,%d,%d,%d]]", s->name, s->magic, s->mana, s->level[0], s->level[1], s->level[2], s->level[3], s->level[4], s->level[5]);
    }
    jraw(j, "],\"items\":[");
    for (int i = 0; i < k_n_items; i++) { if (i) jraw(j, ","); jf(j, "[\"%s\",%d,%d]", k_items[i].name, k_items[i].cls, k_items[i].sprite); }
    jraw(j, "],\"mon\":[");
    for (int i = 0; i < k_n_mon; i++) { if (i) jraw(j, ","); jf(j, "[\"%s\",%d,%d]", k_mon[i].name, k_mon[i].sprite, k_mon[i].flags); }
    jraw(j, "],\"shops\":[");
    for (int i = 0; i < 6; i++) { if (i) jraw(j, ","); jstr(j, k_shop_names[i]); }
    jf(j, "],\"stats\":[\"STR\",\"INT\",\"WIS\",\"DEX\",\"CON\"],\"spr_size\":%d,\"tex_size\":%d,\"map_w\":%d,\"map_h\":%d}", SPR_SIZE, TEX_SIZE, MAP_W, MAP_H);
}

static void item_json(J *j, const Item *it, bool sell)
{
    char nm[96];
    item_name(it, nm, sizeof nm);
    Item one = *it; one.num = 1;
    jf(j, "[%d,%d,", it->kind, it->num);
    jstr(j, nm);
    jf(j, ",%d,%d]", k_items[it->kind].cls, sell ? item_price(&one, true) : 0);
}

static void api_state(J *j, int pid, const char *q)
{
    Player *p = &W.pl[pid];
    p->last_seen_ms = plat_ms();
    char b[16];
    jf(j, "{\"turn\":%ld,\"depth\":%d,\"lv\":%lu,\"mv\":%lu,\"running\":%d,", (long)W.turn, W.depth, (unsigned long)W.level_id, (unsigned long)W.map_ver, ui_running() && W.started);
    jf(j, "\"you\":{\"name\":"); jstr(j, p->name);
    jf(j, ",\"race\":%d,\"cls\":%d,\"x\":%d,\"y\":%d,\"dir\":%d,\"lvl\":%d,\"exp\":%ld,\"need\":%d,\"hp\":%d,\"mhp\":%d,\"mp\":%d,\"mmp\":%d,"
          "\"ac\":%d,\"gold\":%ld,\"food\":%d,\"light\":%d,\"lightfuel\":%ld,\"dead\":%d,\"winner\":%d,\"shop\":%d,\"present\":%d,\"hurt\":%lu,",
       p->race, p->cls, p->x, p->y, p->dir, p->lvl, (long)p->exp, exp_needed(p), p->chp, p->mhp, p->cmp, p->mmp, player_ac(p),
       (long)p->gold, p->food, player_light(p), (long)p->eq[EQ_LIGHT].pval, p->dead, p->winner, p->shop, p->present,
       (unsigned long)(p->hurt_ms ? plat_ms() - p->hurt_ms : 999999));
    jraw(j, "\"stat\":[");
    for (int s = 0; s < ST_N; s++) jf(j, "%s%d", s ? "," : "", p->stat[s]);
    jraw(j, "],\"status\":[");
    int n = 0;
#define ST(f, name) if (p->f) { jf(j, "%s\"%s\"", n++ ? "," : "", name); }
    ST(poisoned, "Poisoned") ST(blind, "Blind") ST(confused, "Confused") ST(afraid, "Afraid") ST(paralyzed, "Paralysed")
    ST(fast, "Fast") ST(blessed, "Blessed") ST(hero, "Hero") ST(recall, "Recall") ST(resting, "Resting") ST(digging, "Digging")
    jraw(j, "],\"inv\":[");
    n = 0;
    for (int i = 0; i < INV_MAX; i++) if (p->inv[i].kind) { if (n++) jraw(j, ","); item_json(j, &p->inv[i], p->shop >= 0); }
    jraw(j, "],\"eq\":[");
    for (int i = 0; i < EQ_MAX; i++) { if (i) jraw(j, ","); if (p->eq[i].kind) item_json(j, &p->eq[i], false); else jraw(j, "null"); }
    jf(j, "],\"killed_by\":"); jstr(j, p->killed_by);
    jraw(j, "},");
    // the map, when this browser's copy is old: one character per cell for the tile, one for the flags
    unsigned long mv = (unsigned long)qint(q, "mv", 0);
    if (mv != W.map_ver) {
        jraw(j, "\"map\":\"");
        for (int y = 0; y < MAP_H; y++) for (int x = 0; x < MAP_W; x++) { b[0] = (char)('0' + W.map[y][x]); b[1] = 0; jraw(j, b); }
        jraw(j, "\",\"flags\":\"");
        for (int y = 0; y < MAP_H; y++)
            for (int x = 0; x < MAP_W; x++) {
                int f = W.flag[y][x];
                if (!(f & F_TFOUND)) f &= ~F_TRAP;
                b[0] = (char)('0' + (f & 0x1F)); b[1] = 0;
                jraw(j, b);
            }
        jraw(j, "\",");
    }
    jraw(j, "\"mons\":[");
    n = 0;
    for (int i = 0; i < MAX_MON; i++) {
        const Monster *m = &W.mon[i];
        int v = m->race ? mon_visible(pid, m) : 0;
        if (!v) continue;
        if (n++) jraw(j, ",");
        jf(j, "[%d,%d,%d,%d,%d,%d,%d,%d]", i, m->x, m->y, m->px, m->py, m->race, m->maxhp ? m->hp * 100 / m->maxhp : 0,
           (m->hit_ms && plat_ms() - m->hit_ms < 200) ? 1 : (v == 2 ? 2 : 0));
    }
    jraw(j, "],\"items\":[");
    n = 0;
    for (int i = 0; i < MAX_FLOOR; i++) {
        const FloorItem *f = &W.floor[i];
        if (!f->it.kind || !cell_lit_for(pid, f->x, f->y) || !can_see_cell(p->x, p->y, f->x, f->y)) continue;
        if (n++) jraw(j, ",");
        jf(j, "[%d,%d,%d]", f->x, f->y, f->it.kind);
    }
    jraw(j, "],\"party\":[");
    n = 0;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        const Player *o = &W.pl[i];
        if (!o->active || !o->present) continue;
        if (n++) jraw(j, ",");
        jf(j, "[%d,%d,%d,%d,%d,%d,%d,", i, o->x, o->y, o->px, o->py, o->dir, o->cls);
        jstr(j, o->name);
        jf(j, ",%d,%d,%d]", o->mhp ? o->chp * 100 / o->mhp : 0, o->dead, player_light(o));
    }
    jraw(j, "],");
    if (p->shop >= 0) {
        jf(j, "\"shopitems\":[");
        for (int i = 0; i < W.shop[p->shop].n; i++) {
            Item it = make_item(W.shop[p->shop].kind[i], 0);
            it.num = 1; it.tohit = it.todam = 0;
            if (k_items[it.kind].cls != IC_RING) it.toac = 0;
            if (i) jraw(j, ",");
            char nm[96];
            jf(j, "[%d,", it.kind); jstr(j, item_name(&it, nm, sizeof nm)); jf(j, ",%d]", item_price(&it, false));
        }
        jraw(j, "],");
    }
    // messages newer than ms
    unsigned long ms = (unsigned long)qint(q, "ms", 0);
    if (ms + MSG_N < p->msg_seq) ms = p->msg_seq - MSG_N;
    jf(j, "\"mseq\":%lu,\"msgs\":[", (unsigned long)p->msg_seq);
    for (unsigned long s = ms; s < p->msg_seq; s++) { if (s > ms) jraw(j, ","); jstr(j, p->msg[s % MSG_N]); }
    jraw(j, "]}");
}

// ---- characters as files --------------------------------------------------------------------------------------------
static void char_json(J *j, const Player *p)
{
    jraw(j, "{\"moriadeck_character\":1,\"name\":"); jstr(j, p->name);
    jraw(j, ",\"race\":"); jstr(j, k_races[p->race].name);
    jraw(j, ",\"class\":"); jstr(j, k_classes[p->cls].name);
    jf(j, ",\"level\":%d,\"exp\":%ld,\"max_exp\":%ld,\"hp\":%d,\"max_hp\":%d,\"mana\":%d,\"max_mana\":%d,\"gold\":%ld,\"max_depth\":%d,\"food\":%d,\"winner\":%d,",
       p->lvl, (long)p->exp, (long)p->max_exp, p->chp, p->mhp, p->cmp, p->mmp, (long)p->gold, p->max_depth, p->food, p->winner);
    jraw(j, "\"stats\":[");
    for (int s = 0; s < ST_N; s++) jf(j, "%s%d", s ? "," : "", p->stat_max[s]);
    jraw(j, "],\"pack\":[");
    int n = 0;
    for (int i = 0; i < INV_MAX; i++) {
        const Item *it = &p->inv[i];
        if (!it->kind) continue;
        if (n++) jraw(j, ",");
        jraw(j, "{\"item\":"); jstr(j, k_items[it->kind].name);
        jf(j, ",\"num\":%d,\"tohit\":%d,\"todam\":%d,\"toac\":%d,\"pval\":%ld}", it->num, it->tohit, it->todam, it->toac, (long)it->pval);
    }
    jraw(j, "],\"worn\":[");
    n = 0;
    for (int i = 0; i < EQ_MAX; i++) {
        const Item *it = &p->eq[i];
        if (!it->kind) continue;
        if (n++) jraw(j, ",");
        jraw(j, "{\"item\":"); jstr(j, k_items[it->kind].name);
        jf(j, ",\"num\":1,\"tohit\":%d,\"todam\":%d,\"toac\":%d,\"pval\":%ld}", it->tohit, it->todam, it->toac, (long)it->pval);
    }
    jraw(j, "]}");
}

// tiny JSON reading: value of "key" at the top level of s (or of the object starting at s)
static const char *jfind(const char *s, const char *end, const char *key)
{
    char k[40];
    snprintf(k, sizeof k, "\"%s\"", key);
    int kl = (int)strlen(k);
    for (const char *p = s; p + kl < end; p++)
        if (!strncmp(p, k, kl)) {
            p += kl;
            while (p < end && (*p == ' ' || *p == ':' || *p == '\n' || *p == '\r' || *p == '\t')) p++;
            return p;
        }
    return NULL;
}
static long jnum(const char *s, const char *end, const char *key, long def) { const char *p = jfind(s, end, key); return p ? strtol(p, NULL, 10) : def; }
static void jtext(const char *s, const char *end, const char *key, char *out, int n)
{
    out[0] = 0;
    const char *p = jfind(s, end, key);
    if (!p || *p != '"') return;
    p++;
    int i = 0;
    while (p < end && *p != '"' && i < n - 1) { if (*p == '\\' && p + 1 < end) p++; out[i++] = *p++; }
    out[i] = 0;
}
static int kind_named(const char *n) { for (int i = 2; i < k_n_items; i++) if (!strcmp(k_items[i].name, n)) return i; return 0; }
static int slot_of(int cls)
{
    switch (cls) {
    case IC_WEAPON: case IC_DIGGER: return EQ_WEAPON;
    case IC_BODY: return EQ_BODY; case IC_SHIELD: return EQ_SHIELD; case IC_HELM: return EQ_HELM;
    case IC_GLOVES: return EQ_GLOVES; case IC_BOOTS: return EQ_BOOTS; case IC_CLOAK: return EQ_CLOAK;
    case IC_LIGHT: return EQ_LIGHT; case IC_RING: return EQ_RING;
    }
    return -1;
}
static void read_items(const char *s, const char *end, const char *key, Player *p, bool worn)
{
    const char *a = jfind(s, end, key);
    if (!a || *a != '[') return;
    int depth = 0;
    const char *obj = NULL;
    int inv = 0;
    for (const char *c = a; c < end; c++) {
        if (*c == '[' || *c == '{') { if (*c == '{' && depth == 1) obj = c; depth++; }
        else if (*c == ']' || *c == '}') {
            depth--;
            if (*c == '}' && depth == 1 && obj) {
                char name[64];
                jtext(obj, c, "item", name, sizeof name);
                int k = kind_named(name);
                if (k) {
                    Item it = {0};
                    it.kind = (uint8_t)k;
                    long num = jnum(obj, c, "num", 1);
                    it.num = (uint8_t)(num < 1 ? 1 : num > 99 ? 99 : num);
                    it.tohit = (int8_t)jnum(obj, c, "tohit", 0);
                    it.todam = (int8_t)jnum(obj, c, "todam", 0);
                    it.toac = (int8_t)jnum(obj, c, "toac", 0);
                    it.pval = (int32_t)jnum(obj, c, "pval", 0);
                    int sl = slot_of(k_items[k].cls);
                    if (worn && sl >= 0) p->eq[sl] = it;
                    else if (inv < INV_MAX) p->inv[inv++] = it;
                }
                obj = NULL;
            }
            if (depth == 0) break;
        }
    }
}

static int import_char(const char *s, int len, uint32_t tok, char *why, int wn)
{
    const char *end = s + len;
    if (!jfind(s, end, "moriadeck_character")) { snprintf(why, wn, "That is not a MoriaDeck character file."); return -1; }
    if (!W.started || !ui_running()) { snprintf(why, wn, "No game is running on the board yet."); return -1; }
    int slot = -1;
    for (int i = 1; i < MAX_PLAYERS; i++) if (W.pl[i].active && W.pl[i].token == tok) slot = i;
    if (slot < 0) for (int i = 1; i < MAX_PLAYERS; i++) if (!W.pl[i].active || (W.pl[i].dead && !W.pl[i].present)) { slot = i; break; }
    if (slot < 0) { snprintf(why, wn, "The party is full (%d players).", MAX_PLAYERS); return -1; }
    char name[32], rn[32], cn[32];
    jtext(s, end, "name", name, sizeof name);
    jtext(s, end, "race", rn, sizeof rn);
    jtext(s, end, "class", cn, sizeof cn);
    int race = 0, cls = 0;
    for (int i = 0; i < k_n_races; i++) if (!strcmp(k_races[i].name, rn)) race = i;
    for (int i = 0; i < k_n_classes; i++) if (!strcmp(k_classes[i].name, cn)) cls = i;
    W.pl[slot].present = false;
    game_new_player(slot, name, race, cls, tok);
    Player *p = &W.pl[slot];
    memset(p->inv, 0, sizeof p->inv);
    memset(p->eq, 0, sizeof p->eq);
    long lvl = jnum(s, end, "level", 1);
    p->lvl = p->max_lvl = (int16_t)(lvl < 1 ? 1 : lvl > 50 ? 50 : lvl);
    p->exp = (int32_t)jnum(s, end, "exp", 0);
    p->max_exp = (int32_t)jnum(s, end, "max_exp", p->exp);
    p->mhp = (int16_t)jnum(s, end, "max_hp", p->mhp);
    p->chp = (int16_t)jnum(s, end, "hp", p->mhp);
    if (p->chp < 1) p->chp = 1;
    p->mmp = (int16_t)jnum(s, end, "max_mana", p->mmp);
    p->cmp = (int16_t)jnum(s, end, "mana", p->mmp);
    p->gold = (int32_t)jnum(s, end, "gold", p->gold);
    p->max_depth = (int16_t)jnum(s, end, "max_depth", 0);
    p->food = (int16_t)jnum(s, end, "food", 4000);
    p->winner = jnum(s, end, "winner", 0) != 0;
    const char *st = jfind(s, end, "stats");
    if (st && *st == '[') {
        const char *c = st + 1;
        for (int k = 0; k < ST_N; k++) {
            long v = strtol(c, (char **)&c, 10);
            p->stat[k] = p->stat_max[k] = (int16_t)(v < 3 ? 3 : v > 25 ? 25 : v);
            while (*c == ',' || *c == ' ') c++;
        }
    }
    read_items(s, end, "pack", p, false);
    read_items(s, end, "worn", p, true);
    plat_log('I', "character %s imported into slot %d", p->name, slot);
    return slot;
}


// ---- the game's files on the card: list, delete, upload in checked pieces ---------------------------------------
static const char *const k_files[] = {"moria.pak", "moria.crc", "save.dat", "log.txt", "log.old.txt"};
static bool file_ok(const char *n) { for (size_t i = 0; i < sizeof k_files / sizeof k_files[0]; i++) if (!strcmp(n, k_files[i])) return true; return false; }

static uint32_t crc32b(uint32_t crc, const uint8_t *p, int n)
{
    crc = ~crc;
    while (n--) { crc ^= *p++; for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320u & -(crc & 1)); }
    return ~crc;
}

// POST /api/upload?name=moria.pak&off=N&total=T&crc=C (C = CRC-32 of this piece), body: up to 32 kB.
// As MultiDeck's uploads on this board: a piece damaged on arrival is asked for again ({"retry":1}); each piece is
// written to <name>.up, read back and written again when the card gives back something else; when the last piece
// is in, the whole file's CRC (fcrc=) is checked as read from the card, then it replaces <name>.
#define UP_PIECE (32 * 1024)
static void api_upload(J *j, WebResp *r, const char *q, const char *body, int len)
{
    char name[32], tmp[128];
    if (!qget(q, "name", name, sizeof name) || strcmp(name, "moria.pak")) { error(r, j, 400, "Only moria.pak can be uploaded here (saved games: Upload a saved game)."); return; }
    long off = qint(q, "off", -1), total = qint(q, "total", -1);
    char cb[16] = "0";
    qget(q, "crc", cb, sizeof cb);
    uint32_t want = (uint32_t)strtoul(cb, NULL, 16);
    if (off < 0 || total <= 0 || total > 16L * 1024 * 1024 || !body || len <= 0 || len > UP_PIECE || off + len > total) { error(r, j, 400, "Bad piece."); return; }
    if (!plat_card_ok()) { error(r, j, 409, "There is no microSD card in the board."); return; }
    if (crc32b(0, (const uint8_t *)body, len) != want) {
        plat_log('W', "upload %s: piece at %ld arrived damaged; asking again", name, off);
        jraw(j, "{\"retry\":1}");
        return;
    }
    snprintf(tmp, sizeof tmp, "%s.up", plat_path(name));
    static uint8_t *back;
    if (!back) back = malloc(UP_PIECE);
    if (!back) { error(r, j, 500, "Out of memory."); return; }
    int fd = open(tmp, off == 0 ? (O_RDWR | O_CREAT | O_TRUNC) : O_RDWR, 0644);
    if (fd < 0) { error(r, j, 500, off == 0 ? "Could not write to the card." : "No upload in progress. Start again."); return; }
    bool kept = false;
    for (int attempt = 1; attempt <= 3 && !kept; attempt++) {
        bool w = lseek(fd, off, SEEK_SET) == off && plat_write(fd, body, len) == len && fsync(fd) == 0;
        bool rd = w && lseek(fd, off, SEEK_SET) == off && read(fd, back, len) == len;
        kept = rd && memcmp(body, back, len) == 0;
        if (!kept) plat_log('W', "upload %s: piece at %ld %s (attempt %d)", name, off, !w ? "could not be written" : !rd ? "could not be read back" : "read back from the card differs", attempt);
    }
    close(fd);
    if (!kept) { unlink(tmp); error(r, j, 500, "The card did not keep a piece, three times. The log has the details."); return; }
    if (off + len < total) { jf(j, "{\"ok\":1,\"have\":%ld}", off + len); return; }
    // the last piece: check the whole file as the card gives it back (reading again if a read goes wrong)
    char fb[16] = "0";
    qget(q, "fcrc", fb, sizeof fb);
    uint32_t fwant = (uint32_t)strtoul(fb, NULL, 16), got = 0;
    for (int tries = 0; tries < 3; tries++) {
        fd = open(tmp, O_RDONLY);
        got = 0;
        int n;
        long size = 0;
        while (fd >= 0 && (n = read(fd, back, UP_PIECE)) > 0) { got = crc32b(got, back, n); size += n; }
        if (fd >= 0) close(fd);
        if (got == fwant && size == total) break;
        plat_log('W', "upload %s: whole file read %d: CRC %08lx, expected %08lx", name, tries + 1, (unsigned long)got, (unsigned long)fwant);
    }
    if (got != fwant) { unlink(tmp); error(r, j, 500, "The file on the card does not match what was sent. Try again; the log has the details."); return; }
    unlink(plat_path(name));
    rename(tmp, plat_path(name));
    int cf = open(plat_path("moria.crc"), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (cf >= 0) { char b[16]; int k = snprintf(b, sizeof b, "%08lx\n", (unsigned long)fwant); plat_write(cf, b, k); fsync(cf); close(cf); }
    bool loaded = pak_load(plat_path("moria.pak"));
    plat_log('I', "uploaded %s from the web page (%ld bytes)%s", name, total, loaded ? "" : ", but it would not load");
    jf(j, "{\"ok\":1,\"done\":1,\"loaded\":%d,\"version\":", loaded); jstr(j, pak_version()); jraw(j, "}");
}

static void api_files(J *j)
{
    jf(j, "{\"card\":%d,\"pak\":%d,\"pak_version\":", plat_card_ok(), pak_ok()); jstr(j, pak_version());
    int pct = 0; char why[80] = "";
    int dl = plat_download_state(&pct, why, sizeof why);
    jf(j, ",\"download\":%d,\"pct\":%d,\"why\":", dl, pct); jstr(j, why);
    jraw(j, ",\"files\":[");
    int n = 0;
    for (size_t i = 0; i < sizeof k_files / sizeof k_files[0]; i++) {
        struct stat st;
        if (stat(plat_path(k_files[i]), &st) != 0) continue;
        if (n++) jraw(j, ",");
        jf(j, "{\"name\":\"%s\",\"size\":%ld}", k_files[i], (long)st.st_size);
    }
    jraw(j, "]}");
}

// ---- the handler --------------------------------------------------------------------------------------------------------
void webapi_handle(const char *method, const char *path, const char *q, const char *body, int body_len,
                   char *out, int outmax, WebResp *r)
{
    J j = {out, 0, outmax};
    out[0] = 0;
    memset(r, 0, sizeof *r);
    r->status = 200;
    r->ctype = "application/json";
    r->body = out;
    bool post = !strcmp(method, "POST");
    uint32_t now = plat_ms();

    // browsers that stopped asking have left
    for (int i = 1; i < MAX_PLAYERS; i++)
        if (W.pl[i].present && W.pl[i].last_seen_ms && now - W.pl[i].last_seen_ms > 15000) party_leave(i);

    if (!strcmp(path, "/log.txt")) {
        r->ctype = "text/plain; charset=utf-8";
        r->file = plat_path("log.txt");
        r->body = NULL;
        return;
    }
    if (!strcmp(path, "/assets/moria.pak")) {
        r->ctype = "application/octet-stream";
        r->file = plat_path("moria.pak");
        r->body = NULL;
        return;
    }
    if (!strcmp(path, "/api/info")) {
        jf(&j, "{\"running\":%d,\"depth\":%d,\"web_players\":%d,\"max_players\":%d,\"card\":%d,\"pak\":%d,\"players\":[",
           ui_running() && W.started, W.depth, web_players(), MAX_PLAYERS, plat_card_ok(), access(plat_path("moria.pak"), F_OK) == 0);
        int n = 0;
        for (int i = 0; i < MAX_PLAYERS; i++) {
            const Player *p = &W.pl[i];
            if (!p->active) continue;
            if (n++) jraw(&j, ",");
            jf(&j, "{\"slot\":%d,\"name\":", i); jstr(&j, p->name);
            jf(&j, ",\"race\":%d,\"cls\":%d,\"lvl\":%d,\"present\":%d,\"dead\":%d,\"screen\":%d}", p->race, p->cls, p->lvl, p->present, p->dead, i == 0);
        }
        jraw(&j, "]}");
    } else if (!strcmp(path, "/api/data")) {
        api_data(&j);
    } else if (!strcmp(path, "/api/join")) {
        char tb[24], name[24];
        uint32_t tok = qget(q, "tok", tb, sizeof tb) ? (uint32_t)strtoul(tb, NULL, 10) : 0;
        if (!tok) { error(r, &j, 400, "missing tok"); goto done; }
        if (!W.started || !ui_running()) { error(r, &j, 409, "No game is running on the board yet. Start one on the touch screen first."); goto done; }
        int slot = -1;
        for (int i = 1; i < MAX_PLAYERS; i++) if (W.pl[i].active && W.pl[i].token == tok && !W.pl[i].dead) slot = i;
        if (slot >= 0) {
            Player *p = &W.pl[slot];
            if (!p->present) {
                // back from a break: stand next to the party
                int keep = slot;
                Player save = *p;
                game_new_player(keep, save.name, save.race, save.cls, tok);
                Player fresh = *p;
                *p = save;
                p->x = p->px = fresh.x; p->y = p->py = fresh.y; p->present = true; p->shop = -1; p->has_act = false;
                game_msg(-1, "%s rejoins the party.", p->name);
            }
        } else {
            if (!qget(q, "name", name, sizeof name)) { error(r, &j, 404, "new"); goto done; }
            for (int i = 1; i < MAX_PLAYERS; i++) if (W.pl[i].active && W.pl[i].token == tok) { slot = i; break; }   // this browser's last (dead) one
            if (slot < 0) for (int i = 1; i < MAX_PLAYERS; i++) if (!W.pl[i].active || (W.pl[i].dead && !W.pl[i].present)) { slot = i; break; }
            if (slot < 0) { error(r, &j, 409, "The party is full."); goto done; }
            game_new_player(slot, name, (int)qint(q, "race", 0), (int)qint(q, "cls", 0), tok);
            plat_log('I', "web player %s joined (slot %d)", name, slot);
        }
        W.pl[slot].last_seen_ms = now;
        jf(&j, "{\"pid\":%d}", slot);
    } else if (!strcmp(path, "/api/state")) {
        int pid = auth(q);
        if (pid < 0) { error(r, &j, 403, "not joined"); goto done; }
        if (!W.pl[pid].present && !W.pl[pid].dead) { error(r, &j, 404, "left"); goto done; }
        api_state(&j, pid, q);
    } else if (!strcmp(path, "/api/act")) {
        int pid = auth(q);
        if (pid < 0) { error(r, &j, 403, "not joined"); goto done; }
        W.pl[pid].last_seen_ms = now;
        static const char *names[ACT_COUNT] = {"", "fwd", "back", "sleft", "sright", "turnl", "turnr", "stairs", "rest", "dig",
                                               "search", "cast", "use", "wear", "takeoff", "drop", "buy", "sell", "leave", "wait"};
        char a[16];
        qget(q, "a", a, sizeof a);
        int act = 0;
        for (int i = 1; i < ACT_COUNT; i++) if (!strcmp(names[i], a)) act = i;
        game_queue(pid, act, (int)qint(q, "n", 0));
        jraw(&j, "{\"ok\":1}");
    } else if (!strcmp(path, "/api/leave")) {
        int pid = auth(q);
        if (pid > 0) party_leave(pid);
        jraw(&j, "{\"ok\":1}");
    } else if (!strcmp(path, "/api/char")) {
        int pid = auth(q);
        if (pid < 0 && qint(q, "pid", -1) == 0 && W.pl[0].active) pid = 0;   // the touch screen's character, too
        if (pid < 0) { error(r, &j, 403, "not joined"); goto done; }
        char_json(&j, &W.pl[pid]);
        snprintf(r->disposition, sizeof r->disposition, "attachment; filename=\"%s.moria.json\"", W.pl[pid].name);
    } else if (!strcmp(path, "/api/import") && post) {
        char tb[24], why[96];
        uint32_t tok = qget(q, "tok", tb, sizeof tb) ? (uint32_t)strtoul(tb, NULL, 10) : 0;
        if (!tok || !body) { error(r, &j, 400, "missing file"); goto done; }
        int slot = import_char(body, body_len, tok, why, sizeof why);
        if (slot < 0) { error(r, &j, 409, why); goto done; }
        W.pl[slot].last_seen_ms = now;
        jf(&j, "{\"pid\":%d}", slot);
    } else if (!strcmp(path, "/api/save")) {
        if (web_players() > 0) { error(r, &j, 409, "Saved games can be moved only in single-player (no one playing from a browser)."); goto done; }
        if (!plat_card_ok()) { error(r, &j, 409, "There is no microSD card in the board."); goto done; }
        if (!post) {
            if (ui_running()) plat_autosave();
            if (access(plat_path("save.dat"), F_OK) != 0) { error(r, &j, 404, "There is no saved game."); goto done; }
            r->ctype = "application/octet-stream";
            r->file = plat_path("save.dat");
            r->body = NULL;
            snprintf(r->disposition, sizeof r->disposition, "attachment; filename=\"moriadeck-save.dat\"");
            goto done;
        }
        // upload: check it loads before it replaces anything
        char tmp[128];
        snprintf(tmp, sizeof tmp, "%s", plat_path("upload.dat"));
        int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd < 0 || plat_write(fd, body, body_len) != body_len) { if (fd >= 0) close(fd); error(r, &j, 500, "Could not write to the card."); goto done; }
        fsync(fd);
        close(fd);
        static World keep;
        keep = W;
        if (!game_load(tmp)) { W = keep; unlink(tmp); error(r, &j, 400, "That is not a MoriaDeck saved game (or it is from another version)."); goto done; }
        unlink(plat_path("save.dat"));
        rename(tmp, plat_path("save.dat"));
        plat_log('I', "saved game uploaded from the web page");
        r->reload = true;
        jraw(&j, "{\"ok\":1}");
    } else if (!strcmp(path, "/api/wifi")) {
        if (post && body) {
            char ssid[40] = "", pass[72] = "", form[200];
            int n = body_len < (int)sizeof form - 1 ? body_len : (int)sizeof form - 1;
            memcpy(form, body, n);
            form[n] = 0;
            qget(form, "ssid", ssid, sizeof ssid);
            qget(form, "pass", pass, sizeof pass);
            plat_wifi_join(ssid, pass);
        }
        char ip[32] = "", why[80] = "", hn[40], hp[40];
        int st = plat_wifi_state(ip, sizeof ip, why, sizeof why);
        plat_wifi_hotspot(hn, sizeof hn, hp, sizeof hp);
        static const char *sn[] = {"off", "connecting", "connected", "failed", "none"};
        jf(&j, "{\"state\":\"%s\",\"ip\":", sn[st]); jstr(&j, ip);
        jraw(&j, ",\"why\":"); jstr(&j, why);
        jraw(&j, ",\"hotspot\":"); jstr(&j, hn);
        jraw(&j, "}");
    } else if (!strcmp(path, "/api/files")) {
        api_files(&j);
    } else if (!strcmp(path, "/api/upload") && post) {
        api_upload(&j, r, q, body, body_len);
    } else if (!strcmp(path, "/api/delete") && post) {
        char name[32];
        if (!qget(q, "name", name, sizeof name) || !file_ok(name)) { error(r, &j, 400, "Not one of the game's files."); goto done; }
        int e = unlink(plat_path(name));
        if (!strcmp(name, "moria.pak")) unlink(plat_path("moria.crc"));
        plat_log('I', "deleted %s from the web page%s", name, e ? " (it was not there)" : "");
        jraw(&j, "{\"ok\":1}");
    } else if (!strcmp(path, "/api/redownload") && post) {
        unlink(plat_path("moria.crc"));
        plat_download_start();
        plat_log('I', "asset download started from the web page");
        jraw(&j, "{\"ok\":1}");
    } else if (!strcmp(path, "/api/scan")) {
        static WifiAp aps[20];
        int n = plat_wifi_scan(aps, 20);
        jraw(&j, "[");
        for (int i = 0; i < n; i++) { if (i) jraw(&j, ","); jraw(&j, "{\"ssid\":"); jstr(&j, aps[i].ssid); jf(&j, ",\"rssi\":%d,\"secure\":%d}", aps[i].rssi, aps[i].secure); }
        jraw(&j, "]");
    } else {
        error(r, &j, 404, "no such page");
    }
done:
    r->len = j.n;
}
