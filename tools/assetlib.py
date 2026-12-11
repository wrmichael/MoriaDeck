"""Shared helpers for MoriaDeck's asset tools: font blobs, RGB565 images, the gold lettering."""
import struct
import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageFilter

DEJAVU = "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"
DEJAVU_B = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"


def rgb565(a):
    a = np.asarray(a, np.uint16)
    return ((a[..., 0] >> 3) << 11) | ((a[..., 1] >> 2) << 5) | (a[..., 2] >> 3)


def font_blob(path, px):
    """FontHdr (height, ascent, 95 glyphs of {adv,w,h,ox,oy,pad3,off}) + 8-bit alpha bitmaps."""
    f = ImageFont.truetype(path, px)
    asc, desc = f.getmetrics()
    glyphs, data = [], bytearray()
    for c in range(32, 127):
        ch = chr(c)
        adv = int(round(f.getlength(ch)))
        x0, y0, x1, y1 = f.getbbox(ch, anchor="ls")
        w, h = max(0, x1 - x0), max(0, y1 - y0)
        if w and h:
            im = Image.new("L", (w, h), 0)
            ImageDraw.Draw(im).text((-x0, -y0), ch, font=f, fill=255, anchor="ls")
            bits = im.tobytes()
        else:
            bits = b""
        glyphs.append(struct.pack("<BBBbb3xI", adv, w, h, x0, -y0, len(data)))
        data += bits
    hdr = struct.pack("<BB2x", asc + desc, asc)
    return hdr + b"".join(glyphs) + bytes(data)


def img_blob(rgba):
    """ImgHdr (w,h) + RGB565 + alpha."""
    a = np.asarray(rgba.convert("RGBA"))
    h, w = a.shape[:2]
    return struct.pack("<HH", w, h) + rgb565(a[..., :3]).astype("<u2").tobytes() + a[..., 3].astype(np.uint8).tobytes()


def gold_text(font, text, W, H, S=3, bg_alpha=True):
    """RigDeck's polished gold lettering (logo/gold_logo.py), as RGBA: alpha follows the letters, rim and glow."""
    w, h = W * S, H * S
    size = int(h * 0.78)
    while True:
        f = ImageFont.truetype(font, size)
        bb = f.getbbox(text)
        if bb[2] - bb[0] <= w * 0.92 and bb[3] - bb[1] <= h * 0.80:
            break
        size -= 4
    m = Image.new("L", (w, h), 0)
    d = ImageDraw.Draw(m)
    x = (w - (bb[2] - bb[0])) // 2 - bb[0]
    y = (h - (bb[3] - bb[1])) // 2 - bb[1]
    d.text((x, y), text, font=f, fill=255)
    M = np.asarray(m, np.float32) / 255
    top, bot = y + bb[1], y + bb[3]
    hgt = np.asarray(m.filter(ImageFilter.GaussianBlur(S * 5)), np.float32) / 255
    gy, gx = np.gradient(hgt)
    L = np.array([-0.55, -0.75, 0.36]); L /= np.linalg.norm(L)
    nx, ny, nz = -gx * S * 22, -gy * S * 22, np.ones_like(gx)
    n = np.sqrt(nx * nx + ny * ny + nz * nz); nx /= n; ny /= n; nz /= n
    diff = np.clip(nx * L[0] + ny * L[1] + nz * L[2], 0, 1)
    Hh = np.array([L[0], L[1], L[2] + 1]); Hh /= np.linalg.norm(Hh)
    spec = np.clip(nx * Hh[0] + ny * Hh[1] + nz * Hh[2], 0, 1) ** 40
    t = np.clip((np.arange(h)[:, None] - top) / max(1, bot - top), 0, 1) * np.ones((1, w))
    stops = [(0.00, (255, 236, 160)), (0.18, (250, 210, 92)), (0.42, (184, 128, 26)), (0.50, (122, 82, 10)),
             (0.58, (196, 142, 34)), (0.78, (255, 214, 100)), (1.00, (150, 100, 18))]
    base = np.zeros(t.shape + (3,), np.float32)
    for (a, ca), (b, cb) in zip(stops, stops[1:]):
        k = ((t >= a) & (t <= b))[..., None]
        u = ((t - a) / (b - a))[..., None]
        base = np.where(k, np.array(ca) * (1 - u) + np.array(cb) * u, base)
    col = base * (0.55 + 0.65 * diff[..., None]) + spec[..., None] * np.array([255, 250, 225]) * 0.9
    rng = np.random.default_rng(7)
    noise = np.asarray(Image.fromarray((rng.random((h // S, w)) * 255).astype(np.uint8)).resize((w, h)).filter(ImageFilter.GaussianBlur(1)), np.float32) / 255
    col *= (0.96 + 0.08 * noise)[..., None]
    col = np.clip(col, 0, 255)
    k = S * 3 + 1 if (S * 3) % 2 == 0 else S * 3
    edge = np.asarray(m.filter(ImageFilter.MaxFilter(k)), np.float32) / 255
    sh = Image.fromarray((M * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(S * 6))
    sh = np.roll(np.roll(np.asarray(sh, np.float32) / 255, S * 6, 0), S * 5, 1)
    glow = np.clip(sh, 0, 1) * 0.8
    rim = np.clip(edge - M, 0, 1)
    rgb = col * M[..., None] + np.array([70, 48, 8]) * rim[..., None] * (1 - M[..., None]) + np.array([60, 40, 6]) * glow[..., None] * (1 - M[..., None])
    alpha = np.clip(np.maximum(M, np.maximum(rim, glow)), 0, 1)
    # colour is premultiplied above; undo it where alpha is partial
    out = np.where(alpha[..., None] > 0.004, rgb / np.maximum(alpha[..., None], 0.004), 0)
    rgba = np.dstack([np.clip(out, 0, 255), alpha * 255]).astype(np.uint8)
    return Image.fromarray(rgba, "RGBA").resize((W, H), Image.LANCZOS)
