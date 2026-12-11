// Drawing into a 1024 x 600 RGB565 frame, and the asset pack (pictures and fonts from the microSD card).
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define SCR_W 1024
#define SCR_H 600
#define RGB(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))

// RigDeck's colours
#define C_BG    RGB(0x0d, 0x13, 0x17)
#define C_PAN   RGB(0x15, 0x1e, 0x25)
#define C_PAN2  RGB(0x1c, 0x28, 0x31)
#define C_LINE  RGB(0x2a, 0x39, 0x44)
#define C_TXT   RGB(0xdc, 0xe5, 0xea)
#define C_DIM   RGB(0x84, 0x98, 0xa5)
#define C_GOLD  RGB(0xD4, 0xAF, 0x5A)
#define C_GOLDD RGB(0x8A, 0x7A, 0x55)
#define C_RED   RGB(0xff, 0x5b, 0x5b)
#define C_GREEN RGB(0x3f, 0xcf, 0x8e)
#define C_AMB   RGB(0xf6, 0xb9, 0x3b)
#define C_BLUE  RGB(0x5a, 0x9c, 0xff)
#define C_BLACK 0
#define C_WHITE 0xFFFF

enum { FN_SMALL, FN_MED, FN_TITLE, FN_BIG, FN_COUNT };

typedef struct __attribute__((packed)) { uint8_t adv, w, h; int8_t ox, oy; uint8_t pad[3]; uint32_t off; } Glyph;
typedef struct __attribute__((packed)) { uint8_t height, ascent, pad[2]; Glyph g[95]; } FontHdr;
typedef struct __attribute__((packed)) { uint16_t w, h; } ImgHdr;     // then w*h RGB565, then w*h alpha

extern uint16_t *G;                       // the frame being drawn
void g_target(uint16_t *fb);
void g_clip(int x, int y, int w, int h);  // drawing outside is ignored; g_clip(0,0,SCR_W,SCR_H) to reset
void g_fill(int x, int y, int w, int h, uint16_t c);
void g_shade(int x, int y, int w, int h, uint16_t c, int alpha);   // alpha 0..255 over what is there
void g_rect(int x, int y, int w, int h, uint16_t c);
void g_round(int x, int y, int w, int h, int r, uint16_t c);
void g_round_outline(int x, int y, int w, int h, int r, uint16_t c);
int  g_text(int font, int x, int y, uint16_t c, const char *s);   // y = top of the line; returns width
int  g_text_w(int font, const char *s);
int  g_line_h(int font);
void g_text_c(int font, int cx, int y, uint16_t c, const char *s);
int  g_text_wrap(int font, int x, int y, int w, uint16_t c, const char *s);  // returns height used
void g_image(const uint8_t *img, int x, int y);                  // ImgHdr image
void g_image_scaled(const uint8_t *img, int x, int y, int w, int h, int alpha);
uint16_t g_mix(uint16_t a, uint16_t b, int t);                    // t 0..256

// asset pack
bool pak_load(const char *path);          // false: missing or damaged; the game uses plain colours
bool pak_ok(void);
const uint8_t *pak_get(const char *name, uint32_t *size);
const uint16_t *pak_tex(int i);           // 64 x 64, column by column; NULL when no pack
const uint16_t *pak_spr(int i);           // 96 x 96, 0xF81F = see-through; NULL when no pack
const char *pak_version(void);
#define KEY565 0xF81F

// built in (main/ or host/ links these): fonts that work without the card, and the gold logo
extern const uint8_t font_small_blob[], font_med_blob[];
extern const uint8_t logo_ac9hp_img[], logo_moriadeck_img[];
void g_tri(int x0, int y0, int x1, int y1, int x2, int y2, uint16_t c);
