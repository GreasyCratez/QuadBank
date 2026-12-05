# QuadBank manual

QuadBank is a four-bank resonant filterbank insert effect for standalone Akai MPCs. It is a Sherman-style four-bank
modular filterbank. Not affiliated with or endorsed by the makers of the original hardware.

This manual is for version 0.1.1.

## 1. Overview

QuadBank has four banks. Each bank has two LTC1060-style 12 dB/oct filters. Each bank is a full filterbank with drive,
EQ, ADSR or envelope follower, AR VCA, LFO, FM, AM and feedback. The Routing control connects the four banks. A
mixer adds the bank outputs, then sets width, the dry/wet balance and the output level.

Signal flow:

1. The stereo input goes to the banks, as the Routing sets.
2. Each bank: Hi EQ, Input drive, filter 1 and filter 2 (parallel or serial), VCA, Level and Pan.
3. The mixer adds the bank outputs (or takes the output of the last bank in a chain).
4. Byp<>Eff mixes the dry input with the processed signal.
5. The limiter (or a hard clamp when the limiter is off), then Volume.

QuadBank is an effect. MPC instruments get no audio input. To use QuadBank as a sound source, load the program
**Self-Osc Bells** (see section 5).

## 2. Using the screen

* There are 13 pages on six function keys. Press a function key again to go to the next page on that key.
* Each row of four knobs is one Q-Link bank. The four Q-Links turn the row from left to right.
* Touch a knob to put its row on the Q-Links. The Q-Link bank button steps through the rows from top to bottom.
* Double-tap a knob to open the large knob editor.
* Switches are touch keys in the bay at the right. A lit LED shows the selected key. The keys are not on the
  Q-Links, but the MPC can automate them.

| Key | Pages |
|---|---|
| F1 | QUAD, MASTER |
| F2 | BANK 1, MOD 1 |
| F3 | BANK 2, MOD 2 |
| F4 | BANK 3, MOD 3 |
| F5 | BANK 4, MOD 4 |
| F6 | PATCH, BENT, CALIB |

Program mode (the MPC main screen): Q-Links 1-4 are Freq 1 of banks 1-4, Q-Links 5-8 are Reso 1 of banks 1-4,
Q-Links 9-12 are Level of banks 1-4, and Q-Links 13-16 are Sweep, Spread, Resonance and Drive.

## 3. Pages and controls

Knob values 0 to 10 are the printed scale of the panel. A "centre" knob has a click at 0 in a range of -5 to +5.

### 3.1 QUAD (F1)

The four banks side by side. Each column of the page is one bank. Each row (one Q-Link bank) is one control of
all four banks.

| Control | Range | Function |
|---|---|---|
| Freq 1 | 0.6 Hz to 19.7 kHz | Cutoff of filter 1 of the bank. |
| Reso 1 | 0 to 10 | Resonance of filter 1. High values self-oscillate. |
| L-B-H 1 | LP, BP, HP (centre) | Filter 1 response: lowpass, bandpass, highpass and the blends between. |
| Level | -inf to +6 dB | Bank output level. In a chain, the gain into the next bank. |
| Routing (keys) | 6 diagrams | Same as Routing on MASTER. |
| Bank On (keys) | Off, On | Off: in a chain the bank is a wire; in a mix the bank is silent and uses no CPU. |
| +1 Octave (keys) | Off, On | Adds one octave to both cutoffs of the bank. |
| Slow (keys) | Off, On | Off: the ADSR, AR and LFO of the bank run five times faster. |

### 3.2 MASTER (F1 again)

| Control | Range | Function |
|---|---|---|
| Sweep | -5 to +5 (centre) | Moves all eight cutoffs together, up to 7.5 octaves each way. |
| Spread | -5 to +5 (centre) | Moves the banks apart. Banks 1 and 4 move the most, in opposite directions. |
| Resonance | -5 to +5 (centre) | Adds to Reso 1 and Reso 2 of every bank. |
| Drive | -5 to +5 (centre) | Adds to Input of every bank. |
| Routing | 6 choices | Connects the banks (section 4). |
| Width | 0 to 200 % | Scales the pan of all banks. 0 % is mono, 100 % is as set, 200 % is wider. |
| Byp<>Eff | 0 to 100 % | Dry/wet balance. 0 % is the dry input. |
| Volume | -inf to +6 dB | Output level. |
| Clk Div | 1/1 to 1/16T | Note length of the tempo clock triggers. |
| Gate | 1 to 99 % | Length of each clock trigger, as a part of the note length. |
| FB Tone | 0 to 10 | Tone of the feedback path of every bank. |
| Noise | 0 to 10 | Noise into the input. Use it to start self-oscillation. |
| Effect (key) | Off, On | Off: the output is the dry input (bypass). |
| Limiter (key) | Off, On | Soft output limiter. Off: a hard clamp protects the output. |
| FB Path (keys) | Input, FM | Where the feedback of each bank goes: into the input or into the FM. |

### 3.3 BANK 1 to BANK 4 (F2 to F5)

All controls on these pages are for one bank. The numeral at the top right shows the bank.

| Control | Range | Function |
|---|---|---|
| Freq 1, Freq 2 | 0.6 Hz to 19.7 kHz | Cutoff of filter 1 and filter 2. |
| Reso 1, Reso 2 | 0 to 10 | Resonance. Filter 2 has more resonance at the same setting. |
| L-B-H 1, L-B-H 2 | LP, BP, HP (centre) | Filter response, lowpass to bandpass to highpass. |
| Corr 1, Corr 2 | -5 to +5 (centre) | Correction. Left subtracts the bandpass. Right subtracts the bandpass and adds lowpass and highpass. With BP, right gives a notch. |
| Input | -inf to +30 dB (0 dB at 5) | Drive into the filters. High values clip and reduce the resonance. |
| Par<>Ser | 0 to 10 | 0: the filters are in parallel. 10: filter 1 feeds filter 2 (24 dB/oct). |
| Harmonics | Free, 1, 1.5, 2 to 9, 16 | Not Free: Freq 2 follows Freq 1 divided by this number. |
| FM | 0 to 10 | FM amount on both filters. With Track on, the tracking amount (5 = exact pitch). |
| Level | -inf to +6 dB | Bank output level. |
| Pan | L100 to R100 | Bank position in the stereo mix. |
| AM | 0 to 10 | AM amount on the VCA. |
| Feedback | 0 to 10 | Bank output back into the bank (FB Path on MASTER). |
| On (key) | Off, On | Bank on or off. |
| +1 Oct (key) | Off, On | Adds one octave to both cutoffs. |
| Hi EQ (keys) | Boost, Flat, Cut | Boost: a high shelf before the drive. Cut: a lowpass after the drive. |
| Sense (keys) | Sensi, Norm, Limit | Sensi: triggers are twice as sensitive. Limit: a soft limiter after the drive gives room for self-oscillation. |
| Track (keys) | Off, Track, Low | Filter 2 follows the pitch of a mono input. Set FM above 0. Low: one octave below the pitch. |
| Transpose (keys) | Off, +5th, +Oct | Adds a fifth or an octave through the FM path. |

### 3.4 MOD 1 to MOD 4 (F2 to F5 again)

| Control | Range | Function |
|---|---|---|
| Attack | 0.5 ms to 40 s | ADSR attack. The attack always runs to the transition level. |
| Decay | 0.5 ms to 40 s | ADSR decay to the sustain level. Not used in Follow mode. |
| Sustain | 0 to 10 | ADSR sustain level. In Follow mode: the follower sensitivity. |
| Release | 0.5 ms to 40 s | ADSR release. |
| ADSR>F1, ADSR>F2 | -5 to +5 (centre) | ADSR depth and polarity on each cutoff. |
| AR Attack | 3 ms to 20 s | Attack of the AR envelope on the VCA. |
| AR Release | 3 ms to 20 s | Release of the AR envelope. |
| LFO Speed | 0.02 Hz to 2.5 kHz | Left of the centre: LFO range (to 20 Hz). Right of the centre: audio range. |
| LFO Depth | -5 to +5 (centre) | Right: both filters. Left: filter 1 moves in the opposite direction. |
| LFO Sync | Free, 4 Bar to 1/16T | Locks the LFO to the MPC tempo. |
| LFO Mode | Normal, Saw, AR Trig | Triangle, sawtooth, or a triangle that restarts on each AR trigger. |
| Trig ADSR, Trig AR, FM In, AM In | sources | The four jacks of this bank (same as PATCH). |
| ADSR Mode (keys) | ADSR, Follow | Follow: an envelope follower on the Trig ADSR source. |
| VCA (keys) | Open, AR Gate | AR Gate: the bank is silent until the AR is triggered. |
| Clock Trigger (keys) | Off, ADSR, AR, Both | Triggers the envelopes on the tempo clock (Clk Div and Gate on MASTER). |
| Slow (key) | Off, On | Off: envelopes and LFO run five times faster. |
| Gate (key) | Off, On | Manual gate: holds the ADSR and AR triggered. |

Times are for Slow on. With Slow off, all times are five times shorter.

### 3.5 PATCH (F6)

The patch bay. Each row (one Q-Link bank) is one bank. Each jack takes one source:

| Source | Signal |
|---|---|
| Input | The audio input of the bank (AM In: filter 2 of the bank) |
| SC 1 to SC 4 | Sidechain channels from DualBank SC Send on another track |
| Out 1 to Out 4 | The output of a bank |
| ADSR 1 to ADSR 4 | The ADSR of a bank |
| LFO 1 to LFO 4 | The LFO of a bank |

| Jack | Function |
|---|---|
| Trig ADSR | Starts the ADSR (and feeds the follower in Follow mode). |
| Trig AR | Starts the AR envelope on the VCA. |
| FM In | Modulates both cutoffs (amount: FM on the BANK page). |
| AM In | Modulates the VCA level (amount: AM on the BANK page). |

A source from the same bank or a later bank arrives up to 64 samples (1.5 ms at 44.1 kHz) late.

### 3.6 BENT (F6 again)

The circuit-bent board. The eight controls act on all four banks. With **Bend** down, QuadBank ignores every bend and
the output is the same as the stock sound, bit for bit. All bend knobs start at 0 (Off).

| Control | Range | Function |
|---|---|---|
| Clk Skew | Off, 100:1 to about 6:1 | Moves the LTC1060 clock away from the cutoff: aliasing, a stepped whine and clock feedthrough. The value is the clock ratio. |
| Touch | Off to 100 % | A finger on the cutoff network: each filter moves on its own, and 50 Hz hum gets in. |
| Loop | Off to 100 % | Output back to input through a saturator in each bank. Low values make the sound thicker; high values scream. The level stays bounded. |
| Chaos | Off to 100 % | The envelopes speed up the LFOs. The LFOs restart the envelopes and push the two filters of each bank apart. |
| Leak | Off to 100 % | The cutoffs fall while a sound holds, and come back on the next trigger. |
| X-FM | Off to 100 % | Audio-rate cross-FM between the two filters of each bank: growls and metallic sidebands. |
| Rail | 15V, 9V, Starve | Op-amp supply. 9V clips earlier. Starve adds one-sided clipping, a moving bias and dropouts. |
| Bend | Off, On | Up (On): the bends are active. Down (Off): the stock sound. |

### 3.7 CALIB (F6 again)

Factory trimmers. They set all four banks. The defaults are correct for normal use.

| Control | Range | Function |
|---|---|---|
| Engine | Reference, Hardware | Hardware: a sampled-data LTC1060 model with clock tone. Reference: a clean filter that uses less CPU. |
| Clk Ratio | 100:1, 50:1 | Ratio of the LTC1060 clock to the cutoff (Hardware engine). |
| Clk Feed | 0 to 10 | Level of the clock feedthrough tone. |
| Suppress | 0 to 10 | Strength of the clock suppression filter. |
| Reso1 Max, Reso2 Max | 0 to 10 | Maximum resonance of filter 1 and filter 2. |
| Asymmetry | 0 to 10 | Asymmetry of the drive stage. |
| Headroom | 0 to 10 | Level of the op-amp rails. |
| Drift | 0 to 10 | Slow random drift of the cutoffs. |
| Hiss | 0 to 10 | Level of the noise floor. |

## 4. Routing

| Routing | Signal path | Output |
|---|---|---|
| Parallel | L+R into all four banks | Mix of all four banks |
| Stereo 2+2 | L into banks 1 and 2, R into banks 3 and 4 | Mix of all four banks |
| Serial 1-4 | 1 > 2 > 3 > 4: all eight filters, up to 96 dB/oct | Bank 4 |
| Serial L/R | L: 1 > 2, R: 3 > 4 | Banks 2 and 4 |
| Twin Chain | L+R into 1 > 2 and into 3 > 4 | Mix of banks 2 and 4 |
| Cascade | 1 > 2 > 3 > 4 | Every stage goes into the mix |

In a chain, a bank that is off is a wire. In a mix, a bank that is off is silent.

## 5. Programs

| No. | Name | Description |
|---|---|---|
| 1 | Init 4-Band | Four 24 dB bands: LP, BP, BP, HP, panned from left to right. |
| 2 | Formant Choir | Four resonant bandpasses on vowel formants, with a slow Spread movement. |
| 3 | 96dB Wall | The four banks in series as one 96 dB/oct lowpass. Use Sweep. |
| 4 | Stereo Phaser | L and R through two notch banks each, with LFOs at different speeds. |
| 5 | Band Gate Groove | The AR of each bank opens on its own clock division: a four-band rhythmic gate. |
| 6 | Cross Patch Chaos | The FM of each bank comes from the next bank's output; the AM from another bank's LFO. |
| 7 | Twin Acid | Two 48 dB chains, one on each side, with envelopes at different speeds. |
| 8 | Cascade Shimmer | A cascade of rising highpass stages, every stage in the mix. |
| 9 | Kick Pump SC1 | Four bands pump with four release times from sidechain SC 1. |
| 10 | Self-Osc Bells | Four self-oscillating banks tuned to a chord, triggered by the tempo clock. |
| 11 | Bent: Octopus Ink | BENT program. |
| 12 | Bent: Eight-Arm Clock | BENT program. |
| 13 | Bent: Deep Sea Scream | BENT program. |
| 14 | Bent: Dying Battery | BENT program. |

## 6. Procedures

### 6.1 Use a sidechain

1. On the key track (for example a kick), insert **DualBank SC Send**.
2. Set **Channel** to SC 1.
3. If the key track must be silent, set **Thru** to Off.
4. On the QuadBank track, open **PATCH** (F6).
5. Set **Trig AR** of a bank to SC 1.
6. Set **VCA** of that bank to AR Gate (MOD page).

Or load the program **Kick Pump SC1**. DualBank 2 and QuadBank read the same SC 1 to SC 4, so one send can drive
both.

### 6.2 Make a 96 dB/oct sweep

1. Load the program **96dB Wall**.
2. Go to **MASTER** (press F1 twice).
3. Turn **Sweep** to move all eight cutoffs.

### 6.3 Play QuadBank as a sound source

1. Insert QuadBank on an audio track or a drum track.
2. Load the program **Self-Osc Bells**.
3. Start the MPC sequencer. The tempo clock triggers the banks.
4. To change the pitch, turn **Freq 1** of each bank (QUAD page).

### 6.4 Get a centred output

The Init program pans the bands from left (bank 1, low) to right (bank 4, high). Most material then has more level
on the left (about 4 dB on a centred piano).

1. Go to **MASTER**.
2. Set **Width** to 0 %.

### 6.5 Reduce the noise floor

1. Go to **CALIB** (press F6 three times).
2. Turn **Hiss** and **Clk Feed** down.
3. Or set **Engine** to Reference.

## 7. Limits and CPU

* **CPU:** on the test PC the DSP test runs four banks (Hardware engine, FM and patching) at about 42 times real time,
  and 48 times with the Reference engine. This is about 2.3 times the cost of DualBank 2. The CPU load on an MPC is
  not measured yet. On a 32-bit MPC, use QuadBank as a heavy insert. Switch off the banks that you do not use. Use
  the Reference engine if the MPC is too slow.
* **Noise:** with the Hardware engine and no input, the output is about -74 dBFS (modelled hiss and clock
  feedthrough of four banks).
* **Sidechain:** the sidechain arrives 1 to 2 audio blocks late (a few milliseconds).
* **Shared file:** QuadBank creates a small shared-memory file in `/dev/shm` (or `/tmp`) for the sidechain bus. If it
  cannot create the file, the sidechain inputs are silent.
* **Patch bay:** a source from the same bank or a later bank arrives one 64-sample chunk late.
* **Slow and +1 Oct:** these are on all four banks.
* **MIDI:** MPC effects get no MIDI. Use the tempo clock triggers or the sidechain to trigger the envelopes.
* **MPC Sample:** only Sweep, Resonance, Byp<>Eff, Spread, Drive and Routing are available (README).
