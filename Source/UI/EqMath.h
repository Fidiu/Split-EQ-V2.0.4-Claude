#pragma once
// Display-only response math (same formulas as the browser preview). DSP lives in Source/DSP and is untouched.
#include <cmath>
#include <algorithm>
#include <array>
#include "../DSP/DynamicSplitBand.h"   // read-only: the plot evaluates the SAME CascadedFilter64 the audio thread runs

namespace fidiu::ui::eq {

inline constexpr int kPoles[6] = { 1, 2, 3, 4, 6, 8 };            // slope index -> 6/12/18/24/36/48 dB/oct
inline constexpr int kSlopeDb[6] = { 6, 12, 18, 24, 36, 48 };

inline double warp(double f, double f0, bool hfAnalog, double sr) {
    if (hfAnalog) return f / f0;
    const double a = std::tan(3.14159265358979 * std::min(f, sr * 0.499) / sr), b = std::tan(3.14159265358979 * std::min(f0, sr * 0.499) / sr);
    return a / b;
}

// type: 0 Bell, 1 LowShelf, 2 HighShelf, 3 LowCut, 4 HighCut, 5 Notch
inline double magDbAnalytic(int type, double f0, double q, double g, int slope, double f, bool hfAnalog = true, double sr = 48000.0) {
    const double x = warp(f, f0, hfAnalog, sr);
    switch (type) {
        case 0: { const double A = std::pow(10.0, g / 40.0); return 20.0 * std::log10(std::hypot(1 - x * x, x * A / q) / std::hypot(1 - x * x, x / (A * q))); }
        case 1: { const double A = std::pow(10.0, g / 40.0), r = std::sqrt(A) / q; return 20.0 * std::log10(A * std::hypot(A - x * x, r * x) / std::hypot(1 - A * x * x, r * x)); }
        case 2: { const double A = std::pow(10.0, g / 40.0), r = std::sqrt(A) / q; return 20.0 * std::log10(A * std::hypot(1 - A * x * x, r * x) / std::hypot(A - x * x, r * x)); }
        case 3: return -10.0 * std::log10(1.0 + std::pow(1.0 / x, 2.0 * kPoles[std::clamp(slope, 0, 5)]));
        case 4: return -10.0 * std::log10(1.0 + std::pow(x, 2.0 * kPoles[std::clamp(slope, 0, 5)]));
        default: return 20.0 * std::log10(std::abs(1 - x * x) / std::hypot(1 - x * x, x / q) + 1e-9);
    }
}

// Display response = the exact magnitude of the audio filter (fidiu::CascadedFilter64): Q-dependent cuts, per-slope shelf / bell Q scaling,
// cascaded stage gains, Natural / Linear (analog-matched) vs Zero-Latency (plain warp) designs. The old closed-form version above ignored
// those details and drew curves up to several dB away from what is actually heard. Filters are cached (the plot calls this once per column
// with unchanged parameters), 4 entries round-robin, per thread, trivially destructible.
struct RespCache {
    struct E { bool valid = false; int type = 0, slope = 0; double f0 = 0, q = 0, g = 0, sr = 0; bool hf = false; fidiu::CascadedFilter64 flt; };
    std::array<E, 4> e{}; unsigned next = 0;
};

inline double magDb(int type, double f0, double q, double g, int slope, double f, bool hfAnalog = true, double sr = 48000.0) {
    thread_local RespCache c;
    if (type == 3 || type == 4) q = std::clamp(q * 0.70710678, 0.2, 18.0);   // same Pro-Q style cut-Q mapping as the processor: knob 1.00 = flat Butterworth
    for (auto& x : c.e)
        if (x.valid && x.type == type && x.slope == slope && x.f0 == f0 && x.q == q && x.g == g && x.sr == sr && x.hf == hfAnalog)
            return x.flt.getMagnitudeDb(f, sr);
    auto& x = c.e[c.next++ & 3u];
    x.valid = true; x.type = type; x.slope = slope; x.f0 = f0; x.q = q; x.g = g; x.sr = sr; x.hf = hfAnalog;
    x.flt = fidiu::CascadedFilter64();
    x.flt.update(static_cast<fidiu::FilterType>(std::clamp(type, 0, 5)), f0, q, g, slope, sr, hfAnalog);
    return x.flt.getMagnitudeDb(f, sr);
}

} // namespace fidiu::ui::eq
