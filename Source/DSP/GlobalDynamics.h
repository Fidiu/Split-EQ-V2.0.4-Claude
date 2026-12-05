#pragma once
#include <atomic>
#include <cmath>
#include <algorithm>

namespace fidiu {

struct GlobalTrackingBypassBus {
    static std::atomic<bool>& state() noexcept {
        static auto* bypassed = new std::atomic<bool>{ false };
        return *bypassed;
    }
};

struct GlobalDynChannel {
    bool enabled = false;
    bool expand = false;
    double thresholdDb = -16.0;
    double ratio = 2.5;
    double rangeDb = 6.0;
    double attackMs = 8.0;
    double releaseMs = 100.0;
};

/**
 * 64-bit Mastering-Grade Global Transient & Tonal Dynamics Processor.
 * - Precomputed attack/release coefficients (zero per-sample std::exp() overhead).
 * - Stereo-linked RMS energy detection with 4 dB smooth quadratic soft knee.
 * - Click-free gain smoothing across enable/disable and mode transitions.
 */
class GlobalDynamics64 {
public:
    void prepare(double sampleRate) noexcept {
        sr = std::max(8000.0, sampleRate);
        gainSmooth = 1.0 - std::exp(-1.0 / std::max(1.0, 0.004 * sr)); // 4 ms click-free gain ramp
        tEnergy = 0.0;
        nEnergy = 0.0;
        smoothTransGainLin = 1.0;
        smoothTonalGainLin = 1.0;
        lastTransDeltaDb = 0.0;
        lastTonalDeltaDb = 0.0;
        cachedTransAttMs = -1.0;
        cachedTransRelMs = -1.0;
        cachedTonalAttMs = -1.0;
        cachedTonalRelMs = -1.0;
    }

    inline void processStereo(double& tL, double& tR, double& nL, double& nR,
                              const GlobalDynChannel& tCfg, const GlobalDynChannel& nCfg) noexcept {
        constexpr double kDbToLn = 0.1151292546497022842; // ln(10) / 20

        // Refresh cached coefficients only when attack/release parameters actually change
        if (std::abs(tCfg.attackMs - cachedTransAttMs) > 1e-6 || std::abs(tCfg.releaseMs - cachedTransRelMs) > 1e-6) {
            cachedTransAttMs = tCfg.attackMs;
            cachedTransRelMs = tCfg.releaseMs;
            tAttCoeff = std::exp(-1.0 / std::max(1.0, std::max(1.0, tCfg.attackMs) * 0.001 * sr));
            tRelCoeff = std::exp(-1.0 / std::max(1.0, std::max(15.0, tCfg.releaseMs) * 0.001 * sr));
        }
        if (std::abs(nCfg.attackMs - cachedTonalAttMs) > 1e-6 || std::abs(nCfg.releaseMs - cachedTonalRelMs) > 1e-6) {
            cachedTonalAttMs = nCfg.attackMs;
            cachedTonalRelMs = nCfg.releaseMs;
            nAttCoeff = std::exp(-1.0 / std::max(1.0, std::max(2.0, nCfg.attackMs) * 0.001 * sr));
            nRelCoeff = std::exp(-1.0 / std::max(1.0, std::max(20.0, nCfg.releaseMs) * 0.001 * sr));
        }

        // Transient Global Dynamics
        double targetTransGain = 1.0;
        if (tCfg.enabled) {
            const double deltaDb = computeDeltaDb(0.5 * (tL * tL + tR * tR), tEnergy, tAttCoeff, tRelCoeff, tCfg);
            lastTransDeltaDb = deltaDb;
            targetTransGain = std::exp(deltaDb * kDbToLn);
        } else {
            tEnergy *= 0.995;
            lastTransDeltaDb *= 0.95;
            if (std::abs(lastTransDeltaDb) < 1e-4) lastTransDeltaDb = 0.0;
        }
        smoothTransGainLin += (targetTransGain - smoothTransGainLin) * gainSmooth;
        tL *= smoothTransGainLin;
        tR *= smoothTransGainLin;

        // Tonal Global Dynamics
        double targetTonalGain = 1.0;
        if (nCfg.enabled) {
            const double deltaDb = computeDeltaDb(0.5 * (nL * nL + nR * nR), nEnergy, nAttCoeff, nRelCoeff, nCfg);
            lastTonalDeltaDb = deltaDb;
            targetTonalGain = std::exp(deltaDb * kDbToLn);
        } else {
            nEnergy *= 0.995;
            lastTonalDeltaDb *= 0.95;
            if (std::abs(lastTonalDeltaDb) < 1e-4) lastTonalDeltaDb = 0.0;
        }
        smoothTonalGainLin += (targetTonalGain - smoothTonalGainLin) * gainSmooth;
        nL *= smoothTonalGainLin;
        nR *= smoothTonalGainLin;
    }

    double getTransientDeltaDb() const noexcept { return lastTransDeltaDb; }
    double getTonalDeltaDb() const noexcept { return lastTonalDeltaDb; }

private:
    double sr = 48000.0;
    double gainSmooth = 0.005;
    double tEnergy = 0.0;
    double nEnergy = 0.0;
    double smoothTransGainLin = 1.0;
    double smoothTonalGainLin = 1.0;
    double lastTransDeltaDb = 0.0;
    double lastTonalDeltaDb = 0.0;

    double cachedTransAttMs = -1.0;
    double cachedTransRelMs = -1.0;
    double cachedTonalAttMs = -1.0;
    double cachedTonalRelMs = -1.0;
    double tAttCoeff = 0.99;
    double tRelCoeff = 0.999;
    double nAttCoeff = 0.995;
    double nRelCoeff = 0.9995;

    static inline double computeDeltaDb(double energy, double& envEnergy,
                                        double a, double r, const GlobalDynChannel& cfg) noexcept {
        envEnergy = (energy > envEnergy)
            ? (a * envEnergy + (1.0 - a) * energy)
            : (r * envEnergy + (1.0 - r) * energy);
        const double rms = std::sqrt(std::max(0.0, envEnergy));
        const double envDb = 20.0 * std::log10(std::max(1e-7, rms));

        // 4 dB smooth quadratic soft knee
        constexpr double kneeDb = 4.0;
        constexpr double halfKnee = 2.0;
        const double diff = envDb - cfg.thresholdDb;
        double over = 0.0;
        if (diff >= halfKnee) {
            over = diff;
        } else if (diff > -halfKnee) {
            const double x = diff + halfKnee;
            over = (x * x) / (2.0 * kneeDb);
        }
        const double delta = std::min(cfg.rangeDb, over * (1.0 - 1.0 / std::max(1.01, cfg.ratio)));
        return cfg.expand ? delta : -delta;
    }
};

} // namespace fidiu
