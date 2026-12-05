"""bent_spec.py - QuadBank's BENT page: what goes on the blue board (drawn by tools/bent_board.py).

The board is the four-bank filter's heart: four LTC1060 dual switched-capacitor filters (U1-U4, one per bank, two filters
each: eight in all), the clock oscillator that drives all of them (U5 with its crystal), the envelope/LFO quad op-amp
(U6) and the TL072 that buffers everything off the +-15 V rails (U7). The bends act on all four banks at once:
  CLK SKEW  a trimpot in the shared clock oscillator    -> every bank's clock detuned from its cutoff: aliasing, whine
  TOUCH     two brass body contacts on the FREQ network -> the cutoffs wobble under a finger, 50 Hz hum gets in
  LOOP      an alligator lead from OUT back to IN       -> MS-20 style feedback through a saturator, in every bank
  CHAOS     a bodge wire between the ENV and LFO pins   -> the envelopes speed the LFOs, the LFOs retrigger the envs
  LEAK      a bleeder across the hold caps              -> the cutoffs droop while a note holds, snap back on a hit
  X-FM      wires crossed between each bank's filters   -> each filter's output sweeps its partner's cutoff
  RAIL      the op-amp supply: +-15 V / 9 V / starved   -> lower, lopsided clipping, drifting bias, sputter
  BEND      the toggle that switches all of it in (down = the stock unit)
Blue solder mask, the octopus (eight arms, eight filters) hidden in the copper, REV GC-7.
"""

import bent_board as bb

U = [(360, 300), (560, 300), (760, 300), (960, 300)]   # LTC1060 per bank
U5 = (170, 300)     # clock oscillator
Y1 = (170, 222)     # its crystal
U6 = (1134, 262)    # envelope / LFO quad op-amp
U7 = (1134, 345)    # TL072 on the rails
OUT = (1060, 356)   # the OUT pad the Loop lead bites on


def parts(d, lyr):
    _ = lyr
    for k, (x, y) in enumerate(U):
        bb.dip(d, x, y, 20, 150, 52, ["LTC1060", "BANK %d" % (k + 1)], print_size=13)
        bb.silk_text(d, (x - 74, y + 44), "U%d" % (k + 1), 13)
    # IN / OUT pads the Loop lead bites on
    bb.silk_text(d, (U[0][0] - 104, U[0][1] - 6), "IN", 14, anchor="mm")
    bb.solder_joint(d, U[0][0] - 104, U[0][1] + 14, 6)
    bb.silk_text(d, (OUT[0] - 30, OUT[1] + 2), "OUT", 14, anchor="mm")
    bb.solder_joint(d, OUT[0], OUT[1], 6)
    # the clock: oscillator, crystal, the SKEW trimpot
    bb.dip(d, U5[0], U5[1], 8, 64, 40, ["CLK", "OSC"], print_size=11)
    bb.silk_text(d, (U5[0] + 30, U5[1] + 40), "U5", 13)
    bb.crystal(d, Y1[0], Y1[1], "1.000")
    bb.silk_text(d, (Y1[0] + 34, Y1[1] - 22), "Y1", 13)
    bb.trimpot(d, 76, 256, 28, 30)
    bb.silk_text(d, (76, 282), "SKEW", 12, anchor="mm")
    # TOUCH: two body contacts on the FREQ network
    bb.body_contact(d, 430, 210)
    bb.body_contact(d, 490, 210)
    # envelope / LFO quad
    bb.dip(d, U6[0], U6[1], 14, 120, 40, ["TL074", "ENV/LFO"], print_size=12)
    bb.silk_text(d, (U6[0] - 78, U6[1] + 36), "U6", 13)
    # rails: TL072 + the two rail caps
    bb.dip(d, U7[0], U7[1], 8, 64, 38, ["TL072"], print_size=12)
    bb.silk_text(d, (U7[0] - 50, U7[1] + 30), "U7", 13)
    bb.electrolytic(d, 1206, 316, 12, "+15")
    bb.electrolytic(d, 1206, 378, 12, "-15")
    # LEAK: a hold cap and the bleeder soldered across it
    bb.film_box(d, 250, 420, 46, 20, "1u")
    bb.resistor(d, 222, 278, 448)
    bb.silk_text(d, (250, 396), "C7", 13, anchor="mm")
    # X-FM: the cross-over point
    bb.ceramic(d, 660, 398, 9, "10n")


def on_tape(d, lyr):
    _ = lyr


PRODUCT = "QuadBank"
TABS = ["QUAD", "BANK 1", "BANK 2", "BANK 3", "BANK 4", "BENT"]
ACTIVE = 5
DEMO = {"Clk Skew": (0.4, "27:1"), "Touch": (0.55, "55 %"), "Loop": (0.25, "25 %"), "Chaos": (0.35, "35 %"),
        "Leak": (0.0, "Off"), "X-FM": (0.6, "60 %"), "Rail": (0, ""), "Bend": (1, "")}

SPEC = dict(
    mask="blue",
    title="QUADBANK",
    rev="REV GC-7",
    mascot=("octopus", 24, 330, 0.62),
    seed=7,
    top=[
        dict(kind="knob", param="Clk Skew", name="Clk Skew", to=(76, 240), pad_dx=100),
        dict(kind="knob", param="Touch", name="Touch", to=(460, 228)),
        dict(kind="knob", param="Loop", name="Loop", to=(760, 268)),
        dict(kind="knob", param="Chaos", name="Chaos", to=(1134, 238)),
    ],
    bottom=[
        dict(kind="knob", param="Leak", name="Leak", to=(250, 460), pad_dx=227),
        dict(kind="knob", param="X-FM", name="X-FM", to=(660, 410), pad_dx=247),
        dict(kind="seg", param="Rail", name="Rail", options=["±15V", "9V", "Starve"]),
        dict(kind="toggle", param="Bend", name="BEND"),
    ],
    traces=[
        [(Y1[0], Y1[1] + 12), (Y1[0], 268)],                                    # Y1 -> U5
        [(U5[0] + 44, 292), (250, 292), (266, 276), (285, 276)],                 # clock -> U1
        [(U5[0] + 44, 308), (256, 308), (272, 324), (285, 324)],
        [(435, 286), (485, 286)], [(435, 314), (485, 314)],                       # U1 -> U2 -> U3 -> U4
        [(635, 286), (685, 286)], [(635, 314), (685, 314)],
        [(835, 286), (885, 286)], [(835, 314), (885, 314)],
        [(360, 274), (360, 246), (376, 230), (944, 230), (960, 246), (960, 274)],  # the clock bus over the four banks
        [(1035, 286), (1060, 286), (1076, 270), (1074, 262)],                   # U4 <-> ENV/LFO
        [(1035, 320), (1084, 320), (1094, 330), (1102, 330)],                 # U4 -> rails
        [(1166, 345), (1194, 345)],
    ],
    parts=parts,
    tape=[(770, 466, 220, 40, -2, 31)],
    on_tape=on_tape,
    wires=[
        ((86, 250), (120, 222), (140, 240), (U5[0] - 20, U5[1] - 20), (240, 200, 40)),    # SKEW trimpot -> clock
        ((430, 210), (410, 240), (380, 250), (360, 272), (236, 236, 236)),                  # finger -> bank 1 FREQ
        ((490, 210), (520, 236), (548, 250), (560, 272), (236, 236, 236)),                  # finger -> bank 2 FREQ
        ((600, 330), (650, 372), (700, 250), (740, 272), (60, 160, 236)),                   # X-FM across the banks
        ((600, 272), (650, 230), (700, 372), (740, 330), (80, 200, 90)),
        ((1104, 238), (1094, 196), (1184, 196), (1174, 238), (240, 200, 40)),              # CHAOS: ENV <-> LFO
    ],
    leads=[(OUT, (U[0][0] - 104, U[0][1] + 14), 90, 90, (220, 40, 40), 30)],
    glue=[(660, 300, 16, 12)],
    kapton=[(282, 430, 30, 13, 14, 21)],
    sticker=(1196, 160),
    notes=[
        (150, 160, "detune the clock", 19, -3),
        (520, 158, "touch me", 20, 3),
        (820, 186, "out -> in", 20, -2),
        (1010, 166, "chaos!", 21, 4),
        (300, 412, "leaky caps", 19, -4),
        (690, 416, "eight arms", 19, 3),
        (720, 452, "starve it", 20, -3),
        (1086, 456, "flip it", 20, -5),
    ],
    arrows=[],
    skulls=[(1238, 236, 10)],
    stars=[(44, 196), (1246, 300)],
    tag=(470, 430),
    legend=(846, 404),
)
