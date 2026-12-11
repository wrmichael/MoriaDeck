"""Builds docs/assets/moria.pak: everything MoriaDeck keeps on the microSD card, downloaded from GitHub Pages
the first time the game starts (and served to browser players by the board).

  tex<N>   64 x 64 RGB565 textures, column by column (game/sprites.h TX_*)
  spr<N>   96 x 96 RGB565 sprites, 0xF81F see-through (game/sprites.h SPR_*)
  font_title, font_big   Audiowide (SIL OFL)
  title    the gold MORIA title;  tomb  the tombstone

Everything is drawn here from code: no outside pictures.

    python3 tools/make_assets.py            (also writes docs/assets/version.txt and preview PNGs in build/assets)
"""
import os, re, struct, math, zlib
import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont
from assetlib import rgb565, font_blob, img_blob, gold_text

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..")
AUDIOWIDE = os.path.join(HERE, "Audiowide-Regular.ttf")
VERSION = "1.0.0"
rng = np.random.default_rng(1983)

def enum_names(prefix):
    src = open(os.path.join(ROOT, "game", "sprites.h")).read()
    return re.findall(r"\b(%s[A-Z0-9_]+)\b" % prefix, src)

SPR = [n for n in enum_names("SPR_") if n not in ("SPR_COUNT", "SPR_SIZE", "SPR_FIRST_ITEM")]
SPR = list(dict.fromkeys(SPR))
TX = [n for n in dict.fromkeys(enum_names("TX_")) if n not in ("TX_COUNT",)]

# ---------------------------------------------------------------------------------------------------
# textures
T = 64

def noise(scale, octaves=4, seed=0):
    r = np.random.default_rng(seed)
    out = np.zeros((T, T), np.float32)
    amp, tot = 1.0, 0
    for o in range(octaves):
        n = max(2, int(scale * 2 ** o))
        g = r.random((n, n)).astype(np.float32)
        im = Image.fromarray((g * 255).astype(np.uint8)).resize((T, T), Image.BICUBIC)
        # make it tile: blend with shifted copies
        a = np.asarray(im, np.float32) / 255
        out += a * amp
        tot += amp
        amp *= 0.5
    out /= tot
    return (out - out.min()) / (out.max() - out.min() + 1e-6)

def tileable(a):
    # mirror-free tiling: cross-fade with the half-shifted copy
    s = np.roll(np.roll(a, T // 2, 0), T // 2, 1)
    yy, xx = np.mgrid[0:T, 0:T]
    w = (np.minimum(np.minimum(xx, T - 1 - xx), np.minimum(yy, T - 1 - yy)) / (T / 2)).clip(0, 1)
    w = np.clip(w * 2.2, 0, 1)[..., None] if a.ndim == 3 else np.clip(w * 2.2, 0, 1)
    return a * w + s * (1 - w)

def colorize(n, c0, c1):
    c0, c1 = np.array(c0, np.float32), np.array(c1, np.float32)
    return c0 + (c1 - c0) * n[..., None]

def stone_blocks(base0, base1, mortar, rows=4, seed=1, rough=0.35):
    n = noise(6, 4, seed)
    img = colorize(n, base0, base1)
    bh = T // rows
    r = np.random.default_rng(seed)
    for row in range(rows):
        y0 = row * bh
        off = (bh if row % 2 else 0) // 1 * (1 if row % 2 else 0)
        bw = T // 2
        shade = r.uniform(0.8, 1.15, 4)
        for k in range(3):
            x0 = (k * bw + (bw // 2 if row % 2 else 0)) % T
            for x in range(bw):
                img[y0:y0 + bh, (x0 + x) % T] *= shade[k]
        img[y0, :] = mortar
        img[y0 + 1, :] = img[y0 + 1, :] * 0.7 + np.array(mortar) * 0.3
        for k in range(3):
            x = (k * bw + (bw // 2 if row % 2 else 0)) % T
            img[y0:y0 + bh, x] = mortar
    # bevel highlight on top-left of blocks
    img *= (1 - rough * 0.5) + rough * noise(16, 2, seed + 5)[..., None]
    return np.clip(img, 0, 255)

def veins(base, vein, seed, n=5, width=1.5):
    img = base.copy()
    r = np.random.default_rng(seed)
    yy, xx = np.mgrid[0:T, 0:T]
    for _ in range(n):
        x, y = r.uniform(0, T, 2)
        ang = r.uniform(0, math.pi)
        for t in range(90):
            ang += r.normal(0, 0.25)
            x = (x + math.cos(ang)) % T
            y = (y + math.sin(ang)) % T
            d = np.minimum(np.abs(xx - x), T - np.abs(xx - x)) ** 2 + np.minimum(np.abs(yy - y), T - np.abs(yy - y)) ** 2
            m = np.exp(-d / (width ** 2))[..., None]
            img = img * (1 - m) + np.array(vein) * m
    return img

def flecks(img, color, seed, n=40):
    img = img.copy()
    r = np.random.default_rng(seed)
    for _ in range(n):
        x, y = r.integers(0, T, 2)
        s = r.integers(1, 3)
        img[y:y + s, x:x + s] = color
        if x + s < T and y + s < T:
            img[y + s, x + s] = np.array(color) * 0.6
    return img

def wood_door():
    n = noise(3, 3, 11)
    img = np.zeros((T, T, 3), np.float32)
    for x in range(T):
        plank = x // 11
        grain = 0.75 + 0.25 * math.sin(x * 1.7 + plank * 3)
        img[:, x] = np.array([112, 70, 34]) * grain
    img *= (0.8 + 0.4 * n)[..., None]
    for x in range(0, T, 11):
        img[:, x] = [40, 24, 12]
    for y in (10, 52):                                            # iron bands
        img[y:y + 5, :] = [70, 70, 76]
        img[y, :] = [120, 120, 128]
        for x in range(4, T, 12):
            img[y + 2, x] = [170, 170, 180]
    img[30:36, 48:54] = [60, 60, 64]                               # ring handle
    img[31:35, 49:53] = [150, 140, 110]
    img[0:3, :] = [50, 34, 20]; img[:, 0:2] = [50, 34, 20]; img[:, T - 2:] = [50, 34, 20]
    return img

def plaster(seed=21):
    n = noise(8, 4, seed)
    img = colorize(n, (176, 160, 128), (214, 200, 170))
    # timber frame
    for x in (0, 1, T - 2, T - 1, 31, 32):
        img[:, x] = [86, 56, 30]
    for y in (0, 1, 30, 31, T - 2, T - 1):
        img[y, :] = [86, 56, 30]
    for i in range(30):
        for d in (0, 1):
            img[2 + i, 2 + i + d] = [96, 62, 34]
    return img

def shop_front(num, seed):
    img = plaster(seed)
    # door in the middle, sign above it
    img[28:T, 20:44] = [70, 44, 22]
    for x in range(20, 44, 6):
        img[28:T, x] = [40, 24, 12]
    img[28, 20:44] = [40, 24, 12]
    img[44:48, 38:41] = [200, 180, 90]
    sign = Image.new("RGB", (40, 22), (36, 28, 14))
    d = ImageDraw.Draw(sign)
    d.rectangle((0, 0, 39, 21), outline=(212, 175, 90))
    f = ImageFont.truetype(AUDIOWIDE, 18)
    d.text((20, 11), str(num), font=f, fill=(240, 200, 100), anchor="mm")
    img[3:25, 12:52] = np.asarray(sign, np.float32)
    return img

def hedge():
    n = noise(10, 4, 31)
    img = colorize(n, (18, 60, 16), (70, 140, 50))
    img = flecks(img, (110, 170, 70), 32, 80)
    img = flecks(img, (10, 40, 10), 33, 80)
    return img

def flagstones(c0, c1, seed, grid=16, gap=(40, 38, 36)):
    n = noise(5, 4, seed)
    img = colorize(n, c0, c1)
    r = np.random.default_rng(seed)
    for by in range(0, T, grid):
        for bx in range(0, T, grid):
            img[by:by + grid, bx:bx + grid] *= r.uniform(0.82, 1.12)
    for k in range(0, T, grid):
        img[k, :] = gap
        img[:, k] = gap
    return img

def stairs(down):
    img = flagstones((70, 68, 64), (100, 96, 90), 41)
    steps = 6
    for i in range(steps):
        y0 = 8 + i * 8
        if down:
            c = np.array([150, 140, 120]) * (1 - i / (steps + 1.5))
        else:
            c = np.array([120, 112, 100]) * (0.6 + i / steps * 0.6)
        img[y0:y0 + 7, 8:56] = c
        img[y0 + 6, 8:56] = c * 0.5
        img[y0, 8:56] = np.minimum(c * 1.3, 255)
    img[6:58, 6:8] = [30, 28, 26]; img[6:58, 56:58] = [30, 28, 26]
    return img

def trap_floor():
    img = flagstones((80, 78, 74), (110, 106, 100), 51)
    yy, xx = np.mgrid[0:T, 0:T]
    for c in ((16, 16), (48, 16), (16, 48), (48, 48), (32, 32)):
        m = ((xx - c[0]) ** 2 + (yy - c[1]) ** 2) < 16
        img[m] = [90, 20, 20]
    return img

def rubble():
    img = np.zeros((T, T, 3), np.float32) + 30
    r = np.random.default_rng(61)
    im = Image.new("RGB", (T, T), (30, 28, 26))
    d = ImageDraw.Draw(im)
    for _ in range(60):
        x, y = r.integers(-6, T, 2)
        s = r.integers(6, 16)
        g = int(r.integers(70, 140))
        d.ellipse((x, y, x + s, y + s * 0.8), fill=(g, g - 6, g - 14), outline=(g // 2, g // 2, g // 2))
    return np.asarray(im, np.float32)

def textures():
    tex = {}
    granite = stone_blocks((84, 82, 80), (140, 136, 130), (46, 44, 42), 4, 1)
    magma = colorize(noise(6, 4, 2), (60, 26, 18), (120, 54, 30))
    magma = veins(magma, (200, 90, 30), 3, 4, 1.2)
    quartz = colorize(noise(10, 4, 4), (170, 170, 180), (235, 235, 245))
    quartz = veins(quartz, (255, 255, 255), 5, 6, 0.9)
    tex["TX_GRANITE"] = granite
    tex["TX_MAGMA"] = magma
    tex["TX_QUARTZ"] = quartz
    tex["TX_MAGMA_T"] = flecks(magma, (255, 210, 60), 6, 50)
    tex["TX_QUARTZ_T"] = flecks(quartz, (240, 190, 40), 7, 50)
    tex["TX_DOOR"] = wood_door()
    tex["TX_PERM"] = stone_blocks((50, 50, 56), (84, 84, 92), (24, 24, 28), 2, 8)
    tex["TX_RUBBLE"] = rubble()
    for i in range(6):
        tex[f"TX_SHOP{i + 1}"] = shop_front(i + 1, 70 + i)
    tex["TX_HOUSE"] = plaster()
    tex["TX_TREE"] = hedge()
    tex["TX_FLOOR"] = flagstones((62, 60, 56), (92, 88, 82), 81, 32, (34, 32, 30))
    tex["TX_CEIL"] = colorize(noise(6, 4, 82), (34, 32, 30), (70, 66, 62))
    g = colorize(noise(12, 4, 83), (40, 96, 34), (84, 150, 60))
    tex["TX_GRASS"] = flecks(g, (120, 180, 80), 84, 60)
    road = colorize(noise(8, 4, 85), (110, 90, 64), (160, 136, 100))
    tex["TX_ROAD"] = flecks(road, (90, 80, 70), 86, 70)
    tex["TX_STAIR_DN"] = stairs(True)
    tex["TX_STAIR_UP"] = stairs(False)
    tex["TX_TRAP"] = trap_floor()
    tex["TX_ROOMFLOOR"] = flagstones((70, 66, 60), (104, 98, 90), 87, 16, (40, 38, 36))
    return tex

# ---------------------------------------------------------------------------------------------------
# sprites: drawn large on a transparent canvas, scaled to 96 x 96
S = 4
C = 96 * S

def canvas():
    im = Image.new("RGBA", (C, C), (0, 0, 0, 0))
    return im, ImageDraw.Draw(im)

def P(*v):  # 96-unit coordinates to canvas pixels
    return [x * S for x in v]

def dark(c, f=0.6):
    return tuple(int(v * f) for v in c[:3])

def light(c, f=1.35):
    return tuple(min(255, int(v * f)) for v in c[:3])

def ell(d, x0, y0, x1, y1, c, outline=True):
    d.ellipse(P(x0, y0, x1, y1), fill=c, outline=dark(c, 0.45) if outline else None, width=S)

def rect(d, x0, y0, x1, y1, c, outline=True):
    d.rectangle(P(x0, y0, x1, y1), fill=c, outline=dark(c, 0.45) if outline else None, width=S)

def poly(d, pts, c, outline=True):
    d.polygon([(x * S, y * S) for x, y in pts], fill=c, outline=dark(c, 0.45) if outline else None)

def line(d, pts, c, w=2):
    d.line([(x * S, y * S) for x, y in pts], fill=c, width=int(w * S))

def eyes(d, cx, y, sep, r, c=(255, 230, 80), pupil=(20, 10, 10)):
    for sx in (-1, 1):
        ell(d, cx + sx * sep - r, y - r, cx + sx * sep + r, y + r, c, False)
        ell(d, cx + sx * sep - r * 0.45, y - r * 0.45, cx + sx * sep + r * 0.45, y + r * 0.45, pupil, False)

def shade_body(im):
    """Soft light from the upper left over the whole figure."""
    a = np.asarray(im).astype(np.float32)
    h = a.shape[0]
    yy, xx = np.mgrid[0:h, 0:h]
    f = 1.12 - 0.28 * (xx + yy) / (2 * h)
    a[..., :3] *= f[..., None]
    return Image.fromarray(np.clip(a, 0, 255).astype(np.uint8), "RGBA")

# --- body plans --------------------------------------------------------------------------------------
def humanoid(d, skin, cloth, h=80, w=1.0, head="human", weapon=None, armor=None, hood=None, hat=None, cape=None,
             robe=False, tusks=False, bones=False, wraps=False, crown=False, wings=None, horns=False, fire=False, belly=None):
    cx = 48
    top = 96 - h
    hw = 13 * w
    head_r = 9 * (w ** 0.5) * (h / 80) ** 0.4
    sh = top + head_r * 2 + 2                      # shoulders
    hip = top + h * 0.58
    if wings:
        poly(d, [(cx - 4, sh + 4), (cx - 46, top - 2), (cx - 40, sh + 20), (cx - 44, hip + 6), (cx - 6, hip)], wings)
        poly(d, [(cx + 4, sh + 4), (cx + 46, top - 2), (cx + 40, sh + 20), (cx + 44, hip + 6), (cx + 6, hip)], wings)
    if cape:
        poly(d, [(cx - hw - 3, sh), (cx + hw + 3, sh), (cx + hw + 9, 94), (cx - hw - 9, 94)], cape)
    if fire:
        for k in range(14):
            x = cx + rng.uniform(-30, 30); y = rng.uniform(top + 10, 90)
            ell(d, x - 6, y - 10, x + 6, y + 6, (255, int(rng.uniform(80, 180)), 20, 255), False)
    legc = dark(cloth, 0.8) if not bones else skin
    if robe:
        poly(d, [(cx - hw, sh), (cx + hw, sh), (cx + hw + 7, 95), (cx - hw - 7, 95)], cloth)
        line(d, [(cx, sh + 4), (cx, 94)], dark(cloth, 0.7), 1)
    else:
        lw = 5 * w
        rect(d, cx - hw + 1, hip, cx - hw + 1 + lw * 1.6, 95, legc)
        rect(d, cx + hw - 1 - lw * 1.6, hip, cx + hw - 1, 95, legc)
        rect(d, cx - hw - 1, 91, cx - hw + lw * 1.9, 95, (50, 36, 24))
        rect(d, cx + hw - lw * 1.9, 91, cx + hw + 1, 95, (50, 36, 24))
        poly(d, [(cx - hw, sh), (cx + hw, sh), (cx + hw - 1, hip + 3), (cx - hw + 1, hip + 3)], cloth)
    if belly:
        ell(d, cx - hw * 0.8, sh + 6, cx + hw * 0.8, hip + 4, belly)
    if armor:
        poly(d, [(cx - hw + 2, sh + 1), (cx + hw - 2, sh + 1), (cx + hw - 3, hip), (cx - hw + 3, hip)], armor)
        line(d, [(cx - hw + 4, sh + 8), (cx + hw - 4, sh + 8)], light(armor), 1)
        line(d, [(cx, sh + 2), (cx, hip - 1)], dark(armor), 1)
    if bones:
        for k in range(4):
            y = sh + 5 + k * 5
            line(d, [(cx - hw + 4, y), (cx + hw - 4, y)], skin, 1.5)
        line(d, [(cx, sh), (cx, hip)], skin, 2)
    if wraps:
        for k in range(8):
            y = sh + k * (95 - sh) / 8
            line(d, [(cx - hw - 2, y), (cx + hw + 2, y + 3)], dark(cloth, 0.75), 1)
    # arms
    aw = 4.5 * w
    armc = skin if not robe else cloth
    rect(d, cx - hw - aw, sh + 1, cx - hw + 0.5, hip - 2, armc)
    rect(d, cx + hw - 0.5, sh + 1, cx + hw + aw, hip - 2, armc)
    ell(d, cx - hw - aw - 1, hip - 6, cx - hw + 1.5, hip, skin)
    ell(d, cx + hw - 1.5, hip - 6, cx + hw + aw + 1, hip, skin)
    # weapon in the right hand (viewer's left)
    hx, hy = cx - hw - aw / 2, hip - 3
    if weapon == "sword":
        line(d, [(hx, hy), (hx - 2, hy - 34)], (210, 215, 225), 2.6); line(d, [(hx - 5, hy - 2), (hx + 5, hy - 2)], (150, 120, 60), 2)
    elif weapon == "staff":
        line(d, [(hx, 94), (hx, top - 4)], (120, 80, 40), 2.4); ell(d, hx - 4, top - 10, hx + 4, top - 2, (120, 200, 255))
    elif weapon == "club":
        line(d, [(hx, hy + 2), (hx - 6, hy - 26)], (110, 76, 40), 4); ell(d, hx - 11, hy - 36, hx - 1, hy - 20, (110, 76, 40))
    elif weapon == "axe":
        line(d, [(hx, hy + 2), (hx, hy - 32)], (110, 76, 40), 2.6); poly(d, [(hx, hy - 32), (hx - 12, hy - 36), (hx - 12, hy - 20), (hx, hy - 24)], (190, 190, 200))
    elif weapon == "mace":
        line(d, [(hx, hy + 2), (hx, hy - 24)], (110, 76, 40), 2.4); ell(d, hx - 6, hy - 32, hx + 6, hy - 20, (170, 170, 180))
    elif weapon == "dagger":
        line(d, [(hx, hy), (hx - 1, hy - 14)], (220, 220, 230), 2)
    elif weapon == "bow":
        d.arc(P(hx - 14, hy - 30, hx + 2, hy + 6), 100, 260, fill=(120, 80, 40), width=int(2.2 * S)); line(d, [(hx - 4, hy - 28), (hx - 4, hy + 4)], (220, 220, 200), 0.6)
    elif weapon == "hammer":
        line(d, [(hx, hy + 2), (hx, hy - 28)], (110, 76, 40), 2.4); rect(d, hx - 7, hy - 34, hx + 7, hy - 25, (200, 180, 90))
    elif weapon == "whip":
        line(d, [(hx, hy), (hx - 12, hy - 20), (hx - 26, hy - 10), (hx - 40, hy - 30)], (255, 120, 30), 1.6)
    # head
    hy0 = top
    if head == "skull":
        ell(d, cx - head_r, hy0, cx + head_r, hy0 + head_r * 2.1, (230, 225, 205))
        ell(d, cx - head_r * 0.6, hy0 + head_r * 0.7, cx - head_r * 0.1, hy0 + head_r * 1.2, (20, 20, 20), False)
        ell(d, cx + head_r * 0.1, hy0 + head_r * 0.7, cx + head_r * 0.6, hy0 + head_r * 1.2, (20, 20, 20), False)
        line(d, [(cx - 3, hy0 + head_r * 1.7), (cx + 3, hy0 + head_r * 1.7)], (40, 40, 40), 1)
    else:
        ell(d, cx - head_r, hy0, cx + head_r, hy0 + head_r * 2.1, skin)
        if head == "snout":
            ell(d, cx - head_r * 0.6, hy0 + head_r * 1.0, cx + head_r * 0.6, hy0 + head_r * 2.2, light(skin, 1.15))
            ell(d, cx - 2, hy0 + head_r * 1.2, cx + 2, hy0 + head_r * 1.5, (30, 20, 20), False)
        ey = hy0 + head_r * 0.85
        ec = (255, 60, 40) if (tusks or horns or fire) else (255, 255, 255)
        eyes(d, cx, ey, head_r * 0.42, head_r * 0.22, ec, (20, 10, 10))
        if tusks:
            poly(d, [(cx - 4, hy0 + head_r * 1.6), (cx - 2.5, hy0 + head_r * 1.15), (cx - 1.5, hy0 + head_r * 1.6)], (240, 235, 210), False)
            poly(d, [(cx + 4, hy0 + head_r * 1.6), (cx + 2.5, hy0 + head_r * 1.15), (cx + 1.5, hy0 + head_r * 1.6)], (240, 235, 210), False)
        else:
            line(d, [(cx - 2.5, hy0 + head_r * 1.55), (cx + 2.5, hy0 + head_r * 1.55)], dark(skin, 0.4), 0.8)
    if horns:
        poly(d, [(cx - head_r * 0.7, hy0 + 3), (cx - head_r * 1.6, hy0 - 9), (cx - head_r * 0.2, hy0 + 1)], (60, 40, 30))
        poly(d, [(cx + head_r * 0.7, hy0 + 3), (cx + head_r * 1.6, hy0 - 9), (cx + head_r * 0.2, hy0 + 1)], (60, 40, 30))
    if hood:
        poly(d, [(cx - head_r - 3, hy0 + head_r * 2.2), (cx - head_r - 2, hy0 + 2), (cx, hy0 - 5), (cx + head_r + 2, hy0 + 2),
                 (cx + head_r + 3, hy0 + head_r * 2.2), (cx + head_r * 0.8, hy0 + head_r * 0.6), (cx - head_r * 0.8, hy0 + head_r * 0.6)], hood)
    if hat == "wizard":
        poly(d, [(cx - head_r - 6, hy0 + 4), (cx + head_r + 6, hy0 + 4), (cx + 2, hy0 - 22)], cloth)
    elif hat == "helm":
        d.chord(P(cx - head_r - 1, hy0 - 2, cx + head_r + 1, hy0 + head_r * 1.6), 180, 360, fill=(170, 170, 180), outline=(70, 70, 80), width=S)
        line(d, [(cx, hy0 - 1), (cx, hy0 + head_r * 1.5)], (110, 110, 120), 1.2)
    elif hat == "cap":
        d.chord(P(cx - head_r, hy0 - 1, cx + head_r, hy0 + head_r * 1.3), 180, 360, fill=(110, 76, 40), outline=(60, 40, 20), width=S)
    if crown:
        poly(d, [(cx - head_r, hy0 + 2), (cx - head_r, hy0 - 6), (cx - head_r / 2, hy0 - 1), (cx, hy0 - 8), (cx + head_r / 2, hy0 - 1), (cx + head_r, hy0 - 6), (cx + head_r, hy0 + 2)], (230, 190, 60))

def quadruped(d, body, h=40, length=60, head="dog", tail=True, legs=4, fur=None, spots=None, mane=None):
    gy = 95
    by0 = gy - h
    bx0, bx1 = 48 - length / 2, 48 + length / 2
    lh = h * 0.42
    for k, x in enumerate((bx0 + 6, bx0 + 13, bx1 - 15, bx1 - 8)):
        c = dark(body, 0.75) if k in (1, 3) else body
        rect(d, x - 2.5, gy - lh - 4, x + 2.5, gy, c)
    if tail:
        line(d, [(bx0 + 3, by0 + h * 0.3), (bx0 - 9, by0 + h * 0.05), (bx0 - 12, by0 - h * 0.15)], body, 3)
    ell(d, bx0, by0 + h * 0.12, bx1, gy - lh + 2, body)
    if spots:
        for k in range(5):
            x = rng.uniform(bx0 + 6, bx1 - 10); y = rng.uniform(by0 + h * 0.2, gy - lh - 4)
            ell(d, x - 3, y - 2, x + 3, y + 2, spots, False)
    if mane:
        ell(d, bx1 - 18, by0 - 2, bx1 + 2, by0 + h * 0.6, mane)
    # head at the right end
    hx, hy = bx1 + 2, by0 + h * 0.1
    hs = h * 0.34
    if head == "dog":
        ell(d, hx - hs, hy - hs * 0.6, hx + hs * 0.6, hy + hs * 0.9, body)
        ell(d, hx, hy, hx + hs * 1.1, hy + hs * 0.8, light(body, 1.1))
        poly(d, [(hx - hs * 0.8, hy - hs * 0.3), (hx - hs * 0.5, hy - hs * 1.4), (hx - hs * 0.1, hy - hs * 0.5)], dark(body, 0.8))
        ell(d, hx + hs * 0.85, hy + hs * 0.1, hx + hs * 1.2, hy + hs * 0.4, (20, 20, 20), False)
        ell(d, hx - hs * 0.25, hy - hs * 0.1, hx + hs * 0.05, hy + hs * 0.2, (255, 220, 60), False)
    elif head == "cat":
        ell(d, hx - hs, hy - hs * 0.6, hx + hs * 0.7, hy + hs, body)
        poly(d, [(hx - hs * 0.8, hy - hs * 0.2), (hx - hs * 0.7, hy - hs * 1.3), (hx - hs * 0.2, hy - hs * 0.5)], body)
        poly(d, [(hx + hs * 0.1, hy - hs * 0.5), (hx + hs * 0.5, hy - hs * 1.3), (hx + hs * 0.6, hy - hs * 0.1)], body)
        eyes(d, hx - hs * 0.15, hy + hs * 0.15, hs * 0.35, hs * 0.16, (120, 230, 80))
    elif head == "rat":
        ell(d, hx - hs, hy - hs * 0.4, hx + hs * 1.2, hy + hs * 0.7, body)
        ell(d, hx - hs * 0.7, hy - hs * 0.9, hx - hs * 0.1, hy - hs * 0.1, light(body, 1.2))
        ell(d, hx + hs * 1.0, hy - hs * 0.05, hx + hs * 1.3, hy + hs * 0.25, (230, 140, 150), False)
        ell(d, hx + hs * 0.2, hy - hs * 0.1, hx + hs * 0.45, hy + hs * 0.15, (200, 20, 20), False)
    elif head == "lizard":
        ell(d, hx - hs * 0.8, hy - hs * 0.2, hx + hs * 1.5, hy + hs * 0.7, body)
        ell(d, hx + hs * 0.2, hy - hs * 0.1, hx + hs * 0.55, hy + hs * 0.25, (255, 220, 40), False)
        line(d, [(hx + hs * 0.6, hy + hs * 0.5), (hx + hs * 1.4, hy + hs * 0.45)], dark(body, 0.4), 0.8)

def dragon(d, body, belly, wing, big=False, breath=None):
    s = 1.0 if big else 0.82
    gy = 95
    # tail
    line(d, [(30, 80), (12, 86), (4, 74), (8, 64)], body, 7 * s)
    # wings
    poly(d, [(40, 52), (18, 10 if big else 22), (34, 30), (44, 18 if big else 28), (56, 46)], wing)
    poly(d, [(46, 50), (70, 6 if big else 18), (68, 30), (84, 22 if big else 32), (64, 54)], dark(wing, 0.8))
    # body and legs
    rect(d, 30, gy - 22 * s, 38, gy, dark(body, 0.8)); rect(d, 58, gy - 22 * s, 66, gy, dark(body, 0.8))
    ell(d, 24, gy - 46 * s, 76, gy - 12 * s, body)
    ell(d, 34, gy - 34 * s, 70, gy - 14 * s, belly)
    rect(d, 36, gy - 20 * s, 44, gy, body); rect(d, 62, gy - 20 * s, 70, gy, body)
    # neck and head
    line(d, [(66, gy - 36 * s), (74, gy - 54 * s), (78, gy - 64 * s)], body, 9 * s)
    ell(d, 70, gy - 74 * s, 92, gy - 58 * s, body)
    poly(d, [(74, gy - 72 * s), (70, gy - 86 * s), (79, gy - 73 * s)], light(body, 1.3))
    ell(d, 80, gy - 71 * s, 85, gy - 66 * s, (255, 230, 40), False)
    if breath:
        for k in range(10):
            x = 92 + k * 0.4; y = gy - 64 * s + rng.uniform(-6, 6)
            ell(d, x - 3, y - 3, x + 3, y + 3, breath, False)
    # spines
    for k in range(6):
        x = 32 + k * 7
        poly(d, [(x, gy - 44 * s), (x + 3, gy - 52 * s), (x + 6, gy - 44 * s)], light(body, 1.2))

def serpent(d, body, belly, h=30, naga=False, skin=None):
    pts = [(12, 92), (26, 84), (42, 92), (58, 84), (70, 88)]
    for k in range(len(pts) - 1):
        line(d, [pts[k], pts[k + 1]], body, 8)
    if naga:
        ell(d, 56, 50, 80, 92, body)
        humanoid_top = [(60, 60)]
        ell(d, 58, 34, 78, 58, skin or (120, 170, 90))
        ell(d, 60, 16, 78, 36, skin or (120, 170, 90))
        eyes(d, 69, 25, 3.5, 1.8, (255, 220, 60))
        rect(d, 52, 40, 58, 56, skin or (120, 170, 90)); rect(d, 78, 40, 84, 56, skin or (120, 170, 90))
    else:
        line(d, [(70, 88), (76, 70), (78, 62)], body, 8)
        ell(d, 70, 52, 90, 66, body)
        ell(d, 80, 55, 84, 59, (20, 20, 20), False)
        line(d, [(88, 62), (94, 64), (96, 60)], (220, 40, 40), 1)
    for k in range(10):
        x = 14 + k * 6
        ell(d, x - 1.5, 87, x + 1.5, 90, belly, False)

def blob(d, c, h=40, cube=False):
    if cube:
        rect(d, 14, 95 - h, 82, 95, c)
        poly(d, [(14, 95 - h), (26, 95 - h - 10), (94, 95 - h - 10), (82, 95 - h)], light(c, 1.2))
        poly(d, [(82, 95 - h), (94, 95 - h - 10), (94, 85), (82, 95)], dark(c, 0.8))
        for k in range(5):
            x = rng.uniform(22, 74); y = rng.uniform(100 - h, 90)
            ell(d, x - 3, y - 3, x + 3, y + 3, light(c, 1.5), False)
        return
    ell(d, 48 - h * 0.9, 95 - h, 48 + h * 0.9, 97, c)
    ell(d, 48 - h * 0.5, 95 - h * 0.9, 48, 95 - h * 0.55, light(c, 1.4), False)
    for k in range(6):
        x = rng.uniform(48 - h * 0.7, 48 + h * 0.7); y = rng.uniform(95 - h * 0.6, 92)
        ell(d, x - 2, y - 2, x + 2, y + 2, dark(c, 0.8), False)

def mold(d, c):
    for k in range(28):
        x = rng.uniform(22, 74); y = rng.uniform(58, 92)
        r = rng.uniform(5, 11)
        ell(d, x - r, y - r, x + r, y + r, tuple(int(v * rng.uniform(0.75, 1.15)) for v in c))
    for k in range(40):
        x = rng.uniform(20, 76); y = rng.uniform(52, 92)
        line(d, [(x, y), (x + rng.uniform(-3, 3), y - rng.uniform(3, 6))], light(c, 1.3), 0.6)

def mushrooms(d, cap, stem=(220, 210, 190)):
    for (x, s) in ((30, 1.0), (52, 1.3), (70, 0.9), (42, 0.7), (62, 0.6)):
        rect(d, x - 3 * s, 95 - 18 * s, x + 3 * s, 95, stem)
        d.chord(P(x - 12 * s, 95 - 30 * s, x + 12 * s, 95 - 8 * s), 180, 360, fill=cap, outline=dark(cap, 0.4), width=S)
        for k in range(3):
            ell(d, x - 8 * s + k * 6 * s, 95 - 24 * s, x - 6 * s + k * 6 * s, 95 - 22 * s, light(cap, 1.6), False)

def floating_eye(d):
    ell(d, 18, 30, 78, 90, (230, 215, 210))
    for k in range(10):
        a = rng.uniform(0, 6.28)
        line(d, [(48 + math.cos(a) * 26, 60 + math.sin(a) * 26), (48 + math.cos(a + 0.3) * 18, 60 + math.sin(a + 0.3) * 18)], (200, 40, 40), 0.7)
    ell(d, 32, 44, 64, 76, (60, 140, 220))
    ell(d, 40, 52, 56, 68, (10, 10, 20))
    ell(d, 36, 46, 44, 54, (255, 255, 255), False)

def insect(d, c, spider=False, ant=False):
    if spider:
        for k in range(4):
            for sx in (-1, 1):
                x0 = 48 + sx * 8
                line(d, [(x0, 70), (48 + sx * (22 + k * 4), 56 - k * 2), (48 + sx * (30 + k * 5), 94)], dark(c, 0.8), 2)
        ell(d, 28, 52, 68, 86, c)
        ell(d, 48, 64, 72, 84, light(c, 1.1))
        for k in range(4):
            ell(d, 60 + (k % 2) * 6, 70 + (k // 2) * 4, 63 + (k % 2) * 6, 73 + (k // 2) * 4, (255, 40, 40), False)
        return
    for k in range(3):
        for sx in (0, 1):
            x0 = 34 + k * 12
            line(d, [(x0, 80), (x0 + (-6 if sx else 6), 88), (x0 + (-4 if sx else 8), 95)], dark(c, 0.7), 1.6)
    ell(d, 14, 66, 42, 88, c)
    ell(d, 40, 72, 56, 86, c)
    ell(d, 54, 64, 76, 84, c)
    line(d, [(70, 66), (78, 54)], dark(c), 1); line(d, [(74, 68), (86, 58)], dark(c), 1)
    ell(d, 66, 70, 70, 74, (250, 250, 250), False)

def worms(d, c):
    for k in range(6):
        x = rng.uniform(16, 70); y = rng.uniform(70, 88)
        pts = [(x + i * 4, y + math.sin(i + k) * 3) for i in range(6)]
        line(d, pts, c, 4.5)
        ell(d, pts[-1][0] - 2.5, pts[-1][1] - 2.5, pts[-1][0] + 2.5, pts[-1][1] + 2.5, light(c, 1.1), False)

def bat(d, c):
    poly(d, [(48, 40), (8, 24), (16, 40), (6, 50), (26, 50), (40, 62)], c)
    poly(d, [(48, 40), (88, 24), (80, 40), (90, 50), (70, 50), (56, 62)], c)
    ell(d, 38, 34, 58, 64, dark(c, 0.85))
    poly(d, [(40, 38), (42, 26), (46, 36)], dark(c)); poly(d, [(56, 38), (54, 26), (50, 36)], dark(c))
    eyes(d, 48, 44, 4, 1.8, (255, 60, 60))

def golem(d, c):
    rect(d, 28, 64, 42, 95, dark(c, 0.85)); rect(d, 54, 64, 68, 95, dark(c, 0.85))
    rect(d, 22, 28, 74, 68, c)
    rect(d, 10, 30, 24, 70, c); rect(d, 72, 30, 86, 70, c)
    rect(d, 36, 8, 60, 30, light(c, 1.1))
    eyes(d, 48, 18, 6, 2.4, (255, 150, 30))
    for k in range(6):
        x = rng.uniform(26, 70); y = rng.uniform(32, 64)
        line(d, [(x, y), (x + rng.uniform(-6, 6), y + rng.uniform(2, 8))], dark(c, 0.5), 0.8)

def ghost(d, c, dread=False):
    poly(d, [(28, 40), (68, 40), (76, 92), (68, 84), (60, 94), (52, 84), (44, 94), (36, 84), (26, 92)], c)
    ell(d, 28, 12, 68, 54, c)
    eyes(d, 48, 32, 8, 3.4, (20, 20, 30) if not dread else (255, 40, 40), (0, 0, 0))
    ell(d, 42, 40, 54, 48, (30, 30, 40), False)
    if dread:
        line(d, [(28, 50), (10, 62)], c, 4); line(d, [(68, 50), (86, 62)], c, 4)

def ant_like(d, c):
    insect(d, c)

# --- monster table: sprite name -> drawing ------------------------------------------------------------
def make_sprite(name):
    im, d = canvas()
    n = name[4:]
    H = humanoid
    if n == "DOG": quadruped(d, (150, 110, 70), 34, 52, "dog")
    elif n == "CAT": quadruped(d, (120, 120, 120), 26, 40, "cat")
    elif n == "URCHIN": H(d, (220, 180, 150), (100, 90, 70), 54, 0.8)
    elif n == "DRUNK": H(d, (230, 160, 140), (140, 60, 60), 74, 1.0, belly=(150, 70, 70))
    elif n == "MERCHANT": H(d, (220, 180, 150), (60, 100, 150), 76, 1.0, robe=True, hat="cap")
    elif n == "AGENT": H(d, (200, 170, 140), (40, 40, 50), 78, 1.0, hood=(30, 30, 36), weapon="dagger", cape=(30, 30, 36))
    elif n == "MOLD": mold(d, (140, 140, 130))
    elif n == "MUSHROOM": mushrooms(d, (150, 150, 140))
    elif n == "MOUSE": quadruped(d, (235, 235, 230), 18, 30, "rat")
    elif n == "SNAKE": serpent(d, (235, 235, 225), (200, 200, 180))
    elif n == "KOBOLD": H(d, (150, 120, 60), (110, 80, 50), 60, 0.9, head="snout", weapon="dagger")
    elif n == "WORM": worms(d, (235, 230, 220))
    elif n == "EYE": floating_eye(d)
    elif n == "LIZARD": quadruped(d, (120, 110, 90), 18, 50, "lizard")
    elif n == "JACKAL": quadruped(d, (180, 140, 80), 30, 48, "dog")
    elif n == "ANT": insect(d, (60, 40, 30))
    elif n == "SPIDER": insect(d, (50, 40, 40), spider=True)
    elif n == "FROG": quadruped(d, (70, 160, 60), 22, 44, "lizard", tail=False, spots=(40, 110, 40))
    elif n == "JELLY_WHITE": blob(d, (230, 230, 225), 34)
    elif n == "JELLY_BLUE": blob(d, (90, 140, 230), 36)
    elif n == "NOVICE_WARRIOR": H(d, (220, 180, 150), (120, 90, 60), 76, 1.0, weapon="sword", armor=(140, 110, 70), hat="cap")
    elif n == "NOVICE_MAGE": H(d, (220, 180, 150), (140, 60, 160), 76, 1.0, robe=True, weapon="staff", hat="wizard")
    elif n == "NOVICE_PRIEST": H(d, (220, 180, 150), (220, 220, 210), 76, 1.0, robe=True, weapon="mace")
    elif n == "NAGA": serpent(d, (70, 140, 60), (140, 190, 100), naga=True, skin=(120, 170, 90))
    elif n == "KOBOLD_LARGE": H(d, (140, 110, 50), (100, 70, 40), 70, 1.1, head="snout", weapon="club")
    elif n == "ORC_CAVE": H(d, (110, 130, 70), (80, 60, 40), 74, 1.1, tusks=True, weapon="axe", armor=(90, 80, 70))
    elif n == "ORC_SNAGA": H(d, (120, 140, 80), (90, 70, 50), 68, 1.0, tusks=True, weapon="dagger")
    elif n == "ORC_BLACK": H(d, (70, 80, 60), (40, 40, 44), 76, 1.15, tusks=True, weapon="sword", armor=(50, 50, 56), hat="helm")
    elif n == "BULLROARER": H(d, (220, 180, 150), (60, 120, 60), 60, 1.1, weapon="club", hat="cap", cape=(140, 40, 40))
    elif n == "WOLF": quadruped(d, (120, 120, 130), 38, 60, "dog")
    elif n == "FANG": quadruped(d, (90, 70, 50), 36, 54, "dog")
    elif n == "WORMTONGUE": H(d, (210, 190, 170), (40, 60, 40), 78, 0.9, robe=True, weapon="staff", hood=(30, 50, 30))
    elif n == "SKELETON": H(d, (230, 225, 205), (230, 225, 205), 78, 0.9, head="skull", bones=True, weapon="sword")
    elif n == "ZOMBIE": H(d, (120, 150, 110), (80, 70, 60), 74, 1.0, tusks=True, wraps=True)
    elif n == "BAT": bat(d, (90, 70, 60))
    elif n == "URUK": H(d, (80, 90, 70), (40, 40, 40), 84, 1.25, tusks=True, weapon="sword", armor=(80, 80, 90), hat="helm")
    elif n == "OGRE": H(d, (180, 140, 100), (110, 80, 50), 90, 1.5, tusks=True, weapon="club", belly=(190, 150, 110))
    elif n == "HILL_GIANT": H(d, (200, 160, 120), (120, 100, 70), 94, 1.6, weapon="club")
    elif n == "WARG": quadruped(d, (70, 70, 80), 44, 66, "dog", mane=(50, 50, 56))
    elif n == "TROLL_CAVE": H(d, (100, 120, 100), (70, 80, 60), 90, 1.5, tusks=True, weapon="club")
    elif n == "GHOUL": H(d, (150, 170, 150), (70, 70, 60), 76, 0.95, tusks=True)
    elif n == "WIGHT": H(d, (180, 190, 200), (60, 60, 70), 80, 1.0, robe=True, weapon="sword", crown=False, hood=(50, 50, 60))
    elif n == "CUBE": blob(d, (110, 220, 160), 56, cube=True)
    elif n == "TROLL_STONE": H(d, (130, 130, 120), (90, 90, 80), 90, 1.55, tusks=True, weapon="club")
    elif n == "DRAGON_BLUE_Y": dragon(d, (60, 100, 200), (150, 180, 230), (50, 80, 170))
    elif n == "DRAGON_GREEN_Y": dragon(d, (50, 150, 70), (150, 210, 120), (40, 120, 60))
    elif n == "FIRE_GIANT": H(d, (220, 120, 80), (150, 40, 20), 95, 1.6, weapon="sword", armor=(170, 90, 40))
    elif n == "FROST_GIANT": H(d, (180, 210, 240), (90, 120, 160), 95, 1.6, weapon="axe", armor=(140, 170, 200))
    elif n == "GHOST": ghost(d, (210, 220, 235))
    elif n == "MUMMY": H(d, (200, 190, 150), (200, 190, 150), 80, 1.0, wraps=True, tusks=True)
    elif n == "VAMPIRE": H(d, (220, 210, 210), (40, 20, 30), 82, 1.0, cape=(110, 10, 20), armor=(60, 30, 40))
    elif n == "BASILISK": quadruped(d, (80, 110, 60), 34, 70, "lizard", spots=(40, 60, 30), mane=(60, 90, 50))
    elif n == "GOLEM": golem(d, (130, 125, 115))
    elif n == "DRAGON_RED_Y": dragon(d, (190, 50, 40), (230, 160, 90), (150, 30, 30))
    elif n == "OLOG": H(d, (60, 70, 60), (40, 40, 40), 94, 1.6, tusks=True, weapon="axe", armor=(60, 60, 64))
    elif n == "DRAGON_BLUE_A": dragon(d, (40, 70, 190), (140, 170, 230), (30, 50, 150), big=True, breath=(180, 220, 255))
    elif n == "LICH": H(d, (230, 225, 205), (80, 20, 90), 82, 0.95, head="skull", robe=True, weapon="staff", crown=True)
    elif n == "DREAD": ghost(d, (90, 90, 110), dread=True)
    elif n == "DRAGON_RED_A": dragon(d, (180, 30, 20), (240, 150, 70), (130, 20, 20), big=True, breath=(255, 160, 40))
    elif n == "VAMPIRE_LORD": H(d, (230, 220, 220), (20, 10, 20), 86, 1.05, cape=(140, 0, 20), armor=(50, 20, 40), crown=True, weapon="sword")
    elif n == "DRAGON_MH": dragon(d, (150, 60, 170), (230, 200, 90), (60, 140, 160), big=True, breath=(255, 255, 140))
    elif n == "BALROG": H(d, (60, 30, 20), (40, 20, 10), 96, 1.6, horns=True, wings=(50, 20, 10), weapon="whip", fire=True)
    elif n == "PC_WARRIOR": H(d, (225, 185, 155), (110, 110, 130), 80, 1.05, weapon="sword", armor=(170, 175, 190), hat="helm")
    elif n == "PC_MAGE": H(d, (225, 185, 155), (50, 70, 170), 80, 0.95, robe=True, weapon="staff", hat="wizard")
    elif n == "PC_PRIEST": H(d, (225, 185, 155), (230, 230, 220), 80, 1.0, robe=True, weapon="mace", cape=(200, 170, 80))
    elif n == "PC_ROGUE": H(d, (225, 185, 155), (60, 50, 40), 78, 0.95, weapon="dagger", hood=(50, 44, 36), cape=(40, 36, 30))
    elif n == "PC_RANGER": H(d, (225, 185, 155), (60, 100, 50), 80, 1.0, weapon="bow", hood=(50, 90, 40), armor=(110, 90, 60))
    elif n == "PC_PALADIN": H(d, (225, 185, 155), (200, 200, 210), 82, 1.1, weapon="hammer", armor=(220, 200, 120), hat="helm", cape=(40, 60, 150))
    else:
        item(d, n)
    return shade_body(im)

def item(d, n):
    if n == "I_WEAPON":
        line(d, [(30, 92), (66, 56)], (110, 76, 40), 4); line(d, [(62, 54), (86, 30)], (215, 220, 230), 4); line(d, [(56, 52), (66, 62)], (200, 170, 70), 3)
    elif n == "I_ARMOR":
        poly(d, [(26, 50), (40, 44), (56, 44), (70, 50), (66, 66), (64, 94), (32, 94), (30, 66)], (170, 170, 185))
        line(d, [(48, 46), (48, 92)], (110, 110, 120), 1.2)
    elif n == "I_SHIELD":
        poly(d, [(28, 50), (68, 50), (66, 76), (48, 94), (30, 76)], (150, 40, 40)); poly(d, [(44, 54), (52, 54), (52, 86), (44, 86)], (220, 200, 100))
    elif n == "I_HELM":
        d.chord(P(26, 54, 70, 98), 180, 360, fill=(170, 170, 180), outline=(70, 70, 80), width=S); rect(d, 26, 74, 70, 80, (130, 130, 140))
    elif n == "I_GLOVES":
        ell(d, 26, 66, 46, 94, (130, 90, 50)); ell(d, 50, 66, 70, 94, (130, 90, 50))
    elif n == "I_BOOTS":
        poly(d, [(26, 60), (38, 60), (38, 86), (50, 88), (50, 94), (26, 94)], (100, 70, 40)); poly(d, [(54, 60), (66, 60), (66, 86), (78, 88), (78, 94), (54, 94)], (90, 64, 36))
    elif n == "I_CLOAK":
        poly(d, [(38, 52), (58, 52), (72, 94), (24, 94)], (60, 90, 60))
    elif n == "I_TORCH":
        line(d, [(40, 94), (54, 62)], (120, 80, 40), 4); ell(d, 46, 44, 64, 66, (255, 170, 40), False); ell(d, 50, 50, 60, 62, (255, 240, 140), False)
    elif n == "I_LANTERN":
        rect(d, 36, 60, 60, 92, (190, 150, 60)); rect(d, 40, 66, 56, 86, (255, 220, 120)); d.arc(P(38, 48, 58, 68), 180, 360, fill=(150, 120, 50), width=2 * S)
    elif n == "I_RING":
        ell(d, 34, 66, 62, 94, (230, 190, 60)); ell(d, 40, 72, 56, 88, (0, 0, 0, 0), False); ell(d, 44, 60, 52, 68, (80, 220, 255))
    elif n == "I_POTION":
        ell(d, 32, 66, 64, 96, (200, 60, 200)); rect(d, 43, 52, 53, 68, (200, 220, 230)); rect(d, 42, 48, 54, 53, (150, 100, 60)); ell(d, 38, 72, 46, 80, (255, 200, 255), False)
    elif n == "I_SCROLL":
        rect(d, 30, 70, 66, 90, (230, 215, 170)); ell(d, 26, 68, 34, 92, (210, 195, 150)); ell(d, 62, 68, 70, 92, (210, 195, 150))
        for k in range(3): line(d, [(36, 75 + k * 5), (60, 75 + k * 5)], (120, 90, 60), 0.6)
    elif n == "I_FOOD":
        ell(d, 26, 70, 70, 94, (190, 140, 70)); for_k = [line(d, [(34 + k * 9, 74), (40 + k * 9, 88)], (150, 100, 50), 1) for k in range(4)]
    elif n == "I_FLASK":
        ell(d, 34, 70, 62, 96, (170, 140, 60)); rect(d, 43, 58, 53, 72, (170, 140, 60))
    elif n == "I_WAND":
        line(d, [(30, 92), (66, 52)], (90, 60, 120), 3.5); ell(d, 62, 46, 72, 56, (255, 250, 160), False)
    elif n == "I_GOLD":
        for k in range(14):
            x = rng.uniform(28, 64); y = rng.uniform(78, 92)
            ell(d, x - 5, y - 3, x + 5, y + 3, (240, 200, 60))
    elif n == "I_DIGGER":
        line(d, [(32, 94), (58, 56)], (120, 80, 40), 3.5); d.arc(P(40, 44, 80, 70), 190, 350, fill=(160, 160, 170), width=4 * S)

def sprite_bytes(img):
    im = img.resize((96, 96), Image.LANCZOS)
    a = np.asarray(im).astype(np.float32)
    alpha = a[..., 3]
    rgb = a[..., :3]
    c = rgb565(np.clip(rgb, 0, 255).astype(np.uint16))
    c = np.where(c == 0xF81F, 0xF81E, c)
    c = np.where(alpha < 110, 0xF81F, c)
    return c.astype("<u2").tobytes(), im

# ---------------------------------------------------------------------------------------------------
def title_image():
    return gold_text(AUDIOWIDE, "MORIA", 760, 210, S=3)

def tomb_image():
    W, H = 440, 560
    im = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.rectangle((0, H - 60, W, H), fill=(40, 60, 30, 255))
    for k in range(200):
        x = rng.uniform(0, W); y = rng.uniform(H - 62, H)
        d.line((x, y, x + rng.uniform(-3, 3), y - rng.uniform(4, 12)), fill=(70, 110, 50, 255), width=2)
    stone = Image.new("L", (W, H), 0)
    sd = ImageDraw.Draw(stone)
    sd.rounded_rectangle((40, 20, W - 40, H - 40), radius=170, fill=255)
    sd.rectangle((40, 200, W - 40, H - 40), fill=255)
    n = np.asarray(Image.fromarray((rng.random((H // 8, W // 8)) * 255).astype(np.uint8)).resize((W, H), Image.BICUBIC), np.float32) / 255
    base = np.array([140, 140, 146])[None, None, :] * (0.8 + 0.3 * n[..., None])
    m = np.asarray(stone, np.float32) / 255
    edge = np.asarray(stone.filter(ImageFilter.GaussianBlur(10)), np.float32) / 255
    shade = 0.75 + 0.35 * np.clip(edge, 0, 1)
    rgb = base * shade[..., None]
    arr = np.asarray(im).astype(np.float32)
    arr[..., :3] = arr[..., :3] * (1 - m[..., None]) + rgb * m[..., None]
    arr[..., 3] = np.maximum(arr[..., 3], m * 255)
    return Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8), "RGBA")

# ---------------------------------------------------------------------------------------------------
def main():
    out_dir = os.path.join(ROOT, "docs", "assets")
    prev = os.path.join(ROOT, "build", "assets")
    os.makedirs(out_dir, exist_ok=True)
    os.makedirs(prev, exist_ok=True)
    entries = []
    tex = textures()
    sheet = Image.new("RGB", (T * 8, T * ((len(TX) + 7) // 8)))
    for i, n in enumerate(TX):
        a = np.clip(tileable(tex[n]) if n in ("TX_CEIL", "TX_GRASS", "TX_ROAD", "TX_MAGMA", "TX_QUARTZ", "TX_MAGMA_T", "TX_QUARTZ_T") else tex[n], 0, 255).astype(np.uint8)
        sheet.paste(Image.fromarray(a), ((i % 8) * T, (i // 8) * T))
        c = rgb565(a)                       # rows y, columns x
        entries.append((f"tex{i}", c.T.astype("<u2").tobytes()))      # stored column by column
    sheet.resize((sheet.width * 2, sheet.height * 2), Image.NEAREST).save(os.path.join(prev, "textures.png"))
    ssheet = Image.new("RGBA", (96 * 10, 96 * ((len(SPR) + 9) // 10)), (40, 44, 48, 255))
    for i, n in enumerate(SPR):
        img = make_sprite(n)
        b, small = sprite_bytes(img)
        ssheet.alpha_composite(small, ((i % 10) * 96, (i // 10) * 96))
        entries.append((f"spr{i}", b))
    ssheet.save(os.path.join(prev, "sprites.png"))
    entries.append(("font_title", font_blob(AUDIOWIDE, 30)))
    entries.append(("font_big", font_blob(AUDIOWIDE, 52)))
    t = title_image()
    t.save(os.path.join(prev, "title.png"))
    entries.append(("title", img_blob(t)))
    tb = tomb_image()
    tb.save(os.path.join(prev, "tomb.png"))
    entries.append(("tomb", img_blob(tb)))
    # write the pack
    hdr = b"MPAK" + struct.pack("<II", 1, len(entries)) + VERSION.encode().ljust(16, b"\0")
    index_size = len(entries) * 32
    off = len(hdr) + index_size
    index, blobs = b"", b""
    for name, data in entries:
        pad = (-off) % 4
        blobs += b"\0" * pad
        off += pad
        index += name.encode().ljust(24, b"\0") + struct.pack("<II", off, len(data))
        blobs += data
        off += len(data)
    pak = hdr + index + blobs
    with open(os.path.join(out_dir, "moria.pak"), "wb") as f:
        f.write(pak)
    with open(os.path.join(out_dir, "version.txt"), "w") as f:
        f.write(f"{VERSION}\n{len(pak)}\n{zlib.crc32(pak) & 0xffffffff:08x}\n")
    print(f"moria.pak {VERSION}: {len(entries)} entries, {len(pak)} bytes; {len(TX)} textures, {len(SPR)} sprites")

if __name__ == "__main__":
    main()
