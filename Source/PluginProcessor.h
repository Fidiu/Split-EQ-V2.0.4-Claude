#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>
#include <cstdint>
#include <vector>
#include "DSP/BandCount.h"
#include "DSP/StructuralSplitter.h"
#include "DSP/DynamicSplitBand.h"
#include "DSP/GlobalDynamics.h"
#include "DSP/FactoryPresets.h"
#include "DSP/InstanceRegistry.h"
#include "DSP/SmartAnalyzeEngine.h"
#include "DSP/LinearPhaseEngine.h"

class FidiuSplitEQAudioProcessor : public juce::AudioProcessor, private juce::AsyncUpdater, private juce::AudioProcessorValueTreeState::Listener {
public:
    static constexpr int kFftOrder = 12;              // 4096-point high-res FFT for crisp low-end curves
    static constexpr int kFftSize  = 1 << kFftOrder;  // 4096

    FidiuSplitEQAudioProcessor();
    ~FidiuSplitEQAudioProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    // Audio-thread safety: false while prepareToPlay() is (re)building buffers / DSP state; processBlock() leaves the buffer untouched (pass-through) until it is true.
    std::atomic<bool> isPrepared{ false };
    std::atomic<int> inProcess{ 0 };   // number of processBlock() calls currently running (prepareToPlay waits for 0 before touching shared state)
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void updateTrackProperties(const TrackProperties& properties) override;

    bool supportsDoublePrecisionProcessing() const override { return true; }
    void processBlock(juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Fidiu Split EQ"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    // Factory presets are NOT exposed to the host as VST3 "programs" (a long program list + program-change notifications
    // from inside the editor re-enter the host/wrapper and crashed FL Studio). The host sees a single program; the plugin's own
    // preset browser uses the factory-preset API below.
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return "Fidiu Split EQ"; }
    int getNumFactoryPresets() const { return static_cast<int>(fidiu::getFactoryPresets().size()); }
    int getCurrentFactoryPreset() const { return currentProgramIndex; }
    void loadFactoryPreset(int index) { applyFactoryPreset(index); }
    juce::String factoryPresetName(int index) const;
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    void applyFactoryPreset(int index);
    void resetToDefault();
    void switchABSlot(int slotIndex); // 0 = A, 1 = B
    void copyActiveSlotToOther();
    int getActiveABSlot() const noexcept { return activeSlot; }

    // DAW Inter-Instance Masking Discovery & Peer Editor Opening
    uint64_t getInstanceId() const noexcept { return instanceId; }
    int getInstanceNumber() const noexcept { return instanceNumber; }
    juce::String getInstanceDisplayName() const;
    uint64_t getSelectedMaskingPeerId() const noexcept { return selectedMaskingPeerId.load(std::memory_order_relaxed); }
    void setSelectedMaskingPeer(uint64_t peerId, const juce::String& peerName);
    juce::String getDesiredMaskingPeerName() const;
    void focusOrOpenEditorWindow();
    void closePeerFloatingWindow();

    // Persistent User Presets & Global UI Preferences (window size, zoom, theme)
    static juce::File getUserPresetsDir();
    static juce::File getUserSettingsFile();
    void loadUserPreferences();
    void saveUserPreferences() const;
    juce::Array<juce::File> getUserPresetFiles() const;
    int getUserPresetCount() const noexcept { return cachedUserPresetCount.load(std::memory_order_relaxed); }
    void refreshUserPresetCount();
    bool saveUserPreset(const juce::String& presetName);
    bool loadUserPreset(const juce::File& file);
    bool deleteUserPreset(const juce::File& file);   // only files inside the user presets folder (never a factory preset)
    juce::String getActivePresetDisplayName() const { return activePresetDisplayName; }
    bool isPresetModified() const noexcept;
    juce::String getFormattedPresetDisplayName() const;

    double getSampleRateSafe() const noexcept { return currentSampleRate > 8000.0 ? currentSampleRate : 48000.0; }

    // Copies latest 4096 samples for GUI FFT spectrum
    void copyFftSamples(std::array<float, kFftSize>& outTransient, std::array<float, kFftSize>& outTonal) const noexcept;
    // same, but also returns the ring write position (0..kFftSize-1) the copy is aligned to, so the analyzer can stitch a longer history
    int copyFftSamplesWithPos(std::array<float, kFftSize>& outTransient, std::array<float, kFftSize>& outTonal) const noexcept;

    // Dedicated clean mono analyzer rings (0.5*(L+R)): Pre = plugin input, Post = final plugin output. Written lock-free by the audio thread
    // (single writer, release-published position); the GUI copies the newest n samples (n <= kAnaRing/2) and retries if the writer lapped it.
    static constexpr int kAnaRing = 16384;
    bool copyAnalyzerRings(float* pre, float* post, int n) const noexcept;

    juce::AudioProcessorValueTreeState apvts;
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    std::atomic<float> meterInL{ 0.0f }, meterInR{ 0.0f }, meterOutL{ 0.0f }, meterOutR{ 0.0f };
    std::atomic<float> globalTransGrDb{ 0.0f }, globalTonalGrDb{ 0.0f };
    std::atomic<float> levelMatchDb{ 0.0f };
    std::atomic<bool> externalSidechainBusEnabled{ false };
    std::atomic<float> uiScale{ 1.0f };
    std::atomic<int> savedEditorWidth{ 0 };
    std::atomic<int> savedEditorHeight{ 0 };
    std::atomic<int> uiTheme{ 0 }; // Default: Pro Studio (V2.0.4)
    std::atomic<int> displayRangePreset{ 1 }; // 0=3dB, 1=6dB (Default), 2=9dB, 3=12dB, 4=24dB, 5=32dB
    std::atomic<bool> displayRangeAuto{ true };
    std::atomic<int> displayRangeLatchedPreset{ -1 }; // -1=base preset, 0..5=latched expanded tier
    std::array<std::atomic<float>, fidiu::kNumBands> bandGainReductionDb;
    std::array<std::atomic<float>, fidiu::kNumBands> bandTransGrDb;
    std::array<std::atomic<float>, fidiu::kNumBands> bandTonalGrDb;
    std::array<std::atomic<float>, fidiu::kNumBands> bandTransLvlDb;   // detector level (dB) per band / stream, for the threshold slider's light
    std::array<std::atomic<float>, fidiu::kNumBands> bandTonalLvlDb;

    std::shared_ptr<std::atomic<bool>> getAliveToken() const noexcept { return aliveToken; }

    // Smart Analyze Assistant (Commercial Auto-EQ + Cross-Instance All Tracks Unmasking)
    fidiu::SmartAnalyzeEngine smartAnalyze;
    std::atomic<float> analyzeStrengthPct{ 100.0f };
    void startSmartAnalyze(fidiu::AnalyzeProfile profile, bool allTracks, bool continuousLearn);
    void applySmartAnalyzeNow(bool stopAfterApply = true);
    void setSmartAnalyzeStrength(float strengthPct);
    void undoSmartAnalyze();
    bool canUndoSmartAnalyze() const noexcept { return hasAnalyzeUndo; }
    const fidiu::AnalyzeSolution& getLastAnalyzeSolution() const noexcept { return lastAnalyzeSolution; }
    void pushAnalyzeSpectrumFromUI();
    void applyAnalyzedBandPlan(const fidiu::AnalyzedBandPlan& plan, float strengthPct);

private:
    struct CachedBandParams {
        std::atomic<float>* on = nullptr;
        std::atomic<float>* solo = nullptr;
        std::atomic<float>* soloTrans = nullptr;
        std::atomic<float>* soloTonal = nullptr;
        std::atomic<float>* type = nullptr;
        std::atomic<float>* freq = nullptr;
        std::atomic<float>* q = nullptr;
        std::atomic<float>* slope = nullptr;
        std::atomic<float>* tGain = nullptr;
        std::atomic<float>* nGain = nullptr;
        std::atomic<float>* stereo = nullptr;
        std::atomic<float>* pan = nullptr;
        std::atomic<float>* width = nullptr;
        std::atomic<float>* stereoLink = nullptr;
        std::atomic<float>* nStereo = nullptr;
        std::atomic<float>* nPan = nullptr;
        std::atomic<float>* nWidth = nullptr;
        std::atomic<float>* dynOn = nullptr;
        std::atomic<float>* dynMode = nullptr;
        std::atomic<float>* dynRange = nullptr;
        std::atomic<float>* dynRangeAuto = nullptr;
        std::atomic<float>* dynCeiling = nullptr;
        std::atomic<float>* dynThresh = nullptr;
        std::atomic<float>* dynThreshAuto = nullptr;
        std::atomic<float>* dynRatio = nullptr;
        std::atomic<float>* dynRatioAuto = nullptr;
        std::atomic<float>* dynAttack = nullptr;
        std::atomic<float>* dynAttAuto = nullptr;
        std::atomic<float>* dynRelease = nullptr;
        std::atomic<float>* dynRelAuto = nullptr;
        std::atomic<float>* dynTonalOn = nullptr;
        std::atomic<float>* dynTonalMode = nullptr;
        std::atomic<float>* dynTonalRange = nullptr;
        std::atomic<float>* dynTonalRangeAuto = nullptr;
        std::atomic<float>* dynTonalCeiling = nullptr;
        std::atomic<float>* dynTonalThresh = nullptr;
        std::atomic<float>* dynTonalThreshAuto = nullptr;
        std::atomic<float>* dynTonalRatio = nullptr;
        std::atomic<float>* dynTonalRatioAuto = nullptr;
        std::atomic<float>* dynTonalAttack = nullptr;
        std::atomic<float>* dynTonalAttAuto = nullptr;
        std::atomic<float>* dynTonalRelease = nullptr;
        std::atomic<float>* dynTonalRelAuto = nullptr;
        std::atomic<float>* scScope = nullptr;
        std::atomic<float>* scSource = nullptr;
    };

    struct CachedGlobalParams {
        std::atomic<float>* sourceType = nullptr;
        std::atomic<float>* separation = nullptr;
        std::atomic<float>* transientDecay = nullptr;
        std::atomic<float>* sensitivity = nullptr;
        std::atomic<float>* hfAnalogMatched = nullptr;
        std::atomic<float>* phaseMode = nullptr;
        std::atomic<float>* globalDynPost = nullptr;
        std::atomic<float>* gTransOn = nullptr;
        std::atomic<float>* gTransExp = nullptr;
        std::atomic<float>* gTransThresh = nullptr;
        std::atomic<float>* gTransRatio = nullptr;
        std::atomic<float>* gTransRange = nullptr;
        std::atomic<float>* gTonalOn = nullptr;
        std::atomic<float>* gTonalExp = nullptr;
        std::atomic<float>* gTonalThresh = nullptr;
        std::atomic<float>* gTonalRatio = nullptr;
        std::atomic<float>* gTonalRange = nullptr;
        std::atomic<float>* auditionMode = nullptr;
        std::atomic<float>* transMasterGain = nullptr;
        std::atomic<float>* tonalMasterGain = nullptr;
        std::atomic<float>* outputGain = nullptr;
        std::atomic<float>* deltaListen = nullptr;
        std::atomic<float>* trackingLevelMatch = nullptr;
    };

    static inline float loadParam(const std::atomic<float>* ptr, float fallback = 0.0f) noexcept {
        return ptr != nullptr ? ptr->load(std::memory_order_relaxed) : fallback;
    }

    // Phase mode: 0 Zero Latency (classic IIR), 1 Natural Phase (analog-matched IIR), 2 Linear Phase (FIR, reports latency)
    void handleAsyncUpdate() override;
    void parameterChanged(const juce::String&, float) override { triggerAsyncUpdate(); }
    fidiu::LinearPhaseEngine lpEngine;
    fidiu::LatencyDelay lpDryDelay, lpSoloDelay;      // 6 ch (dry T/N + input L/R), 4 ch (solo sums)
    int phaseActive = 0;
    double phaseFade = 1.0;
public:
    // CPU diagnostics (Help > About): per-block times in microseconds (smoothed): [0] total, [1] split, [2] global dyn, [3] bands, [4] linear phase, [5] mix/output/rings, [6] peak, [7] per-block setup
    std::atomic<bool> profOn{ false }; std::array<std::atomic<float>, 8> profUs{}; std::atomic<int> profBlock{ 0 };
    static constexpr int kLinearPhaseLatency = fidiu::LinearPhaseEngine::kLatency;
private:
    fidiu::StructuralSplitter64 splitter;
    std::array<fidiu::DynamicSplitBand64, fidiu::kNumBands> bands;
    std::array<std::array<double, 40>, fidiu::kNumBands> lastBandKey{}; std::array<bool, fidiu::kNumBands> bandKeyValid{};   // configure() is skipped while a band's parameters are unchanged
    fidiu::GlobalDynamics64 globalDynamics;
    double currentSampleRate = 48000.0;
    int currentProgramIndex = 0; // Always starts on Default (In == Out)
    juce::String activePresetDisplayName{ "Default" };
    std::vector<std::atomic<float>*> trackedPresetParams;
    uint64_t presetBaselineHash = 0;
    std::atomic<int> cachedUserPresetCount{ 0 };

    // Cached real-time atomic pointers (ZERO heap allocations / ZERO string ops on audio thread)
    CachedGlobalParams cachedGlobal;
    std::array<CachedBandParams, fidiu::kNumBands> cachedBands{};

    // Inter-instance DAW discovery & lifetime-safe shared audio ring
    uint64_t instanceId = 0;
    int instanceNumber = 1;
    mutable std::mutex instanceMetaMutex;
    juce::String hostTrackName;
    juce::String desiredMaskingPeerName;
    std::atomic<uint64_t> selectedMaskingPeerId{ 0 };
    std::shared_ptr<std::atomic<bool>> aliveToken{ std::make_shared<std::atomic<bool>>(true) };
    std::array<float, kAnaRing> anaRingPre{}, anaRingPost{}; std::atomic<int> anaWp{ 0 };

    std::shared_ptr<fidiu::SharedPeerAudioBuffer> sharedAudioBuffer{ std::make_shared<fidiu::SharedPeerAudioBuffer>() };
    std::unique_ptr<juce::DocumentWindow> peerFloatingWindow;

    // Pre-allocated 64-bit audio buffer for zero-allocation float->double processing on the audio thread
    juce::AudioBuffer<double> scratchDoubleBuffer;

    // Tracking Bypass zero-latency level matching & click-free crossfade state
    double dryRmsSq = 1e-6;
    double wetRmsSq = 1e-6;
    double levelMatchGainLin = 1.0;
    double smoothBypassGain = 1.0;
    double smoothBypassMix = 0.0;

    // Click-free per-sample output & audition gain smoothing
    double smoothTransMasterLin = 1.0;
    double smoothTonalMasterLin = 1.0;
    double smoothOutLin = 1.0;
    double smoothAudTrans = 1.0;
    double smoothAudTonal = 1.0;
    double smoothDeltaMix = 0.0;

    // Click-free frequency-isolated Band Solo audition crossfade state (separate Transient & Tonal)
    double smoothSoloMix = 0.0;
    std::array<double, fidiu::kNumBands> smoothBandSoloTransGain{};
    std::array<double, fidiu::kNumBands> smoothBandSoloTonalGain{};

    // A/B state compare slots (including per-slot preset metadata & modified baseline)
    int activeSlot = 0;
    juce::ValueTree slotStateA;
    juce::ValueTree slotStateB;
    juce::String slotPresetNameA{ "Default" };
    juce::String slotPresetNameB{ "Default" };
    int slotProgramIndexA = 0;
    int slotProgramIndexB = 0;
    uint64_t slotBaselineHashA = 0;
    uint64_t slotBaselineHashB = 0;

    void setParamValue(const juce::String& paramId, float plainValue);
    void initCachedParams();
    void initTrackedPresetParams();
    uint64_t computePresetParamsHash() const noexcept;
    void capturePresetBaseline() noexcept;
    void applyAnalyzeSolutionScaled(const fidiu::AnalyzeSolution& sol, float strengthPct);

    // Smart Analyze Undo & Live Strength Scaling State (UI thread)
    fidiu::AnalyzeSolution lastAnalyzeSolution;
    bool hasAnalyzeUndo = false;
    juce::ValueTree preAnalyzeSelfSnapshot;
    std::vector<std::pair<uint64_t, juce::ValueTree>> preAnalyzePeerSnapshots;
    std::vector<fidiu::PeerUnmaskInstruction> lastPeerUnmaskPlans;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FidiuSplitEQAudioProcessor)
};
