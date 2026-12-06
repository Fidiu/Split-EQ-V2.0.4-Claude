#pragma once
#include "BandCount.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include "DynamicSplitBand.h"
#include "StructuralSplitter.h"

namespace fidiu {

enum class AnalyzeProfile : int {
    AutoDetect = 0,
    FullMixMaster,
    DrumsBus,
    Kick,
    Snare,
    Clap,
    HatsCymbals,
    Percussion,
    Bass,
    Vocals,
    AcousticGuitar,
    DistortedGuitar,
    Piano,
    SynthLead,
    SynthPad,
    Strings,
    BrassWoodwinds,
    Count
};

static constexpr int kNumAnalyzeProfiles = static_cast<int>(AnalyzeProfile::Count);

inline const char* getAnalyzeProfileName(AnalyzeProfile profile, bool romanian) noexcept {
    static constexpr const char* kNamesEn[kNumAnalyzeProfiles] = {
        "Auto Detect",
        "Full Mix / Master",
        "Drums Bus",
        "Kick",
        "Snare",
        "Clap",
        "Hats / Cymbals",
        "Percussion",
        "Bass",
        "Vocals",
        "Acoustic Guitar",
        "Distorted Guitar",
        "Piano",
        "Synth Lead",
        "Synth Pad",
        "Strings",
        "Brass / Woodwinds"
    };
    static constexpr const char* kNamesRo[kNumAnalyzeProfiles] = {
        "Detectare Automată",
        "Full Mix / Master",
        "Bus Tobe (Drums)",
        "Kick",
        "Snare",
        "Clap",
        "Cinele / Hi-Hats",
        "Percuție",
        "Bas (Bass)",
        "Voce (Vocals)",
        "Chitară Acustică",
        "Chitară Distorsionată",
        "Pian",
        "Synth Lead",
        "Synth Pad",
        "Coarde (Strings)",
        "Suflători (Brass/Winds)"
    };
    const int idx = std::clamp(static_cast<int>(profile), 0, kNumAnalyzeProfiles - 1);
    return romanian ? kNamesRo[idx] : kNamesEn[idx];
}

struct AnalyzedBandPlan {
    int bandIndex = 0;
    bool enabled = false;
    FilterType type = FilterType::Bell;
    double freqHz = 1000.0;
    double q = 1.2;
    int slopeIndex = 1;
    double baseTransGainDb = 0.0;
    double baseTonalGainDb = 0.0;
    StereoMode stereoMode = StereoMode::Stereo;
    bool separateTonalStereo = false;
    StereoMode tonalStereoMode = StereoMode::Stereo;
    bool dynTransEnabled = false;
    DynamicsMode dynTransMode = DynamicsMode::Compress;
    double baseDynTransRangeDb = 0.0;
    double dynTransThreshDb = -18.0;
    double dynTransRatio = 2.5;
    bool dynTonalEnabled = false;
    DynamicsMode dynTonalMode = DynamicsMode::Compress;
    double baseDynTonalRangeDb = 0.0;
    double dynTonalThreshDb = -18.0;
    double dynTonalRatio = 2.5;
    SidechainScope scScope = SidechainScope::InBand;
    SidechainSource scSource = SidechainSource::Split;
};

struct AnalyzeSolution {
    bool valid = false;
    AnalyzeProfile appliedProfile = AnalyzeProfile::FullMixMaster;
    int confidencePct = 85;
    SourceType recommendedSourceType = SourceType::Master;
    float recommendedSeparation = 55.0f;
    float recommendedDecayMs = 45.0f;
    float recommendedSensitivityDb = 0.0f;
    std::array<AnalyzedBandPlan, kNumBands> bands{};
};

struct PeerAnalyzeSnapshot {
    uint64_t instanceId = 0;
    AnalyzeProfile role = AnalyzeProfile::FullMixMaster;
    bool hasSpectrum = false;
    std::array<float, 256> combinedDb{};
    std::array<float, 256> tonalDb{};
};

struct PeerUnmaskInstruction {
    uint64_t targetInstanceId = 0;
    AnalyzedBandPlan bandPlan{};
};

/**
 * Deterministic Zero-Latency Psychoacoustic Smart Analyze Engine for Fidiu Split EQ V2.0.1.
 * - Lock-free Welford spectral accumulation with -60 dBFS silence gating.
 * - Automatic source classification & surgical Transient/Tonal EQ + Dynamics generation.
 * - Cross-instance ERB unmasking across active DAW plugin instances (All Tracks mode).
 */
class SmartAnalyzeEngine {
public:
    static constexpr size_t kNumBins = 256;

    void prepare(double sampleRate) noexcept {
        sr = std::max(8000.0, sampleRate);
        envCoeff = 1.0 - std::exp(-1.0 / std::max(1.0, 0.015 * sr));
        resetStats();
    }

    void startCapture(AnalyzeProfile profile, bool allTracks, bool continuousLearn) noexcept {
        requestedProfile.store(static_cast<int>(profile), std::memory_order_relaxed);
        allTracksMode.store(allTracks, std::memory_order_relaxed);
        continuousMode.store(continuousLearn, std::memory_order_relaxed);

        const double winSec = (allTracks || profile == AnalyzeProfile::FullMixMaster) ? 6.0 : 3.0;
        targetWindowSec.store(winSec, std::memory_order_relaxed);

        resetStats();
        waitingForAudio.store(true, std::memory_order_relaxed);
        autoReadyTriggered.store(false, std::memory_order_relaxed);
        prelimReady.store(false, std::memory_order_relaxed);
        capturing.store(true, std::memory_order_release);
    }

    void stopCapture() noexcept {
        capturing.store(false, std::memory_order_release);
        waitingForAudio.store(false, std::memory_order_relaxed);
    }

    bool isCapturing() const noexcept { return capturing.load(std::memory_order_acquire); }
    bool isWaitingForAudio() const noexcept { return waitingForAudio.load(std::memory_order_relaxed); }
    bool isAllTracksMode() const noexcept { return allTracksMode.load(std::memory_order_relaxed); }
    bool isContinuousLearn() const noexcept { return continuousMode.load(std::memory_order_relaxed); }
    double getTargetWindowSeconds() const noexcept { return targetWindowSec.load(std::memory_order_relaxed); }
    double getActiveSeconds() const noexcept { return activeSec.load(std::memory_order_relaxed); }

    float getProgress01() const noexcept {
        const double win = std::max(0.5, targetWindowSec.load(std::memory_order_relaxed));
        const double act = activeSec.load(std::memory_order_relaxed);
        if (continuousMode.load(std::memory_order_relaxed)) {
            return static_cast<float>(std::min(1.0, act / win));
        }
        return static_cast<float>(std::clamp(act / win, 0.0, 1.0));
    }

    AnalyzeProfile getRequestedProfile() const noexcept {
        const int idx = std::clamp(requestedProfile.load(std::memory_order_relaxed), 0, kNumAnalyzeProfiles - 1);
        return static_cast<AnalyzeProfile>(idx);
    }

    bool hasPreliminaryResult() const noexcept { return prelimReady.load(std::memory_order_acquire); }
    AnalyzeProfile getPreliminaryProfile() const noexcept {
        return static_cast<AnalyzeProfile>(std::clamp(prelimProfile.load(std::memory_order_relaxed), 1, kNumAnalyzeProfiles - 1));
    }
    int getPreliminaryConfidence() const noexcept {
        return std::clamp(prelimConfidence.load(std::memory_order_relaxed), 50, 99);
    }

    bool consumeAutoReadyTrigger() noexcept {
        return autoReadyTriggered.exchange(false, std::memory_order_acq_rel);
    }

    // Called from audio thread (zero locks, zero allocations)
    inline void processSample(double dryTL, double dryTR, double dryNL, double dryNR) noexcept {
        if (!capturing.load(std::memory_order_acquire)) return;

        const double inL = dryTL + dryNL;
        const double inR = dryTR + dryNR;
        const double sq = 0.5 * (inL * inL + inR * inR);
        blockEnergyEnv += (sq - blockEnergyEnv) * envCoeff;

        // -60 dBFS silence gate (1e-6 power)
        if (blockEnergyEnv < 1.0e-6) {
            waitingForAudio.store(true, std::memory_order_relaxed);
            return;
        }

        waitingForAudio.store(false, std::memory_order_relaxed);
        const double tSq = 0.5 * (dryTL * dryTL + dryTR * dryTR);
        const double nSq = 0.5 * (dryNL * dryNL + dryNR * dryNR);
        transEnergyAccum += tSq;
        tonalEnergyAccum += nSq;
        activeSampleCount += 1;

        const double sec = static_cast<double>(activeSampleCount) / sr;
        activeSec.store(sec, std::memory_order_relaxed);

        if (!continuousMode.load(std::memory_order_relaxed)
            && sec >= targetWindowSec.load(std::memory_order_relaxed)) {
            autoReadyTriggered.store(true, std::memory_order_release);
        }
    }

    // Called from UI timer thread with 256-bin log-spaced FFT frames
    void pushSpectrumFrame(const std::array<float, kNumBins>& transDb,
                           const std::array<float, kNumBins>& tonalDb,
                           const std::array<float, kNumBins>& combinedDb) noexcept {
        if (!capturing.load(std::memory_order_acquire)) return;
        if (waitingForAudio.load(std::memory_order_relaxed)) return;

        ++frameCount;
        const double invN = 1.0 / static_cast<double>(frameCount);
        for (size_t i = 0; i < kNumBins; ++i) {
            meanTransDb[i] += (static_cast<double>(transDb[i]) - meanTransDb[i]) * invN;
            meanTonalDb[i] += (static_cast<double>(tonalDb[i]) - meanTonalDb[i]) * invN;
            meanCombDb[i]  += (static_cast<double>(combinedDb[i]) - meanCombDb[i]) * invN;
        }

        if (activeSec.load(std::memory_order_relaxed) >= 1.0 && !prelimReady.load(std::memory_order_relaxed)) {
            int conf = 78;
            const auto detected = classifySpectrum(conf);
            prelimProfile.store(static_cast<int>(detected), std::memory_order_relaxed);
            prelimConfidence.store(conf, std::memory_order_relaxed);
            prelimReady.store(true, std::memory_order_release);
        }
    }

    AnalyzeSolution computeSolution() const noexcept {
        AnalyzeSolution sol;
        sol.valid = true;

        int conf = 88;
        const AnalyzeProfile req = getRequestedProfile();
        sol.appliedProfile = (req == AnalyzeProfile::AutoDetect) ? classifySpectrum(conf) : req;
        sol.confidencePct = (req == AnalyzeProfile::AutoDetect) ? conf : 96;

        configureSourceFromProfile(sol.appliedProfile, sol);
        initDefaultBandLayout(sol.bands);

        // 1. Profile-tailored structural Transient/Tonal shaping
        applyProfileCurve(sol.appliedProfile, sol.bands);

        // 2. Surgical Tonal resonance cleanup in boxy (220-450 Hz) & harsh (2.2-4.5 kHz) zones
        if (frameCount > 0) {
            detectAndNotchTonalResonances(sol.bands);
        }

        return sol;
    }

    static AnalyzeProfile inferRoleFromMetadata(SourceType src, const char* trackNameUtf8) noexcept {
        if (trackNameUtf8 != nullptr && trackNameUtf8[0] != '\0') {
            std::string lower;
            for (const char* p = trackNameUtf8; *p != '\0'; ++p) {
                char c = *p;
                if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
                lower.push_back(c);
            }
            if (lower.find("kick") != std::string::npos || lower.find("bd") != std::string::npos) return AnalyzeProfile::Kick;
            if (lower.find("snare") != std::string::npos || lower.find("sd") != std::string::npos) return AnalyzeProfile::Snare;
            if (lower.find("clap") != std::string::npos) return AnalyzeProfile::Clap;
            if (lower.find("hat") != std::string::npos || lower.find("cymb") != std::string::npos || lower.find("oh") != std::string::npos) return AnalyzeProfile::HatsCymbals;
            if (lower.find("drum") != std::string::npos) return AnalyzeProfile::DrumsBus;
            if (lower.find("bass") != std::string::npos || lower.find("808") != std::string::npos || lower.find("sub") != std::string::npos) return AnalyzeProfile::Bass;
            if (lower.find("vox") != std::string::npos || lower.find("vocal") != std::string::npos || lower.find("voce") != std::string::npos || lower.find("lead") != std::string::npos) return AnalyzeProfile::Vocals;
            if (lower.find("acoust") != std::string::npos) return AnalyzeProfile::AcousticGuitar;
            if (lower.find("gtr") != std::string::npos || lower.find("guitar") != std::string::npos || lower.find("chitar") != std::string::npos) return AnalyzeProfile::DistortedGuitar;
            if (lower.find("piano") != std::string::npos || lower.find("keys") != std::string::npos) return AnalyzeProfile::Piano;
            if (lower.find("pad") != std::string::npos) return AnalyzeProfile::SynthPad;
            if (lower.find("synth") != std::string::npos) return AnalyzeProfile::SynthLead;
            if (lower.find("string") != std::string::npos) return AnalyzeProfile::Strings;
            if (lower.find("horn") != std::string::npos || lower.find("brass") != std::string::npos || lower.find("sax") != std::string::npos) return AnalyzeProfile::BrassWoodwinds;
        }

        switch (src) {
            case SourceType::Drums:           return AnalyzeProfile::DrumsBus;
            case SourceType::Vocals:          return AnalyzeProfile::Vocals;
            case SourceType::Bass:            return AnalyzeProfile::Bass;
            case SourceType::AcousticGuitar:  return AnalyzeProfile::AcousticGuitar;
            case SourceType::Piano:           return AnalyzeProfile::Piano;
            case SourceType::Percussion:      return AnalyzeProfile::Percussion;
            case SourceType::DistortedGuitar: return AnalyzeProfile::DistortedGuitar;
            case SourceType::Strings:         return AnalyzeProfile::Strings;
            case SourceType::SynthLead:       return AnalyzeProfile::SynthLead;
            case SourceType::SynthPad:        return AnalyzeProfile::SynthPad;
            case SourceType::Horn:
            case SourceType::HornSection:
            case SourceType::Woodwinds:       return AnalyzeProfile::BrassWoodwinds;
            case SourceType::Master:
            default:                          return AnalyzeProfile::FullMixMaster;
        }
    }

    static std::vector<PeerUnmaskInstruction> computeCrossInstanceUnmasking(const std::vector<PeerAnalyzeSnapshot>& snaps) {
        std::vector<PeerUnmaskInstruction> out;
        if (snaps.size() < 2) return out;

        const PeerAnalyzeSnapshot* kickSnap = nullptr;
        const PeerAnalyzeSnapshot* bassSnap = nullptr;
        const PeerAnalyzeSnapshot* vocalSnap = nullptr;

        for (const auto& s : snaps) {
            if (s.role == AnalyzeProfile::Kick) kickSnap = &s;
            else if (s.role == AnalyzeProfile::Bass) bassSnap = &s;
            else if (s.role == AnalyzeProfile::Vocals || s.role == AnalyzeProfile::SynthLead) vocalSnap = &s;
        }

        // Kick vs. Bass complementary ERB pocket (Band 7 = index 6)
        if (kickSnap != nullptr && bassSnap != nullptr && kickSnap->instanceId != bassSnap->instanceId) {
            double clashFreq = 62.0;
            if (kickSnap->hasSpectrum) {
                double maxLow = -120.0;
                for (size_t b = 20; b <= 62; ++b) { // ~35 Hz .. 135 Hz
                    if (kickSnap->combinedDb[b] > maxLow) {
                        maxLow = kickSnap->combinedDb[b];
                        clashFreq = binToFreq(b);
                    }
                }
            }

            PeerUnmaskInstruction bassPocket;
            bassPocket.targetInstanceId = bassSnap->instanceId;
            bassPocket.bandPlan.bandIndex = 6;
            bassPocket.bandPlan.enabled = true;
            bassPocket.bandPlan.type = FilterType::Bell;
            bassPocket.bandPlan.freqHz = std::clamp(clashFreq, 42.0, 125.0);
            bassPocket.bandPlan.q = 2.6;
            bassPocket.bandPlan.slopeIndex = 1;
            bassPocket.bandPlan.baseTransGainDb = 0.0;
            bassPocket.bandPlan.baseTonalGainDb = -2.4;
            bassPocket.bandPlan.dynTonalEnabled = true;
            bassPocket.bandPlan.dynTonalMode = DynamicsMode::Compress;
            bassPocket.bandPlan.baseDynTonalRangeDb = 3.2;
            bassPocket.bandPlan.dynTonalThreshDb = -18.0;
            bassPocket.bandPlan.dynTonalRatio = 3.0;
            bassPocket.bandPlan.scScope = SidechainScope::InBand;
            bassPocket.bandPlan.scSource = SidechainSource::Split;
            out.push_back(bassPocket);

            PeerUnmaskInstruction kickMud;
            kickMud.targetInstanceId = kickSnap->instanceId;
            kickMud.bandPlan.bandIndex = 6;
            kickMud.bandPlan.enabled = true;
            kickMud.bandPlan.type = FilterType::Bell;
            kickMud.bandPlan.freqHz = 250.0;
            kickMud.bandPlan.q = 2.0;
            kickMud.bandPlan.slopeIndex = 1;
            kickMud.bandPlan.baseTransGainDb = 0.0;
            kickMud.bandPlan.baseTonalGainDb = -2.2;
            out.push_back(kickMud);
        }

        // Vocals / Lead vs. Accompaniment Mid/Tonal pocket (Band 8 = index 7)
        if (vocalSnap != nullptr) {
            double presenceFreq = 2400.0;
            if (vocalSnap->hasSpectrum) {
                double maxMid = -120.0;
                for (size_t b = 128; b <= 205; ++b) { // ~800 Hz .. 4.5 kHz
                    if (vocalSnap->combinedDb[b] > maxMid) {
                        maxMid = vocalSnap->combinedDb[b];
                        presenceFreq = binToFreq(b);
                    }
                }
            }

            for (const auto& peer : snaps) {
                if (peer.instanceId == vocalSnap->instanceId) continue;
                if (peer.role == AnalyzeProfile::Kick || peer.role == AnalyzeProfile::Bass || peer.role == AnalyzeProfile::FullMixMaster) continue;

                PeerUnmaskInstruction unmask;
                unmask.targetInstanceId = peer.instanceId;
                unmask.bandPlan.bandIndex = 7;
                unmask.bandPlan.enabled = true;
                unmask.bandPlan.type = FilterType::Bell;
                unmask.bandPlan.freqHz = std::clamp(presenceFreq, 900.0, 4200.0);
                unmask.bandPlan.q = 1.65;
                unmask.bandPlan.slopeIndex = 1;
                unmask.bandPlan.stereoMode = StereoMode::Mid;
                unmask.bandPlan.baseTransGainDb = -0.5;
                unmask.bandPlan.baseTonalGainDb = -2.2;
                unmask.bandPlan.dynTonalEnabled = true;
                unmask.bandPlan.dynTonalMode = DynamicsMode::Compress;
                unmask.bandPlan.baseDynTonalRangeDb = 2.5;
                unmask.bandPlan.dynTonalThreshDb = -20.0;
                unmask.bandPlan.dynTonalRatio = 2.4;
                out.push_back(unmask);
            }
        }

        return out;
    }

private:
    double sr = 48000.0;
    double envCoeff = 0.0014;
    double blockEnergyEnv = 0.0;
    double transEnergyAccum = 0.0;
    double tonalEnergyAccum = 0.0;
    uint64_t activeSampleCount = 0;
    uint64_t frameCount = 0;

    std::array<double, kNumBins> meanTransDb{};
    std::array<double, kNumBins> meanTonalDb{};
    std::array<double, kNumBins> meanCombDb{};

    std::atomic<bool> capturing{ false };
    std::atomic<bool> waitingForAudio{ false };
    std::atomic<bool> allTracksMode{ false };
    std::atomic<bool> continuousMode{ false };
    std::atomic<int> requestedProfile{ 0 };
    std::atomic<double> targetWindowSec{ 3.0 };
    std::atomic<double> activeSec{ 0.0 };
    std::atomic<bool> autoReadyTriggered{ false };
    std::atomic<bool> prelimReady{ false };
    std::atomic<int> prelimProfile{ static_cast<int>(AnalyzeProfile::FullMixMaster) };
    std::atomic<int> prelimConfidence{ 82 };

    void resetStats() noexcept {
        blockEnergyEnv = 0.0;
        transEnergyAccum = 0.0;
        tonalEnergyAccum = 0.0;
        activeSampleCount = 0;
        frameCount = 0;
        activeSec.store(0.0, std::memory_order_relaxed);
        meanTransDb.fill(-72.0);
        meanTonalDb.fill(-72.0);
        meanCombDb.fill(-72.0);
    }

    static inline double binToFreq(size_t b) noexcept {
        const double norm = static_cast<double>(std::min(b, kNumBins - 1)) / static_cast<double>(kNumBins - 1);
        return 10.0 * std::pow(2000.0, norm);
    }

    double bandAvgDb(size_t b0, size_t b1) const noexcept {
        const size_t lo = std::min(b0, kNumBins - 1);
        const size_t hi = std::min(std::max(b0, b1), kNumBins - 1);
        double sum = 0.0;
        for (size_t i = lo; i <= hi; ++i) sum += meanCombDb[i];
        return sum / static_cast<double>(hi - lo + 1);
    }

    AnalyzeProfile classifySpectrum(int& outConfPct) const noexcept {
        if (frameCount == 0) {
            outConfPct = 76;
            return AnalyzeProfile::FullMixMaster;
        }

        const double subDb  = bandAvgDb(14, 52);   // 25 - 110 Hz
        const double lowMid = bandAvgDb(53, 102);  // 110 - 420 Hz
        const double midDb  = bandAvgDb(103, 175); // 420 - 2.6 kHz
        const double highDb = bandAvgDb(176, 236); // 2.6 - 14 kHz

        const double totalE = std::max(1.0e-12, transEnergyAccum + tonalEnergyAccum);
        const double transRatio = transEnergyAccum / totalE;

        if (transRatio > 0.34) {
            if (subDb > midDb + 6.0 && subDb > highDb + 8.0) {
                outConfPct = 91;
                return AnalyzeProfile::Kick;
            }
            if (highDb > subDb + 5.0 && highDb > lowMid + 4.0) {
                outConfPct = 90;
                return AnalyzeProfile::HatsCymbals;
            }
            if (midDb > subDb + 2.0 && transRatio > 0.42) {
                outConfPct = 88;
                return AnalyzeProfile::Snare;
            }
            outConfPct = 87;
            return AnalyzeProfile::DrumsBus;
        }

        if (subDb > midDb + 7.5 && subDb > highDb + 12.0) {
            outConfPct = 92;
            return AnalyzeProfile::Bass;
        }

        if (midDb > subDb + 5.5 && midDb > highDb + 3.5 && transRatio < 0.18) {
            outConfPct = 86;
            return AnalyzeProfile::Vocals;
        }

        if (highDb < lowMid - 14.0 && transRatio < 0.12) {
            outConfPct = 84;
            return AnalyzeProfile::SynthPad;
        }

        outConfPct = 85;
        return AnalyzeProfile::FullMixMaster;
    }

    static void configureSourceFromProfile(AnalyzeProfile prof, AnalyzeSolution& sol) noexcept {
        switch (prof) {
            case AnalyzeProfile::Kick:
            case AnalyzeProfile::Snare:
            case AnalyzeProfile::Clap:
            case AnalyzeProfile::HatsCymbals:
            case AnalyzeProfile::DrumsBus:
                sol.recommendedSourceType = SourceType::Drums;
                sol.recommendedSeparation = 78.0f;
                sol.recommendedDecayMs = 24.0f;
                sol.recommendedSensitivityDb = 1.5f;
                break;
            case AnalyzeProfile::Percussion:
                sol.recommendedSourceType = SourceType::Percussion;
                sol.recommendedSeparation = 84.0f;
                sol.recommendedDecayMs = 18.0f;
                sol.recommendedSensitivityDb = 2.0f;
                break;
            case AnalyzeProfile::Bass:
                sol.recommendedSourceType = SourceType::Bass;
                sol.recommendedSeparation = 70.0f;
                sol.recommendedDecayMs = 38.0f;
                sol.recommendedSensitivityDb = 0.0f;
                break;
            case AnalyzeProfile::Vocals:
                sol.recommendedSourceType = SourceType::Vocals;
                sol.recommendedSeparation = 64.0f;
                sol.recommendedDecayMs = 50.0f;
                sol.recommendedSensitivityDb = 0.5f;
                break;
            case AnalyzeProfile::AcousticGuitar:
                sol.recommendedSourceType = SourceType::AcousticGuitar;
                sol.recommendedSeparation = 74.0f;
                sol.recommendedDecayMs = 32.0f;
                sol.recommendedSensitivityDb = 1.0f;
                break;
            case AnalyzeProfile::DistortedGuitar:
                sol.recommendedSourceType = SourceType::DistortedGuitar;
                sol.recommendedSeparation = 72.0f;
                sol.recommendedDecayMs = 28.0f;
                sol.recommendedSensitivityDb = 1.0f;
                break;
            case AnalyzeProfile::Piano:
                sol.recommendedSourceType = SourceType::Piano;
                sol.recommendedSeparation = 68.0f;
                sol.recommendedDecayMs = 44.0f;
                sol.recommendedSensitivityDb = 0.5f;
                break;
            case AnalyzeProfile::SynthLead:
                sol.recommendedSourceType = SourceType::SynthLead;
                sol.recommendedSeparation = 74.0f;
                sol.recommendedDecayMs = 28.0f;
                sol.recommendedSensitivityDb = 1.0f;
                break;
            case AnalyzeProfile::SynthPad:
                sol.recommendedSourceType = SourceType::SynthPad;
                sol.recommendedSeparation = 52.0f;
                sol.recommendedDecayMs = 92.0f;
                sol.recommendedSensitivityDb = -1.5f;
                break;
            case AnalyzeProfile::Strings:
                sol.recommendedSourceType = SourceType::Strings;
                sol.recommendedSeparation = 56.0f;
                sol.recommendedDecayMs = 74.0f;
                sol.recommendedSensitivityDb = -1.0f;
                break;
            case AnalyzeProfile::BrassWoodwinds:
                sol.recommendedSourceType = SourceType::HornSection;
                sol.recommendedSeparation = 68.0f;
                sol.recommendedDecayMs = 42.0f;
                sol.recommendedSensitivityDb = 0.2f;
                break;
            case AnalyzeProfile::FullMixMaster:
            case AnalyzeProfile::AutoDetect:
            case AnalyzeProfile::Count:
            default:
                sol.recommendedSourceType = SourceType::Master;
                sol.recommendedSeparation = 62.0f;
                sol.recommendedDecayMs = 42.0f;
                sol.recommendedSensitivityDb = 0.0f;
                break;
        }
    }

    static void initDefaultBandLayout(std::array<AnalyzedBandPlan, kNumBands>& bands) noexcept {
        static constexpr double kFreqs[8] = { 30.0, 95.0, 280.0, 1400.0, 3400.0, 10500.0, 180.0, 5600.0 };
        static constexpr FilterType kTypes[8] = {
            FilterType::LowCut, FilterType::Bell, FilterType::Bell, FilterType::Bell,
            FilterType::Bell, FilterType::HighShelf, FilterType::Bell, FilterType::Bell
        };
        for (int i = 0; i < kLegacyBands; ++i) {
            auto& b = bands[static_cast<size_t>(i)];
            b = AnalyzedBandPlan{};
            b.bandIndex = i;
            b.enabled = false;
            b.type = kTypes[i];
            b.freqHz = kFreqs[i];
            b.q = (i == 0 || i == 5) ? 0.72 : 1.35;
            b.slopeIndex = (i == 0) ? 2 : 1;
        }
        // Bands 9..24: disabled, neutral Bell, logically spread; Smart Analyze never turns them on by itself.
        static constexpr double kExtra[kNumBands - kLegacyBands] = {
            40.0, 90.0, 150.0, 200.0, 340.0, 500.0, 700.0, 1000.0, 1800.0, 2200.0, 3200.0, 4500.0, 7000.0, 8500.0, 12000.0, 16000.0 };
        for (int i = kLegacyBands; i < kNumBands; ++i) {
            auto& b = bands[static_cast<size_t>(i)];
            b = AnalyzedBandPlan{};
            b.bandIndex = i;
            b.enabled = false;
            b.type = FilterType::Bell;
            b.freqHz = kExtra[i - kLegacyBands];
            b.q = 1.35;
            b.slopeIndex = 1;
        }
    }

    static void applyProfileCurve(AnalyzeProfile prof, std::array<AnalyzedBandPlan, kNumBands>& b) noexcept {
        // Band 1: Rumble / Side Low-End Cleanup
        b[0].enabled = true;
        b[0].type = FilterType::LowCut;
        b[0].slopeIndex = 2; // 18 dB/oct

        switch (prof) {
            case AnalyzeProfile::FullMixMaster:
                b[0].freqHz = 88.0;
                b[0].slopeIndex = 1; // 12 dB/oct
                b[0].stereoMode = StereoMode::Side; // Clean sub-bass side energy

                b[1].enabled = true; b[1].freqHz = 68.0;  b[1].q = 1.25; b[1].baseTransGainDb = 1.1;  b[1].baseTonalGainDb = 0.4; b[1].stereoMode = StereoMode::Mid;
                b[2].enabled = true; b[2].freqHz = 285.0; b[2].q = 1.85; b[2].baseTransGainDb = 0.0;  b[2].baseTonalGainDb = -1.6;
                b[3].enabled = true; b[3].freqHz = 2600.0;b[3].q = 1.60; b[3].baseTransGainDb = 0.9;  b[3].baseTonalGainDb = -0.8;
                b[5].enabled = true; b[5].freqHz = 11500.0;b[5].q = 0.72;b[5].baseTransGainDb = 0.4;  b[5].baseTonalGainDb = 1.4;
                break;

            case AnalyzeProfile::Kick:
                b[0].freqHz = 28.0;
                b[1].enabled = true; b[1].freqHz = 58.0;  b[1].q = 1.40; b[1].baseTransGainDb = 2.6;  b[1].baseTonalGainDb = 1.5;
                b[2].enabled = true; b[2].freqHz = 260.0; b[2].q = 2.10; b[2].baseTransGainDb = -0.4; b[2].baseTonalGainDb = -3.4;
                b[4].enabled = true; b[4].freqHz = 3600.0;b[4].q = 1.70; b[4].baseTransGainDb = 3.2;  b[4].baseTonalGainDb = -0.8;
                break;

            case AnalyzeProfile::Snare:
            case AnalyzeProfile::Clap:
                b[0].freqHz = 82.0;
                b[1].enabled = true; b[1].freqHz = 195.0; b[1].q = 1.55; b[1].baseTransGainDb = 2.4;  b[1].baseTonalGainDb = 1.2;
                b[2].enabled = true; b[2].freqHz = 420.0; b[2].q = 2.20; b[2].baseTransGainDb = -0.5; b[2].baseTonalGainDb = -2.8;
                b[4].enabled = true; b[4].freqHz = 4200.0;b[4].q = 1.45; b[4].baseTransGainDb = 3.0;  b[4].baseTonalGainDb = 0.6;
                break;

            case AnalyzeProfile::HatsCymbals:
                b[0].freqHz = 240.0; b[0].slopeIndex = 3;
                b[2].enabled = true; b[2].freqHz = 520.0; b[2].q = 1.50; b[2].baseTransGainDb = -1.2; b[2].baseTonalGainDb = -2.6;
                b[4].enabled = true; b[4].freqHz = 5800.0;b[4].q = 2.40; b[4].baseTransGainDb = 0.0;  b[4].baseTonalGainDb = -2.2;
                b[4].dynTonalEnabled = true; b[4].dynTonalMode = DynamicsMode::Compress; b[4].baseDynTonalRangeDb = 3.5; b[4].dynTonalThreshDb = -20.0;
                b[5].enabled = true; b[5].freqHz = 12000.0;b[5].q = 0.72;b[5].baseTransGainDb = 1.4;  b[5].baseTonalGainDb = 1.8;
                break;

            case AnalyzeProfile::DrumsBus:
            case AnalyzeProfile::Percussion:
                b[0].freqHz = 32.0;
                b[1].enabled = true; b[1].freqHz = 72.0;  b[1].q = 1.25; b[1].baseTransGainDb = 2.2;  b[1].baseTonalGainDb = 0.6; b[1].stereoMode = StereoMode::Mid;
                b[2].enabled = true; b[2].freqHz = 290.0; b[2].q = 1.80; b[2].baseTransGainDb = -0.5; b[2].baseTonalGainDb = -2.4;
                b[4].enabled = true; b[4].freqHz = 3400.0;b[4].q = 1.50; b[4].baseTransGainDb = 2.6;  b[4].baseTonalGainDb = -0.6;
                b[5].enabled = true; b[5].freqHz = 10500.0;b[5].q = 0.72;b[5].baseTransGainDb = 1.4;  b[5].baseTonalGainDb = 1.2;
                break;

            case AnalyzeProfile::Bass:
                b[0].freqHz = 26.0;
                b[1].enabled = true; b[1].freqHz = 64.0;  b[1].q = 1.30; b[1].baseTransGainDb = 0.8;  b[1].baseTonalGainDb = 2.2; b[1].stereoMode = StereoMode::Mid;
                b[2].enabled = true; b[2].freqHz = 240.0; b[2].q = 1.90; b[2].baseTransGainDb = -0.6; b[2].baseTonalGainDb = -2.5;
                b[3].enabled = true; b[3].freqHz = 1350.0;b[3].q = 1.50; b[3].baseTransGainDb = 2.6;  b[3].baseTonalGainDb = 0.4;
                break;

            case AnalyzeProfile::Vocals:
                b[0].freqHz = 85.0;
                b[2].enabled = true; b[2].freqHz = 270.0; b[2].q = 2.10; b[2].baseTransGainDb = -0.4; b[2].baseTonalGainDb = -2.4;
                b[3].enabled = true; b[3].freqHz = 2200.0;b[3].q = 1.45; b[3].baseTransGainDb = 0.8;  b[3].baseTonalGainDb = 2.0;
                b[4].enabled = true; b[4].freqHz = 6800.0;b[4].q = 2.80; b[4].baseTransGainDb = -1.2; b[4].baseTonalGainDb = 0.0;
                b[4].dynTransEnabled = true; b[4].dynTransMode = DynamicsMode::Compress; b[4].baseDynTransRangeDb = 4.0; b[4].dynTransThreshDb = -22.0;
                b[5].enabled = true; b[5].freqHz = 11500.0;b[5].q = 0.72;b[5].baseTransGainDb = -0.6; b[5].baseTonalGainDb = 2.4;
                break;

            case AnalyzeProfile::AcousticGuitar:
            case AnalyzeProfile::Piano:
                b[0].freqHz = 65.0;
                b[2].enabled = true; b[2].freqHz = 250.0; b[2].q = 1.95; b[2].baseTransGainDb = -0.5; b[2].baseTonalGainDb = -2.2;
                b[3].enabled = true; b[3].freqHz = 1800.0;b[3].q = 1.45; b[3].baseTransGainDb = 1.6;  b[3].baseTonalGainDb = 1.0;
                b[5].enabled = true; b[5].freqHz = 10000.0;b[5].q = 0.72;b[5].baseTransGainDb = 1.4;  b[5].baseTonalGainDb = 2.0;
                break;

            case AnalyzeProfile::DistortedGuitar:
                b[0].freqHz = 95.0;
                b[2].enabled = true; b[2].freqHz = 280.0; b[2].q = 1.85; b[2].baseTransGainDb = -0.8; b[2].baseTonalGainDb = -2.8;
                b[3].enabled = true; b[3].freqHz = 1600.0;b[3].q = 1.40; b[3].baseTransGainDb = 2.0;  b[3].baseTonalGainDb = 1.2;
                b[4].enabled = true; b[4].freqHz = 4400.0;b[4].q = 2.40; b[4].baseTransGainDb = -1.2; b[4].baseTonalGainDb = -2.2;
                break;

            case AnalyzeProfile::SynthLead:
            case AnalyzeProfile::SynthPad:
            case AnalyzeProfile::Strings:
            case AnalyzeProfile::BrassWoodwinds:
            case AnalyzeProfile::AutoDetect:
            case AnalyzeProfile::Count:
            default:
                b[0].freqHz = 75.0;
                b[2].enabled = true; b[2].freqHz = 310.0; b[2].q = 1.80; b[2].baseTransGainDb = -0.5; b[2].baseTonalGainDb = -2.0;
                b[3].enabled = true; b[3].freqHz = 2100.0;b[3].q = 1.45; b[3].baseTransGainDb = 0.6;  b[3].baseTonalGainDb = 1.6;
                b[5].enabled = true; b[5].freqHz = 10500.0;b[5].q = 0.72;b[5].baseTransGainDb = 0.4;  b[5].baseTonalGainDb = 2.2;
                break;
        }
    }

    void detectAndNotchTonalResonances(std::array<AnalyzedBandPlan, kNumBands>& bands) const noexcept {
        auto findPeakInBins = [&](size_t bStart, size_t bEnd, double& outFreq, double& outPromDb) {
            outFreq = 0.0;
            outPromDb = 0.0;
            for (size_t i = bStart + 2; i + 2 <= bEnd && i + 2 < kNumBins; ++i) {
                const double c = meanTonalDb[i];
                if (c < -56.0) continue;
                if (c < meanTonalDb[i - 1] || c < meanTonalDb[i + 1]) continue;
                const double shoulder = 0.5 * (meanTonalDb[i - 2] + meanTonalDb[i + 2]);
                const double prom = c - shoulder;
                if (prom > outPromDb) {
                    outPromDb = prom;
                    outFreq = binToFreq(i);
                }
            }
        };

        // Boxy low-mid tonal resonance (220 - 450 Hz -> bins ~74..98)
        double lowResFreq = 0.0, lowProm = 0.0;
        findPeakInBins(74, 98, lowResFreq, lowProm);
        if (lowProm > 3.2 && lowResFreq > 180.0) {
            bands[2].enabled = true;
            bands[2].type = FilterType::Bell;
            bands[2].freqHz = lowResFreq;
            bands[2].q = 3.4;
            bands[2].baseTransGainDb = 0.0;
            bands[2].baseTonalGainDb = -std::clamp(lowProm * 0.55, 1.5, 4.5);
        }

        // Harsh upper-mid tonal resonance (2.2 - 4.5 kHz -> bins ~168..194)
        double hiResFreq = 0.0, hiProm = 0.0;
        findPeakInBins(168, 194, hiResFreq, hiProm);
        if (hiProm > 3.2 && hiResFreq > 1800.0) {
            bands[4].enabled = true;
            bands[4].type = FilterType::Bell;
            bands[4].freqHz = hiResFreq;
            bands[4].q = 3.8;
            bands[4].baseTransGainDb = 0.0;
            bands[4].baseTonalGainDb = -std::clamp(hiProm * 0.55, 1.5, 4.5);
        }
    }
};

} // namespace fidiu
