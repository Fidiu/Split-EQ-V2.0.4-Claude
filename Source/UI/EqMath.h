#pragma once
// Display-only response math (same formulas as the browser preview). DSP lives in Source/DSP and is untouched.
#include <cmath>
#include <algorithm>
#include <array>
#include "../DSP/DynamicSplitBand.h"   // read-only: the plot evaluates the SAME CascadedFilter64 the audio thread runs

namespace fidiu::ui::eq {

inline constexpr int kNumSlopes = 9;
inline constexpr int kPoles[9] = { 1, 2, 3, 4, 6, 8, 5, 12, 16 };            // slope index -> 6/12/18/24/36/48/30/72/96 dB/oct (30, 72, 96 are appended indices)
inline constexpr int kSlopeDb[9] = { 6, 12, 18, 24, 36, 48, 30, 72, 96 };
inline constexpr int kSlopeOrder[9] = { 0, 1, 2, 3, 6, 4, 5, 7, 8 };         // display order (ascending dB/oct) -> stored index
inline int slopeRank(int idx) { for (int r = 0; r < kNumSlopes; ++r) if (kSlopeOrder[r] == idx) return r; return 1; }
inline int slopeStep(int idx, int dir) { return kSlopeOrder[std::clamp(slopeRank(std::clamp(idx, 0, 8)) + dir, 0, kNumSlopes - 1)]; }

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
        case 3: return -10.0 * std::log10(1.0 + std::pow(1.0 / x, 2.0 * kPoles[std::clamp(slope, 0, 8)]));
        case 4: return -10.0 * std::log10(1.0 + std::pow(x, 2.0 * kPoles[std::clamp(slope, 0, 8)]));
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

// Analog (s-domain) magnitude of a cut at slope index `slope`: one optional 1-pole + N biquads (first with q, rest Butterworth). q = effective (already mapped).
inline double cutAnalogDb(int type, double f0, double q, int slope, double f) {
    static const int onePole[9] = { 1, 0, 1, 0, 0, 0, 1, 0, 0 }, nBq[9] = { 0, 1, 1, 2, 3, 4, 2, 6, 8 };
    const int s = std::clamp(slope, 0, 8); const double x = std::max(1e-9, f / f0), x2 = x * x; const bool hp = type == 3; double db = 0.0;
    if (onePole[s]) db += hp ? 10.0 * std::log10(x2 / (1.0 + x2)) : -10.0 * std::log10(1.0 + x2);
    for (int k = 0; k < nBq[s]; ++k) {
        const double Q = k == 0 ? q : 0.70710678, d = (1.0 - x2) * (1.0 - x2) + x2 / (Q * Q);
        db += hp ? 10.0 * std::log10(x2 * x2 / d) : -10.0 * std::log10(d);
    }
    return db;
}

inline double magDbRaw(int type, double f0, double q, double g, int slope, double f, bool hfAnalog, double sr);

// Analog (s-domain) response of a Bell / Notch / shelf with the SAME stage layout as CascadedFilter64 (stage count, per-slope Q scale, gain split). qe = effective Q (already mapped).
inline double stackAnalyticDb(int type, double f0, double qe, double g, int slope, double f) {
    static const int bSt[9] = { 1, 1, 1, 2, 3, 4, 3, 6, 8 }; static const double bQs[9] = { 0.74, 1.0, 1.24, 1.14, 1.28, 1.42, 1.21, 1.70, 1.98 };
    static const double sSc[9] = { 0.65, 1.0, 1.35, 1.75, 2.25, 2.80, 2.00, 3.50, 4.20 }; static const int sSt[9] = { 1, 1, 1, 2, 2, 2, 2, 3, 4 };
    const int si = std::clamp(slope, 0, 8);
    if (type == 1 || type == 2) {
        const int ns = sSt[si]; const double sq = ns >= 2 ? std::clamp(qe * sSc[si] * 0.65, 0.03, 40.0) : std::clamp(qe * sSc[si], 0.03, 40.0);
        return ns * magDbAnalytic(type, f0, sq, g / ns, 0, f, true, 48000.0);
    }
    const int n = bSt[si]; const double q = std::clamp(qe * bQs[si], 0.03, 40.0);
    return n * magDbAnalytic(type, f0, q, type == 0 ? g / n : 0.0, 0, f, true, 48000.0);
}

// Display response. Cuts continue past the digital filter's Nyquist clamp along the analog curve (the reference keeps falling to the right edge).
inline double magDb(int type, double f0, double q, double g, int slope, double f, bool hfAnalog = true, double sr = 48000.0) {
    if ((type == 3 || type == 4) && hfAnalog) {
        // reference style: the cut follows the ideal analog curve out to the right edge. The audio filter matches it closely (numerical fit), so the display
        // fades from the filter's own response to the analog prototype between 0.30 and 0.45 * sr: no join, no kink in the slope.
        const double qe = std::clamp(q * 0.70710678, 0.02, 40.0), an = cutAnalogDb(type, f0, qe, slope, f);
        const double t = std::clamp((f - 0.30 * sr) / (0.15 * sr), 0.0, 1.0), w = 1.0 - t * t * (3.0 - 2.0 * t);
        if (w <= 0.0) return an;
        return an + (magDbRaw(type, f0, q, g, slope, f, hfAnalog, sr) - an) * w;
    }
    if ((type == 3 || type == 4) && f > sr * 0.45) {
        const double qe = std::clamp(q * 0.70710678, 0.02, 40.0), fe = sr * 0.45, f0e = f0;   // the DSP fits the true analog corner (up to 30 kHz)
        return magDbRaw(type, f0, q, g, slope, fe, hfAnalog, sr) + cutAnalogDb(type, f0e, qe, slope, f) - cutAnalogDb(type, f0e, qe, slope, fe);
    }
    if ((type == 0 || type == 1 || type == 2 || type == 5) && hfAnalog && f > sr * 0.18) {
        // reference style: above Nyquist the curve keeps following the ideal analog prototype (no frozen plateau). Between 0.18 and 0.25 * sr (8.6 - 12 kHz at 48 kHz) the display fades from the
        // audio filter's own response to the prototype (quintic smootherstep on a log axis: value, slope and curvature stay continuous), pure prototype above.
        const double fs = 0.18 * sr, fe = 0.25 * sr, qe = std::clamp(q * 0.70710678, 0.02, 40.0);
        const double an = std::max(-96.0, stackAnalyticDb(type, f0, qe, g, slope, f));
        const double t = std::clamp(std::log(f / fs) / std::log(fe / fs), 0.0, 1.0), w = t * t * t * (t * (t * 6.0 - 15.0) + 10.0);
        if (w >= 1.0) return an;
        return std::max(-96.0, magDbRaw(type, f0, q, g, slope, f, hfAnalog, sr)) * (1.0 - w) + an * w;
    }
    if (type == 2 && f > sr * 0.45) {   // High Shelf: continue along the analog stages (same stage layout as CascadedFilter64) above the digital filter's range
        static const double sc[9] = { 0.65, 1.0, 1.35, 1.75, 2.25, 2.80, 2.00, 3.50, 4.20 }; static const int st[9] = { 1, 1, 1, 2, 2, 2, 2, 3, 4 };
        const int si = std::clamp(slope, 0, 8), ns = st[si]; const double fe = sr * 0.45;
        const double qh = q * 0.70710678, sq = ns >= 2 ? std::clamp(qh * sc[si] * 0.65, 0.03, 40.0) : std::clamp(qh * sc[si], 0.03, 40.0), sg = g / ns;
        const double ex = ns * (magDbAnalytic(2, f0, sq, sg, 0, f, true, sr) - magDbAnalytic(2, f0, sq, sg, 0, fe, true, sr));
        return magDbRaw(type, f0, q, g, slope, fe, hfAnalog, sr) + ex;
    }
    return magDbRaw(type, f0, q, g, slope, f, hfAnalog, sr);
}

inline double magDbRaw(int type, double f0, double q, double g, int slope, double f, bool hfAnalog, double sr) {
    thread_local RespCache c;
    q = std::clamp(q * 0.70710678, 0.02, 40.0);   // all types; same reference style cut-Q mapping as the processor: knob 1.00 = flat Butterworth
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
