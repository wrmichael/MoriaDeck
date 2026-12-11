// Software drawing into RGB565 and the asset pack reader.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include "gfx.h"
#include "plat.h"
#include "sprites.h"

uint16_t *G;
static int cx0 = 0, cy0 = 0, cx1 = SCR_W, cy1 = SCR_H;

void g_target(uint16_t *fb) { G = fb; g_clip(0, 0, SCR_W, SCR_H); }
void g_clip(int x, int y, int w, int h)
{
    cx0 = x < 0 ? 0 : x; cy0 = y < 0 ? 0 : y;
    cx1 = x + w > SCR_W ? SCR_W : x + w; cy1 = y + h > SCR_H ? SCR_H : y + h;
}

uint16_t g_mix(uint16_t a, uint16_t b, int t)
{
    int ar = a >> 11, ag = (a >> 5) & 63, ab = a & 31;
    int br = b >> 11, bg = (b >> 5) & 63, bb = b & 31;
    int r = ar + (((br - ar) * t) >> 8), g = ag + (((bg - ag) * t) >> 8), bl = ab + (((bb - ab) * t) >> 8);
    return (uint16_t)((r << 11) | (g << 5) | bl);
}

void g_fill(int x, int y, int w, int h, uint16_t c)
{
    int x0 = x < cx0 ? cx0 : x, y0 = y < cy0 ? cy0 : y, x1 = x + w > cx1 ? cx1 : x + w, y1 = y + h > cy1 ? cy1 : y + h;
    if (x0 >= x1 || y0 >= y1) return;
    for (int yy = y0; yy < y1; yy++) {
        uint16_t *p = G + yy * SCR_W + x0;
        for (int n = x1 - x0; n; n--) *p++ = c;
    }
}

void g_shade(int x, int y, int w, int h, uint16_t c, int alpha)
{
    int x0 = x < cx0 ? cx0 : x, y0 = y < cy0 ? cy0 : y, x1 = x + w > cx1 ? cx1 : x + w, y1 = y + h > cy1 ? cy1 : y + h;
    for (int yy = y0; yy < y1; yy++) {
        uint16_t *p = G + yy * SCR_W + x0;
        for (int n = x1 - x0; n > 0; n--, p++) *p = g_mix(*p, c, alpha);
    }
}

void g_rect(int x, int y, int w, int h, uint16_t c)
{
    g_fill(x, y, w, 1, c); g_fill(x, y + h - 1, w, 1, c);
    g_fill(x, y, 1, h, c); g_fill(x + w - 1, y, 1, h, c);
}

static int corner_inset(int r, int i)   // how far row i of a rounded corner is pushed in
{
    int dy = r - i;
    int k = 0;
    while (k < r && (r - k) * (r - k) + dy * dy > r * r) k++;
    return k;
}

void g_round(int x, int y, int w, int h, int r, uint16_t c)
{
    if (r * 2 > h) r = h / 2;
    if (r * 2 > w) r = w / 2;
    for (int i = 0; i < r; i++) {
        int k = corner_inset(r, i);
        g_fill(x + k, y + i, w - 2 * k, 1, c);
        g_fill(x + k, y + h - 1 - i, w - 2 * k, 1, c);
    }
    g_fill(x, y + r, w, h - 2 * r, c);
}

void g_round_outline(int x, int y, int w, int h, int r, uint16_t c)
{
    if (r * 2 > h) r = h / 2;
    for (int i = 0; i < r; i++) {
        int k = corner_inset(r, i), kn = i + 1 < r ? corner_inset(r, i + 1) : 0;
        int len = k - kn > 0 ? k - kn : 1;
        g_fill(x + kn, y + i, len, 1, c); g_fill(x + w - kn - len, y + i, len, 1, c);
        g_fill(x + kn, y + h - 1 - i, len, 1, c); g_fill(x + w - kn - len, y + h - 1 - i, len, 1, c);
    }
    g_fill(x + r, y, w - 2 * r, 1, c); g_fill(x + r, y + h - 1, w - 2 * r, 1, c);
    g_fill(x, y + r, 1, h - 2 * r, c); g_fill(x + w - 1, y + r, 1, h - 2 * r, c);
}

// ---- fonts ------------------------------------------------------------------------------------------
static const uint8_t *font_blob(int f)
{
    static const char *names[FN_COUNT] = {0, 0, "font_title", "font_big"};
    if (f == FN_SMALL) return font_small_blob;
    if (f == FN_MED) return font_med_blob;
    const uint8_t *b = pak_get(names[f], NULL);
    return b ? b : font_med_blob;
}

int g_line_h(int font) { return ((const FontHdr *)font_blob(font))->height; }

int g_text_w(int font, const char *s)
{
    const FontHdr *f = (const FontHdr *)font_blob(font);
    int w = 0;
    for (; *s; s++) { int c = (uint8_t)*s; if (c >= 32 && c < 127) w += f->g[c - 32].adv; }
    return w;
}

int g_text(int font, int x, int y, uint16_t col, const char *s)
{
    const uint8_t *blob = font_blob(font);
    const FontHdr *f = (const FontHdr *)blob;
    const uint8_t *alpha = blob + sizeof(FontHdr);
    int x0 = x;
    for (; *s; s++) {
        int c = (uint8_t)*s;
        if (c < 32 || c >= 127) continue;
        const Glyph *g = &f->g[c - 32];
        const uint8_t *a = alpha + g->off;
        int gx = x + g->ox, gy = y + f->ascent - g->oy;
        for (int j = 0; j < g->h; j++) {
            int yy = gy + j;
            if (yy < cy0 || yy >= cy1) continue;
            uint16_t *p = G + yy * SCR_W;
            const uint8_t *ar = a + j * g->w;
            for (int i = 0; i < g->w; i++) {
                int xx = gx + i, v = ar[i];
                if (!v || xx < cx0 || xx >= cx1) continue;
                p[xx] = v >= 250 ? col : g_mix(p[xx], col, v);
            }
        }
        x += g->adv;
    }
    return x - x0;
}

void g_text_c(int font, int cx, int y, uint16_t c, const char *s) { g_text(font, cx - g_text_w(font, s) / 2, y, c, s); }

int g_text_wrap(int font, int x, int y, int w, uint16_t c, const char *s)
{
    char line[160];
    int lh = g_line_h(font), yy = y;
    while (*s) {
        int n = 0, last_space = -1;
        while (s[n] && s[n] != '\n' && n < (int)sizeof line - 1) {
            line[n] = s[n];
            line[n + 1] = 0;
            if (s[n] == ' ') last_space = n;
            if (g_text_w(font, line) > w) break;
            n++;
        }
        int take = n;
        if (s[n] && s[n] != '\n' && last_space > 0) take = last_space;
        memcpy(line, s, take);
        line[take] = 0;
        g_text(font, x, yy, c, line);
        yy += lh;
        s += take;
        while (*s == ' ') s++;
        if (*s == '\n') s++;
    }
    return yy - y;
}

// ---- images (RGB565 + 8-bit alpha) ---------------------------------------------------------------------
void g_image(const uint8_t *img, int x, int y)
{
    if (!img) return;
    const ImgHdr *h = (const ImgHdr *)img;
    const uint16_t *px = (const uint16_t *)(img + sizeof(ImgHdr));
    const uint8_t *al = (const uint8_t *)(px + h->w * h->h);
    for (int j = 0; j < h->h; j++) {
        int yy = y + j;
        if (yy < cy0 || yy >= cy1) continue;
        for (int i = 0; i < h->w; i++) {
            int xx = x + i, a = al[j * h->w + i];
            if (!a || xx < cx0 || xx >= cx1) continue;
            uint16_t *p = G + yy * SCR_W + xx;
            *p = a >= 250 ? px[j * h->w + i] : g_mix(*p, px[j * h->w + i], a);
        }
    }
}

void g_image_scaled(const uint8_t *img, int x, int y, int w, int h, int alpha)
{
    if (!img || w <= 0 || h <= 0) return;
    const ImgHdr *hd = (const ImgHdr *)img;
    const uint16_t *px = (const uint16_t *)(img + sizeof(ImgHdr));
    const uint8_t *al = (const uint8_t *)(px + hd->w * hd->h);
    for (int j = 0; j < h; j++) {
        int yy = y + j;
        if (yy < cy0 || yy >= cy1) continue;
        int sy = j * hd->h / h;
        for (int i = 0; i < w; i++) {
            int xx = x + i;
            if (xx < cx0 || xx >= cx1) continue;
            int sx = i * hd->w / w;
            int a = al[sy * hd->w + sx] * alpha / 255;
            if (!a) continue;
            uint16_t *p = G + yy * SCR_W + xx;
            *p = g_mix(*p, px[sy * hd->w + sx], a);
        }
    }
}

// ---- asset pack -------------------------------------------------------------------------------------------
// "MPAK", u32 format (1), u32 count, char version[16], then count x {char name[24]; u32 offset; u32 size}.
typedef struct __attribute__((packed)) { char name[24]; uint32_t off, size; } PakEnt;
static uint8_t *s_pak;
static uint32_t s_pak_size, s_count;
static char s_ver[17];
static const uint16_t *s_tex[TX_COUNT];
static const uint16_t *s_spr[SPR_COUNT];

bool pak_ok(void) { return s_pak != NULL; }
const char *pak_version(void) { return s_pak ? s_ver : ""; }

const uint8_t *pak_get(const char *name, uint32_t *size)
{
    if (!s_pak || !name) return NULL;
    const PakEnt *e = (const PakEnt *)(s_pak + 28);
    for (uint32_t i = 0; i < s_count; i++)
        if (!strncmp(e[i].name, name, 24)) {
            if (size) *size = e[i].size;
            return s_pak + e[i].off;
        }
    return NULL;
}

const uint16_t *pak_tex(int i) { return i >= 0 && i < TX_COUNT ? s_tex[i] : NULL; }
const uint16_t *pak_spr(int i) { return i >= 0 && i < SPR_COUNT ? s_spr[i] : NULL; }

bool pak_load(const char *path)
{
    free(s_pak);
    s_pak = NULL;
    memset(s_tex, 0, sizeof s_tex);
    memset(s_spr, 0, sizeof s_spr);
    int fd = open(path, O_RDONLY);
    if (fd < 0) { plat_log('W', "asset pack %s: not there", path); return false; }
    off_t sz = lseek(fd, 0, SEEK_END);
    lseek(fd, 0, SEEK_SET);
    if (sz < 64 || sz > 16 * 1024 * 1024) { close(fd); plat_log('E', "asset pack: wrong size %ld", (long)sz); return false; }
    uint8_t *b = malloc(sz);
    if (!b) { close(fd); plat_log('E', "asset pack: no memory for %ld bytes", (long)sz); return false; }
    // the CRC the download checked (moria.crc next to it): a read from this board's card can go wrong,
    // so the pack is read again (up to 3 times) when it does not match
    uint32_t want = 0;
    char cp[160];
    snprintf(cp, sizeof cp, "%.*s.crc", (int)(strlen(path) > 4 ? strlen(path) - 4 : strlen(path)), path);
    int cf = open(cp, O_RDONLY);
    if (cf >= 0) { char t[16] = ""; if (read(cf, t, 15) > 0) want = (uint32_t)strtoul(t, NULL, 16); close(cf); }
    off_t got = 0;
    for (int tries = 0; tries < 3; tries++) {
        lseek(fd, 0, SEEK_SET);
        got = 0;
        while (got < sz) {
            int n = read(fd, b + got, (sz - got) > 65536 ? 65536 : (size_t)(sz - got));
            if (n <= 0) break;
            got += n;
        }
        if (!want || got != sz) break;
        uint32_t c = ~0u;
        for (off_t i = 0; i < got; i++) { c ^= b[i]; for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & -(c & 1)); }
        c = ~c;
        if (c == want) break;
        plat_log('W', "asset pack: read %d gave CRC %08lx, expected %08lx", tries + 1, (unsigned long)c, (unsigned long)want);
        if (tries == 2) plat_log('E', "asset pack: still different after 3 reads; using it anyway");
    }
    close(fd);
    if (got != sz || memcmp(b, "MPAK", 4)) { free(b); plat_log('E', "asset pack: damaged (read %ld of %ld)", (long)got, (long)sz); return false; }
    uint32_t count;
    memcpy(&count, b + 8, 4);
    if (28 + count * sizeof(PakEnt) > (uint32_t)sz) { free(b); plat_log('E', "asset pack: damaged index"); return false; }
    const PakEnt *e = (const PakEnt *)(b + 28);
    for (uint32_t i = 0; i < count; i++)
        if (e[i].off + e[i].size > (uint32_t)sz) { free(b); plat_log('E', "asset pack: entry %u out of range", i); return false; }
    s_pak = b; s_pak_size = (uint32_t)sz; s_count = count;
    memcpy(s_ver, b + 12, 16); s_ver[16] = 0;
    char n[24];
    for (int i = 0; i < TX_COUNT; i++) { snprintf(n, sizeof n, "tex%d", i); s_tex[i] = (const uint16_t *)pak_get(n, NULL); }
    for (int i = 0; i < SPR_COUNT; i++) { snprintf(n, sizeof n, "spr%d", i); s_spr[i] = (const uint16_t *)pak_get(n, NULL); }
    plat_log('I', "asset pack %s loaded: %u entries, %ld bytes", s_ver, count, (long)sz);
    return true;
}

void g_tri(int x0, int y0, int x1, int y1, int x2, int y2, uint16_t c)
{
    int miny = y0 < y1 ? (y0 < y2 ? y0 : y2) : (y1 < y2 ? y1 : y2);
    int maxy = y0 > y1 ? (y0 > y2 ? y0 : y2) : (y1 > y2 ? y1 : y2);
    int px[3] = {x0, x1, x2}, py[3] = {y0, y1, y2};
    for (int y = miny; y <= maxy; y++) {
        int xa = 99999, xb = -99999;
        for (int i = 0; i < 3; i++) {
            int j = (i + 1) % 3;
            int ya = py[i], yb = py[j];
            if (ya == yb) { if (y == ya) { if (px[i] < xa) xa = px[i]; if (px[j] > xb) xb = px[j]; if (px[j] < xa) xa = px[j]; if (px[i] > xb) xb = px[i]; } continue; }
            if ((y < ya && y < yb) || (y > ya && y > yb)) continue;
            int x = px[i] + (px[j] - px[i]) * (y - ya) / (yb - ya);
            if (x < xa) xa = x;
            if (x > xb) xb = x;
        }
        if (xa <= xb) g_fill(xa, y, xb - xa + 1, 1, c);
    }
}
