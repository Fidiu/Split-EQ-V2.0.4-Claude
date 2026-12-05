#pragma once
// Display-only response math (same formulas as the browser preview). DSP lives in Source/DSP and is untouched.
#include <cmath>
#include <algorithm>

namespace fidiu::ui::eq {

inline constexpr int kPoles[6] = { 1, 2, 3, 4, 6, 8 };            // slope index -> 6/12/18/24/36/48 dB/oct
inline constexpr int kSlopeDb[6] = { 6, 12, 18, 24, 36, 48 };

inline double warp(double f, double f0, bool hfAnalog, double sr) {
    if (hfAnalog) return f / f0;
    const double a = std::tan(3.14159265358979 * std::min(f, sr * 0.499) / sr), b = std::tan(3.14159265358979 * std::min(f0, sr * 0.499) / sr);
    return a / b;
}

// type: 0 Bell, 1 LowShelf, 2 HighShelf, 3 LowCut, 4 HighCut, 5 Notch
inline double magDb(int type, double f0, double q, double g, int slope, double f, bool hfAnalog = true, double sr = 48000.0) {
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

} // namespace fidiu::ui::eq
