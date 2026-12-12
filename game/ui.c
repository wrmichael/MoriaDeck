// The touch screen (player 0). Immediate-mode: every frame is drawn whole, and a button reacts to the
// tap that lands on it while it is drawn.
//
//   splash (gold MoriaDeck by AC9HP, Fur Elise) -> card -> Wi-Fi -> download pictures -> title
//   title -> new character / continue -> game (view, messages, controls, stats, map)
//   overlays: bag, shop, spells, map, menu, settings, keyboard; tombstone; victory
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include "ui.h"
#include "gfx.h"
#include "r3d.h"
#include "world.h"
#include "sprites.h"
#include "plat.h"

#define ASSET_VERSION "1.0.0"

enum { S_SPLASH, S_CARD, S_NET, S_WIFI, S_DOWNLOAD, S_TITLE, S_CREATE, S_GAME, S_DEAD };
enum { OV_NONE, OV_BAG, OV_SHOP, OV_SPELLS, OV_MAP, OV_MENU, OV_SETTINGS, OV_WIN, OV_CONFIRM_NEW };

static int scr = S_SPLASH, ov = OV_NONE;
static uint32_t scr_ms, now;
static bool redraw = true;

// input
static int tap_x = -1, tap_y = -1;          // a new touch this frame
static bool finger;                          // finger down now
static int fx, fy;                           // where
static uint32_t down_ms, rep_ms;
static bool was_down;

// running state
static bool running;                         // a game is being played on this screen
static uint32_t stamp_last;
static int bag_sel = -1, bag_filter = 0, bag_tab = 0, shop_tab = 0;
static int scroll;                           // list scroll
static bool win_shown;
static char net_info[64];

// keyboard
static struct { bool on; char title[48]; char buf[64]; int max; bool secret; bool shift; int purpose; } kb;
enum { KB_NAME, KB_WIFIPASS };

// Wi-Fi list
static WifiAp aps[20];
static int naps = -1, ap_sel = -1;
static bool scan_pending;

// character creation
static int cc_race, cc_cls;
static char cc_name[16] = "Adventurer";

bool ui_running(void) { return running; }

static const char *const scr_names[] = {"splash", "card", "net", "wifi", "download", "title", "create", "game", "dead"};
static const char *const ov_names[] = {"", "bag", "shop", "spells", "map", "menu", "settings", "win", "confirm"};
// where the screen is, for the log ("game/map")
const char *ui_where(void)
{
    static char b[32];
    snprintf(b, sizeof b, "%s%s%s", scr_names[scr], ov ? "/" : "", ov_names[ov]);
    return b;
}

static bool peeked;                          // the title has looked at the saved game
static void go(int s) { scr = s; scr_ms = now; ov = OV_NONE; scroll = 0; redraw = true; if (s == S_TITLE) peeked = false; }

// ---- widgets -----------------------------------------------------------------------------------------
static bool inside(int x, int y, int w, int h, int px, int py) { return px >= x && py >= y && px < x + w && py < y + h; }

enum { B_NORM, B_GOLD, B_RED, B_OFF, B_SEL, B_DARK };
static bool button_ex(int x, int y, int w, int h, const char *label, int style, bool repeat)
{
    uint16_t bg = style == B_GOLD ? RGB(0x3a, 0x30, 0x18) : style == B_RED ? RGB(0x4a, 0x1c, 0x1c) :
                  style == B_SEL ? RGB(0x2c, 0x46, 0x5a) : style == B_DARK ? C_PAN : C_PAN2;
    uint16_t edge = style == B_GOLD ? C_GOLD : style == B_RED ? C_RED : style == B_SEL ? C_BLUE : C_LINE;
    uint16_t tc = style == B_OFF ? RGB(0x50, 0x5c, 0x64) : style == B_GOLD ? C_GOLD : C_TXT;
    bool pressed = finger && inside(x, y, w, h, fx, fy) && style != B_OFF;
    if (pressed) bg = g_mix(bg, C_WHITE, 40);
    g_round(x, y, w, h, 8, bg);
    g_round_outline(x, y, w, h, 8, edge);
    if (label && *label) {
        int f = h >= 44 && g_text_w(FN_MED, label) < w - 10 ? FN_MED : FN_SMALL;
        g_text_c(f, x + w / 2, y + (h - g_line_h(f)) / 2, tc, label);
    }
    if (style == B_OFF) return false;
    if (tap_x >= 0 && inside(x, y, w, h, tap_x, tap_y)) {
        tap_x = tap_y = -1;
        plat_sound(SND_CLICK);
        return true;
    }
    if (repeat && finger && inside(x, y, w, h, fx, fy) && now - down_ms > 420 && now - rep_ms >= 230) {
        rep_ms = now;
        return true;
    }
    return false;
}
static bool button(int x, int y, int w, int h, const char *label, int style) { return button_ex(x, y, w, h, label, style, false); }

static bool tapped(int x, int y, int w, int h)
{
    if (tap_x >= 0 && inside(x, y, w, h, tap_x, tap_y)) { tap_x = tap_y = -1; return true; }
    return false;
}

static void panel(int x, int y, int w, int h) { g_round(x, y, w, h, 10, C_PAN); g_round_outline(x, y, w, h, 10, C_LINE); }

static void bar(int x, int y, int w, int h, int v, int max, uint16_t c, const char *label)
{
    g_round(x, y, w, h, 4, RGB(0x10, 0x16, 0x1a));
    int f = max > 0 ? (int)((int64_t)w * (v < 0 ? 0 : v) / max) : 0;
    if (f > w) f = w;
    if (f > 0) g_round(x, y, f, h, 4, c);
    char b[48];
    snprintf(b, sizeof b, "%s %d / %d", label, v, max);
    g_text(FN_SMALL, x + 8, y + (h - g_line_h(FN_SMALL)) / 2, C_WHITE, b);
}

static void arrow(int cx, int cy, int d, uint16_t c)   // a solid triangle pointing up/right/down/left
{
    int s = 11;
    if (d == 0) g_tri(cx, cy - s, cx - s, cy + s / 2 + 2, cx + s, cy + s / 2 + 2, c);
    if (d == 2) g_tri(cx, cy + s, cx - s, cy - s / 2 - 2, cx + s, cy - s / 2 - 2, c);
    if (d == 3) g_tri(cx - s, cy, cx + s / 2 + 2, cy - s, cx + s / 2 + 2, cy + s, c);
    if (d == 1) g_tri(cx + s, cy, cx - s / 2 - 2, cy - s, cx - s / 2 - 2, cy + s, c);
}

// ---- keyboard ---------------------------------------------------------------------------------------------
static void kb_open(const char *title, const char *init, int max, bool secret, int purpose)
{
    memset(&kb, 0, sizeof kb);
    kb.on = true;
    snprintf(kb.title, sizeof kb.title, "%s", title);
    snprintf(kb.buf, sizeof kb.buf, "%s", init ? init : "");
    kb.max = max;
    kb.secret = secret;
    kb.purpose = purpose;
    redraw = true;
}

static void kb_done(bool ok);

static void kb_draw(void)
{
    g_shade(0, 0, SCR_W, SCR_H, 0, 170);
    panel(40, 40, SCR_W - 80, SCR_H - 80);
    g_text(FN_MED, 70, 60, C_GOLD, kb.title);
    g_round(70, 96, SCR_W - 140, 52, 8, RGB(0x0a, 0x0f, 0x12));
    char shown[70];
    int n = (int)strlen(kb.buf);
    if (kb.secret && !kb.shift) { for (int i = 0; i < n; i++) shown[i] = i == n - 1 ? kb.buf[i] : '*'; shown[n] = 0; }
    else snprintf(shown, sizeof shown, "%s", kb.buf);
    if ((now / 500) & 1) strcat(shown, "_");
    g_text(FN_MED, 84, 108, C_TXT, shown);
    static const char *rows_l[4] = {"1234567890", "qwertyuiop", "asdfghjkl'", "zxcvbnm,.-"};
    static const char *rows_u[4] = {"!@#$%^&*()", "QWERTYUIOP", "ASDFGHJKL\"", "ZXCVBNM;:_"};
    const char **rows = kb.shift ? rows_u : rows_l;
    int kw = 78, kh = 54, gap = 6, x0 = (SCR_W - (10 * kw + 9 * gap)) / 2, y0 = 166;
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 10; c++) {
            char lab[2] = {rows[r][c], 0};
            if (button(x0 + c * (kw + gap), y0 + r * (kh + gap), kw, kh, lab, B_NORM) && n < kb.max) {
                kb.buf[n] = rows[r][c]; kb.buf[n + 1] = 0; n++;
            }
        }
    int y = y0 + 4 * (kh + gap);
    if (button(x0, y, 160, kh, kb.shift ? "SHIFT on" : "Shift", kb.shift ? B_SEL : B_NORM)) kb.shift = !kb.shift;
    if (button(x0 + 168, y, 360, kh, "space", B_NORM) && n < kb.max) { kb.buf[n] = ' '; kb.buf[n + 1] = 0; }
    if (button(x0 + 536, y, 140, kh, "Delete", B_NORM) && n > 0) kb.buf[n - 1] = 0;
    if (button(x0 + 684, y, 150, kh, "OK", B_GOLD)) kb_done(true);
    if (button(SCR_W - 80 - 130, 56, 110, 34, "Cancel", B_DARK)) kb_done(false);
}

// ---- splash -------------------------------------------------------------------------------------------------
static void draw_splash(void)
{
    g_fill(0, 0, SCR_W, SCR_H, 0);
    int t = (int)(now - scr_ms);
    int a = t < 1200 ? t * 255 / 1200 : 255;
    const ImgHdr *h1 = (const ImgHdr *)logo_moriadeck_img, *h2 = (const ImgHdr *)logo_ac9hp_img;
    g_image_scaled(logo_moriadeck_img, (SCR_W - h1->w) / 2, 150, h1->w, h1->h, a);
    g_text_c(FN_MED, SCR_W / 2, 150 + h1->h + 18, g_mix(0, C_DIM, a), "a dungeon below the Misty Mountains");
    if (t > 1500) {
        int a2 = t < 2700 ? (t - 1500) * 255 / 1200 : 255;
        g_text_c(FN_SMALL, SCR_W / 2, 360, g_mix(0, C_GOLDD, a2), "by");
        g_image_scaled(logo_ac9hp_img, (SCR_W - h2->w) / 2, 386, h2->w, h2->h, a2);
    }
    g_text_c(FN_SMALL, SCR_W / 2, SCR_H - 34, RGB(0x50, 0x5c, 0x64), "after Moria by Robert Alan Koeneke (1983)   -   tap to continue");
    if (tapped(0, 0, SCR_W, SCR_H) || t > 16000 || (t > 4000 && !plat_music_playing())) {
        plat_music_stop();
        go(plat_card_ok() ? S_NET : S_CARD);
    }
}

// ---- card, Wi-Fi, download ---------------------------------------------------------------------------------------
static bool assets_ok(void) { return pak_ok() && !strcmp(pak_version(), ASSET_VERSION); }

static void draw_card(void)
{
    g_fill(0, 0, SCR_W, SCR_H, C_BG);
    g_text_c(FN_TITLE, SCR_W / 2, 120, C_GOLD, "No microSD card");
    g_text_c(FN_MED, SCR_W / 2, 200, C_TXT, "MoriaDeck keeps its pictures, music, saved game and log on the card.");
    g_text_c(FN_MED, SCR_W / 2, 232, C_DIM, "Put in a FAT32 card and tap Try again.");
    if (button(SCR_W / 2 - 230, 320, 220, 64, "Try again", B_GOLD)) {
        plat_card_ok();
        go(plat_card_ok() ? S_NET : S_CARD);
    }
    if (button(SCR_W / 2 + 10, 320, 220, 64, "Play without", B_NORM)) go(S_TITLE);
    g_text_c(FN_SMALL, SCR_W / 2, 410, C_DIM, "Without a card: plain colours, and the game is not saved.");
}

static void draw_net(void)
{
    // the Wi-Fi phase: wait for the home network, ask when there is none, then get the pictures if needed
    char ip[32] = "", why[64] = "";
    int st = plat_wifi_state(ip, sizeof ip, why, sizeof why);
    int t = (int)(now - scr_ms);
    g_fill(0, 0, SCR_W, SCR_H, C_BG);
    g_text_c(FN_TITLE, SCR_W / 2, 110, C_GOLD, "Wi-Fi");
    bool need = !assets_ok();
    if (st == NET_CONNECTED) {
        snprintf(net_info, sizeof net_info, "http://%s", ip);
        if (need) { plat_download_start(); go(S_DOWNLOAD); }
        else go(S_TITLE);
        return;
    }
    if (st == NET_CONNECTING && t < (need ? 25000 : 9000)) {
        g_text_c(FN_MED, SCR_W / 2, 220, C_TXT, "Joining your network...");
        g_text_c(FN_SMALL, SCR_W / 2, 256, C_DIM, why[0] ? why : "");
        int dots = (t / 300) % 8;
        for (int i = 0; i < 8; i++) g_round(SCR_W / 2 - 100 + i * 26, 300, 16, 16, 8, i == dots ? C_GOLD : C_LINE);
        if (button(SCR_W / 2 - 110, 400, 220, 60, "Skip", B_NORM)) go(need ? S_WIFI : S_TITLE);
        return;
    }
    if (!plat_get_int("wifi_ask", 1) && !need) { go(S_TITLE); return; }
    go(S_WIFI);
}

static void kb_done(bool ok)
{
    kb.on = false;
    redraw = true;
    if (!ok) return;
    if (kb.purpose == KB_NAME) snprintf(cc_name, sizeof cc_name, "%s", kb.buf[0] ? kb.buf : "Adventurer");
    if (kb.purpose == KB_WIFIPASS && ap_sel >= 0) {
        plat_wifi_join(aps[ap_sel].ssid, kb.buf);
        go(S_NET);
    }
}

static void draw_wifi(void)
{
    g_fill(0, 0, SCR_W, SCR_H, C_BG);
    g_text(FN_TITLE, 40, 30, C_GOLD, "Connect to Wi-Fi");
    char ip[32] = "", why[64] = "";
    int st = plat_wifi_state(ip, sizeof ip, why, sizeof why);
    const char *msg = st == NET_FAILED ? why : st == NET_NONE_SET ? "No home network is set up yet." : "Pick your network.";
    g_text(FN_MED, 40, 80, st == NET_FAILED ? C_AMB : C_TXT, msg);
    g_text_wrap(FN_SMALL, 40, 112, 560, C_DIM,
                "MoriaDeck uses Wi-Fi to download its pictures and music the first time, and so friends can join "
                "your game from a web browser.");
    if (naps < 0 && !scan_pending) { scan_pending = true; redraw = true; }
    panel(40, 170, 560, 340);
    if (scan_pending && naps < 0) g_text_c(FN_MED, 320, 320, C_DIM, "Looking for networks...");
    for (int i = 0; i < naps && i < 8; i++) {
        int y = 180 + i * 40;
        char b[64];
        snprintf(b, sizeof b, "%s%s", aps[i].ssid, aps[i].secure ? "" : "  (open)");
        if (button(50, y, 540, 36, "", ap_sel == i ? B_SEL : B_DARK)) {
            ap_sel = i;
            if (aps[i].secure) kb_open("Password for this network", "", 63, true, KB_WIFIPASS);
            else { plat_wifi_join(aps[i].ssid, ""); go(S_NET); return; }
        }
        g_text(FN_SMALL, 62, y + 8, C_TXT, b);
        int bars = aps[i].rssi > -55 ? 4 : aps[i].rssi > -67 ? 3 : aps[i].rssi > -78 ? 2 : 1;
        for (int k = 0; k < 4; k++) g_fill(560 + k * 6, y + 26 - k * 5, 4, 4 + k * 5, k < bars ? C_GREEN : C_LINE);
    }
    if (naps == 0) g_text_c(FN_MED, 320, 320, C_DIM, "No networks found.");
    if (button(40, 524, 180, 56, "Look again", B_NORM)) { naps = -1; scan_pending = true; }
    // right side: the hotspot, and skipping
    char hn[40], hp[40];
    plat_wifi_hotspot(hn, sizeof hn, hp, sizeof hp);
    panel(624, 170, 360, 230);
    g_text(FN_MED, 640, 184, C_GOLD, "Or use the hotspot");
    g_text(FN_SMALL, 640, 220, C_DIM, "Join this network from a phone:");
    g_text(FN_MED, 640, 246, C_TXT, hn);
    char b[64];
    snprintf(b, sizeof b, "password  %s", hp);
    g_text(FN_SMALL, 640, 280, C_TXT, b);
    g_text(FN_SMALL, 640, 310, C_DIM, "then open  http://192.168.4.1");
    g_text(FN_SMALL, 640, 334, C_DIM, "to play, or to set the home network.");
    if (button(624, 420, 360, 60, assets_ok() ? "Skip" : "Play without pictures", B_NORM)) go(S_TITLE);
    if (button(624, 490, 360, 50, "Don't ask again", B_DARK)) { plat_set_int("wifi_ask", 0); go(S_TITLE); }
}

static void draw_download(void)
{
    int pct = 0;
    char why[80] = "";
    int st = plat_download_state(&pct, why, sizeof why);
    g_fill(0, 0, SCR_W, SCR_H, C_BG);
    g_text_c(FN_TITLE, SCR_W / 2, 120, C_GOLD, "Getting the pictures");
    g_text_c(FN_MED, SCR_W / 2, 190, C_TXT, "Downloading MoriaDeck's pictures, fonts and music to the card.");
    g_text_c(FN_SMALL, SCR_W / 2, 222, C_DIM, "from wrmichael.github.io/MoriaDeck   (only the first time)");
    g_round(212, 280, 600, 30, 8, C_PAN2);
    if (pct > 0) g_round(212, 280, 600 * pct / 100, 30, 8, C_GOLD);
    char b[32];
    snprintf(b, sizeof b, "%d%%", pct);
    g_text_c(FN_MED, SCR_W / 2, 320, C_TXT, b);
    if (st == 2) {
        if (pak_load(plat_path("moria.pak")) && assets_ok()) { go(S_TITLE); return; }
        plat_log('E', "downloaded asset pack would not load");
        st = 3;
        snprintf(why, sizeof why, "The downloaded file is damaged.");
    }
    if (st == 3) {
        g_text_c(FN_MED, SCR_W / 2, 380, C_RED, why[0] ? why : "The download failed.");
        if (button(SCR_W / 2 - 230, 440, 220, 60, "Try again", B_GOLD)) plat_download_start();
        if (button(SCR_W / 2 + 10, 440, 220, 60, "Play without", B_NORM)) go(S_TITLE);
    }
    redraw = true;
}

// ---- title and character creation ------------------------------------------------------------------------------------
static bool save_there(void) { return plat_card_ok() && access(plat_path("save.dat"), F_OK) == 0; }

static void draw_title(void)
{
    g_fill(0, 0, SCR_W, SCR_H, 0);
    const uint8_t *img = pak_get("title", NULL);
    if (img) { const ImgHdr *h = (const ImgHdr *)img; g_image(img, (SCR_W - h->w) / 2, 30); }
    else { const ImgHdr *h = (const ImgHdr *)logo_moriadeck_img; g_image(logo_moriadeck_img, (SCR_W - h->w) / 2, 60); }
    static char cont[80];
    if (!peeked) {
        peeked = true;
        cont[0] = 0;
        if (save_there() && game_load(plat_path("save.dat")) && W.pl[0].active && !W.pl[0].dead) {
            Player *p = &W.pl[0];
            snprintf(cont, sizeof cont, "Continue: %s, level %d %s, %d ft", p->name, p->lvl, k_classes[p->cls].name, W.depth * 50);
        }
    }
    int y = 300;
    if (cont[0]) {
        if (button(262, y, 500, 64, cont, B_GOLD)) {
            running = true;
            win_shown = W.pl[0].winner;
            if (!W.started) game_start();
            go(S_GAME);
            return;
        }
        y += 76;
    }
    if (button(262, y, 500, 60, "New character", cont[0] ? B_NORM : B_GOLD)) {
        if (cont[0]) ov = OV_CONFIRM_NEW; else go(S_CREATE);
    }
    y += 72;
    if (button(262, y, 245, 54, "Wi-Fi", B_NORM)) { naps = -1; go(S_WIFI); }
    if (button(517, y, 245, 54, plat_multideck() ? "MultiDeck" : "Settings", B_NORM)) {
        if (plat_multideck()) plat_multideck_return(); else ov = OV_SETTINGS;
    }
    char ip[32] = "", why[64];
    if (plat_wifi_state(ip, sizeof ip, why, sizeof why) == NET_CONNECTED)
        snprintf(net_info, sizeof net_info, "Friends can join at  http://%s", ip);
    else { char hn[40], hp[40]; plat_wifi_hotspot(hn, sizeof hn, hp, sizeof hp); snprintf(net_info, sizeof net_info, "Hotspot %s:  http://192.168.4.1", hn); }
    g_text_c(FN_SMALL, SCR_W / 2, SCR_H - 52, C_DIM, net_info);
    g_text_c(FN_SMALL, SCR_W / 2, SCR_H - 28, RGB(0x50, 0x5c, 0x64), pak_ok() ? "MoriaDeck by AC9HP" : "MoriaDeck by AC9HP   (pictures not downloaded: plain colours)");
}

static void draw_confirm_new(void)
{
    {
        g_shade(0, 0, SCR_W, SCR_H, 0, 160);
        panel(212, 200, 600, 220);
        g_text_c(FN_MED, SCR_W / 2, 230, C_TXT, "A new character replaces the saved one.");
        g_text_c(FN_SMALL, SCR_W / 2, 266, C_DIM, "(Download it first from the web page to keep it.)");
        if (button(262, 320, 240, 60, "Replace it", B_RED)) go(S_CREATE);
        if (button(522, 320, 240, 60, "Keep it", B_NORM)) ov = OV_NONE;
    }
}

static void draw_create(void)
{
    g_fill(0, 0, SCR_W, SCR_H, C_BG);
    g_text(FN_TITLE, 30, 20, C_GOLD, "A new adventurer");
    g_text(FN_SMALL, 30, 74, C_DIM, "Name");
    if (button(90, 66, 300, 40, cc_name, B_DARK)) kb_open("Your name", cc_name, 15, false, KB_NAME);
    g_text(FN_MED, 30, 124, C_GOLD, "Race");
    for (int i = 0; i < k_n_races; i++)
        if (button(30 + (i % 4) * 150, 156 + (i / 4) * 58, 142, 50, k_races[i].name, cc_race == i ? B_SEL : B_NORM)) cc_race = i;
    g_text(FN_MED, 30, 290, C_GOLD, "Class");
    for (int i = 0; i < k_n_classes; i++)
        if (button(30 + (i % 3) * 200, 322 + (i / 3) * 58, 190, 50, k_classes[i].name, cc_cls == i ? B_SEL : B_NORM)) cc_cls = i;
    // what it means
    panel(660, 66, 334, 400);
    g_text(FN_MED, 680, 80, C_TXT, k_races[cc_race].name);
    g_text(FN_MED, 680 + g_text_w(FN_MED, k_races[cc_race].name) + 8, 80, C_GOLD, k_classes[cc_cls].name);
    for (int s = 0; s < ST_N; s++) {
        int v = k_races[cc_race].adj[s] + k_classes[cc_cls].adj[s];
        char b[32];
        snprintf(b, sizeof b, "%s  %+d", k_stat_names[s], v);
        g_text(FN_SMALL, 680, 120 + s * 26, v > 0 ? C_GREEN : v < 0 ? C_RED : C_TXT, b);
    }
    char b[80];
    snprintf(b, sizeof b, "Hit dice  d%d", k_races[cc_race].hitdie + k_classes[cc_cls].hitdie);
    g_text(FN_SMALL, 680, 260, C_TXT, b);
    snprintf(b, sizeof b, "Experience  %d%%", k_races[cc_race].expfact + k_classes[cc_cls].expfact);
    g_text(FN_SMALL, 680, 286, C_TXT, b);
    static const char *magic[] = {"No spells", "Mage spells (INT)", "Priest prayers (WIS)"};
    g_text(FN_SMALL, 680, 312, C_TXT, magic[k_classes[cc_cls].magic]);
    static const char *tips[] = {
        "Strong in a fight and hard to kill. Simple to play: walk up and hit things.",
        "Weak at first, deadly later. Magic Missile from level 1; keep your distance.",
        "Heals, blesses and lights the way; fights with blunt weapons.",
        "Quick and sneaky, learns some mage spells from level 5.",
        "A good fighter who learns mage spells from level 3.",
        "A holy warrior with priest prayers from level 1.",
    };
    g_text_wrap(FN_SMALL, 680, 346, 300, C_DIM, tips[cc_cls]);
    if (button(30, 520, 200, 60, "Back", B_NORM)) go(S_TITLE);
    if (button(660, 500, 334, 76, "Enter the town", B_GOLD)) {
        game_init(plat_ms() * 2654435761u ^ 0x5EED);
        game_new_player(0, cc_name, cc_race, cc_cls, 0);
        W.pl[0].present = true;
        game_start();
        running = true;
        win_shown = false;
        plat_autosave();
        go(S_GAME);
    }
}

// ---- the game screen ------------------------------------------------------------------------------------------------
#define VX 8
#define VY 8
#define VW 640
#define VH 400
#define PX 660

static void draw_messages(const Player *p)
{
    g_fill(VX, 412, VW, 68, C_BG);
    int n = p->msg_seq < 3 ? (int)p->msg_seq : 3;
    for (int i = 0; i < n; i++) {
        uint32_t idx = p->msg_seq - n + i;
        uint16_t c = i == n - 1 ? C_TXT : C_DIM;
        g_text(FN_SMALL, VX + 4, 414 + i * 21, c, p->msg[idx % MSG_N]);
    }
}

// the map, cell pixels per square; when it does not fit in w x h, a window around the player
static void minimap(int x0, int y0, int w, int h, int cell, int pid)
{
    const Player *p = &W.pl[pid];
    int cw = w / cell, ch = h / cell;
    int mx0 = 0, my0 = 0;
    if (cw < MAP_W) { mx0 = p->x - cw / 2; if (mx0 < 0) mx0 = 0; if (mx0 > MAP_W - cw) mx0 = MAP_W - cw; } else { x0 += (w - MAP_W * cell) / 2; cw = MAP_W; }
    if (ch < MAP_H) { my0 = p->y - ch / 2; if (my0 < 0) my0 = 0; if (my0 > MAP_H - ch) my0 = MAP_H - ch; } else { y0 += (h - MAP_H * cell) / 2; ch = MAP_H; }
#define IN(x, y) ((x) >= mx0 && (y) >= my0 && (x) < mx0 + cw && (y) < my0 + ch)
#define SX(x) (x0 + ((x) - mx0) * cell)
#define SY(y) (y0 + ((y) - my0) * cell)
    for (int y = my0; y < my0 + ch; y++)
        for (int x = mx0; x < mx0 + cw; x++) {
            if (!(W.flag[y][x] & F_SEEN)) continue;
            int t = W.map[y][x];
            uint16_t c = t == T_FLOOR || t == T_OPEN ? RGB(0x2e, 0x34, 0x38) : t == T_GRASS ? RGB(0x24, 0x48, 0x22) :
                         t == T_ROAD ? RGB(0x5a, 0x4c, 0x3a) : t == T_STAIR_DN || t == T_STAIR_UP ? C_AMB :
                         t == T_DOOR ? RGB(0x9a, 0x60, 0x2a) : t_shop(t) ? C_GOLD : t_treasure(t) ? RGB(0xc0, 0x9a, 0x30) :
                         t == T_MAGMA ? RGB(0x6a, 0x30, 0x22) : t == T_QUARTZ ? RGB(0x9a, 0x9a, 0xa4) :
                         t == T_TREE ? RGB(0x1a, 0x6a, 0x1a) : t == T_RUBBLE ? RGB(0x6a, 0x60, 0x50) : RGB(0x5c, 0x5c, 0x60);
            if ((W.flag[y][x] & F_TFOUND) && (W.flag[y][x] & F_TRAP)) c = C_RED;
            g_fill(SX(x), SY(y), cell, cell, c);
            if (t_shop(t) && cell >= 7) { char n[2] = {(char)('1' + t - T_SHOP1), 0}; g_text_c(FN_SMALL, SX(x) + cell / 2, SY(y) + cell / 2 - 9, 0, n); }
        }
    for (int i = 0; i < MAX_FLOOR; i++) {
        const FloorItem *f = &W.floor[i];
        if (f->it.kind && IN(f->x, f->y) && (W.flag[f->y][f->x] & F_SEEN) && cell_lit_for(pid, f->x, f->y))
            g_fill(SX(f->x) + cell / 4, SY(f->y) + cell / 4, (cell + 1) / 2, (cell + 1) / 2, C_GOLD);
    }
    for (int i = 0; i < MAX_MON; i++)
        if (W.mon[i].race && IN(W.mon[i].x, W.mon[i].y) && mon_visible(pid, &W.mon[i])) g_fill(SX(W.mon[i].x), SY(W.mon[i].y), cell, cell, C_RED);
    for (int i = 0; i < MAX_PLAYERS; i++) {
        const Player *q = &W.pl[i];
        if (!q->present || q->dead || !IN(q->x, q->y)) continue;
        int cx = SX(q->x) + cell / 2, cy = SY(q->y) + cell / 2;
        uint16_t c = i == pid ? C_WHITE : C_BLUE;
        static const int dx[4] = {0, 1, 0, -1}, dy[4] = {-1, 0, 1, 0};
        int s = cell < 5 ? 5 : cell;
        g_fill(cx - s / 2, cy - s / 2, s, s, c);
        g_tri(cx + dx[q->dir] * s, cy + dy[q->dir] * s, cx + dy[q->dir] * s / 2, cy - dx[q->dir] * s / 2, cx - dy[q->dir] * s / 2, cy + dx[q->dir] * s / 2, i == pid ? C_GOLD : C_BLUE);
    }
#undef IN
#undef SX
#undef SY
}

static void draw_stats(const Player *p)
{
    char b[96];
    g_fill(PX - 4, 0, SCR_W - PX + 4, SCR_H, C_BG);
    panel(PX, 8, SCR_W - PX - 8, 316);
    g_text(FN_MED, PX + 12, 16, C_GOLD, p->name);
    snprintf(b, sizeof b, "Level %d %s %s", p->lvl, k_races[p->race].name, k_classes[p->cls].name);
    g_text(FN_SMALL, PX + 12, 44, C_TXT, b);
    int bw = SCR_W - PX - 32;
    bar(PX + 12, 70, bw, 22, p->chp, p->mhp, p->chp < p->mhp / 4 ? C_RED : RGB(0x2e, 0x9a, 0x5a), "HP");
    if (p->mmp) bar(PX + 12, 96, bw, 22, p->cmp, p->mmp, RGB(0x3a, 0x6a, 0xc0), "MP");
    int xp_need = exp_needed(p);
    snprintf(b, sizeof b, "EXP %ld / %d", (long)p->exp, xp_need);
    g_text(FN_SMALL, PX + 12, 124, C_DIM, b);
    for (int s = 0; s < ST_N; s++) {
        snprintf(b, sizeof b, "%s %d", k_stat_names[s], p->stat[s]);
        g_text(FN_SMALL, PX + 12 + (s % 3) * 110, 150 + (s / 3) * 22, p->stat[s] < p->stat_max[s] ? C_AMB : C_TXT, b);
    }
    snprintf(b, sizeof b, "AC %d", player_ac(p));
    g_text(FN_SMALL, PX + 232, 172, C_TXT, b);
    snprintf(b, sizeof b, "Gold %ld", (long)p->gold);
    g_text(FN_SMALL, PX + 12, 200, C_GOLD, b);
    if (W.depth) snprintf(b, sizeof b, "%d ft (level %d)", W.depth * 50, W.depth); else snprintf(b, sizeof b, "Town");
    g_text(FN_SMALL, PX + 150, 200, C_TXT, b);
    const Item *l = &p->eq[EQ_LIGHT];
    if (l->kind) snprintf(b, sizeof b, "Light %ld", (long)l->pval); else snprintf(b, sizeof b, "No light!");
    g_text(FN_SMALL, PX + 12, 224, l->kind && l->pval > 300 ? C_TXT : C_AMB, b);
    g_text(FN_SMALL, PX + 150, 224, p->food < 500 ? C_AMB : C_DIM, p->food < 0 ? "Weak" : p->food < 500 ? "Hungry" : "Fed");
    // status
    b[0] = 0;
    if (p->poisoned) strcat(b, "Poisoned ");
    if (p->blind) strcat(b, "Blind ");
    if (p->confused) strcat(b, "Confused ");
    if (p->afraid) strcat(b, "Afraid ");
    if (p->paralyzed) strcat(b, "Paralysed ");
    if (p->fast) strcat(b, "Fast ");
    if (p->blessed) strcat(b, "Blessed ");
    if (p->hero) strcat(b, "Hero ");
    if (p->recall) strcat(b, "Recall ");
    if (p->resting) strcat(b, "Resting ");
    if (p->digging) strcat(b, "Digging ");
    g_text(FN_SMALL, PX + 12, 248, C_AMB, b);
    // party
    int y = 274;
    for (int i = 0; i < MAX_PLAYERS && y < 320; i++) {
        const Player *q = &W.pl[i];
        if (q == p || !q->active || !q->present) continue;
        snprintf(b, sizeof b, "%s (%s %d)  %d%%", q->name, k_classes[q->cls].name, q->lvl, q->dead ? 0 : q->chp * 100 / (q->mhp ? q->mhp : 1));
        g_text(FN_SMALL, PX + 12, y, q->dead ? C_RED : C_BLUE, b);
        y += 20;
    }
    panel(PX, 332, SCR_W - PX - 8, 260);
    minimap(PX + 6, 338, SCR_W - PX - 20, 248, W.depth ? 5 : 8, 0);
    if (tapped(PX, 332, SCR_W - PX - 8, 260)) ov = OV_MAP;
}

static void act(int a, int arg) { game_queue(0, a, arg); redraw = true; }

static void draw_controls(const Player *p)
{
    g_fill(0, 482, PX - 4, SCR_H - 482, C_BG);
    int bx = 8, by = 486, w = 62, h = 50, gp = 4;
    // movement pad: turn, forward, turn / strafe, back, strafe
    if (button_ex(bx, by, w, h, "", B_NORM, true)) act(ACT_TURNL, 0);
    g_text_c(FN_SMALL, bx + w / 2, by + 6, C_DIM, "turn");
    arrow(bx + w / 2, by + 34, 3, C_TXT);
    if (button_ex(bx + w + gp, by, w, h, "", B_NORM, true)) act(ACT_FWD, 0);
    arrow(bx + w + gp + w / 2, by + h / 2, 0, C_GOLD);
    if (button_ex(bx + 2 * (w + gp), by, w, h, "", B_NORM, true)) act(ACT_TURNR, 0);
    g_text_c(FN_SMALL, bx + 2 * (w + gp) + w / 2, by + 6, C_DIM, "turn");
    arrow(bx + 2 * (w + gp) + w / 2, by + 34, 1, C_TXT);
    by += h + gp;
    if (button_ex(bx, by, w, h, "", B_NORM, true)) act(ACT_SLEFT, 0);
    arrow(bx + w / 2, by + h / 2, 3, C_GOLD);
    if (button_ex(bx + w + gp, by, w, h, "", B_NORM, true)) act(ACT_BACK, 0);
    arrow(bx + w + gp + w / 2, by + h / 2, 2, C_GOLD);
    if (button_ex(bx + 2 * (w + gp), by, w, h, "", B_NORM, true)) act(ACT_SRIGHT, 0);
    arrow(bx + 2 * (w + gp) + w / 2, by + h / 2, 1, C_GOLD);
    // actions
    int ax = 214, aw = 82, ag = 4;
    int t = W.map[p->y][p->x];
    bool stairs = t == T_STAIR_DN || t == T_STAIR_UP;
    by = 486;
    if (button(ax, by, aw, h, t == T_STAIR_UP ? "Up" : "Stairs", stairs ? B_GOLD : B_OFF)) act(ACT_STAIRS, 0);
    if (button(ax + (aw + ag), by, aw, h, "Rest", B_NORM)) act(ACT_REST, 0);
    if (button_ex(ax + 2 * (aw + ag), by, aw, h, "Dig", B_NORM, true)) act(ACT_DIG, 0);
    if (button(ax + 3 * (aw + ag), by, aw, h, "Cast", k_classes[p->cls].magic && p->mmp ? B_NORM : B_OFF)) { ov = OV_SPELLS; scroll = 0; }
    if (button(ax + 4 * (aw + ag), by, aw, h, "Search", B_NORM)) act(ACT_SEARCH, 0);
    by += h + gp;
    if (button(ax, by, aw, h, "Bag", B_NORM)) { ov = OV_BAG; bag_filter = 0; bag_sel = -1; bag_tab = 0; }
    if (button(ax + (aw + ag), by, aw, h, "Quaff", B_NORM)) { ov = OV_BAG; bag_filter = IC_POTION; bag_sel = -1; bag_tab = 0; }
    if (button(ax + 2 * (aw + ag), by, aw, h, "Read", B_NORM)) { ov = OV_BAG; bag_filter = IC_SCROLL; bag_sel = -1; bag_tab = 0; }
    if (button(ax + 3 * (aw + ag), by, aw, h, "Map", B_NORM)) ov = OV_MAP;
    if (button(ax + 4 * (aw + ag), by, aw, h, "Menu", B_NORM)) ov = OV_MENU;
}

static void view_taps(void)
{
    // the view itself: left / right edges turn, upper middle steps forward, lower middle steps back
    if (tap_x < 0 || !inside(VX, VY, VW, VH, tap_x, tap_y)) return;
    int rx = tap_x - VX, ry = tap_y - VY;
    tap_x = -1;
    if (rx < VW / 4) act(ACT_TURNL, 0);
    else if (rx > VW * 3 / 4) act(ACT_TURNR, 0);
    else if (ry < VH * 2 / 3) act(ACT_FWD, 0);
    else act(ACT_BACK, 0);
}

// ---- overlays ----------------------------------------------------------------------------------------------------------
static bool item_matches(const Item *it, int filter)
{
    if (!filter) return true;
    int c = k_items[it->kind].cls;
    if (filter == IC_POTION) return c == IC_POTION;
    if (filter == IC_SCROLL) return c == IC_SCROLL;
    return c == filter;
}

static void draw_bag(Player *p)
{
    char b[96];
    g_shade(VX, VY, PX - 12, SCR_H - 16, 0, 200);
    panel(VX, VY, PX - 12, SCR_H - 16);
    const char *title = bag_filter == IC_POTION ? "Quaff a potion" : bag_filter == IC_SCROLL ? "Read a scroll" : "Your bag";
    g_text(FN_MED, VX + 16, VY + 10, C_GOLD, title);
    if (!bag_filter) {
        if (button(VX + 300, VY + 6, 150, 36, "Carried", bag_tab == 0 ? B_SEL : B_DARK)) { bag_tab = 0; bag_sel = -1; }
        if (button(VX + 456, VY + 6, 150, 36, "Worn", bag_tab == 1 ? B_SEL : B_DARK)) { bag_tab = 1; bag_sel = -1; }
    }
    int y = VY + 52, rows = 0;
    if (bag_tab == 0) {
        for (int i = 0; i < INV_MAX; i++) {
            const Item *it = &p->inv[i];
            if (!it->kind || !item_matches(it, bag_filter)) continue;
            if (rows >= 18) break;
            if (button(VX + 12, y, PX - 48, 26, "", bag_sel == i ? B_SEL : B_DARK)) bag_sel = i;
            g_text(FN_SMALL, VX + 22, y + 4, C_TXT, item_name(it, b, sizeof b));
            y += 28; rows++;
        }
        if (!rows) g_text(FN_MED, VX + 22, y + 10, C_DIM, bag_filter ? "You have none." : "Your bag is empty.");
    } else {
        static const char *slot[EQ_MAX] = {"Weapon", "Body", "Shield", "Head", "Hands", "Feet", "Cloak", "Light", "Ring"};
        for (int i = 0; i < EQ_MAX; i++) {
            if (button(VX + 12, y, PX - 48, 30, "", bag_sel == i ? B_SEL : B_DARK) && p->eq[i].kind) bag_sel = i;
            g_text(FN_SMALL, VX + 22, y + 6, C_DIM, slot[i]);
            g_text(FN_SMALL, VX + 110, y + 6, p->eq[i].kind ? C_TXT : C_LINE, p->eq[i].kind ? item_name(&p->eq[i], b, sizeof b) : "-");
            y += 34;
        }
    }
    int by = SCR_H - 74;
    if (bag_tab == 0 && bag_sel >= 0 && p->inv[bag_sel].kind) {
        int c = k_items[p->inv[bag_sel].kind].cls;
        const char *verb = c == IC_POTION ? "Quaff" : c == IC_SCROLL ? "Read" : c == IC_FOOD ? "Eat" : c == IC_WAND ? "Aim" :
                           c == IC_FLASK ? "Fill lamp" : c == IC_WEAPON || c == IC_DIGGER ? "Wield" : "Wear";
        if (button(VX + 12, by, 150, 54, verb, B_GOLD)) { act(ACT_USE, bag_sel); ov = OV_NONE; }
        if (button(VX + 170, by, 130, 54, "Drop", B_NORM)) { act(ACT_DROP, bag_sel); ov = OV_NONE; }
        if (p->shop >= 0) {
            Item one = p->inv[bag_sel]; one.num = 1;
            snprintf(b, sizeof b, "Sell %d", item_price(&one, true));
            if (button(VX + 308, by, 150, 54, b, B_NORM)) { act(ACT_SELL, bag_sel); bag_sel = -1; }
        }
    }
    if (bag_tab == 1 && bag_sel >= 0 && p->eq[bag_sel].kind)
        if (button(VX + 12, by, 180, 54, "Take off", B_GOLD)) { act(ACT_TAKEOFF, bag_sel); bag_sel = -1; }
    if (button(PX - 160, by, 130, 54, "Close", B_NORM)) ov = p->shop >= 0 ? OV_SHOP : OV_NONE;
}

static void draw_shop(Player *p)
{
    char b[96];
    g_shade(VX, VY, PX - 12, SCR_H - 16, 0, 200);
    panel(VX, VY, PX - 12, SCR_H - 16);
    g_text(FN_MED, VX + 16, VY + 10, C_GOLD, k_shop_names[p->shop]);
    snprintf(b, sizeof b, "You have %ld gold", (long)p->gold);
    g_text(FN_SMALL, VX + 330, VY + 14, C_TXT, b);
    if (button(VX + 12, VY + 46, 150, 36, "Buy", shop_tab == 0 ? B_SEL : B_DARK)) shop_tab = 0;
    if (button(VX + 168, VY + 46, 150, 36, "Sell", shop_tab == 1 ? B_SEL : B_DARK)) shop_tab = 1;
    int y = VY + 92;
    if (shop_tab == 0) {
        Shop *s = &W.shop[p->shop];
        for (int i = 0; i < s->n; i++) {
            Item it = make_item(s->kind[i], 0);
            it.num = 1; it.tohit = it.todam = 0;
            if (k_items[it.kind].cls != IC_RING) it.toac = 0;
            int price = item_price(&it, false);
            if (button(VX + 12, y, PX - 48, 28, "", B_DARK)) act(ACT_BUY, i);
            g_text(FN_SMALL, VX + 22, y + 5, price <= p->gold ? C_TXT : C_DIM, item_name(&it, b, sizeof b));
            snprintf(b, sizeof b, "%d", price);
            g_text(FN_SMALL, PX - 40 - g_text_w(FN_SMALL, b), y + 5, C_GOLD, b);
            y += 30;
        }
        g_text(FN_SMALL, VX + 16, SCR_H - 100, C_DIM, "Tap an item to buy one.");
    } else {
        for (int i = 0; i < INV_MAX; i++) {
            const Item *it = &p->inv[i];
            if (!it->kind) continue;
            Item one = *it; one.num = 1;
            int price = item_price(&one, true);
            if (button(VX + 12, y, PX - 48, 26, "", B_DARK)) act(ACT_SELL, i);
            g_text(FN_SMALL, VX + 22, y + 4, C_TXT, item_name(it, b, sizeof b));
            snprintf(b, sizeof b, "%d", price);
            g_text(FN_SMALL, PX - 40 - g_text_w(FN_SMALL, b), y + 4, price ? C_GOLD : C_DIM, b);
            y += 28;
            if (y > SCR_H - 110) break;
        }
        g_text(FN_SMALL, VX + 16, SCR_H - 100, C_DIM, "Tap an item to sell one. Shops buy only their own kind of goods.");
    }
    if (button(VX + 12, SCR_H - 74, 180, 54, "Bag", B_NORM)) { ov = OV_BAG; bag_filter = 0; bag_tab = 0; bag_sel = -1; }
    if (button(PX - 200, SCR_H - 74, 170, 54, "Leave", B_GOLD)) { act(ACT_LEAVE_SHOP, 0); ov = OV_NONE; }
}

static void draw_spells(Player *p)
{
    char b[96];
    g_shade(VX, VY, PX - 12, SCR_H - 16, 0, 200);
    panel(VX, VY, PX - 12, SCR_H - 16);
    g_text(FN_MED, VX + 16, VY + 10, C_GOLD, k_classes[p->cls].magic == MAGIC_DIVINE ? "Pray" : "Cast a spell");
    snprintf(b, sizeof b, "Mana %d / %d", p->cmp, p->mmp);
    g_text(FN_SMALL, VX + 330, VY + 14, C_TXT, b);
    int y = VY + 52;
    for (int i = 0; i < k_n_spells; i++) {
        const Spell *s = &k_spells[i];
        if (s->magic != k_classes[p->cls].magic || s->level[p->cls] > 50) continue;
        bool known = s->level[p->cls] <= p->lvl;
        bool can = known && p->cmp >= s->mana;
        if (button(VX + 12, y, PX - 48, 30, "", can ? B_DARK : B_OFF) && can) { act(ACT_CAST, i); ov = OV_NONE; }
        g_text(FN_SMALL, VX + 22, y + 6, known ? (can ? C_TXT : C_DIM) : C_LINE, s->name);
        snprintf(b, sizeof b, known ? "%d mana" : "level %d", known ? s->mana : s->level[p->cls]);
        g_text(FN_SMALL, PX - 40 - g_text_w(FN_SMALL, b), y + 6, known ? C_BLUE : C_LINE, b);
        y += 32;
        if (y > SCR_H - 90) break;
    }
    g_text(FN_SMALL, VX + 16, SCR_H - 64, C_DIM, "Bolts and balls fly the way you face.");
    if (button(PX - 160, SCR_H - 74, 130, 54, "Close", B_NORM)) ov = OV_NONE;
}

static void draw_map(void)
{
    g_shade(0, 0, SCR_W, SCR_H, 0, 220);
    panel(8, 8, SCR_W - 16, SCR_H - 16);
    int cell = 9, mw = MAP_W * cell;
    minimap(24, 12, mw, SCR_H - 24, cell, 0);
    char b[64];
    g_text(FN_MED, mw + 44, 24, C_GOLD, W.depth ? "The mines" : "The town");
    if (W.depth) { snprintf(b, sizeof b, "%d ft  (level %d)", W.depth * 50, W.depth); g_text(FN_SMALL, mw + 44, 56, C_TXT, b); }
    static const struct { uint16_t c; const char *n; } key[] = {
        {C_WHITE, "you"}, {C_BLUE, "party"}, {C_RED, "monster"}, {C_GOLD, "thing / shop"}, {C_AMB, "stairs"},
        {RGB(0x9a, 0x60, 0x2a), "door"}, {RGB(0xc0, 0x9a, 0x30), "treasure vein"},
    };
    for (int i = 0; i < 7; i++) {
        g_fill(mw + 44, 100 + i * 28, 14, 14, key[i].c);
        g_text(FN_SMALL, mw + 66, 96 + i * 28, C_TXT, key[i].n);
    }
    if (button(SCR_W - 200, SCR_H - 80, 170, 56, "Close", B_NORM) || tapped(0, 0, SCR_W, SCR_H)) ov = OV_NONE;
}

static void draw_settings(void)
{
    g_shade(0, 0, SCR_W, SCR_H, 0, 200);
    panel(162, 80, 700, 440);
    g_text(FN_MED, 190, 96, C_GOLD, "Settings");
    int br = plat_get_int("bright", 80), snd = plat_get_int("sound", 1);
    char b[48];
    snprintf(b, sizeof b, "Brightness %d%%", br);
    g_text(FN_MED, 190, 150, C_TXT, b);
    if (button(500, 140, 80, 48, "-", B_NORM) && br > 20) { br -= 10; plat_set_int("bright", br); plat_brightness(br); }
    if (button(590, 140, 80, 48, "+", B_NORM) && br < 100) { br += 10; plat_set_int("bright", br); plat_brightness(br); }
    g_text(FN_MED, 190, 214, C_TXT, "Sound");
    if (button(500, 204, 170, 48, snd ? "On" : "Off", snd ? B_SEL : B_NORM)) plat_set_int("sound", !snd);
    g_text(FN_MED, 190, 278, C_TXT, "Ask for Wi-Fi at start");
    int ask = plat_get_int("wifi_ask", 1);
    if (button(500, 268, 170, 48, ask ? "Yes" : "No", ask ? B_SEL : B_NORM)) plat_set_int("wifi_ask", !ask);
    if (button(190, 340, 230, 56, "Wi-Fi networks", B_NORM)) { naps = -1; go(S_WIFI); return; }
    if (plat_multideck() && button(440, 340, 230, 56, "Back to MultiDeck", B_NORM)) { if (running) plat_autosave(); plat_multideck_return(); }
    if (button(680, 450, 160, 56, "Close", B_GOLD)) ov = scr == S_GAME ? OV_MENU : OV_NONE;
}

static void draw_menu(void)
{
    g_shade(0, 0, SCR_W, SCR_H, 0, 180);
    panel(262, 70, 500, 460);
    g_text(FN_MED, 290, 86, C_GOLD, "Menu");
    g_text(FN_SMALL, 290, 120, C_DIM, net_info);
    if (button(290, 150, 444, 56, "Save the game", B_NORM)) { plat_autosave(); game_msg(0, "Game saved."); ov = OV_NONE; }
    if (button(290, 216, 444, 56, "Settings", B_NORM)) ov = OV_SETTINGS;
    if (button(290, 282, 444, 56, "Save and go to the title", B_NORM)) { plat_autosave(); running = false; W.started = false; go(S_TITLE); return; }
    if (plat_multideck() && button(290, 348, 444, 56, "Save and go back to MultiDeck", B_NORM)) { plat_autosave(); plat_multideck_return(); }
    if (button(290, 450, 444, 60, "Back to the game", B_GOLD)) ov = OV_NONE;
}

static void draw_dead(void)
{
    Player *p = &W.pl[0];
    g_fill(0, 0, SCR_W, SCR_H, 0);
    const uint8_t *tomb = pak_get("tomb", NULL);
    int cx = SCR_W / 2;
    if (tomb) { const ImgHdr *h = (const ImgHdr *)tomb; g_image(tomb, cx - h->w / 2, 20); }
    else { g_round(cx - 190, 40, 380, 460, 150, RGB(0x6a, 0x6a, 0x70)); g_fill(cx - 220, 480, 440, 40, RGB(0x30, 0x40, 0x22)); }
    char b[80];
    g_text_c(FN_TITLE, cx, 120, RGB(0x20, 0x20, 0x24), "R I P");
    g_text_c(FN_MED, cx, 190, RGB(0x10, 0x10, 0x14), p->name);
    snprintf(b, sizeof b, "the %s %s", k_races[p->race].name, k_classes[p->cls].name);
    g_text_c(FN_SMALL, cx, 222, RGB(0x20, 0x20, 0x24), b);
    snprintf(b, sizeof b, "Level %d   %ld Exp   %ld Au", p->lvl, (long)p->exp, (long)p->gold);
    g_text_c(FN_SMALL, cx, 256, RGB(0x20, 0x20, 0x24), b);
    snprintf(b, sizeof b, "Killed on level %d (%d ft)", W.depth, W.depth * 50);
    g_text_c(FN_SMALL, cx, 290, RGB(0x20, 0x20, 0x24), b);
    g_text_c(FN_SMALL, cx, 316, RGB(0x20, 0x20, 0x24), "by");
    g_text_c(FN_SMALL, cx, 340, RGB(0x20, 0x20, 0x24), p->killed_by);
    bool others = false;
    for (int i = 1; i < MAX_PLAYERS; i++) if (W.pl[i].present && !W.pl[i].dead) others = true;
    if (button(cx - 210, 520, 200, 60, others ? "Rejoin party" : "New game", B_GOLD)) {
        if (!others) { unlink(plat_path("save.dat")); W.started = false; running = false; }
        go(S_CREATE);
    }
    if (button(cx + 10, 520, 200, 60, "Title", B_NORM)) {
        if (!others) { unlink(plat_path("save.dat")); W.started = false; }
        running = false;
        go(S_TITLE);
    }
}

static void draw_game(void)
{
    Player *p = &W.pl[0];
    if (p->dead) { go(S_DEAD); plat_log('I', "%s died: %s, level %d", p->name, p->killed_by, W.depth); return; }
    if (p->shop >= 0 && ov == OV_NONE) { ov = OV_SHOP; shop_tab = 0; }
    if (p->shop < 0 && ov == OV_SHOP) ov = OV_NONE;
    if (p->winner && !win_shown) { win_shown = true; ov = OV_WIN; }
    // with a box open (bag, map, menu...), what is underneath is drawn but must not take the tap:
    // the map's Close button sits on top of the small map, the bag's buttons on top of the controls
    int keep_x = tap_x, keep_y = tap_y;
    bool keep_f = finger, masked = ov != OV_NONE;
    if (masked) { tap_x = tap_y = -1; finger = false; }
    if (!masked) view_taps();
    g_fill(0, 0, SCR_W, SCR_H, C_BG);
    r3d_draw(0, VX, VY, VW, VH);
    g_rect(VX - 1, VY - 1, VW + 2, VH + 2, C_LINE);
    // compass
    static const char *dn[4] = {"N", "E", "S", "W"};
    g_round(VX + VW - 44, VY + 8, 36, 30, 6, RGB(0x10, 0x16, 0x1a));
    g_text_c(FN_MED, VX + VW - 26, VY + 10, C_GOLD, dn[p->dir]);
    draw_messages(p);
    draw_controls(p);
    draw_stats(p);
    if (masked) { tap_x = keep_x; tap_y = keep_y; finger = keep_f; }   // now the box gets it
    switch (ov) {
    case OV_BAG: draw_bag(p); break;
    case OV_SHOP: draw_shop(p); break;
    case OV_SPELLS: draw_spells(p); break;
    case OV_MAP: draw_map(); break;
    case OV_MENU: draw_menu(); break;
    case OV_SETTINGS: draw_settings(); break;
    case OV_WIN:
        g_shade(0, 0, SCR_W, SCR_H, 0, 190);
        panel(162, 120, 700, 340);
        g_text_c(FN_TITLE, SCR_W / 2, 150, C_GOLD, "Victory!");
        g_text_c(FN_MED, SCR_W / 2, 220, C_TXT, "The Balrog of Moria is dead.");
        g_text_c(FN_SMALL, SCR_W / 2, 256, C_DIM, "Your name will be sung in the halls of the Dwarves.");
        if (button(SCR_W / 2 - 150, 360, 300, 60, "Keep exploring", B_GOLD)) ov = OV_NONE;
        break;
    }
}

// ---- frame -------------------------------------------------------------------------------------------------------------
static uint32_t stamp(void)
{
    uint32_t s = (uint32_t)W.turn * 2654435761u ^ W.map_ver * 40503u;
    for (int i = 0; i < MAX_PLAYERS; i++) {
        const Player *q = &W.pl[i];
        s = s * 31 + q->msg_seq + q->x * 7 + q->y * 13 + q->dir + q->chp + q->present * 3 + q->shop * 5 + q->gold;
        for (int k = 0; k < INV_MAX; k++) s = s * 3 + q->inv[k].kind + q->inv[k].num;
    }
    return s;
}

bool ui_step(uint32_t t, bool down, int x, int y)
{
    now = t;
    // a trail in the card's log: screens, overlays and levels (to find where things go wrong on the board)
    {
        static int last_scr = -1, last_ov = -1;
        static uint32_t last_lv;
        if (scr != last_scr || ov != last_ov) { plat_log('I', "screen: %s", ui_where()); last_scr = scr; last_ov = ov; }
        if (running && W.level_id != last_lv) { plat_log('I', "level %d (%d ft), turn %ld", W.depth, W.depth * 50, (long)W.turn); last_lv = W.level_id; }
    }
    if (down && !was_down) { tap_x = x; tap_y = y; down_ms = rep_ms = t; redraw = true; }
    if (down != was_down) redraw = true;
    was_down = down;
    finger = down;
    fx = x; fy = y;
    if (down) redraw = true;             // held buttons repeat
    if (scr == S_GAME && running) {
        game_update(t);
        uint32_t s = stamp();
        if (s != stamp_last) { stamp_last = s; redraw = true; }
        if (r3d_animating(0)) redraw = true;
    }
    if (scr == S_SPLASH || scr == S_NET || scr == S_DOWNLOAD || kb.on) redraw = true;
    // a download started from the web page: load the pictures when it is done
    {
        static int last_dl;
        int pct; char why[8];
        int dl = plat_download_state(&pct, why, sizeof why);
        if (dl == 2 && last_dl == 1 && scr != S_DOWNLOAD) { pak_load(plat_path("moria.pak")); redraw = true; }
        last_dl = dl;
    }
    // pictures uploaded from the web page while this screen waits for them
    if ((scr == S_DOWNLOAD || scr == S_CARD) && assets_ok()) go(S_TITLE);
    if (scan_pending) redraw = true;
    bool r = redraw;
    redraw = false;
    return r;
}

void ui_draw(void)
{
    if (kb.on) {
        switch (scr) {        // draw what is underneath without letting it take the tap
        default: break;
        }
        int tx = tap_x, ty = tap_y;
        tap_x = tap_y = -1;
        bool f = finger;
        finger = false;
        switch (scr) {
        case S_CREATE: draw_create(); break;
        case S_WIFI: draw_wifi(); break;
        default: g_fill(0, 0, SCR_W, SCR_H, C_BG); break;
        }
        tap_x = tx; tap_y = ty; finger = f;
        kb_draw();
        tap_x = tap_y = -1;
        return;
    }
    switch (scr) {
    case S_SPLASH: draw_splash(); break;
    case S_CARD: draw_card(); break;
    case S_NET: draw_net(); break;
    case S_WIFI: draw_wifi(); break;
    case S_DOWNLOAD: draw_download(); break;
    case S_TITLE: {
        int kx = tap_x, ky = tap_y;
        bool kf = finger, masked = ov != OV_NONE;
        if (masked) { tap_x = tap_y = -1; finger = false; }
        draw_title();
        if (masked) { tap_x = kx; tap_y = ky; finger = kf; }
        if (ov == OV_SETTINGS) draw_settings();
        if (ov == OV_CONFIRM_NEW) draw_confirm_new();
        break;
    }
    case S_CREATE: draw_create(); break;
    case S_GAME: draw_game(); break;
    case S_DEAD: draw_dead(); break;
    }
    tap_x = tap_y = -1;
    // the network scan blocks for a few seconds: do it after "Looking for networks..." is on screen
    if (scan_pending && scr == S_WIFI) {
        static int frames;
        if (++frames >= 2) {
            frames = 0;
            scan_pending = false;
            naps = plat_wifi_scan(aps, 20);
            ap_sel = -1;
            redraw = true;
        }
    }
}

// a saved game came in from the web page: play it
void ui_reloaded(void)
{
    running = W.pl[0].active && !W.pl[0].dead;
    if (running) { W.pl[0].present = true; if (!W.started) game_start(); win_shown = W.pl[0].winner; go(S_GAME); }
    else go(S_TITLE);
}

void ui_start(uint32_t t)
{
    now = t;
    scr_ms = t;
    scr = S_SPLASH;
    pak_load(plat_path("moria.pak"));
    plat_music_start();
}
