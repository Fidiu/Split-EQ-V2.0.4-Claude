#pragma once
#include <cmath>
#include <algorithm>
#include <array>

namespace fidiu {

static constexpr double kInvSqrt2 = 0.70710678118654752440;

enum class FilterType : int { Bell = 0, LowShelf, HighShelf, LowCut, HighCut, Notch };
enum class StereoMode : int { Stereo = 0, Left, Right, Mid, Side, PanWidth };
enum class DynamicsTarget : int { Transient = 0, Tonal, Both };
enum class DynamicsMode : int { Compress = 0, Expand };
enum class SidechainScope : int { Broadband = 0, InBand };
enum class SidechainSource : int { All = 0, Split, External };

struct BandSpec {
    int id;
    bool enabled;
    FilterType type;
    double freqHz;
    double q;
    double transientGainDb;
    double tonalGainDb;
    StereoMode stereoMode;
    double pan;
    double width;
    bool dynEnabled;
    double thresholdDb;
    double ratio;
    double rangeDb;
    int slopeIndex = 1; // 0=6, 1=12, 2=18, 3=24, 4=36, 5=48, 6=30, 7=72, 8=96 dB/oct (6..8 appended: stored indices of older states keep their meaning)
    bool separateTonalStereo = false;
    StereoMode tonalStereoMode = StereoMode::Stereo;
    double tonalPan = 0.0;
    double tonalWidth = 100.0;
};

struct BandDynParams {
    bool enabled = false;
    DynamicsMode mode = DynamicsMode::Compress;
    double rangeDb = 6.0;
    double ceilingDb = 30.0;      // legacy: no longer exposed; the signed Range (-30..+30 dB) is the only limit
    double thresholdDb = -18.0;
    bool threshAuto = false;      // Auto threshold: follows the slow average level of the detector
    double ratio = 3.0;
    double attackMs = 12.0;
    double releaseMs = 110.0;
};

/**
 * 64-bit Topology-Preserving Transform (TPT) Zero-Delay Feedback 1-Pole Filter.
 * Unconditionally stable under fast time-varying frequency sweeps with zero clicks.
 */
class FirstOrder64 {
public:
    void reset() noexcept { s1 = 0.0; }

    // matchedLP: analog-matched low-pass (no Nyquist cramping). Pole by matched-z, numerator matches the analog magnitude at DC and Nyquist.
    // It runs in the same TPT structure: y = c0*x + c1*lp, with lp's pole at p = 1 - 2G.
    void update(bool isHighPass, double freqHz, double sr, bool matchedLP = false) noexcept {
        constexpr double pi = 3.14159265358979323846;
        hp = isHighPass;
        const double f0 = std::clamp(freqHz, 10.0, sr * 0.485);
        gTan = std::tan(pi * f0 / sr);
        G = gTan / (1.0 + gTan);
        matched = false; c0 = 0.0; c1 = 1.0;
        if (matchedLP && !isHighPass) {
            const double w0 = 2.0 * pi * f0 / sr, cw = std::cos(w0);
            const double p = std::exp(-w0);                                   // matched-z pole of 1/(s+1)
            const double S = 1.0 - p, den2 = 1.0 - 2.0 * p * cw + p * p;      // numerator: |H(0)| = 1 and |H(f0)| = 1/sqrt2 (exactly -3.01 dB at f0)
            const double P = (S * S - 0.5 * den2) / (2.0 * (1.0 - cw)), disc = S * S - 4.0 * P;
            if (disc >= 0.0) {
                const double r = std::sqrt(disc);
                pM = p; b0M = 0.5 * (S + r); b1M = 0.5 * (S - r);
                G = 0.5 * (1.0 - p);
                c0 = (b0M - b1M) / (1.0 + p); c1 = (b0M - c0) / G;
                matched = true;
            }
        }
    }

    inline double process(double x) noexcept {
        const double v = (x - s1) * G;
        const double lp = v + s1;
        s1 = lp + v;
        if (matched) return c0 * x + c1 * lp;
        return hp ? (x - lp) : lp;
    }

    double getMagnitudeDb(double evalFreqHz, double sr) const noexcept {
        constexpr double pi = 3.14159265358979323846;
        if (matched) {
            const double w = 2.0 * pi * std::clamp(evalFreqHz, 8.0, sr * 0.5) / sr;
            const double nr = b0M + b1M * std::cos(w), ni = -b1M * std::sin(w);
            const double dr = 1.0 - pM * std::cos(w), di = pM * std::sin(w);
            return 10.0 * std::log10(std::max(1e-12, (nr * nr + ni * ni) / std::max(1e-18, dr * dr + di * di)));
        }
        const double w = std::tan(pi * std::clamp(evalFreqHz, 8.0, sr * 0.495) / sr);
        const double denSq = std::max(1e-18, gTan * gTan + w * w);
        const double numSq = hp ? (w * w) : (gTan * gTan);
        return 10.0 * std::log10(std::max(1e-12, numSq / denSq));
    }

private:
    bool hp = false, matched = false;
    double gTan = 0.01;
    double G = 0.01;
    double s1 = 0.0;
    double c0 = 0.0, c1 = 1.0, pM = 0.0, b0M = 1.0, b1M = 0.0;
};

/**
 * 64-bit Cytomic Topology-Preserving Transform (TPT) Zero-Delay Feedback State Variable Filter.
 * Mastering-grade topology:
 * - Unconditionally stable under rapid audio-rate modulation (Freq, Q, Dynamic Gain).
 * - Eliminates Direct-Form II Transposed state spikes, clicks, and low-frequency quantization noise.
 */
class Biquad64 {
public:
    void reset() noexcept { ic1eq = 0.0; ic2eq = 0.0; }

    void update(FilterType type, double freqHz, double qVal, double gainDb, double sr, bool analogMatchedHF) noexcept {
        constexpr double pi = 3.14159265358979323846;
        const double f0raw = std::clamp(freqHz, 10.0, 30000.0), f0 = std::min(f0raw, sr * 0.485);
        const double qBase = std::clamp(qVal, 0.02, 40.0);
        // Numerical analog fits are cached: the same parameters (the usual case between blocks) keep the coefficients already set
        if (analogMatchedHF && fitValid && fitKey[0] == (double) (int) type && fitKey[1] == f0raw && fitKey[2] == qBase && fitKey[3] == gainDb && fitKey[4] == sr) return;
        fitValid = false;
        if (analogMatchedHF) {
            const bool cut = type == FilterType::HighCut || type == FilterType::LowCut;
            const bool gainType = (type == FilterType::Bell || type == FilterType::LowShelf || type == FilterType::HighShelf) && std::abs(gainDb) > 1.0e-4;
            // Corners high enough for the closed-form matched biquad to cramp near Nyquist (the node may sit anywhere up to 30 kHz): fit the analog curve numerically.
            // High Cut from 0.25 * sr (the closed form bumps between 18 and 20 kHz at 48 kHz), Low Cut from 0.30 * sr, Bell / shelves / Notch from 0.02 * sr (below that the closed form is within ~0.6 dB of the analog curve up to Nyquist).
            const double lim = type == FilterType::HighCut ? 0.25 : (type == FilterType::LowCut ? 0.30 : 0.02);
            const bool want = ((cut || gainType || type == FilterType::Notch) && f0raw > lim * sr) || (cut && f0raw > f0);
            if (want) {
                const double key[5] = { (double) (int) type, f0raw, qBase, gainDb, sr };
                if (memoLoad(key) || (cut ? fitCut(type, f0raw, qBase, sr) : fitGeneral(type, f0raw, qBase, gainDb, sr))) {
                    memoStore(key);   // the left / right (and Transient / Tonal with equal gain) filters of a band share one fit
                    fitValid = true; for (int i = 0; i < 5; ++i) fitKey[i] = key[i];
                    return;
                }
            }
        }
        // Cramping-free path: High Cut (low-pass), Bell and High Shelf follow the analog magnitude (Vicanek-style matched biquad)
        if (analogMatchedHF && (type == FilterType::HighCut || type == FilterType::LowCut
                                || ((type == FilterType::Bell || type == FilterType::HighShelf || type == FilterType::LowShelf) && std::abs(gainDb) > 1.0e-4))) {
            if (updateMatched(type, (type == FilterType::HighShelf) ? f0raw : f0, qBase, gainDb, sr)) return;   // false = fit not trustworthy for these extreme settings: legacy SVF below
        }
        // Gentle analog-matched HF bandwidth compensation near Nyquist while keeping SVF strictly passive
        const double hfComp = analogMatchedHF
            ? 1.0 + 0.34 * std::pow(f0 / (sr * 0.5), 2.0)
            : 1.0;
        const double Q = std::clamp(qBase / hfComp, 0.02, 40.0);
        const double A = std::pow(10.0, std::clamp(gainDb, -48.0, 48.0) / 40.0);
        const double gBase = std::tan(pi * f0 / sr);

        double g = gBase;
        double k = 1.0 / Q;

        switch (type) {
            case FilterType::Bell:
                k = 1.0 / (Q * A);
                m0 = 1.0;
                m1 = k * (A * A - 1.0);
                m2 = 0.0;
                break;
            case FilterType::LowShelf:
                g = gBase / std::sqrt(A);
                k = 1.0 / Q;
                m0 = 1.0;
                m1 = k * (A - 1.0);
                m2 = A * A - 1.0;
                break;
            case FilterType::HighShelf:
                g = gBase * std::sqrt(A);
                k = 1.0 / Q;
                m0 = A * A;
                m1 = k * (1.0 - A) * A;
                m2 = 1.0 - A * A;
                break;
            case FilterType::LowCut:
                m0 = 1.0;
                m1 = -k;
                m2 = -1.0;
                break;
            case FilterType::HighCut:
                m0 = 0.0;
                m1 = 0.0;
                m2 = 1.0;
                break;
            case FilterType::Notch:
                m0 = 1.0;
                m1 = -k;
                m2 = 0.0;
                break;
        }

        gEff = g;
        kEff = k;
        a1 = 1.0 / (1.0 + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }

    // |Ha(j x)|^2 of the analog prototype, x = f / f0. Same prototypes the TPT SVF realises (A = 10^(gain/40)).
    static double analogMag2(FilterType type, double A, double Q, double x) noexcept {
        const double x2 = x * x, d = (1.0 - x2) * (1.0 - x2);
        switch (type) {
            case FilterType::HighCut:   return 1.0 / (d + x2 / (Q * Q));
            case FilterType::LowCut:    return (x2 * x2) / (d + x2 / (Q * Q));
            case FilterType::Bell:      { const double kn = A / Q, kd = 1.0 / (A * Q); return (d + x2 * kn * kn) / (d + x2 * kd * kd); }
            default: { const double k = 1.0 / Q; const double n = (1.0 - A * x2), dn = (A - x2); return A * A * (n * n + k * k * A * x2) / (dn * dn + k * k * A * x2); }   // HighShelf
        }
    }

    // Matched-magnitude biquad: poles by matched-z of the analog poles, numerator chosen so that |H(e^jw)| equals the analog
    // magnitude at DC, f0 and Nyquist. The result (b0..b2, a1, a2) is then expressed through the existing TPT SVF coefficients
    // (g, k, m0, m1, m2), so the structure, its stability under modulation and getMagnitudeDb() stay exactly the same.
    bool updateMatched(FilterType type, double f0, double Q, double gainDb, double sr) noexcept {
        constexpr double pi = 3.14159265358979323846;
        double outG = 1.0;
        if (type == FilterType::LowShelf) { outG = std::pow(10.0, gainDb / 20.0); gainDb = -gainDb; type = FilterType::HighShelf; }   // |LowShelf(g)| = g dB + |HighShelf(-g)| (same f0, Q)
        const bool inv = type == FilterType::HighShelf && gainDb > 0.0;   // a shelf boost is the exact inverse of the cut at the same f0 / Q: design the cut, then swap numerator and denominator
        if (inv) gainDb = -gainDb;
        const double A = std::pow(10.0, std::clamp(gainDb, -48.0, 48.0) / 40.0), Aref = inv ? 1.0 / A : A;
        double fp = f0, Qp = Q;                         // pole frequency / Q of the analog prototype
        if (type == FilterType::Bell) Qp = Q * A;
        else if (type == FilterType::HighShelf) fp = f0 * std::sqrt(A);
        fp = std::min(fp, sr * 0.49);
        const double zeta = 1.0 / (2.0 * Qp), wp = 2.0 * pi * fp / sr, e = std::exp(-zeta * wp);
        double a1d = zeta < 1.0 ? -2.0 * e * std::cos(wp * std::sqrt(1.0 - zeta * zeta)) : -2.0 * e * std::cosh(wp * std::sqrt(zeta * zeta - 1.0));
        double a2d = e * e;
        const double A0 = (1.0 + a1d + a2d) * (1.0 + a1d + a2d), A1 = (1.0 - a1d + a2d) * (1.0 - a1d + a2d), A2 = -4.0 * a2d;
        const double fm = type == FilterType::HighShelf ? std::min(f0, 0.35 * sr) : f0;   // matching point (a shelf corner may lie above Nyquist)
        const double w0 = 2.0 * pi * fm / sr, s2 = std::sin(0.5 * w0) * std::sin(0.5 * w0), ph0 = 1.0 - s2, ph1 = s2, ph2 = 4.0 * ph0 * ph1;
        const double xN = (sr * 0.5) / f0;
        const double B0 = type == FilterType::LowCut ? 0.0 : A0;                    // DC: analog gain 1 (Low Cut: 0)
        const double B1 = A1 * analogMag2(type, A, Q, xN);                          // Nyquist
        const double B2 = (analogMag2(type, A, Q, fm / f0) * (A0 * ph0 + A1 * ph1 + A2 * ph2) - B0 * ph0 - B1 * ph1) / std::max(1e-12, ph2);   // f0
        const double s0 = std::sqrt(std::max(0.0, B0)), s1 = std::sqrt(std::max(0.0, B1));
        const double sum = 0.5 * (s0 + s1), disc = std::sqrt(std::max(0.0, sum * sum + B2));
        double b0d = 0.5 * (sum + disc), b2d = 0.5 * (sum - disc), b1d = 0.5 * (s0 - s1);
        if (type == FilterType::LowCut) {   // Low Cut: exact double zero at DC, c * (1 - z^-1)^2; gain c matched to the analog magnitude at f0
            const double dd0 = 1.0 + a1d * a1d + a2d * a2d, dd1 = 2.0 * a1d * (1.0 + a2d), dd2 = 2.0 * a2d;
            const double Dm2 = std::max(1e-30, dd0 + dd1 * std::cos(w0) + dd2 * std::cos(2.0 * w0)), sn = std::sin(0.5 * w0), sn4 = std::max(1e-30, sn * sn * sn * sn);
            const double c = std::sqrt(std::max(0.0, analogMag2(type, A, Q, 1.0) * Dm2 / (16.0 * sn4)));
            b0d = c; b1d = -2.0 * c; b2d = c;
        }
        if (inv) {
            if (!(std::abs(b0d) > 1.0e-12)) return false;
            const double na1 = b1d / b0d, na2 = b2d / b0d, nb1 = a1d / b0d, nb2 = a2d / b0d, nb0 = 1.0 / b0d;
            if (!(std::abs(na2) < 0.9999 && std::abs(na1) < 1.0 + na2 - 1.0e-6)) return false;   // inverse must stay stable (minimum-phase numerator)
            a1d = na1; a2d = na2; b0d = nb0; b1d = nb1; b2d = nb2;
        }
        b0d *= outG; b1d *= outG; b2d *= outG;
        // Self-check against the analog target on a log grid; extreme settings (shelf pole above Nyquist, very high Q, cuts right under
        // Nyquist) where the 3-point fit is poor fall back to the legacy response instead of being worse than before.
        {
            const double nb0 = b0d * b0d + b1d * b1d + b2d * b2d, nb1 = 2.0 * (b0d * b1d + b1d * b2d), nb2 = 2.0 * b0d * b2d;
            const double da0 = 1.0 + a1d * a1d + a2d * a2d, da1 = 2.0 * a1d * (1.0 + a2d), da2 = 2.0 * a2d;
            double worst = 0.0;
            for (int i = 0; i < 24; ++i) {
                const double f = 20.0 * std::pow(0.49 * sr / 20.0, i / 23.0), w = 2.0 * pi * f / sr, c1w = std::cos(w), c2w = std::cos(2.0 * w);
                const double ref = analogMag2(type, Aref, Q, f / f0) * outG * outG;
                if ((type == FilterType::HighCut || type == FilterType::LowCut) && ref < 1.0e-5) continue;                           // below -50 dB: irrelevant
                const double num = nb0 + nb1 * c1w + nb2 * c2w, dn = std::max(1e-18, da0 + da1 * c1w + da2 * c2w);
                worst = std::max(worst, std::abs(10.0 * std::log10(std::max(1e-12, num / dn) / std::max(1e-12, ref))));
            }
            if (!(worst < (type == FilterType::LowCut ? 2.5 : 1.25)) || !std::isfinite(worst))
                return (type == FilterType::HighCut || type == FilterType::LowCut) ? fitCut(type, f0, Q, sr) : false;
        }
        return setFromCoefs(a1d, a2d, b0d, b1d, b2d);
    }

    // digital biquad (b0..b2 / 1 + a1 z^-1 + a2 z^-2) -> TPT SVF parameters
    bool setFromCoefs(double a1d, double a2d, double b0d, double b1d, double b2d) noexcept {
        if (!(std::isfinite(a1d) && std::isfinite(a2d) && std::isfinite(b0d) && std::isfinite(b1d) && std::isfinite(b2d))) return false;
        if (!(std::abs(a2d) < 0.99999 && std::abs(a1d) < 1.0 + a2d - 1.0e-7)) return false;
        const double den = 1.0 - a1d + a2d;
        const double g = std::sqrt(std::max(1e-12, (1.0 + a1d + a2d) / den));
        const double kg = 2.0 * (1.0 - a2d) / den, k = kg / g, D = 1.0 + kg + g * g;
        const double E0 = D * b0d, E1 = D * b1d, E2 = D * b2d;
        const double mm0 = 0.25 * (E0 + E2 - E1);
        const double mm2 = (E1 - mm0 * (2.0 * g * g - 2.0)) / (2.0 * g * g);
        const double mm1 = (E0 - E2 - 2.0 * mm0 * kg) / (2.0 * g);
        gEff = g; kEff = k; m0 = mm0; m1 = mm1; m2 = mm2;
        a1 = 1.0 / D; a2 = g * a1; a3 = g * a2;
        return true;
    }

    // Numerical fallback for cuts whose closed-form matched design is poor (corner close to / above Nyquist, strongly over-damped Q):
    // 2-D Nelder-Mead over the pole frequency / Q scale, the numerator is the least-squares optimum for each trial (Low Cut: c * (1 - z^-1)^2).
    bool fitCut(FilterType type, double f0, double Q, double sr) noexcept {
        constexpr double pi = 3.14159265358979323846; constexpr int N = 48;
        const bool lc = type == FilterType::LowCut;
        double c1[N], c2[N], P0[N], P1[N], P2[N], ref[N], rw[N];
        for (int i = 0; i < N; ++i) {
            const double f = 20.0 * std::pow(0.49 * sr / 20.0, i / (double) (N - 1)), w = 2.0 * pi * f / sr, sn = std::sin(0.5 * w);
            c1[i] = std::cos(w); c2[i] = std::cos(2.0 * w); P1[i] = sn * sn; P0[i] = 1.0 - P1[i]; P2[i] = 4.0 * P0[i] * P1[i];
            ref[i] = analogMag2(type, 1.0, Q, f / f0); rw[i] = std::max(ref[i], 1.0e-4);
        }
        struct R { double a1, a2, b0, b1, b2, cost; };
        auto trial = [&](double u, double v) -> R {
            R r{ 0, 0, 0, 0, 0, 1.0e30 };
            const double fp = std::min(f0 * std::exp(u), sr * 0.49), Qp = std::clamp(Q * std::exp(v), 0.02, 80.0);
            const double zeta = 1.0 / (2.0 * Qp), wp = 2.0 * pi * fp / sr, e = std::exp(-zeta * wp);
            r.a1 = zeta < 1.0 ? -2.0 * e * std::cos(wp * std::sqrt(1.0 - zeta * zeta)) : -2.0 * e * std::cosh(wp * std::sqrt(zeta * zeta - 1.0)); r.a2 = e * e;
            const double d0 = 1.0 + r.a1 * r.a1 + r.a2 * r.a2, d1 = 2.0 * r.a1 * (1.0 + r.a2), d2 = 2.0 * r.a2;
            double B[3] = { 0, 0, 0 };
            if (lc) {
                double sxx = 0, sxy = 0;
                for (int i = 0; i < N; ++i) { const double D2 = std::max(1e-18, d0 + d1 * c1[i] + d2 * c2[i]), x = P1[i] * P1[i] / (D2 * rw[i]), y = ref[i] / rw[i]; sxx += x * x; sxy += x * y; }
                const double k = std::max(0.0, sxy / std::max(1e-30, sxx));   // |N|^2 = k * P1^2
                const double c = std::sqrt(k / 16.0 * 16.0) / 4.0;            // c^2 * 16 = k  ->  c = sqrt(k) / 4
                r.b0 = c; r.b1 = -2.0 * c; r.b2 = c;
            } else {
                double Sm[3][4] = {}; 
                for (int i = 0; i < N; ++i) {
                    const double D2 = std::max(1e-18, d0 + d1 * c1[i] + d2 * c2[i]), sc = 1.0 / (D2 * rw[i]), row[3] = { P0[i] * sc, P1[i] * sc, P2[i] * sc }, y = ref[i] / rw[i];
                    for (int a = 0; a < 3; ++a) { for (int b = 0; b < 3; ++b) Sm[a][b] += row[a] * row[b]; Sm[a][3] += row[a] * y; }
                }
                for (int a = 0; a < 3; ++a) Sm[a][a] += 1.0e-12;
                for (int a = 0; a < 3; ++a) {   // Gaussian elimination
                    int piv = a; for (int b = a + 1; b < 3; ++b) if (std::abs(Sm[b][a]) > std::abs(Sm[piv][a])) piv = b;
                    for (int k = 0; k < 4; ++k) std::swap(Sm[a][k], Sm[piv][k]);
                    if (std::abs(Sm[a][a]) < 1e-30) return r;
                    for (int b = a + 1; b < 3; ++b) { const double f = Sm[b][a] / Sm[a][a]; for (int k = a; k < 4; ++k) Sm[b][k] -= f * Sm[a][k]; }
                }
                for (int a = 2; a >= 0; --a) { double t = Sm[a][3]; for (int b = a + 1; b < 3; ++b) t -= Sm[a][b] * B[b]; B[a] = t / Sm[a][a]; }
                B[0] = std::max(0.0, B[0]); B[1] = std::max(0.0, B[1]);
                const double s0 = std::sqrt(B[0]), s1 = std::sqrt(B[1]), sum = 0.5 * (s0 + s1);
                B[2] = std::max(B[2], -sum * sum);
                const double disc = std::sqrt(std::max(0.0, sum * sum + B[2]));
                r.b0 = 0.5 * (sum + disc); r.b2 = 0.5 * (sum - disc); r.b1 = 0.5 * (s0 - s1);
            }
            const double n0 = r.b0 * r.b0 + r.b1 * r.b1 + r.b2 * r.b2, n1 = 2.0 * (r.b0 * r.b1 + r.b1 * r.b2), n2 = 2.0 * r.b0 * r.b2;
            double cost = 0.0;
            for (int i = 0; i < N; ++i) {
                const double D2 = std::max(1e-18, d0 + d1 * c1[i] + d2 * c2[i]), m = (n0 + n1 * c1[i] + n2 * c2[i]) / D2;
                const double ee = std::log10(std::max(1e-12, m) / std::max(1e-12, ref[i])) * std::min(1.0, ref[i] / 1.0e-4 + 0.05);
                cost += ee * ee;
            }
            r.cost = std::isfinite(cost) ? cost : 1.0e30; return r;
        };
        // Nelder-Mead
        double sx[3] = { 0.0, 0.25, 0.0 }, sy[3] = { 0.0, 0.0, 0.25 }; R sr_[3]; for (int k = 0; k < 3; ++k) sr_[k] = trial(sx[k], sy[k]);
        for (int it = 0; it < 60; ++it) {
            int lo = 0, hi = 0; for (int k = 1; k < 3; ++k) { if (sr_[k].cost < sr_[lo].cost) lo = k; if (sr_[k].cost > sr_[hi].cost) hi = k; }
            const int mid = 3 - lo - hi; const double cx = 0.5 * (sx[lo] + sx[mid]), cy = 0.5 * (sy[lo] + sy[mid]);
            const double rx = cx + (cx - sx[hi]), ry = cy + (cy - sy[hi]); R rr = trial(rx, ry);
            if (rr.cost < sr_[lo].cost) { const double ex = cx + 2.0 * (cx - sx[hi]), ey = cy + 2.0 * (cy - sy[hi]); R re = trial(ex, ey); if (re.cost < rr.cost) { sx[hi] = ex; sy[hi] = ey; sr_[hi] = re; } else { sx[hi] = rx; sy[hi] = ry; sr_[hi] = rr; } }
            else if (rr.cost < sr_[mid].cost) { sx[hi] = rx; sy[hi] = ry; sr_[hi] = rr; }
            else { const double kx = cx + 0.5 * (sx[hi] - cx), ky = cy + 0.5 * (sy[hi] - cy); R rc = trial(kx, ky); if (rc.cost < sr_[hi].cost) { sx[hi] = kx; sy[hi] = ky; sr_[hi] = rc; } else { for (int k = 0; k < 3; ++k) if (k != lo) { sx[k] = sx[lo] + 0.5 * (sx[k] - sx[lo]); sy[k] = sy[lo] + 0.5 * (sy[k] - sy[lo]); sr_[k] = trial(sx[k], sy[k]); } } }
        }
        int best = 0; for (int k = 1; k < 3; ++k) if (sr_[k].cost < sr_[best].cost) best = k;
        const R& r = sr_[best];
        // accept only when the result is within 3 dB of the analog target (relevant range); otherwise the caller keeps the legacy design
        const double d0 = 1.0 + r.a1 * r.a1 + r.a2 * r.a2, d1 = 2.0 * r.a1 * (1.0 + r.a2), d2 = 2.0 * r.a2;
        const double n0 = r.b0 * r.b0 + r.b1 * r.b1 + r.b2 * r.b2, n1 = 2.0 * (r.b0 * r.b1 + r.b1 * r.b2), n2 = 2.0 * r.b0 * r.b2;
        double worst = 0.0;
        for (int i = 0; i < N; ++i) { if (ref[i] < 1.0e-5) continue; const double m = (n0 + n1 * c1[i] + n2 * c2[i]) / std::max(1e-18, d0 + d1 * c1[i] + d2 * c2[i]); worst = std::max(worst, std::abs(10.0 * std::log10(std::max(1e-12, m) / ref[i]))); }
        if (!(worst < 3.0)) return false;
        return setFromCoefs(r.a1, r.a2, r.b0, r.b1, r.b2);
    }

    // Small per-thread memo of recent numerical fits (same parameters -> same coefficients): the two channels of a band do not fit twice
    struct FitMemo { double key[5]; double v[8]; bool valid; };
    static FitMemo* fitMemo() noexcept { thread_local FitMemo m[6] = {}; return m; }
    static unsigned& fitMemoNext() noexcept { thread_local unsigned n = 0; return n; }
    bool memoLoad(const double* key) noexcept {
        FitMemo* m = fitMemo();
        for (int i = 0; i < 6; ++i) {
            if (!m[i].valid) continue;
            bool same = true; for (int k = 0; k < 5; ++k) same = same && m[i].key[k] == key[k];
            if (same) { gEff = m[i].v[0]; kEff = m[i].v[1]; m0 = m[i].v[2]; m1 = m[i].v[3]; m2 = m[i].v[4]; a1 = m[i].v[5]; a2 = m[i].v[6]; a3 = m[i].v[7]; return true; }
        }
        return false;
    }
    void memoStore(const double* key) noexcept {
        FitMemo* m = fitMemo();
        for (int i = 0; i < 6; ++i) { if (!m[i].valid) continue; bool same = true; for (int k = 0; k < 5; ++k) same = same && m[i].key[k] == key[k]; if (same) return; }
        FitMemo& e = m[fitMemoNext()++ % 6u];
        for (int k = 0; k < 5; ++k) e.key[k] = key[k];
        e.v[0] = gEff; e.v[1] = kEff; e.v[2] = m0; e.v[3] = m1; e.v[4] = m2; e.v[5] = a1; e.v[6] = a2; e.v[7] = a3; e.valid = true;
    }

    // Numerical fit (same engine as fitCut) for Bell / Notch / shelves with a high corner, where the closed-form match cramps near Nyquist:
    // Nelder-Mead over the pole frequency / Q scale (warm-started from the previous solution), numerator = least-squares |N|^2 = B0 P0 + B1 P1 + B2 P2.
    bool fitGeneral(FilterType type, double f0, double Q, double gainDb, double sr) noexcept {
        constexpr double pi = 3.14159265358979323846; constexpr int N = 40;
        const bool low = type == FilterType::LowShelf;
        const FilterType rt = low ? FilterType::HighShelf : type;                       // |LowShelf(g)| = g dB + |HighShelf(-g)| (same f0, Q)
        const double gA = low ? -gainDb : gainDb, outP = low ? std::pow(10.0, gainDb / 10.0) : 1.0;
        const double A = std::pow(10.0, std::clamp(gA, -48.0, 48.0) / 40.0);
        double fp0 = f0, Qp0 = Q;                                                       // analog pole frequency / Q: the search starts here (u = v = 0)
        if (rt == FilterType::Bell) Qp0 = Q * A; else if (rt == FilterType::HighShelf) fp0 = f0 * std::sqrt(A);
        double c1[N], c2[N], P0[N], P1[N], P2[N], ref[N], rw[N];
        for (int i = 0; i < N; ++i) {
            const double f = 20.0 * std::pow(0.49 * sr / 20.0, i / (double) (N - 1)), w = 2.0 * pi * f / sr, sn = std::sin(0.5 * w);
            c1[i] = std::cos(w); c2[i] = std::cos(2.0 * w); P1[i] = sn * sn; P0[i] = 1.0 - P1[i]; P2[i] = 4.0 * P0[i] * P1[i];
            const double x = f / f0, x2 = x * x, d = (1.0 - x2) * (1.0 - x2);
            ref[i] = type == FilterType::Notch ? d / (d + x2 / (Q * Q))
                   : (rt == FilterType::Bell ? analogMag2(FilterType::Bell, A, Q, x) : outP * analogMag2(FilterType::HighShelf, A, Q, x));
            rw[i] = std::max(ref[i], 1.0e-4);
        }
        struct R { double a1, a2, b0, b1, b2, cost; };
        auto trial = [&](double u, double v) -> R {
            R r{ 0, 0, 0, 0, 0, 1.0e30 };
            const double fp = std::min(fp0 * std::exp(u), sr * 0.49), Qp = std::clamp(Qp0 * std::exp(v), 0.02, 80.0);
            const double zeta = 1.0 / (2.0 * Qp), wp = 2.0 * pi * fp / sr, e = std::exp(-zeta * wp);
            r.a1 = zeta < 1.0 ? -2.0 * e * std::cos(wp * std::sqrt(1.0 - zeta * zeta)) : -2.0 * e * std::cosh(wp * std::sqrt(zeta * zeta - 1.0)); r.a2 = e * e;
            const double d0 = 1.0 + r.a1 * r.a1 + r.a2 * r.a2, d1 = 2.0 * r.a1 * (1.0 + r.a2), d2 = 2.0 * r.a2;
            double B[3] = { 0, 0, 0 }, Sm[3][4] = {};
            for (int i = 0; i < N; ++i) {
                const double D2 = std::max(1e-18, d0 + d1 * c1[i] + d2 * c2[i]), sc = 1.0 / (D2 * rw[i]), row[3] = { P0[i] * sc, P1[i] * sc, P2[i] * sc }, y = ref[i] / rw[i];
                for (int a = 0; a < 3; ++a) { for (int b = 0; b < 3; ++b) Sm[a][b] += row[a] * row[b]; Sm[a][3] += row[a] * y; }
            }
            for (int a = 0; a < 3; ++a) Sm[a][a] += 1.0e-12;
            for (int a = 0; a < 3; ++a) {   // Gaussian elimination
                int piv = a; for (int b = a + 1; b < 3; ++b) if (std::abs(Sm[b][a]) > std::abs(Sm[piv][a])) piv = b;
                for (int k = 0; k < 4; ++k) std::swap(Sm[a][k], Sm[piv][k]);
                if (std::abs(Sm[a][a]) < 1e-30) return r;
                for (int b = a + 1; b < 3; ++b) { const double f = Sm[b][a] / Sm[a][a]; for (int k = a; k < 4; ++k) Sm[b][k] -= f * Sm[a][k]; }
            }
            for (int a = 2; a >= 0; --a) { double t = Sm[a][3]; for (int b = a + 1; b < 3; ++b) t -= Sm[a][b] * B[b]; B[a] = t / Sm[a][a]; }
            B[0] = std::max(0.0, B[0]); B[1] = std::max(0.0, B[1]);
            const double s0 = std::sqrt(B[0]), s1 = std::sqrt(B[1]), sum = 0.5 * (s0 + s1);
            B[2] = std::max(B[2], -sum * sum);
            const double disc = std::sqrt(std::max(0.0, sum * sum + B[2]));
            r.b0 = 0.5 * (sum + disc); r.b2 = 0.5 * (sum - disc); r.b1 = 0.5 * (s0 - s1);
            const double n0 = r.b0 * r.b0 + r.b1 * r.b1 + r.b2 * r.b2, n1 = 2.0 * (r.b0 * r.b1 + r.b1 * r.b2), n2 = 2.0 * r.b0 * r.b2;
            double cost = 0.0;
            for (int i = 0; i < N; ++i) {
                const double D2 = std::max(1e-18, d0 + d1 * c1[i] + d2 * c2[i]), m = (n0 + n1 * c1[i] + n2 * c2[i]) / D2;
                const double ee = std::log10(std::max(1e-12, m) / std::max(1e-12, ref[i])) * std::min(1.0, ref[i] / 1.0e-4 + 0.05);
                cost += ee * ee;
            }
            r.cost = std::isfinite(cost) ? cost : 1.0e30; return r;
        };
        const bool warm0 = wType == (int) type && std::isfinite(wU) && std::isfinite(wV);
        // Restarts: when the first search (warm or cold) does not reach a trustworthy fit (deep cuts with a high corner), try other cold starting points.
        static constexpr double sU[6] = { 0.0, 0.35, -0.35, 0.0, 0.6, -0.6 }, sV[6] = { 0.0, 0.0, 0.0, 0.6, 0.4, -0.4 };
        double sx[3] = {}, sy[3] = {}; R sr_[3] = {}; int best = 0; double worst = 1.0e9;
        for (int attempt = 0; attempt < 6; ++attempt) {
        const bool warm = attempt == 0 && warm0;
        const double step = warm ? 0.06 : 0.25;
        const double ox = warm ? wU : sU[attempt], oy = warm ? wV : sV[attempt];
        sx[0] = ox; sx[1] = ox + step; sx[2] = ox; sy[0] = oy; sy[1] = oy; sy[2] = oy + step; for (int k = 0; k < 3; ++k) sr_[k] = trial(sx[k], sy[k]);
        const int iters = warm ? 20 : 100;
        for (int it = 0; it < iters; ++it) {
            int lo = 0, hi = 0; for (int k = 1; k < 3; ++k) { if (sr_[k].cost < sr_[lo].cost) lo = k; if (sr_[k].cost > sr_[hi].cost) hi = k; }
            const int mid = 3 - lo - hi; const double cx = 0.5 * (sx[lo] + sx[mid]), cy = 0.5 * (sy[lo] + sy[mid]);
            const double rx = cx + (cx - sx[hi]), ry = cy + (cy - sy[hi]); R rr = trial(rx, ry);
            if (rr.cost < sr_[lo].cost) { const double ex = cx + 2.0 * (cx - sx[hi]), ey = cy + 2.0 * (cy - sy[hi]); R re = trial(ex, ey); if (re.cost < rr.cost) { sx[hi] = ex; sy[hi] = ey; sr_[hi] = re; } else { sx[hi] = rx; sy[hi] = ry; sr_[hi] = rr; } }
            else if (rr.cost < sr_[mid].cost) { sx[hi] = rx; sy[hi] = ry; sr_[hi] = rr; }
            else { const double kx = cx + 0.5 * (sx[hi] - cx), ky = cy + 0.5 * (sy[hi] - cy); R rc = trial(kx, ky); if (rc.cost < sr_[hi].cost) { sx[hi] = kx; sy[hi] = ky; sr_[hi] = rc; } else { for (int k = 0; k < 3; ++k) if (k != lo) { sx[k] = sx[lo] + 0.5 * (sx[k] - sx[lo]); sy[k] = sy[lo] + 0.5 * (sy[k] - sy[lo]); sr_[k] = trial(sx[k], sy[k]); } } }
        }
        best = 0; for (int k = 1; k < 3; ++k) if (sr_[k].cost < sr_[best].cost) best = k;
        const R& rA = sr_[best]; const R& r = rA;
        const double d0 = 1.0 + r.a1 * r.a1 + r.a2 * r.a2, d1 = 2.0 * r.a1 * (1.0 + r.a2), d2 = 2.0 * r.a2;
        const double n0 = r.b0 * r.b0 + r.b1 * r.b1 + r.b2 * r.b2, n1 = 2.0 * (r.b0 * r.b1 + r.b1 * r.b2), n2 = 2.0 * r.b0 * r.b2;
        worst = 0.0;
        for (int i = 0; i < N; ++i) { if (ref[i] < 1.0e-5) continue; const double m = (n0 + n1 * c1[i] + n2 * c2[i]) / std::max(1e-18, d0 + d1 * c1[i] + d2 * c2[i]); worst = std::max(worst, std::abs(10.0 * std::log10(std::max(1e-12, m) / ref[i]))); }
        if (worst < 4.5 && std::isfinite(worst)) break;   // restarts only for a really poor first result (keeps the per-update cost low)
        }
        const R& r = sr_[best];
        if (!(worst < 8.0) || !std::isfinite(worst)) { wType = -1; return false; }   // best 2nd-order fit of deep cuts (-30 dB) with a high corner is 3-4 dB off, still far better than the closed form (9 dB); not trustworthy beyond 8 dB: the caller keeps the closed-form / legacy design
        if (!setFromCoefs(r.a1, r.a2, r.b0, r.b1, r.b2)) { wType = -1; return false; }
        wU = sx[best]; wV = sy[best]; wType = (int) type;
        return true;
    }

    void updateBandPass(double freqHz, double qVal, double sr) noexcept {
        constexpr double pi = 3.14159265358979323846;
        fitValid = false;
        const double f0 = std::clamp(freqHz, 12.0, sr * 0.485);
        const double Q = std::clamp(qVal, 0.45, 16.0);
        const double g = std::tan(pi * f0 / sr);
        const double k = 1.0 / Q;

        gEff = g;
        kEff = k;
        a1 = 1.0 / (1.0 + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
        // Constant 0 dB peak gain band-pass response
        m0 = 0.0;
        m1 = k;
        m2 = 0.0;
    }

    inline double process(double v0) noexcept {
        const double v3 = v0 - ic2eq;
        const double v1 = a1 * ic1eq + a2 * v3;
        const double v2 = ic2eq + a2 * ic1eq + a3 * v3;
        ic1eq = 2.0 * v1 - ic1eq;
        ic2eq = 2.0 * v2 - ic2eq;
        return m0 * v0 + m1 * v1 + m2 * v2;
    }

    double getMagnitudeDb(double evalFreqHz, double sr) const noexcept {
        constexpr double pi = 3.14159265358979323846;
        const double w = std::tan(pi * std::clamp(evalFreqHz, 8.0, sr * 0.495) / sr);
        const double g2 = gEff * gEff;
        const double denRe = g2 - w * w;
        const double denIm = kEff * gEff * w;
        const double numRe = m0 * denRe + m2 * g2;
        const double numIm = m0 * denIm + m1 * gEff * w;
        const double numSq = numRe * numRe + numIm * numIm;
        const double denSq = std::max(1e-18, denRe * denRe + denIm * denIm);
        return 10.0 * std::log10(std::max(1e-12, numSq / denSq));
    }

private:
    double gEff = 0.01, kEff = 1.41421356;
    double a1 = 1.0, a2 = 0.0, a3 = 0.0;
    double m0 = 1.0, m1 = 0.0, m2 = 0.0;
    double ic1eq = 0.0, ic2eq = 0.0;
    bool fitValid = false; double fitKey[5] = { 0, 0, 0, 0, 0 };   // cache of the last numerical fit (type, f0, Q, gain, sr)
    double wU = 0.0, wV = 0.0; int wType = -1;                     // warm start of fitGeneral
};

class CascadedFilter64 {
public:
    void reset() noexcept {
        onePole.reset();
        for (auto& b : biquads) b.reset();
    }

    void update(FilterType type, double freqHz, double qVal, double gainDb, int slopeIndex,
                double sr, bool analogMatchedHF) noexcept {
        const int sIdx = std::clamp(slopeIndex, 0, 8);
        useOnePole = false;
        numBiquads = 1;

        if (type == FilterType::LowCut || type == FilterType::HighCut) {
            const bool isHP = (type == FilterType::LowCut);
            switch (sIdx) {
                case 0: // 6 dB/oct
                    useOnePole = true;
                    numBiquads = 0;
                    onePole.update(isHP, freqHz, sr, analogMatchedHF);
                    break;
                case 1: // 12 dB/oct
                    numBiquads = 1;
                    biquads[0].update(type, freqHz, qVal, 0.0, sr, analogMatchedHF);
                    break;
                case 2: // 18 dB/oct
                    useOnePole = true;
                    numBiquads = 1;
                    onePole.update(isHP, freqHz, sr, analogMatchedHF);
                    biquads[0].update(type, freqHz, qVal, 0.0, sr, analogMatchedHF);
                    break;
                case 3: // 24 dB/oct
                    numBiquads = 2;
                    biquads[0].update(type, freqHz, qVal, 0.0, sr, analogMatchedHF);
                    biquads[1].update(type, freqHz, 0.70710678, 0.0, sr, analogMatchedHF);
                    break;
                case 4: // 36 dB/oct
                    numBiquads = 3;
                    biquads[0].update(type, freqHz, qVal, 0.0, sr, analogMatchedHF);
                    biquads[1].update(type, freqHz, 0.70710678, 0.0, sr, analogMatchedHF);
                    biquads[2].update(type, freqHz, 0.70710678, 0.0, sr, analogMatchedHF);
                    break;
                case 5: // 48 dB/oct
                    numBiquads = 4;
                    for (int k = 0; k < 4; ++k) biquads[(size_t) k].update(type, freqHz, k == 0 ? qVal : 0.70710678, 0.0, sr, analogMatchedHF);
                    break;
                case 6: // 30 dB/oct = 5 poles (one-pole + two biquads)
                    useOnePole = true;
                    numBiquads = 2;
                    onePole.update(isHP, freqHz, sr, analogMatchedHF);
                    for (int k = 0; k < 2; ++k) biquads[(size_t) k].update(type, freqHz, k == 0 ? qVal : 0.70710678, 0.0, sr, analogMatchedHF);
                    break;
                case 7: // 72 dB/oct = 12 poles
                    numBiquads = 6;
                    for (int k = 0; k < 6; ++k) biquads[(size_t) k].update(type, freqHz, k == 0 ? qVal : 0.70710678, 0.0, sr, analogMatchedHF);
                    break;
                default: // 96 dB/oct = 16 poles
                    numBiquads = 8;
                    for (int k = 0; k < 8; ++k) biquads[(size_t) k].update(type, freqHz, k == 0 ? qVal : 0.70710678, 0.0, sr, analogMatchedHF);
                    break;
            }
            return;
        }

        if (type == FilterType::LowShelf || type == FilterType::HighShelf) {
            //                                   6     12   18    24    36    48    30    72    96
            static constexpr double shelfScale[9] = { 0.65, 1.0, 1.35, 1.75, 2.25, 2.80, 2.00, 3.50, 4.20 };
            static constexpr int shelfStages[9]   = { 1,    1,   1,    2,    2,    2,    2,    3,    4 };
            const int ns = shelfStages[sIdx];
            if (ns >= 2) {
                numBiquads = ns;
                const double stageQ = std::clamp(qVal * shelfScale[sIdx] * 0.65, 0.03, 40.0);
                const double stageGain = gainDb / static_cast<double>(ns);
                for (int k = 0; k < ns; ++k) biquads[(size_t) k].update(type, freqHz, stageQ, stageGain, sr, analogMatchedHF);
            } else {
                numBiquads = 1;
                const double effQ = std::clamp(qVal * shelfScale[sIdx], 0.03, 40.0);
                biquads[0].update(type, freqHz, effQ, gainDb, sr, analogMatchedHF);
            }
            return;
        }

        // Bell / Notch: independent Q + Slope skirt steepness
        //                                    6     12   18    24    36    48    30    72    96
        static constexpr int    bellStages[9] = { 1,    1,   1,    2,    3,    4,    3,    6,    8 };
        static constexpr double bellQScale[9] = { 0.74, 1.0, 1.24, 1.14, 1.28, 1.42, 1.21, 1.70, 1.98 };
        numBiquads = bellStages[sIdx];
        const double effQ = std::clamp(qVal * bellQScale[sIdx], 0.03, 40.0);
        if (numBiquads == 1) {
            biquads[0].update(type, freqHz, effQ, gainDb, sr, analogMatchedHF);
        } else {
            const double stageGain = (type == FilterType::Bell) ? (gainDb / static_cast<double>(numBiquads)) : 0.0;
            for (int k = 0; k < numBiquads; ++k) biquads[static_cast<size_t>(k)].update(type, freqHz, effQ, stageGain, sr, analogMatchedHF);
        }
    }

    inline double process(double x) noexcept {
        double y = useOnePole ? onePole.process(x) : x;
        for (int k = 0; k < numBiquads; ++k) {
            y = biquads[static_cast<size_t>(k)].process(y);
        }
        return y;
    }

    double getMagnitudeDb(double evalFreqHz, double sr) const noexcept {
        double db = useOnePole ? onePole.getMagnitudeDb(evalFreqHz, sr) : 0.0;
        for (int k = 0; k < numBiquads; ++k) {
            db += biquads[static_cast<size_t>(k)].getMagnitudeDb(evalFreqHz, sr);
        }
        return db;
    }

private:
    bool useOnePole = false;
    int numBiquads = 1;
    FirstOrder64 onePole;
    std::array<Biquad64, 8> biquads;
};

/**
 * 64-bit Zero-Phase-Error Complementary Band Splitter for Frequency-Targeted Stereo Imaging.
 * Splits any input x into targeted band component `band` and exact algebraic complement `rem`:
 *   1. Amplitude-complementary: H_band(jw) + H_rem(jw) === 1 (zero phase distortion, zero latency, bit-exact unity null).
 *   2. Power-complementary:     |H_band(jw)|^2 + |H_rem(jw)|^2 === 1 (zero crossover dip or resonant overshoot).
 *   3. Quadrature-orthogonal:   Re(H_band(jw) * conj(H_rem(jw))) === 0 (zero comb-filtering under pan/width modulation).
 */
class ZeroPhaseBandSplitter64 {
public:
    enum class Mode : int { Low = 0, High, Band };

    void reset() noexcept {
        s1 = 0.0;
        ic1eq = 0.0;
        ic2eq = 0.0;
    }

    void update(FilterType type, double freqHz, double qVal, double sr) noexcept {
        constexpr double pi = 3.14159265358979323846;
        const double f0 = std::clamp(freqHz, 12.0, sr * 0.485);
        const double g = std::tan(pi * f0 / sr);

        if (type == FilterType::LowShelf || type == FilterType::LowCut) {
            mode = Mode::Low;
            onePoleG = g / (1.0 + g);
        } else if (type == FilterType::HighShelf || type == FilterType::HighCut) {
            mode = Mode::High;
            onePoleG = g / (1.0 + g);
        } else {
            mode = Mode::Band;
            const double Q = std::clamp(qVal, 0.35, 12.0);
            k = 1.0 / Q;
            a1 = 1.0 / (1.0 + g * (g + k));
            a2 = g * a1;
            a3 = g * a2;
        }
    }

    inline void split(double x, double& band, double& rem) noexcept {
        if (mode == Mode::Band) {
            const double v3 = x - ic2eq;
            const double v1 = a1 * ic1eq + a2 * v3;
            const double v2 = ic2eq + a2 * ic1eq + a3 * v3;
            ic1eq = 2.0 * v1 - ic1eq;
            ic2eq = 2.0 * v2 - ic2eq;
            band = k * v1;
            rem = x - band;
            return;
        }

        const double v = (x - s1) * onePoleG;
        const double lp = v + s1;
        s1 = lp + v;
        if (mode == Mode::Low) {
            band = lp;
            rem = x - lp;
        } else {
            band = x - lp;
            rem = lp;
        }
    }

private:
    Mode mode = Mode::Band;
    double onePoleG = 0.01;
    double s1 = 0.0;
    double k = 1.0;
    double a1 = 1.0, a2 = 0.0, a3 = 0.0;
    double ic1eq = 0.0, ic2eq = 0.0;
};

/**
 * Mastering-grade constant-power True-Stereo Pan + mono-safe orthonormal M/S Width processor.
 * - Width in [0.0, 2.0]: 0% = mono-safe bass centering (0 dB loudness jump on mono),
 *   100% = bit-exact unity, 200% = balanced M/S widening (+6 dB Side, -6 dB Mid).
 * - Pan in [-1.0, +1.0]: exact 0.000 dB constant-power law for centered/mono content
 *   while folding the opposite stereo channel cleanly into the target side at hard L/R.
 */
inline void applyConstantPowerPanWidth(double& l, double& r, double panNorm, double widthNorm) noexcept {
    const double w = std::clamp(widthNorm, 0.0, 2.0);
    if (std::abs(w - 1.0) > 1.0e-12) {
        const double m = (l + r) * kInvSqrt2;
        const double s = (l - r) * kInvSqrt2;
        double gM = 1.0;
        double gS = w;
        if (w > 1.0) {
            const double u = w - 1.0;
            gS = 1.0 + u;
            gM = 1.0 - 0.5 * u;
        }
        const double mW = m * gM;
        const double sW = s * gS;
        l = (mW + sW) * kInvSqrt2;
        r = (mW - sW) * kInvSqrt2;
    }

    const double pClamped = std::clamp(panNorm, -1.0, 1.0);
    if (std::abs(pClamped) > 1.0e-12) {
        constexpr double halfPi = 1.57079632679489661923;
        const double p = std::abs(pClamped);
        const double angle = p * halfPi;
        const double c = std::cos(angle);
        const double s = std::sin(angle);
        const double mag = std::sqrt(1.0 + s * s);
        const double beta = 0.5 * s;
        const double wKeep = (1.0 - beta) * mag;
        const double wCross = beta * mag;
        if (pClamped < 0.0) {
            const double nl = l * wKeep + r * wCross;
            const double nr = r * c;
            l = nl;
            r = nr;
        } else {
            const double nl = l * c;
            const double nr = r * wKeep + l * wCross;
            l = nl;
            r = nr;
        }
    }
}

/**
 * 64-bit Dynamic Split EQ Band with:
 * - Cytomic TPT ZDF SVF audio-rate stable filtering
 * - Orthonormal constant-power M/S matrix + zero-phase-error frequency-targeted Pan/Width imaging
 * - Stereo-aware targeted sidechain detection (Stereo RMS, Left, Right, Mid, Side, Pan/Width)
 * - Per-sample parameter smoothing (log-frequency, Q, gains, pan, width)
 * - Click-free band enable crossfade & click-free topology swap (FilterType / Slope / StereoMode)
 * - Soft-knee (4 dB) RMS-hybrid independent Transient & Tonal Dynamics with sub-block audio-rate SVF updates
 */
class DynamicSplitBand64 {
public:
    void prepare(double sampleRate) noexcept {
        sr = std::max(8000.0, sampleRate);
        paramSmooth = 1.0 - std::exp(-1.0 / std::max(1.0, 0.006 * sr));  // 6 ms smooth parameter tracking
        enableSmooth = 1.0 - std::exp(-1.0 / std::max(1.0, 0.007 * sr)); // 7 ms smooth enable crossfade
        dynSmooth = 1.0 - std::exp(-1.0 / std::max(1.0, 0.002 * sr));    // 2 ms anti-ripple GR smoother
        autoThrCoef = 1.0 - std::exp(-1.0 / std::max(1.0, 2.0 * sr));      // Auto threshold: ~2 s average
        topologyStep = 1.0 / std::max(16.0, 0.0035 * sr);                // 3.5 ms linear fade-out/in on topology switch
        initialized = false;
        reset();
    }

    void reset() noexcept {
        for (int i = 0; i < 2; ++i) {
            transFilter[i].reset();
            tonalFilter[i].reset();
            imgSplitTrans[i].reset();
            imgSplitTonal[i].reset();
            scFilterTrans[i].reset();
            scFilterTonal[i].reset();
            for (int st = 0; st < 2; ++st) {
                soloTransFilter[i][st].reset();
                soloTonalFilter[i][st].reset();
            }
        }
        envEnergyTrans = 0.0;
        envEnergyTonal = 0.0;
        smoothTransDynDb = 0.0;
        smoothTonalDynDb = 0.0;
        lastTransGainDeltaDb = 0.0;
        lastTonalGainDeltaDb = 0.0;
        subBlockCounter = 0;
        topologyFade = 1.0;
    }

    void configure(const BandSpec& s, bool analogHF,
                   const BandDynParams& transDyn, const BandDynParams& tonalDyn,
                   SidechainScope scScope, SidechainSource scSource) noexcept {
        spec = s;
        analogMatchedHF = analogHF;
        transDynParams = transDyn;
        tonalDynParams = tonalDyn;
        const bool scModeChanged = initialized && (scSource != lastScSource || scScope != lastScScope);
        scope = scScope;
        source = scSource;
        lastScScope = scScope;
        lastScSource = scSource;
        if (scModeChanged) {
            scFilterTrans[0].reset();
            scFilterTrans[1].reset();
            scFilterTonal[0].reset();
            scFilterTonal[1].reset();
            envEnergyTrans = 0.0;
            envEnergyTonal = 0.0;
        }

        attCoeffTrans = std::exp(-1.0 / std::max(1.0, std::max(0.8, transDyn.attackMs) * 0.001 * sr));
        relCoeffTrans = std::exp(-1.0 / std::max(1.0, std::max(10.0, transDyn.releaseMs) * 0.001 * sr));
        attCoeffTonal = std::exp(-1.0 / std::max(1.0, std::max(1.5, tonalDyn.attackMs) * 0.001 * sr));
        relCoeffTonal = std::exp(-1.0 / std::max(1.0, std::max(15.0, tonalDyn.releaseMs) * 0.001 * sr));

        targetLogFreq = std::log(std::clamp(s.freqHz, 10.0, 30000.0));
        targetQ = std::clamp(s.q, 0.02, 40.0);
        targetTransGain = std::clamp(s.transientGainDb, -30.0, 30.0);
        targetTonalGain = std::clamp(s.tonalGainDb, -30.0, 30.0);

        targetTransStereoMode = s.stereoMode;
        targetTransPan = std::clamp(s.pan, -100.0, 100.0);
        targetTransWidth = std::clamp(s.width, 0.0, 200.0);

        targetTonalStereoMode = s.separateTonalStereo ? s.tonalStereoMode : s.stereoMode;
        targetTonalPan = std::clamp(s.separateTonalStereo ? s.tonalPan : s.pan, -100.0, 100.0);
        targetTonalWidth = std::clamp(s.separateTonalStereo ? s.tonalWidth : s.width, 0.0, 200.0);

        if (!initialized) {
            activeType = s.type;
            activeSlope = std::clamp(s.slopeIndex, 0, 8);
            activeTransStereoMode = targetTransStereoMode;
            activeTonalStereoMode = targetTonalStereoMode;
            smoothEnable = s.enabled ? 1.0 : 0.0;
            topologyFade = 1.0;
            smoothLogFreq = targetLogFreq;
            smoothQ = targetQ;
            smoothTransGain = targetTransGain;
            smoothTonalGain = targetTonalGain;
            smoothTransPan = targetTransPan;
            smoothTransWidth = targetTransWidth;
            smoothTonalPan = targetTonalPan;
            smoothTonalWidth = targetTonalWidth;
            initialized = true;
            updateFiltersNow();
            updateSoloAndScFiltersNow();
        } else if (!spec.enabled) {
            // Keep disabled bands' smoothed freq/Q/topology and solo isolation filters synced
            // so activating Band Solo (T, N, or T+N) on an OFF band isolates the exact frequency immediately.
            activeType = s.type;
            activeSlope = std::clamp(s.slopeIndex, 0, 8);
            activeTransStereoMode = targetTransStereoMode;
            activeTonalStereoMode = targetTonalStereoMode;
            smoothLogFreq = targetLogFreq;
            smoothQ = targetQ;
            smoothTransGain = targetTransGain;
            smoothTonalGain = targetTonalGain;
            smoothTransPan = targetTransPan;
            smoothTransWidth = targetTransWidth;
            smoothTonalPan = targetTonalPan;
            smoothTonalWidth = targetTonalWidth;
            updateFiltersNow();
            updateSoloAndScFiltersNow();
        } else if (s.type != lastSoloType) {
            updateSoloAndScFiltersNow();
        }
    }

    // True when the band is fully faded out with nothing left to decay or snap: processStereo() would do nothing, so the host loop can skip it.
    bool isIdle() const noexcept {
        return initialized && !spec.enabled && smoothEnable == 0.0
            && envEnergyTrans == 0.0 && envEnergyTonal == 0.0 && smoothTransDynDb == 0.0 && smoothTonalDynDb == 0.0
            && activeType == spec.type && activeSlope == std::clamp(spec.slopeIndex, 0, 8)
            && activeTransStereoMode == targetTransStereoMode && activeTonalStereoMode == targetTonalStereoMode;
    }

    inline void processStereo(double& tL, double& tR, double& nL, double& nR, double extL, double extR) noexcept {
        // Smooth enable crossfade (prevents pop on Band Bypass / Delete / Solo)
        const double targetEn = spec.enabled ? 1.0 : 0.0;
        smoothEnable += (targetEn - smoothEnable) * enableSmooth;
        if (smoothEnable < 1.0e-6 && !spec.enabled) {
            smoothEnable = 0.0;
            envEnergyTrans *= 0.99;
            envEnergyTonal *= 0.99;
            smoothTransDynDb *= 0.95;
            smoothTonalDynDb *= 0.95;
            if (envEnergyTrans < 1.0e-20) envEnergyTrans = 0.0;      // no denormal tail while the band is off
            if (envEnergyTonal < 1.0e-20) envEnergyTonal = 0.0;
            if (std::abs(smoothTransDynDb) < 1.0e-9) smoothTransDynDb = 0.0;
            if (std::abs(smoothTonalDynDb) < 1.0e-9) smoothTonalDynDb = 0.0;
            lastTransGainDeltaDb = smoothTransDynDb;
            lastTonalGainDeltaDb = smoothTonalDynDb;
            // Snap topology silently while completely faded out
            if (activeType != spec.type
                || activeSlope != std::clamp(spec.slopeIndex, 0, 8)
                || activeTransStereoMode != targetTransStereoMode
                || activeTonalStereoMode != targetTonalStereoMode) {
                activeType = spec.type;
                activeSlope = std::clamp(spec.slopeIndex, 0, 8);
                activeTransStereoMode = targetTransStereoMode;
                activeTonalStereoMode = targetTonalStereoMode;
                transFilter[0].reset(); transFilter[1].reset();
                tonalFilter[0].reset(); tonalFilter[1].reset();
                imgSplitTrans[0].reset(); imgSplitTrans[1].reset();
                imgSplitTonal[0].reset(); imgSplitTonal[1].reset();
                scFilterTrans[0].reset(); scFilterTrans[1].reset();
                scFilterTonal[0].reset(); scFilterTonal[1].reset();
                smoothLogFreq = targetLogFreq;
                smoothQ = targetQ;
                smoothTransGain = targetTransGain;
                smoothTonalGain = targetTonalGain;
                smoothTransPan = targetTransPan;
                smoothTransWidth = targetTransWidth;
                smoothTonalPan = targetTonalPan;
                smoothTonalWidth = targetTonalWidth;
                updateFiltersNow();
                updateSoloAndScFiltersNow();
            }
            return;
        }

        // Click-free discrete topology swap (FilterType / Slope / Transient or Tonal StereoMode):
        // Fade wet contribution to 0 over 3.5 ms, reset & swap filter state silently, fade back in over 3.5 ms.
        const int targetSlope = std::clamp(spec.slopeIndex, 0, 8);
        const bool topologyChanged = (activeType != spec.type)
            || (activeSlope != targetSlope)
            || (activeTransStereoMode != targetTransStereoMode)
            || (activeTonalStereoMode != targetTonalStereoMode);
        if (topologyChanged) {
            topologyFade = std::max(0.0, topologyFade - topologyStep);
            if (topologyFade <= 0.0) {
                activeType = spec.type;
                activeSlope = targetSlope;
                activeTransStereoMode = targetTransStereoMode;
                activeTonalStereoMode = targetTonalStereoMode;
                transFilter[0].reset(); transFilter[1].reset();
                tonalFilter[0].reset(); tonalFilter[1].reset();
                imgSplitTrans[0].reset(); imgSplitTrans[1].reset();
                imgSplitTonal[0].reset(); imgSplitTonal[1].reset();
                scFilterTrans[0].reset(); scFilterTrans[1].reset();
                scFilterTonal[0].reset(); scFilterTonal[1].reset();
                updateFiltersNow();
                updateSoloAndScFiltersNow();
            }
        } else if (topologyFade < 1.0) {
            topologyFade = std::min(1.0, topologyFade + topologyStep);
        }

        // 1. Independent Transient Dynamic Compression / Expansion (stereo-aware soft-knee RMS-hybrid)
        if (transDynParams.enabled) {
            double scL = 0.0, scR = 0.0;
            if (source == SidechainSource::External) {
                scL = extL; scR = extR;
            } else if (source == SidechainSource::Split) {
                scL = tL; scR = tR;
            } else {
                scL = tL + nL; scR = tR + nR;
            }

            if (scope == SidechainScope::InBand) {
                scL = scFilterTrans[0].process(scL);
                scR = scFilterTrans[1].process(scR);
            }

            const double energy = computeTargetedScEnergy(scL, scR, activeTransStereoMode, smoothTransPan);
            envEnergyTrans = (energy > envEnergyTrans)
                ? (attCoeffTrans * envEnergyTrans + (1.0 - attCoeffTrans) * energy)
                : (relCoeffTrans * envEnergyTrans + (1.0 - relCoeffTrans) * energy);

            const double envDb = 10.0 * std::log10(std::max(1e-14, envEnergyTrans));   // = 20*log10(sqrt(E)), without the sqrt
            lastTransEnvDb = envDb;
            double thrDb = transDynParams.thresholdDb;
            if (transDynParams.threshAuto) {   // Auto: threshold rides the slow average of the detector level (about 2 s), only while there is signal
                if (envDb > -85.0) autoTransThrDb += (envDb - autoTransThrDb) * autoThrCoef;
                thrDb = std::clamp(autoTransThrDb + kAutoThrOffsetDb, -80.0, -2.0);
            }
            // Signed Range: negative = compression (gain falls when the level exceeds the threshold), positive = expansion (gain rises when it does)
            const double rngAbs = std::min(std::abs(transDynParams.rangeDb), 30.0);
            const double gr = computeSoftKneeGr(envDb, thrDb, transDynParams.ratio, rngAbs, 30.0);
            const double targetDyn = (transDynParams.rangeDb < 0.0) ? -gr : gr;
            smoothTransDynDb += (targetDyn - smoothTransDynDb) * dynSmooth;
            smoothTransDynDb = std::clamp(smoothTransDynDb, -30.0, 30.0);
            lastTransGainDeltaDb = smoothTransDynDb;
        } else {
            smoothTransDynDb += (0.0 - smoothTransDynDb) * dynSmooth;
            if (std::abs(smoothTransDynDb) < 1.0e-5) smoothTransDynDb = 0.0;
            lastTransGainDeltaDb = smoothTransDynDb;
        }

        // 2. Independent Tonal Dynamic Compression / Expansion (stereo-aware soft-knee RMS-hybrid)
        if (tonalDynParams.enabled) {
            double scL = 0.0, scR = 0.0;
            if (source == SidechainSource::External) {
                scL = extL; scR = extR;
            } else if (source == SidechainSource::Split) {
                scL = nL; scR = nR;
            } else {
                scL = tL + nL; scR = tR + nR;
            }

            if (scope == SidechainScope::InBand) {
                scL = scFilterTonal[0].process(scL);
                scR = scFilterTonal[1].process(scR);
            }

            const double energy = computeTargetedScEnergy(scL, scR, activeTonalStereoMode, smoothTonalPan);
            envEnergyTonal = (energy > envEnergyTonal)
                ? (attCoeffTonal * envEnergyTonal + (1.0 - attCoeffTonal) * energy)
                : (relCoeffTonal * envEnergyTonal + (1.0 - relCoeffTonal) * energy);

            const double envDb = 10.0 * std::log10(std::max(1e-14, envEnergyTonal));   // = 20*log10(sqrt(E)), without the sqrt
            lastTonalEnvDb = envDb;
            double thrDb = tonalDynParams.thresholdDb;
            if (tonalDynParams.threshAuto) {   // Auto: threshold rides the slow average of the detector level (about 2 s), only while there is signal
                if (envDb > -85.0) autoTonalThrDb += (envDb - autoTonalThrDb) * autoThrCoef;
                thrDb = std::clamp(autoTonalThrDb + kAutoThrOffsetDb, -80.0, -2.0);
            }
            // Signed Range: negative = compression (gain falls when the level exceeds the threshold), positive = expansion (gain rises when it does)
            const double rngAbs = std::min(std::abs(tonalDynParams.rangeDb), 30.0);
            const double gr = computeSoftKneeGr(envDb, thrDb, tonalDynParams.ratio, rngAbs, 30.0);
            const double targetDyn = (tonalDynParams.rangeDb < 0.0) ? -gr : gr;
            smoothTonalDynDb += (targetDyn - smoothTonalDynDb) * dynSmooth;
            smoothTonalDynDb = std::clamp(smoothTonalDynDb, -30.0, 30.0);
            lastTonalGainDeltaDb = smoothTonalDynDb;
        } else {
            smoothTonalDynDb += (0.0 - smoothTonalDynDb) * dynSmooth;
            if (std::abs(smoothTonalDynDb) < 1.0e-5) smoothTonalDynDb = 0.0;
            lastTonalGainDeltaDb = smoothTonalDynDb;
        }

        // 3. Per-sample parameter smoothing + audio-rate (8-sample) TPT SVF coefficient updates
        smoothLogFreq    += (targetLogFreq - smoothLogFreq) * paramSmooth;
        smoothQ          += (targetQ - smoothQ) * paramSmooth;
        smoothTransGain  += (targetTransGain - smoothTransGain) * paramSmooth;
        smoothTonalGain  += (targetTonalGain - smoothTonalGain) * paramSmooth;
        smoothTransPan   += (targetTransPan - smoothTransPan) * paramSmooth;
        smoothTransWidth += (targetTransWidth - smoothTransWidth) * paramSmooth;
        smoothTonalPan   += (targetTonalPan - smoothTonalPan) * paramSmooth;
        smoothTonalWidth += (targetTonalWidth - smoothTonalWidth) * paramSmooth;

        // coefficient updates every 8 samples; bands whose corner needs a numerical analog fit (above ~0.12 * sr) only every 64 samples
        if ((subBlockCounter++ & 7) == 0 && (analogMatchedHF && smoothLogFreq > std::log(0.12 * sr) ? ((subBlockCounter >> 3) & 7) == 1 : (analogMatchedHF && smoothLogFreq > std::log(0.02 * sr) ? ((subBlockCounter >> 3) & 1) == 1 : true))) {   // fitted corners update less often (every 16 / 64 samples)
            const double effTransGain = std::clamp(smoothTransGain + smoothTransDynDb, -30.0, 30.0);   // the total (static + dynamic) never leaves +-30 dB
            const double effTonalGain = std::clamp(smoothTonalGain + smoothTonalDynDb, -30.0, 30.0);
            const bool shapeMoved = std::abs(smoothLogFreq - lastCoeffLogFreq) > 1e-6
                || std::abs(smoothQ - lastCoeffQ) > 1e-5
                || (analogMatchedHF != lastCoeffAnalogHF);
            const bool gainSlot = shapeMoved || ((subBlockCounter >> 3) & 3) == 0;   // gain-only (dynamics) changes: every 32 samples is plenty for the 2 ms GR smoother
            const bool transMoved = gainSlot && std::abs(effTransGain - lastCoeffTransGain) > 1e-3;
            const bool tonalMoved = gainSlot && std::abs(effTonalGain - lastCoeffTonalGain) > 1e-3;
            if (shapeMoved || transMoved || tonalMoved) {
                updateFiltersNow(shapeMoved, shapeMoved || transMoved, shapeMoved || tonalMoved);
                if (shapeMoved && (std::abs(smoothLogFreq - lastSoloLogFreq) > 1e-5 || std::abs(smoothQ - lastSoloQ) > 1e-4)) {
                    updateSoloAndScFiltersNow();
                }
            }
        }

        const double dryTL = tL, dryTR = tR, dryNL = nL, dryNR = nR;
        double wetTL = tL, wetTR = tR, wetNL = nL, wetNR = nR;

        // 4. Independent Targeted Stereo Processing per stream (Transient and Tonal can use different modes!)
        if (!linearPhase) {
            processSingleStream(activeTransStereoMode, smoothTransPan, smoothTransWidth, transFilter, imgSplitTrans, wetTL, wetTR);
            processSingleStream(activeTonalStereoMode, smoothTonalPan, smoothTonalWidth, tonalFilter, imgSplitTonal, wetNL, wetNR);
        }

        const double wetMix = smoothEnable * topologyFade;
        tL = dryTL + (wetTL - dryTL) * wetMix;
        tR = dryTR + (wetTR - dryTR) * wetMix;
        nL = dryNL + (wetNL - dryNL) * wetMix;
        nR = dryNR + (wetNR - dryNR) * wetMix;
    }

    inline bool soloUsesPreEqTap() const noexcept {
        return spec.type == FilterType::LowCut
            || spec.type == FilterType::HighCut
            || spec.type == FilterType::Notch;
    }

    inline void extractSoloSignal(double inTL, double inTR, double inNL, double inNR,
                                  double& outTL, double& outTR, double& outNL, double& outNR) noexcept {
        auto runSoloStream = [&](StereoMode mode, double panVal, double widthVal,
                                 std::array<std::array<Biquad64, 2>, 2>& flt,
                                 double inL, double inR, double& oL, double& oR) noexcept {
            auto runCh = [&](int ch, double x) noexcept {
                return flt[static_cast<size_t>(ch)][1].process(
                    flt[static_cast<size_t>(ch)][0].process(x)) * soloMakeupGain;
            };
            switch (mode) {
                case StereoMode::Left:
                    oL = runCh(0, inL); oR = 0.0;
                    break;
                case StereoMode::Right:
                    oL = 0.0; oR = runCh(1, inR);
                    break;
                case StereoMode::Mid: {
                    const double m = runCh(0, (inL + inR) * kInvSqrt2) * kInvSqrt2;
                    oL = m; oR = m;
                    break;
                }
                case StereoMode::Side: {
                    const double s = runCh(1, (inL - inR) * kInvSqrt2) * kInvSqrt2;
                    oL = s; oR = -s;
                    break;
                }
                case StereoMode::PanWidth:
                    oL = runCh(0, inL); oR = runCh(1, inR);
                    if (soloUsesPreEqTap()) {
                        applyConstantPowerPanWidth(oL, oR,
                                                   std::clamp(panVal * 0.01, -1.0, 1.0),
                                                   std::clamp(widthVal * 0.01, 0.0, 2.0));
                    }
                    break;
                case StereoMode::Stereo:
                default:
                    oL = runCh(0, inL); oR = runCh(1, inR);
                    break;
            }
        };

        runSoloStream(activeTransStereoMode, smoothTransPan, smoothTransWidth, soloTransFilter, inTL, inTR, outTL, outTR);
        runSoloStream(activeTonalStereoMode, smoothTonalPan, smoothTonalWidth, soloTonalFilter, inNL, inNR, outNL, outNR);
    }

    // ---- linear-phase support (LinearPhaseEngine reads the band state; dynamics detection is unchanged) ----
    void setLinearPhase(bool lp) noexcept { linearPhase = lp; }
    double linearMagDb(bool tonal, double f) const noexcept { return (tonal ? tonalFilter[0] : transFilter[0]).getMagnitudeDb(f, sr); }
    // out[10]: wet mix, freq, Q, effective Transient dB, effective Tonal dB, type, slope, Transient stereo mode, Tonal stereo mode, reserved
    void linearParams(double* o) const noexcept {
        o[0] = smoothEnable * topologyFade; o[1] = std::exp(smoothLogFreq); o[2] = smoothQ;
        o[3] = std::clamp(smoothTransGain + smoothTransDynDb, -30.0, 30.0); o[4] = std::clamp(smoothTonalGain + smoothTonalDynDb, -30.0, 30.0);
        o[5] = (double) static_cast<int>(activeType); o[6] = (double) activeSlope;
        o[7] = (double) static_cast<int>(activeTransStereoMode); o[8] = (double) static_cast<int>(activeTonalStereoMode); o[9] = 0.0;
    }

    double getTransientEnvDb() const noexcept { return lastTransEnvDb; }
    double getTonalEnvDb() const noexcept { return lastTonalEnvDb; }
    double getTransientGainDeltaDb() const noexcept { return lastTransGainDeltaDb; }
    double getTonalGainDeltaDb() const noexcept { return lastTonalGainDeltaDb; }
    double getGainDeltaDb() const noexcept {
        return std::abs(lastTransGainDeltaDb) >= std::abs(lastTonalGainDeltaDb)
            ? lastTransGainDeltaDb
            : lastTonalGainDeltaDb;
    }

private:
    bool linearPhase = false;
    static inline void processSingleStream(StereoMode mode, double panPct, double widthPct,
                                           std::array<CascadedFilter64, 2>& flt,
                                           std::array<ZeroPhaseBandSplitter64, 2>& imgSplit,
                                           double& wetL, double& wetR) noexcept {
        switch (mode) {
            case StereoMode::Stereo:
                wetL = flt[0].process(wetL);
                wetR = flt[1].process(wetR);
                break;
            case StereoMode::Left:
                wetL = flt[0].process(wetL);
                break;
            case StereoMode::Right:
                wetR = flt[1].process(wetR);
                break;
            case StereoMode::Mid: {
                // Orthonormal constant-power 64-bit Mid/Side matrix (M^2 + S^2 === L^2 + R^2)
                double m = (wetL + wetR) * kInvSqrt2;
                const double s = (wetL - wetR) * kInvSqrt2;
                m = flt[0].process(m);
                wetL = (m + s) * kInvSqrt2;
                wetR = (m - s) * kInvSqrt2;
                break;
            }
            case StereoMode::Side: {
                // Orthonormal constant-power 64-bit Mid/Side matrix (M^2 + S^2 === L^2 + R^2)
                const double m = (wetL + wetR) * kInvSqrt2;
                double s = (wetL - wetR) * kInvSqrt2;
                s = flt[1].process(s);
                wetL = (m + s) * kInvSqrt2;
                wetR = (m - s) * kInvSqrt2;
                break;
            }
            case StereoMode::PanWidth: {
                const double eqL = flt[0].process(wetL);
                const double eqR = flt[1].process(wetR);
                double bL = 0.0, rL = 0.0, bR = 0.0, rR = 0.0;
                imgSplit[0].split(eqL, bL, rL);
                imgSplit[1].split(eqR, bR, rR);
                applyConstantPowerPanWidth(bL, bR,
                                           std::clamp(panPct * 0.01, -1.0, 1.0),
                                           std::clamp(widthPct * 0.01, 0.0, 2.0));
                wetL = rL + bL;
                wetR = rR + bR;
                break;
            }
        }
    }

    static inline double computeTargetedScEnergy(double l, double r, StereoMode mode, double panPct) noexcept {
        switch (mode) {
            case StereoMode::Left:
                return l * l;
            case StereoMode::Right:
                return r * r;
            case StereoMode::Mid: {
                const double m = (l + r) * kInvSqrt2;
                return 0.5 * m * m;
            }
            case StereoMode::Side: {
                const double s = (l - r) * kInvSqrt2;
                return 0.5 * s * s;
            }
            case StereoMode::PanWidth: {
                const double panNorm = std::clamp(panPct * 0.01, -1.0, 1.0);
                const double wL = 0.5 * (1.0 - 0.5 * panNorm);
                const double wR = 0.5 * (1.0 + 0.5 * panNorm);
                return wL * (l * l) + wR * (r * r);
            }
            case StereoMode::Stereo:
            default:
                return 0.5 * (l * l + r * r);
        }
    }

    static constexpr double kAutoThrOffsetDb = -6.0;   // Auto threshold = slow average of the level + this (was +1; lower so continuous material keeps overshooting)
    static constexpr double kFullFromRatio = 4.0;      // below this ratio the classic law (overshoot x slope) is used unchanged; at ratio 12 the Range-driven law is used fully
    static constexpr double kFullSpanDb = 6.0;         // overshoot (dB) at which the Range-driven law reaches the full Range
    static inline double computeSoftKneeGr(double envDb, double threshDb, double ratio,
                                           double rangeDb, double ceilingDb = 18.0, double kneeDb = 4.0) noexcept {
        const double r = std::max(1.01, ratio);
        const double slope = 1.0 - 1.0 / r;
        const double halfKnee = kneeDb * 0.5;
        const double diff = envDb - threshDb;
        double over = 0.0;
        if (diff <= -halfKnee) {
            over = 0.0;
        } else if (diff >= halfKnee) {
            over = diff;
        } else {
            const double x = diff + halfKnee;
            over = (x * x) / (2.0 * kneeDb);
        }
        const double maxGr = std::max(0.0, std::min(rangeDb, ceilingDb));
        const double legacy = std::min(maxGr, over * slope);
        // High ratios hand the amount over to the Range: the gain moves to the full Range within about kFullSpanDb of overshoot (a soft S-curve), as in a Range-driven dynamic EQ
        const double w = std::clamp((ratio - kFullFromRatio) / (12.0 - kFullFromRatio), 0.0, 1.0);
        if (w <= 0.0) return legacy;
        const double t = std::clamp(diff / kFullSpanDb, 0.0, 1.0);
        return legacy * (1.0 - w) + maxGr * (t * t * (3.0 - 2.0 * t)) * w;
    }

    void updateFiltersNow(bool doImg = true, bool doTrans = true, bool doTonal = true) noexcept {
        const double fHz = std::exp(smoothLogFreq);
        const double effT = std::clamp(smoothTransGain + smoothTransDynDb, -30.0, 30.0);
        const double effN = std::clamp(smoothTonalGain + smoothTonalDynDb, -30.0, 30.0);
        for (int i = 0; i < 2; ++i) {
            if (doTrans) transFilter[i].update(activeType, fHz, smoothQ, effT, activeSlope, sr, analogMatchedHF);
            if (doTonal) tonalFilter[i].update(activeType, fHz, smoothQ, effN, activeSlope, sr, analogMatchedHF);
            if (doImg) {
                imgSplitTrans[i].update(activeType, std::min(fHz, sr * 0.485), smoothQ, sr);
                imgSplitTonal[i].update(activeType, std::min(fHz, sr * 0.485), smoothQ, sr);
            }
        }
        if (doImg) { lastCoeffLogFreq = smoothLogFreq; lastCoeffQ = smoothQ; lastCoeffAnalogHF = analogMatchedHF; }
        if (doTrans) lastCoeffTransGain = effT;
        if (doTonal) lastCoeffTonalGain = effN;
    }

    void updateSoloAndScFiltersNow() noexcept {
        const double fHz = std::min(std::exp(smoothLogFreq), sr * 0.485);
        if (spec.type == FilterType::LowShelf || spec.type == FilterType::LowCut) {
            soloMakeupGain = 1.15;
            for (int ch = 0; ch < 2; ++ch) {
                for (int st = 0; st < 2; ++st) {
                    soloTransFilter[ch][st].update(FilterType::HighCut, fHz, 0.70710678, 0.0, sr, analogMatchedHF);
                    soloTonalFilter[ch][st].update(FilterType::HighCut, fHz, 0.70710678, 0.0, sr, analogMatchedHF);
                }
                scFilterTrans[ch].update(FilterType::HighCut, fHz, 0.70710678, 0.0, sr, analogMatchedHF);
                scFilterTonal[ch].update(FilterType::HighCut, fHz, 0.70710678, 0.0, sr, analogMatchedHF);
            }
        } else if (spec.type == FilterType::HighShelf || spec.type == FilterType::HighCut) {
            soloMakeupGain = 1.15;
            for (int ch = 0; ch < 2; ++ch) {
                for (int st = 0; st < 2; ++st) {
                    soloTransFilter[ch][st].update(FilterType::LowCut, fHz, 0.70710678, 0.0, sr, analogMatchedHF);
                    soloTonalFilter[ch][st].update(FilterType::LowCut, fHz, 0.70710678, 0.0, sr, analogMatchedHF);
                }
                scFilterTrans[ch].update(FilterType::LowCut, fHz, 0.70710678, 0.0, sr, analogMatchedHF);
                scFilterTonal[ch].update(FilterType::LowCut, fHz, 0.70710678, 0.0, sr, analogMatchedHF);
            }
        } else {
            const double qIso = std::clamp(smoothQ * 1.15, 0.55, 14.0);
            soloMakeupGain = std::min(2.8, 1.0 + 0.34 * std::sqrt(std::max(0.0, qIso - 0.45)));
            const double scQ = std::clamp(smoothQ, 0.65, 10.0);
            for (int ch = 0; ch < 2; ++ch) {
                for (int st = 0; st < 2; ++st) {
                    soloTransFilter[ch][st].updateBandPass(fHz, qIso, sr);
                    soloTonalFilter[ch][st].updateBandPass(fHz, qIso, sr);
                }
                scFilterTrans[ch].updateBandPass(fHz, scQ, sr);
                scFilterTonal[ch].updateBandPass(fHz, scQ, sr);
            }
        }
        lastSoloLogFreq = smoothLogFreq;
        lastSoloQ = smoothQ;
        lastSoloType = spec.type;
    }

    double sr = 48000.0;
    bool initialized = false;
    bool analogMatchedHF = true;
    BandSpec spec{};
    BandDynParams transDynParams{};
    BandDynParams tonalDynParams{};
    SidechainScope scope = SidechainScope::InBand;
    SidechainSource source = SidechainSource::Split;
    SidechainScope lastScScope = SidechainScope::InBand;
    SidechainSource lastScSource = SidechainSource::Split;

    FilterType activeType = FilterType::Bell;
    FilterType lastSoloType = FilterType::Bell;
    int activeSlope = 1;
    StereoMode activeTransStereoMode = StereoMode::Stereo;
    StereoMode activeTonalStereoMode = StereoMode::Stereo;
    StereoMode targetTransStereoMode = StereoMode::Stereo;
    StereoMode targetTonalStereoMode = StereoMode::Stereo;

    double paramSmooth = 0.0035;
    double enableSmooth = 0.003;
    double dynSmooth = 0.01;
    double topologyStep = 0.006;

    double smoothEnable = 0.0;
    double topologyFade = 1.0;

    double targetLogFreq = 6.907755;
    double targetQ = 1.0;
    double targetTransGain = 0.0;
    double targetTonalGain = 0.0;
    double targetTransPan = 0.0;
    double targetTransWidth = 100.0;
    double targetTonalPan = 0.0;
    double targetTonalWidth = 100.0;

    double smoothLogFreq = 6.907755;
    double smoothQ = 1.0;
    double smoothTransGain = 0.0;
    double smoothTonalGain = 0.0;
    double smoothTransPan = 0.0;
    double smoothTransWidth = 100.0;
    double smoothTonalPan = 0.0;
    double smoothTonalWidth = 100.0;

    double lastCoeffLogFreq = -1.0;
    double lastCoeffQ = -1.0;
    double lastCoeffTransGain = 999.0;
    double lastCoeffTonalGain = 999.0;
    bool lastCoeffAnalogHF = true;
    double lastSoloLogFreq = -1.0;
    double lastSoloQ = -1.0;
    int subBlockCounter = 0;

    double attCoeffTrans = 0.99;
    double relCoeffTrans = 0.999;
    double attCoeffTonal = 0.995;
    double relCoeffTonal = 0.9994;
    double envEnergyTrans = 0.0;
    double envEnergyTonal = 0.0;
    double smoothTransDynDb = 0.0;
    double smoothTonalDynDb = 0.0;
    double lastTransGainDeltaDb = 0.0;
    double lastTonalGainDeltaDb = 0.0;
    double lastTransEnvDb = -120.0, lastTonalEnvDb = -120.0, autoTransThrDb = -30.0, autoTonalThrDb = -30.0, autoThrCoef = 1.0e-5;
    double soloMakeupGain = 1.0;
    std::array<CascadedFilter64, 2> transFilter;
    std::array<CascadedFilter64, 2> tonalFilter;
    std::array<ZeroPhaseBandSplitter64, 2> imgSplitTrans;
    std::array<ZeroPhaseBandSplitter64, 2> imgSplitTonal;
    std::array<std::array<Biquad64, 2>, 2> soloTransFilter;
    std::array<std::array<Biquad64, 2>, 2> soloTonalFilter;
    std::array<Biquad64, 2> scFilterTrans;
    std::array<Biquad64, 2> scFilterTonal;
};

} // namespace fidiu
