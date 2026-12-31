# QuadBank

QuadBank is a four-bank resonant filterbank insert effect for standalone Akai MPCs. It is a Sherman-style four-bank
modular filterbank: eight LTC1060-style filters, two in each bank. Not affiliated with or endorsed by the makers of
the original hardware.

![QUAD page](docs/screenshots/quadbank.png)

* Six routings: Parallel, Stereo 2+2, Serial 1-4 (up to 96 dB/oct), Serial L/R, Twin Chain and Cascade.
* Each bank has drive, ADSR or envelope follower, AR VCA, LFO (up to audio rate), FM, AM and feedback.
* A patch bay connects the banks. Each jack can take the output, the ADSR or the LFO of any bank, or sidechain 1-4.
* Four macros: Sweep, Spread, Resonance and Drive.
* A BENT page with eight circuit bends. With Bend down, the output is the same as the stock sound.

Full manual: [docs/MANUAL.md](docs/MANUAL.md). Engineering notes: [docs/DESIGN.md](docs/DESIGN.md).

## Requirements

* MPC OS 3.10.1 or later.
* On the MPC, set **Preferences > Enhancements (Beta) > Enable Enhancements** and **External Plugin Support**.
  Then restart the MPC.

## Install

**With the OpenMPC Plugin Manager:** find QuadBank (id `quadbank`) in the
[OpenMPC catalog](https://open-mpc.github.io/), then install it with the Plugin Manager on the MPC.

**By hand:**

1. Download `QuadBank-<version>-mpc-sdk.zip` from the [Releases](../../releases) page.
2. Unzip it.
3. Copy the folder `GreasyCratez - VST - QuadBank` into the folder `VST2 Plugins` at the root of an MPC drive.
4. Restart the MPC.
5. Add QuadBank as an insert effect on a track.

One folder works on 32-bit and 64-bit MPCs. For the sidechain, also install DualBank SC Send (repo
[GreasyCratez/DualBank](https://github.com/GreasyCratez/DualBank)).

## MPC Sample (Knob FX)

QuadBank also runs on the MPC Sample as a Knob FX. You need firmware 1.4.0 or later. Set **MIDI Config > Dev
Enhancements (Beta) > Custom Plug-In Support**. Install QuadBank through the microSD card in SD Card Access mode.
The MPC Sample has no QuadBank screen. These six parameters are the full control set:

| Knob | Without Shift | With Shift |
|---|---|---|
| 1 | Sweep | Spread |
| 2 | Reso (Resonance) | Drive |
| 3 | Mix (Byp<>Eff) | Routing |

## Pages and Q-Links

Each row of four knobs is one Q-Link bank. The four Q-Links turn the row from left to right. Touch a knob to put its
row on the Q-Links. The Q-Link bank button steps through the rows from top to bottom. Switches are touch keys in the
bay at the right. They are not on the Q-Links, but the MPC can automate them. Double-tap a knob to open the large
editor.

**QUAD** (F1). Each column of the page is one bank. Keys: Routing (six diagrams), Bank On, +1 Octave, Slow for each
bank.

| Q-Link bank | Q-Link 1 | Q-Link 2 | Q-Link 3 | Q-Link 4 |
|---|---|---|---|---|
| Frequency | B1 Freq 1 | B2 Freq 1 | B3 Freq 1 | B4 Freq 1 |
| Resonance | B1 Reso 1 | B2 Reso 1 | B3 Reso 1 | B4 Reso 1 |
| L-B-H | B1 L-B-H 1 | B2 L-B-H 1 | B3 L-B-H 1 | B4 L-B-H 1 |
| Level | B1 Level | B2 Level | B3 Level | B4 Level |

**MASTER** (F1 again). Keys: Effect, Limiter, FB Path.

| Q-Link bank | Q-Link 1 | Q-Link 2 | Q-Link 3 | Q-Link 4 |
|---|---|---|---|---|
| Macros | Sweep | Spread | Resonance | Drive |
| Mix | Routing | Width | Byp<>Eff | Volume |
| Clock / Loop | Clk Div | Gate | FB Tone | Noise |

**BANK n** (F2 to F5, one key for each bank). Keys: On, +1 Oct, Hi EQ, Sense, Track, Transpose.

| Q-Link bank | Q-Link 1 | Q-Link 2 | Q-Link 3 | Q-Link 4 |
|---|---|---|---|---|
| Filter 1 | Freq 1 | Reso 1 | L-B-H 1 | Corr 1 |
| Filter 2 | Freq 2 | Reso 2 | L-B-H 2 | Corr 2 |
| Input | Input | Par<>Ser | Harmonics | FM |
| Output | Level | Pan | AM | Feedback |

**MOD n** (F2 to F5 again). Keys: ADSR Mode, VCA, Clock Trigger, Slow, Gate.

| Q-Link bank | Q-Link 1 | Q-Link 2 | Q-Link 3 | Q-Link 4 |
|---|---|---|---|---|
| ADSR | Attack | Decay | Sustain | Release |
| Env / AR | ADSR>F1 | ADSR>F2 | AR Attack | AR Release |
| LFO | LFO Speed | LFO Depth | LFO Sync | LFO Mode |
| Jacks | Trig ADSR | Trig AR | FM In | AM In |

**PATCH** (F6).

| Q-Link bank | Q-Link 1 | Q-Link 2 | Q-Link 3 | Q-Link 4 |
|---|---|---|---|---|
| Bank 1 | B1 Trig ADSR | B1 Trig AR | B1 FM In | B1 AM In |
| Bank 2 | B2 Trig ADSR | B2 Trig AR | B2 FM In | B2 AM In |
| Bank 3 | B3 Trig ADSR | B3 Trig AR | B3 FM In | B3 AM In |
| Bank 4 | B4 Trig ADSR | B4 Trig AR | B4 FM In | B4 AM In |

**BENT** (F6 again).

| Q-Link bank | Q-Link 1 | Q-Link 2 | Q-Link 3 | Q-Link 4 |
|---|---|---|---|---|
| Top row | Clk Skew | Touch | Loop | Chaos |
| Bottom row | Leak | X-FM | Rail | Bend |

**CALIB** (F6 again).

| Q-Link bank | Q-Link 1 | Q-Link 2 | Q-Link 3 | Q-Link 4 |
|---|---|---|---|---|
| Clock | Engine | Clk Ratio | Clk Feed | Suppress |
| Trim | Reso1 Max | Reso2 Max | Asymmetry | Headroom |
| Analog | Drift | Hiss | | |

**Program mode** (the MPC main screen): Q-Links 1-4 are Freq 1 of banks 1-4, 5-8 are Reso 1 of banks 1-4, 9-12 are
Level of banks 1-4, and 13-16 are Sweep, Spread, Resonance and Drive.

## Gallery

| | |
|---|---|
| ![MASTER](docs/skin-preview/QuadBank%20-%20MASTER.png) | ![BANK 1](docs/skin-preview/QuadBank%20-%20BANK%201.png) |
| ![MOD 1](docs/skin-preview/QuadBank%20-%20MOD%201.png) | ![PATCH](docs/skin-preview/QuadBank%20-%20PATCH.png) |
| ![BENT](docs/skin-preview/QuadBank%20-%20BENT.png) | ![CALIB](docs/skin-preview/QuadBank%20-%20CALIB.png) |

## Tested on

From [tested.json](tested.json):

| Version | Device | MPC OS | Date |
|---|---|---|---|
| 0.1.1 | MPC Key 61 | 3.10.1.12 | 2026-12-05 |
| 0.1.2 | MPC Key 61 | 3.10.1.12 | 2026-12-06 |


## Build from source

Clone the [Akai MPC Plugin SDK](https://github.com/inmusic-software/mpc-plugin-builder-sdk), then clone this repo
into its `plugins/QuadBank` folder. Run `python tools/build_all.py` (Python with Pillow).

## Contact

Found a bug? Open an issue here with the plugin version, your MPC model and MPC OS version.
Anything else: [support@greasy.wtf](mailto:support@greasy.wtf). New releases and announcements:
[Discord](https://greasy.wtf/discord). Made something with it? We love being tagged:
[X @GreasyCratez](https://x.com/GreasyCratez) · [Instagram @greasy.wtf](https://instagram.com/greasy.wtf),
or post it in #show-and-tell on [Discord](https://greasy.wtf/discord).
All GreasyCratez plugins: [greasy.wtf/cratez](https://greasy.wtf/cratez) and [mpcplug.com](https://mpcplug.com).
The plugins are free. [Leave a tip](https://ko-fi.com/greazy).

## Licence

MIT ([LICENSE](LICENSE)). All DSP is original and shared with DualBank 2 (same licence). The skin uses Barlow Semi
Condensed and Sedgwick Ave (SIL Open Font License, `tools/fonts/`). Built with the Akai MPC Plugin SDK.

## Changes

* **0.1.4** (2026-12-14): the Greasy.wtf mark replaces the old logo on the panel; refreshed screenshot. Sound and parameters unchanged.
* **0.1.3** (2026-12-12): picking a preset in the MPC's PRESET menu now moves the knobs on the screen to the preset's values. Before, the sound changed but the knobs kept showing the old settings. Sound and parameters unchanged.
* **0.1.2** (2026-12-06): Level-matched: switching it on no longer jumps in volume against the dry signal (Volume set in the loud programs).
* **0.1.1** First release. Knobs drawn in the shape and colours of the original hardware.
* **0.1.0** First build (not released).
