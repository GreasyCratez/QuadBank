#!/usr/bin/env python3
"""sherman_panel.py - the GreasyCratez filterbank panel look, shared by DualBank 2 and QuadBank.

Keep this file IDENTICAL in both repos (DualBank 2's copy is the master), like tools/bent_board.py.

The look comes from photos of the hardware family these plugins are modelled on (desktop and rack filterbanks and the
four-bank modular): a light grey aluminium front panel with dark printed lettering, black knurled knobs (sky-blue caps on
the frequency knobs, spun-aluminium caps on the rotary selectors), small square black push keys with a red LED over
each, black 1/4" jacks, and either walnut-brown wooden end cheeks (QuadBank, the desktop case) or a 19" rack: black
rails with cage nuts and the panel's ears screwed to them (DualBank 2, the rack unit). Everything is drawn from code
(no photographs, no logos, no manufacturer marks).

How a plugin uses it (see its tools/make_skin.py):
    import sherman_panel as sp
    sp.setup(params_json, edge="rack" | "wood", brand="DUALBANK 2", tagline="DUAL FILTERBANK")
    pg = sp.Page("FILTERS", key="FILTERS")                 # tab name, function key it lives on (sub-tabs = same key)
    pg.row("FILTER 1", 0, [("Freq 1", "FREQ 1", "blue", "L"), ...])   # one Q-Link bank of four, left to right
    pg.keys("Hi EQ", x, y, ["BOOST", "FLAT", "CUT"], title="HI EQ")   # touch keys (still parameters), off the Q-Links
    sp.build([pg, ...], out_dir, program_qlinks=[...], preview_dir=..., product=...)

Rules it checks (it stops the build when one is broken): every Q-Link row is four controls in line, left to right; no
Q-Link frame cuts another control; no two touch areas overlap; everything is on the 1280 x 628 tab area.
"""
import json
import math
import os
import random
import re
import shutil

from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
FONT_SEMI = os.path.join(HERE, "fonts", "BarlowSemiCondensed-SemiBold.ttf")
FONT_MED = os.path.join(HERE, "fonts", "BarlowSemiCondensed-Medium.ttf")
FONT_LIVE = "Titillium Web"           # what the MPC draws value text in

W, HT, SS = 1280, 628, 4

# ---- palette (sampled from photos of the panels) ----------------------------------------------------------------
ALU_TOP, ALU_BOT = (214, 216, 217), (193, 195, 197)
INK = (34, 36, 40)                    # printed lettering and lines
INK_DIM = (96, 100, 106)
PLATE = (24, 25, 28)                  # black label plates
PLATE_TEXT = (236, 236, 232)
VALUE = (30, 32, 36)                  # live value text (drawn by the MPC)
CAP_BLUE = ((150, 208, 246), (58, 146, 214), (22, 82, 150))   # highlight, body, rim
# Knob inlay / cap colours. The first six are the hardware's own (its manual's colour key and photos of the panel:
# sky-blue cutoff caps and LFO lines, yellow ADSR, teal-green levels / VCA / FM, orange resonance, white balance, red
# correction). The rest are this plugin family's, for controls the hardware does not have.
INLAY = {
    "sky": (118, 192, 226), "yellow": (246, 198, 46), "teal": (34, 168, 146), "orange": (242, 96, 38),
    "white": (240, 238, 228), "red": (222, 34, 40),
    "magenta": (236, 62, 150),        # macros: one knob moves every bank
    "violet": (150, 104, 236),        # signal paths: patch jacks, routing, the feedback loop, the sidechain
    "cobalt": (64, 112, 238),         # time: speed scales, clock divide, gate, LFO sync and shape
    "lime": (152, 216, 60),           # the mixer: level, pan, width
    "gold": (224, 180, 70),           # factory trimmers (CALIB)
}
LED_ON, LED_OFF = (255, 52, 36), (92, 22, 20)
WOOD_BASE, WOOD_DARK, WOOD_LIGHT = (124, 66, 36), (82, 40, 20), (168, 98, 56)

# ---- geometry ------------------------------------------------------------------------------------------------------
ROWS = [80, 230, 380, 530]            # centre lines of the four Q-Link rows
XS = [338, 512, 686, 860]             # four knob columns
CW = 150                              # knob cell width (touch area); knobs are 174 px apart, so cells never touch
SIZES = {"L": 84, "M": 66, "S": 54}   # knob film strips
KEY_W, KEY_H = 56, 50                 # push key with its LED
BAY_X = 962                           # the switch bay starts here (right of the Q-Link rows)

_S = {}                               # setup state


def setup(params_json, edge, brand, tagline, maker="GreasyCratez", bipolar=(), styles=None):
    """styles: parameter name -> knob style ('stripe_<colour>', 'cap_<colour>', 'anod_<colour>', see INLAY). A bank
    prefix "B<n> " is ignored when looking a name up. Every knob must have one."""
    with open(params_json, encoding="utf-8") as f:
        params = json.load(f)["params"]
    _S.clear()
    _S.update(params=params, index={p["name"]: p["index"] for p in params}, edge=edge, brand=brand, tagline=tagline,
              maker=maker, panel=None, bipolar=set(bipolar), styles=dict(styles or {}))
    _S["x0"], _S["x1"] = (70, W - 70) if edge == "rack" else (50, W - 50)


def P(name):
    if name not in _S["index"]:
        raise SystemExit("sherman_panel: no parameter named %r in the plugin" % name)
    return _S["index"][name]


def H(name):
    return "Parameter %d" % P(name)


def param(name):
    return _S["params"][P(name)]


def x0():
    return _S["x0"]


def x1():
    return _S["x1"]


# ================================================================================================================
# small drawing helpers
# ================================================================================================================
_FONTS = {}


def font(path, px):
    key = (path, px)
    if key not in _FONTS:
        _FONTS[key] = ImageFont.truetype(path, px)
    return _FONTS[key]


def rgba(c, a=255):
    return tuple(c[:3]) + (a,)


def mix(a, b, t):
    return tuple(int(round(a[i] + (b[i] - a[i]) * t)) for i in range(3))


def layer():
    return Image.new("RGBA", (W, HT), (0, 0, 0, 0))


def text(im, xy, s, size=16, fill=INK, anchor="mm", semi=True, spacing=0.0):
    """Printed lettering, drawn at 2x and scaled down so it sits on the panel like ink."""
    f = font(FONT_SEMI if semi else FONT_MED, size * 2)
    lyr = Image.new("RGBA", (1, 1))
    if spacing:
        chars = list(s)
        widths = [f.getlength(c) for c in chars]
        tw = sum(widths) + spacing * 2 * (len(chars) - 1)
    else:
        tw = f.getlength(s)
    asc, desc = f.getmetrics()
    w2, h2 = int(tw) + 8, asc + desc + 8
    lyr = Image.new("RGBA", (w2, h2), (0, 0, 0, 0))
    d = ImageDraw.Draw(lyr)
    if spacing:
        x = 4
        for c, cw in zip(chars, widths):
            d.text((x, 4), c, font=f, fill=rgba(fill))
            x += cw + spacing * 2
    else:
        d.text((4, 4), s, font=f, fill=rgba(fill))
    lyr = lyr.resize((max(1, w2 // 2), max(1, h2 // 2)), Image.LANCZOS)
    w, h = lyr.size
    x, y = xy
    x -= {"l": 0, "m": w / 2.0, "r": w}[anchor[0]]
    y -= {"t": 0, "m": h / 2.0 + 1, "b": h}[anchor[1]]
    im.alpha_composite(lyr, (int(round(x)), int(round(y))))


def crate_mark(im, x, y, s, col, a=255):
    """Our mark's record crate, filled: two sleeves standing in a slatted crate with a hand hole. Top left at x, y; it
    is 32 x 30 units of s pixels. Drawn at 4 x into a mask and laid on im (RGB or RGBA) in col."""
    k = 4
    u = s * k
    w, h = int(32 * u) + k, int(30 * u) + k
    m = Image.new("L", (w, h), 0)
    md = ImageDraw.Draw(m)
    md.rectangle([6 * u, 0, 26 * u, 6 * u], fill=255)                                     # the sleeves
    md.rectangle([2 * u, 4 * u, 30 * u, 10 * u], fill=255)
    md.rectangle([0, 9 * u, 32 * u, 30 * u], fill=255)                                     # the crate
    for j in range(3):
        md.rectangle([3 * u, (13 + j * 6) * u, 29 * u, (14.5 + j * 6) * u], fill=0)         # slats
    md.rounded_rectangle([11 * u, 11 * u, 21 * u, 14 * u], radius=u, fill=0)              # hand hole
    m = m.resize((max(1, w // k), max(1, h // k)), Image.LANCZOS)
    m = m.point(lambda v: v * a // 255)
    pos = (int(round(x)), int(round(y)))
    if im.mode == "RGBA":
        lay = Image.new("RGBA", m.size, tuple(col[:3]) + (0,))
        lay.putalpha(m)
        im.alpha_composite(lay, pos)
    else:
        im.paste(tuple(col[:3]), pos + (pos[0] + m.width, pos[1] + m.height), m)


def soft_shadow(im, box, radius, blur, offset=(0, 3), alpha=90, ellipse=False):
    lyr = layer()
    d = ImageDraw.Draw(lyr)
    bx = [box[0] + offset[0], box[1] + offset[1], box[2] + offset[0], box[3] + offset[1]]
    if ellipse:
        d.ellipse(bx, fill=(0, 0, 0, alpha))
    else:
        d.rounded_rectangle(bx, radius=radius, fill=(0, 0, 0, alpha))
    im.alpha_composite(lyr.filter(ImageFilter.GaussianBlur(blur)))


def big(w, h):
    return Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))


def down(im, w, h):
    return im.resize((w, h), Image.LANCZOS)


# ================================================================================================================
# the panel: brushed aluminium, wood cheeks or rack rails
# ================================================================================================================
def _brushed(w, h, seed):
    random.seed(seed)
    base = Image.new("RGB", (1, h))
    for y in range(h):
        base.putpixel((0, y), mix(ALU_TOP, ALU_BOT, y / float(h - 1)))
    base = base.resize((w, h)).convert("RGBA")
    streak = Image.effect_noise((max(2, w // 24), h), 46).resize((w, h), Image.BICUBIC)   # long horizontal grain
    fine = Image.effect_noise((w, h), 22)
    grain = ImageChops.add(ImageChops.multiply(streak, Image.new("L", (w, h), 200)), fine, scale=1.6)
    # grain -> a light/dark modulation around mid grey
    hi = Image.new("RGBA", (w, h), (255, 255, 255, 0))
    lo = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    a_hi = grain.point(lambda v: max(0, min(255, int((v - 128) * 0.20))))
    a_lo = grain.point(lambda v: max(0, min(255, int((128 - v) * 0.20))))
    hi.putalpha(a_hi)
    lo.putalpha(a_lo)
    base = Image.alpha_composite(base, hi)
    base = Image.alpha_composite(base, lo)
    # a soft diagonal sheen, as on the photos
    sheen = Image.new("L", (w, h), 0)
    sd = ImageDraw.Draw(sheen)
    for i in range(60):
        t = i / 59.0
        sd.polygon([(int(w * (0.10 + 0.5 * t)), 0), (int(w * (0.18 + 0.5 * t)), 0),
                    (int(w * (0.02 + 0.5 * t)), h), (int(w * (-0.06 + 0.5 * t)), h)],
                   fill=int(14 * math.sin(math.pi * t)))
    sl = Image.new("RGBA", (w, h), (255, 255, 255, 0))
    sl.putalpha(sheen.filter(ImageFilter.GaussianBlur(40)))
    return Image.alpha_composite(base, sl)


def _wood_cheek(w, h, seed, mirror):
    """A wooden end cheek seen face-on: warm brown, long wavy grain, a rounded front edge."""
    random.seed(seed)
    im = Image.new("RGB", (w, h))
    px = im.load()
    waves = [(random.uniform(40, 90), random.uniform(0, 6.3), random.uniform(2.0, 5.0)) for _ in range(3)]
    knots = [(random.uniform(0, w), random.uniform(0, h), random.uniform(18, 40)) for _ in range(2)]
    for y in range(h):
        for x in range(w):
            xx = x + sum(a * math.sin(y / p + ph) for p, ph, a in waves)
            for kx, ky, kr in knots:
                dx, dy = x - kx, (y - ky) * 0.35
                dd = dx * dx + dy * dy
                if dd < kr * kr * 9:
                    xx += 14.0 * kr / (math.sqrt(dd) + kr) * (1 if dx >= 0 else -1)
            g = 0.5 + 0.5 * math.sin(xx * 0.95)                    # fine grain lines
            g2 = 0.5 + 0.5 * math.sin(xx * 0.23 + 1.3)             # broad bands
            t = 0.55 * g ** 3 + 0.45 * g2
            c = mix(WOOD_LIGHT, WOOD_DARK, t)
            px[x, y] = c
    im = im.convert("RGBA")
    # varnish: soft vertical highlight towards the rounded front edge, dark at the joint with the panel
    sh = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(sh)
    for x in range(w):
        t = x / float(w - 1)
        if mirror:
            t = 1.0 - t
        hl = math.exp(-((t - 0.32) / 0.16) ** 2) * 60
        dk = max(0.0, (t - 0.80) / 0.20) ** 1.5 * 150 + max(0.0, (0.10 - t) / 0.10) * 70
        if hl > dk:
            d.line([(x, 0), (x, h)], fill=(255, 236, 210, int(hl)))
        else:
            d.line([(x, 0), (x, h)], fill=(20, 8, 2, int(dk)))
    return Image.alpha_composite(im, sh)


def _screw(im, cx, cy, r=7, slot_angle=30):
    b = big(2 * r + 8, 2 * r + 8)
    d = ImageDraw.Draw(b)
    c = (r + 4) * SS
    rr = r * SS
    for i in range(20):
        t = i / 19.0
        q = rr * (1 - 0.5 * t)
        d.ellipse([c - q - rr * 0.15 * t, c - q - rr * 0.2 * t, c + q - rr * 0.15 * t, c + q - rr * 0.2 * t],
                  fill=rgba(mix((120, 122, 126), (236, 238, 240), t)))
    d.ellipse([c - rr, c - rr, c + rr, c + rr], outline=(70, 72, 76, 255), width=SS)
    for a in (slot_angle, slot_angle + 90):
        ang = math.radians(a)
        dx, dy = math.cos(ang) * rr * 0.62, math.sin(ang) * rr * 0.62
        d.line([(c - dx, c - dy), (c + dx, c + dy)], fill=(58, 60, 64, 255), width=int(1.8 * SS))
    soft_shadow(im, (cx - r, cy - r, cx + r, cy + r), r, 2, (1, 2), 110, ellipse=True)
    im.alpha_composite(down(b, 2 * r + 8, 2 * r + 8), (cx - r - 4, cy - r - 4))


def _rack(im, left):
    """19" rack: a black rail with square cage-nut holes, the panel's ear bolted over it with two screws."""
    xr0, xr1 = (0, 26) if left else (W - 26, W)
    d = ImageDraw.Draw(im)
    d.rectangle([xr0, 0, xr1, HT], fill=(22, 23, 26, 255))
    for x in range(xr0, xr1 + 1):
        t = (x - xr0) / 26.0
        if not left:
            t = 1 - t
        v = int(18 + 22 * math.exp(-((t - 0.35) / 0.2) ** 2))
        d.line([(x, 0), (x, HT)], fill=(v, v, v + 3, 255))
    for k in range(-1, 15):                                         # 1U = 3 holes; cage nuts in the holes
        y = 18 + k * 44
        for dy in (0, 15, 30):
            yy = y + dy
            hx = (xr0 + 7) if left else (xr1 - 19)
            d.rectangle([hx, yy - 5, hx + 11, yy + 5], fill=(6, 6, 8, 255))
            d.rectangle([hx + 1, yy - 4, hx + 10, yy - 3], fill=(44, 44, 48, 255))
    # the ear (the panel's own aluminium, folded at the edge of the front)
    ex0, ex1 = (14, 70) if left else (W - 70, W - 14)
    soft_shadow(im, (ex0, 6, ex1, HT - 6), 6, 5, (3 if left else -3, 3), 150)
    ear = _brushed(ex1 - ex0, HT - 12, 77 if left else 78)
    m = Image.new("L", ear.size, 0)
    ImageDraw.Draw(m).rounded_rectangle([0, 0, ear.width - 1, ear.height - 1], radius=6, fill=255)
    im.paste(ear, (ex0, 6), m)
    d = ImageDraw.Draw(im)
    d.rounded_rectangle([ex0, 6, ex1, HT - 6], radius=6, outline=(150, 152, 156, 255), width=1)
    fold = ex1 - 3 if left else ex0 + 3                              # the fold line between ear and front
    d.line([(fold, 8), (fold, HT - 8)], fill=(150, 152, 155, 255), width=1)
    d.line([(fold + (1 if left else -1), 8), (fold + (1 if left else -1), HT - 8)], fill=(236, 238, 240, 255), width=1)
    # oval slots with their screws and a pair of handles
    cx = (ex0 + ex1) // 2 - (2 if left else -2)
    for sy in (62, HT - 62):
        d.rounded_rectangle([cx - 14, sy - 8, cx + 14, sy + 8], radius=8, fill=(18, 18, 20, 255))
        _screw(im, cx - 3, sy, 8, 20 if left else 70)
        d = ImageDraw.Draw(im)
    hx0, hx1 = cx - 9, cx + 9
    for (ya, yb) in ((150, 250), (HT - 250, HT - 150)):              # rack handles: polished bar on two posts
        soft_shadow(im, (hx0 - 2, ya - 2, hx1 + 2, yb + 2), 9, 4, (2, 4), 160)
        hb = big(hx1 - hx0, yb - ya)
        hd = ImageDraw.Draw(hb)
        ww = (hx1 - hx0) * SS
        for i in range(ww):
            t = i / float(ww - 1)
            v = mix((70, 72, 78), (240, 242, 246), math.exp(-((t - 0.38) / 0.22) ** 2))
            hd.line([(i, 0), (i, (yb - ya) * SS)], fill=rgba(v))
        m2 = big(hx1 - hx0, yb - ya).split()[3]
        ImageDraw.Draw(m2).rounded_rectangle([0, 0, ww - 1, (yb - ya) * SS - 1], radius=9 * SS, fill=255)
        hb.putalpha(m2)
        im.alpha_composite(down(hb, hx1 - hx0, yb - ya), (hx0, ya))


def panel():
    """The empty panel of this plugin (cached): aluminium front, edges, panel screws."""
    if _S.get("panel") is not None:
        return _S["panel"].copy()
    im = Image.new("RGBA", (W, HT), (0, 0, 0, 255))
    front = _brushed(W, HT, 11)
    im.alpha_composite(front)
    if _S["edge"] == "wood":
        cw = 44
        for left in (True, False):
            ch = _wood_cheek(cw, HT, 5 if left else 9, not left)
            x = 0 if left else W - cw
            im.alpha_composite(ch, (x, 0))
            # shadow the cheek throws on the panel
            sl = layer()
            ImageDraw.Draw(sl).rectangle([cw, 0, cw + 10, HT] if left else [W - cw - 10, 0, W - cw, HT], fill=(0, 0, 0, 120))
            im.alpha_composite(sl.filter(ImageFilter.GaussianBlur(5)))
            im.alpha_composite(ch, (x, 0))
        for (sx, sy) in ((60, 16), (W - 60, 16), (60, HT - 16), (W - 60, HT - 16)):
            _screw(im, sx, sy, 6, 35)
    else:
        _rack(im, True)
        _rack(im, False)
    d = ImageDraw.Draw(im)                                          # the front's folded top and bottom edges
    xa, xb = (44, W - 44) if _S["edge"] == "wood" else (70, W - 70)
    d.line([(xa, 0), (xb, 0)], fill=(250, 251, 252, 255), width=1)
    d.line([(xa, 1), (xb, 1)], fill=(236, 238, 240, 255), width=1)
    d.line([(xa, HT - 2), (xb, HT - 2)], fill=(150, 152, 156, 255), width=1)
    d.line([(xa, HT - 1), (xb, HT - 1)], fill=(120, 122, 126, 255), width=1)
    _S["panel"] = im
    return im.copy()


# ================================================================================================================
# images: knobs, keys, jacks
# ================================================================================================================
def _style(style):
    """'stripe_<colour>', 'cap_<colour>' or 'anod_<colour>' -> (kind, rgb)."""
    kind, col = style.split("_", 1)
    if kind not in ("stripe", "cap", "anod") or col not in INLAY:
        raise SystemExit("sherman_panel: unknown knob style %r" % style)
    return kind, INLAY[col]


def knob_strip(size, style, frames=128):
    """The hardware's knob seen from above: a black tapered body (smooth, satin, lit from the top left) with
      stripe_<c>  a coloured line inlaid in a groove from the middle of the top, over the edge and down the side
      cap_<c>     a coloured cap filling the top (FREQ, HARMONICS on the hardware), white pointer line on it
      anod_<c>    an anodised, spun-metal cap in that colour (the plugin's own selectors), white pointer line
    The pointer turns over 300 degrees; only it is redrawn per frame."""
    kind, col = _style(style)
    S = size * SS
    c = S / 2.0
    R = S * 0.455                     # the base of the taper
    Rt = R * 0.76                     # the top face
    # ---- the still part, drawn per pixel ------------------------------------------------------------------------
    body = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    sh = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    ImageDraw.Draw(sh).ellipse([c - R + S * 0.025, c - R + S * 0.055, c + R + S * 0.025, c + R + S * 0.055], fill=(0, 0, 0, 165))
    body = Image.alpha_composite(body, sh.filter(ImageFilter.GaussianBlur(S * 0.03)))
    px = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    pp = px.load()
    lx, ly = -0.70710678, -0.70710678          # light from the top left
    rng = random.Random(size * 7 + len(style))
    rings = [rng.uniform(-1.0, 1.0) for _ in range(int(Rt) + 3)]
    dark = tuple(int(v * 0.42) for v in col)
    for yy in range(S):
        dy = yy + 0.5 - c
        for xx in range(S):
            dx = xx + 0.5 - c
            r = math.hypot(dx, dy)
            if r > R + 0.5:
                continue
            a = min(1.0, R + 0.5 - r)                           # anti-aliased outer edge
            if r > Rt:                                          # the tapered side
                u = (r - Rt) / (R - Rt)                         # 0 at the top edge, 1 at the base
                nx, ny = dx / max(r, 1e-6), dy / max(r, 1e-6)
                lam = max(0.0, nx * lx + ny * ly)
                v = 0.05 + 0.55 * lam ** 1.6 * (1.0 - 0.50 * u) + 0.05 * (1.0 - u)
                v *= 0.92 + 0.08 * (1.0 - u)
                colr = mix((8, 8, 10), (150, 152, 160), min(1.0, v))
                if u < 0.10:                                   # the rounded top edge catches the light
                    colr = mix(colr, (176, 178, 186), (1.0 - u / 0.10) * (0.02 + 0.70 * lam ** 1.5))
            else:                                               # the top face
                q = r / Rt
                hx, hy = dx / Rt + 0.34, dy / Rt + 0.40         # distance from the highlight
                hl = math.exp(-(hx * hx + hy * hy) / 0.16)
                rim = max(0.0, (q - 0.86) / 0.14)
                if kind == "stripe":
                    colr = mix((18, 18, 21), (66, 68, 74), 0.25 * (1.0 - q) + 0.75 * hl)
                    colr = mix(colr, (6, 6, 8), rim * 0.55)
                elif kind == "cap":
                    base = mix(dark, col, min(1.0, 0.55 + 0.45 * (1.0 - q) + 0.25 * (-dx - dy) / (2 * Rt)))
                    colr = mix(base, (250, 252, 255), 0.55 * hl)
                    colr = mix(colr, dark, rim * 0.65)
                else:                                           # anodised spun metal
                    th = math.atan2(dy, dx)
                    v = 0.62 + 0.30 * math.cos(2.0 * (th + math.radians(45))) + 0.06 * rings[int(r)] - 0.22 * q ** 4
                    base = mix(dark, col, max(0.0, min(1.0, v)))
                    colr = mix(base, (255, 255, 255), max(0.0, 0.35 * math.cos(2.0 * (th + math.radians(45))) - 0.05) * (1 - q))
                    colr = mix(colr, dark, rim * 0.5)
            pp[xx, yy] = (int(colr[0]), int(colr[1]), int(colr[2]), int(255 * a))
    body = Image.alpha_composite(body, px)
    d = ImageDraw.Draw(body)
    d.ellipse([c - Rt, c - Rt, c + Rt, c + Rt], outline=(0, 0, 0, 120), width=max(1, SS // 2))
    # ---- the pointer, per frame ---------------------------------------------------------------------------------
    strip = Image.new("RGBA", (size, size * frames), (0, 0, 0, 0))
    lit = mix(col, (255, 255, 255), 0.45)
    side = mix(col, (0, 0, 0), 0.28)
    for fi in range(frames):
        ang = math.radians(-90 - 150 + 300 * fi / (frames - 1.0))
        ca, sa = math.cos(ang), math.sin(ang)
        P = lambda k: (c + ca * k, c + sa * k)
        im = body.copy()
        lyr = Image.new("RGBA", (S, S), (0, 0, 0, 0))
        dd = ImageDraw.Draw(lyr)
        if kind == "stripe":
            w = max(int(S * 0.058), 2 * SS)
            dd.line([P(Rt * 0.10), P(R * 0.995)], fill=(0, 0, 0, 200), width=w + 2 * SS)           # the groove
            dd.line([P(Rt * 0.14), P(Rt)], fill=rgba(col), width=w)                                   # on the top
            dd.line([P(Rt), P(R * 0.985)], fill=rgba(side), width=w)                                  # down the side
            dd.line([P(Rt * 0.20), P(Rt * 0.96)], fill=rgba(lit, 150), width=max(SS, w // 3))         # gloss
        else:
            w = max(int(S * 0.045), 2 * SS)
            dd.line([P(Rt * 0.18), P(Rt * 0.93)], fill=(0, 0, 0, 110), width=w + 2 * SS)
            dd.line([P(Rt * 0.20), P(Rt * 0.92)], fill=(250, 250, 246, 255), width=w)
        im = Image.alpha_composite(im, lyr)
        strip.paste(down(im, size, size), (0, fi * size))
    return strip


def key_img(on, w=KEY_W, h=KEY_H):
    """A small square black push key with a red LED over it (lit when on)."""
    b = big(w, h)
    lx, ly, lr = w * SS / 2.0, 7 * SS, 4.6 * SS
    if on:
        gl = big(w, h)
        ImageDraw.Draw(gl).ellipse([lx - lr * 2.6, ly - lr * 2.6, lx + lr * 2.6, ly + lr * 2.6], fill=rgba(LED_ON, 120))
        b = Image.alpha_composite(b, gl.filter(ImageFilter.GaussianBlur(3 * SS)))
    d = ImageDraw.Draw(b)
    d.ellipse([lx - lr - SS, ly - lr - SS, lx + lr + SS, ly + lr + SS], fill=(40, 40, 44, 255))      # bezel
    d.ellipse([lx - lr, ly - lr, lx + lr, ly + lr], fill=rgba(LED_ON if on else LED_OFF))
    d.ellipse([lx - lr * 0.45, ly - lr * 0.6, lx + lr * 0.1, ly - lr * 0.1], fill=(255, 220, 210, 200) if on else (180, 120, 110, 110))
    kx0, ky0, kx1, ky1 = (w / 2.0 - 17) * SS, 17 * SS, (w / 2.0 + 17) * SS, 45 * SS
    off = SS if on else 0
    sh = big(w, h)
    ImageDraw.Draw(sh).rounded_rectangle([kx0 + SS, ky0 + 3 * SS, kx1 + SS, ky1 + 3 * SS - off], radius=4 * SS, fill=(0, 0, 0, 120 if on else 160))
    b = Image.alpha_composite(b, sh.filter(ImageFilter.GaussianBlur(2 * SS)))
    d = ImageDraw.Draw(b)
    d.rounded_rectangle([kx0 - SS, ky0 - SS, kx1 + SS, ky1 + SS], radius=5 * SS, fill=(70, 72, 78, 255))    # panel cut-out
    d.rounded_rectangle([kx0, ky0 + off, kx1, ky1], radius=4 * SS, fill=(14, 14, 16, 255))
    for i in range(14):                                                                                    # gloss on the key top
        t = i / 13.0
        ins = (3 + 6 * t) * SS
        d.rounded_rectangle([kx0 + ins, ky0 + off + ins * 0.8, kx1 - ins, ky1 - ins * 1.1], radius=3 * SS,
                            fill=rgba(mix((16, 16, 18), (60, 62, 68) if not on else (44, 46, 50), t ** 1.4)))
    return down(b, w, h)


def jack_img(r=15):
    """A black 1/4 inch jack socket: knurled nut, black ring, the hole."""
    s = 2 * r + 8
    b = big(s, s)
    c = s * SS / 2.0
    R = r * SS
    d = ImageDraw.Draw(b)
    d.ellipse([c - R, c - R, c + R, c + R], fill=(24, 24, 26, 255))
    for k in range(40):
        a = 2 * math.pi * k / 40
        lit = 0.5 + 0.5 * math.cos(a + math.radians(135))
        d.line([(c + math.cos(a) * R * 0.80, c + math.sin(a) * R * 0.80), (c + math.cos(a) * R * 0.98, c + math.sin(a) * R * 0.98)],
               fill=rgba(mix((30, 30, 34), (110, 112, 118), lit ** 2)), width=max(1, int(SS * 0.9)))
    for i in range(16):
        t = i / 15.0
        q = R * 0.72 * (1 - 0.25 * t)
        d.ellipse([c - q, c - q, c + q, c + q], fill=rgba(mix((20, 20, 22), (64, 66, 72), t)))
    q = R * 0.36
    d.ellipse([c - q, c - q, c + q, c + q], fill=(2, 2, 3, 255))
    d.ellipse([c - q, c - q, c + q, c + q], outline=(90, 92, 98, 255), width=max(1, SS // 2))
    return down(b, s, s)


# ================================================================================================================
# pages
# ================================================================================================================
class Page:
    def __init__(self, tab, key, brand=True, hlines=True):
        self.tab, self.key = tab, key
        self.hlines = hlines          # printed hairlines between the Q-Link rows
        self.assets = {}              # extra images this page's buttons use (name -> RGBA image)
        self.w = []                   # touch widgets
        self.decos = []               # callables im -> None, drawn in order on the background
        self.groups = []              # Q-Link rows: (name, [param names])
        self.brand = brand
        self.custom = None            # a page drawn elsewhere (BENT): dict(bg, defs, children, rects, qrows)

    # ---- knobs ---------------------------------------------------------------------------------------------------
    def knob(self, name, cx, cy, label, cap=None, size="M", scale=None, qlink=True):
        """A knob in the style setup(styles=...) gives its parameter; its printed scale follows the parameter: a
        selector collar for a choice, a centre-click ring for a bipolar knob, the numbered collar otherwise."""
        K = SIZES[size]
        style = knob_style(name)
        p = param(name)
        nch = len(p["choices"]) if p["kind"] == "choice" else 0
        if scale is None:
            scale = "sel" if nch else ("bip" if _bipolar(name) else "num")
        self.w.append(dict(kind="knob", param=name, cx=cx, cy=cy, K=K, cap=style, label=label, scale=scale, qlink=qlink))
        self.decos.append(lambda im, cx=cx, cy=cy, K=K, label=label, scale=scale, nch=nch:
                          _knob_print(im, cx, cy, K, label, scale, nch))

    def row(self, title, r, items, sub=None, xs=XS, cy=None):
        """One Q-Link bank: four knobs in line. items: (param, label, cap, size[, scale]). r = row 0..3. cap is only
        kept for reading: the knob's look comes from setup(styles=...)."""
        cy = ROWS[r] if cy is None else cy
        names = []
        for c, it in enumerate(items):
            name, label, cap, size = it[:4]
            self.knob(name, xs[c], cy, label, cap, size)
            names.append(name)
        self.groups.append((title, names))
        if title:
            self.decos.append(lambda im, t=title, s=sub, y=cy: _row_title(im, t, s, y))

    # ---- touch keys ----------------------------------------------------------------------------------------------
    def keys(self, name, x, y, labels=None, title=None, pitch=62):
        """Radio keys for a choice parameter (one per choice), a single toggle for a bool. Lettering under each key,
        the group's title over the row of LEDs."""
        p = param(name)
        n = len(p["choices"]) if p["kind"] == "choice" else 1
        if labels is None:
            labels = [c.upper() for c in p["choices"]] if n > 1 else [title or p["name"].upper()]
        if n == 1:
            self.w.append(dict(kind="key", param=name, x=x, y=y, idx=1, n=1))
        else:
            for k in range(n):
                self.w.append(dict(kind="key", param=name, x=x + k * pitch, y=y, idx=k, n=n))
        self.decos.append(lambda im: _keys_print(im, x, y, labels, title if n > 1 else None, pitch))

    def button(self, name, idx, n, x, y, on_img, off_img):
        """A touch button with its own pictures (on = this choice is selected), bound to a parameter. on_img / off_img are
        (file name, RGBA image) pairs; the pictures are saved with the skin."""
        self.assets[on_img[0]] = on_img[1]
        self.assets[off_img[0]] = off_img[1]
        w, h = on_img[1].size
        self.w.append(dict(kind="btn", param=name, x=x, y=y, w=w, h=h, idx=idx, n=n, on=on_img[0], off=off_img[0]))

    def deco(self, fn):
        self.decos.append(fn)


def knob_style(name):
    st = _S["styles"]
    key = name if name in st else re.sub(r"^B\d+ ", "", name)
    if key not in st:
        raise SystemExit("sherman_panel: no knob style for %r (add it to the plugin's STYLES)" % name)
    _style(st[key])
    return st[key]


def _bipolar(name):
    P(name)
    return name in _S["bipolar"]


def cell(wd):
    k = wd["kind"]
    if k == "knob":
        K = wd["K"]
        return wd["cx"] - CW // 2, wd["cy"] - K // 2 - 30, CW, K + 30 + 32
    if k == "btn":
        return wd["x"], wd["y"], wd["w"], wd["h"]
    return wd["x"], wd["y"], KEY_W, KEY_H


COLLAR = (58, 60, 65)                 # the dark printed collar round each knob


def _arc_pts(cx, cy, r, a0, a1, steps=60):
    """Points on an arc; angles in degrees, 0 = up, clockwise (the knob's own convention)."""
    return [(cx + r * math.sin(math.radians(a0 + (a1 - a0) * k / steps)),
             cy - r * math.cos(math.radians(a0 + (a1 - a0) * k / steps))) for k in range(steps + 1)]


def _knob_print(im, cx, cy, K, label, scale, n_choices=0):
    """What the hardware prints round a knob, and its name over it:
      num  a dark segmented collar with the numbers 0-10 in it (most knobs)
      sel  the same collar with a white dot at every position (rotary selectors)
      bip  a thin white ring in a dark band, a notch at the centre click, - and + at the ends (centre-click knobs)"""
    Rk = K * 0.455
    Ri, Ro = Rk + 3, Rk + (12 if K >= SIZES["M"] else 11)
    big_ = SS
    lyr = Image.new("RGBA", (int(2 * Ro + 8) * big_, int(2 * Ro + 8) * big_), (0, 0, 0, 0))
    o = (Ro + 4) * big_
    d = ImageDraw.Draw(lyr)
    rm, wd = (Ri + Ro) / 2.0 * big_, (Ro - Ri) * big_
    if scale in ("num", "sel"):
        d.line(_arc_pts(o, o, rm, -150, 150, 120), fill=rgba(COLLAR), width=int(wd), joint="curve")
        for a in (-150, 150):                                            # round ends
            x, y = _arc_pts(o, o, rm, a, a, 1)[0]
            d.ellipse([x - wd / 2, y - wd / 2, x + wd / 2, y + wd / 2], fill=rgba(COLLAR))
        if scale == "num":                                               # slits between the number cells
            for k in range(10):
                a = -150 + 30 * k + 15
                (x0_, y0_), (x1_, y1_) = _arc_pts(o, o, Ri * big_ - SS, a, a, 1)[0], _arc_pts(o, o, Ro * big_ + SS, a, a, 1)[0]
                d.line([(x0_, y0_), (x1_, y1_)], fill=rgba(ALU_TOP), width=max(1, int(0.9 * big_)))
        else:
            n = n_choices if 2 <= n_choices <= 12 else 11
            for k in range(n):
                a = -150 + 300.0 * k / (n - 1)
                x, y = _arc_pts(o, o, rm, a, a, 1)[0]
                rr = 1.5 * big_
                d.ellipse([x - rr, y - rr, x + rr, y + rr], fill=(236, 236, 230, 255))
    else:
        d.line(_arc_pts(o, o, rm, -150, 150, 120), fill=rgba(COLLAR), width=int(wd * 0.62), joint="curve")
        d.line(_arc_pts(o, o, rm, -150, 150, 120), fill=(240, 240, 234, 255), width=max(2, int(1.6 * big_)), joint="curve")
        x, y = _arc_pts(o, o, Ro * big_ + 1.5 * big_, 0, 0, 1)[0]                                     # centre click
        d.polygon([(x - 3.2 * big_, y - 3.0 * big_), (x + 3.2 * big_, y - 3.0 * big_), (x, y + 2.0 * big_)], fill=rgba(INK))
    sm = lyr.resize((lyr.width // big_, lyr.height // big_), Image.LANCZOS)
    im.alpha_composite(sm, (int(round(cx - Ro - 4)), int(round(cy - Ro - 4))))
    if scale == "num":
        fs = 9 if K >= SIZES["M"] else 8
        for k in range(11):
            x, y = _arc_pts(cx, cy, (Ri + Ro) / 2.0 + 0.3, -150 + 30 * k, 0, 1)[0]
            text(im, (x, y + 0.5), str(k), fs, (238, 238, 232), semi=True)
    elif scale == "bip":
        for sg, s in ((-1, "-"), (1, "+")):                              # beside the ring's ends, clear of the value
            text(im, (cx + sg * (0.5 * (Ri + Ro) / 2.0 + 0.5 * Ro + 4), cy + 0.866 * (Ri + Ro) / 2.0 - 4), s, 14, INK_DIM)
    text(im, (cx, cy - K // 2 - 21), label, 15, INK, spacing=0.6)


def _row_title(im, title, sub, cy):
    xa = x0() + 18
    plate(im, xa, cy - 30, 168, 30, title)
    if sub:
        for i, ln in enumerate(sub.split("|")):
            text(im, (xa + 2, cy + 14 + i * 17), ln, 13, INK_DIM, anchor="lm", semi=False)


def plate(im, x, y, w, h, s, size=17):
    """A black printed label plate with white lettering (the panels' section names)."""
    soft_shadow(im, (x, y, x + w, y + h), 4, 1.5, (0, 1), 60)
    d = ImageDraw.Draw(im)
    d.rounded_rectangle([x, y, x + w, y + h], radius=4, fill=rgba(PLATE))
    text(im, (x + 10, y + h / 2.0), s, size, PLATE_TEXT, anchor="lm", spacing=1.2)


def _keys_print(im, x, y, labels, title, pitch):
    for k, lb in enumerate(labels):
        text(im, (x + k * pitch + KEY_W / 2.0, y + KEY_H + 7), lb, 12, INK, spacing=0.4)
    if title:
        text(im, (x - 2, y - 9), title, 13, INK_DIM, anchor="lm", spacing=0.8)


def hairline(im, xa, xb, y):
    d = ImageDraw.Draw(im)
    d.line([(xa, y), (xb, y)], fill=rgba(INK, 140), width=1)
    d.line([(xa, y + 1), (xb, y + 1)], fill=(255, 255, 255, 120), width=1)


def numeral(im, cx, cy, n, r=34):
    """The circled bank number, as printed on the hardware."""
    lyr = layer()
    d = ImageDraw.Draw(lyr)
    d.ellipse([cx - r, cy - r, cx + r, cy + r], outline=rgba(INK), width=4)
    im.alpha_composite(lyr)
    text(im, (cx, cy + 1), str(n), int(r * 1.25), INK)


def brand(im, x, y, size=30, anchor="ra"):
    """Wordmark: the product name in wide printed capitals, the tag line, and our mark (crate and GREASYCRATEZ) under it."""
    s, tg = _S["brand"], _S["tagline"]
    tw = font(FONT_SEMI, size).getlength(s) + 2.2 * (len(s) - 1)
    gw = font(FONT_SEMI, 12).getlength(tg) + 1.6 * (len(tg) - 1)
    ww = max(tw, gw)
    xl = x - ww if anchor[0] == "r" else x
    text(im, (xl + ww - tw, y), s, size, INK, anchor="lt", spacing=2.2)
    text(im, (xl + ww - gw, y + size + 4), tg, 12, INK_DIM, anchor="lt", spacing=1.6)
    mk, ms, mtr, cs = _S["maker"].upper(), 13, 1.6, 0.5
    mw = font(FONT_SEMI, ms).getlength(mk) + mtr * (len(mk) - 1)
    my = y + size + 30
    text(im, (xl + ww + 4, my), mk, ms, INK, anchor="rm", spacing=mtr)        # +4: line the letters up with the tag line's
    crate_mark(im, xl + ww + 2 - mw - 9 - 32 * cs, my - 15 * cs - 1, cs, INK)


def jack(im, cx, cy, label=None, r=15):
    j = jack_img(r)
    soft_shadow(im, (cx - r, cy - r, cx + r, cy + r), r, 2, (1, 2), 90, ellipse=True)
    im.alpha_composite(j, (cx - j.width // 2, cy - j.height // 2))
    if label:
        text(im, (cx, cy + r + 10), label, 11, INK, spacing=0.4)


# ================================================================================================================
# layout checks
# ================================================================================================================
def check(pg):
    rects = []
    touch = pg.w
    for gname, names in pg.groups:
        cells = []
        for n in names:
            hit = [wd for wd in touch if wd["param"] == n and wd.get("qlink") and wd["kind"] == "knob"]
            assert len(hit) == 1, "%s: %s is not placed exactly once as a Q-Link control" % (pg.tab, n)
            cells.append(hit[0])
        assert len({c["cy"] for c in cells}) == 1, "%s: row %s is not in line" % (pg.tab, gname)
        xs = [c["cx"] for c in cells]
        assert xs == sorted(xs), "%s: row %s is out of order" % (pg.tab, gname)
        bs = [cell(c) for c in cells]
        xa, ya = min(b[0] for b in bs) - 4, min(b[1] for b in bs) - 2
        xb, yb = max(b[0] + b[2] for b in bs) + 4, max(b[1] + b[3] for b in bs) + 2
        rects.append((xa, ya, xb - xa, yb - ya))
        for wd in touch:
            if wd in cells:
                continue
            bx, by, bw, bh = cell(wd)
            assert bx >= xb or bx + bw <= xa or by >= yb or by + bh <= ya, \
                "%s: the %s frame cuts %s %s" % (pg.tab, gname, wd["kind"], wd["param"])
    for i, a in enumerate(touch):
        ax, ay, aw, ah = cell(a)
        assert ax >= 0 and ay >= 0 and ax + aw <= W and ay + ah <= HT, "%s: %s %s is off the page" % (pg.tab, a["kind"], a["param"])
        for b in touch[i + 1:]:
            bx, by, bw, bh = cell(b)
            assert ax >= bx + bw or bx >= ax + aw or ay >= by + bh or by >= ay + ah, \
                "%s: %s %s overlaps %s %s" % (pg.tab, a["kind"], a["param"], b["kind"], b["param"])
    return ["%d %d %d %d" % r for r in rects]


def background(pg):
    im = panel()
    if pg.hlines:                      # hairlines between the Q-Link rows that are on this page
        bottoms = []
        for _, names in pg.groups:
            cells = [cell(w) for w in pg.w if w["kind"] == "knob" and w["param"] in names]
            bottoms.append((min(c[1] for c in cells), max(c[1] + c[3] for c in cells)))
        bottoms.sort()
        for (a0, a1), (b0, b1) in zip(bottoms, bottoms[1:]):
            hairline(im, x0() + 14, BAY_X - 16, (a1 + b0) // 2)
    for fn in pg.decos:
        fn(im)
    return im


# ================================================================================================================
# TUI
# ================================================================================================================
def _gen():
    import gen_ui
    return gen_ui


def tlabel(kind, colour, height, just="horizontallyCentred verticallyCentred"):
    g = _gen()
    return g.Obj([("version", 1),
                  ("textStyle", g.obj(("version", 1),
                                      ("font", g.obj(("version", 1), ("name", FONT_LIVE), ("style", "SemiBold"), ("height", float(height)))),
                                      ("colour", colour), ("justification", just), ("case", "Original"))),
                  ("type", kind), ("handleName", "Data")])


def argb(c, a=255):
    return "%02x%02x%02x%02x" % (a, c[0], c[1], c[2])


def _cell_def(K, strip, qlink):
    g = _gen()
    w, h = CW, K + 62
    acts = []
    if qlink:
        acts.append(g.action("Mouse Down", "Q-Link", "Data", ""))
    acts += [g.action("Double Click", "Show Overlay", "Data", "knob overlay"),
             g.action("Enter Pressed", "Show Overlay", "Data", "knob overlay")]
    children = [
        g.entry("focus", "Focus", g.obj(("version", 1), ("backgroundColour", "10000000"), ("outlineColour", "aa2a6fb0"),
                                        ("backgroundInset", 2.0), ("outlineThickness", 1.5)),
                "0 0 %d %d" % (w, h), "No", "Show", "WhenFocussed"),
        g.entry("strip", "Knob", g.knob_filmstrip_data(strip, 128), "%d 30 %d %d" % ((w - K) // 2, K, K), "No", "Show", "Always"),
        g.entry("value", "Label", tlabel("Value", argb(VALUE), 17.0), "0 %d %d 24" % (30 + K + 7, w), "No", "Show", "Always"),
    ]
    return g.component_definition(acts, children, "00000000")


def build(pages, out_dir, program_qlinks, preview_dir=None, product="Plugin", bg_colour="ffc8cacc"):
    g = _gen()
    if os.path.isdir(out_dir):
        shutil.rmtree(out_dir)
    os.makedirs(out_dir)
    assets = {}

    def save(nm, im):
        assets[nm] = im
        im.save(os.path.join(out_dir, nm), optimize=True)

    strips_needed = sorted({(wd["K"], wd["cap"]) for pg in pages if not pg.custom for wd in pg.w if wd["kind"] == "knob"})
    for K, cap in strips_needed:
        save("knob_%s_%d.png" % (cap, K), knob_strip(K, cap))
    save("key_on.png", key_img(True))
    save("key_off.png", key_img(False))

    defs = []
    for K, cap in strips_needed:
        for q in (True, False):
            defs.append(g.obj(("key", "knob_%s_%d_%s" % (cap, K, "q" if q else "t")), ("value", _cell_def(K, "knob_%s_%d.png" % (cap, K), q))))
    defs.append(g.obj(("key", "knob overlay"), ("value", g.overlay_component("KnobOverlay", g.knob_overlay_data(False), "ff2a2c30"))))

    keys, tabs, qmaps, previews = [], [], [], []
    sub = {}
    for pg in pages:
        if pg.key not in keys:
            keys.append(pg.key)
            sub[pg.key] = 0
        fk = keys.index(pg.key)
        si = sub[pg.key]
        sub[pg.key] += 1
        bgname = "bg_%s.png" % pg.tab.lower().replace(" ", "_")
        if pg.custom:
            cu = pg.custom
            for k, v in cu["defs"].items():
                defs.append(g.obj(("key", k), ("value", v)))
            cu["bg"].save(os.path.join(out_dir, bgname), optimize=True)
            for nm, im in cu["assets"].items():
                save(nm, im)
            tabs.append(g.obj(("version", 1), ("tabName", pg.tab), ("fnKeyIndex", fk), ("fnKeySubIndex", si),
                              ("componentDefinition", g.component_definition([], cu["children"], "ff1a0606", bg_image=bgname)),
                              ("qlinkBoundsData", cu["rects"])))
            rows = cu["qrows"]
        else:
            for nm, im in pg.assets.items():
                if nm not in assets:
                    save(nm, im)
            rects = check(pg)
            bg = background(pg).convert("RGB")
            bg.save(os.path.join(out_dir, bgname), optimize=True)
            ch = []
            for i, wd in enumerate(pg.w):
                b = "%d %d %d %d" % cell(wd)
                remap = [("Data", H(wd["param"]))]
                nm = "%s %d" % (wd["param"], i)
                if wd["kind"] == "knob":
                    ch.append(g.entry(nm, "knob_%s_%d_%s" % (wd["cap"], wd["K"], "q" if wd["qlink"] else "t"),
                                      g.obj(("version", 1), ("handleName", "Data")), b, "Yes", "Hide", "Always", remap=remap))
                elif wd["kind"] == "btn":
                    ch.append(g.entry(nm, "Button", g.button_data(wd["on"], wd["off"], wd["idx"], wd["n"]), b,
                                      "No", "Hide", "Always", remap=remap))
                else:
                    ch.append(g.entry(nm, "Button", g.button_data("key_on.png", "key_off.png", wd["idx"], wd["n"]), b,
                                      "No", "Hide", "Always", remap=remap))
            tabs.append(g.obj(("version", 1), ("tabName", pg.tab), ("fnKeyIndex", fk), ("fnKeySubIndex", si),
                              ("componentDefinition", g.component_definition([], ch, bg_colour, bg_image=bgname)),
                              ("qlinkBoundsData", rects)))
            rows = [names for _, names in pg.groups]
            previews.append((pg, bg, rects))
        m = {}
        for r, names in enumerate(rows):
            for c, n in enumerate(names):
                m[13 + c - 4 * r] = P(n)
        qmaps.append(g.obj(("Tab", fk + 1), ("SubTab", si + 1), ("Bank Direction", "RowTopDown"),
                           ("Q-Links", g.Obj(("Q-Link %d" % q, m.get(q, -1)) for q in range(1, 17)))))
    reps = []
    for p in _S["params"]:
        if p["kind"] in ("choice", "bool") and p["choices"]:
            reps.append(g.obj(("key", "Parameter %d" % p["index"]), ("value", list(p["choices"]))))
    page = g.obj(("version", 1),
                 ("componentDefinitions", g.obj(("version", 2), ("importFiles", []), ("localComponentDefinitions", defs))),
                 ("replacementStrings", reps),
                 ("info", g.obj(("version", 1), ("type", "CompleteDescription"))),
                 ("tabs", tabs))
    with open(os.path.join(out_dir, "TUI.json"), "w", encoding="utf-8", newline="\n") as f:
        f.write(g.dump_json(g.obj(("pageData", page))) + "\n")
    prog = g.Obj(("Q-Link %d" % (i + 1), P(n)) for i, n in enumerate(program_qlinks))
    ql = g.obj(("version", 4), ("info", g.obj(("version", 1), ("type", "CompleteDescription"))),
               ("Screen Mode Q-Links", g.obj(("version", 4), ("map", qmaps))),
               ("Program Mode Q-Links", prog))
    with open(os.path.join(out_dir, "Q-Links.json"), "w", encoding="utf-8", newline="\n") as f:
        f.write(g.dump_json(ql) + "\n")

    if preview_dir:
        os.makedirs(preview_dir, exist_ok=True)
        for f in os.listdir(preview_dir):
            if f.startswith(product + " - "):
                os.remove(os.path.join(preview_dir, f))
        for pg, bg, rects in previews:
            render_preview(pg, bg, rects, assets).save(os.path.join(preview_dir, "%s - %s.png" % (product, pg.tab)))
    total = sum(os.path.getsize(os.path.join(out_dir, n)) for n in os.listdir(out_dir))
    print("sherman_panel: %d tabs on %d function keys (%s), %d files, %.0f KB" % (
        len(tabs), len(keys), ", ".join(keys), len(os.listdir(out_dir)), total / 1024.0))
    return keys


def render_preview(pg, bg, rects, assets, active_row=0):
    """What the MPC shows: knobs at their defaults, the default value text, lit keys, one Q-Link frame."""
    im = bg.convert("RGBA")
    d = ImageDraw.Draw(im)
    fv = font(FONT_MED, 19)
    for wd in pg.w:
        p = param(wd["param"])
        if wd["kind"] == "knob":
            K = wd["K"]
            st = assets["knob_%s_%d.png" % (wd["cap"], K)]
            v = p["default"]
            fi = int(round(v * 127))
            im.alpha_composite(st.crop((0, fi * K, K, (fi + 1) * K)), (wd["cx"] - K // 2, wd["cy"] - K // 2))
            d.text((wd["cx"], wd["cy"] + K // 2 + 19), p["display"], font=fv, fill=rgba(VALUE), anchor="mm")
        else:
            n = wd["n"]
            if n == 1:
                on = p["default"] >= 0.5
            else:
                on = int(round(p["default"] * (n - 1))) == wd["idx"]
            if wd["kind"] == "btn":
                im.alpha_composite(assets[wd["on"] if on else wd["off"]], (wd["x"], wd["y"]))
            else:
                im.alpha_composite(assets["key_on.png" if on else "key_off.png"], (wd["x"], wd["y"]))
    if rects:
        x, y, w, h = map(int, rects[min(active_row, len(rects) - 1)].split())
        ImageDraw.Draw(im).rounded_rectangle([x, y, x + w, y + h], radius=10, outline=(255, 150, 20, 255), width=3)
    return im.convert("RGB")
