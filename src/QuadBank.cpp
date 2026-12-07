// QuadBank - four filterbanks (eight LTC1060-style filters) in one box for MPC standalone, modelled on the four-bank
// modular filter of the filterbank family, with its linking (up to 96 dB/oct in series), a patch bay and a mixer.
// The DSP is src/quad_engine.h over src/dualbank_engine.h (the same filterbank engine as DualBank 2); this file is the
// MPC glue: parameters (frozen order), value text, programs, the sidechain bus (DualBank SC Send works here too).
//
// Parameters (FROZEN once released; append only):
//   0-24     master: Volume, the macros (Sweep, Spread, Resonance, Drive), Routing, Width, Byp<>Eff, Effect, Limiter,
//            clock trigger timing, feedback tone / path, noise, calibration
//   25-196   four banks of 43 (bank b starts at 25 + 43 * (b - 1)), every one a whole filterbank:
//            FILTER 1 / FILTER 2 / INPUT row / OUTPUT row (Level, Pan, AM, Feedback) / switches /
//            ADSR / ENV row / LFO row / envelope switches / the four jacks
//   197-204  BENT page: Clk Skew, Touch, Loop, Chaos, Leak, X-FM, Rail, Bend (every bend inert while Bend is down)
//
// Pages (tools/make_skin.py): F1 QUAD (the four banks side by side) + MASTER, F2-F5 BANK n + MOD n,
// F6 PATCH (the patch bay, one row of jacks per bank) + BENT + CALIB. Every knob row is one Q-Link bank of four.

#include "mpc_plugin.h"
#include "quad_engine.h"
#include "scbus.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace dualbank;
using namespace quadbank;

namespace {

enum G
{
    kVolume = 0, kSweep, kSpread, kResonance, kDrive, kRouting, kWidth, kMix, kEffect, kLimiter,
    kClkDiv, kClkGate, kFbTone, kNoise, kFbPath,
    kEngine, kClkRatio, kClkFeed, kSuppress, kResoMax1, kResoMax2, kAsym, kHeadroom, kDrift, kHiss,
    kNumGlobal
};
// per-bank offsets
enum B
{
    bFreq1 = 0, bReso1, bLbh1, bCorr1, bFreq2, bReso2, bLbh2, bCorr2,
    bInput, bParSer, bHarmonics, bFm, bLevel, bPan, bAm, bFeedback,
    bOn, bHiEq, bSense, bTrack, bTranspose, bOct,
    bA, bD, bS, bR, bAd1, bAd2, bArA, bArR,
    bLfoSpeed, bLfoDepth, bLfoSync, bLfoMode,
    bAdsrMode, bVca, bSlow, bClkTrig, bManGate,
    bAdsrTrig, bArTrig, bFmIn, bAmIn,
    kPerBank
};
constexpr int kBankBase = kNumGlobal;
constexpr int kBentBase = kBankBase + kBanks * kPerBank;
enum Bent { kBClkSkew = kBentBase, kBTouch, kBLoop, kBChaos, kBLeak, kBXfm, kBRail, kBend, kNumParams };
static_assert(kBankBase == 25 && kBentBase == 197 && kNumParams == 205, "parameter layout is frozen");

constexpr int bank(int b, int off) { return kBankBase + kPerBank * b + off; }   // b = 0..3
constexpr int kMaxHostBlock = 1024;
constexpr float kSlowOffCc = 39.0f;   // SLOW off: envelope slopes 5x faster (speedMul(39) = 0.2)

std::string fmt(const char* f, double v) { char b[32]; std::snprintf(b, sizeof b, f, v); return b; }
std::string hzText(float hz) { return hz >= 1000.0f ? fmt("%.2f kHz", hz / 1000.0f) : (hz >= 100.0f ? fmt("%.0f Hz", hz) : (hz >= 10.0f ? fmt("%.1f Hz", hz) : fmt("%.2f Hz", hz))); }
std::string secText(float s) { return s >= 1.0f ? fmt("%.2f s", s) : (s >= 0.01f ? fmt("%.0f ms", s * 1000.0f) : fmt("%.1f ms", s * 1000.0f)); }

std::vector<std::string> sources(const char* internal)
{
    std::vector<std::string> v = { internal, "SC 1", "SC 2", "SC 3", "SC 4" };
    for (const char* k : { "Out", "ADSR", "LFO" })
        for (int b = 1; b <= 4; ++b) v.push_back(std::string(k) + " " + std::to_string(b));
    return v;
}

} // namespace

class QuadBank : public mpc::Plugin
{
public:
    QuadBank() : mpc::Plugin(makeInfo())
    {
        // ---- master ---------------------------------------------------------------------------------------------
        addParam(mpc::floatParam("volume", "Volume", -60.0f, 6.0f, 0.0f, "dB", 1));      // param 0: harmless when nudged
        addParam(mpc::floatParam("sweep", "Sweep", -5.0f, 5.0f, 0.0f, "", 2));          // all eight cutoffs
        addParam(mpc::floatParam("spread", "Spread", -5.0f, 5.0f, 0.0f, "", 2));        // fan the banks apart
        addParam(mpc::floatParam("resonance", "Resonance", -5.0f, 5.0f, 0.0f, "", 1));  // + every RESO
        addParam(mpc::floatParam("drive", "Drive", -5.0f, 5.0f, 0.0f, "", 1));          // + every INPUT
        addParam(mpc::choiceParam("routing", "Routing", { "Parallel", "Stereo 2+2", "Serial 1-4", "Serial L/R", "Twin Chain", "Cascade" }, 0));
        addParam(mpc::floatParam("width", "Width", 0.0f, 200.0f, 100.0f, "%", 0));
        addParam(mpc::floatParam("byp_eff", "Byp<>Eff", 0.0f, 100.0f, 100.0f, "%", 0));
        addParam(mpc::boolParam("effect", "Effect", true));
        addParam(mpc::boolParam("limiter", "Limiter", true));
        addParam(mpc::choiceParam("clk_div", "Clk Div", { "1/1", "1/2", "1/4", "1/8", "1/16", "1/32", "1/4T", "1/8T", "1/16T" }, 4));
        addParam(mpc::floatParam("clk_gate", "Gate", 1.0f, 99.0f, 50.0f, "%", 0));
        addParam(mpc::floatParam("fb_tone", "FB Tone", 0.0f, 10.0f, 5.0f, "", 1));
        addParam(mpc::floatParam("noise", "Noise", 0.0f, 10.0f, 0.0f, "", 1));
        addParam(mpc::choiceParam("fb_path", "FB Path", { "Input", "FM" }, 0));
        addParam(mpc::choiceParam("engine", "Engine", { "Reference", "Hardware" }, 1));
        addParam(mpc::choiceParam("clk_ratio", "Clk Ratio", { "100:1", "50:1" }, 0));
        addParam(mpc::floatParam("clk_feed", "Clk Feed", 0.0f, 10.0f, 3.0f, "", 1));
        addParam(mpc::floatParam("suppress", "Suppress", 0.0f, 10.0f, 4.0f, "", 1));
        addParam(mpc::floatParam("reso1_max", "Reso1 Max", 0.0f, 10.0f, 4.0f, "", 1));
        addParam(mpc::floatParam("reso2_max", "Reso2 Max", 0.0f, 10.0f, 6.0f, "", 1));
        addParam(mpc::floatParam("asym", "Asymmetry", 0.0f, 10.0f, 3.0f, "", 1));
        addParam(mpc::floatParam("headroom", "Headroom", 0.0f, 10.0f, 5.0f, "", 1));
        addParam(mpc::floatParam("drift", "Drift", 0.0f, 10.0f, 2.0f, "", 1));
        addParam(mpc::floatParam("hiss", "Hiss", 0.0f, 10.0f, 2.0f, "", 1));

        // ---- four banks -------------------------------------------------------------------------------------------
        // Init: a four-band filterbank. Every bank is a 24 dB filter (FILTER 2 follows FILTER 1 through HARMONICS 1,
        // in series), LP / BP / BP / HP from low to high, panned across the field.
        const float f1[4] = { 6.2f, 6.8f, 7.4f, 8.0f };
        const float lbh[4] = { -5.0f, 0.0f, 0.0f, 5.0f };
        const float pan[4] = { -60.0f, -20.0f, 20.0f, 60.0f };
        const float lfo[4] = { 2.6f, 3.0f, 3.4f, 3.8f };
        for (int b = 0; b < kBanks; ++b)
        {
            const std::string id = "q" + std::to_string(b + 1) + "_";
            const std::string nm = "B" + std::to_string(b + 1) + " ";
            auto F = [&](const char* i, const char* n, float lo, float hi, float d, const char* unit, int dec) {
                addParam(mpc::floatParam((id + i).c_str(), (nm + n).c_str(), lo, hi, d, unit, dec)); };
            auto C = [&](const char* i, const char* n, std::vector<std::string> ch, int d) {
                addParam(mpc::choiceParam((id + i).c_str(), (nm + n).c_str(), ch, d)); };
            auto T = [&](const char* i, const char* n, bool d) { addParam(mpc::boolParam((id + i).c_str(), (nm + n).c_str(), d)); };
            F("freq1", "Freq 1", 0, 10, f1[b], "", 2);
            F("reso1", "Reso 1", 0, 10, 3, "", 1);
            F("lbh1", "L-B-H 1", -5, 5, lbh[b], "", 1);
            F("corr1", "Corr 1", -5, 5, 0, "", 1);
            F("freq2", "Freq 2", 0, 10, 5, "", 2);
            F("reso2", "Reso 2", 0, 10, 3, "", 1);
            F("lbh2", "L-B-H 2", -5, 5, lbh[b], "", 1);
            F("corr2", "Corr 2", -5, 5, 0, "", 1);
            F("input", "Input", 0, 10, 5, "", 1);
            F("par_ser", "Par<>Ser", 0, 10, 10, "", 1);
            C("harmonics", "Harmonics", { "Free", "1", "1.5", "2", "3", "4", "5", "6", "7", "8", "9", "16" }, 1);
            F("fm", "FM", 0, 10, 0, "", 1);
            F("level", "Level", -60, 6, 0, "dB", 1);
            F("pan", "Pan", -100, 100, pan[b], "%", 0);
            F("am", "AM", 0, 10, 0, "", 1);
            F("feedback", "Feedback", 0, 10, 0, "", 1);
            T("on", "On", true);
            C("hi_eq", "Hi EQ", { "Boost", "Flat", "Cut" }, 1);
            C("sense", "Sense", { "SensiTrg", "Normal", "Limit" }, 1);
            C("track", "Track", { "Off", "Track", "Trk Low" }, 0);
            C("transpose", "Transpose", { "Off", "+Quint", "+Octave" }, 0);
            T("oct", "+1 Oct", false);
            F("adsr_a", "Attack", 0, 10, 1, "", 1);
            F("adsr_d", "Decay", 0, 10, 3, "", 1);
            F("adsr_s", "Sustain", 0, 10, 6, "", 1);
            F("adsr_r", "Release", 0, 10, 3, "", 1);
            F("adsr_f1", "ADSR>F1", -5, 5, 0, "", 1);
            F("adsr_f2", "ADSR>F2", -5, 5, 0, "", 1);
            F("ar_a", "AR Attack", 0, 10, 0, "", 1);
            F("ar_r", "AR Release", 0, 10, 3, "", 1);
            F("lfo_speed", "LFO Speed", 0, 10, lfo[b], "", 2);
            F("lfo_depth", "LFO Depth", -5, 5, 0, "", 1);
            C("lfo_sync", "LFO Sync", { "Free", "4 Bar", "2 Bar", "1 Bar", "1/2", "1/4", "1/8", "1/16", "1/4T", "1/8T", "1/16T" }, 0);
            C("lfo_mode", "LFO Mode", { "Normal", "Saw", "AR Trig" }, 0);
            C("adsr_mode", "ADSR Mode", { "ADSR", "Follow" }, 0);
            C("vca", "VCA", { "Open", "AR Gate" }, 0);
            T("slow", "Slow", true);
            C("clk_trig", "Clk Trig", { "Off", "ADSR", "AR", "Both" }, 0);
            T("man_gate", "Man Gate", false);
            C("adsr_trig", "ADSR Trig", sources("Input"), 0);
            C("ar_trig", "AR Trig", sources("Input"), 0);
            C("fm_in", "FM In", sources("Input"), 0);
            C("am_in", "AM In", sources("Filter 2"), 0);
        }

        // ---- BENT page (GreasyCratez BENT series, REV GC-7): every bend inert while Bend is down ----------------
        addParam(mpc::floatParam("b_clkskew", "Clk Skew", 0.0f, 127.0f, 0.0f, "", 0));   // clock detuned from the cutoff
        addParam(mpc::floatParam("b_touch", "Touch", 0.0f, 127.0f, 0.0f, "", 0));        // body contacts: wobble + hum
        addParam(mpc::floatParam("b_loop", "Loop", 0.0f, 127.0f, 0.0f, "", 0));          // output -> input patch per bank
        addParam(mpc::floatParam("b_chaos", "Chaos", 0.0f, 127.0f, 0.0f, "", 0));        // envelope <-> LFO cross-coupling
        addParam(mpc::floatParam("b_leak", "Leak", 0.0f, 127.0f, 0.0f, "", 0));          // leaky caps: cutoff droop
        addParam(mpc::floatParam("b_xfm", "X-FM", 0.0f, 127.0f, 0.0f, "", 0));           // filter 1 <-> filter 2 audio FM
        addParam(mpc::choiceParam("b_rail", "Rail", { "15V", "9V", "Starve" }, 0));     // starved op-amp supply
        addParam(mpc::boolParam("b_bend", "Bend", false));                                // master: down = stock

        addPrograms();
    }

    void prepare(double sampleRate, int maxBlockSize) override
    {
        (void)maxBlockSize;
        engine_.prepare((float)sampleRate);
        fs_ = (float)sampleRate;
    }

    void reset() override
    {
        engine_.reset();
        for (ScReader& r : readers_) r = ScReader{};
    }

    void process(mpc::ProcessContext& ctx) override
    {
        const int total = ctx.numFrames;
        if (total <= 0 || ctx.numOutputs < 1) return;
        float* outL = ctx.outputs[0];
        float* outR = ctx.numOutputs > 1 ? ctx.outputs[1] : nullptr;
        const float* inL = (ctx.inputs && ctx.numInputs > 0 && ctx.inputs[0]) ? ctx.inputs[0] : nullptr;
        const float* inR = (ctx.inputs && ctx.numInputs > 1 && ctx.inputs[1]) ? ctx.inputs[1] : inL;

        readParams(q_);
        engine_.setParams(q_);

        // which sidechain channels does any jack use?
        bool need[kScChannels] = {};
        for (const BankParams& bp : q_.bank)
            for (int s : { bp.adsrTrig, bp.arTrig, bp.fmIn, bp.amIn })
                if (bp.on && s >= kSrcSc && s < kSrcSc + 4) need[s - kSrcSc] = true;

        TransportInfo tr;
        tr.playing = ctx.transport.valid && ctx.transport.playing;
        tr.ppqValid = ctx.transport.valid && ctx.transport.ppqValid;
        tr.ppq = ctx.transport.ppqPos;
        tr.bpm = (ctx.transport.valid && ctx.transport.tempoValid) ? ctx.transport.bpm : 120.0;

        for (int done = 0; done < total;)
        {
            const int blk = std::min(kMaxHostBlock, total - done);
            for (int c = 0; c < kScChannels; ++c)
                if (need[c]) readers_[c].read(bus_.bus(), c, sc_[c], blk);
            for (int pos = 0; pos < blk; pos += kMaxChunk)
            {
                const int n = std::min(kMaxChunk, blk - pos);
                const int at = done + pos;
                const float* sc[4];
                for (int c = 0; c < kScChannels; ++c) sc[c] = need[c] ? sc_[c] + pos : nullptr;
                if (inL)
                    engine_.process(inL + at, inR + at, outL + at, outR ? outR + at : nullptr, n, sc, tr);
                else
                {
                    float zero[kMaxChunk] = {};
                    engine_.process(zero, zero, outL + at, outR ? outR + at : nullptr, n, sc, tr);
                }
                tr.ppq += (double)n * tr.bpm / 60.0 / (double)fs_;
            }
            done += blk;
        }
    }

    bool formatValue(int index, float v, std::string& out) override
    {
        switch (index)
        {
            case kVolume: out = v <= -59.9f ? "-inf dB" : fmt("%+.1f dB", v); return true;
            case kSweep: case kSpread:
                if (std::fabs(v) < 0.005f) { out = "0"; return true; }
                // Spread: how far the outer banks move (0.01 oct steps, so the host reads it as a knob, not a list)
                out = index == kSpread ? fmt("%+.2f oct", v * kFreqOctaves / 10.0f * 0.3f) : fmt("%+.1f oct", v * kFreqOctaves / 10.0f);
                return true;
            case kResonance: case kDrive: out = std::fabs(v) < 0.05f ? "0" : fmt("%+.1f", v); return true;
            case kBClkSkew:
            {
                if (v < 0.5f) { out = "Off"; return true; }
                const float r = (getInt(kClkRatio) == 1 ? 50.0f : 100.0f) * fastExp2(-4.0f * std::fmin(v, 127.0f) / 127.0f);
                out = fmt(r >= 10.0f ? "%.0f:1" : "%.1f:1", r);
                return true;
            }
            case kBTouch: case kBLoop: case kBChaos: case kBLeak: case kBXfm:
                out = v < 0.5f ? "Off" : fmt("%.0f %%", v * 100.0f / 127.0f); return true;
            default: break;
        }
        if (index < kBankBase || index >= kBentBase) return false;
        const int b = (index - kBankBase) / kPerBank;
        const int o = (index - kBankBase) % kPerBank;
        const bool slow = getBool(bank(b, bSlow));
        const float sm = speedMul(slow ? 63.0f : kSlowOffCc);
        const bool follow = getInt(bank(b, bAdsrMode)) == 1;
        switch (o)
        {
            case bFreq1: case bFreq2: out = hzText(freqKnobToHz(v)); return true;
            case bInput: { const float g = inputKnobToGain(v); out = g <= 1e-4f ? "-inf dB" : fmt("%+.1f dB", 20.0f * std::log10(g)); return true; }
            case bLevel: out = v <= -59.9f ? "-inf dB" : fmt("%+.1f dB", v); return true;
            case bPan: out = std::fabs(v) < 0.5f ? "C" : fmt(v < 0 ? "L%.0f" : "R%.0f", std::fabs(v)); return true;
            case bLbh1: case bLbh2:
                if (v <= -4.95f) out = "LP"; else if (v >= 4.95f) out = "HP"; else if (std::fabs(v) < 0.05f) out = "BP";
                else if (v < 0.0f) out = fmt("L%.0f ", -v * 20.0f) + fmt("B%.0f", 100.0f + v * 20.0f);
                else out = fmt("B%.0f ", 100.0f - v * 20.0f) + fmt("H%.0f", v * 20.0f);
                return true;
            case bCorr1: case bCorr2:
                if (std::fabs(v) < 0.05f) out = "0"; else if (v < 0.0f) out = fmt("-B %.0f%%", -v * 20.0f); else out = fmt("-B+LH %.0f%%", v * 20.0f);
                return true;
            case bA: case bD: case bR:
                if (follow)
                {
                    if (o == bD) { out = "--"; return true; }
                    const float k = std::fmax(0.0f, v) / 10.0f;
                    out = secText(o == bA ? 0.0005f + 2.0f * std::pow(k, 2.5f) : 0.005f + 4.0f * std::pow(k, 2.5f));
                    return true;
                }
                out = secText(std::fmax(0.0002f, adsrTimeSec(v) * sm)); return true;
            case bS: if (follow) { out = fmt("Sens %.1f", v); return true; } return false;
            case bArA: case bArR: out = secText(std::fmax(0.0002f, arTimeSec(v) * sm)); return true;
            case bLfoSpeed: out = hzText(lfoKnobToHz(v)); return true;
            case bLfoDepth: if (std::fabs(v) < 0.05f) out = "0"; else out = fmt(v < 0 ? "%.1f F1inv" : "+%.1f", v); return true;
            default: return false;
        }
    }

private:
    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo info;
        info.name = "QuadBank";
        info.vendor = "GreasyCratez";                 // must match plugin.json "manufacturer"
        info.uniqueId = MPC_FOURCC('Q', 'B', 'k', '4');
        info.version = 1001;                      // 0.1.1: knobs in the hardware's shape and colours
        info.isInstrument = false;
        info.numInputs = 2;
        info.numOutputs = 2;
        info.tailSamples = 0;                     // self-oscillation can ring forever
        return info;
    }

    void readParams(QuadParams& q) const
    {
        q.volumeDb = get(kVolume); q.sweep = get(kSweep); q.spread = get(kSpread); q.reso = get(kResonance);
        q.drive = get(kDrive); q.routing = getInt(kRouting); q.width = get(kWidth); q.mix = get(kMix);
        q.effect = getBool(kEffect); q.limiter = getBool(kLimiter);
        for (int b = 0; b < kBanks; ++b)
        {
            BankParams& bp = q.bank[b];
            Params& p = bp.p;
            auto g = [&](int o) { return get(bank(b, o)); };
            auto gi = [&](int o) { return getInt(bank(b, o)); };
            auto gb = [&](int o) { return getBool(bank(b, o)); };
            p.freq[0] = g(bFreq1); p.reso[0] = g(bReso1); p.lbh[0] = g(bLbh1); p.corr[0] = g(bCorr1);
            p.freq[1] = g(bFreq2); p.reso[1] = g(bReso2); p.lbh[1] = g(bLbh2); p.corr[1] = g(bCorr2);
            p.input = g(bInput); p.parSer = g(bParSer); p.harmonics = gi(bHarmonics); p.fm = g(bFm);
            bp.levelDb = g(bLevel); bp.pan = g(bPan); p.am = g(bAm); p.feedback = g(bFeedback);
            bp.on = gb(bOn); p.hiEq = gi(bHiEq); p.sense = gi(bSense); p.track = gi(bTrack); p.transpose = gi(bTranspose);
            bp.oct = gb(bOct);
            p.adsrA = g(bA); p.adsrD = g(bD); p.adsrS = g(bS); p.adsrR = g(bR);
            p.adsrDepth[0] = g(bAd1); p.adsrDepth[1] = g(bAd2); p.arA = g(bArA); p.arR = g(bArR);
            p.lfoSpeed = g(bLfoSpeed); p.lfoDepth = g(bLfoDepth); p.lfoSync = gi(bLfoSync); p.lfoMode = gi(bLfoMode);
            p.adsrMode = gi(bAdsrMode); p.vcaMode = gi(bVca);
            p.adsrSpeed = p.arSpeed = gb(bSlow) ? 63.0f : kSlowOffCc;
            p.clkTrig = gi(bClkTrig); p.manGate = gb(bManGate);
            bp.adsrTrig = gi(bAdsrTrig); bp.arTrig = gi(bArTrig); bp.fmIn = gi(bFmIn); bp.amIn = gi(bAmIn);
            // shared by the four banks (one clock, one noise source, one calibration)
            p.clkDiv = getInt(kClkDiv); p.clkGate = get(kClkGate);
            p.fbTone = get(kFbTone); p.noise = get(kNoise); p.fbPath = getInt(kFbPath);
            p.engine = getInt(kEngine); p.clkRatio = getInt(kClkRatio); p.clkFeed = get(kClkFeed); p.suppress = get(kSuppress);
            p.trim[0] = p.trim[1] = 0.0f;
            p.resoMax[0] = get(kResoMax1); p.resoMax[1] = get(kResoMax2);
            p.asym = get(kAsym); p.headroom = get(kHeadroom); p.drift = get(kDrift); p.hiss = get(kHiss);
            p.bClkSkew = get(kBClkSkew); p.bTouch = get(kBTouch); p.bLoop = get(kBLoop); p.bChaos = get(kBChaos);
            p.bLeak = get(kBLeak); p.bXfm = get(kBXfm); p.bRail = getInt(kBRail); p.bend = getBool(kBend);
        }
    }

    // Factory programs: each starts from the Init (the four-band filterbank) and changes only what the sound needs.
    // They show what four banks can do that two cannot: formants, 96 dB, stereo pairs, cross-patching, multi-band
    // triggers, self-oscillating voices.
    void addPrograms()
    {
        std::vector<float> def((size_t)numParams());
        for (int i = 0; i < numParams(); ++i) def[(size_t)i] = param(i).def;
        auto prog = [&](const char* name, std::initializer_list<std::pair<int, float>> changes) {
            std::vector<float> v = def;
            for (const auto& c : changes) v[(size_t)c.first] = c.second;
            addProgram(name, v);
        };
        auto all = [](int off, float v0, float v1, float v2, float v3) {
            return std::vector<std::pair<int, float>>{ { bank(0, off), v0 }, { bank(1, off), v1 }, { bank(2, off), v2 }, { bank(3, off), v3 } };
        };
        auto progv = [&](const char* name, std::vector<std::vector<std::pair<int, float>>> groups) {
            std::vector<float> v = def;
            for (const auto& gr : groups) for (const auto& c : gr) v[(size_t)c.first] = c.second;
            addProgram(name, v);
        };
        prog("Init 4-Band", {});
        // vowel formants: four resonant bandpasses (about 300 Hz / 870 Hz / 2.2 kHz / 3.3 kHz), a slow spread wobble
        progv("Formant Choir", { all(bLbh1, 0, 0, 0, 0), all(bLbh2, 0, 0, 0, 0), all(bFreq1, 6.15f, 7.15f, 8.05f, 8.45f),
                                 all(bReso1, 6.5f, 6.5f, 6, 6), all(bReso2, 6, 6, 5.5f, 5.5f), all(bLevel, 0, -2, -4, -6),
                                 all(bLfoDepth, 0.6f, -0.5f, 0.5f, -0.4f), all(bLfoSpeed, 1.2f, 1.5f, 1.8f, 2.1f),
                                 { { kVolume, -8.5f }, { kDrive, 1 } } });
        // the four banks in series: 96 dB/oct of lowpass, one sweep knob
        progv("96dB Wall", { all(bLbh1, -5, -5, -5, -5), all(bLbh2, -5, -5, -5, -5), all(bFreq1, 7, 7, 7, 7),
                             all(bReso1, 4, 3.5f, 3, 4.5f), all(bPan, 0, 0, 0, 0),
                             { { kRouting, kSerial4 }, { kSweep, -0.5f }, { kDrive, 0.5f }, { kVolume, -14.5f } } });
        // L and R each through two notch banks with LFOs at different speeds
        progv("Stereo Phaser", { all(bLbh1, -5, 5, -5, 5), all(bLbh2, -5, 5, -5, 5), all(bCorr1, 5, 5, 5, 5), all(bCorr2, 5, 5, 5, 5),
                                 all(bHarmonics, 3, 3, 3, 3), all(bFreq1, 6.6f, 7.4f, 6.8f, 7.6f), all(bReso1, 4, 4, 4, 4),
                                 all(bLfoSpeed, 1.4f, 1.9f, 1.6f, 2.2f), all(bLfoDepth, 2, 2, 2, 2), all(bPan, -100, -100, 100, 100),
                                 { { kRouting, kSerialLR }, { kVolume, -10.5f } } });
        // every bank's AR opens on its own clock division: a four-band rhythmic gate
        progv("Band Gate Groove", { all(bVca, 1, 1, 1, 1), all(bClkTrig, 2, 2, 2, 2), all(bArA, 0.2f, 0.4f, 0.2f, 0.6f),
                                    all(bArR, 2.2f, 1.6f, 1.2f, 2.6f), all(bReso1, 5, 6, 6, 5),
                                    all(bArTrig, kSrcLfo + 1, kSrcLfo + 2, kSrcLfo + 3, kSrcLfo + 0),
                                    all(bLfoSpeed, 3.2f, 3.6f, 4.0f, 2.8f), all(bLfoMode, 1, 1, 1, 1),
                                    { { kClkGate, 30 } } });
        // cross-patched: each bank's FM comes from the next bank's output, AM from another bank's LFO
        progv("Cross Patch Chaos", { all(bFmIn, kSrcOut + 1, kSrcOut + 2, kSrcOut + 3, kSrcOut + 0), all(bFm, 3.5f, 3, 4, 2.5f),
                                     all(bAmIn, kSrcLfo + 3, kSrcLfo + 0, kSrcLfo + 1, kSrcLfo + 2), all(bAm, 4, 4, 4, 4),
                                     all(bReso1, 6.5f, 7, 6.5f, 7), all(bLfoSpeed, 2.4f, 3.1f, 3.7f, 4.4f),
                                     { { kVolume, -6 }, { kSpread, 2 } } });
        // two 48 dB acid chains side by side, one on each side, their envelopes at different speeds
        progv("Twin Acid", { all(bLbh1, -5, -5, -5, -5), all(bLbh2, -5, -5, -5, -5), all(bFreq1, 5.6f, 5.9f, 6.1f, 6.4f),
                             all(bReso1, 7.5f, 6, 7.5f, 6), all(bAd1, 3.5f, 2.5f, 3, 2), all(bA, 0.2f, 0.2f, 0.2f, 0.2f),
                             all(bD, 2.5f, 2.5f, 1.8f, 1.8f), all(bS, 1.5f, 1.5f, 1, 1), all(bPan, -100, -100, 100, 100),
                             { { kRouting, kTwinChain }, { kDrive, 1.5f }, { kVolume, -16 } } });
        // a cascade of rising highpass stages, every tap mixed: a bright shimmering staircase
        progv("Cascade Shimmer", { all(bLbh1, 5, 5, 5, 5), all(bLbh2, 0, 0, 0, 0), all(bFreq1, 6.8f, 7.4f, 8, 8.6f),
                                   all(bReso1, 5, 5.5f, 6, 6.5f), all(bLfoDepth, 0.8f, 0.8f, 0.8f, 0.8f),
                                   all(bLfoSpeed, 1.0f, 1.3f, 1.7f, 2.2f), all(bLevel, 0, -2, -3, -4),
                                   { { kRouting, kCascade }, { kVolume, 6 } } });
        // DualBank SC Send on the kick: four bands pump at four release times
        progv("Kick Pump SC1", { all(bVca, 1, 1, 1, 1), all(bArTrig, kSrcSc, kSrcSc, kSrcSc, kSrcSc),
                                 all(bArA, 3.4f, 3.0f, 2.6f, 2.2f), all(bArR, 0, 0, 0, 0) });
        // four self-oscillating banks tuned to a chord, struck by the clock: an instrument made of filters
        progv("Self-Osc Bells", { all(bReso1, 10, 10, 10, 10), all(bReso2, 10, 10, 10, 10), all(bFreq1, 6.6f, 6.98f, 7.25f, 7.6f),
                                  all(bLbh1, 0, 0, 0, 0), all(bLbh2, 0, 0, 0, 0), all(bInput, 0, 0, 0, 0),
                                  all(bVca, 1, 1, 1, 1), all(bClkTrig, 3, 3, 3, 3), all(bArR, 2.2f, 2.6f, 3.0f, 3.4f),
                                  all(bAdsrTrig, 0, kSrcLfo + 0, kSrcLfo + 1, kSrcLfo + 2), all(bArTrig, 0, kSrcAdsr + 0, kSrcAdsr + 1, kSrcAdsr + 2),
                                  all(bLfoSpeed, 3.4f, 3.8f, 4.2f, 2.9f), all(bLfoMode, 1, 1, 1, 1),
                                  { { kNoise, 1.5f }, { kVolume, -17.5f }, { kClkDiv, 3 }, { kClkGate, 15 } } });
        // BENT (REV GC-7): the box after a circuit bender got to it
        progv("Bent: Octopus Ink", { { { kBend, 1 }, { kBTouch, 80 }, { kBXfm, 55 }, { kBLeak, 40 } },
                                     all(bReso1, 7, 7, 6.5f, 6.5f), all(bLbh1, 0, 0, 0, 0), { { kVolume, -4 } } });
        progv("Bent: Eight-Arm Clock", { { { kBend, 1 }, { kBClkSkew, 100 }, { kClkFeed, 6 }, { kRouting, kSerial4 } },
                                         all(bFreq1, 5.6f, 5.8f, 6.0f, 6.2f), all(bReso1, 5, 5, 5, 5), all(bPan, 0, 0, 0, 0), { { kVolume, -4.5f } } });
        progv("Bent: Deep Sea Scream", { { { kBend, 1 }, { kBLoop, 95 }, { kBRail, 1 }, { kBChaos, 60 }, { kVolume, -14 } },
                                         all(bReso1, 6.5f, 7, 7, 6.5f), all(bLfoDepth, 1.5f, -1.5f, 1.5f, -1.5f) });
        progv("Bent: Dying Battery", { { { kBend, 1 }, { kBRail, 2 }, { kBLeak, 70 }, { kBTouch, 30 }, { kDrive, 2 }, { kVolume, -4 } } });
    }

    QuadEngine engine_;
    QuadParams q_;
    ScBus bus_;
    ScReader readers_[kScChannels];
    float sc_[kScChannels][kMaxHostBlock] = {};
    float fs_ = 44100.0f;
};

MPC_PLUGIN_ENTRY(QuadBank)
