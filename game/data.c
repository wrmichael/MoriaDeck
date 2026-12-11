// Races, classes, spells, items and monsters. Names and much of the balance follow Moria 5.x (Robert
// Koeneke's 1983 game and its later versions); the numbers are simplified for a touch-screen game.
#include "world.h"
#include "sprites.h"

const char *const k_stat_names[ST_N] = {"STR", "INT", "WIS", "DEX", "CON"};

//                         STR INT WIS DEX CON  hd  exp  dis srh stl bth
const Race k_races[] = {
    {"Human",      { 0,  0,  0,  0,  0}, 10, 100,  0,  0,  2,  0},
    {"Half-Elf",   {-1,  1,  0,  1, -1},  9, 110,  2,  3,  2,  5},
    {"Elf",        {-1,  2,  1,  1, -2},  8, 120,  5,  6,  3, -5},
    {"Halfling",   {-2,  2,  1,  3,  1},  6, 110, 15, 12,  4,-10},
    {"Gnome",      {-1,  2,  0,  2,  1},  7, 125, 10,  6,  3, -8},
    {"Dwarf",      { 2, -3,  2, -2,  2}, 11, 120,  2,  7, -1, 15},
    {"Half-Orc",   { 2, -1,  0,  0,  1}, 10, 110, -3,  0, -1, 12},
    {"Half-Troll", { 4, -4, -2, -4,  3}, 12, 120, -5, -1, -2, 20},
};
const int k_n_races = sizeof k_races / sizeof k_races[0];

//                        hd   STR INT WIS DEX CON   bth lvl  magic          exp  sprite
const Class k_classes[] = {
    {"Warrior", 9, { 5, -2, -2,  2,  2}, 70, 45, MAGIC_NONE,     0, SPR_PC_WARRIOR},
    {"Mage",    0, {-5,  3,  0,  1, -2}, 34, 15, MAGIC_ARCANE,  30, SPR_PC_MAGE},
    {"Priest",  2, {-1, -3,  3, -1,  0}, 48, 20, MAGIC_DIVINE,  20, SPR_PC_PRIEST},
    {"Rogue",   6, { 2,  1, -3,  3,  1}, 60, 30, MAGIC_ARCANE,  25, SPR_PC_ROGUE},
    {"Ranger",  4, { 2,  2,  0,  1,  1}, 56, 30, MAGIC_ARCANE,  30, SPR_PC_RANGER},
    {"Paladin", 6, { 3, -3,  1,  0,  2}, 68, 40, MAGIC_DIVINE,  35, SPR_PC_PALADIN},
};
const int k_n_classes = sizeof k_classes / sizeof k_classes[0];

#define NO 99
// level at which each class learns it: Warrior, Mage, Priest, Rogue, Ranger, Paladin
// elem: 0 plain, 1 fire, 2 cold, 3 lightning, 4 poison, 5 holy, 6 only undead, 7 only evil
const Spell k_spells[] = {
    {"Magic Missile",    MAGIC_ARCANE, {NO,  1, NO,  5,  3, NO},  1, SP_BOLT,     3,  4, 0},
    {"Detect Monsters",  MAGIC_ARCANE, {NO,  2, NO,  7,  5, NO},  1, SP_DETECT,   0,  0, 0},
    {"Phase Door",       MAGIC_ARCANE, {NO,  3, NO,  9,  7, NO},  2, SP_PHASE,    0,  0, 0},
    {"Light Room",       MAGIC_ARCANE, {NO,  5, NO, 11,  9, NO},  2, SP_LIGHT,    0,  0, 0},
    {"Cure Light Wounds",MAGIC_ARCANE, {NO,  7, NO, NO, 11, NO},  3, SP_HEAL,     3,  8, 0},
    {"Stinking Cloud",   MAGIC_ARCANE, {NO,  9, NO, 15, 13, NO},  4, SP_BALL,     3,  6, 4},
    {"Lightning Bolt",   MAGIC_ARCANE, {NO, 11, NO, 19, 15, NO},  5, SP_BOLT,     4,  8, 3},
    {"Frost Bolt",       MAGIC_ARCANE, {NO, 15, NO, 23, 19, NO},  6, SP_BOLT,     6,  8, 2},
    {"Magic Mapping",    MAGIC_ARCANE, {NO, 19, NO, 27, 23, NO},  7, SP_MAP,      0,  0, 0},
    {"Teleport Self",    MAGIC_ARCANE, {NO, 21, NO, 29, 27, NO},  9, SP_TELEPORT, 0,  0, 0},
    {"Fire Bolt",        MAGIC_ARCANE, {NO, 25, NO, 33, 31, NO}, 10, SP_BOLT,     9,  8, 1},
    {"Haste Self",       MAGIC_ARCANE, {NO, 29, NO, 39, 37, NO}, 12, SP_SPEED,    0,  0, 0},
    {"Fire Ball",        MAGIC_ARCANE, {NO, 33, NO, 45, 41, NO}, 18, SP_BALL,    10, 10, 1},
    {"Mana Storm",       MAGIC_ARCANE, {NO, 41, NO, NO, NO, NO}, 30, SP_BALL,    15, 20, 0},
    {"Bless",            MAGIC_DIVINE, {NO, NO,  1, NO, NO,  1},  1, SP_BLESS,    0,  0, 0},
    {"Cure Light Wounds",MAGIC_DIVINE, {NO, NO,  1, NO, NO,  2},  2, SP_HEAL,     3,  8, 0},
    {"Detect Evil",      MAGIC_DIVINE, {NO, NO,  3, NO, NO,  3},  1, SP_DETECT,   0,  0, 0},
    {"Call Light",       MAGIC_DIVINE, {NO, NO,  3, NO, NO,  5},  2, SP_LIGHT,    0,  0, 0},
    {"Portal",           MAGIC_DIVINE, {NO, NO,  7, NO, NO, 11},  4, SP_TELEPORT, 0,  0, 0},
    {"Cure Serious Wounds",MAGIC_DIVINE,{NO, NO, 9, NO, NO, 13},  5, SP_HEAL,     6,  8, 0},
    {"Orb of Draining",  MAGIC_DIVINE, {NO, NO, 13, NO, NO, 21},  7, SP_BALL,     6,  8, 5},
    {"Neutralize Poison",MAGIC_DIVINE, {NO, NO, 15, NO, NO, 19},  6, SP_CURE,     0,  0, 0},
    {"Sense Surroundings",MAGIC_DIVINE,{NO, NO, 21, NO, NO, 27},  9, SP_MAP,      0,  0, 0},
    {"Cure Critical Wounds",MAGIC_DIVINE,{NO,NO,23, NO, NO, 29}, 10, SP_HEAL,    12,  8, 0},
    {"Dispel Undead",    MAGIC_DIVINE, {NO, NO, 27, NO, NO, 33}, 15, SP_DISPEL,  10, 10, 6},
    {"Heal",             MAGIC_DIVINE, {NO, NO, 33, NO, NO, 39}, 20, SP_HEAL,    30, 10, 0},
    {"Holy Word",        MAGIC_DIVINE, {NO, NO, 39, NO, NO, 45}, 30, SP_DISPEL,  15, 15, 7},
};
const int k_n_spells = sizeof k_spells / sizeof k_spells[0];

// name, class, sprite, dd, ds, ac (light radius / digging), level, cost, effect, weight
const ItemKind k_items[] = {
    {"(nothing)",              IC_NONE,   0,             0, 0,  0,  0,    0, E_NONE, 0},
    {"gold",                   IC_GOLD,   SPR_I_GOLD,    0, 0,  0,  0,    0, E_NONE, 0},
    // weapons
    {"Dagger",                 IC_WEAPON, SPR_I_WEAPON,  1, 4,  0,  0,   35, E_NONE, 12},
    {"Main Gauche",            IC_WEAPON, SPR_I_WEAPON,  1, 5,  0,  2,   25, E_NONE, 30},
    {"Rapier",                 IC_WEAPON, SPR_I_WEAPON,  1, 6,  0,  4,   42, E_NONE, 40},
    {"Short Sword",            IC_WEAPON, SPR_I_WEAPON,  1, 7,  0,  5,   90, E_NONE, 80},
    {"Spear",                  IC_WEAPON, SPR_I_WEAPON,  1, 6,  0,  5,   36, E_NONE, 50},
    {"Mace",                   IC_WEAPON, SPR_I_WEAPON,  2, 4,  0,  5,  130, E_NONE, 120},
    {"Cutlass",                IC_WEAPON, SPR_I_WEAPON,  1, 8,  0,  7,   85, E_NONE, 110},
    {"Tulwar",                 IC_WEAPON, SPR_I_WEAPON,  2, 4,  0,  8,  125, E_NONE, 100},
    {"Awl-Pike",               IC_WEAPON, SPR_I_WEAPON,  1, 8,  0,  8,  340, E_NONE, 160},
    {"Broad Sword",            IC_WEAPON, SPR_I_WEAPON,  2, 5,  0, 10,  255, E_NONE, 150},
    {"War Hammer",             IC_WEAPON, SPR_I_WEAPON,  3, 3,  0, 10,  225, E_NONE, 120},
    {"Long Sword",             IC_WEAPON, SPR_I_WEAPON,  1,10,  0, 12,  300, E_NONE, 130},
    {"Morning Star",           IC_WEAPON, SPR_I_WEAPON,  2, 6,  0, 12,  396, E_NONE, 150},
    {"Battle Axe",             IC_WEAPON, SPR_I_WEAPON,  2, 8,  0, 15,  334, E_NONE, 170},
    {"Lead-Filled Mace",       IC_WEAPON, SPR_I_WEAPON,  3, 4,  0, 15,  502, E_NONE, 180},
    {"Bastard Sword",          IC_WEAPON, SPR_I_WEAPON,  3, 4,  0, 16,  350, E_NONE, 140},
    {"Lance",                  IC_WEAPON, SPR_I_WEAPON,  2, 8,  0, 20,  230, E_NONE, 300},
    {"Katana",                 IC_WEAPON, SPR_I_WEAPON,  3, 5,  0, 20,  650, E_NONE, 120},
    {"Lochaber Axe",           IC_WEAPON, SPR_I_WEAPON,  3, 8,  0, 25,  700, E_NONE, 250},
    {"Zweihander",             IC_WEAPON, SPR_I_WEAPON,  3, 6,  0, 30, 1000, E_NONE, 280},
    {"Executioner's Sword",    IC_WEAPON, SPR_I_WEAPON,  4, 5,  0, 40, 1500, E_NONE, 260},
    {"Blade of Chaos",         IC_WEAPON, SPR_I_WEAPON,  6, 5,  0, 45, 4000, E_NONE, 180},
    // diggers: ac = digging power
    {"Shovel",                 IC_DIGGER, SPR_I_DIGGER,  1, 2,  1,  1,   15, E_NONE, 60},
    {"Pick",                   IC_DIGGER, SPR_I_DIGGER,  1, 3,  2,  5,   50, E_NONE, 150},
    {"Dwarven Mattock",        IC_DIGGER, SPR_I_DIGGER,  1, 8,  4, 20,  400, E_NONE, 250},
    // body armour
    {"Robe",                   IC_BODY,   SPR_I_ARMOR,   0, 0,  2,  0,    4, E_NONE, 20},
    {"Soft Leather Armour",    IC_BODY,   SPR_I_ARMOR,   0, 0,  8,  1,   18, E_NONE, 80},
    {"Hard Leather Armour",    IC_BODY,   SPR_I_ARMOR,   0, 0, 12,  5,   55, E_NONE, 100},
    {"Leather Scale Mail",     IC_BODY,   SPR_I_ARMOR,   0, 0, 20, 10,  330, E_NONE, 140},
    {"Chain Mail",             IC_BODY,   SPR_I_ARMOR,   0, 0, 32, 20,  530, E_NONE, 220},
    {"Augmented Chain Mail",   IC_BODY,   SPR_I_ARMOR,   0, 0, 42, 30,  675, E_NONE, 270},
    {"Full Plate Armour",      IC_BODY,   SPR_I_ARMOR,   0, 0, 50, 40, 1050, E_NONE, 380},
    {"Mithril Chain Mail",     IC_BODY,   SPR_I_ARMOR,   0, 0, 60, 45, 4000, E_NONE, 150},
    // shields, helms, gloves, boots, cloaks
    {"Small Leather Shield",   IC_SHIELD, SPR_I_SHIELD,  0, 0,  3,  3,   30, E_NONE, 50},
    {"Small Metal Shield",     IC_SHIELD, SPR_I_SHIELD,  0, 0,  5, 10,   48, E_NONE, 65},
    {"Large Leather Shield",   IC_SHIELD, SPR_I_SHIELD,  0, 0,  8, 15,  120, E_NONE, 100},
    {"Large Metal Shield",     IC_SHIELD, SPR_I_SHIELD,  0, 0, 12, 25,  200, E_NONE, 120},
    {"Hard Leather Cap",       IC_HELM,   SPR_I_HELM,    0, 0,  2,  2,   12, E_NONE, 15},
    {"Metal Cap",              IC_HELM,   SPR_I_HELM,    0, 0,  3,  5,   18, E_NONE, 20},
    {"Iron Helm",              IC_HELM,   SPR_I_HELM,    0, 0,  7, 10,   75, E_NONE, 75},
    {"Steel Helm",             IC_HELM,   SPR_I_HELM,    0, 0,  9, 25,  200, E_NONE, 60},
    {"Leather Gloves",         IC_GLOVES, SPR_I_GLOVES,  0, 0,  1,  1,    3, E_NONE, 5},
    {"Gauntlets",              IC_GLOVES, SPR_I_GLOVES,  0, 0,  3, 10,   35, E_NONE, 25},
    {"Soft Leather Boots",     IC_BOOTS,  SPR_I_BOOTS,   0, 0,  2,  2,    4, E_NONE, 20},
    {"Hard Leather Boots",     IC_BOOTS,  SPR_I_BOOTS,   0, 0,  3,  5,   12, E_NONE, 40},
    {"Cloak",                  IC_CLOAK,  SPR_I_CLOAK,   0, 0,  1,  1,    3, E_NONE, 10},
    {"Elven Cloak",            IC_CLOAK,  SPR_I_CLOAK,   0, 0,  6, 30,  500, E_NONE, 5},
    // light: ac = radius, pval = fuel turns
    {"Wooden Torch",           IC_LIGHT,  SPR_I_TORCH,   0, 0,  2,  1,    1, E_NONE, 30},
    {"Brass Lantern",          IC_LIGHT,  SPR_I_LANTERN, 0, 0,  3,  3,   35, E_NONE, 50},
    {"Flask of Oil",           IC_FLASK,  SPR_I_FLASK,   2, 6,  0,  1,    3, E_NONE, 10},
    // food
    {"Ration of Food",         IC_FOOD,   SPR_I_FOOD,    0, 0,  0,  0,    3, E_FOOD, 10},
    {"Strip of Beef Jerky",    IC_FOOD,   SPR_I_FOOD,    0, 0,  0,  0,    2, E_FOOD, 2},
    {"Pint of Fine Wine",      IC_FOOD,   SPR_I_FOOD,    0, 0,  0,  2,    5, E_FOOD, 10},
    {"Slime Mold",             IC_FOOD,   SPR_I_FOOD,    0, 0,  0,  1,    2, E_FOOD, 5},
    {"Elvish Waybread",        IC_FOOD,   SPR_I_FOOD,    0, 0,  0,  6,   20, E_FOOD, 5},
    // potions
    {"Potion of Cure Light Wounds",   IC_POTION, SPR_I_POTION, 0, 0, 0,  1,   20, E_CLW, 4},
    {"Potion of Cure Serious Wounds", IC_POTION, SPR_I_POTION, 0, 0, 0,  3,   40, E_CSW, 4},
    {"Potion of Cure Critical Wounds",IC_POTION, SPR_I_POTION, 0, 0, 0,  5,  100, E_CCW, 4},
    {"Potion of Healing",             IC_POTION, SPR_I_POTION, 0, 0, 0, 15,  300, E_HEAL, 4},
    {"Potion of Restore Mana",        IC_POTION, SPR_I_POTION, 0, 0, 0, 25,  350, E_MANA, 4},
    {"Potion of Speed",               IC_POTION, SPR_I_POTION, 0, 0, 0,  1,   75, E_SPEED, 4},
    {"Potion of Heroism",             IC_POTION, SPR_I_POTION, 0, 0, 0,  1,   35, E_HERO, 4},
    {"Potion of Resist Heat",         IC_POTION, SPR_I_POTION, 0, 0, 0,  1,   30, E_RES_FIRE, 4},
    {"Potion of Resist Cold",         IC_POTION, SPR_I_POTION, 0, 0, 0,  1,   30, E_RES_COLD, 4},
    {"Potion of Restore Abilities",   IC_POTION, SPR_I_POTION, 0, 0, 0, 20,  300, E_RESTORE, 4},
    {"Potion of Strength",            IC_POTION, SPR_I_POTION, 0, 0, 0, 25, 8000, E_GAIN_STR, 4},
    {"Potion of Intelligence",        IC_POTION, SPR_I_POTION, 0, 0, 0, 25, 8000, E_GAIN_INT, 4},
    {"Potion of Wisdom",              IC_POTION, SPR_I_POTION, 0, 0, 0, 25, 8000, E_GAIN_WIS, 4},
    {"Potion of Dexterity",           IC_POTION, SPR_I_POTION, 0, 0, 0, 25, 8000, E_GAIN_DEX, 4},
    {"Potion of Constitution",        IC_POTION, SPR_I_POTION, 0, 0, 0, 25, 8000, E_GAIN_CON, 4},
    {"Potion of Experience",          IC_POTION, SPR_I_POTION, 0, 0, 0, 45,25000, E_GAIN_EXP, 4},
    {"Potion of Poison",              IC_POTION, SPR_I_POTION, 0, 0, 0,  3,    0, E_POISON, 4},
    {"Potion of Confusion",           IC_POTION, SPR_I_POTION, 0, 0, 0,  0,    0, E_CONFUSE, 4},
    {"Potion of Sleep",               IC_POTION, SPR_I_POTION, 0, 0, 0,  0,    0, E_SLEEP, 4},
    // scrolls
    {"Scroll of Phase Door",          IC_SCROLL, SPR_I_SCROLL, 0, 0, 0,  1,   15, E_PHASE, 1},
    {"Scroll of Teleportation",       IC_SCROLL, SPR_I_SCROLL, 0, 0, 0, 10,   40, E_TELEPORT, 1},
    {"Scroll of Word of Recall",      IC_SCROLL, SPR_I_SCROLL, 0, 0, 0, 15,  150, E_RECALL, 1},
    {"Scroll of Magic Mapping",       IC_SCROLL, SPR_I_SCROLL, 0, 0, 0,  5,   75, E_MAPPING, 1},
    {"Scroll of Treasure Detection",  IC_SCROLL, SPR_I_SCROLL, 0, 0, 0,  0,   15, E_DET_GOLD, 1},
    {"Scroll of Monster Detection",   IC_SCROLL, SPR_I_SCROLL, 0, 0, 0,  1,   12, E_DET_MON, 1},
    {"Scroll of Light",               IC_SCROLL, SPR_I_SCROLL, 0, 0, 0,  0,    8, E_LIGHT, 1},
    {"Scroll of Enchant Weapon To-Hit",IC_SCROLL,SPR_I_SCROLL, 0, 0, 0, 15,  125, E_ENCH_HIT, 1},
    {"Scroll of Enchant Weapon To-Dam",IC_SCROLL,SPR_I_SCROLL, 0, 0, 0, 15,  125, E_ENCH_DAM, 1},
    {"Scroll of Enchant Armour",      IC_SCROLL, SPR_I_SCROLL, 0, 0, 0, 15,  125, E_ENCH_AC, 1},
    {"Scroll of Blessing",            IC_SCROLL, SPR_I_SCROLL, 0, 0, 0,  1,   15, E_BLESS, 1},
    {"Scroll of Aggravate Monster",   IC_SCROLL, SPR_I_SCROLL, 0, 0, 0,  5,    0, E_AGGRAVATE, 1},
    {"Scroll of *Destruction*",       IC_SCROLL, SPR_I_SCROLL, 0, 0, 0, 40,  250, E_DESTRUCT, 1},
    // wands: dd/ds = damage, pval = charges
    {"Wand of Magic Missile",         IC_WAND,   SPR_I_WAND,   3, 4, 0,  2,  100, E_W_MISSILE, 10},
    {"Wand of Stinking Cloud",        IC_WAND,   SPR_I_WAND,   3, 6, 0,  5,  400, E_W_STINK, 10},
    {"Wand of Lightning Bolts",       IC_WAND,   SPR_I_WAND,   4, 8, 0, 15,  600, E_W_ELEC, 10},
    {"Wand of Frost Bolts",           IC_WAND,   SPR_I_WAND,   6, 8, 0, 20,  800, E_W_COLD, 10},
    {"Wand of Fire Bolts",            IC_WAND,   SPR_I_WAND,   9, 8, 0, 30, 1000, E_W_FIRE, 10},
    {"Wand of Drain Life",            IC_WAND,   SPR_I_WAND,  15,10, 0, 50, 1200, E_W_DRAIN, 10},
    // rings
    {"Ring of Protection",            IC_RING,   SPR_I_RING,   0, 0, 0, 10,  400, E_R_PROT, 1},
    {"Ring of Resist Fire",           IC_RING,   SPR_I_RING,   0, 0, 0, 10,  250, E_R_FIRE, 1},
    {"Ring of Damage",                IC_RING,   SPR_I_RING,   0, 0, 0, 20,  500, E_R_DAM, 1},
    {"Ring of Accuracy",              IC_RING,   SPR_I_RING,   0, 0, 0, 20,  500, E_R_ACC, 1},
    {"Ring of Free Action",           IC_RING,   SPR_I_RING,   0, 0, 0, 20, 1500, E_R_FREE, 1},
    {"Ring of Regeneration",          IC_RING,   SPR_I_RING,   0, 0, 0, 30,  700, E_R_REGEN, 1},
    {"Ring of Speed",                 IC_RING,   SPR_I_RING,   0, 0, 0, 45, 5000, E_R_SPEED, 1},
};
const int k_n_items = sizeof k_items / sizeof k_items[0];

const char *const k_shop_names[6] = {"General Store", "Armoury", "Weaponsmith", "Temple", "Alchemy Shop", "Magic Shop"};

#define AT(t, n, s) {A_##t, n, s}
#define A0 {0, 0, 0}
#define SP3(a, b, c) {S_##a, S_##b, S_##c}
#define NOSP {0, 0, 0}
//  name sym sprite level rarity hd hs ac speed exp attacks spell_freq spells flags sleep
const MonRace k_mon[] = {
    {"(none)", ' ', 0, 0, 0, 0, 0, 0, 0, 0, {A0, A0, A0}, 0, NOSP, 0, 0},
    // town
    {"Scruffy little dog",   'C', SPR_DOG,      0, 1,  1, 3,   1,  0,  0, {AT(BITE,1,3), A0, A0}, 0, NOSP, M_ANIMAL|M_ERRATIC|M_TOWN, 5},
    {"Scrawny cat",          'f', SPR_CAT,      0, 2,  1, 2,   1,  0,  0, {AT(CLAW,1,1), A0, A0}, 0, NOSP, M_ANIMAL|M_ERRATIC|M_TOWN, 10},
    {"Filthy street urchin", 'p', SPR_URCHIN,   0, 1,  1, 4,   1,  0,  0, {AT(EAT_GOLD,0,0), A0, A0}, 0, NOSP, M_ERRATIC|M_TOWN|M_OPEN_DOOR, 0},
    {"Singing, happy drunk", 'p', SPR_DRUNK,    0, 1,  2, 3,   1,  0,  0, {AT(HIT,1,1), A0, A0}, 0, NOSP, M_ERRATIC|M_TOWN|M_GOLD, 0},
    {"Aimless looking merchant",'p',SPR_MERCHANT,0,1,  3, 3,   1,  0,  0, {AT(HIT,1,2), A0, A0}, 0, NOSP, M_ERRATIC|M_TOWN|M_GOLD, 0},
    {"Agent of the black market",'p',SPR_AGENT, 0, 2,  3, 8,  10,  0,  0, {AT(HIT,1,4), AT(EAT_GOLD,0,0), A0}, 0, NOSP, M_TOWN|M_GOLD|M_EVIL|M_OPEN_DOOR, 0},
    // levels 1-10
    {"Grey mold",            'm', SPR_MOLD,     1, 1,  6, 8,   1,  0,  3, {AT(HIT,1,4), AT(HIT,1,4), A0}, 0, NOSP, M_NEVER_MOVE, 0},
    {"Grey mushroom patch",  ',', SPR_MUSHROOM, 1, 1,  1, 2,   1,  0,  1, {AT(CONFUSE,1,4), AT(CONFUSE,1,4), A0}, 0, NOSP, M_NEVER_MOVE, 0},
    {"Giant white mouse",    'r', SPR_MOUSE,    1, 1,  1, 3,   4,  0,  1, {AT(BITE,1,2), A0, A0}, 0, NOSP, M_ANIMAL|M_ERRATIC|M_GROUP, 20},
    {"Large white snake",    'J', SPR_SNAKE,    1, 1,  3, 4,  50,-10,  2, {AT(BITE,1,2), AT(HIT,1,2), A0}, 0, NOSP, M_ANIMAL, 99},
    {"Kobold",               'k', SPR_KOBOLD,   2, 1,  3, 7,  16,  0,  5, {AT(HIT,1,8), A0, A0}, 0, NOSP, M_EVIL|M_OPEN_DOOR|M_GOLD, 10},
    {"White worm mass",      'w', SPR_WORM,     1, 1,  4, 4,   1,-10,  3, {AT(POISON,1,2), A0, A0}, 0, NOSP, M_ANIMAL|M_ERRATIC|M_GROUP, 10},
    {"Floating eye",         'e', SPR_EYE,      1, 1, 11, 8,   6,  0,  1, {AT(PARALYZE,0,0), A0, A0}, 0, NOSP, M_NEVER_MOVE, 10},
    {"Rock lizard",          'R', SPR_LIZARD,   1, 1,  3, 4,   4,  0,  2, {AT(BITE,1,1), A0, A0}, 0, NOSP, M_ANIMAL, 15},
    {"Jackal",               'C', SPR_JACKAL,   1, 1,  3, 6,   3,  0,  1, {AT(BITE,1,3), A0, A0}, 0, NOSP, M_ANIMAL|M_GROUP, 10},
    {"Soldier ant",          'a', SPR_ANT,      1, 1,  2, 5,   3,  0,  3, {AT(BITE,1,2), A0, A0}, 0, NOSP, M_ANIMAL, 10},
    {"Fruit bat",            'b', SPR_BAT,      3, 1,  1, 6,   3, 10,  1, {AT(BITE,1,3), A0, A0}, 0, NOSP, M_ANIMAL|M_ERRATIC, 10},
    {"Cave spider",          'S', SPR_SPIDER,   2, 1,  1, 4,  16, 10,  1, {AT(BITE,1,4), A0, A0}, 0, NOSP, M_ANIMAL|M_GROUP, 80},
    {"Giant green frog",     'R', SPR_FROG,     2, 1,  2, 8,   8,  0,  6, {AT(BITE,1,3), A0, A0}, 0, NOSP, M_ANIMAL, 30},
    {"Novice warrior",       'p', SPR_NOVICE_WARRIOR,2,1,9, 8, 16,  0,  6, {AT(HIT,1,7), AT(HIT,1,6), A0}, 0, NOSP, M_OPEN_DOOR|M_GOLD|M_ITEM, 5},
    {"Novice mage",          'p', SPR_NOVICE_MAGE,2, 1,  6, 4,   6,  0,  7, {AT(HIT,1,4), A0, A0}, 3, SP3(MISSILE,BLINK,BLIND), M_OPEN_DOOR|M_GOLD|M_ITEM|M_EVIL, 5},
    {"Novice priest",        'p', SPR_NOVICE_PRIEST,2,1, 7, 4,  10,  0,  7, {AT(HIT,1,5), A0, A0}, 4, SP3(SCARE,CONF,HEAL), M_OPEN_DOOR|M_GOLD|M_ITEM, 5},
    {"White jelly",          'j', SPR_JELLY_WHITE,3, 1,  8, 8,   1,  0, 10, {AT(POISON,1,6), A0, A0}, 0, NOSP, M_NEVER_MOVE, 99},
    {"Green naga",           'n', SPR_NAGA,     3, 1,  6, 8,  40,  0, 30, {AT(HIT,1,6), AT(ACID,2,6), A0}, 0, NOSP, M_EVIL|M_GOLD, 60},
    {"Blue jelly",           'j', SPR_JELLY_BLUE,4, 1, 12, 8,   1,  0, 14, {AT(COLD,1,6), A0, A0}, 0, NOSP, M_NEVER_MOVE, 99},
    {"Large kobold",         'k', SPR_KOBOLD_LARGE,4,1, 12, 9,  32,  0,  9, {AT(HIT,1,10), A0, A0}, 0, NOSP, M_EVIL|M_OPEN_DOOR|M_GOLD, 30},
    {"Fang, Farmer Maggot's Dog",'C',SPR_FANG,  5, 1,  5,10,  30, 20, 30, {AT(BITE,1,8), A0, A0}, 0, NOSP, M_UNIQUE|M_ANIMAL, 0},
    {"Snaga",                'o', SPR_ORC_SNAGA,6, 1,  8, 8,  32,  0, 10, {AT(HIT,1,8), A0, A0}, 0, NOSP, M_GROUP|M_EVIL|M_OPEN_DOOR|M_GOLD, 30},
    {"Cave orc",             'o', SPR_ORC_CAVE, 7, 1, 11,10,  36,  0, 30, {AT(HIT,1,8), A0, A0}, 0, NOSP, M_GROUP|M_EVIL|M_OPEN_DOOR|M_GOLD, 30},
    {"Moaning spirit",       'G', SPR_GHOST,    7, 2,  7, 8,  20, 10, 44, {AT(TOUCH,1,8), A0, A0}, 15, SP3(SCARE,BLINK,NONE), M_UNDEAD|M_EVIL|M_ERRATIC, 10},
    {"Black orc",            'o', SPR_ORC_BLACK,8, 1, 12,10,  36,  0, 13, {AT(HIT,1,10), AT(HIT,1,10), A0}, 0, NOSP, M_GROUP|M_EVIL|M_OPEN_DOOR|M_GOLD, 30},
    {"Wormtongue, Agent of Saruman",'p',SPR_WORMTONGUE,8,2,15,10,30,0,150,{AT(HIT,1,5), AT(EAT_GOLD,0,0), A0}, 5, SP3(COLD_BOLT,HEAL,SCARE), M_UNIQUE|M_EVIL|M_OPEN_DOOR|M_GOLD|M_ITEM, 20},
    {"Zombified orc",        'z', SPR_ZOMBIE,   9, 1, 11, 8,  24,  0, 30, {AT(HIT,1,4), AT(HIT,1,4), AT(HIT,1,4)}, 0, NOSP, M_UNDEAD|M_EVIL|M_OPEN_DOOR, 0},
    {"Bullroarer the Hobbit",'h', SPR_BULLROARER,10,3, 20,10,   8,  0, 90, {AT(HIT,1,8), AT(HIT,1,8), A0}, 0, NOSP, M_UNIQUE|M_OPEN_DOOR|M_GOLD|M_ITEM, 10},
    {"Wolf",                 'C', SPR_WOLF,    10, 1, 12,10,  30, 10, 30, {AT(BITE,1,6), A0, A0}, 0, NOSP, M_ANIMAL|M_GROUP, 20},
    {"Skeleton orc",         's', SPR_SKELETON,11, 1, 13,10,  36,  0, 26, {AT(HIT,2,5), A0, A0}, 0, NOSP, M_UNDEAD|M_EVIL|M_OPEN_DOOR, 0},
    // levels 12-30
    {"Ogre",                 'O', SPR_OGRE,    13, 1, 13,10,  33,  0, 50, {AT(HIT,2,8), AT(HIT,2,8), A0}, 0, NOSP, M_EVIL|M_GROUP|M_OPEN_DOOR|M_GOLD, 30},
    {"Hill giant",           'P', SPR_HILL_GIANT,14,1, 16,10,  36,  0, 60, {AT(HIT,3,8), AT(HIT,3,8), A0}, 0, NOSP, M_EVIL|M_OPEN_DOOR|M_GOLD, 50},
    {"Uruk",                 'o', SPR_URUK,    16, 1, 10,10,  50,  0, 68, {AT(HIT,1,12), AT(HIT,1,12), A0}, 0, NOSP, M_GROUP|M_EVIL|M_OPEN_DOOR|M_GOLD, 20},
    {"Warg",                 'C', SPR_WARG,    16, 1,  8, 8,  20, 10, 40, {AT(BITE,1,8), A0, A0}, 0, NOSP, M_ANIMAL|M_GROUP|M_EVIL, 20},
    {"Gelatinous cube",      'j', SPR_CUBE,    16, 1, 36,10,  18,-10, 80, {AT(ACID,1,10), AT(ACID,1,10), AT(ACID,1,10)}, 0, NOSP, M_GOLD|M_ITEM, 1},
    {"Mummified orc",        'M', SPR_MUMMY,   18, 1, 14,10,  28,  0, 56, {AT(HIT,2,4), AT(HIT,2,4), A0}, 0, NOSP, M_UNDEAD|M_EVIL|M_OPEN_DOOR|M_GROUP, 75},
    {"Cave troll",           'T', SPR_TROLL_CAVE,18,1, 24,10,  50,  0,350, {AT(HIT,3,5), AT(BITE,1,8), A0}, 0, NOSP, M_EVIL|M_GROUP|M_OPEN_DOOR|M_GOLD, 40},
    {"Stone golem",          'g', SPR_GOLEM,   19, 1, 28, 8,  75,-10,100, {AT(HIT,1,10), AT(HIT,1,10), A0}, 0, NOSP, 0, 10},
    {"Ghoul",                'z', SPR_GHOUL,   20, 1, 15, 9,  30,  0, 95, {AT(PARALYZE,1,5), AT(CLAW,1,5), A0}, 0, NOSP, M_UNDEAD|M_EVIL|M_GROUP|M_OPEN_DOOR, 20},
    {"Grave wight",          'W', SPR_WIGHT,   22, 1, 12,10,  50,  0,325, {AT(HIT,1,7), AT(EXP,1,7), A0}, 8, SP3(SCARE,DRAIN,NONE), M_UNDEAD|M_EVIL|M_OPEN_DOOR|M_ITEM, 10},
    {"Stone troll",          'T', SPR_TROLL_STONE,25,1,23,10,  40,  0, 85, {AT(HIT,3,4), AT(BITE,3,4), A0}, 0, NOSP, M_GROUP|M_EVIL|M_OPEN_DOOR|M_GOLD, 50},
    {"Vampire",              'V', SPR_VAMPIRE, 27, 1, 25,12,  45,  0,175, {AT(HIT,1,6), AT(EXP,2,6), A0}, 9, SP3(SCARE,HEAL,DRAIN), M_UNDEAD|M_EVIL|M_OPEN_DOOR|M_GOLD|M_ITEM, 10},
    {"Frost giant",          'P', SPR_FROST_GIANT,28,1,30,10,  50,  0,160, {AT(COLD,5,8), AT(COLD,5,8), A0}, 0, NOSP, M_EVIL|M_OPEN_DOOR|M_GOLD, 50},
    {"Basilisk",             'R', SPR_BASILISK,28, 2, 35,10,  90,  0,350, {AT(PARALYZE,0,0), AT(BITE,2,12), AT(BITE,2,12)}, 12, SP3(BR_POIS,NONE,NONE), M_ANIMAL|M_EVIL|M_GOLD, 30},
    {"Young blue dragon",    'd', SPR_DRAGON_BLUE_Y,29,1,27,10,50,  0,300, {AT(CLAW,1,8), AT(CLAW,1,8), AT(BITE,2,8)}, 11, SP3(BR_ELEC,SCARE,NONE), M_DRAGON|M_EVIL|M_GOLD|M_ITEM, 70},
    {"Young green dragon",   'd', SPR_DRAGON_GREEN_Y,29,1,27,10,60, 0,290, {AT(CLAW,1,8), AT(CLAW,1,8), AT(BITE,2,8)}, 11, SP3(BR_POIS,SCARE,NONE), M_DRAGON|M_EVIL|M_GOLD|M_ITEM, 70},
    {"Fire giant",           'P', SPR_FIRE_GIANT,30,1, 30,12,  60,  0,180, {AT(FIRE,6,8), AT(FIRE,6,8), A0}, 0, NOSP, M_EVIL|M_OPEN_DOOR|M_GOLD, 50},
    // levels 30-50
    {"Young red dragon",     'd', SPR_DRAGON_RED_Y,34,1,30,10, 60,  0,640, {AT(CLAW,1,8), AT(CLAW,1,8), AT(BITE,2,10)}, 9, SP3(BR_FIRE,SCARE,NONE), M_DRAGON|M_EVIL|M_GOLD|M_ITEM, 70},
    {"Lich",                 'L', SPR_LICH,    34, 2, 30,10,  60,  0,800, {AT(EXP,1,10), AT(PARALYZE,0,0), AT(HIT,2,8)}, 4, SP3(COLD_BOLT,BLINK,DRAIN), M_UNDEAD|M_EVIL|M_OPEN_DOOR|M_GOLD|M_ITEM, 60},
    {"Olog",                 'T', SPR_OLOG,    35, 1, 42,10,  50, 10,450, {AT(HIT,1,12), AT(HIT,1,12), AT(BITE,2,6)}, 0, NOSP, M_GROUP|M_EVIL|M_OPEN_DOOR|M_GOLD, 30},
    {"Ancient blue dragon",  'D', SPR_DRAGON_BLUE_A,38,2,88,10, 80,  0,1500,{AT(CLAW,4,8), AT(CLAW,4,8), AT(BITE,5,8)}, 6, SP3(BR_ELEC,SCARE,CONF), M_DRAGON|M_EVIL|M_GOLD|M_ITEM, 80},
    {"Dread",                'G', SPR_DREAD,   39, 1, 25,20,  30, 10,600, {AT(HIT,6,6), AT(DRAIN_STR,3,4), A0}, 15, SP3(BLIND,CONF,DRAIN), M_UNDEAD|M_EVIL|M_ERRATIC, 10},
    {"Vampire lord",         'V', SPR_VAMPIRE_LORD,42,2,60,10, 80, 10,1800,{AT(HIT,1,12), AT(HIT,1,12), AT(EXP,4,6)}, 7, SP3(COLD_BOLT,DRAIN,HEAL), M_UNDEAD|M_EVIL|M_OPEN_DOOR|M_GOLD|M_ITEM, 10},
    {"Ancient red dragon",   'D', SPR_DRAGON_RED_A,42,2,100,10,90, 0,2800,{AT(CLAW,4,10), AT(CLAW,4,10), AT(BITE,6,10)}, 6, SP3(BR_FIRE,SCARE,CONF), M_DRAGON|M_EVIL|M_GOLD|M_ITEM, 80},
    {"Ancient multi-hued dragon",'D',SPR_DRAGON_MH,47,3,140,10,100,10,13000,{AT(CLAW,5,12), AT(CLAW,5,12), AT(BITE,7,12)}, 5, SP3(BR_FIRE,BR_COLD,BR_POIS), M_DRAGON|M_EVIL|M_GOLD|M_ITEM, 80},
    {"The Balrog of Moria",  'B', SPR_BALROG,  50, 1,150,15, 125, 10,55000,{AT(FIRE,10,12), AT(FIRE,10,12), AT(HIT,8,12)}, 4, SP3(BR_FIRE,FIRE_BOLT,SCARE), M_UNIQUE|M_FINAL|M_EVIL|M_OPEN_DOOR, 0},
};
const int k_n_mon = sizeof k_mon / sizeof k_mon[0];

// Moria's experience table (levels 2..40), times (race + class) experience factor / 100.
const int32_t k_exp_table[] = {
    10, 25, 45, 70, 100, 140, 200, 280, 380, 500, 650, 850, 1100, 1400, 1800, 2300, 2900, 3600, 4400,
    5400, 6800, 8400, 10200, 12500, 17500, 25000, 35000, 50000, 75000, 100000, 150000, 200000, 275000,
    350000, 450000, 550000, 700000, 850000, 1000000, 1250000, 1500000, 1800000, 2100000, 2400000,
    2700000, 3000000, 3500000, 4000000, 4500000, 5000000,
};
