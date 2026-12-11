// MoriaDeck game state. Plain C, no platform code: the same rules run on the board and on a PC (host/).
//
// One party shares one level. Player 0 plays on the board's touch screen; players 1..MAX_PLAYERS-1 play
// from a web browser (game/webapi.c). Taking the stairs or reading Word of Recall moves the whole party,
// as in a tabletop party. Solo play is turn-based, as in Moria: nothing moves until you do. With web
// players a turn waits for everyone, but not longer than TURN_MS.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define MAP_W 64
#define MAP_H 64
#define MAX_PLAYERS 4
#define MAX_MON 80
#define MAX_FLOOR 96
#define INV_MAX 22
#define MSG_N 8
#define MSG_LEN 72
#define MAX_DEPTH 50
#define TURN_MS 600              // with web players: longest wait for everyone's move

// ---- map ----------------------------------------------------------------------------------------
enum {
    T_FLOOR, T_GRANITE, T_MAGMA, T_QUARTZ, T_MAGMA_T, T_QUARTZ_T, T_DOOR, T_OPEN, T_STAIR_DN, T_STAIR_UP,
    T_RUBBLE, T_PERM, T_SHOP1, T_SHOP2, T_SHOP3, T_SHOP4, T_SHOP5, T_SHOP6, T_GRASS, T_ROAD, T_TREE,
    T_HOUSE, T_COUNT
};
#define F_LIT    0x01             // part of a lit room (or the town by day)
#define F_SEEN   0x02             // the party has seen it (automap)
#define F_TRAP   0x04             // a hidden trap
#define F_TFOUND 0x08             // a trap the party knows about
#define F_ROOM   0x10

static inline bool t_wall(int t) { return t != T_FLOOR && t != T_OPEN && t != T_STAIR_DN && t != T_STAIR_UP && t != T_GRASS && t != T_ROAD; }
static inline bool t_shop(int t) { return t >= T_SHOP1 && t <= T_SHOP6; }
static inline bool t_treasure(int t) { return t == T_MAGMA_T || t == T_QUARTZ_T; }

// ---- items --------------------------------------------------------------------------------------
enum { IC_NONE, IC_WEAPON, IC_BODY, IC_SHIELD, IC_HELM, IC_GLOVES, IC_BOOTS, IC_CLOAK, IC_LIGHT, IC_RING,
       IC_POTION, IC_SCROLL, IC_FOOD, IC_FLASK, IC_WAND, IC_GOLD, IC_DIGGER };
enum { EQ_WEAPON, EQ_BODY, EQ_SHIELD, EQ_HELM, EQ_GLOVES, EQ_BOOTS, EQ_CLOAK, EQ_LIGHT, EQ_RING, EQ_MAX };

typedef struct {
    uint8_t kind;                 // index into k_items (0 = empty slot)
    uint8_t num;
    int8_t tohit, todam, toac;    // magic bonuses
    int32_t pval;                 // gold amount, wand charges, light fuel turns
} Item;

typedef struct {
    const char *name;
    uint8_t cls, sprite;          // IC_*, floor sprite index
    uint8_t dd, ds;               // damage dice (weapons), effect power
    int16_t ac;                   // armour class (armour), light radius (lights)
    int16_t level;                // where it starts to be found
    int32_t cost;                 // gold
    uint8_t effect;               // E_* for potions, scrolls, food, wands, rings
    uint16_t weight;              // tenths of a pound
} ItemKind;

// ---- monsters -----------------------------------------------------------------------------------
#define M_NEVER_MOVE 0x0001
#define M_UNIQUE     0x0002
#define M_ERRATIC    0x0004
#define M_GROUP      0x0008
#define M_UNDEAD     0x0010
#define M_EVIL       0x0020
#define M_DRAGON     0x0040
#define M_ANIMAL     0x0080
#define M_TOWN       0x0100
#define M_FINAL      0x0200       // the Balrog: killing it wins the game
#define M_OPEN_DOOR  0x0400
#define M_GOLD       0x0800       // carries gold
#define M_ITEM       0x1000       // carries items

enum { A_NONE, A_HIT, A_BITE, A_CLAW, A_STING, A_TOUCH, A_POISON, A_PARALYZE, A_FIRE, A_COLD, A_ACID,
       A_ELEC, A_DRAIN_STR, A_EXP, A_EAT_GOLD, A_CONFUSE, A_BLIND };
enum { S_NONE, S_MISSILE, S_FIRE_BOLT, S_COLD_BOLT, S_BR_FIRE, S_BR_COLD, S_BR_POIS, S_BR_ELEC, S_BR_ACID,
       S_BLIND, S_CONF, S_HEAL, S_BLINK, S_SCARE, S_DRAIN };

typedef struct { uint8_t type, dn, ds; } Attack;
typedef struct {
    const char *name;
    char sym;
    uint8_t sprite;
    int16_t level, rarity;
    uint8_t hd, hs;               // hit dice
    int16_t ac;
    int8_t speed;                 // +10 = twice as fast as you, -10 = half
    int32_t exp;
    Attack att[3];
    uint8_t spell_freq;           // 1 in N turns when it sees you (0 = never)
    uint8_t spells[3];
    uint16_t flags;
    uint8_t sleep;                // how deeply it sleeps (0 = always awake)
} MonRace;

typedef struct {
    uint8_t race;                 // 0 = free slot
    uint8_t x, y, px, py;         // px, py: where it was before this turn (for smooth movement)
    int16_t hp, maxhp;
    int16_t energy;
    uint8_t sleep;                // >0 asleep
    uint8_t confused, afraid;
    uint32_t hit_ms;              // last time it was hit (it flashes)
    int32_t detect_until;         // shown on the map until this turn (Detect Monsters)
} Monster;

typedef struct { Item it; uint8_t x, y; } FloorItem;

// ---- player -------------------------------------------------------------------------------------
enum { ST_STR, ST_INT, ST_WIS, ST_DEX, ST_CON, ST_N };
enum { ACT_NONE, ACT_FWD, ACT_BACK, ACT_SLEFT, ACT_SRIGHT, ACT_TURNL, ACT_TURNR, ACT_STAIRS, ACT_REST,
       ACT_DIG, ACT_SEARCH, ACT_CAST, ACT_USE, ACT_WEAR, ACT_TAKEOFF, ACT_DROP, ACT_BUY, ACT_SELL,
       ACT_LEAVE_SHOP, ACT_WAIT, ACT_COUNT };

typedef struct {
    bool active;                  // slot in use (a character exists)
    bool present;                 // on the level now (web players leave when their browser goes)
    bool dead, winner;
    uint32_t token;               // web players: proves the browser owns this character
    uint32_t last_seen_ms;
    char name[16];
    uint8_t race, cls;
    uint8_t x, y, dir;            // dir: 0 north, 1 east, 2 south, 3 west
    uint8_t px, py, pdir;         // before the last move (smooth movement)
    uint32_t move_ms;
    int16_t lvl, max_lvl;
    int32_t exp, max_exp;
    int16_t mhp, chp, mmp, cmp;
    int16_t stat[ST_N], stat_max[ST_N];
    int32_t gold;
    int16_t food;                 // turns until hungry; < 0 weak and losing hit points
    int16_t blind, confused, poisoned, afraid, paralyzed, fast, blessed, hero, rfire, rcold;
    int16_t recall;               // >0: Word of Recall counts down
    bool resting, digging;
    uint8_t regen_acc, mregen_acc;
    int16_t dig_progress;
    uint8_t dig_x, dig_y;
    int16_t max_depth;
    int32_t turns;
    Item inv[INV_MAX];
    Item eq[EQ_MAX];
    // queued action (web players and the touch screen both go through this)
    uint8_t act, act_arg;
    bool has_act;
    int8_t shop;                  // -1: not in a shop, 0..5: which shop
    uint32_t hurt_ms;             // last time hurt (screen flashes)
    char killed_by[40];
    // messages for this player
    char msg[MSG_N][MSG_LEN];
    uint32_t msg_seq;             // total messages ever, newest is msg[(msg_seq-1) % MSG_N]
} Player;

typedef struct {
    uint8_t kind[16];
    uint8_t n;
} Shop;

typedef struct {
    uint32_t seed_rng;
    int depth;                    // 0 = town
    uint32_t level_id;            // changes with every new level (web clients reload the map)
    uint32_t map_ver;             // changes when the map or what is known of it changes
    uint8_t map[MAP_H][MAP_W];
    uint8_t flag[MAP_H][MAP_W];
    Monster mon[MAX_MON];
    FloorItem floor[MAX_FLOOR];
    Player pl[MAX_PLAYERS];
    Shop shop[6];
    int32_t turn;
    uint32_t turn_start_ms;
    uint32_t now_ms;
    bool balrog_dead;
    int pending_depth;            // -1, or the level the party moves to at the end of this turn
    bool pending_down;
    uint32_t first_act_ms;        // when the first move of this turn came in
    bool started;                 // a game is running (player 0 exists and is alive or watching)
} World;

extern World W;

// ---- tables (data.c) ------------------------------------------------------------------------------
typedef struct { const char *name; int8_t adj[ST_N]; uint8_t hitdie; int16_t expfact; int8_t dis, srh, stl, bth; } Race;
typedef struct { const char *name; uint8_t hitdie; int8_t adj[ST_N]; int16_t bth, bth_lvl; uint8_t magic; int16_t expfact; uint8_t sprite; } Class;
enum { MAGIC_NONE, MAGIC_ARCANE, MAGIC_DIVINE };
enum { SP_BOLT, SP_BALL, SP_HEAL, SP_DETECT, SP_PHASE, SP_TELEPORT, SP_LIGHT, SP_BLESS, SP_MAP, SP_CURE,
       SP_SPEED, SP_DISPEL };
typedef struct { const char *name; uint8_t magic, level[6], mana, type, dn, ds, elem; } Spell;

extern const Race k_races[];
extern const Class k_classes[];
extern const ItemKind k_items[];
extern const MonRace k_mon[];
extern const Spell k_spells[];
extern const char *const k_shop_names[6];
extern const char *const k_stat_names[ST_N];
extern const int32_t k_exp_table[];
extern const int k_n_races, k_n_classes, k_n_items, k_n_mon, k_n_spells;

// item effects
enum { E_NONE, E_CLW, E_CSW, E_CCW, E_HEAL, E_MANA, E_SPEED, E_HERO, E_GAIN_STR, E_GAIN_INT, E_GAIN_WIS,
       E_GAIN_DEX, E_GAIN_CON, E_GAIN_EXP, E_POISON, E_CONFUSE, E_SLEEP, E_RES_FIRE, E_RES_COLD,
       E_PHASE, E_TELEPORT, E_RECALL, E_MAPPING, E_DET_GOLD, E_DET_MON, E_LIGHT, E_ENCH_HIT, E_ENCH_DAM,
       E_ENCH_AC, E_BLESS, E_AGGRAVATE, E_DESTRUCT, E_FOOD, E_W_MISSILE, E_W_STINK, E_W_ELEC, E_W_COLD,
       E_W_FIRE, E_W_DRAIN, E_R_PROT, E_R_DAM, E_R_ACC, E_R_REGEN, E_R_FREE, E_R_SPEED, E_R_FIRE,
       E_RESTORE, E_COUNT };

// ---- rules (game.c) -------------------------------------------------------------------------------
void game_init(uint32_t seed);
int  game_new_player(int slot, const char *name, int race, int cls, uint32_t token);
void game_start(void);                         // player 0 exists: enter the town
void game_queue(int pid, int act, int arg);    // a move from the screen or a browser
void game_update(uint32_t now_ms);             // resolves a turn when its moves are in
void game_msg(int pid, const char *fmt, ...);  // pid -1: everyone
int  player_ac(const Player *p);
int  player_light(const Player *p);
int  player_blows(const Player *p);
int  stat_bonus_hit(int s);
int  stat_bonus_dam(int s);
const char *item_name(const Item *it, char *buf, int n);
int  item_price(const Item *it, bool selling);
int  exp_needed(const Player *p);
bool can_see_cell(int x0, int y0, int x1, int y1);
int  mon_visible(int pid, const Monster *m);
bool cell_lit_for(int pid, int x, int y);
void party_leave(int pid);                     // a web player's browser went away
const char *stat_str(int v, char *buf);
int  player_spell_ok(const Player *p, int sp);
bool game_save(const char *path);
bool game_load(const char *path);

// ---- level generation (gen.c) -------------------------------------------------------------------------
void gen_level(int depth);
void gen_place_party(bool down);                // stand everyone near stairs (or anywhere)
int  gen_monster(int depth, int x, int y, bool asleep);
void gen_restock_shops(void);
Item make_item(int kind, int depth);

// ---- random numbers ---------------------------------------------------------------------------------
uint32_t rnd32(void);
int rnd(int n);                                 // 0..n-1
int dice(int n, int s);
