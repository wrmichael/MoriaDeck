// MoriaDeck on a PC, for testing: the same game, screen and web API as the board.
//
//   host/build.sh                                 builds build/host/moriadeck
//   moriadeck <card dir> "<script>"                runs a script and writes screenshots (PPM) to <card dir>/shots
//   moriadeck <card dir> "<script>" serve 8080     ... then serves the web page and API until killed
//
// Script commands, separated by ';':  tap X Y | hold X Y MS | wait MS | shot NAME | act NAME [N] |
//                                      depth N | seed N | god | reveal | log
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <errno.h>
#include <time.h>
#include "../game/plat.h"
#include "../game/gfx.h"
#include "../game/ui.h"
#include "../game/world.h"
#include "../game/webapi.h"
#include "../game/sprites.h"
#include "../game/r3d.h"

static uint16_t fb[SCR_W * SCR_H];
static uint32_t vclock = 1000;
static bool realtime;
static char card[256];
static int dl_state;

static uint32_t real_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint32_t)(t.tv_sec * 1000 + t.tv_nsec / 1000000); }
uint32_t plat_ms(void) { return realtime ? real_ms() : vclock; }
void plat_sound(int s) { (void)s; }
void plat_autosave(void) { if (W.started && W.pl[0].active) game_save(plat_path("save.dat")); }
void plat_log(char level, const char *fmt, ...)
{
    char b[256];
    va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    fprintf(stderr, "[%c] %s\n", level, b);
    int fd = open(plat_path("log.txt"), O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd >= 0) { dprintf(fd, "%c %s\n", level, b); close(fd); }
}
static int http_port;
int plat_wifi_state(char *ip, int n, char *why, int wn) { snprintf(ip, n, "127.0.0.1:%d", http_port ? http_port : 80); if (why) why[0] = 0; (void)wn; return NET_CONNECTED; }
void plat_wifi_join(const char *ssid, const char *pass) { plat_log('I', "wifi join %s", ssid); (void)pass; }
int plat_wifi_scan(WifiAp *out, int max) { (void)max; snprintf(out[0].ssid, 33, "HomeNet"); out[0].rssi = -50; out[0].secure = true; snprintf(out[1].ssid, 33, "Neighbours"); out[1].rssi = -80; out[1].secure = true; return 2; }
void plat_wifi_hotspot(char *name, int n, char *pass, int pn) { snprintf(name, n, "MoriaDeck-PC"); snprintf(pass, pn, "moriadeck"); }
bool plat_card_ok(void) { return true; }
int plat_write(int fd, const void *buf, int n) { return write(fd, buf, n) == n ? n : -1; }
const char *plat_path(const char *name) { static char b[4][300]; static int k; k = (k + 1) & 3; snprintf(b[k], sizeof b[k], "%s/%s", card, name); return b[k]; }
void plat_download_start(void)
{
    char cmd[700];
    snprintf(cmd, sizeof cmd, "cp docs/assets/moria.pak '%s' 2>/dev/null", plat_path("moria.pak"));
    dl_state = system(cmd) == 0 ? 2 : 3;
}
int plat_download_state(int *pct, char *why, int n) { *pct = dl_state == 2 ? 100 : 0; if (dl_state == 3) snprintf(why, n, "copy failed"); return dl_state; }
bool plat_multideck(void) { return false; }
void plat_multideck_return(void) {}
void plat_music_start(void) {}
void plat_music_stop(void) {}
bool plat_music_playing(void) { return false; }
static int set_bright = 80, set_sound = 1, set_ask = 1;
int plat_get_int(const char *k, int d) { return !strcmp(k, "bright") ? set_bright : !strcmp(k, "sound") ? set_sound : !strcmp(k, "wifi_ask") ? set_ask : d; }
void plat_set_int(const char *k, int v) { if (!strcmp(k, "bright")) set_bright = v; else if (!strcmp(k, "sound")) set_sound = v; else if (!strcmp(k, "wifi_ask")) set_ask = v; }
void plat_brightness(int p) { (void)p; }

static void shot(const char *name)
{
    char path[400];
    snprintf(path, sizeof path, "%s/shots/%s.ppm", card, name);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", SCR_W, SCR_H);
    for (int i = 0; i < SCR_W * SCR_H; i++) {
        uint16_t c = fb[i];
        unsigned char rgb[3] = {(unsigned char)((c >> 11) << 3 | (c >> 13)), (unsigned char)(((c >> 5) & 63) << 2 | ((c >> 9) & 3)), (unsigned char)((c & 31) << 3 | ((c >> 2) & 7))};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
    fprintf(stderr, "shot %s\n", name);
}

static bool finger;
static int fx, fy;
static void frame(void)
{
    if (ui_step(plat_ms(), finger, fx, fy)) { g_target(fb); ui_draw(); }
}
static void advance(int ms) { for (int t = 0; t < ms; t += 33) { vclock += 33; frame(); } }

static void run_script(char *s)
{
    for (char *cmd = strtok(s, ";"); cmd; cmd = strtok(NULL, ";")) {
        while (*cmd == ' ') cmd++;
        char op[16] = ""; int a = 0, b = 0, c = 0; char name[64] = "";
        sscanf(cmd, "%15s", op);
        if (!strcmp(op, "tap")) { sscanf(cmd, "%*s %d %d", &a, &b); fx = a; fy = b; finger = true; advance(66); finger = false; advance(250); }
        else if (!strcmp(op, "hold")) { sscanf(cmd, "%*s %d %d %d", &a, &b, &c); fx = a; fy = b; finger = true; advance(c); finger = false; advance(100); }
        else if (!strcmp(op, "wait")) { sscanf(cmd, "%*s %d", &a); advance(a); }
        else if (!strcmp(op, "shot")) { sscanf(cmd, "%*s %63s", name); vclock += 1000; frame(); g_target(fb); ui_draw(); shot(name); }
        else if (!strcmp(op, "act")) {
            sscanf(cmd, "%*s %63s %d", name, &a);
            static const char *n[] = {"", "fwd", "back", "sleft", "sright", "turnl", "turnr", "stairs", "rest", "dig", "search", "cast", "use", "wear", "takeoff", "drop", "buy", "sell", "leave", "wait"};
            for (int i = 1; i < ACT_COUNT; i++) if (!strcmp(n[i], name)) game_queue(0, i, a);
            advance(300);
        }
        else if (!strcmp(op, "depth")) {
            sscanf(cmd, "%*s %d", &a);
            gen_level(a);
            gen_place_party(true);
            for (int i = 0; i < MAX_PLAYERS; i++) if (W.pl[i].present && a > W.pl[i].max_depth) W.pl[i].max_depth = (int16_t)a;
            advance(300);
        }
        else if (!strcmp(op, "god")) {
            Player *p = &W.pl[0];
            p->lvl = 30; p->mhp = p->chp = 400; p->mmp = p->cmp = 100; p->exp = 200000;
            for (int k = 0; k < ST_N; k++) p->stat[k] = p->stat_max[k] = 18;
        }
        else if (!strcmp(op, "reveal")) { for (int y = 0; y < MAP_H; y++) for (int x = 0; x < MAP_W; x++) W.flag[y][x] |= F_SEEN | F_LIT; W.map_ver++; }
        else if (!strcmp(op, "light")) { for (int y = 0; y < MAP_H; y++) for (int x = 0; x < MAP_W; x++) W.flag[y][x] |= F_LIT; }
        else if (!strcmp(op, "face")) { sscanf(cmd, "%*s %d", &a); W.pl[0].dir = W.pl[0].pdir = (uint8_t)a; advance(200); }
        else if (!strcmp(op, "mon")) {
            // mon RACE DIST: put a monster DIST squares in front of player 0 (clearing the way)
            sscanf(cmd, "%*s %d %d", &a, &b);
            static const int ddx[4] = {0, 1, 0, -1}, ddy[4] = {-1, 0, 1, 0};
            Player *p = &W.pl[0];
            for (int k = 1; k <= b; k++) { int x = p->x + ddx[p->dir] * k, y = p->y + ddy[p->dir] * k; if (x > 0 && y > 0 && x < MAP_W - 1 && y < MAP_H - 1) W.map[y][x] = T_FLOOR; }
            int x = p->x + ddx[p->dir] * b, y = p->y + ddy[p->dir] * b;
            for (int i = 0; i < MAX_MON; i++) if (!W.mon[i].race) { Monster *m = &W.mon[i]; memset(m, 0, sizeof *m); m->race = (uint8_t)a; m->x = m->px = (uint8_t)x; m->y = m->py = (uint8_t)y; m->hp = m->maxhp = 30; break; }
            advance(100);
        }
        else if (!strcmp(op, "log")) {
            Player *p = &W.pl[0];
            fprintf(stderr, "turn %ld depth %d at %d,%d dir %d hp %d/%d lvl %d started %d\n", (long)W.turn, W.depth, p->x, p->y, p->dir, p->chp, p->mhp, p->lvl, W.started);
            for (uint32_t s2 = p->msg_seq > 8 ? p->msg_seq - 8 : 0; s2 < p->msg_seq; s2++) fprintf(stderr, "  | %s\n", p->msg[s2 % MSG_N]);
        }
        else if (!strcmp(op, "fuzz")) {
            // N random turns: walk, fight, take stairs, use things, cast; a new hero when one dies
            sscanf(cmd, "%*s %d", &a);
            int deaths = 0, maxd = 0;
            for (int i = 0; i < a; i++) {
                Player *p = &W.pl[0];
                if (p->dead) {
                    deaths++;
                    game_init(rnd32());
                    game_new_player(0, "Fuzz", rnd(8), rnd(6), 0);
                    W.pl[0].present = true;
                    game_start();
                    continue;
                }
                if (p->shop >= 0) { game_queue(0, rnd(3) ? ACT_BUY : ACT_LEAVE_SHOP, rnd(12)); vclock += 50; continue; }
                int r = rnd(100), act, arg = 0;
                if (r < 45) act = ACT_FWD; else if (r < 55) act = ACT_TURNL + rnd(2); else if (r < 62) act = ACT_SLEFT + rnd(2);
                else if (r < 70) act = ACT_STAIRS; else if (r < 74) act = ACT_REST; else if (r < 78) act = ACT_DIG;
                else if (r < 84) { act = ACT_USE; arg = rnd(INV_MAX); } else if (r < 90) { act = ACT_CAST; arg = rnd(k_n_spells); }
                else if (r < 92) { act = ACT_DROP; arg = rnd(INV_MAX); } else if (r < 94) { act = ACT_TAKEOFF; arg = rnd(EQ_MAX); }
                else if (r < 96) act = ACT_SEARCH; else act = ACT_BACK;
                // walk down faster: on stairs down, take them
                if (W.map[p->y][p->x] == T_STAIR_DN && rnd(2)) act = ACT_STAIRS;
                if (rnd(400) == 0) { gen_level(1 + rnd(50)); gen_place_party(true); }
                if (rnd(50) == 0) { p->chp = p->mhp; }
                game_queue(0, act, arg);
                vclock += 40;
                game_update(vclock);
                if (i % 5 == 0) frame();
                if (W.depth > maxd) maxd = W.depth;
                if (i % 997 == 0) { g_target(fb); ui_draw(); }
            }
            fprintf(stderr, "fuzz: %d steps, %d deaths, deepest %d, turn %ld\n", a, deaths, maxd, (long)W.turn);
        }
        else if (!strcmp(op, "bench")) {
            struct timespec t0, t1;
            clock_gettime(CLOCK_MONOTONIC, &t0);
            for (int i = 0; i < 200; i++) { g_target(fb); r3d_draw(0, 8, 8, 640, 400); }
            clock_gettime(CLOCK_MONOTONIC, &t1);
            double ms = ((t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6) / 200;
            clock_gettime(CLOCK_MONOTONIC, &t0);
            for (int i = 0; i < 200; i++) { g_target(fb); ui_draw(); }
            clock_gettime(CLOCK_MONOTONIC, &t1);
            double ms2 = ((t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6) / 200;
            fprintf(stderr, "3D view %.2f ms, whole frame %.2f ms (this PC)\n", ms, ms2);
        }
        else if (!strcmp(op, "tostairs")) {
            // tostairs D: stand player 0 on a staircase (D=1 down, 0 up)
            sscanf(cmd, "%*s %d", &a);
            int want = a ? T_STAIR_DN : T_STAIR_UP;
            for (int y = 0; y < MAP_H; y++) for (int x = 0; x < MAP_W; x++) if (W.map[y][x] == want) { W.pl[0].x = W.pl[0].px = (uint8_t)x; W.pl[0].y = W.pl[0].py = (uint8_t)y; }
            advance(100);
        }
        else if (!strcmp(op, "seed")) { sscanf(cmd, "%*s %d", &a); W.seed_rng = (uint32_t)a; }
    }
}

// ---- a small web server (one request at a time) ------------------------------------------------------------
static char *slurp(const char *path, long *len)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); *len = ftell(f); fseek(f, 0, SEEK_SET);
    char *b = malloc(*len + 1);
    if (fread(b, 1, *len, f) != (size_t)*len) { fclose(f); free(b); return NULL; }
    fclose(f);
    b[*len] = 0;
    return b;
}

static void send_all(int fd, const void *p, long n) { const char *c = p; while (n > 0) { long k = send(fd, c, n, MSG_NOSIGNAL); if (k <= 0) return; c += k; n -= k; } }

static void handle(int fd)
{
    static char req[1 << 22];
    long got = 0;
    long need = -1;
    char *hdr_end = NULL;
    while (got < (long)sizeof req - 1) {
        long k = recv(fd, req + got, sizeof req - 1 - got, 0);
        if (k <= 0) break;
        got += k;
        req[got] = 0;
        if (!hdr_end && (hdr_end = strstr(req, "\r\n\r\n"))) {
            char *cl = strcasestr(req, "Content-Length:");
            long clen = cl && cl < hdr_end ? atol(cl + 15) : 0;
            need = (hdr_end - req) + 4 + clen;
        }
        if (need >= 0 && got >= need) break;
    }
    if (!hdr_end) { close(fd); return; }
    char method[8] = "", url[1024] = "";
    sscanf(req, "%7s %1023s", method, url);
    char *q = strchr(url, '?');
    if (q) *q++ = 0;
    char *body = hdr_end + 4;
    int blen = (int)(got - (body - req));
    if (!strcmp(url, "/") || !strcmp(url, "/index.html")) {
        long n; char *b = slurp("web/index.html", &n);
        char h[200];
        snprintf(h, sizeof h, "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: %ld\r\nConnection: close\r\n\r\n", b ? n : 0);
        send_all(fd, h, strlen(h));
        if (b) { send_all(fd, b, n); free(b); }
        close(fd);
        return;
    }
    static char out[1 << 20];
    WebResp r;
    vclock = real_ms();
    webapi_handle(method, url, q ? q : "", blen > 0 ? body : NULL, blen, out, sizeof out, &r);
    if (r.reload) ui_reloaded();
    char h[512];
    if (r.file) {
        long n; char *b = slurp(r.file, &n);
        if (!b) { snprintf(h, sizeof h, "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"); send_all(fd, h, strlen(h)); close(fd); return; }
        snprintf(h, sizeof h, "HTTP/1.1 200 OK\r\nContent-Type: %s\r\nContent-Length: %ld\r\n%s%s%sConnection: close\r\n\r\n", r.ctype, n,
                 r.disposition[0] ? "Content-Disposition: " : "", r.disposition, r.disposition[0] ? "\r\n" : "");
        send_all(fd, h, strlen(h)); send_all(fd, b, n); free(b);
    } else {
        snprintf(h, sizeof h, "HTTP/1.1 %d X\r\nContent-Type: %s\r\nContent-Length: %d\r\nCache-Control: no-store\r\n%s%s%sConnection: close\r\n\r\n", r.status, r.ctype, r.len,
                 r.disposition[0] ? "Content-Disposition: " : "", r.disposition, r.disposition[0] ? "\r\n" : "");
        send_all(fd, h, strlen(h)); send_all(fd, out, r.len);
    }
    close(fd);
}

static void serve(int port)
{
    int s = socket(AF_INET, SOCK_STREAM, 0);
    int one = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in a = {0};
    a.sin_family = AF_INET; a.sin_port = htons(port); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(s, (struct sockaddr *)&a, sizeof a) || listen(s, 16)) { perror("bind"); exit(1); }
    fcntl(s, F_SETFL, O_NONBLOCK);
    realtime = true;
    fprintf(stderr, "serving http://127.0.0.1:%d\n", port);
    for (;;) {
        int c = accept(s, NULL, NULL);
        if (c >= 0) { fcntl(c, F_SETFL, 0); handle(c); }
        else { usleep(5000); }
        vclock = real_ms();
        frame();
        // a screenshot on request: touch card/shot.now
        if (access(plat_path("shot.now"), F_OK) == 0) { unlink(plat_path("shot.now")); g_target(fb); ui_draw(); shot("live"); }
    }
}

int main(int argc, char **argv)
{
    snprintf(card, sizeof card, "%s", argc > 1 ? argv[1] : "build/card");
    char d[300];
    snprintf(d, sizeof d, "%s/shots", card);
    mkdir(card, 0755); mkdir(d, 0755);
    g_target(fb);
    ui_start(plat_ms());
    if (argc > 2) { char *s = strdup(argv[2]); run_script(s); free(s); }
    if (argc > 4 && !strcmp(argv[3], "serve")) { http_port = atoi(argv[4]); serve(http_port); }
    return 0;
}
