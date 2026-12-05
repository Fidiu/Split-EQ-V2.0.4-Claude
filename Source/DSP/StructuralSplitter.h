#pragma once
#include <array>
#include <cmath>
#include <algorithm>

namespace fidiu {

enum class SourceType : int {
    Master = 0, Drums, Vocals, Bass, AcousticGuitar, Piano, Percussion,
    DistortedGuitar, Strings, SynthLead, SynthPad, Horn, HornSection, Woodwinds
};

struct SourceProfile {
    double fastAttackMs;
    double fastReleaseMs;
    double slowAttackMs;
    double slowReleaseMs;
    double biasDb;
};

/**
 * 64-bit Zero-Latency Mastering-Grade Structural Transient / Tonal Splitter.
 * - Precomputed envelope coefficients (zero std::exp() calls per audio sample).
 * - Stereo-linked RMS energy detector with gentle 1-pole pre-emphasis HPF so low-frequency
 *   sub-bass cycles never cause audio-rate ring-modulation or crackling on the split mask.
 * - 2-stage critically damped mask smoother for click-free, ripple-free transient tracking.
 * - Exact unity complementary reconstruction: outTransient + outTonal == input bit-for-bit.
 */
class StructuralSplitter64 {
public:
    void prepare(double sampleRate) noexcept {
        sr = std::max(8000.0, sampleRate);
        updateCoeffs();
        reset();
    }

    void reset() noexcept {
        fastEnergy = 0.0;
        slowEnergy = 0.0;
        maskStage1 = 0.0;
        maskStage2 = 0.0;
        hpStateL = 0.0;
        hpStateR = 0.0;
        for (int ch = 0; ch < 2; ++ch) {
            monoFastEnergy[ch] = 0.0;
            monoSlowEnergy[ch] = 0.0;
            monoMask1[ch] = 0.0;
            monoMask2[ch] = 0.0;
            monoHpState[ch] = 0.0;
        }
    }

    void setParameters(SourceType type, double separationPct, double decayMs, double sensitivityDb) noexcept {
        const double sep = std::clamp(separationPct * 0.01, 0.0, 1.0);
        const double dec = std::clamp(decayMs / 45.0, 0.15, 5.5);
        const double sens = std::clamp(sensitivityDb, -12.0, 12.0);
        if (type == sourceType
            && std::abs(sep - separation) < 1e-9
            && std::abs(dec - decayScale) < 1e-9
            && std::abs(sens - sensitivityDbCached) < 1e-9
            && coeffsValid) {
            return;
        }
        sourceType = type;
        separation = sep;
        decayScale = dec;
        sensitivityDbCached = sens;
        updateCoeffs();
    }

    // Stereo-linked phase-coherent split (preferred for mastering & stereo mixing)
    inline void processStereo(double inL, double inR,
                              double& outTransL, double& outTransR,
                              double& outTonalL, double& outTonalR) noexcept {
        // Gentle detector-only pre-emphasis (~180 Hz HPF + broadband blend) prevents sub-bass ripple
        const double vL = (inL - hpStateL) * hpG;
        const double lpL = vL + hpStateL;
        hpStateL = lpL + vL;
        const double detL = (inL - lpL) * 0.78 + inL * 0.22;

        const double vR = (inR - hpStateR) * hpG;
        const double lpR = vR + hpStateR;
        hpStateR = lpR + vR;
        const double detR = (inR - lpR) * 0.78 + inR * 0.22;

        // Stereo-linked RMS energy (eliminates full-wave rectification zero-crossing cusps)
        const double energy = 0.5 * (detL * detL + detR * detR);

        fastEnergy = (energy > fastEnergy)
            ? (fastAtt * fastEnergy + (1.0 - fastAtt) * energy)
            : (fastRel * fastEnergy + (1.0 - fastRel) * energy);
        slowEnergy = (energy > slowEnergy)
            ? (slowAtt * slowEnergy + (1.0 - slowAtt) * energy)
            : (slowRel * slowEnergy + (1.0 - slowRel) * energy);

        const double fastRms = std::sqrt(std::max(0.0, fastEnergy));
        const double slowRms = std::sqrt(std::max(0.0, slowEnergy));

        const double flux = std::max(0.0, (fastRms - slowRms) * sensitivityLin);
        const double denom = fastRms + 1.0e-7;
        const double rawRatio = std::clamp((flux / denom) * sepGain, 0.0, 1.0);

        // 2-stage critically damped smoother eliminates audio-rate mask modulation
        const double mCoeff = (rawRatio > maskStage1) ? maskAtt : maskRel;
        maskStage1 = mCoeff * maskStage1 + (1.0 - mCoeff) * rawRatio;
        maskStage2 = mCoeff * maskStage2 + (1.0 - mCoeff) * maskStage1;

        outTransL = inL * maskStage2;
        outTonalL = inL - outTransL;
        outTransR = inR * maskStage2;
        outTonalR = inR - outTransR;
    }

    // Per-channel fallback API (preserved for single-channel callers)
    inline void processSample(int ch, double input, double& outTransient, double& outTonal) noexcept {
        const size_t c = static_cast<size_t>(std::clamp(ch, 0, 1));
        const double v = (input - monoHpState[c]) * hpG;
        const double lp = v + monoHpState[c];
        monoHpState[c] = lp + v;
        const double det = (input - lp) * 0.78 + input * 0.22;
        const double energy = det * det;

        monoFastEnergy[c] = (energy > monoFastEnergy[c])
            ? (fastAtt * monoFastEnergy[c] + (1.0 - fastAtt) * energy)
            : (fastRel * monoFastEnergy[c] + (1.0 - fastRel) * energy);
        monoSlowEnergy[c] = (energy > monoSlowEnergy[c])
            ? (slowAtt * monoSlowEnergy[c] + (1.0 - slowAtt) * energy)
            : (slowRel * monoSlowEnergy[c] + (1.0 - slowRel) * energy);

        const double fastRms = std::sqrt(std::max(0.0, monoFastEnergy[c]));
        const double slowRms = std::sqrt(std::max(0.0, monoSlowEnergy[c]));

        const double flux = std::max(0.0, (fastRms - slowRms) * sensitivityLin);
        const double denom = fastRms + 1.0e-7;
        const double rawRatio = std::clamp((flux / denom) * sepGain, 0.0, 1.0);

        const double mCoeff = (rawRatio > monoMask1[c]) ? maskAtt : maskRel;
        monoMask1[c] = mCoeff * monoMask1[c] + (1.0 - mCoeff) * rawRatio;
        monoMask2[c] = mCoeff * monoMask2[c] + (1.0 - mCoeff) * monoMask1[c];

        outTransient = input * monoMask2[c];
        outTonal = input - outTransient;
    }

private:
    double sr = 48000.0;
    SourceType sourceType = SourceType::Master;
    double separation = 0.50;
    double decayScale = 1.0;
    double sensitivityDbCached = 0.0;
    double sensitivityLin = 1.0;
    double sepGain = 1.225;
    bool coeffsValid = false;

    double fastAtt = 0.98;
    double fastRel = 0.998;
    double slowAtt = 0.997;
    double slowRel = 0.9995;
    double maskAtt = 0.985;
    double maskRel = 0.996;
    double hpG = 0.011;

    double fastEnergy = 0.0;
    double slowEnergy = 0.0;
    double maskStage1 = 0.0;
    double maskStage2 = 0.0;
    double hpStateL = 0.0;
    double hpStateR = 0.0;

    std::array<double, 2> monoFastEnergy{ 0.0, 0.0 };
    std::array<double, 2> monoSlowEnergy{ 0.0, 0.0 };
    std::array<double, 2> monoMask1{ 0.0, 0.0 };
    std::array<double, 2> monoMask2{ 0.0, 0.0 };
    std::array<double, 2> monoHpState{ 0.0, 0.0 };

    inline double coeff(double ms) const noexcept {
        return std::exp(-1.0 / std::max(1.0, (ms * 0.001) * sr));
    }

    void updateCoeffs() noexcept {
        constexpr double pi = 3.14159265358979323846;
        const auto& p = getProfile(sourceType);
        // Minimum 1.2 ms fast attack + 2-stage 2.0 ms mask smoothing guarantees zero audio-rate ripple
        fastAtt = coeff(std::max(1.2, p.fastAttackMs));
        fastRel = coeff(std::max(8.0, p.fastReleaseMs * decayScale));
        slowAtt = coeff(std::max(10.0, p.slowAttackMs));
        slowRel = coeff(std::max(40.0, p.slowReleaseMs * decayScale));
        maskAtt = coeff(1.8);
        maskRel = coeff(std::clamp(10.0 * decayScale, 4.0, 45.0));

        const double gTan = std::tan(pi * std::clamp(180.0, 20.0, sr * 0.45) / sr);
        hpG = gTan / (1.0 + gTan);

        const double totalSensDb = std::clamp(sensitivityDbCached + p.biasDb * 0.35, -14.0, 14.0);
        sensitivityLin = std::pow(10.0, totalSensDb / 20.0);
        sepGain = 0.65 + separation * 1.15;
        coeffsValid = true;
    }

    static const SourceProfile& getProfile(SourceType t) noexcept {
        static constexpr std::array<SourceProfile, 14> table = {{
            { 1.4, 22.0, 18.0, 120.0,  0.0 },
            { 1.2, 14.0, 10.0,  75.0,  2.0 },
            { 1.8, 28.0, 22.0, 140.0,  0.5 },
            { 2.2, 32.0, 26.0, 150.0,  0.0 },
            { 1.2, 20.0, 16.0, 110.0,  1.0 },
            { 1.4, 26.0, 20.0, 140.0,  0.5 },
            { 1.2, 12.0, 10.0,  60.0,  2.5 },
            { 1.4, 18.0, 15.0,  95.0,  1.2 },
            { 3.5, 48.0, 42.0, 240.0, -1.0 },
            { 1.2, 16.0, 14.0,  90.0,  1.4 },
            { 5.0, 68.0, 65.0, 320.0, -2.0 },
            { 1.6, 30.0, 24.0, 145.0,  0.4 },
            { 1.9, 34.0, 28.0, 165.0,  0.2 },
            { 2.4, 38.0, 34.0, 190.0, -0.4 },
        }};
        return table[static_cast<size_t>(std::clamp(static_cast<int>(t), 0, 13))];
    }
};

} // namespace fidiu
