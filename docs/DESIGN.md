# QuadBank: engineering notes

QuadBank is four DualBank 2 engines in the arrangement of a four-bank modular filterbank. This file gives the
hardware model, the signal flow, the parameters, the screen, the tests and the limits. DualBank 2's `docs/DESIGN.md`
describes the single bank (the LTC1060 model, the two engines, the ADSR, follower, AR and LFO). QuadBank uses that
bank without changes.

## 1. Sources

* Public descriptions of the four-bank unit (vintagesynth.com's entry, audiofanzine's product pages and user
  reviews) and photos of it and of the Filterbank 2 rack and compact units. They give: four Filterbanks in one box,
  eight filters, linkable up to 96 dB/oct; banks 3 and 4 with BRIGHT, LIMIT, SLOW (off = faster envelopes), TRIGGER
  (LFO restart), SAW LFO and +1 OCTAVE; an LFO out and an AM CV in per bank; walnut cheeks; about 95-100 made.
* No schematic or owner's manual of the four-bank unit was available. Everything inside a bank comes from the
  Filterbank 2 manual, through DualBank 2.
* The layout, the linking and the extras of each bank come from the descriptions. The connections between the banks
  (the routings, the reach of the patch bay, the macros) are a design for the MPC. They are not a claim about the
  hardware.

## 2. Hardware to plugin map

| Hardware | QuadBank |
|---|---|
| Four Filterbanks, eight filters | four `dualbank::Engine` instances, mono each, two filters each |
| Linking up to 96 dB/oct | Routing = Serial 1-4 (measured 92 dB/oct in the test, 25 dB/oct for one bank) |
| SLOW (banks 3/4) | SLOW per bank: off = ADSR and AR speed knobs at 39 (x0.2 times, five times faster) |
| +1 OCTAVE (banks 3/4) | +1 Oct per bank: one octave added to both cutoffs |
| SAW LFO, TRIGGER (LFO restart) | each bank's LFO Mode: Normal / Saw / AR Trig (already in DualBank) |
| BRIGHT, LIMIT | each bank's Hi EQ and Sense (already in DualBank) |
| LFO out, AM CV in per bank | the patch bay: every source (any bank's OUT, ADSR, LFO, or SC 1-4) on every jack (TRIG ADSR, TRIG AR, FM IN, AM IN) |
| Mixer, per-bank output | LEVEL and PAN per bank, WIDTH, BYP<>EFF, LIMITER, VOLUME |
| Walnut cheeks, grey front, black knobs with blue caps | the skin (section 5) |

## 3. Engine (src/quad_engine.h)

* Processing runs in chunks of at most 64 frames. Inputs are copied first, so in-place processing is safe.
* Each bank gets its own seed offset (`Engine::prepare(sr, seedOffset)`), so drift, hiss and the clock jitter of the
  four banks are independent, as four real boards would be.
* **Routing** decides each bank's input: L+R, L, R, or the previous bank's output. Which banks reach the mix, and the
  mix normalisation (parallel and cascade 0.5, stereo 2+2 and twin chain 0.7071, the serial modes 1), are set so a
  routing change keeps roughly the same level.
* **Off** banks: a wire in a chain, silent (and skipped) where the banks are mixed.
* **Pan**: equal-power, computed once per chunk and ramped linearly; WIDTH scales the pans.
* **Patch bay**: every bank's OUT, ADSR and LFO are written to double buffers (`out_`, `env_`, `lfo_`, [2][4][64]).
  A jack reads a bank before it from the current chunk and a bank after it (or itself) from the previous chunk,
  at most 64 samples (1.5 ms at 44.1 kHz) late. Jacks set to a bank's own ADSR or OUT use DualBank's internal routes
  where DualBank has them (own ADSR on FM / AM / AR trig, own output on FM).
* **Sidechain**: `src/scbus.h`, DualBank 2's bus. Readers do not consume, so DualBank 2 and QuadBank can both read the
  same SC 1-4 from one DualBank SC Send.
* **Macros**: SWEEP (all eight cutoffs, ±5 knob units), SPREAD (bank b moves by spread x 0.2 x (b - 1.5): 1 and 4
  furthest), RESONANCE and DRIVE (added to every bank's RESO 1/2 and INPUT); all clamped to the knobs' ranges.
* Each bank's own Volume / Mix / Effect / Channels / Limiter are forced (0 dB, 100 %, on, mono, off): the mixer
  after the banks owns those.
* **Output**: the mix, BYP<>EFF against the dry input, then `Engine::protect` as the limiter (or a ±4 clamp when off),
  then VOLUME.

## 4. Parameters

25 global (Volume first, as the host nudges parameter 0 on load), then 4 x 43 per bank (`q<b>_*`, named "B<b> ..."),
then the 8 BENT parameters (197-204), checked by a `static_assert`. 205 in all. The order is frozen once released.

Knob FX (MPC Sample): Sweep, Resonance, Byp<>Eff; Shift: Spread, Drive, Routing.

## 5. Screen and Q-Links

`tools/make_skin.py` writes `skins/` from `build/params.json`, using `tools/sherman_panel.py` (shared with DualBank 2)
for the panel, knobs, keys, layout checks, TUI.json and Q-Links.json, and `tools/bent_board.py` for the BENT board.

* 13 tabs on 6 function keys: QUAD + MASTER, BANK n + MOD n (x4), PATCH + BENT + CALIB.
* Every knob row is one Q-Link bank of up to four, RowTopDown; `sherman_panel.check` fails the build if a row is out
  of line, a control sits inside another row's Q-Link frame, or anything overlaps or leaves the 1280 x 628 tab.
* Switches are touch keys (radio keys for choices, toggles for bools) in the bay at the right, outside every Q-Link
  frame. Routing is six image keys, each a signal-flow diagram that lights up red when selected (`Page.button`).
* No menu overlays (blank on the device); every knob opens the knob overlay on a double tap.
* The look: light grey brushed aluminium between walnut cheeks; on QUAD the four banks are four modules with seams and
  screws; square black keys with red LEDs; black section plates with white lettering. Knobs (0.1.1): the Filterbank's
  smooth black tapered knobs with a coloured inlaid line (sky-blue caps on the cutoffs and HARMONICS) in dark numbered
  collars; hardware controls in the hardware's colours, QuadBank's own in its own (magenta macros, lime mixer, violet
  signal paths, cobalt time, gold trimmers; anodised caps on its own selectors). Map: `STYLES` in `tools/make_skin.py`. Drawn from code: no
  photographs, no manufacturer marks; the wordmark reads QUADBANK.
* The skin is about 10 MB (13 backgrounds of brushed metal); Grit's is 7.5 MB.

## 5b. BENT (REV GC-7)

Blue solder mask, the octopus (eight arms, eight filters), four LTC1060s on one clock bus. The bends are DualBank's,
applied to all four banks at once (each bank keeps its own random state, so Touch wobbles the eight cutoffs
independently). Bend down = bit-identical to stock (tested).

## 6. Validation (2026-12-05)

* `tests/quad_test.cpp`, 21 checks: one bank's slope 25.4 dB/oct and Serial 1-4 92.2 dB/oct; off banks as wires and
  silence; Stereo 2+2 separation (-135 dB); bend down bit-identical; every bend bounded; FM IN from LFO 2 (66 %
  modulation); TRIG AR from LFO 1 (94 dB gate depth); SC 1 gating; in-place equals out-of-place; odd chunk sizes;
  every routing bounded; a 30 s fuzz of random settings and patching; CPU (42x real time with the Hardware engine,
  48x Reference, on the test PC). Also clean under ASan/UBSan in WSL (`tools/check_linux.sh`).
* SDK validation: 0 errors, 0 warnings. host_sim: PASS, one WARN (-74 dBFS from silence: the modelled hiss and clock
  feedthrough of four banks; DualBank 2 shows -79 dBFS).
* On hardware: version 0.1.1 is tested on an MPC Key 61 with MPC OS 3.10.1.12 (`tested.json`). Not measured there:
  the CPU load, and the sidechain from DualBank SC Send.

## 7. Known differences and open questions

* The real unit's bank-to-bank wiring is unknown; the six routings are a superset chosen for the MPC.
* SLOW and +1 OCTAVE are on all four banks (the hardware has them on banks 3 and 4).
* The patch bay is wider than the hardware's (one LFO out and one AM in per bank).
* Later banks feeding earlier ones arrive one chunk late, so a feedback loop through the patch bay has a 1.5 ms delay
  the analog unit would not have.
