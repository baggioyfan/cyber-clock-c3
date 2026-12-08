#!/usr/bin/env python3
"""Offline render of the clock face, using the exact geometry from face.cpp.

Purpose: check the layout before flashing. The firmware plots seven-segment
bars and circles on integer coordinates, so this mirrors it one-to-one and then
scales up with NEAREST, which is roughly what the 240px panel looks like.
"""
import sys
from PIL import Image, ImageDraw, ImageFont

W = 240

# --- constants mirrored from cfg.h / face.cpp ------------------------------
TIME_Y = 56
DIG_H, DIG_W, DIG_T, DIG_GAP = 64, 32, 7, 6
TX, PITCH = 34, DIG_W + DIG_GAP          # 34, 38
COLON_CX, D2 = 121, 138
COLON_R = 4
COLON_Y1 = TIME_Y + DIG_H * 3 // 10
COLON_Y2 = TIME_Y + DIG_H * 6 // 10
DATE_Y = 30
NET_DOT = (222, 30)
RULE_Y = 131
WX_Y, WX_ICON, WX_IX, TEMP_X = 141, 40, 68, 118
TEMP_H, TEMP_W, TEMP_T = 30, 18, 5
TINY_Y = 200

SEG = [0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F]

# split-flap plates (face.cpp)
CARD_W, CARD_H = DIG_W + DIG_GAP, DIG_H + 6   # 38, 70
CARD_T = TIME_Y - 3                       # 53
CARD_MID = TIME_Y + DIG_H // 2            # 88
HALF_P, HALF_D = CARD_H // 2, DIG_H // 2  # 35, 32

DAY = dict(num=(238, 233, 224), col=(150, 154, 162), date=(152, 158, 168),
           rule=(46, 50, 56), cloud=(176, 186, 196), clouddk=(126, 136, 148),
           temp=(236, 232, 222), tiny=(124, 130, 140), card=(30, 32, 38),
           link=(96, 196, 128), nolink=(112, 58, 62))


def scaled(c, gain):
    return tuple(min(255, int(v * gain)) for v in c)


def bar(d, x, y, w, h, r, c):
    if w <= 0 or h <= 0:
        return
    r = max(0.0, min(r, w / 2, h / 2))
    d.rounded_rectangle([x, y, x + w - 1, y + h - 1], radius=r, fill=c)


def digit(d, x, y, w, h, t, mask, c):
    r, half = t / 2, h / 2
    vlen = half - t / 2 + 1
    if mask & 0x01: bar(d, x + t / 2, y, w - t, t, r, c)
    if mask & 0x02: bar(d, x + w - t, y + t / 2, t, vlen, r, c)
    if mask & 0x04: bar(d, x + w - t, y + half - 1, t, vlen, r, c)
    if mask & 0x08: bar(d, x + t / 2, y + h - t, w - t, t, r, c)
    if mask & 0x10: bar(d, x, y + half - 1, t, vlen, r, c)
    if mask & 0x20: bar(d, x, y + t / 2, t, vlen, r, c)
    if mask & 0x40: bar(d, x + t / 2, y + half - t / 2, w - t, t, r, c)


def digit_half(d, x, mask, c, upper, ty, th):
    """One half of a glyph, squeezed towards the hinge - mirrors digitHalf()."""
    t = DIG_T
    r = t // 2
    vseg = HALF_D - t // 2
    s = th / HALF_D
    base = TIME_Y if upper else TIME_Y + HALF_D

    def Y(yy):
        return ty + int((yy - base) * s + (0.5 if (yy - base) * s >= 0 else -0.5))

    def H(hh):
        return max(1, int(hh * s + 0.5))

    if upper:
        if mask & 0x01: bar(d, x + r, Y(TIME_Y), DIG_W - t, H(t), r, c)
        if mask & 0x20: bar(d, x, Y(TIME_Y + r), t, H(vseg), r, c)
        if mask & 0x02: bar(d, x + DIG_W - t, Y(TIME_Y + r), t, H(vseg), r, c)
        if mask & 0x40: bar(d, x + r, Y(TIME_Y + vseg), DIG_W - t, H(r), r, c)
    else:
        if mask & 0x40: bar(d, x + r, Y(TIME_Y + HALF_D), DIG_W - t, H(t - r), r, c)
        if mask & 0x10: bar(d, x, Y(TIME_Y + HALF_D), t, H(vseg), r, c)
        if mask & 0x04: bar(d, x + DIG_W - t, Y(TIME_Y + HALF_D), t, H(vseg), r, c)
        if mask & 0x08: bar(d, x + r, Y(TIME_Y + DIG_H - t), DIG_W - t, H(t), r, c)


def dim(c, f):
    return tuple(int(v * f) for v in c)


def plate(d, x, mask, C):
    """No plate: the glyph sits straight on black, as on the panel."""
    cx = x - 2
    d.rectangle([cx, CARD_T, cx + CARD_W - 1, CARD_T + CARD_H - 1], fill=(0, 0, 0))
    digit(d, x, TIME_Y, DIG_W, DIG_H, DIG_T, mask, C["num"])


def flip_frame(d, x, old, new, p, C):
    """Mid-turn: the old top flap is falling, the new bottom has yet to unfold."""
    cx = x - 2
    d.rectangle([cx, CARD_T, cx + CARD_W - 1, CARD_T + CARD_H - 1], fill=(0, 0, 0))
    digit_half(d, x, new, C["num"], True, TIME_Y, HALF_D)
    digit_half(d, x, old, C["num"], False, CARD_MID, HALF_D)

    if p < 0.5:
        q = p * 2
        q = 1 - (1 - q) ** 2
        hc = int(HALF_P * (1 - q) + 0.5)
        if hc > 0:
            ty = CARD_MID - hc
            dh = int(hc * HALF_D / HALF_P + 0.5)
            d.rectangle([cx, ty, cx + CARD_W - 1, ty + hc - 1], fill=(0, 0, 0))
            digit_half(d, x, old, dim(C["num"], 1 - 0.45 * q), True, ty + (hc - dh), dh)
    else:
        q = ((p - 0.5) * 2) ** 2
        hd = int(HALF_P * q + 0.5)
        if hd > 0:
            dh = int(hd * HALF_D / HALF_P + 0.5)
            d.rectangle([cx, CARD_MID, cx + CARD_W - 1, CARD_MID + hd - 1], fill=(0, 0, 0))
            digit_half(d, x, new, dim(C["num"], 0.55 + 0.45 * q), False, CARD_MID, dh)

def cloud(d, cx, cy, c):
    d.ellipse([cx - 16, cy - 5, cx, cy + 11], fill=c)
    d.ellipse([cx - 8, cy - 11, cx + 12, cy + 9], fill=c)
    d.ellipse([cx + 5, cy - 2, cx + 17, cy + 10], fill=c)
    d.rectangle([cx - 16, cy + 3, cx + 11, cy + 10], fill=c)
    d.rounded_rectangle([cx - 16, cy + 7, cx + 12, cy + 11], radius=2, fill=c)


def temp_digits(d, v, x, y, c, black=(0, 0, 0)):
    px = x
    if v < 0:
        bar(d, px, y + TEMP_H / 2 - 2, 7, TEMP_T, 2, c)
        px += 10
        v = -v
    if v >= 10:
        digit(d, px, y, TEMP_W, TEMP_H, TEMP_T, SEG[v // 10], c)
        px += TEMP_W + TEMP_T
    digit(d, px, y, TEMP_W, TEMP_H, TEMP_T, SEG[v % 10], c)
    px += TEMP_W + 4
    d.ellipse([px, y, px + 8, y + 8], fill=c)
    d.ellipse([px + 2, y + 2, px + 6, y + 6], fill=black)


def font(sz):
    for p in ("/System/Library/Fonts/Supplemental/Arial.ttf",
              "/System/Library/Fonts/Helvetica.ttc",
              "/Library/Fonts/Arial.ttf"):
        try:
            return ImageFont.truetype(p, sz)
        except Exception:
            continue
    return ImageFont.load_default()


def render(hh=23, mm=21, t=19, tmax=22, tmin=14, gain=1.0, online=True,
           flip=None):
    img = Image.new("RGB", (W, W), (0, 0, 0))
    d = ImageDraw.Draw(img)
    C = {k: scaled(v, gain) for k, v in DAY.items()}

    d.text((120, DATE_Y), "MON  12-07", font=font(15), fill=C["date"], anchor="mm")
    d.ellipse([NET_DOT[0] - 3, NET_DOT[1] - 3, NET_DOT[0] + 3, NET_DOT[1] + 3],
              fill=C["link"] if online else C["nolink"])

    masks = [SEG[hh // 10], SEG[hh % 10], SEG[mm // 10], SEG[mm % 10]]
    xs = [TX, TX + PITCH, D2, D2 + PITCH]
    for i, (x, mk) in enumerate(zip(xs, masks)):
        # flip=(old_digit, new_digit, p) animates the last plate only
        if flip and i == 3:
            flip_frame(d, x, SEG[flip[0]], SEG[flip[1]], flip[2], C)
        else:
            plate(d, x, mk, C)
    for cy in (COLON_Y1, COLON_Y2):
        d.ellipse([COLON_CX - COLON_R, cy - COLON_R,
                   COLON_CX + COLON_R, cy + COLON_R], fill=C["col"])

    d.rectangle([60, RULE_Y, 179, RULE_Y], fill=C["rule"])

    cx, cy = WX_IX + WX_ICON // 2, WX_Y + WX_ICON // 2
    cloud(d, cx, cy, C["cloud"])
    temp_digits(d, t, TEMP_X, WX_Y + 6, C["temp"])

    d.text((120, TINY_Y), f"{tmax} / {tmin}", font=font(15), fill=C["tiny"], anchor="mm")
    return img


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else "docs/layout.png"
    S, gap = W * 2, 24
    panels = [
        ("day  23:21",              render(gain=1.0)),
        ("flip 23:20 > 21  p=0.15", render(mm=20, gain=1.0, flip=(0, 1, 0.15))),
        ("night (gain 0.55)",       render(gain=0.55)),
    ]
    sheet = Image.new("RGB", (S * len(panels) + gap * (len(panels) - 1), S + 40),
                      (12, 12, 14))
    dd = ImageDraw.Draw(sheet)
    for i, (label, img) in enumerate(panels):
        x0 = i * (S + gap)
        sheet.paste(img.resize((S, S), Image.NEAREST), (x0, 34))
        dd.text((x0 + S // 2, 12), label, font=font(12),
                fill=(120, 126, 136), anchor="mm")
        # the prism edge: 220px of the 240 are actually seen
        dd.rectangle([x0 + 20, 34 + 20, x0 + S - 20, 34 + S - 20],
                     outline=(58, 62, 68))
    sheet.save(out)
    print("wrote", out, sheet.size)


if __name__ == "__main__":
    main()
