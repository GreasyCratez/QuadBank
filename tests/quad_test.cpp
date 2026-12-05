// Offline validation of the QuadBank engine (src/quad_engine.h over src/dualbank_engine.h). Native build, no MPC:
//   python tools/run_tests.py      (zig c++ -O2, the same compiler as the device build)
// Every check prints PASS/FAIL with the measured number; the exit code is the number of failures.
#include "quad_engine.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <vector>

using namespace dualbank;
using namespace quadbank;

static int g_fail = 0, g_pass = 0;
static void check(bool ok, const char* name, const char* fmt, double v)
{
    char buf[160];
    std::snprintf(buf, sizeof buf, fmt, v);
    std::printf("%s  %-50s %s\n", ok ? "PASS" : "FAIL", name, buf);
    (ok ? g_pass : g_fail)++;
}

constexpr float FS = 44100.0f;
static float knobForHz(float hz) { return std::log2(hz / kFloorHz) / (kFreqOctaves / 10.0f); }

// The plugin's Init: four 24 dB banks (HARMONICS 1, serial), LP / BP / BP / HP, panned across.
static QuadParams initParams()
{
    QuadParams q;
    const float f1[4] = { 6.2f, 6.8f, 7.4f, 8.0f }, lbh[4] = { -5, 0, 0, 5 }, pan[4] = { -60, -20, 20, 60 };
    for (int b = 0; b < kBanks; ++b)
    {
        BankParams& bp = q.bank[b];
        bp.p.freq[0] = f1[b]; bp.p.freq[1] = 5.0f; bp.p.lbh[0] = bp.p.lbh[1] = lbh[b];
        bp.p.parSer = 10.0f; bp.p.harmonics = 1; bp.pan = pan[b];
    }
    return q;
}
// No colour: Reference engine, no drive asymmetry, no noise or drift, so filters can be measured.
static QuadParams cleanParams()
{
    QuadParams q = initParams();
    for (BankParams& bp : q.bank)
    {
        Params& p = bp.p;
        p.engine = 0; p.asym = 0.0f; p.hiss = 0.0f; p.drift = 0.0f; p.noise = 0.0f;
        p.reso[0] = p.reso[1] = 0.0f; p.lbh[0] = p.lbh[1] = -5.0f;
        p.freq[0] = knobForHz(200.0f);
        bp.pan = 0.0f;
    }
    q.limiter = false;
    return q;
}

using Gen = std::function<void(int frame, float& l, float& r)>;
struct Render { std::vector<float> l, r; };

static Render render(const QuadParams& q, float seconds, Gen gen, std::function<void(int, float*[4])> scGen = nullptr,
                     bool inPlace = false, int chunkVar = 0)
{
    std::unique_ptr<QuadEngine> ep(new QuadEngine);   // big (four engines): on the heap, fresh for every render
    QuadEngine& e = *ep;
    e.prepare(FS);
    e.setParams(q);
    const int N = (int)(seconds * FS);
    Render out; out.l.resize((size_t)N); out.r.resize((size_t)N);
    float inL[kMaxChunk], inR[kMaxChunk], scb[4][kMaxChunk];
    TransportInfo t; t.playing = true; t.ppqValid = true; t.bpm = 120.0;
    int k = 0;
    for (int pos = 0; pos < N;)
    {
        int n = std::min(kMaxChunk, N - pos);
        if (chunkVar) { n = std::min(n, 1 + (k * 37) % kMaxChunk); ++k; }
        for (int i = 0; i < n; ++i) gen(pos + i, inL[i], inR[i]);
        const float* sc[4] = { nullptr, nullptr, nullptr, nullptr };
        if (scGen)
        {
            float* w[4] = { scb[0], scb[1], scb[2], scb[3] };
            for (int c = 0; c < 4; ++c) for (int i = 0; i < n; ++i) scb[c][i] = 0.0f;
            scGen(pos, w);
            for (int c = 0; c < 4; ++c) sc[c] = scb[c];
        }
        if (inPlace)
        {
            e.process(inL, inR, inL, inR, n, sc, t);
            std::memcpy(out.l.data() + pos, inL, sizeof(float) * (size_t)n);
            std::memcpy(out.r.data() + pos, inR, sizeof(float) * (size_t)n);
        }
        else e.process(inL, inR, out.l.data() + pos, out.r.data() + pos, n, sc, t);
        t.ppq += (double)n * t.bpm / 60.0 / FS;
        pos += n;
    }
    return out;
}
static double rms(const std::vector<float>& x, size_t from, size_t to = 0)
{
    if (!to || to > x.size()) to = x.size();
    double s = 0; size_t n = 0;
    for (size_t i = from; i < to; ++i) { s += (double)x[i] * x[i]; ++n; }
    return n ? std::sqrt(s / (double)n) : 0.0;
}
static double db(double x) { return 20.0 * std::log10(x + 1e-30); }
static double goertzel(const std::vector<float>& x, size_t from, double hz)
{
    const double w = 2.0 * M_PI * hz / FS, c = 2.0 * std::cos(w);
    double s1 = 0, s2 = 0;
    for (size_t i = from; i < x.size(); ++i) { const double s0 = x[i] + c * s1 - s2; s2 = s1; s1 = s0; }
    const double n = (double)(x.size() - from);
    return std::sqrt(std::max(0.0, s1 * s1 + s2 * s2 - c * s1 * s2)) * 2.0 / n;
}
static double gainDb(const QuadParams& q, float hz)
{
    const float amp = 0.05f;
    Render r = render(q, 1.0f, [&](int i, float& l, float& rr) { l = rr = amp * (float)std::sin(2.0 * M_PI * hz * i / FS); });
    return db(goertzel(r.l, (size_t)(0.5f * FS), hz) / amp);
}
static Gen noiseGen(float amp, uint32_t seed = 1)
{
    auto s = std::make_shared<uint32_t>(seed);
    return [s, amp](int, float& l, float& r) {
        uint32_t& v = *s;
        v ^= v << 13; v ^= v >> 17; v ^= v << 5;
        l = amp * ((float)(int32_t)v / 2147483648.0f);
        v ^= v << 13; v ^= v >> 17; v ^= v << 5;
        r = amp * ((float)(int32_t)v / 2147483648.0f);
    };
}
static Gen sineGen(float hz, float amp) { return [=](int i, float& l, float& r) { l = r = amp * (float)std::sin(2.0 * M_PI * hz * i / FS); }; }

int main()
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::printf("QuadBank engine tests\n\n");

    // 1. one bank = 24 dB (HARMONICS 1 + serial); four banks in series = four times the slope
    {
        QuadParams one = cleanParams();
        one.routing = kSerial4;
        for (int b = 1; b < 4; ++b) one.bank[b].on = false;     // banks 2-4 are wires
        QuadParams four = cleanParams();
        four.routing = kSerial4;
        const double s1 = gainDb(one, 400.0f) - gainDb(one, 800.0f);
        const double s4 = gainDb(four, 400.0f) - gainDb(four, 800.0f);
        check(s1 > 19.0 && s1 < 27.0, "one bank: lowpass slope 400 -> 800 Hz", "%.1f dB/oct", s1);
        check(s4 > 3.5 * s1 && s4 < 4.4 * s1, "Serial 1-4: four times the slope (96 dB class)", "%.1f dB/oct", s4);
        const double pass = gainDb(four, 40.0f);
        check(std::fabs(pass) < 1.5, "Serial 1-4: passband (40 Hz) at unity", "%+.2f dB", pass);
    }

    // 2. banks switched off: wires in a chain, silent in the mix
    {
        QuadParams q = cleanParams();
        q.routing = kSerial4;
        for (BankParams& bp : q.bank) bp.on = false;
        Gen g = noiseGen(0.3f);
        Render r = render(q, 0.5f, g);
        Gen g2 = noiseGen(0.3f);
        double maxd = 0.0;
        for (size_t i = 0; i < r.l.size(); ++i) { float a, b2; g2((int)i, a, b2); maxd = std::max(maxd, (double)std::fabs(r.l[i] - 0.5f * (a + b2))); }
        check(maxd < 1e-5, "Serial 1-4, all banks off: a wire (mono in = out)", "max diff %.2e", maxd);
        q.routing = kParallel;
        Render r2 = render(q, 0.5f, noiseGen(0.3f));
        check(rms(r2.l, 0) < 1e-9 && rms(r2.r, 0) < 1e-9, "Parallel, all banks off: silent", "rms %.2e", rms(r2.l, 0));
    }

    // 3. Stereo 2+2: left input only reaches banks 1-2 (panned left)
    {
        QuadParams q = initParams();
        q.routing = kStereo22;
        q.bank[0].pan = q.bank[1].pan = -100.0f; q.bank[2].pan = q.bank[3].pan = 100.0f;
        for (BankParams& bp : q.bank) { bp.p.hiss = 0.0f; bp.p.noise = 0.0f; }
        Render r = render(q, 0.5f, [](int i, float& l, float& rr) { l = 0.3f * (float)std::sin(2.0 * M_PI * 300.0 * i / FS); rr = 0.0f; });
        const double sep = db(rms(r.r, 4410) / (rms(r.l, 4410) + 1e-30));
        check(sep < -60.0, "Stereo 2+2: left in stays left", "R/L %.1f dB", sep);
    }

    // 4. BENT: with Bend down every bend knob is ignored, bit for bit
    {
        QuadParams a = initParams(), b = initParams();
        for (BankParams& bp : b.bank)
        {
            Params& p = bp.p;
            p.bClkSkew = 127; p.bTouch = 127; p.bLoop = 127; p.bChaos = 127; p.bLeak = 127; p.bXfm = 127; p.bRail = 2; p.bend = false;
        }
        Render ra = render(a, 1.0f, noiseGen(0.4f, 7)), rb = render(b, 1.0f, noiseGen(0.4f, 7));
        bool same = ra.l == rb.l && ra.r == rb.r;
        check(same, "Bend down: bends ignored (bit-identical)", "%.0f", same ? 1.0 : 0.0);
        for (BankParams& bp : b.bank) bp.p.bend = true;
        Render rc = render(b, 1.0f, noiseGen(0.4f, 7));
        double d = 0.0;
        for (size_t i = 0; i < rc.l.size(); ++i) d += std::fabs(rc.l[i] - ra.l[i]);
        check(d > 1.0, "Bend up: the bends change the sound", "sum |diff| %.1f", d);
        double pk = 0.0;
        bool fin = true;
        for (float v : rc.l) { pk = std::max(pk, (double)std::fabs(v)); fin = fin && std::isfinite(v); }
        check(fin && pk <= 1.0, "Bend up, every bend at max: finite, <= 0 dBFS", "peak %.3f", pk);
    }

    // 5. patch bay: bank 1's FM from bank 2's LFO moves bank 1; bank 2's AR gate opened by bank 1's LFO
    {
        QuadParams a = initParams();
        a.routing = kParallel;
        for (BankParams& bp : a.bank) { bp.p.reso[0] = 6.0f; bp.p.hiss = 0.0f; }
        QuadParams b = a;
        b.bank[0].fmIn = kSrcLfo + 1; b.bank[0].p.fm = 6.0f;
        b.bank[1].p.lfoSpeed = 2.0f;
        Render ra = render(a, 2.0f, noiseGen(0.3f, 3)), rb = render(b, 2.0f, noiseGen(0.3f, 3));
        double d = 0.0, s = 0.0;
        for (size_t i = 0; i < ra.l.size(); ++i) { d += std::fabs(rb.l[i] - ra.l[i]); s += std::fabs(ra.l[i]); }
        check(d / s > 0.1, "FM IN = LFO 2 modulates bank 1", "%.0f %% of the signal", 100.0 * d / s);

        QuadParams g = initParams();
        g.routing = kSerial4;                               // bank 4 is the output; bank 1-3 wires
        for (int k = 0; k < 3; ++k) g.bank[k].on = false;
        g.bank[0].on = true;                                // bank 1 runs (its LFO is the source), its output feeds 2
        g.bank[0].p.lbh[0] = g.bank[0].p.lbh[1] = 0.0f; g.bank[0].p.freq[0] = knobForHz(440.0f); g.bank[0].p.reso[0] = 0.0f;
        g.bank[0].p.lfoSpeed = 2.9f;                        // about 1 Hz
        g.bank[3].p.vcaMode = 1; g.bank[3].arTrig = kSrcLfo + 0; g.bank[3].p.arA = 0.0f; g.bank[3].p.arR = 0.5f;
        g.bank[3].p.lbh[0] = g.bank[3].p.lbh[1] = 0.0f; g.bank[3].p.freq[0] = knobForHz(440.0f); g.bank[3].p.reso[0] = 0.0f;
        Render rg = render(g, 3.0f, sineGen(440.0f, 0.3f));
        double lo = 1e9, hi = 0.0;
        for (size_t w = 4410; w + 2205 <= rg.l.size(); w += 2205) { const double v = rms(rg.l, w, w + 2205); lo = std::min(lo, v); hi = std::max(hi, v); }
        check(hi > 0.02 && lo < hi * 0.05, "TRIG AR = LFO 1 gates bank 4's VCA", "open/closed %.1f dB", db(hi / (lo + 1e-12)));
    }

    // 6. sidechain: AR TRIG = SC 1 opens the VCA only on the kicks
    {
        QuadParams q = initParams();
        for (BankParams& bp : q.bank) { bp.p.vcaMode = 1; bp.arTrig = kSrcSc; bp.p.arA = 0.0f; bp.p.arR = 1.0f; bp.p.hiss = 0.0f; }
        Render r = render(q, 2.0f, sineGen(300.0f, 0.3f), [](int pos, float* w[4]) {
            for (int i = 0; i < kMaxChunk; ++i) { const int f = pos + i; w[0][i] = (f % 22050) < 600 ? 0.8f : 0.0f; } });
        const double on = rms(r.l, 100, 1500), off = rms(r.l, 16000, 21000);
        check(on > 0.01 && off < on * 0.1, "AR TRIG = SC 1: gated by the sidechain", "%.1f dB", db(on / (off + 1e-12)));
    }

    // 7. in place, odd chunk sizes
    {
        QuadParams q = initParams();
        Render a = render(q, 0.5f, noiseGen(0.3f, 9));
        Render b = render(q, 0.5f, noiseGen(0.3f, 9), nullptr, true);
        check(a.l == b.l && a.r == b.r, "in-place processing = separate buffers", "%.0f", (a.l == b.l) ? 1.0 : 0.0);
        Render c = render(q, 0.5f, noiseGen(0.3f, 9), nullptr, false, 1);
        bool fin = true;
        for (float v : c.l) fin = fin && std::isfinite(v);
        check(fin, "chunks of 1..64 frames: finite", "%.0f", fin ? 1.0 : 0.0);
    }

    // 8. every routing with the Init and with drive: finite and bounded by the limiter
    for (int m = 0; m < kNumRoutings; ++m)
    {
        QuadParams q = initParams();
        q.routing = m; q.drive = 5.0f; q.reso = 5.0f;
        Render r = render(q, 1.0f, noiseGen(0.8f, 11 + (uint32_t)m));
        double pk = 0.0; bool fin = true;
        for (size_t i = 0; i < r.l.size(); ++i) { pk = std::max(pk, (double)std::max(std::fabs(r.l[i]), std::fabs(r.r[i]))); fin = fin && std::isfinite(r.l[i]) && std::isfinite(r.r[i]); }
        char nm[64]; std::snprintf(nm, sizeof nm, "routing %d at full drive + resonance: bounded", m);
        check(fin && pk <= 1.0 && pk > 0.01, nm, "peak %.3f", pk);
    }

    // 9. fuzz: random settings every 50 ms for 30 s, random cross-patching included
    {
        static QuadEngine e;
        e.prepare(FS);
        uint32_t s = 12345;
        auto rnd = [&]() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (float)(s % 100000) / 100000.0f; };
        float in[kMaxChunk], ol[kMaxChunk], orr[kMaxChunk], scb[kMaxChunk];
        TransportInfo t; t.playing = true; t.ppqValid = true;
        double pk = 0.0; bool fin = true;
        const int N = (int)(30 * FS);
        QuadParams q;
        for (int pos = 0; pos < N; pos += kMaxChunk)
        {
            if (pos % 2205 < kMaxChunk)
            {
                q = initParams();
                q.routing = (int)(rnd() * 6); q.sweep = rnd() * 10 - 5; q.spread = rnd() * 10 - 5; q.reso = rnd() * 10 - 5;
                q.drive = rnd() * 10 - 5; q.width = rnd() * 200; q.limiter = true;
                for (BankParams& bp : q.bank)
                {
                    Params& p = bp.p;
                    p.freq[0] = rnd() * 10; p.freq[1] = rnd() * 10; p.reso[0] = rnd() * 10; p.reso[1] = rnd() * 10;
                    p.lbh[0] = rnd() * 10 - 5; p.corr[0] = rnd() * 10 - 5; p.parSer = rnd() * 10; p.harmonics = (int)(rnd() * 12);
                    p.input = rnd() * 10; p.fm = rnd() * 10; p.am = rnd() * 10; p.feedback = rnd() * 10;
                    p.lfoSpeed = rnd() * 10; p.lfoDepth = rnd() * 10 - 5; p.adsrDepth[0] = rnd() * 10 - 5;
                    p.vcaMode = rnd() < 0.3f; p.track = (int)(rnd() * 3); p.engine = rnd() < 0.5f;
                    p.bend = rnd() < 0.3f; p.bXfm = rnd() * 127; p.bLoop = rnd() * 127; p.bRail = (int)(rnd() * 3);
                    bp.on = rnd() < 0.85f; bp.oct = rnd() < 0.2f; bp.levelDb = rnd() * 66 - 60; bp.pan = rnd() * 200 - 100;
                    bp.fmIn = (int)(rnd() * kNumSources); bp.amIn = (int)(rnd() * kNumSources);
                    bp.adsrTrig = (int)(rnd() * kNumSources); bp.arTrig = (int)(rnd() * kNumSources);
                }
                e.setParams(q);
            }
            for (int i = 0; i < kMaxChunk; ++i) { in[i] = 0.7f * (rnd() * 2 - 1); scb[i] = (pos / 64) % 300 < 20 ? 0.9f : 0.0f; }
            const float* sc[4] = { scb, nullptr, scb, nullptr };
            e.process(in, in, ol, orr, kMaxChunk, sc, t);
            for (int i = 0; i < kMaxChunk; ++i) { pk = std::max(pk, (double)std::max(std::fabs(ol[i]), std::fabs(orr[i]))); fin = fin && std::isfinite(ol[i]) && std::isfinite(orr[i]); }
            t.ppq += kMaxChunk * 2.0 / FS;
        }
        check(fin && pk <= 1.0, "fuzz 30 s (random settings + patching): finite, <= 0 dBFS", "peak %.3f", pk);
    }

    // 10. CPU: 20 s stereo, four banks, Hardware engine, FM + LFO + cross-patching
    {
        QuadParams q = initParams();
        for (BankParams& bp : q.bank) { bp.p.fm = 3.0f; bp.p.lfoDepth = 1.0f; bp.fmIn = kSrcLfo + 0; bp.p.engine = 1; }
        auto t0 = std::chrono::steady_clock::now();
        Render r = render(q, 20.0f, noiseGen(0.3f, 5));
        const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        std::printf("INFO  CPU: 20 s, four banks, Hardware engine, FM from an LFO: %.3f s (%.0fx real time on this machine)\n",
                    sec, 20.0 / sec);
        for (BankParams& bp : q.bank) bp.p.engine = 0;
        t0 = std::chrono::steady_clock::now();
        render(q, 20.0f, noiseGen(0.3f, 5));
        const double sec2 = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        std::printf("INFO  CPU: same, Reference engine: %.3f s (%.0fx real time)\n", sec2, 20.0 / sec2);
        (void)r;
    }

    std::printf("\n%d passed, %d failed\n", g_pass, g_fail);
    return g_fail;
}
