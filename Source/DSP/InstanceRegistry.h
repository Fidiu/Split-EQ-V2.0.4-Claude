#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <vector>

#ifndef FIDIU_NO_JUCE
#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>
#include <juce_data_structures/juce_data_structures.h>
#endif
#include "SmartAnalyzeEngine.h"

namespace fidiu {

/**
 * Best-in-class Psychoacoustic ERB / Critical-Band Masking Detector (Glasberg-Moore 1990 + ISO-226 weighting).
 *
 * Computes critical-band excitation patterns for both the primary instance and the compared peer instance
 * using asymmetric upward/downward psychoacoustic spreading slopes in the ERB-rate (Cam) domain:
 *  - Upward masking (low -> high frequencies): level-dependent shallow slope (~13.5 dB/ERB),
 *    capturing real-world bass/low-mid masking of upper-mid presence and vocals.
 *  - Downward masking (high -> low frequencies): steeper slope (~27.0 dB/ERB).
 *  - Perceptual loudness contour weighting suppresses subsonic rumble and ultrasonic noise false alarms.
 *  - Outputs calibrated perceptual masking severity in [0.0, 1.0] per log-frequency bin (10 Hz - 20 kHz).
 */
struct PsychoacousticMaskingEngine {
    static constexpr size_t kNumBins = 256;
    static constexpr double kLn10Over10 = 0.2302585092994045684; // ln(10) / 10
    static constexpr double k10OverLn10 = 4.3429448190325182765; // 10 / ln(10)

    static inline double freqAtBin(size_t i) noexcept {
        const double t = static_cast<double>(i) / static_cast<double>(kNumBins - 1);
        return 10.0 * std::pow(2000.0, t); // 10 Hz .. 20 kHz
    }

    static inline double hzToErbRate(double fHz) noexcept {
        return 21.4 * std::log10(0.00437 * std::max(10.0, fHz) + 1.0);
    }

    // Gentle ISO-226-inspired auditory sensitivity weighting (dB)
    static inline double isoPerceptualWeightDb(double fHz) noexcept {
        const double f = std::clamp(fHz, 10.0, 20000.0);
        double w = 0.0;
        if (f < 55.0) {
            const double octBelow = std::log2(55.0 / f);
            w -= octBelow * 4.5;
        }
        // Ear canal resonance presence around 2.5 - 4.5 kHz (+2.0 dB perceptual sensitivity)
        const double earDist = std::log2(f / 3200.0) / 0.75;
        w += 2.0 * std::exp(-0.5 * earDist * earDist);
        if (f > 13500.0) {
            const double octAbove = std::log2(f / 13500.0);
            w -= octAbove * 5.0;
        }
        return w;
    }

    static constexpr int kSpan = 28;
    static constexpr size_t kKernelWidth = static_cast<size_t>(2 * kSpan + 1); // 57 taps

    struct PrecomputedLut {
        std::array<double, kNumBins> freq{};
        std::array<double, kNumBins> erb{};
        std::array<double, kNumBins> isoWeightDb{};
        // Precomputed 256x57 asymmetric Glasberg-Moore ERB spreading kernel weights
        // (eliminates all std::exp() calls inside the inner excitation convolution loop)
        std::array<std::array<float, kKernelWidth>, kNumBins> kernelWeights{};
        std::array<float, kNumBins> invSqrtKernelNorm{};

        PrecomputedLut() noexcept {
            for (size_t i = 0; i < kNumBins; ++i) {
                const double f = freqAtBin(i);
                freq[i] = f;
                erb[i] = hzToErbRate(f);
                isoWeightDb[i] = isoPerceptualWeightDb(f);
            }

            constexpr double kUpSlopeK   = -13.5 * kLn10Over10; // shallow upward masking (low -> high)
            constexpr double kDownSlopeK =  27.0 * kLn10Over10; // steep downward masking (high -> low)
            constexpr double kMinExpArg  = -42.0 * kLn10Over10; // -42 dB cutoff

            for (size_t i = 0; i < kNumBins; ++i) {
                const double erbTarget = erb[i];
                double normSum = 0.0;
                for (int offset = -kSpan; offset <= kSpan; ++offset) {
                    const int j = static_cast<int>(i) + offset;
                    const size_t kIdx = static_cast<size_t>(offset + kSpan);
                    if (j < 0 || j >= static_cast<int>(kNumBins)) {
                        kernelWeights[i][kIdx] = 0.0f;
                        continue;
                    }
                    const double dErb = erbTarget - erb[static_cast<size_t>(j)];
                    const double expArg = (dErb >= 0.0) ? (kUpSlopeK * dErb) : (kDownSlopeK * dErb);
                    if (expArg < kMinExpArg) {
                        kernelWeights[i][kIdx] = 0.0f;
                        continue;
                    }
                    const double w = std::exp(expArg);
                    kernelWeights[i][kIdx] = static_cast<float>(w);
                    normSum += w;
                }
                invSqrtKernelNorm[i] = static_cast<float>(1.0 / std::sqrt(std::max(1.0e-12, normSum)));
            }
        }
    };

    static inline const PrecomputedLut& getLut() noexcept {
        static const PrecomputedLut lut;
        return lut;
    }

    static inline void computeExcitation256(const std::array<float, kNumBins>& specDb,
                                            std::array<float, kNumBins>& outExcitationDb) noexcept {
        const auto& lut = getLut();
        std::array<float, kNumBins> power{};
        for (size_t i = 0; i < kNumBins; ++i) {
            const double wDb = std::clamp(static_cast<double>(specDb[i]) + lut.isoWeightDb[i], -96.0, 12.0);
            power[i] = static_cast<float>(std::exp(wDb * kLn10Over10));
        }

        // Fast zero-exp asymmetric Glasberg-Moore ERB spreading convolution using precomputed 256x57 LUT
        for (size_t i = 0; i < kNumBins; ++i) {
            const auto& wRow = lut.kernelWeights[i];
            const int iSigned = static_cast<int>(i);
            const int jStart = std::max(0, iSigned - kSpan);
            const int jEnd   = std::min(static_cast<int>(kNumBins) - 1, iSigned + kSpan);
            const int kBase  = kSpan - iSigned;

            float weightedSum = 0.0f;
            for (int j = jStart; j <= jEnd; ++j) {
                weightedSum += power[static_cast<size_t>(j)] * wRow[static_cast<size_t>(j + kBase)];
            }
            // Power-preserving ERB excitation density (normalized against precomputed kernel area)
            const double avgPow = static_cast<double>(weightedSum * lut.invSqrtKernelNorm[i]);
            outExcitationDb[i] = static_cast<float>(std::clamp(std::log(std::max(1.0e-10, avgPow)) * k10OverLn10, -96.0, 12.0));
        }
    }

    static inline void computePsychoacousticMasking256(const std::array<float, kNumBins>& primaryDb,
                                                       const std::array<float, kNumBins>& peerDb,
                                                       std::array<float, kNumBins>& outHeat,
                                                       float sensitivity01 = 0.68f) noexcept {
        std::array<float, kNumBins> excPrimary{};
        std::array<float, kNumBins> excPeer{};
        computeExcitation256(primaryDb, excPrimary);
        computeExcitation256(peerDb, excPeer);

        const double sensDb = (static_cast<double>(std::clamp(sensitivity01, 0.0f, 1.0f)) - 0.5) * 14.0;
        const double noiseFloorDb = -58.0 - sensDb * 0.45;
        constexpr double kInv5_5 = 1.0 / 5.5;
        constexpr double kInv34  = 1.0 / 34.0;
        constexpr double kInv4_2 = 1.0 / 4.2;
        constexpr double kInv9_5 = 1.0 / 9.5;

        for (size_t i = 0; i < kNumBins; ++i) {
            const double eMain = static_cast<double>(excPrimary[i]);
            const double ePeer = static_cast<double>(excPeer[i]);

            // 1. Both primary and peer must be perceptually audible in this critical band
            const double minExc = std::min(eMain, ePeer);
            const double audibility = 1.0 / (1.0 + std::exp(-(minExc - noiseFloorDb) * kInv5_5));

            // 2. Absolute loudness severity (stronger masking at louder colliding energy levels)
            const double loudnessWeight = std::clamp((minExc + 54.0 + sensDb * 0.5) * kInv34, 0.0, 1.0);

            // 3. Critical-band Masking-to-Signal Ratio (MSR = E_peer - E_main)
            const double msr = ePeer - eMain;
            // Selective: lights up only where the partner dominates this track (0 at MSR -3 dB, full from +9 dB, smoothstep); the mutual-clash term is only a faint 0.1 now
            const double mt = std::clamp((msr + 3.0 + sensDb * 0.65) * (1.0 / 12.0), 0.0, 1.0);
            const double peerMasking = mt * mt * (3.0 - 2.0 * mt);
            const double msrScaled = msr * kInv9_5;
            const double mutualClash = std::exp(-0.5 * msrScaled * msrScaled);
            (void) kInv4_2;
            const double collisionScore = std::clamp(peerMasking * 0.92 + mutualClash * 0.10, 0.0, 1.0);

            const double rawHeat = audibility * (0.35 + 0.65 * loudnessWeight) * collisionScore;
            outHeat[i] = static_cast<float>(std::clamp(rawHeat, 0.0, 1.0));
        }

        // Smooth spatial continuity across adjacent bins (3-tap binomial filter)
        std::array<float, kNumBins> smoothed{};
        for (size_t i = 0; i < kNumBins; ++i) {
            const float prev = outHeat[i > 0 ? i - 1 : i];
            const float curr = outHeat[i];
            const float next = outHeat[i + 1 < kNumBins ? i + 1 : i];
            smoothed[i] = 0.25f * prev + 0.50f * curr + 0.25f * next;
        }
        outHeat = smoothed;
    }
};

#ifndef FIDIU_NO_JUCE

struct PeerInstanceInfo {
    uint64_t id = 0;
    int instanceNumber = 1;
    juce::String trackName;
    juce::String displayName;
    juce::uint32 trackColour = 0;   // ARGB of the host mixer track, 0 = the host did not report one
};

/**
 * Timestamped 256-bin pre-ballistics spectrum cache shared across all open editor windows
 * so each plugin instance's 4096-point FFT is computed at most once per frame regardless
 * of how many editors are viewing or masking-comparing against it.
 */
struct CachedSpectrum256 {
    static constexpr size_t kNumBins = PsychoacousticMaskingEngine::kNumBins;
    std::array<float, kNumBins> transDb{};
    std::array<float, kNumBins> tonalDb{};
    std::array<float, kNumBins> combinedDb{};
    bool hasAudio = false;
    bool hasSplit = false;
    double timestampMs = -10000.0;
    double sampleRate = 48000.0;

    CachedSpectrum256() noexcept {
        transDb.fill(-72.0f);
        tonalDb.fill(-72.0f);
        combinedDb.fill(-72.0f);
    }
};

/**
 * Ref-counted lock-free FFT ring buffer shared between a processor instance and InstanceRegistry.
 * Readers hold a std::shared_ptr to this buffer so copying peer FFT rings can NEVER
 * dereference a destroyed AudioProcessor even if the DAW unloads a plugin mid-frame.
 */
struct SharedPeerAudioBuffer {
    static constexpr size_t kFftSize = 4096;

    std::array<float, kFftSize> transientRing{};
    std::array<float, kFftSize> tonalRing{};
    std::atomic<int> ringWritePos{ 0 };
    std::atomic<double> sampleRate{ 48000.0 };

    SharedPeerAudioBuffer() {
        transientRing.fill(0.0f);
        tonalRing.fill(0.0f);
    }

    void copyOrdered(std::array<float, kFftSize>& outT,
                     std::array<float, kFftSize>& outN,
                     double& outSr) const noexcept {
        const int wp = ringWritePos.load(std::memory_order_acquire) & static_cast<int>(kFftSize - 1);
        for (size_t i = 0; i < kFftSize; ++i) {
            const size_t idx = (static_cast<size_t>(wp) + i) & (kFftSize - 1);
            outT[i] = transientRing[idx];
            outN[i] = tonalRing[idx];
        }
        const double sr = sampleRate.load(std::memory_order_relaxed);
        outSr = (sr > 8000.0) ? sr : 48000.0;
    }
};

/**
 * Process-wide DAW Inter-Instance Registry for Fidiu Split EQ.
 * Automatically discovers every active Fidiu Split EQ plugin instance loaded in the DAW,
 * formats names as "Split EQ - <Track/Channel/Bus>" (or "Split EQ #<N>" if host provides none),
 * exposes lifetime-safe lock-free FFT ring access & shared timestamped FFT spectrum cache,
 * and lets the user open/focus compared peer instances asynchronously without blocking the UI thread.
 */
class InstanceRegistry {
public:
    static constexpr size_t kFftSize = SharedPeerAudioBuffer::kFftSize;

    using OpenEditorFn = std::function<void()>;

    struct PeerAnalyzeCallbacks {
        std::function<juce::ValueTree()> captureState;
        std::function<void(const juce::ValueTree&)> restoreState;
        std::function<void(const AnalyzedBandPlan&, float)> applyBandPatch;
    };

    static InstanceRegistry& getInstance() {
        // Heap-allocated leaky singleton prevents DLL unload static destruction order fiasco in DAW hosts
        static auto* registry = new InstanceRegistry();
        return *registry;
    }

    uint64_t registerInstance(const juce::String& initialTrackName,
                              std::shared_ptr<SharedPeerAudioBuffer> audioBuf,
                              std::shared_ptr<std::atomic<bool>> aliveToken,
                              OpenEditorFn openEditorCb,
                              int& outInstanceNumber) {
        std::lock_guard<std::mutex> lock(mutex);
        const uint64_t newId = nextId.fetch_add(1, std::memory_order_relaxed);
        const int instNum = allocateLowestAvailableNumberLocked();
        outInstanceNumber = instNum;

        auto entry = std::make_shared<Entry>();
        entry->id = newId;
        entry->instanceNumber = instNum;
        entry->trackName = initialTrackName.trim();
        entry->audioBuffer = std::move(audioBuf);
        entry->alive = std::move(aliveToken);
        entry->openEditor = std::move(openEditorCb);
        entries.push_back(std::move(entry));
        generation.fetch_add(1, std::memory_order_release);
        return newId;
    }

    void unregisterInstance(uint64_t id) {
        std::lock_guard<std::mutex> lock(mutex);
        for (auto& e : entries) {
            if (e->id == id && e->alive) {
                e->alive->store(false, std::memory_order_release);
            }
        }
        entries.erase(
            std::remove_if(entries.begin(), entries.end(),
                           [id](const std::shared_ptr<Entry>& e) { return e->id == id; }),
            entries.end());
        generation.fetch_add(1, std::memory_order_release);
    }

    void updateTrackName(uint64_t id, const juce::String& newTrackName) {
        std::lock_guard<std::mutex> lock(mutex);
        const auto trimmed = newTrackName.trim();
        for (auto& e : entries) {
            if (e->id == id) {
                if (e->trackName != trimmed) {
                    e->trackName = trimmed;
                    generation.fetch_add(1, std::memory_order_release);
                }
                break;
            }
        }
    }

    void updateTrackColour(uint64_t id, juce::uint32 argb) {
        std::lock_guard<std::mutex> lock(mutex);
        for (auto& e : entries) {
            if (e->id == id) {
                if (e->trackColour != argb) {
                    e->trackColour = argb;
                    generation.fetch_add(1, std::memory_order_release);
                }
                break;
            }
        }
    }

    juce::uint32 getTrackColourForId(uint64_t id) const {
        std::lock_guard<std::mutex> lock(mutex);
        for (const auto& e : entries)
            if (e->id == id) return e->trackColour;
        return 0;
    }

    static juce::String formatDisplayName(const juce::String& trackName, int instanceNumber) {
        const auto trimmed = trackName.trim();
        if (trimmed.isNotEmpty()) {
            return "Split EQ - " + trimmed;
        }
        return "Split EQ #" + juce::String(std::max(1, instanceNumber));
    }

    uint64_t getGeneration() const noexcept {
        return generation.load(std::memory_order_acquire);
    }

    std::vector<PeerInstanceInfo> getPeerInstances(uint64_t selfId) const {
        std::lock_guard<std::mutex> lock(mutex);
        std::vector<PeerInstanceInfo> result;
        result.reserve(entries.size());
        for (const auto& e : entries) {
            if (e->id == selfId) continue;
            if (e->alive && !e->alive->load(std::memory_order_acquire)) continue;
            PeerInstanceInfo info;
            info.id = e->id;
            info.instanceNumber = e->instanceNumber;
            info.trackName = e->trackName;
            info.displayName = formatDisplayName(e->trackName, e->instanceNumber);
            info.trackColour = e->trackColour;
            result.push_back(std::move(info));
        }
        return result;
    }

    juce::String getDisplayNameForId(uint64_t targetId) const {
        std::lock_guard<std::mutex> lock(mutex);
        for (const auto& e : entries) {
            if (e->id == targetId) {
                return formatDisplayName(e->trackName, e->instanceNumber);
            }
        }
        return {};
    }

    uint64_t findPeerByDisplayName(uint64_t selfId, const juce::String& desiredName) const {
        if (desiredName.trim().isEmpty()) return 0;
        std::lock_guard<std::mutex> lock(mutex);
        const auto needle = desiredName.trim();
        for (const auto& e : entries) {
            if (e->id == selfId) continue;
            if (e->alive && !e->alive->load(std::memory_order_acquire)) continue;
            if (formatDisplayName(e->trackName, e->instanceNumber).equalsIgnoreCase(needle)
                || (e->trackName.isNotEmpty() && e->trackName.equalsIgnoreCase(needle))) {
                return e->id;
            }
        }
        return 0;
    }

    bool copyPeerAudioRings(uint64_t peerId,
                            std::array<float, kFftSize>& outTrans,
                            std::array<float, kFftSize>& outTonal,
                            double& outSampleRate) const {
        std::shared_ptr<SharedPeerAudioBuffer> buf;
        {
            std::lock_guard<std::mutex> lock(mutex);
            for (const auto& e : entries) {
                if (e->id == peerId) {
                    if (!e->alive || e->alive->load(std::memory_order_acquire)) {
                        buf = e->audioBuffer;
                    }
                    break;
                }
            }
        }
        if (!buf) return false;
        buf->copyOrdered(outTrans, outTonal, outSampleRate);
        return true;
    }

    bool tryGetCachedSpectrum(uint64_t targetId,
                              double nowMs,
                              double maxAgeMs,
                              bool requireSplit,
                              CachedSpectrum256& outSpec) const {
        std::shared_ptr<Entry> entry;
        {
            std::lock_guard<std::mutex> lock(mutex);
            for (const auto& e : entries) {
                if (e->id == targetId) {
                    if (!e->alive || e->alive->load(std::memory_order_acquire)) {
                        entry = e;
                    }
                    break;
                }
            }
        }
        if (!entry) return false;

        // Lock-free double-buffered read guarded by atomic sequence counters (zero mutex contention)
        auto& slot = entry->specSlot;
        for (int attempt = 0; attempt < 3; ++attempt) {
            const int idx = slot.frontIdx.load(std::memory_order_acquire) & 1;
            const uint64_t seqBefore = slot.slotSeq[static_cast<size_t>(idx)].load(std::memory_order_acquire);
            if (seqBefore == 0 || (seqBefore & 1ULL) != 0ULL) {
                continue;
            }
            CachedSpectrum256 candidate = slot.buffers[static_cast<size_t>(idx)];
            std::atomic_thread_fence(std::memory_order_acquire);
            const uint64_t seqAfter = slot.slotSeq[static_cast<size_t>(idx)].load(std::memory_order_acquire);
            if (seqBefore == seqAfter) {
                const double age = nowMs - candidate.timestampMs;
                if (age < 0.0 || age > maxAgeMs) return false;
                if (requireSplit && !candidate.hasSplit) return false;
                outSpec = candidate;
                return true;
            }
        }
        return false;
    }

    void publishCachedSpectrum(uint64_t targetId, const CachedSpectrum256& spec) const {
        std::shared_ptr<Entry> entry;
        {
            std::lock_guard<std::mutex> lock(mutex);
            for (const auto& e : entries) {
                if (e->id == targetId) {
                    if (!e->alive || e->alive->load(std::memory_order_acquire)) {
                        entry = e;
                    }
                    break;
                }
            }
        }
        if (!entry) return;

        // Non-blocking atomic writer claim: if another editor thread is publishing concurrently, skip without blocking
        auto& slot = entry->specSlot;
        if (slot.writerLock.test_and_set(std::memory_order_acquire)) {
            return;
        }

        const int curFront = slot.frontIdx.load(std::memory_order_relaxed) & 1;
        const auto& frontBuf = slot.buffers[static_cast<size_t>(curFront)];
        const bool hasFront = slot.slotSeq[static_cast<size_t>(curFront)].load(std::memory_order_relaxed) > 0;

        if (!hasFront || spec.timestampMs >= frontBuf.timestampMs) {
            const int backIdx = 1 - curFront;
            auto& backSeq = slot.slotSeq[static_cast<size_t>(backIdx)];
            const uint64_t s = backSeq.load(std::memory_order_relaxed);
            backSeq.store(s + 1ULL, std::memory_order_release); // odd = write in progress
            std::atomic_thread_fence(std::memory_order_release);

            auto& dst = slot.buffers[static_cast<size_t>(backIdx)];
            // Preserve previously cached split bands if this publish only updated combinedDb
            if (hasFront && !spec.hasSplit && frontBuf.hasSplit && (spec.timestampMs - frontBuf.timestampMs) < 36.0) {
                dst = frontBuf;
                dst.combinedDb = spec.combinedDb;
                dst.hasAudio = spec.hasAudio;
                dst.timestampMs = spec.timestampMs;
                dst.sampleRate = spec.sampleRate;
            } else {
                dst = spec;
            }

            std::atomic_thread_fence(std::memory_order_release);
            backSeq.store(s + 2ULL, std::memory_order_release); // even = stable & committed
            slot.frontIdx.store(backIdx, std::memory_order_release);
        }

        slot.writerLock.clear(std::memory_order_release);
    }

    bool openInstanceEditor(uint64_t targetId) const {
        OpenEditorFn cb;
        std::shared_ptr<std::atomic<bool>> alive;
        {
            std::lock_guard<std::mutex> lock(mutex);
            for (const auto& e : entries) {
                if (e->id == targetId) {
                    if (!e->alive || e->alive->load(std::memory_order_acquire)) {
                        cb = e->openEditor;
                        alive = e->alive;
                    }
                    break;
                }
            }
        }
        if (!cb) return false;
        // Always dispatch asynchronously on the MessageManager queue so opening/focusing
        // a floating PeerEditorWindow never blocks an active mouseDown/button/menu callback.
        if (juce::MessageManager::getInstanceWithoutCreating() != nullptr) {
            juce::MessageManager::callAsync([fn = std::move(cb), alive = std::move(alive)]() {
                if (!alive || alive->load(std::memory_order_acquire)) {
                    fn();
                }
            });
            return true;
        }
        return false;
    }

    void registerAnalyzeCallbacks(uint64_t id, PeerAnalyzeCallbacks cb) {
        std::lock_guard<std::mutex> lock(mutex);
        for (auto& e : entries) {
            if (e->id == id) {
                e->analyzeCallbacks = std::move(cb);
                break;
            }
        }
    }

    void updateInstanceAnalyzeMeta(uint64_t id, int sourceTypeIndex, int detectedProfileIndex) {
        std::lock_guard<std::mutex> lock(mutex);
        for (auto& e : entries) {
            if (e->id == id) {
                e->sourceTypeIdx.store(sourceTypeIndex, std::memory_order_relaxed);
                if (detectedProfileIndex > 0) {
                    e->detectedAnalyzeRole.store(detectedProfileIndex, std::memory_order_relaxed);
                }
                break;
            }
        }
    }

    std::vector<PeerAnalyzeSnapshot> collectAllAnalyzeSnapshots(double nowMs, double maxAgeMs) const {
        std::vector<std::shared_ptr<Entry>> snapshotEntries;
        {
            std::lock_guard<std::mutex> lock(mutex);
            snapshotEntries.reserve(entries.size());
            for (const auto& e : entries) {
                if (!e->alive || e->alive->load(std::memory_order_acquire)) {
                    snapshotEntries.push_back(e);
                }
            }
        }

        std::vector<PeerAnalyzeSnapshot> out;
        out.reserve(snapshotEntries.size());
        for (const auto& e : snapshotEntries) {
            PeerAnalyzeSnapshot snap;
            snap.instanceId = e->id;
            const int explicitRole = e->detectedAnalyzeRole.load(std::memory_order_relaxed);
            if (explicitRole > 0 && explicitRole < kNumAnalyzeProfiles) {
                snap.role = static_cast<AnalyzeProfile>(explicitRole);
            } else {
                const auto srcType = static_cast<SourceType>(std::clamp(e->sourceTypeIdx.load(std::memory_order_relaxed), 0, 13));
                snap.role = SmartAnalyzeEngine::inferRoleFromMetadata(srcType, e->trackName.toRawUTF8());
            }

            CachedSpectrum256 spec;
            if (tryGetCachedSpectrum(e->id, nowMs, maxAgeMs, false, spec) && spec.hasAudio) {
                snap.hasSpectrum = true;
                snap.combinedDb = spec.combinedDb;
                snap.tonalDb = spec.hasSplit ? spec.tonalDb : spec.combinedDb;
            }
            out.push_back(std::move(snap));
        }
        return out;
    }

    bool capturePeerState(uint64_t targetId, juce::ValueTree& outState) const {
        std::function<juce::ValueTree()> fn;
        std::shared_ptr<std::atomic<bool>> alive;
        {
            std::lock_guard<std::mutex> lock(mutex);
            for (const auto& e : entries) {
                if (e->id == targetId) {
                    if (!e->alive || e->alive->load(std::memory_order_acquire)) {
                        fn = e->analyzeCallbacks.captureState;
                        alive = e->alive;
                    }
                    break;
                }
            }
        }
        if (!fn || (alive && !alive->load(std::memory_order_acquire))) return false;
        outState = fn();
        return outState.isValid();
    }

    bool applyPeerBandPatch(uint64_t targetId, const AnalyzedBandPlan& plan, float strengthPct) const {
        std::function<void(const AnalyzedBandPlan&, float)> fn;
        std::shared_ptr<std::atomic<bool>> alive;
        {
            std::lock_guard<std::mutex> lock(mutex);
            for (const auto& e : entries) {
                if (e->id == targetId) {
                    if (!e->alive || e->alive->load(std::memory_order_acquire)) {
                        fn = e->analyzeCallbacks.applyBandPatch;
                        alive = e->alive;
                    }
                    break;
                }
            }
        }
        if (!fn || (alive && !alive->load(std::memory_order_acquire))) return false;
        fn(plan, strengthPct);
        return true;
    }

    bool restorePeerState(uint64_t targetId, const juce::ValueTree& state) const {
        if (!state.isValid()) return false;
        std::function<void(const juce::ValueTree&)> fn;
        std::shared_ptr<std::atomic<bool>> alive;
        {
            std::lock_guard<std::mutex> lock(mutex);
            for (const auto& e : entries) {
                if (e->id == targetId) {
                    if (!e->alive || e->alive->load(std::memory_order_acquire)) {
                        fn = e->analyzeCallbacks.restoreState;
                        alive = e->alive;
                    }
                    break;
                }
            }
        }
        if (!fn || (alive && !alive->load(std::memory_order_acquire))) return false;
        fn(state);
        return true;
    }

private:
    struct LockFreeSpectrumSlot {
        std::array<CachedSpectrum256, 2> buffers{};
        std::atomic<uint64_t> slotSeq[2];
        std::atomic<int> frontIdx{ 0 };
        std::atomic_flag writerLock = ATOMIC_FLAG_INIT;

        LockFreeSpectrumSlot() noexcept {
            slotSeq[0].store(0ULL, std::memory_order_relaxed);
            slotSeq[1].store(0ULL, std::memory_order_relaxed);
        }
    };

    struct Entry {
        uint64_t id = 0;
        int instanceNumber = 1;
        juce::String trackName;
        juce::uint32 trackColour = 0;
        std::shared_ptr<SharedPeerAudioBuffer> audioBuffer;
        std::shared_ptr<std::atomic<bool>> alive;
        OpenEditorFn openEditor;
        mutable LockFreeSpectrumSlot specSlot;
        std::atomic<int> sourceTypeIdx{ 0 };
        std::atomic<int> detectedAnalyzeRole{ 0 };
        PeerAnalyzeCallbacks analyzeCallbacks;
    };

    int allocateLowestAvailableNumberLocked() const {
        int candidate = 1;
        while (true) {
            bool used = false;
            for (const auto& e : entries) {
                if (e->instanceNumber == candidate) {
                    used = true;
                    break;
                }
            }
            if (!used) return candidate;
            ++candidate;
        }
    }

    mutable std::mutex mutex;
    std::vector<std::shared_ptr<Entry>> entries;
    std::atomic<uint64_t> nextId{ 1 };
    std::atomic<uint64_t> generation{ 1 };
};

#endif // FIDIU_NO_JUCE

} // namespace fidiu
