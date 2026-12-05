// DualBank 2: small, allocation-free DSP helpers shared by the engine, the plugins and the tests.
// Everything here is real-time safe and cheap enough to run per sample on a Cortex-A17.
#pragma once
#include <cmath>
#include <cstdint>

namespace dualbank {

constexpr float kPi = 3.14159265358979f;

inline float clampf(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }

// 2^x, about 0.2 cent error, no libm call. Used for every exponential frequency CV.
inline float fastExp2(float x)
{
    x = clampf(x, -60.0f, 60.0f);
    const float fi = std::floor(x);
    const float f = x - fi;
    const float p = 1.0f + f * (0.69314718f + f * (0.24022651f + f * (0.05550411f + f * (0.00961813f + f * 0.00133336f))));
    union { uint32_t u; float v; } b;
    b.u = (uint32_t)((int32_t)fi + 127) << 23;
    return p * b.v;
}

// tan(x) for 0 <= x <= 1.40 (cutoffs up to 0.445 * fs), 5th-order Pade: < 1e-4 relative error over that range.
inline float tanPade(float x)
{
    x = clampf(x, 0.0f, 1.40f);
    const float x2 = x * x, x4 = x2 * x2;
    return x * (945.0f - 105.0f * x2 + x4) / (945.0f - 420.0f * x2 + 15.0f * x4);
}

// tanh-like soft clip: exact slope 1 at 0, reaches +-1 at +-3 and stays there.
inline float softTanh(float x)
{
    if (x > 3.0f) return 1.0f;
    if (x < -3.0f) return -1.0f;
    const float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

// Op-amp rail model: exactly linear up to half the rail, then a soft knee that never exceeds the rail.
// Linear below the knee matters: a saturator that bends small signals would damp the filter's resonance.
inline float railClip(float x, float rail)
{
    const float h = 0.5f * rail;
    if (x > h) return h + h * softTanh((x - h) / h);
    if (x < -h) return -h - h * softTanh((-x - h) / h);
    return x;
}

// Coefficient of a one-pole smoother/RC stage with time constant tau seconds.
inline float rcCoef(float tau, float fs)
{
    if (tau <= 0.0f) return 1.0f;
    return 1.0f - std::exp(-1.0f / (tau * fs));
}

struct Rng
{
    uint32_t s = 0x9E3779B9u;
    void seed(uint32_t v) { s = v ? v : 0x9E3779B9u; }
    float next()   // uniform in [-1, 1)
    {
        s ^= s << 13; s ^= s >> 17; s ^= s << 5;
        return (float)(int32_t)s * (1.0f / 2147483648.0f);
    }
};

struct OnePole
{
    float z = 0.0f, a = 1.0f;
    void setLP(float hz, float fs) { a = 1.0f - std::exp(-2.0f * kPi * clampf(hz, 0.1f, 0.49f * fs) / fs); }
    float lp(float x) { z += a * (x - z); return z; }
    float hp(float x) { z += a * (x - z); return x - z; }
    void reset() { z = 0.0f; }
};

struct DcBlock
{
    float x1 = 0.0f, y1 = 0.0f, r = 0.999f;
    void set(float hz, float fs) { r = 1.0f - 2.0f * kPi * hz / fs; }
    float tick(float x) { const float y = x - x1 + r * y1; x1 = x; y1 = y; return y; }
    void reset() { x1 = y1 = 0.0f; }
};

// Linear per-sample ramp towards a target set once per chunk (zipper-free control values).
struct Ramp
{
    float v = 0.0f, step = 0.0f;
    void snap(float t) { v = t; step = 0.0f; }
    void target(float t, int n) { step = (t - v) / (float)(n > 0 ? n : 1); }
    float next() { v += step; return v; }
};

// One-pole smoother for knob values (about 20 ms).
struct Smooth
{
    float v = 0.0f, c = 1.0f;
    void setTime(float seconds, float fs) { c = rcCoef(seconds, fs); }
    void snap(float t) { v = t; }
    float next(float t) { v += c * (t - v); return v; }
};

// Zero-delay-feedback state-variable filter (Zavalishin/Simper "TPT" form) with op-amp rails on both
// integrator states. g = tan(pi f / fs_update), k = 1/Q (may be slightly negative: self-oscillation that the
// rails then bound).
struct Svf
{
    float ic1 = 0.0f, ic2 = 0.0f;
    float lp = 0.0f, bp = 0.0f, hp = 0.0f;
    void reset() { ic1 = ic2 = lp = bp = hp = 0.0f; }
    inline void tick(float v0, float g, float k, float rail)
    {
        const float a1 = 1.0f / (1.0f + g * (g + k));
        const float a2 = g * a1, a3 = g * a2;
        const float v3 = v0 - ic2;
        const float v1 = a1 * ic1 + a2 * v3;
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1;
        ic2 = 2.0f * v2 - ic2;
        if (rail > 0.0f) { ic1 = railClip(ic1, rail); ic2 = railClip(ic2, rail); }
        lp = v2; bp = v1; hp = v0 - k * v1 - v2;
    }
    // Plain 2-pole lowpass (no rails), for suppression / anti-alias stages.
    inline float lowpass(float v0, float g, float k)
    {
        tick(v0, g, k, 0.0f);
        return lp;
    }
    bool finite() const { return std::isfinite(ic1) && std::isfinite(ic2) && std::fabs(ic1) < 1e4f && std::fabs(ic2) < 1e4f; }
};

} // namespace dualbank
