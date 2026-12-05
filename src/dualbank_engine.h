// DualBank 2 engine: a circuit-informed model of a dual LTC1060 filter/distortion processor in the style of the
// Filterbank 2. Header-only, no allocation, no locks, no I/O: everything is sized at compile time.
//
// Signal flow (one "bank" per audio channel; the modulators are shared by the banks):
//
//   in --> INPUT gain --> [HI BOOST shelf] --(+ noise, + feedback)--> asymmetric drive --> [HI CUT] --> [LIMIT] --> DC block = xd
//   xd --> FILTER 1 (LTC1060 section: LP/BP/HP -> L-B-H balance -> CORR) = y1 -----------------------> OUT 1
//   xd*(1-s) + y1*s --> FILTER 2 (same) = y2 ;  main = y2 + (1-s)*y1      (s = PAR<>SER, 0 = parallel)
//   main, OUT 1 --> VCA (AR envelope or open, + AM) --> volume --> BYP<>EFF balance --> output protection
//
// Frequency control, in octaves above kFloorHz (FREQ knob, ADSR, LFO, FM, tracking, trims and drift are summed as
// control voltages, then 2^x): HARMONICS "sync" makes filter 2 = filter 1 / n (a gear box); TRACK makes filter 2 follow
// the input pitch and filter 1 = filter 2 * n.
//
// Two backends:
//   Reference: a stable zero-delay SVF at the host rate, plus the analog drive/rail/noise models.
//   Hardware:  the LTC1060's switched-capacitor behaviour. Each section's integrators update on a clock of
//              ratio * f0 (100:1 or 50:1), with fixed capacitor-ratio coefficients g = tan(pi / ratio); between clock
//              edges the outputs hold. Below fclk = fs this is a real sampled-data filter (aliasing, clock images,
//              clock feedthrough "eee" tone), smoothed by tracking anti-alias/suppression lowpasses. At fclk >= fs it
//              becomes the continuous filter with the same coefficient, so the hand-over is seamless.
//
// BENT page (0.2.0): circuit bends (Clk Skew, Touch, Loop, Chaos, Leak, X-FM, Rail), all gated by Params::bend. While
// bend is false none of their code runs and the output is bit-identical to the stock engine (see Engine::bendControl).
//
// Source of the control behaviour: Sherman Filterbank 2 owner's ("Abuser's") manual, 2001. Everything the manual
// does not specify (exact curves, clock ratio, suppression network, rail levels) is a provisional model with a
// calibration control; see docs/DESIGN.md "Known differences".
#pragma once
#include "db_math.h"
#include <cstring>

namespace dualbank {

constexpr float kFloorHz = 0.6f;          // FREQ knob at 0. The manual: "can easily produce frequencies below 1 Hz"
constexpr float kFreqOctaves = 15.0f;     // 0.6 Hz .. 19.7 kHz over the knob (1.5 octaves per number)
constexpr int kMaxChunk = 64;             // the plugin feeds the engine in chunks of at most this many frames

// Harmonics rotary switch, from the manual's table: free, then freq2 = freq1 / n.
constexpr int kNumHarmonics = 12;
inline float harmonicDivisor(int idx)
{
    static const float t[kNumHarmonics] = { 0.0f, 1.0f, 1.5f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f, 8.0f, 9.0f, 16.0f };
    return t[idx < 0 ? 0 : (idx >= kNumHarmonics ? kNumHarmonics - 1 : idx)];
}

// Tempo divisions in quarter notes.
constexpr int kNumClockDivs = 9;      // clock trigger: 1/1 1/2 1/4 1/8 1/16 1/32 1/4T 1/8T 1/16T
inline double clockDivBeats(int i)
{
    static const double t[kNumClockDivs] = { 4.0, 2.0, 1.0, 0.5, 0.25, 0.125, 2.0 / 3.0, 1.0 / 3.0, 1.0 / 6.0 };
    return t[i < 0 ? 0 : (i >= kNumClockDivs ? kNumClockDivs - 1 : i)];
}
constexpr int kNumLfoSync = 11;       // Free, 4 Bar, 2 Bar, 1 Bar, 1/2, 1/4, 1/8, 1/16, 1/4T, 1/8T, 1/16T
inline double lfoSyncBeats(int i)
{
    static const double t[kNumLfoSync] = { 0.0, 16.0, 8.0, 4.0, 2.0, 1.0, 0.5, 0.25, 2.0 / 3.0, 1.0 / 3.0, 1.0 / 6.0 };
    return t[i < 0 ? 0 : (i >= kNumLfoSync ? kNumLfoSync - 1 : i)];
}

// ----- parameter values the engine reads (plain values, as on the panel) ---------------------------------------
struct Params
{
    // INPUT / OUTPUT
    float volumeDb = 0.0f;         // -60..+6 dB (main volume = VCA bias)
    float input = 5.0f;            // 0..10, 5 = unity (centre click), 10 = +30 dB
    int hiEq = 1;                  // 0 Hi Boost, 1 Flat, 2 Hi Cut
    int sense = 1;                 // 0 SensiTrig, 1 Normal, 2 Limit
    float mix = 100.0f;            // BYP<>EFF, % effect
    bool effect = true;            // effect on (footswitch)
    int channels = 1;              // 0 Mono, 1 Stereo, 2 Split (L = OUT 1 / filter 1, R = MAIN / filter 2)
    bool limiter = true;           // output protection soft limiter
    // FILTERS
    float freq[2] = { 6.0f, 5.0f };   // 0..10
    float reso[2] = { 3.0f, 3.0f };   // 0..10
    float lbh[2] = { -5.0f, -5.0f };  // -5 = LP, 0 = BP, +5 = HP
    float corr[2] = { 0.0f, 0.0f };   // -5 = -B, 0, +5 = -B+L+H
    // ROUTING / HARMONICS
    float parSer = 0.0f;           // 0 = parallel .. 10 = serial
    int harmonics = 0;             // 0 = free, 1.. = gear (see harmonicDivisor)
    int track = 0;                 // 0 off, 1 Track, 2 Track Low
    int transpose = 0;             // 0 off, 1 +Quint, 2 +Octave
    // ADSR
    float adsrA = 1.0f, adsrD = 3.0f, adsrS = 6.0f, adsrR = 3.0f;   // 0..10 (S = SENS in follower mode)
    int adsrMode = 0;              // 0 ADSR, 1 envelope follower
    float adsrDepth[2] = { 0.0f, 0.0f };   // -5..+5
    float adsrSpeed = 63.0f;       // 0..127 (the MIDI CC5/16/17 time scale; 63 = power-up default)
    // AR / VCA
    float arA = 0.0f, arR = 3.0f;  // 0..10
    float arSpeed = 63.0f;         // 0..127 (CC18/19)
    int vcaMode = 0;               // 0 Open, 1 AR gate (hardware behaviour)
    // LFO
    float lfoSpeed = 3.0f;         // 0..10, 5 = click between LFO and audio range
    float lfoDepth = 0.0f;         // -5..+5: right = both filters, left = filter 1 inverted
    int lfoMode = 0;               // 0 Normal (triangle), 1 Saw, 2 AR retrigger
    int lfoSync = 0;               // 0 free, else tempo (lfoSyncBeats)
    // MODULATION
    float fm = 0.0f, am = 0.0f;    // 0..10
    int fmIn = 0;                  // 0 Internal (input), 1..4 SC, 5 ADSR out, 6 Main out
    int amIn = 0;                  // 0 Internal (filter 2), 1..4 SC, 5 ADSR out
    int adsrTrigIn = 0;            // 0 Input, 1..4 SC
    int arTrigIn = 0;              // 0 Input, 1..4 SC, 5 ADSR out
    bool blockAdsr = false, blockAr = false;
    int clkTrig = 0;               // 0 off, 1 ADSR, 2 AR, 3 both
    int clkDiv = 4;                // see clockDivBeats
    float clkGate = 50.0f;         // % of the division
    bool manGate = false;          // held gate (both envelopes)
    // FEEDBACK / NOISE
    float feedback = 0.0f;         // 0..10
    int fbPath = 0;                // 0 main -> input, 1 main -> FM
    float fbTone = 5.0f;           // 0..10 (lowpass in the loop)
    float noise = 0.0f;            // 0..10 internal noise into the input stage
    // CALIBRATION
    int engine = 1;                // 0 Reference, 1 Hardware
    int clkRatio = 0;              // 0 = 100:1, 1 = 50:1
    float clkFeed = 3.0f;          // 0..10 clock feedthrough level
    float suppress = 4.0f;         // 0..10 clock suppression (tracking lowpass) amount
    float trim[2] = { 0.0f, 0.0f };     // cents
    float resoMax[2] = { 4.0f, 6.0f };  // 0..10: how far past self-oscillation RESO goes (filter 2 has more)
    float asym = 3.0f;             // 0..10 drive asymmetry
    float headroom = 5.0f;         // 0..10 op-amp rail level
    float drift = 2.0f;            // 0..10 slow cutoff wander
    float hiss = 2.0f;             // 0..10 analog noise floor
    // BENT page (0.2.0): circuit bends. While bend is false every one of them is ignored and the output is bit for bit
    // the stock engine's (tests/dsp_test.cpp proves it). All bend randomness comes from separate generators.
    float bClkSkew = 0.0f;         // 0..127 switched-cap clock detuned from the cutoff: lower clock ratio, uneven duty, more feedthrough
    float bTouch = 0.0f;           // 0..127 body contacts on the cutoff network: wobbling cutoff + 50 Hz hum
    float bLoop = 0.0f;            // 0..127 MS-20 style output -> input patch through a saturator
    float bChaos = 0.0f;           // 0..127 envelope and LFO cross-coupled (env speeds the LFO, LFO retriggers the env)
    float bLeak = 0.0f;            // 0..127 leaky caps: the cutoff droops while signal holds, snaps back on a hit
    float bXfm = 0.0f;             // 0..127 audio-rate cross-FM: each filter's output sweeps the other's cutoff
    int bRail = 0;                 // 0 15V (+-15 V, stock), 1 9V (lower rails), 2 Starve (lopsided, drifting bias, sputter)
    bool bend = false;             // the BEND toggle (false = stock)
};

struct TransportInfo
{
    bool playing = false;
    bool ppqValid = false;
    double ppq = 0.0;
    double bpm = 120.0;
};

// What the panel LEDs would show (read by the plugin for its display).
struct Status
{
    bool adsrTrig = false, arTrig = false;
    float adsrLevel = 0.0f, arLevel = 0.0f, lfo = 0.0f;
    bool trackLocked = false;
    float trackHz = 0.0f;
    float f1Hz = 0.0f, f2Hz = 0.0f;
};

// ----- mapping functions (also used by the plugin for value text) -----------------------------------------------
inline float freqKnobToHz(float k) { return kFloorHz * fastExp2(clampf(k, 0.0f, 10.0f) * (kFreqOctaves / 10.0f)); }
inline float inputKnobToGain(float k)
{
    k = clampf(k, 0.0f, 10.0f);
    if (k >= 5.0f) return std::pow(10.0f, (k - 5.0f) * 6.0f / 20.0f);   // +6 dB per number above the click
    const float x = k / 5.0f;
    return x * x;
}
// Envelope stage times at the power-up MIDI speed (63). Attack reaches 40 s at 10 (manual figure 22).
inline float adsrTimeSec(float k) { k = clampf(k, 0.0f, 10.0f) / 10.0f; return 0.0005f + 40.0f * std::pow(k, 2.5f); }
inline float arTimeSec(float k) { k = clampf(k, 0.0f, 10.0f) / 10.0f; return 0.003f + 20.0f * std::pow(k, 2.5f); }
// MIDI time-control scale (CC5/16/17/18/19): 0 = "speeded up" (zero time), 63 = x1, 127 = about x60 (manual fig. 27).
inline float speedMul(float cc)
{
    cc = clampf(cc, 0.0f, 127.0f);
    const float a = 8.16f;
    return (std::exp(a * cc / 127.0f) - 1.0f) / (std::exp(a * 63.0f / 127.0f) - 1.0f);
}
inline float lfoKnobToHz(float k)
{
    k = clampf(k, 0.0f, 10.0f);
    if (k <= 5.0f) return 0.02f * std::pow(1000.0f, k / 5.0f);          // 0.02 .. 20 Hz: LFO range
    return 20.0f * std::pow(125.0f, (k - 5.0f) / 5.0f);                  // 20 Hz .. 2.5 kHz: audio range
}
// RESO knob -> SVF damping k (1/Q). At 0, Q = 1: then LP + BP + HP = input, which is what the manual's correction
// arithmetic assumes ("Bp + 0.5(-Bp+Lp+Hp) = 0.5(Bp+Lp+Hp)": all frequencies pass). Goes slightly negative at the
// top: self-oscillation, bounded by the rails.
inline float resoToK(float reso, float resoMax)
{
    const float r = clampf(reso, 0.0f, 10.0f) / 10.0f;
    const float kmin = 0.04f - 0.014f * clampf(resoMax, 0.0f, 10.0f);
    const float r4 = r * r * r * r;
    return std::pow(1.0f - r, 1.4f) + kmin * r4;
}

// ----- building blocks ------------------------------------------------------------------------------------------

// Audio trigger detector: peak follower against a threshold, with hysteresis and a minimum on-time
// (the manual: "once triggered, a trigger light will remain on for a short while").
struct TrigDetector
{
    float env = 0.0f, rel = 0.999f;
    int hold = 0, minHold = 512;
    bool gate = false;
    void prepare(float fs) { rel = std::exp(-1.0f / (0.008f * fs)); minHold = (int)(0.012f * fs); }
    void reset() { env = 0.0f; hold = 0; gate = false; }
    bool tick(float s, float th)
    {
        const float a = std::fabs(s);
        env = a > env ? a : env * rel;
        if (env > th) { gate = true; hold = minHold; }
        else if (gate)
        {
            if (hold > 0) --hold;
            else if (env < th * 0.7f) gate = false;
        }
        return gate;
    }
};

// The Filterbank ADSR: the attack runs to a fixed TRANSITION level and is not interrupted by the trigger (so a long
// attack "misses" triggers, the manual's 8th/triplet exercise); then, while the trigger is on, it moves to SUSTAIN
// (which may be above the transition level) at decay speed; trigger off -> release to zero; a new trigger during
// release restarts the attack from the current level. In follower mode it is an envelope follower (A / SENS / R).
struct SherAdsr
{
    enum Stage { Idle, Attack, Decay, Release };
    static constexpr float kTransition = 0.6f;
    Stage stage = Idle;
    float level = 0.0f;
    float ca = 0.0f, cd = 0.0f, cr = 0.0f, sustain = 0.6f;
    // follower
    float fa = 0.0f, fr = 0.0f, sens = 1.0f;
    void reset() { stage = Idle; level = 0.0f; }
    void setTimes(float aSec, float dSec, float rSec, float sus, float fs)
    {
        ca = rcCoef(aSec / 0.9163f, fs);    // RC towards 1.0 reaches 0.6 at aSec
        cd = rcCoef(dSec / 4.6f, fs);
        cr = rcCoef(rSec / 4.6f, fs);
        sustain = sus;
    }
    void setFollower(float aSec, float rSec, float sensGain, float fs)
    {
        fa = rcCoef(aSec, fs); fr = rcCoef(rSec, fs); sens = sensGain;
    }
    float tick(bool gate)
    {
        switch (stage)
        {
            case Idle: if (gate) stage = Attack; break;
            case Attack:
                level += ca * (1.0f - level);
                if (level >= kTransition) stage = gate ? Decay : Release;
                break;
            case Decay:
                level += cd * (sustain - level);
                if (!gate) stage = Release;
                break;
            case Release:
                level += cr * (0.0f - level);
                if (gate) stage = Attack;
                else if (level < 1e-5f) { level = 0.0f; stage = Idle; }
                break;
        }
        return level;
    }
    float follow(float x)
    {
        const float a = std::fabs(x) * sens;
        level += (a > level ? fa : fr) * (a - level);
        if (level > 1.5f) level = 1.5f;
        return level;
    }
    bool attacking() const { return stage == Attack; }
};

// AR: a gated attack/release generator driving both VCAs.
struct ArEnv
{
    float level = 0.0f, ca = 1.0f, cr = 1.0f;
    void reset() { level = 0.0f; }
    void setTimes(float aSec, float rSec, float fs) { ca = rcCoef(aSec / 1.609f, fs); cr = rcCoef(rSec / 4.6f, fs); }
    float tick(bool gate)
    {
        if (gate) { level += ca * (1.25f - level); if (level > 1.0f) level = 1.0f; }   // RC to 1.25, clipped at 1
        else level += cr * (0.0f - level);
        return level;
    }
};

// Monophonic pitch follower ("tracking"): lowpassed Schmitt-trigger period detector with a 3-period median and a lock
// test. Cheap and deliberately analog-like: on complex material it hunts around the dominant harmonic.
struct PitchTracker
{
    OnePole hp, lp1, lp2;
    float env = 0.0f, envRel = 0.999f;
    float prev = 0.0f;
    bool armed = false;
    float since = 0.0f, fracPrev = 0.0f;
    float per[3] = { 0, 0, 0 };
    int nper = 0, lockCount = 0;
    bool locked = false;
    float target = 110.0f, freq = 110.0f, glide = 0.01f, fs = 44100.0f;
    void prepare(float sr)
    {
        fs = sr;
        hp.setLP(40.0f, fs); lp1.setLP(900.0f, fs); lp2.setLP(900.0f, fs);
        envRel = std::exp(-1.0f / (0.03f * fs));
        glide = rcCoef(0.008f, fs);
    }
    void reset() { hp.reset(); lp1.reset(); lp2.reset(); env = prev = 0.0f; armed = false; since = 0; nper = 0; lockCount = 0; locked = false; }
    void tick(float x)
    {
        const float s = lp2.lp(lp1.lp(hp.hp(x)));
        const float a = std::fabs(s);
        env = a > env ? a : env * envRel;
        since += 1.0f;
        if (env < 2e-3f) { locked = false; lockCount = 0; armed = false; prev = s; freq += glide * (target - freq); return; }
        const float h = 0.2f * env;
        if (s < -h) armed = true;
        if (armed && prev < h && s >= h)
        {
            const float frac = (h - prev) / (s - prev + 1e-12f);
            const float period = since + frac - fracPrev;   // crossing at (sample - 1 + frac)
            since = 0.0f;
            fracPrev = frac;
            armed = false;
            if (period > fs / 1600.0f && period < fs / 20.0f)
            {
                per[nper % 3] = period; ++nper;
                if (nper >= 3)
                {
                    float a0 = per[0], a1 = per[1], a2 = per[2];
                    const float med = a0 > a1 ? (a1 > a2 ? a1 : (a0 > a2 ? a2 : a0)) : (a0 > a2 ? a0 : (a1 > a2 ? a2 : a1));
                    if (std::fabs(period - med) < 0.05f * med) { if (lockCount < 100) ++lockCount; } else lockCount = 0;
                    locked = lockCount >= 2;
                    if (locked) target = fs / med;
                }
            }
        }
        if (since > fs / 15.0f) { locked = false; lockCount = 0; }
        prev = s;
        freq += glide * (target - freq);
    }
};

// One LTC1060 half: a 2-pole state-variable section (LP, BP, HP) with the L-B-H balance and the correction mix.
struct LtcSection
{
    Svf core, aaf, rcf;      // the filter, its input anti-alias lowpass and output suppression lowpass
    float phase = 0.0f;      // clock phase (Hardware backend, fclk < fs)
    float held = 0.0f;       // sampled-data output, held between clock edges
    bool odd = false;        // BENT: which half of the skewed clock cycle we are in
    void reset() { core.reset(); aaf.reset(); rcf.reset(); phase = 0.0f; held = 0.0f; odd = false; }

    // w = {wl, wb, wh}: output weights (balance and correction folded in).
    inline float mixOut(const float* w) const { return w[0] * core.lp + w[1] * core.bp + w[2] * core.hp; }

    struct Hw
    {
        bool hardware = true;
        float fs = 44100.0f, invFs = 1.0f / 44100.0f;
        float ratio = 100.0f, gClock = 0.0314f;
        float rail = 2.0f;
        float suppK = 0.25f;       // suppression lowpass cutoff = fclk * suppK
        float feed = 0.0f;         // clock feedthrough amplitude
        // BENT: Clk Skew. 0 = stock; above 0 tickBent() runs instead of the stock path.
        float skew = 0.0f;         // 0..1
        float bRatio = 100.0f;     // the detuned clock ratio: the clock runs at f0 * bRatio
        float bG = 0.0314f;        // tan(pi / bRatio): the capacitor ratios no longer match the nominal clock ratio
        float bDuty = 0.0f;        // duty-cycle skew: clock periods alternate 1 + bDuty, 1 - bDuty
        float bFeed = 0.0f;        // extra clock feedthrough
    };

    inline float tick(float x, float f0, float k, const float* w, const Hw& hw)
    {
        if (hw.skew > 0.0f) return tickBent(x, f0, k, w, hw);
        const float fmax = 0.42f * hw.fs;
        f0 = clampf(f0, 0.2f, fmax);
        if (!hw.hardware)
        {
            core.tick(x, tanPade(kPi * f0 * hw.invFs), k, hw.rail);
            return mixOut(w);
        }
        const float fclk = f0 * hw.ratio;
        const float fsup = clampf(fclk * hw.suppK, 10.0f, fmax);
        const float gs = tanPade(kPi * fsup * hw.invFs);
        const float xa = aaf.lowpass(x, gs, 1.414f);
        float tone = 0.0f;
        if (fclk >= hw.fs)
        {
            core.tick(xa, tanPade(kPi * f0 * hw.invFs), k, hw.rail);
            held = mixOut(w);
        }
        else
        {
            phase += fclk * hw.invFs;
            if (phase >= 1.0f)
            {
                phase -= 1.0f;
                if (phase >= 1.0f) phase = 0.0f;
                core.tick(xa, hw.gClock, k, hw.rail);     // integrators update on the clock edge only
                held = mixOut(w);
            }
            // Clock feedthrough: a small triangle at fclk, faded out as it nears the top of the audio band.
            const float fade = clampf((0.30f * hw.fs - fclk) / (0.15f * hw.fs), 0.0f, 1.0f);
            tone = hw.feed * fade * (1.0f - 4.0f * std::fabs(phase - 0.5f));
        }
        return rcf.lowpass(held + tone, gs, 1.414f);
    }

    // BENT, Clk Skew: the clock is detuned from the cutoff. It runs at f0 * bRatio (down to 1/16 of the nominal ratio)
    // with the matching coefficient, so the cutoff stays put while the clock drops towards the audio band; its periods
    // alternate long/short (duty skew: a sub-harmonic clock whine) and the suppression network stays tuned to the
    // nominal clock, so images and feedthrough leak out. The Reference engine gets a forced sampled-data output stage
    // at the same skewed clock (zero-order hold: aliasing and clock images).
    inline bool clockEdge(float inc, float duty)
    {
        phase += inc;
        const float period = odd ? 1.0f + duty : 1.0f - duty;
        if (phase < period) return false;
        phase -= period;
        if (phase >= 1.0f) phase = 0.0f;
        odd = !odd;
        return true;
    }
    inline float bentTone(float fclk, float feed, const Hw& hw) const
    {
        const float fade = clampf((0.30f * hw.fs - fclk) / (0.15f * hw.fs), 0.0f, 1.0f);
        const float ph = clampf(phase / (odd ? 1.0f + hw.bDuty : 1.0f - hw.bDuty), 0.0f, 1.0f);
        return feed * fade * (1.0f - 4.0f * std::fabs(ph - 0.5f));
    }
    inline float tickBent(float x, float f0, float k, const float* w, const Hw& hw)
    {
        const float fmax = 0.42f * hw.fs;
        f0 = clampf(f0, 0.2f, fmax);
        const float fclk = f0 * hw.bRatio;
        const float feed = hw.feed + hw.bFeed;
        if (!hw.hardware)
        {
            core.tick(x, tanPade(kPi * f0 * hw.invFs), k, hw.rail);
            const float y = mixOut(w);
            if (fclk >= hw.fs) { held = y; return y; }
            if (clockEdge(fclk * hw.invFs, hw.bDuty)) held = y;
            return held + bentTone(fclk, feed, hw);
        }
        const float fsup = clampf(f0 * hw.ratio * hw.suppK, 10.0f, fmax);   // still tuned for the nominal clock
        const float gs = tanPade(kPi * fsup * hw.invFs);
        const float xa = aaf.lowpass(x, gs, 1.414f);
        float tone = 0.0f;
        if (fclk >= hw.fs)
        {
            core.tick(xa, tanPade(kPi * f0 * hw.invFs), k, hw.rail);
            held = mixOut(w);
        }
        else
        {
            if (clockEdge(fclk * hw.invFs, hw.bDuty))
            {
                core.tick(xa, hw.bG, k, hw.rail);
                held = mixOut(w);
            }
            tone = bentTone(fclk, feed, hw);
        }
        return rcf.lowpass(held + tone, gs, 1.414f);
    }
};

// Everything that happens per audio channel. The modulation values arrive in a Mod frame from the engine.
struct Mod
{
    float cv1 = 0.0f, cv2 = 0.0f;   // octaves above kFloorHz, before FM and per-filter trims
    float syncOct = -1.0f;          // log2(n) when HARMONICS is in sync, < 0 when free
    bool trackMaster = false;       // tracking + sync: filter 1 = filter 2 * n
    float fmOct = 0.0f;             // octaves per unit of FM source
    int fmSrc = 0;                  // 0 internal (input or transposed input), 1 external value, 2 main out
    float fmExt = 0.0f;
    int transpose = 0;
    float k1 = 1.0f, k2 = 1.0f;
    float w1[3] = { 1, 0, 0 }, w2[3] = { 1, 0, 0 };
    float s = 0.0f;                 // PAR<>SER 0..1
    bool split = false;             // OUT 1 jack "plugged": filter 1 leaves the main output
    float vca = 1.0f;               // AR level (or 1 in Open mode)
    float amK = 0.0f;
    bool amInternal = true;
    float amExt = 0.0f;
    float inGain = 1.0f;
    int hiEq = 1, sense = 1;
    float asymB = 0.0f, asymNorm = 1.0f, asymOff = 0.0f;
    float noise = 0.0f, hiss = 0.0f;
    float fbIn = 0.0f, fbFm = 0.0f;
    // BENT (all zero / false = stock)
    bool bent = false;
    float bHum = 0.0f;              // Touch: mains hum sample, added before the drive
    float bCv1 = 0.0f, bCv2 = 0.0f; // Touch + Leak + Chaos, octaves
    float bXfm = 0.0f;              // X-FM depth, octaves per unit of the other filter's output
    float bLoopG = 0.0f;            // Loop gain
    int bRail = 0;                  // 0 stock, 1 9V, 2 Starve
    float bBias = 0.0f;             // Starve: drifting bias into the lopsided clipper
    float bGateThr = 0.01f;         // Starve: sputter gate threshold
    bool bMute = false;             // Starve: a supply drop-out (whole chunk)
};

struct Bank
{
    LtcSection f1, f2;
    OnePole boost, cut, fbLp, octDc;
    DcBlock dcIn, dcOut;
    Rng rng;
    float lastMain = 0.0f;
    float drift[2] = { 0, 0 }, driftV[2] = { 0, 0 };
    // transpose helpers
    bool ffState = false; float ffPrev = 0.0f;
    bool ok = true;
    // BENT state (own RNG, so the stock noise sequence never changes)
    static constexpr int kLoopDelay = 32;     // Loop: the patch lead's round trip, 32 samples (always one-block safe)
    Rng brng;
    OnePole loopHp;
    float loopBuf[kLoopDelay] = {};
    int loopW = 0;
    float bPrev1 = 0.0f, bPrev2 = 0.0f;       // X-FM: last outputs of filter 1 and 2
    float sputEnv = 0.0f;
    bool sputOpen = true;

    void prepare(float fs, uint32_t seed)
    {
        boost.setLP(2500.0f, fs); cut.setLP(3000.0f, fs); octDc.setLP(30.0f, fs);
        dcIn.set(8.0f, fs); dcOut.set(5.0f, fs);
        rng.seed(seed);
        brng.seed(seed ^ 0xBE17C0DEu);
        loopHp.setLP(40.0f, fs);
        reset();
    }
    void reset()
    {
        f1.reset(); f2.reset(); boost.reset(); cut.reset(); fbLp.reset(); octDc.reset(); dcIn.reset(); dcOut.reset();
        lastMain = 0.0f; ffState = false; ffPrev = 0.0f; ok = true;
        loopHp.reset();
        for (float& v : loopBuf) v = 0.0f;
        loopW = 0; bPrev1 = bPrev2 = 0.0f; sputEnv = 0.0f; sputOpen = true;
    }

    // BENT, Rail: the op-amps on a starved supply. 9V: lower rails, so the drive clips earlier and harder.
    // Starve: lopsided rails (the positive side gives up first) with a slowly drifting bias (the DC it makes is
    // removed by the input DC block, the changing asymmetry is not).
    static inline float starvedRail(float y, const Mod& m)
    {
        if (m.bRail == 1) return 0.45f * softTanh(y * (1.0f / 0.45f));
        const float v = y + m.bBias;
        return v > 0.0f ? 0.22f * softTanh(v * (1.0f / 0.22f)) : 0.7f * softTanh(v * (1.0f / 0.7f));
    }
    // Starve: quiet passages sputter (a gate that chatters near its threshold) and the supply drops out now and then.
    inline float sputter(float v, const Mod& m)
    {
        const float a = std::fabs(v);
        sputEnv += (a > sputEnv ? 0.02f : 0.0004f) * (a - sputEnv);
        if (sputOpen) { if (sputEnv < m.bGateThr) sputOpen = false; }
        else if (sputEnv > m.bGateThr * 1.5f) sputOpen = true;
        if (m.bMute || !sputOpen) return 0.0f;
        if (sputEnv < 2.0f * m.bGateThr && brng.next() > 0.6f) return 0.0f;   // crackle near the threshold
        return v;
    }
    void stepDrift(float amountOct)
    {
        for (int i = 0; i < 2; ++i)
        {
            driftV[i] += 0.03f * rng.next();
            driftV[i] *= 0.999f;
            drift[i] = clampf(driftV[i], -1.0f, 1.0f) * amountOct;
        }
    }

    // Returns the main output; o1 receives OUT 1 (filter 1 through its VCA).
    inline float tick(float in, const Mod& m, const LtcSection::Hw& hw, const float trim[2], float& o1)
    {
        // ---- input stage --------------------------------------------------------------------------------------
        float x = in * m.inGain;
        if (m.hiEq == 0) x += 2.16f * boost.hp(x);                    // HI BOOST: +10 dB shelf, before the drive
        x += m.noise * rng.next();
        x += m.fbIn * fbLp.lp(lastMain);
        if (m.bent) x += m.bHum + m.bLoopG * loopBuf[loopW];         // BENT: Touch hum, Loop (written below)
        float y = (softTanh(x + m.asymB) - m.asymOff) * m.asymNorm;   // asymmetric drive, small-signal gain 1
        if (m.hiEq == 2) y = cut.lp(y);                               // HI CUT: after the drive
        if (m.sense == 2) y = 0.35f * softTanh(y * (1.0f / 0.35f));   // LIMIT: headroom for self-oscillation
        if (m.bent && m.bRail != 0) y = starvedRail(y, m);            // BENT: Rail
        const float xd = dcIn.tick(y);

        // ---- FM source ----------------------------------------------------------------------------------------
        float fsrc;
        if (m.fmSrc == 1) fsrc = m.fmExt;
        else if (m.fmSrc == 2) fsrc = lastMain;
        else
        {
            fsrc = xd;
            if (m.transpose == 2) { const float r = std::fabs(xd) * 2.0f; fsrc = r - octDc.lp(r); }       // +OCTAVE: full-wave
            else if (m.transpose == 1)                                                                     // +QUINT: x * f/2 square
            {
                if (ffPrev <= 0.0f && xd > 0.0f) ffState = !ffState;
                ffPrev = xd;
                fsrc = ffState ? xd : -xd;
            }
        }
        const float fmo = m.fmOct * fsrc + m.fbFm * lastMain;

        // ---- frequencies --------------------------------------------------------------------------------------
        float cv1, cv2;
        if (m.syncOct >= 0.0f)
        {
            if (m.trackMaster) { cv2 = m.cv2 + fmo; cv1 = cv2 + m.syncOct; }
            else { cv1 = m.cv1 + fmo; cv2 = cv1 - m.syncOct; }
        }
        else { cv1 = m.cv1 + fmo; cv2 = m.cv2 + fmo; }
        cv1 += trim[0] + drift[0];
        cv2 += trim[1] + drift[1];
        if (m.bent)
        {   // BENT: Touch / Leak / Chaos offsets, and X-FM from the other filter's last output (bounded by softTanh)
            cv1 += m.bCv1 + m.bXfm * softTanh(2.0f * bPrev2);
            cv2 += m.bCv2 + m.bXfm * softTanh(2.0f * bPrev1);
        }
        const float hz1 = kFloorHz * fastExp2(cv1);
        const float hz2 = kFloorHz * fastExp2(cv2);
        lastHz[0] = hz1; lastHz[1] = hz2;

        // ---- filters and routing ------------------------------------------------------------------------------
        LtcSection::Hw hw2 = hw;
        hw2.feed = hw.feed * 2.0f;                                     // "filter 2 produces more clock noise"
        const float h1 = m.hiss * rng.next(), h2 = m.hiss * rng.next();
        const float y1 = f1.tick(xd + h1, hz1, m.k1, m.w1, hw);
        const float in2 = xd * (1.0f - m.s) + y1 * m.s;
        const float y2 = f2.tick(in2 + h2, hz2, m.k2, m.w2, hw2);
        float main = y2 + (m.split ? 0.0f : (1.0f - m.s) * y1);
        if (m.bent)
        {
            bPrev1 = y1; bPrev2 = y2;
            // Loop: the output patched back to the input (MS-20 style), high-passed and squashed by a saturator, so at
            // high settings it screams but every sample it adds is bounded (|value| <= Loop gain)
            loopBuf[loopW] = softTanh(3.0f * loopHp.hp(main));
            loopW = (loopW + 1) & (kLoopDelay - 1);
            if (m.bRail == 2) main = sputter(main, m);
        }

        // ---- VCA: AR (or open) + AM ---------------------------------------------------------------------------
        const float amSrc = m.amInternal ? y2 : m.amExt;
        const float g = m.vca + m.amK * amSrc;
        main *= g;
        o1 = y1 * g;

        // ---- protection against runaway states ----------------------------------------------------------------
        if (!(std::fabs(main) < 64.0f) || !(std::fabs(o1) < 64.0f) || !f1.core.finite() || !f2.core.finite())
        {
            reset(); main = 0.0f; o1 = 0.0f; ok = false;
        }
        lastMain = clampf(main, -4.0f, 4.0f);
        return main;
    }
    float lastHz[2] = { 0, 0 };
};

// ----- the engine -----------------------------------------------------------------------------------------------
class Engine
{
public:
    // seedOffset decorrelates several engines in one plugin (QuadBank's four banks drift, hiss and bend on their own);
    // 0 = the original seeds (DualBank 2).
    void prepare(float sampleRate, uint32_t seedOffset = 0)
    {
        fs_ = sampleRate > 1000.0f ? sampleRate : 44100.0f;
        invFs_ = 1.0f / fs_;
        for (int c = 0; c < 2; ++c) banks_[c].prepare(fs_, 0x1234567u + 7919u * (uint32_t)c + 104729u * seedOffset);
        detAdsr_.prepare(fs_); detAr_.prepare(fs_);
        tracker_.prepare(fs_);
        for (Smooth* s : SmoothRange{ smooths(), 15 }) s->setTime(0.02f, fs_);
        brng_.seed(0xBE47C0DEu + 2654435761u * seedOffset);
        first_ = true;
        reset();
    }
    void reset()
    {
        for (Bank& b : banks_) b.reset();
        detAdsr_.reset(); detAr_.reset(); adsr_.reset(); ar_.reset(); tracker_.reset();
        lfoPhase_ = 0.0f; arGatePrev_ = false; adsrOutGate_ = false;
        first_ = true;
        // BENT state
        for (int f = 0; f < 2; ++f) { touchT_[f] = touchV_[f] = touchW_[f] = 0.0f; touchTimer_[f] = 0; }
        bCv1_.snap(0.0f); bCv2_.snap(0.0f);
        humPh_ = 0.0f; humAmp_ = 0.0f; leakFast_ = leakSlow_ = leakDroop_ = 0.0f;
        lfoMul_ = 1.0f; chaosK_ = 0.0f; chaosP_ = 0.0f; chaosGate_ = 0;
        starveBias_ = 0.0f; starveMute_ = 0;
    }
    void setParams(const Params& p) { p_ = p; }
    // Optional per-sample taps of the ADSR level (0..1) and the LFO (-1..1), written by the next process() call
    // (QuadBank's patch bay). nullptr = not written. They only observe: the audio is the same with or without them.
    void setTaps(float* adsrTap, float* lfoTap) { adsrTap_ = adsrTap; lfoTap_ = lfoTap; }
    const Status& status() const { return status_; }
    const Params& params() const { return p_; }

    // n <= kMaxChunk. inR may equal inL (mono). sc[c] may be nullptr (channel not read: silence).
    // Inputs and outputs may alias (in-place): every frame's inputs are read before its outputs are written.
    void process(const float* inL, const float* inR, float* outL, float* outR, int n, const float* const sc[4],
                 const TransportInfo& tr)
    {
        if (n <= 0) return;
        if (n > kMaxChunk) n = kMaxChunk;
        const Params& p = p_;
        chunkSetup(p, n);

        const bool hw = p.engine == 1;
        LtcSection::Hw hwc;
        hwc.hardware = hw; hwc.fs = fs_; hwc.invFs = invFs_;
        hwc.ratio = p.clkRatio == 1 ? 50.0f : 100.0f;
        hwc.gClock = tanPade(kPi / hwc.ratio);
        hwc.rail = 2.0f * fastExp2((clampf(p.headroom, 0.0f, 10.0f) - 5.0f) * 0.3f);
        hwc.suppK = clampf(p.suppress, 0.0f, 10.0f) <= 0.0f ? 100.0f : 1.0f / (2.0f + 0.6f * clampf(p.suppress, 0.0f, 10.0f));
        hwc.feed = clampf(p.clkFeed, 0.0f, 10.0f) * 0.001f;
        const float trim[2] = { clampf(p.trim[0], -100.0f, 100.0f) / 1200.0f, clampf(p.trim[1], -100.0f, 100.0f) / 1200.0f };

        const float th = p.sense == 0 ? 0.125f : 0.25f;     // SensiTrig doubles the trigger sensitivity
        const int nBanks = p.channels == 1 ? 2 : 1;
        const double beatsPerSample = tr.bpm / 60.0 / (double)fs_;
        const double clkDiv = clockDivBeats(p.clkDiv);
        const double lfoDiv = lfoSyncBeats(p.lfoSync);
        const bool tempoOk = tr.playing && tr.ppqValid && tr.bpm > 1.0;
        const float gateFrac = clampf(p.clkGate, 1.0f, 99.0f) / 100.0f;
        const int fmIn = p.fmIn, amIn = p.amIn;
        const float divisor = harmonicDivisor(p.harmonics);
        const float syncOct = divisor > 0.0f ? std::log2(divisor) : -1.0f;

        Mod m;
        m.syncOct = syncOct;
        m.transpose = p.transpose;
        m.split = p.channels == 2;
        m.hiEq = p.hiEq; m.sense = p.sense;
        {
            const float b = clampf(p.asym, 0.0f, 10.0f) * 0.06f;
            const float tb = softTanh(b);
            m.asymB = b; m.asymOff = tb;
            const float d = (softTanh(b + 1e-3f) - tb) / 1e-3f;            // slope at 0 -> normalise to gain 1
            m.asymNorm = d > 1e-3f ? 1.0f / d : 1.0f;
        }
        m.noise = clampf(p.noise, 0.0f, 10.0f) * 0.05f;
        m.hiss = clampf(p.hiss, 0.0f, 10.0f) * 4e-5f + 1e-7f;
        const float fbAmt = clampf(p.feedback, 0.0f, 10.0f) / 10.0f;
        for (Bank& b : banks_)
        {
            b.fbLp.setLP(200.0f * fastExp2(clampf(p.fbTone, 0.0f, 10.0f) * 0.65f), fs_);
            b.stepDrift(clampf(p.drift, 0.0f, 10.0f) * (6.0f / 1200.0f));
        }
        const bool bent = p.bend;                 // BENT page: everything below marked BENT only runs while it is up
        if (bent) bendControl(p, inL, inR, n, m, hwc);
        else chaosGate_ = 0;                      // (always 0 in the stock engine; clears a retrigger left over by Chaos)

        for (int i = 0; i < n; ++i)
        {
            const float xl = inL[i];
            const float xr = inR ? inR[i] : xl;

            // ---- smoothed controls --------------------------------------------------------------------------
            const float vol = sVol_.next(tVol_);
            const float inGain = sIn_.next(tIn_);
            const float mixWet = sMix_.next(tMix_);
            const float fk1 = sF1_.next(tF1_), fk2 = sF2_.next(tF2_);
            const float s = sPS_.next(tPS_);
            const float lfoD = sLfoD_.next(tLfoD_);
            const float ad1 = sAd1_.next(tAd1_), ad2 = sAd2_.next(tAd2_);
            const float fmD = sFm_.next(tFm_), amD = sAm_.next(tAm_);
            const float l1 = sL1_.next(tL1_), l2 = sL2_.next(tL2_), c1 = sC1_.next(tC1_), c2 = sC2_.next(tC2_);
            m.k1 = k1_.next(); m.k2 = k2_.next();

            // ---- triggers -----------------------------------------------------------------------------------
            const float mono = 0.5f * (xl + xr) * inGain;
            const float sAdsr = p.adsrTrigIn >= 1 && p.adsrTrigIn <= 4 ? scSample(sc, p.adsrTrigIn - 1, i) : mono;
            bool audioAdsr = detAdsr_.tick(sAdsr, th);
            bool audioAr;
            if (p.arTrigIn == 5)
            {
                const float lv = adsr_.level;
                if (adsrOutGate_) { if (lv < 0.35f) adsrOutGate_ = false; } else if (lv > 0.5f) adsrOutGate_ = true;
                audioAr = adsrOutGate_;
            }
            else audioAr = detAr_.tick(p.arTrigIn >= 1 && p.arTrigIn <= 4 ? scSample(sc, p.arTrigIn - 1, i) : mono, th);

            bool clkGate = false;
            double beat = 0.0;
            if (tempoOk)
            {
                beat = tr.ppq + (double)i * beatsPerSample;
                if (p.clkTrig != 0 && clkDiv > 0.0)
                {
                    const double q = beat / clkDiv;
                    const double ph = q - std::floor(q);
                    clkGate = ph < (double)gateFrac;
                }
            }
            const bool adsrGate = (audioAdsr && !p.blockAdsr) || (clkGate && (p.clkTrig & 1)) || p.manGate || chaosGate_ > 0;
            const bool arGate = (audioAr && !p.blockAr) || (clkGate && (p.clkTrig & 2)) || p.manGate;

            // ---- envelopes ----------------------------------------------------------------------------------
            float env;
            if (p.adsrMode == 1) env = adsr_.follow(sAdsr);
            else env = adsr_.tick(adsrGate);
            const float arLv = ar_.tick(arGate);
            const bool arRise = arGate && !arGatePrev_;
            arGatePrev_ = arGate;

            // ---- LFO ----------------------------------------------------------------------------------------
            if (lfoDiv > 0.0 && tempoOk)
            {
                const double q = beat / lfoDiv;
                lfoPhase_ = (float)(q - std::floor(q));
            }
            else
            {
                if (p.lfoMode == 2 && arRise) lfoPhase_ = 0.0f;
                if (bent) lfoPhase_ += lfoInc_ * lfoMul_;        // BENT Chaos: the envelope sets the LFO rate
                else lfoPhase_ += lfoInc_;
                if (lfoPhase_ >= 1.0f)
                {
                    lfoPhase_ -= 1.0f;
                    if (bent && chaosP_ > 0.0f && 0.5f * (brng_.next() + 1.0f) < chaosP_)
                        chaosGate_ = (int)(0.02f * fs_);           // BENT Chaos: the LFO retriggers the ADSR
                }
            }
            const float lfo = p.lfoMode == 1 ? (2.0f * lfoPhase_ - 1.0f) : (4.0f * std::fabs(lfoPhase_ - 0.5f) - 1.0f);

            // ---- tracking -----------------------------------------------------------------------------------
            float trackCv = 0.0f;
            if (p.track != 0)
            {
                tracker_.tick(mono);
                const float hzT = tracker_.freq * (p.track == 2 ? 0.5f : 1.0f);
                const float amt = clampf(fmD / 5.0f, 0.0f, 2.0f);           // FM knob = tracking amount (5 = 1:1)
                trackCv = amt * std::log2(clampf(hzT, 1.0f, 20000.0f) / kFloorHz);
            }

            // ---- control voltages (octaves) -----------------------------------------------------------------
            const float lfoOct = lfoD * lfo;                    // lfoD is signed: left = filter 1 inverted
            const float lfoOct2 = std::fabs(lfoD) * lfo;
            m.cv1 = fk1 + ad1 * env + lfoOct;
            if (p.track != 0)
            {
                m.trackMaster = syncOct >= 0.0f;
                // tracking: filter 2 follows the pitch; FREQ 1 offsets it ("start with freq 1 on minimum")
                m.cv2 = trackCv + (syncOct >= 0.0f ? fk1 : fk2) + ad2 * env + lfoOct2;
            }
            else
            {
                m.trackMaster = false;
                m.cv2 = fk2 + ad2 * env + lfoOct2;
            }
            if (bent)
            {
                if (chaosGate_ > 0) --chaosGate_;
                // Touch: 50 Hz mains hum with its 100 Hz buzz (parabolic sine, no libm)
                humPh_ += 50.0f * invFs_;
                if (humPh_ >= 1.0f) humPh_ -= 1.0f;
                const float t = 2.0f * humPh_ - 1.0f;
                const float sn = 4.0f * t * (1.0f - std::fabs(t));
                m.bHum = humAmp_ * (sn + 0.3f * (2.0f * sn * sn - 1.0f));
                // Touch + Leak (ramped control values) + Chaos (the LFO pushed by the envelope, opposite on the filters)
                const float ch = chaosK_ * lfo * (0.4f + env);
                m.bCv1 = bCv1_.next() + ch;
                m.bCv2 = bCv2_.next() - ch;
            }
            m.fmOct = (p.track != 0 && p.transpose == 0) ? 0.0f : fmD * fmD * (5.0f / 100.0f);
            m.fbFm = p.fbPath == 1 ? fbAmt * fbAmt * 3.0f : 0.0f;
            m.fbIn = p.fbPath == 0 ? fbAmt * 1.4f : 0.0f;
            if (fmIn >= 1 && fmIn <= 4) { m.fmSrc = 1; m.fmExt = scSample(sc, fmIn - 1, i); }
            else if (fmIn == 5) { m.fmSrc = 1; m.fmExt = env; }
            else if (fmIn == 6) { m.fmSrc = 2; }
            else m.fmSrc = 0;

            m.vca = p.vcaMode == 1 ? arLv : 1.0f;
            m.amK = amD * amD * (4.0f / 100.0f);
            if (amIn >= 1 && amIn <= 4) { m.amInternal = false; m.amExt = scSample(sc, amIn - 1, i); }
            else if (amIn == 5) { m.amInternal = false; m.amExt = env; }
            else m.amInternal = true;
            m.inGain = inGain;
            m.s = s;
            lbhWeights(l1, c1, m.w1);
            lbhWeights(l2, c2, m.w2);

            // ---- audio --------------------------------------------------------------------------------------
            float wetL, wetR, o1;
            if (nBanks == 2)
            {
                wetL = banks_[0].tick(xl, m, hwc, trim, o1);
                wetR = banks_[1].tick(xr, m, hwc, trim, o1);
            }
            else
            {
                const float mx = 0.5f * (xl + xr);
                const float mainOut = banks_[0].tick(mx, m, hwc, trim, o1);
                if (m.split) { wetL = o1; wetR = mainOut; }
                else wetL = wetR = mainOut;
            }
            wetL = banks_[0].dcOut.tick(wetL) * vol;
            wetR = banks_[1].dcOut.tick(wetR) * vol;

            float yl = xl + mixWet * (wetL - xl);
            float yr = xr + mixWet * (wetR - xr);
            if (p.limiter) { yl = protect(yl); yr = protect(yr); }
            else { yl = clampf(yl, -4.0f, 4.0f); yr = clampf(yr, -4.0f, 4.0f); }
            outL[i] = yl;
            if (outR) outR[i] = yr;

            // status (cheap: last frame wins)
            if (adsrTap_) adsrTap_[i] = env;
            if (lfoTap_) lfoTap_[i] = lfo;
            status_.adsrTrig = adsrGate; status_.arTrig = arGate;
            status_.adsrLevel = env; status_.arLevel = arLv; status_.lfo = lfo;
        }
        status_.trackLocked = p.track != 0 && tracker_.locked;
        status_.trackHz = tracker_.freq;
        status_.f1Hz = banks_[0].lastHz[0]; status_.f2Hz = banks_[0].lastHz[1];
    }

    // Soft output limiter: transparent below -2 dBFS, never above 0 dBFS.
    static inline float protect(float x)
    {
        const float knee = 0.8f;
        if (x > knee) return knee + (1.0f - knee) * softTanh((x - knee) / (1.0f - knee));
        if (x < -knee) return -knee - (1.0f - knee) * softTanh((-x - knee) / (1.0f - knee));
        return x;
    }

    // L-B-H balance (lbh -5..+5) and correction (corr -5..+5) folded into three output weights.
    static inline void lbhWeights(float lbh, float corr, float* w)
    {
        const float pz = clampf(lbh / 5.0f, -1.0f, 1.0f);
        const float c = clampf(corr / 5.0f, -1.0f, 1.0f);
        float wl = pz < 0.0f ? -pz : 0.0f;
        float wh = pz > 0.0f ? pz : 0.0f;
        float wb = 1.0f - std::fabs(pz);
        if (c < 0.0f) wb += c;                         // "-B": BP - BP = 0
        else { wl += c; wh += c; wb -= c; }            // "-B+L+H": notch at full
        w[0] = wl; w[1] = wb; w[2] = wh;
    }

    float sampleRate() const { return fs_; }

    // ===== BENT page (0.2.0) =========================================================================================
    // Control rate (once per chunk of <= 64 samples, only while BEND is up). Everything random comes from brng_ and the
    // banks' own brng, never from the stock generators, so the stock sound never changes.
    //   CLK SKEW  the LTC1060 clock detuned from the cutoff: ratio down to 1/16 of 100:1 / 50:1, duty skew, feedthrough
    //   TOUCH     a finger on the cutoff network: each filter's cutoff wanders (smooth random, 3 to 20 Hz, up to
    //             +-1.5 octaves) and the body picks up 50 Hz hum
    //   LOOP      the output patched back into the input through a saturator (Bank)
    //   CHAOS     the envelope sets the LFO rate (+-5 octaves), the LFO retriggers the ADSR at random wraps, and the LFO,
    //             scaled by the envelope, pushes the two filters in opposite directions
    //   LEAK      a leaky hold cap: while signal is present the cutoff droops (up to 2 octaves a second, down to -5
    //             octaves); a hit snaps it back; silence lets it recover slowly
    //   X-FM      each filter's output sweeps the other's cutoff at audio rate (up to +-4 octaves, Bank)
    //   RAIL      9V: lower rails; Starve: lopsided rails, drifting bias, sputter and drop-outs (Bank)
    void bendControl(const Params& p, const float* inL, const float* inR, int n, Mod& m, LtcSection::Hw& hwc)
    {
        const float dt = (float)n * invFs_;
        const float sk = clampf(p.bClkSkew, 0.0f, 127.0f) / 127.0f;
        const float to = clampf(p.bTouch, 0.0f, 127.0f) / 127.0f;
        const float lo = clampf(p.bLoop, 0.0f, 127.0f) / 127.0f;
        const float ch = clampf(p.bChaos, 0.0f, 127.0f) / 127.0f;
        const float le = clampf(p.bLeak, 0.0f, 127.0f) / 127.0f;
        const float xf = clampf(p.bXfm, 0.0f, 127.0f) / 127.0f;
        auto uni = [&]() { return 0.5f * (brng_.next() + 1.0f); };
        m.bent = true;

        // Clk Skew
        hwc.skew = sk;
        if (sk > 0.0f)
        {
            hwc.bRatio = hwc.ratio * fastExp2(-4.0f * sk);
            hwc.bG = tanPade(kPi / hwc.bRatio);
            hwc.bDuty = 0.6f * sk;
            hwc.bFeed = 0.025f * sk;
        }
        // Rail
        m.bRail = p.bRail < 0 ? 0 : (p.bRail > 2 ? 2 : p.bRail);
        if (m.bRail == 1) hwc.rail *= 0.5f;
        else if (m.bRail == 2)
        {
            hwc.rail *= 0.32f;
            starveBias_ += 0.006f * brng_.next() * (float)n / 32.0f;
            starveBias_ *= 1.0f - 0.002f * (float)n / 32.0f;
            starveBias_ = clampf(starveBias_, -0.25f, 0.25f);
            m.bBias = starveBias_;
            m.bGateThr = 0.006f + 0.02f * uni();
            if (starveMute_ > 0) starveMute_ -= n;
            else if (uni() < 0.004f * (float)n / 32.0f) starveMute_ = (int)((0.005f + 0.08f * uni()) * fs_);
            m.bMute = starveMute_ > 0;
        }
        else m.bMute = false;
        // Loop, X-FM
        m.bLoopG = 1.6f * lo;
        m.bXfm = 4.0f * xf * xf;
        // Touch
        float touchOct[2] = { 0.0f, 0.0f };
        if (to > 0.0f)
        {
            const float rate = 3.0f + 17.0f * to;
            const float a = clampf(dt * rate * 4.0f, 0.0f, 1.0f);
            for (int f = 0; f < 2; ++f)
            {
                touchTimer_[f] -= n;
                if (touchTimer_[f] <= 0)
                {
                    touchT_[f] = brng_.next();
                    touchTimer_[f] = (int)(fs_ / rate * (0.5f + uni())) + 1;
                }
                touchV_[f] += a * (touchT_[f] - touchV_[f]);
                touchW_[f] += a * (touchV_[f] - touchW_[f]);
                touchOct[f] = 1.5f * to * touchW_[f];
            }
        }
        humAmp_ = 0.035f * to * (0.7f + 0.3f * touchW_[0]);
        // Leak
        if (le > 0.0f)
        {
            float pk = 0.0f;
            for (int i = 0; i < n; ++i) pk = std::fmax(pk, std::fmax(std::fabs(inL[i]), std::fabs(inR ? inR[i] : inL[i])));
            leakFast_ = std::fmax(pk, leakFast_ * (1.0f - clampf(dt / 0.03f, 0.0f, 1.0f)));
            leakSlow_ += clampf(dt / 0.25f, 0.0f, 1.0f) * (leakFast_ - leakSlow_);
            if (leakFast_ > 1.8f * leakSlow_ + 0.02f) leakDroop_ *= 0.3f;                 // a hit: snap back
            else if (leakFast_ > 0.01f) leakDroop_ -= 2.0f * le * dt;                      // signal held: leak
            else leakDroop_ -= 0.4f * dt * leakDroop_;                                     // silence: slow recovery
            leakDroop_ = clampf(leakDroop_, -5.0f * le, 0.0f);
        }
        else leakDroop_ = 0.0f;
        bCv1_.target(touchOct[0] + leakDroop_, n);
        bCv2_.target(touchOct[1] + leakDroop_, n);
        // Chaos
        chaosK_ = 1.5f * ch;
        chaosP_ = 0.8f * ch;
        if (ch > 0.0f)
        {
            float mul = fastExp2(5.0f * ch * (adsr_.level - 0.3f));
            if (lfoInc_ > 0.0f) mul = std::fmin(mul, 0.45f / lfoInc_);
            lfoMul_ = clampf(mul, 1.0f / 64.0f, 64.0f);
        }
        else lfoMul_ = 1.0f;
    }
    bool bankOk() const { return banks_[0].ok && banks_[1].ok; }

private:
    static inline float scSample(const float* const sc[4], int c, int i) { return (sc && sc[c]) ? sc[c][i] : 0.0f; }

    Smooth* const* smooths()
    {
        static_assert(sizeof(Smooth) > 0, "");
        list_[0] = &sVol_; list_[1] = &sIn_; list_[2] = &sMix_; list_[3] = &sF1_; list_[4] = &sF2_; list_[5] = &sPS_;
        list_[6] = &sLfoD_; list_[7] = &sAd1_; list_[8] = &sAd2_; list_[9] = &sFm_; list_[10] = &sAm_;
        list_[11] = &sL1_; list_[12] = &sL2_; list_[13] = &sC1_; list_[14] = &sC2_;
        return list_;
    }
    struct SmoothRange
    {
        Smooth* const* b; int n;
        Smooth* const* begin() const { return b; }
        Smooth* const* end() const { return b + n; }
    };

    void chunkSetup(const Params& p, int n)
    {
        tVol_ = std::pow(10.0f, clampf(p.volumeDb, -60.0f, 6.0f) / 20.0f);
        if (p.volumeDb <= -59.9f) tVol_ = 0.0f;
        tIn_ = inputKnobToGain(p.input);
        tMix_ = p.effect ? clampf(p.mix, 0.0f, 100.0f) / 100.0f : 0.0f;
        tF1_ = clampf(p.freq[0], 0.0f, 10.0f) * (kFreqOctaves / 10.0f);
        tF2_ = clampf(p.freq[1], 0.0f, 10.0f) * (kFreqOctaves / 10.0f);
        tPS_ = clampf(p.parSer, 0.0f, 10.0f) / 10.0f;
        {
            const float d = clampf(p.lfoDepth, -5.0f, 5.0f) / 5.0f;
            tLfoD_ = d * std::fabs(d) * 4.0f;                     // up to +-4 octaves
        }
        for (int f = 0; f < 2; ++f)
        {
            const float d = clampf(p.adsrDepth[f], -5.0f, 5.0f) / 5.0f;
            (f == 0 ? tAd1_ : tAd2_) = d * std::fabs(d) * 8.0f;  // up to +-8 octaves at full envelope
        }
        tFm_ = clampf(p.fm, 0.0f, 10.0f);
        tAm_ = clampf(p.am, 0.0f, 10.0f);
        tL1_ = p.lbh[0]; tL2_ = p.lbh[1]; tC1_ = p.corr[0]; tC2_ = p.corr[1];
        const float k1 = resoToK(p.reso[0], p.resoMax[0]);
        const float k2 = resoToK(p.reso[1], p.resoMax[1]);
        if (first_)
        {
            sVol_.snap(tVol_); sIn_.snap(tIn_); sMix_.snap(tMix_); sF1_.snap(tF1_); sF2_.snap(tF2_); sPS_.snap(tPS_);
            sLfoD_.snap(tLfoD_); sAd1_.snap(tAd1_); sAd2_.snap(tAd2_); sFm_.snap(tFm_); sAm_.snap(tAm_);
            sL1_.snap(tL1_); sL2_.snap(tL2_); sC1_.snap(tC1_); sC2_.snap(tC2_);
            k1_.snap(k1); k2_.snap(k2);
            first_ = false;
        }
        k1_.target(k1, n); k2_.target(k2, n);

        // envelope coefficients (once per chunk)
        if (p.adsrMode == 1)
        {
            const float a = 0.0005f + 2.0f * std::pow(clampf(p.adsrA, 0.0f, 10.0f) / 10.0f, 2.5f);
            const float r = 0.005f + 4.0f * std::pow(clampf(p.adsrR, 0.0f, 10.0f) / 10.0f, 2.5f);
            const float sens = 0.25f * fastExp2(clampf(p.adsrS, 0.0f, 10.0f) * 0.8f);
            adsr_.setFollower(a, r, sens, fs_);
        }
        else
        {
            const float sm = speedMul(p.adsrSpeed);
            const float floorT = 0.0002f;
            adsr_.setTimes(std::fmax(floorT, adsrTimeSec(p.adsrA) * sm), std::fmax(floorT, adsrTimeSec(p.adsrD) * sm),
                           std::fmax(floorT, adsrTimeSec(p.adsrR) * sm), clampf(p.adsrS, 0.0f, 10.0f) / 10.0f, fs_);
        }
        {
            const float sm = speedMul(p.arSpeed);
            ar_.setTimes(std::fmax(0.0002f, arTimeSec(p.arA) * sm), std::fmax(0.0002f, arTimeSec(p.arR) * sm), fs_);
        }
        lfoInc_ = lfoKnobToHz(p.lfoSpeed) * invFs_;
    }

    float fs_ = 44100.0f, invFs_ = 1.0f / 44100.0f;
    Params p_;
    Status status_;
    Bank banks_[2];
    TrigDetector detAdsr_, detAr_;
    SherAdsr adsr_;
    ArEnv ar_;
    PitchTracker tracker_;
    float lfoPhase_ = 0.0f, lfoInc_ = 0.0f;
    bool arGatePrev_ = false, adsrOutGate_ = false;
    bool first_ = true;
    Smooth sVol_, sIn_, sMix_, sF1_, sF2_, sPS_, sLfoD_, sAd1_, sAd2_, sFm_, sAm_, sL1_, sL2_, sC1_, sC2_;
    float tVol_ = 1, tIn_ = 1, tMix_ = 1, tF1_ = 0, tF2_ = 0, tPS_ = 0, tLfoD_ = 0, tAd1_ = 0, tAd2_ = 0, tFm_ = 0, tAm_ = 0;
    float tL1_ = -5, tL2_ = -5, tC1_ = 0, tC2_ = 0;
    Ramp k1_, k2_;
    Smooth* list_[15] = {};
    float* adsrTap_ = nullptr;
    float* lfoTap_ = nullptr;
    // BENT
    Rng brng_;
    float touchT_[2] = { 0, 0 }, touchV_[2] = { 0, 0 }, touchW_[2] = { 0, 0 };
    int touchTimer_[2] = { 0, 0 };
    Ramp bCv1_, bCv2_;
    float humPh_ = 0.0f, humAmp_ = 0.0f;
    float leakFast_ = 0.0f, leakSlow_ = 0.0f, leakDroop_ = 0.0f;
    float lfoMul_ = 1.0f, chaosK_ = 0.0f, chaosP_ = 0.0f;
    int chaosGate_ = 0;
    float starveBias_ = 0.0f;
    int starveMute_ = 0;
};

} // namespace dualbank
