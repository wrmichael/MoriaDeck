// What the game needs from the machine it runs on: the board (main/) or a PC (host/).
#pragma once
#include <stdbool.h>
#include <stdint.h>

enum { SND_HIT, SND_MISS, SND_HURT, SND_DIE, SND_GOLD, SND_DOOR, SND_STAIRS, SND_LEVEL, SND_SPELL, SND_WIN, SND_CLICK };

uint32_t plat_ms(void);
void plat_sound(int snd);
void plat_autosave(void);                 // save the game if a card is there
void plat_log(char level, const char *fmt, ...);   // 'E' error, 'W' warning, 'I' info: to the card's log

// Wi-Fi and downloads (the board; the PC pretends)
typedef struct { char ssid[33]; int rssi; bool secure; } WifiAp;
enum { NET_OFF, NET_CONNECTING, NET_CONNECTED, NET_FAILED, NET_NONE_SET };
int  plat_wifi_state(char *ip, int n, char *why, int wn);  // NET_*
void plat_wifi_join(const char *ssid, const char *pass);    // saves the network and joins it
int  plat_wifi_scan(WifiAp *out, int max);                  // blocking, a few seconds
void plat_wifi_hotspot(char *name, int n, char *pass, int pn);

// Writes n bytes to a file on the card; returns n, or -1. On the board it goes through a small buffer in
// internal RAM: writes straight from PSRAM came back damaged from this board's card (first hardware run).
int  plat_write(int fd, const void *buf, int n);

// Files on the card. Paths are relative to the game's folder (moriadeck/ on the card).
bool plat_card_ok(void);
const char *plat_path(const char *name);                    // full path of a file in the game's folder

// Asset download (runs in the background): 0 idle, 1 running, 2 done, 3 failed
void plat_download_start(void);
int  plat_download_state(int *pct, char *why, int n);

// Return to MultiDeck when it is on the board
bool plat_multideck(void);
void plat_multideck_return(void);

// music and settings
void plat_music_start(void);              // Fur Elise, on the splash screen
void plat_music_stop(void);
bool plat_music_playing(void);
int  plat_get_int(const char *key, int def);
void plat_set_int(const char *key, int v);
void plat_brightness(int pct);
