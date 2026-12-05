#!/usr/bin/env python3
"""QuadBank skin: the four-bank modular filter's front, drawn by tools/sherman_panel.py (shared with DualBank 2).

The look follows photos of the hardware: a light grey aluminium front between two walnut cheeks, the four filterbanks
as four modules side by side (seams and screws between them), black knurled knobs with sky-blue caps on the cutoffs
and spun-aluminium caps on the rotary selectors, square black push keys with a red LED for every switch, black printed
section plates and dark lettering. The ROUTING selector is a row of lit signal-flow diagrams.

Pages (function keys), every knob row = one Q-Link bank of four (RowTopDown); switches are touch keys in the bay at
the right, outside the Q-Link frames (they stay parameters, so they can be automated):
  F1 QUAD    : the four banks as columns: FREQ 1 | RESO 1 | L-B-H 1 | LEVEL;  ROUTING diagrams, BANK ON, +1 OCT, SLOW
     MASTER  : (F1 again) MACROS (Sweep, Spread, Resonance, Drive) | MIX (Routing, Width, Byp<>Eff, Volume) |
               CLOCK / LOOP (Clk Div, Gate, FB Tone, Noise);  keys Effect, Limiter, FB Path
  F2-F5 BANK n : FILTER 1 | FILTER 2 | INPUT (Input, Par<>Ser, Harmonics, FM) | OUTPUT (Level, Pan, AM, Feedback);
               keys On, +1 Oct, Hi EQ, Sense, Track, Transpose
     MOD n   : (same key) ADSR | ENV / AR (ADSR>F1, ADSR>F2, AR Attack, AR Release) | LFO | JACKS (this bank's patch);
               keys ADSR Mode, VCA, Clk Trig, Slow, Man Gate
  F6 PATCH   : the patch bay, one row per bank (TRIG ADSR, TRIG AR, FM IN, AM IN)
     BENT    : (F6 again) the circuit-bent board (tools/bent_board.py + tools/bent_spec.py)
     CALIB   : (F6 again) the factory trimmers

Usage (tools/build_all.py runs it after the native build):
  make_skin.py <build/params.json> <out skins dir> [--preview <dir>] [--marker-font sedgwick|<path>]
"""
import argparse
import os
import sys

from PIL import Image, ImageDraw, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(os.environ.get("MPC_SDK") or os.path.join(HERE, "..", "..", ".."), "tools"))
import sherman_panel as sp  # noqa: E402
import bent_board  # noqa: E402
import bent_spec   # noqa: E402

PRODUCT = "QuadBank"
BANKS = (1, 2, 3, 4)
BIPOLAR = (["Sweep", "Spread", "Resonance", "Drive"] +
           ["B%d %s" % (b, n) for b in BANKS for n in ("L-B-H 1", "L-B-H 2", "Corr 1", "Corr 2", "ADSR>F1", "ADSR>F2",
                                                       "LFO Depth", "Pan")])
BX = sp.BAY_X + 6          # first key column in the switch bay
SEAMS = [251, 425, 599, 773, 947]   # module seams on the QUAD page (between the bank columns)

# Every knob's look (sherman_panel.INLAY). The hardware's own controls carry its colours, from the Filterbank manual's
# colour key and photos of the panels: sky-blue caps on the cutoffs and HARMONICS, sky-blue lines on the LFO, yellow on
# the ADSR, teal-green on the levels, VCA and FM, orange on resonance and PAR <> SER, white on the balance knobs, red on
# the correction knobs. Controls of our own: magenta for the macros (one knob moves every bank), lime for the mixer
# (level, pan, width), violet for signal paths (routing, jacks, feedback loop), cobalt for time (clock divide, gate,
# LFO sync / shape), gold for the factory trimmers; anodised caps mark selectors of our own.
STYLES = {
    # the hardware's (per bank: the "B<n> " prefix is ignored)
    "Freq 1": "cap_sky", "Freq 2": "cap_sky", "Harmonics": "cap_sky",
    "Reso 1": "stripe_orange", "Reso 2": "stripe_orange", "Par<>Ser": "stripe_orange",
    "L-B-H 1": "stripe_white", "L-B-H 2": "stripe_white", "Byp<>Eff": "stripe_white",
    "Corr 1": "stripe_red", "Corr 2": "stripe_red",
    "Attack": "stripe_yellow", "Decay": "stripe_yellow", "Sustain": "stripe_yellow", "Release": "stripe_yellow",
    "ADSR>F1": "stripe_yellow", "ADSR>F2": "stripe_yellow",
    "Input": "stripe_teal", "Volume": "stripe_teal", "AR Attack": "stripe_teal", "AR Release": "stripe_teal",
    "AM": "stripe_teal", "FM": "stripe_teal",
    "LFO Speed": "stripe_sky", "LFO Depth": "stripe_sky",
    # ours
    "Sweep": "cap_magenta", "Spread": "stripe_magenta", "Resonance": "stripe_magenta", "Drive": "stripe_magenta",
    "Level": "stripe_lime", "Pan": "stripe_lime", "Width": "stripe_lime",
    "Routing": "anod_violet", "ADSR Trig": "anod_violet", "AR Trig": "anod_violet", "FM In": "anod_violet",
    "AM In": "anod_violet", "Feedback": "stripe_violet", "FB Tone": "stripe_violet", "Noise": "stripe_violet",
    "Gate": "stripe_cobalt", "Clk Div": "anod_cobalt", "LFO Sync": "anod_cobalt", "LFO Mode": "anod_cobalt",
    "Engine": "anod_gold", "Clk Ratio": "anod_gold", "Clk Feed": "stripe_gold", "Suppress": "stripe_gold",
    "Reso1 Max": "stripe_gold", "Reso2 Max": "stripe_gold", "Asymmetry": "stripe_gold", "Headroom": "stripe_gold",
    "Drift": "stripe_gold", "Hiss": "stripe_gold",
}


def B(b, n):
    return "B%d %s" % (b, n)


# ================================================================================================================
# printed bits
# ================================================================================================================
def disc(im, cx, cy, n, r=12):
    """A black printed disc with the bank number in it."""
    lyr = sp.layer()
    ImageDraw.Draw(lyr).ellipse([cx - r, cy - r, cx + r, cy + r], fill=sp.rgba(sp.PLATE))
    im.alpha_composite(lyr)
    sp.text(im, (cx, cy + 1), str(n), int(r * 1.3), sp.PLATE_TEXT)


def group_title(im, x, y, s):
    sp.text(im, (x - 2, y - 9), s, 13, sp.INK_DIM, anchor="lm", spacing=0.8)


def modules(im):
    """The four bank modules: grooves between them, two screws top and bottom on each."""
    lyr = sp.layer()
    d = ImageDraw.Draw(lyr)
    for x in SEAMS:
        d.line([(x - 1, 3), (x - 1, sp.HT - 3)], fill=(0, 0, 0, 70), width=2)
        d.line([(x + 1, 3), (x + 1, sp.HT - 3)], fill=(255, 255, 255, 150), width=1)
    im.alpha_composite(lyr.filter(ImageFilter.GaussianBlur(0.4)))
    for cx in sp.XS:
        for sx in (cx - 70, cx + 70):
            sp._screw(im, sx, 13, 6, 30 + sx % 50)
            sp._screw(im, sx, sp.HT - 13, 6, 70 + sx % 40)


def brand_at(y, size=24):
    return lambda im: sp.brand(im, sp.x1() - 14, y, size)


# ================================================================================================================
# ROUTING: lit signal-flow diagrams on black keys
# ================================================================================================================
RW, RH = 124, 50
ROUTE_NAMES = ["PARALLEL", "STEREO 2+2", "SERIAL 1-4", "SERIAL L/R", "TWIN CHAIN", "CASCADE"]


def _route_paths(mode):
    """Lines and boxes (centre x, centre y, bank) in the 124 x 50 key, for one routing."""
    L, R = [], []          # polylines, boxes
    if mode == 0:          # parallel: in fans to all four, all four sum
        ys = [10, 20, 30, 40]
        for k, y in enumerate(ys):
            L.append([(10, 25), (34, 25), (44, y), (54, y)])
            L.append([(70, y), (80, y), (90, 25), (114, 25)])
            R.append((62, y, k + 1))
    elif mode == 1:        # stereo 2+2: L -> 1, 2   R -> 3, 4
        for k, (yc, ys) in enumerate(((13, (8, 18)), (37, (32, 42)))):
            for j, y in enumerate(ys):
                L.append([(18, yc), (34, yc), (44, y), (54, y)])
                L.append([(70, y), (80, y), (90, yc), (114, yc)])
                R.append((62, y, 2 * k + j + 1))
    elif mode == 2:        # serial 1-4
        xs = [26, 50, 74, 98]
        L.append([(6, 25), (118, 25)])
        for k, x in enumerate(xs):
            R.append((x, 25, k + 1))
    elif mode == 3:        # serial L/R
        for k, y in enumerate((13, 37)):
            L.append([(18, y), (114, y)])
            R.append((48, y, 2 * k + 1))
            R.append((80, y, 2 * k + 2))
    elif mode == 4:        # twin chain: in splits, 1 > 2 and 3 > 4, merge
        for k, y in enumerate((13, 37)):
            L.append([(6, 25), (20, 25), (28, y), (100, y), (108, 25), (118, 25)])
            R.append((48, y, 2 * k + 1))
            R.append((76, y, 2 * k + 2))
    else:                  # cascade: 1 > 2 > 3 > 4, every stage tapped to the mix bus
        xs = [28, 52, 76, 100]
        L.append([(6, 15), (100, 15)])
        L.append([(28, 40), (100, 40), (110, 40), (118, 40)])
        for k, x in enumerate(xs):
            L.append([(x, 15), (x, 40)])
            R.append((x, 15, k + 1))
    return L, R, mode in (1, 3)


def route_img(mode, on):
    S = sp.SS
    w, h = RW, RH
    b = sp.big(w, h)
    sh = sp.big(w, h)
    ImageDraw.Draw(sh).rounded_rectangle([2 * S, 4 * S, (w - 2) * S, (h - 1) * S], radius=6 * S, fill=(0, 0, 0, 120 if on else 160))
    b = Image.alpha_composite(b, sh.filter(ImageFilter.GaussianBlur(2 * S)))
    d = ImageDraw.Draw(b)
    off = S if on else 0
    d.rounded_rectangle([1 * S, 1 * S, (w - 1) * S, (h - 3) * S], radius=6 * S, fill=(70, 72, 78, 255))          # cut-out
    d.rounded_rectangle([2 * S, 2 * S + off, (w - 2) * S, (h - 4) * S], radius=5 * S, fill=(14, 14, 16, 255))
    for i in range(10):                                                                                         # key gloss
        t = i / 9.0
        ins = (3 + 4 * t) * S
        d.rounded_rectangle([2 * S + ins, 2 * S + off + ins * 0.6, (w - 2) * S - ins, (h - 4) * S - ins], radius=4 * S,
                            fill=sp.rgba(sp.mix((16, 16, 18), (40, 42, 47) if not on else (30, 30, 34), t ** 1.5)))
    lines, boxes, lr = _route_paths(mode)
    ink = (255, 92, 60) if on else (176, 180, 188)
    oy = 0.5 + (1 if on else 0)

    def P(x, y):
        return (x * S, (y + oy) * S)
    art = sp.big(w, h)
    da = ImageDraw.Draw(art)
    for pl in lines:
        da.line([P(x, y) for x, y in pl], fill=sp.rgba(ink), width=int(1.6 * S), joint="curve")
    for x, y, n in boxes:
        da.rounded_rectangle([P(x - 8, y - 5.5), P(x + 8, y + 5.5)], radius=2 * S, fill=(14, 14, 16, 255), outline=sp.rgba(ink),
                             width=int(1.4 * S))
        da.text(P(x, y + 0.3), str(n), font=sp.font(sp.FONT_SEMI, 9 * S), fill=sp.rgba(ink), anchor="mm")
    if lr:
        for k, (y, s) in enumerate(((13, "L"), (37, "R"))):
            da.text(P(9, y + 0.3), s, font=sp.font(sp.FONT_SEMI, 9 * S), fill=sp.rgba(ink), anchor="mm")
    if on:
        glow = art.filter(ImageFilter.GaussianBlur(3 * S))
        b = Image.alpha_composite(b, glow)
        b = Image.alpha_composite(b, glow)
    b = Image.alpha_composite(b, art)
    return sp.down(b, w, h)


def routing_buttons(pg, x, y):
    """Six routing keys, two columns, the routing's name printed under each."""
    group_title_y = y
    for k in range(6):
        bx = x + (k % 2) * (RW + 8)
        by = y + (k // 2) * 72
        pg.button("Routing", k, 6, bx, by, ("route_%d_on.png" % k, route_img(k, True)), ("route_%d_off.png" % k, route_img(k, False)))
        pg.deco(lambda im, bx=bx, by=by, k=k: sp.text(im, (bx + RW / 2.0, by + RH + 7), ROUTE_NAMES[k], 12, sp.INK, spacing=0.4))
    pg.deco(lambda im: group_title(im, x, group_title_y, "ROUTING"))


def bank_keys(pg, param, x, y, title):
    """One toggle per bank, numbered, under one title."""
    for k, b in enumerate(BANKS):
        pg.keys(B(b, param), x + k * 62, y, [str(b)])
    pg.deco(lambda im: group_title(im, x, y, title))


# ================================================================================================================
# pages
# ================================================================================================================
def quad_page():
    pg = sp.Page("QUAD", "QUAD")
    pg.row("FREQUENCY", 0, [(B(b, "Freq 1"), "", "blue", "L") for b in BANKS], "FILTER 1 CUTOFF|BANKS 1 · 2 · 3 · 4")
    pg.row("RESONANCE", 1, [(B(b, "Reso 1"), "RESO", "black", "M", "num") for b in BANKS], "FILTER 1 Q")
    pg.row("L-B-H", 2, [(B(b, "L-B-H 1"), "L-B-H", "black", "M") for b in BANKS], "LP  ·  BP  ·  HP")
    pg.row("LEVEL", 3, [(B(b, "Level"), "LEVEL", "black", "M") for b in BANKS], "INTO THE MIX|OR THE NEXT BANK")
    pg.decos.insert(0, modules)
    for k, b in enumerate(BANKS):
        pg.deco(lambda im, cx=sp.XS[k], b=b: disc(im, cx, 17, b))
    routing_buttons(pg, BX, 30)
    bank_keys(pg, "On", BX, 274, "BANK ON")
    bank_keys(pg, "+1 Oct", BX, 360, "+1 OCTAVE")
    bank_keys(pg, "Slow", BX, 446, "SLOW")
    pg.deco(brand_at(534, 22))
    return pg


def master_page():
    pg = sp.Page("MASTER", "QUAD")
    pg.row("MACROS", 0, [("Sweep", "SWEEP", "blue", "L"), ("Spread", "SPREAD", "black", "M"),
                         ("Resonance", "RESONANCE", "black", "M"), ("Drive", "DRIVE", "black", "M")],
           "ALL EIGHT FILTERS|ADDED TO EVERY BANK")
    pg.row("MIX", 1, [("Routing", "ROUTING", "silver", "M"), ("Width", "WIDTH", "black", "M"),
                      ("Byp<>Eff", "BYP <> EFF", "black", "M"), ("Volume", "VOLUME", "black", "M")], "LINKING · STEREO|OUTPUT")
    pg.row("CLOCK / LOOP", 2, [("Clk Div", "CLOCK DIV", "silver", "M"), ("Gate", "GATE", "black", "M"),
                               ("FB Tone", "FB TONE", "black", "M", "num"), ("Noise", "NOISE", "black", "M", "num")],
           "TEMPO TRIGGERS|MAIN OUT > IN")
    pg.keys("Effect", BX, 16, ["EFFECT"])
    pg.keys("Limiter", BX + 62, 16, ["LIMIT"])
    pg.keys("FB Path", BX, 112, ["INPUT", "FM"], "FB PATH")

    def notes(im):
        y0 = sp.ROWS[3] - 58
        sp.plate(im, sp.x0() + 18, y0, 168, 30, "LINKING")
        lines = ["SWEEP moves all eight cutoffs together;  SPREAD fans the four banks apart (1 and 4 furthest).",
                 "RESONANCE and DRIVE add to every bank's own RESO and INPUT.  SERIAL 1-4 links all eight filters: 96 dB/oct.",
                 "CLOCK DIV and GATE time every bank's clock triggers (MOD pages, CLK TRIG) to the MPC's tempo."]
        for i, ln in enumerate(lines):
            sp.text(im, (sp.x0() + 20, y0 + 50 + i * 19), ln, 13, sp.INK_DIM, anchor="lm", semi=False)
    pg.deco(notes)
    pg.deco(brand_at(540, 26))
    return pg


def bank_page(b):
    pg = sp.Page("BANK %d" % b, "BANK %d" % b)
    pg.row("FILTER 1", 0, [(B(b, "Freq 1"), "FREQ 1", "blue", "L"), (B(b, "Reso 1"), "RESO 1", "black", "M"),
                           (B(b, "L-B-H 1"), "L-B-H 1", "black", "M"), (B(b, "Corr 1"), "CORR 1", "black", "M")],
           "LTC1060 · 12 dB|LP  BP  HP  NOTCH")
    pg.row("FILTER 2", 1, [(B(b, "Freq 2"), "FREQ 2", "blue", "L"), (B(b, "Reso 2"), "RESO 2", "black", "M"),
                           (B(b, "L-B-H 2"), "L-B-H 2", "black", "M"), (B(b, "Corr 2"), "CORR 2", "black", "M")],
           "MORE RESONANCE|HARMONICS SLAVE")
    pg.row("INPUT", 2, [(B(b, "Input"), "INPUT", "black", "M", "num"), (B(b, "Par<>Ser"), "PAR <> SER", "black", "M"),
                        (B(b, "Harmonics"), "HARMONICS", "silver", "M"), (B(b, "FM"), "FM", "black", "M", "num")],
           "DRIVE · ROUTING|FM = TRACK AMOUNT")
    pg.row("OUTPUT", 3, [(B(b, "Level"), "LEVEL", "black", "M"), (B(b, "Pan"), "PAN", "black", "M"),
                         (B(b, "AM"), "AM", "black", "M", "num"), (B(b, "Feedback"), "FEEDBACK", "black", "M", "num")],
           "VCA · AM · LOOP")
    pg.keys(B(b, "On"), BX, 16, ["ON"])
    pg.keys(B(b, "+1 Oct"), BX + 62, 16, ["+1 OCT"])
    rows = [("Hi EQ", ["BOOST", "FLAT", "CUT"], "HI EQ"), ("Sense", ["SENSI", "NORM", "LIMIT"], "SENSE"),
            ("Track", ["OFF", "TRACK", "LOW"], "TRACK"), ("Transpose", ["OFF", "+5TH", "+OCT"], "TRANSPOSE")]
    for i, (n, lb, t) in enumerate(rows):
        pg.keys(B(b, n), BX, 16 + 98 + i * 88, lb, t)
    pg.deco(lambda im: sp.numeral(im, sp.x1() - 52, 48, b, r=30))
    pg.deco(brand_at(536, 22))
    return pg


def mod_page(b):
    pg = sp.Page("MOD %d" % b, "BANK %d" % b)
    pg.row("ADSR", 0, [(B(b, "Attack"), "ATTACK", "black", "M", "num"), (B(b, "Decay"), "DECAY", "black", "M", "num"),
                       (B(b, "Sustain"), "SUSTAIN", "black", "M", "num"), (B(b, "Release"), "RELEASE", "black", "M", "num")],
           "TRANSITION LEVEL|FOLLOW: A · SENS · R")
    pg.row("ENV / AR", 1, [(B(b, "ADSR>F1"), "ADSR > F1", "black", "M"), (B(b, "ADSR>F2"), "ADSR > F2", "black", "M"),
                           (B(b, "AR Attack"), "AR ATTACK", "black", "M", "num"), (B(b, "AR Release"), "AR RELEASE", "black", "M", "num")],
           "DEPTH · POLARITY|VCA ENVELOPE")
    pg.row("LFO", 2, [(B(b, "LFO Speed"), "SPEED", "black", "M"), (B(b, "LFO Depth"), "DEPTH", "black", "M"),
                      (B(b, "LFO Sync"), "SYNC", "silver", "M"), (B(b, "LFO Mode"), "MODE", "silver", "M")],
           "LEFT: LFO · RIGHT: AUDIO|SAW · AR TRIGGER")
    pg.row("JACKS", 3, [(B(b, "ADSR Trig"), "TRIG ADSR", "silver", "M"), (B(b, "AR Trig"), "TRIG AR", "silver", "M"),
                        (B(b, "FM In"), "FM IN", "silver", "M"), (B(b, "AM In"), "AM IN", "silver", "M")],
           "THIS BANK'S PATCH|ANY BANK · SC 1-4")
    pg.keys(B(b, "ADSR Mode"), BX, 30, ["ADSR", "FOLLOW"], "ENVELOPE")
    pg.keys(B(b, "VCA"), BX, 122, ["OPEN", "AR GATE"], "VCA")
    pg.keys(B(b, "Clk Trig"), BX, 214, ["OFF", "ADSR", "AR", "BOTH"], "CLOCK TRIGGER", pitch=60)
    pg.keys(B(b, "Slow"), BX, 306, ["SLOW"])
    pg.keys(B(b, "Man Gate"), BX + 62, 306, ["GATE"])
    pg.deco(lambda im: group_title(im, BX, 306, "SPEED  ·  MANUAL"))
    pg.deco(lambda im: sp.numeral(im, sp.x1() - 52, 48, b, r=30))
    pg.deco(lambda im: [sp.text(im, (BX, 400 + i * 17), ln, 13, sp.INK_DIM, anchor="lm", semi=False) for i, ln in
                        enumerate(["SLOW off: envelopes and", "LFO run five times faster."])])
    pg.deco(brand_at(536, 22))
    return pg


def patch_page():
    pg = sp.Page("PATCH", "PATCH")
    for r, b in enumerate(BANKS):
        pg.row("BANK %d" % b, r, [(B(b, "ADSR Trig"), "TRIG ADSR", "silver", "M"), (B(b, "AR Trig"), "TRIG AR", "silver", "M"),
                                  (B(b, "FM In"), "FM IN", "silver", "M"), (B(b, "AM In"), "AM IN", "silver", "M")],
               "JACKS 1-4 · IN" if r == 0 else None)

    def bay(im):
        group_title(im, BX, 30, "SOURCES")
        lines = [("INPUT", "the audio in (AM: filter 2)"), ("SC 1-4", "DualBank SC Send"), ("OUT 1-4", "a bank's output"),
                 ("ADSR 1-4", "a bank's envelope"), ("LFO 1-4", "a bank's LFO")]
        for i, (a, t) in enumerate(lines):
            sp.text(im, (BX, 52 + i * 19), a, 13, sp.INK, anchor="lm")
            sp.text(im, (BX + 70, 52 + i * 19), t, 13, sp.INK_DIM, anchor="lm", semi=False)
        # the rear jack field: one column per bank
        y0 = 200
        for k, b in enumerate(BANKS):
            disc(im, BX + 78 + k * 46, y0, b, r=10)
        for j, lb in enumerate(["SC", "OUT", "ADSR", "LFO"]):
            y = y0 + 44 + j * 58
            sp.text(im, (BX, y), lb, 12, sp.INK, anchor="lm", spacing=0.6)
            for k in range(4):
                sp.jack(im, BX + 78 + k * 46, y, None, r=13)
        sp.text(im, (BX, y0 + 44 + 4 * 58 - 12), "Later banks arrive one", 12, sp.INK_DIM, anchor="lm", semi=False)
        sp.text(im, (BX, y0 + 44 + 4 * 58 + 5), "chunk (<= 1.5 ms) late.", 12, sp.INK_DIM, anchor="lm", semi=False)
        sp.brand(im, sp.x1() - 14, 540, 22)
    pg.deco(bay)
    return pg


def calib_page():
    pg = sp.Page("CALIB", "PATCH")
    pg.row("CLOCK", 0, [("Engine", "ENGINE", "silver", "M"), ("Clk Ratio", "CLK RATIO", "silver", "M"),
                        ("Clk Feed", "CLK FEED", "black", "S", "num"), ("Suppress", "SUPPRESS", "black", "S", "num")], "SWITCHED-CAP|CLOCK CHARACTER")
    pg.row("TRIM", 1, [("Reso1 Max", "RESO 1 MAX", "black", "S", "num"), ("Reso2 Max", "RESO 2 MAX", "black", "S", "num"),
                       ("Asymmetry", "ASYMMETRY", "black", "S", "num"), ("Headroom", "HEADROOM", "black", "S", "num")], "TRIMPOTS|Q · DRIVE · RAILS")
    pg.row("ANALOG", 2, [("Drift", "DRIFT", "black", "S", "num"), ("Hiss", "HISS", "black", "S", "num")], "DRIFT · NOISE FLOOR")

    def note(im):
        sp.plate(im, sp.x0() + 18, 498, 168, 30, "SERVICE")
        sp.text(im, (sp.x0() + 20, 548), "Factory trimmers, shared by all four banks: every curve the manual leaves open.",
                13, sp.INK_DIM, anchor="lm", semi=False)
        sp.text(im, (sp.x0() + 20, 566), "Hardware engine = sampled-data LTC1060 with clock tone;  Reference = clean, lighter on CPU.",
                13, sp.INK_DIM, anchor="lm", semi=False)
        sp.brand(im, sp.x1() - 14, 540, 26)
    pg.deco(note)
    return pg


def bent_page():
    pg = sp.Page("BENT", "PATCH", brand=False)
    rows = bent_board.qlink_rows(bent_spec.SPEC)
    for row in rows:
        for n in row:
            sp.P(n)
    bdefs, bchildren, brects = bent_board.tui_page(bent_spec.SPEC, sp.H)
    bg = bent_board.render_page(bent_spec.SPEC)
    assets = bent_board.make_assets(bent_spec.SPEC)
    pg.custom = dict(defs=bdefs, children=bchildren, rects=brects, bg=bg, assets=assets, qrows=rows)
    return pg


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("params")
    ap.add_argument("out")
    ap.add_argument("--preview")
    ap.add_argument("--marker-font", default="sedgwick")
    a = ap.parse_args()
    if a.marker_font != "sedgwick":
        bent_board.set_marker_font("slopdogz", a.marker_font)
    sp.setup(a.params, "wood", "QUADBANK", "QUAD MODULAR FILTERBANK", bipolar=BIPOLAR, styles=STYLES)
    pages = [quad_page(), master_page()]
    for b in BANKS:
        pages += [bank_page(b), mod_page(b)]
    pages += [patch_page(), bent_page(), calib_page()]
    sp.build(pages, a.out,
             [B(b, "Freq 1") for b in BANKS] + [B(b, "Reso 1") for b in BANKS] + [B(b, "Level") for b in BANKS] +
             ["Sweep", "Spread", "Resonance", "Drive"],
             a.preview, PRODUCT)
    if a.preview:
        bp = next(p for p in pages if p.custom)
        bent_board.page_with_widgets(bp.custom["bg"], bent_spec.SPEC, bp.custom["assets"], bent_spec.DEMO).convert("RGB").save(
            os.path.join(a.preview, "%s - BENT.png" % PRODUCT))


if __name__ == "__main__":
    main()
