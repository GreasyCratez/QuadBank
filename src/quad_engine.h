// QuadBank engine: four complete filterbanks (eight LTC1060-style filters) in one box, as on the four-bank modular
// filter the plugin is modelled on, with its linking, a patch bay and a mixer.
//
// Each bank is a whole dualbank::Engine (src/dualbank_engine.h, identical to DualBank 2's): two filters with balance
// and correction, serial/parallel, harmonics, tracking, ADSR / follower, AR VCA, LFO, FM, AM, feedback, the
// Hardware (switched-capacitor) engine and the BENT bends. Each bank runs mono and has its own modulators.
//
// Signal flow (per chunk of <= 64 frames):
//
//   in L/R --> ROUTING --> bank 1 --+--> level/pan --+
//               |          bank 2 --+   (the banks   |--> sum --> width --> BYP<>EFF --> limiter --> VOLUME --> out
//               |          bank 3 --+    that reach  |
//               |          bank 4 --+    the output) +
//               +-- Parallel     every bank gets L+R, all four are mixed
//               +-- Stereo 2+2   banks 1-2 get L, banks 3-4 get R, all four are mixed
//               +-- Serial 1-4   1 > 2 > 3 > 4 (up to 96 dB/oct), bank 4 is the output
//               +-- Serial L/R   L: 1 > 2, R: 3 > 4, banks 2 and 4 are the output
//               +-- Twin Chain   L+R: 1 > 2 and 3 > 4 side by side, banks 2 and 4 are the output
//               +-- Cascade      1 > 2 > 3 > 4, every stage is also tapped into the mix
//   In a chain a bank's LEVEL is the gain into the next bank. A bank switched off is a wire in a chain and silent
//   where all four are mixed (and costs no CPU).
//
// Patch bay: each bank's four jacks (TRIG ADSR, TRIG AR, FM IN, AM IN) take its internal source, SC 1-4 (DualBank SC
// Send on another track), or any bank's OUT, ADSR or LFO. A bank reads banks before it in the same chunk and banks
// after it (and its own OUT / ADSR as a trigger) from the previous chunk: at most 64 samples (1.5 ms) late.
//
// Macros (MASTER page): SWEEP moves all eight cutoffs, SPREAD fans the four banks apart, RESONANCE and DRIVE offset
// every bank's RESO and INPUT, all clamped to the knobs' own ranges.
#pragma once
#include "dualbank_engine.h"

#include <cstring>

namespace quadbank {

using dualbank::clampf;
using dualbank::kMaxChunk;

constexpr int kBanks = 4;
constexpr int kNumRoutings = 6;
enum Routing { kParallel = 0, kStereo22, kSerial4, kSerialLR, kTwinChain, kCascade };

// Patch-bay source list (the same for every jack): 0 internal, 1-4 SC, 5-8 OUT 1-4, 9-12 ADSR 1-4, 13-16 LFO 1-4.
constexpr int kNumSources = 17;
enum Source { kSrcInternal = 0, kSrcSc = 1, kSrcOut = 5, kSrcAdsr = 9, kSrcLfo = 13 };

struct BankParams
{
    dualbank::Params p;            // the bank's own controls (fmIn/amIn/... are filled in by QuadEngine)
    bool on = true;
    bool oct = false;              // +1 OCTAVE: doubles both cutoffs
    float levelDb = 0.0f;          // -60..+6
    float pan = 0.0f;              // -100..+100 %
    int adsrTrig = 0, arTrig = 0, fmIn = 0, amIn = 0;   // Source
};

struct QuadParams
{
    BankParams bank[kBanks];
    int routing = kParallel;
    float width = 100.0f;          // 0..200 %
    float mix = 100.0f;            // BYP<>EFF %
    bool effect = true;
    bool limiter = true;
    float volumeDb = 0.0f;         // -60..+6
    float sweep = 0.0f;            // -5..+5 FREQ units (1.5 octaves each), all eight cutoffs
    float spread = 0.0f;           // -5..+5: banks fanned apart, +-1.5 units at the ends at full
    float reso = 0.0f;             // -5..+5 added to every RESO
    float drive = 0.0f;            // -5..+5 added to every INPUT
};

inline float dbToGain(float db) { return db <= -59.9f ? 0.0f : std::pow(10.0f, clampf(db, -60.0f, 6.0f) / 20.0f); }

class QuadEngine
{
public:
    void prepare(float sampleRate)
    {
        fs_ = sampleRate > 1000.0f ? sampleRate : 44100.0f;
        for (int b = 0; b < kBanks; ++b) eng_[b].prepare(fs_, (uint32_t)(b + 1));
        reset();
    }
    void reset()
    {
        for (int b = 0; b < kBanks; ++b) eng_[b].reset();
        std::memset(out_, 0, sizeof out_);
        std::memset(env_, 0, sizeof env_);
        std::memset(lfo_, 0, sizeof lfo_);
        cur_ = 0;
        first_ = true;
    }

    // Once per host block (or whenever the parameters change). Builds each bank's engine parameters: macros,
    // +1 OCTAVE and the patch-bay sources mapped onto the engine's four sidechain inputs.
    void setParams(const QuadParams& q)
    {
        q_ = q;
        for (int b = 0; b < kBanks; ++b)
        {
            const BankParams& bp = q.bank[b];
            dualbank::Params p = bp.p;
            const float off = q.sweep + clampf(q.spread, -5.0f, 5.0f) * 0.2f * ((float)b - 1.5f)
                              + (bp.oct ? 10.0f / dualbank::kFreqOctaves : 0.0f);
            for (int f = 0; f < 2; ++f)
            {
                p.freq[f] = clampf(p.freq[f] + off, 0.0f, 10.0f);
                p.reso[f] = clampf(p.reso[f] + q.reso, 0.0f, 10.0f);
            }
            p.input = clampf(p.input + q.drive, 0.0f, 10.0f);
            p.volumeDb = 0.0f; p.mix = 100.0f; p.effect = true; p.channels = 0; p.limiter = false;
            p.blockAdsr = false; p.blockAr = false;
            // jacks -> engine selectors; slot 0 FM, 1 AM, 2 TRIG ADSR, 3 TRIG AR
            slot_[b][0] = slot_[b][1] = slot_[b][2] = slot_[b][3] = -1;
            const int fm = clampSrc(bp.fmIn), am = clampSrc(bp.amIn), ta = clampSrc(bp.adsrTrig), tr = clampSrc(bp.arTrig);
            if (fm == kSrcInternal) p.fmIn = 0;
            else if (fm == kSrcAdsr + b) p.fmIn = 5;                 // own ADSR: exact, no delay
            else if (fm == kSrcOut + b) p.fmIn = 6;                  // own OUT: the engine's MAIN OUT -> FM path
            else { p.fmIn = 1; slot_[b][0] = fm; }
            if (am == kSrcInternal) p.amIn = 0;
            else if (am == kSrcAdsr + b) p.amIn = 5;
            else { p.amIn = 2; slot_[b][1] = am; }
            if (ta == kSrcInternal) p.adsrTrigIn = 0;
            else { p.adsrTrigIn = 3; slot_[b][2] = ta; }
            if (tr == kSrcInternal) p.arTrigIn = 0;
            else if (tr == kSrcAdsr + b) p.arTrigIn = 5;             // own ADSR as the AR trigger (the manual's patch)
            else { p.arTrigIn = 4; slot_[b][3] = tr; }
            eng_[b].setParams(p);
        }
    }

    // n <= kMaxChunk. inR may be nullptr (mono). sc[c] may be nullptr (silence). In place is fine: every input
    // frame is copied before any output frame is written.
    void process(const float* inL, const float* inR, float* outL, float* outR, int n, const float* const sc[4],
                 const dualbank::TransportInfo& tr)
    {
        if (n <= 0) return;
        if (n > kMaxChunk) n = kMaxChunk;
        float xl[kMaxChunk], xr[kMaxChunk], mono[kMaxChunk];
        for (int i = 0; i < n; ++i)
        {
            xl[i] = inL ? inL[i] : 0.0f;
            xr[i] = inR ? inR[i] : xl[i];
            mono[i] = 0.5f * (xl[i] + xr[i]);
        }
        const int prev = cur_;
        const int cur = cur_ ^ 1;
        const int mode = q_.routing < 0 || q_.routing >= kNumRoutings ? 0 : q_.routing;
        const bool chain = mode == kSerial4 || mode == kSerialLR || mode == kTwinChain || mode == kCascade;

        float lvl[kBanks];
        for (int b = 0; b < kBanks; ++b) lvl[b] = dbToGain(q_.bank[b].levelDb);

        float stage[kMaxChunk];
        for (int b = 0; b < kBanks; ++b)
        {
            // this bank's input
            const float* src = mono;
            switch (mode)
            {
                case kStereo22: src = b < 2 ? xl : xr; break;
                case kSerial4: case kCascade: src = b == 0 ? mono : nullptr; break;
                case kSerialLR: src = b == 0 ? xl : (b == 2 ? xr : nullptr); break;
                case kTwinChain: src = (b == 0 || b == 2) ? mono : nullptr; break;
                default: break;
            }
            if (!src)
            {   // fed by the bank before it, through that bank's LEVEL (a bank switched off passes at unity)
                const float g = q_.bank[b - 1].on ? lvl[b - 1] : 1.0f;
                for (int i = 0; i < n; ++i) stage[i] = out_[cur][b - 1][i] * g;
                src = stage;
            }
            if (!q_.bank[b].on)
            {
                for (int i = 0; i < n; ++i) out_[cur][b][i] = chain ? src[i] : 0.0f;
                std::memset(env_[cur][b], 0, sizeof(float) * (size_t)n);
                std::memset(lfo_[cur][b], 0, sizeof(float) * (size_t)n);
                continue;
            }
            const float* scp[4];
            for (int s = 0; s < 4; ++s) scp[s] = source(slot_[b][s], b, cur, prev, sc);
            eng_[b].setTaps(env_[cur][b], lfo_[cur][b]);
            eng_[b].process(src, nullptr, out_[cur][b], nullptr, n, scp, tr);
        }

        // ---- mix ----------------------------------------------------------------------------------------------------
        bool reach[kBanks] = { true, true, true, true };
        float norm = 0.5f;
        switch (mode)
        {
            case kSerial4: reach[0] = reach[1] = reach[2] = false; norm = 1.0f; break;
            case kSerialLR: reach[0] = reach[2] = false; norm = 1.0f; break;
            case kTwinChain: reach[0] = reach[2] = false; norm = 0.7071f; break;
            case kStereo22: norm = 0.7071f; break;
            default: break;
        }
        const float width = clampf(q_.width, 0.0f, 200.0f) / 100.0f;
        float gL[kBanks], gR[kBanks];
        for (int b = 0; b < kBanks; ++b)
        {
            const BankParams& bp = q_.bank[b];
            float g = 0.0f;
            if (reach[b] && (bp.on || chain)) g = norm * (bp.on || !chain ? lvl[b] : 1.0f);
            const float pn = clampf(clampf(bp.pan, -100.0f, 100.0f) / 100.0f * width, -1.0f, 1.0f);
            const float a = (pn + 1.0f) * 0.25f * dualbank::kPi;           // equal-power pan, once per chunk
            gL[b] = g * std::cos(a) * 1.41421356f;
            gR[b] = g * std::sin(a) * 1.41421356f;
        }
        if (first_)
        {
            for (int b = 0; b < kBanks; ++b) { pgL_[b] = gL[b]; pgR_[b] = gR[b]; }
            mix_ = q_.effect ? clampf(q_.mix, 0.0f, 100.0f) / 100.0f : 0.0f;
            vol_ = dbToGain(q_.volumeDb);
            first_ = false;
        }
        const float tMix = q_.effect ? clampf(q_.mix, 0.0f, 100.0f) / 100.0f : 0.0f;
        const float tVol = dbToGain(q_.volumeDb);
        const float inv = 1.0f / (float)n;
        for (int i = 0; i < n; ++i)
        {
            const float t = (float)(i + 1) * inv;
            float wl = 0.0f, wr = 0.0f;
            for (int b = 0; b < kBanks; ++b)
            {
                const float y = out_[cur][b][i];
                wl += y * (pgL_[b] + t * (gL[b] - pgL_[b]));
                wr += y * (pgR_[b] + t * (gR[b] - pgR_[b]));
            }
            const float m = mix_ + t * (tMix - mix_);
            const float v = vol_ + t * (tVol - vol_);
            float yl = (xl[i] + m * (wl - xl[i])) * v;
            float yr = (xr[i] + m * (wr - xr[i])) * v;
            if (q_.limiter) { yl = dualbank::Engine::protect(yl); yr = dualbank::Engine::protect(yr); }
            else { yl = clampf(yl, -4.0f, 4.0f); yr = clampf(yr, -4.0f, 4.0f); }
            if (outL) outL[i] = yl;
            if (outR) outR[i] = yr;
        }
        for (int b = 0; b < kBanks; ++b) { pgL_[b] = gL[b]; pgR_[b] = gR[b]; }
        mix_ = tMix; vol_ = tVol;
        cur_ = cur;
    }

    const dualbank::Status& status(int b) const { return eng_[b].status(); }
    bool ok() const
    {
        for (int b = 0; b < kBanks; ++b) if (!eng_[b].bankOk()) return false;
        return true;
    }

private:
    static int clampSrc(int s) { return s < 0 || s >= kNumSources ? 0 : s; }

    // The buffer a jack reads: SC from the bus, or a bank's OUT / ADSR / LFO (this chunk for banks before b, the
    // previous chunk for b itself and the banks after it).
    const float* source(int s, int b, int cur, int prev, const float* const sc[4]) const
    {
        if (s < kSrcSc) return nullptr;
        if (s < kSrcOut) return sc ? sc[s - kSrcSc] : nullptr;
        int kind, j;
        if (s < kSrcAdsr) { kind = 0; j = s - kSrcOut; }
        else if (s < kSrcLfo) { kind = 1; j = s - kSrcAdsr; }
        else { kind = 2; j = s - kSrcLfo; }
        const int k = j < b ? cur : prev;
        return kind == 0 ? out_[k][j] : (kind == 1 ? env_[k][j] : lfo_[k][j]);
    }

    float fs_ = 44100.0f;
    dualbank::Engine eng_[kBanks];
    QuadParams q_;
    int slot_[kBanks][4] = {};
    float out_[2][kBanks][kMaxChunk];
    float env_[2][kBanks][kMaxChunk];
    float lfo_[2][kBanks][kMaxChunk];
    int cur_ = 0;
    bool first_ = true;
    float pgL_[kBanks] = {}, pgR_[kBanks] = {};
    float mix_ = 1.0f, vol_ = 1.0f;
};

} // namespace quadbank
