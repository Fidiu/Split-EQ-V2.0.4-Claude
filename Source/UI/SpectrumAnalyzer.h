#pragma once
#include <cstring>
// Background analyzer thread: 4096-pt FFT -> 256 log bins (10 Hz..20 kHz) for Transient / Tonal / own + peer (masking).
// Publishes self/peer spectra into the shared InstanceRegistry cache (consumed by Smart Analyze and other editors),
// exactly like V1.0.3, but fully decoupled from painting.  Nothing here touches components.
#include "../PluginProcessor.h"
#include <juce_dsp/juce_dsp.h>

namespace fidiu::ui {

class SpectrumAnalyzer : private juce::Thread {
public:
    static constexpr size_t kBins = fidiu::PsychoacousticMaskingEngine::kNumBins;
    static constexpr int kFft = FidiuSplitEQAudioProcessor::kFftSize;
    using Arr = std::array<float, kBins>;
    static constexpr int kFftWin = 8192;              // analysis window = the reference "Maximum" resolution (8192 points)
    static constexpr int kFftHi = 16384;              // FFT length: the 8192-sample window is zero-padded 2x (smoother interpolation, same resolution)
    // Display-only high-resolution columns, log-spaced from 10 Hz. The first 1024 columns span 10 Hz..20 kHz exactly as before (all the tuned "per column" constants keep their meaning); 55 more
    // columns with the SAME step continue to ~30 kHz so the curve can run on to Nyquist like the reference (48 kHz session: the wall is at 24 kHz, not at 20 kHz).
    static constexpr size_t kFineCore = 1024, kFine = kFineCore + 55;
    static constexpr double kFineStepLn = 7.6009024595420822 / 1023.0;   // ln(2000) / (kFineCore - 1): natural-log step between two neighbouring columns
    using FineArr = std::array<float, kFine>;

    struct Snapshot {
        Arr trans{}, tonal{}, comp{}, heat{};
        FineArr fTrans{}, fTonal{};
        FineArr fPre{}, fPost{}, fPeak{};   // clean mono spectra of the plugin input / output (dedicated analyzer rings)
        FineArr fPeer{};                    // the masking partner's spectrum: its 4096-sample ring through the fine analysis (same columns / tilt / gate / ballistics as the own curves)
        bool hasAudio = false, hasPeer = false;
        uint64_t seq = 0;
    };

    explicit SpectrumAnalyzer(FidiuSplitEQAudioProcessor& p)
        : juce::Thread("Fidiu Spectrum Analyzer"), proc(p), fft(FidiuSplitEQAudioProcessor::kFftOrder),
          window((size_t) kFft, juce::dsp::WindowingFunction<float>::hann),
          fftHi(14), windowHi((size_t) kFftWin, juce::dsp::WindowingFunction<float>::hann)   // Hann: main lobe 2x narrower than Blackman-Harris (a pure tone is a thin needle). JUCE normalises the table to unity DC gain, i.e. the coherent gain is already compensated (no extra +6 dB)
    {
        speedP = proc.apvts.getRawParameterValue("analyzerSpeed");
        maskP = proc.apvts.getRawParameterValue("maskingOn");
        workFPeer.fill(-124.0f); workFT.fill(-70.0f); workFN.fill(-70.0f); workFPre.fill(-70.0f); workFPost.fill(-70.0f); peakF.fill(-124.0f); workT.fill(-70.0f); workN.fill(-70.0f); workC.fill(-72.0f); workH.fill(0.0f);
        snap[0].trans = snap[1].trans = workT; snap[0].tonal = snap[1].tonal = workN; snap[0].comp = snap[1].comp = workC;
        buildLut();
    }
    // The editor calls requestStop() first thing in its destructor, so the thread has had the whole teardown to leave; wait() is woken by notify().
    ~SpectrumAnalyzer() override { signalThreadShouldExit(); notify(); stopThread(100); }

    void start() { if (!isThreadRunning()) startThread(juce::Thread::Priority::low); }
    void requestStop() { signalThreadShouldExit(); notify(); }   // non-blocking; the destructor still joins
    void setActive(bool a) noexcept { active.store(a, std::memory_order_relaxed); }
    void setThrottled(bool t) noexcept { throttled.store(t, std::memory_order_relaxed); }
    void setFrozen(bool f) noexcept { frozen.store(f, std::memory_order_relaxed); }

    void read(Snapshot& out) const {
        const juce::SpinLock::ScopedLockType sl(lock);
        out = snap[frontIdx];
    }

private:
    FidiuSplitEQAudioProcessor& proc;
    juce::dsp::FFT fft; juce::dsp::WindowingFunction<float> window;
    juce::dsp::FFT fftHi; juce::dsp::WindowingFunction<float> windowHi;
    // FFT work buffers: preallocated inside the object, never resized or allocated on the analyzer thread
    std::array<float, (size_t) kFft * 2> dataLo{}, dataRaw{}; std::array<float, (size_t) kFftHi * 2> dataHi{};
    static float fin(float v, float d = 0.0f) noexcept { return std::isfinite(v) ? v : d; }
    // stitched history for the hi-res path
    std::array<float, kFftWin> histA{}, histB{}; int histContig = 0, histLastWp = -1; double histLastMs = 0.0;
    std::atomic<float>* speedP = nullptr; std::atomic<float>* maskP = nullptr;
    std::atomic<bool> active{ true }, throttled{ false }, frozen{ false };
    mutable juce::SpinLock lock; Snapshot snap[2]; int frontIdx = 0; uint64_t seqCounter = 0;
    Arr workT{}, workN{}, workC{}, workH{};
    // Level calibration of the fine (displayed) spectrum: 3 dB lower than before so peaks sit at the same height as the reference (was +18; -3, -2.5 and -2 dB after three comparisons with the reference).
    static constexpr float kLevelOffsetDb = 16.0f;   // +5.5 dB after the side-by-side test with the reference (peaks sat ~5.5 dB lower)
    // soft-knee noise gate on the raw (pre-tilt) level. The thresholds moved down by the same 3 dB as the calibration, so the gate still acts at the same physical level.
    // RMS weight of a multi-bin column vs frequency: 1.0 (pure RMS) up to 10 kHz, easing (log-frequency) to kAggRmsWeightHi at 16 kHz and above, where a column spans 25-50 zero-padded bins and a
    // pure power mean dilutes impulsive / sparse content (hi-hats, sizzle) by 10-20 dB compared with the reference (which behaves peak-like there). The extra level that broadband noise gains is taken
    // back in noiseComp (aggBias) so pink noise stays where it is; peaky content (not noise-like) keeps the gain.
    static constexpr float kAggRmsWeightHi = 0.2f;
    static float aggRmsWeight(float f) noexcept { return 1.0f - (1.0f - kAggRmsWeightHi) * juce::jlimit(0.0f, 1.0f, std::log2(std::max(10.0f, f) / 10000.0f) / 0.678072f); }
    static float aggBias(float f) noexcept { return (1.0f - aggRmsWeight(f)) * (5.0f + 1.2f * juce::jlimit(0.0f, 1.0f, std::log2(std::max(10.0f, f) / 10000.0f))) * 1.08f; }   // dB a Gaussian-noise column gains from the peak share (simulated: 3.1 dB at 10 kHz-ish/w 0.35 ... 3.8 dB at 20 kHz)
    static constexpr float kAggRmsWeight = 1.0f;   // pure RMS (mean power) when a fine column covers several FFT bins: no max-bias on broadband noise (0.85 = old blend, 0.0 = pure peak)
    static constexpr float kGateTopDb = -94.0f, kGateBottomDb = -100.0f;   // raised by 30 dB in total (was -124 / -130): the Blackman-Nuttall side lobes (-98 dB under a tone = about -100 raw) now sit inside the knee and the needle ends cleanly on the floor
    // Natural decay: the fall speed is proportional to the distance from the floor (one-pole in the dB domain): full speed (kDecayDbPerSec) at the top,
    // slowing smoothly towards -120 dB (never below 25 % of the nominal speed so the curve still reaches the floor).
    static float decayFactor(float cur) noexcept { return cur >= -80.0f ? 1.0f : std::max(0.7f, 0.7f + 0.3f * (cur + 130.0f) / 50.0f); }   // full speed down to -80 dB, then eases to 70 %
    // light 3-tap smoothing (0.2 / 0.6 / 0.2) of the low-level part (< -95 dB) only: no rectangular steps in the last 25 dB
    static void smoothLow(FineArr& w) noexcept { juce::ignoreUnused(w); }   // DISABLED: applied frame after frame it diffused the base of a tone into a "skirt"; the floor is now cut by the (raised) gate instead
    FineArr workFT{}, workFN{}, fineF{}, fineNF{}, fineTilt{};
    // Valley bridging (the reference look): the displayed curve is the "tent envelope" E[i] = max_j ( v[j] - kBridgeDbPerBin * |i - j| ).
    // Every peak keeps its exact level (E[i] == v[i] at a peak) but its skirts fall only 4.5 dB per bin (bins are 1/93 octave apart, so ~1/24 octave = 19 dB):
    // the valleys between close harmonics are tied together at roughly -25...-35 dB below the neighbouring peaks instead of plunging to the floor.
    // Two O(n) passes (forward / backward). Skipped below -105 dB so the noise gate / floor behaviour is untouched.
    // The bins are log-spaced, so one bin is a constant 1/93 octave: a slope in dB per bin IS a slope in dB per octave (4.5 dB/bin ~ 418 dB/oct). Harmonics of a low note
    // are far apart in bins (~22 at 150 Hz) and the valleys would sink 45 dB+, so the slope eases with frequency: full 4.5 dB/bin (~418 dB/oct) from 800 Hz up,
    // ~1.8 dB/bin (~167 dB/oct) at 100 Hz and below (sqrt law in between), computed per bin in bridgeSlope[].
    static constexpr float kBridgeDbPerBinHi = 4.5f, kBridgeMinDb = -105.0f, kBridgeKneeHz = 800.0f, kBridgeMinFrac = 0.4f;
    std::array<float, kFine> bridgeSlope{};
    // The tent envelope is what made a pure tone ~12-15 px wide (its skirts fell only 2-5 dB per bin), so it is OFF below 3.5 kHz (slope 1000 dB/bin = no effect);
    // above that, where the bins are dense and tones are not resolved anyway, it keeps the full slope.
    static constexpr float kBridgeOnHz = 3500.0f;
    // Low end: a gentle tent (kBridgeLoDbPerCol per column = ~1 dB/col, a column is 1/93 octave) below 100 Hz, fading out to 'off' at 300 Hz. Peaks keep their exact level; the deep random dips of a few
    // columns (pink noise at lows) are filled and the skirt of a bass note falls gradually towards the left edge, as in the reference. Off between 300 Hz and kBridgeOnHz so mid tones stay needle-thin.
    static constexpr float kBridgeLoDbPerCol = 1.6f;
    void buildBridgeSlope() noexcept {
        for (size_t i = 0; i < kFine; ++i) {
            const float f = fineF[i];
            if (f >= kBridgeOnHz) bridgeSlope[i] = kBridgeDbPerBinHi;
            else if (f <= 100.0f) bridgeSlope[i] = kBridgeLoDbPerCol;
            else if (f >= 300.0f) bridgeSlope[i] = 1000.0f;
            else bridgeSlope[i] = kBridgeLoDbPerCol * std::pow(1000.0f / kBridgeLoDbPerCol, std::log2(f / 100.0f) / 1.5849625f);
        }
    }
    // Empirical broadband-noise compensation (calibrated against the reference / SPAN with pink noise): columns that are NOT prominent against their neighbourhood (noise-like) are
    // lowered by up to kNoiseCompDb; prominent peaks (tones, harmonics: >= ~10 dB above the local mean power) are untouched. Set to 0 to disable.
    // Amount: kNoiseCompDb (8 dB) up to 200 Hz, easing (log-frequency) to kNoiseCompHiDb (3 dB) from 8 kHz up: the reference shows a slightly steeper noise slope than a flat compensation gives.
    static constexpr float kNoiseCompDb = 8.0f, kNoiseCompHiDb = 0.0f; static constexpr int kNoiseCompHalf = 8;
    // Noise-only smoothing (the reference stays 'creamy' on pink noise even at Resolution = Maximum while its tones stay 3 px sharp): noise-like columns are blended (dB domain, so the calibrated
    // level does not move) toward the mean of +-kNoiseSmoothHalf neighbours. Asymmetric (the reference look: a calm baseline with 'bubbles' pushing up): columns under the local dB-average (valleys) are pulled up by kNoiseSmoothValley, columns over it (noise peaks) only by kNoiseSmoothPeak. 0 = off, 1 = full. Tones (prominent columns) are untouched.
    // Low end temporal mean (clip vs the reference, kick + bass): a power-domain mean lets a short event (the sweep of a kick through 80 Hz) fill the valley between two low peaks for the whole average,
    // the reference keeps such valleys deep (up to ~23 dB). Below 150 Hz the main curve is therefore averaged in the dB domain (geometric mean), fading to the power mean at 300 Hz; 0 = off (as before), 1 = full.
    static constexpr float kLowAttackSlow = 0.0f;   // share of the extra low-frequency attack time (+0..40 ms, up to 74 ms below 150 Hz) that is kept; 1 = as before. the reference reaches the kick peak at 77/105 Hz 7-10 dB higher than ours (clip)
    static constexpr float kLowDbAvg = 0.5f;
    static constexpr float kLowEmaExtraMs = 150.0f;   // extra time constant of the main-curve power smoothing (50 ms) below 60 Hz, fading out at 72 Hz: the reference averages longer at the lowest frequencies (a 2 Hz re-triggered 56 Hz bass ripples +-0.7 dB there, ours +-2). 0 = as before
    static constexpr float kHighCutDb = 2.0f;   // HF trim: 0 dB up to 9 kHz, linear in log-frequency to -2 dB from 15 kHz up (clip 14.12: ours +2..+5 dB over the reference at 12-20 kHz). 0 = off
    static constexpr float kLowLiftDb = 3.0f;   // level of the main curve below 60 Hz (fading to 0 at 90 Hz): music clip, 3 genres: ours 2.5-3.4 dB under the reference at 25-63 Hz (kick at 56 Hz: -5 dB). 0 = off
    static constexpr float kLowGapDeadDb = 6.0f;   // dead zone of kLowGapFall: gaps smaller than this are not accelerated, so the ripple of a steady tone is not amplified (the reference 56 Hz bass: +-1 dB, ours +-3.5); big drops (kick valley) keep the fast fall. 0 = as before
    static constexpr float kLowGapFall = 2.0f;   // 1/s: extra fall of the displayed low end in proportion to the distance to the target (0 = constant dB/s only, as before)
    static constexpr float kLowValleyKeep = 0.3f;   // share of the valley pull-up that is kept for real dips below 120 Hz (1 = as before, lower = deeper valleys between low peaks)
    static constexpr float kLowSmoothOff = 0.0f;   // TEST: share of the frequency smoothing (noiseComp) switched off at <= 150 Hz, fading to none at 300 Hz (level calibration and tone calibration stay). 0 = as before
    static constexpr float kNoiseSmoothValley = 0.95f, kNoiseSmoothValleyBig = 0.7f, kNoiseSmoothGrain = 0.92f, kNoiseSmoothPeak = 0.35f;   // grain (< 2 dB off the local average): removed almost fully; bubbles (>= 5 dB): peaks keep 65 %, valleys 30 % static constexpr int kNoiseSmoothHalf = 9, kNoiseSmoothMax = 40;
    // Window leakage gate: anything more than kLeakDb below the strongest column within +-kLeakHalf columns is window side-lobe skirt, not signal (the reference shows none): cut to the floor.
    static constexpr float kLeakDb = 76.0f, kLeakSkirtDbPerCol = 12.0f; static constexpr int kLeakHalf = 48;   // the skirt continues the flank of the peak down to the floor at kLeakSkirtDbPerCol (the needle keeps both flank lines, like the reference), instead of stopping
    // Pure-tone calibration (video measurement vs the reference, 1 kHz sine at -16.4 dBFS: the reference peak -16.7 dB, ours -8.7 dB): a column that stands far over the dB-average of +-kLeakHalf columns is an isolated
    // tone (music never gets there: p99 of the same measure is ~7 dB, max ~18 dB) and is lowered by kPureToneDb; ramp 28 -> 40 dB. The same columns are 'fattened': their neighbours are lifted to (flank - kNeedleFatDb), i.e. a 1-column dilation: equal-level comparison on the 2nd video showed the reference's needle 1-2 columns wider at every height (tip 29 Hz vs 12 Hz at -3 dB)
    // between 200 Hz and 3.5 kHz, because the reference's needle body is ~1.2 columns wider than the bare window main lobe (measured at -5 ... -70 dB under the peak).
    static constexpr float kPureToneDb = 8.0f, kPureStartDb = 28.0f, kPureRampDb = 12.0f, kNeedleFatDb = 10.0f, kFatLoHz = 200.0f, kFatHiHz = 3500.0f;
    // HF grain: the reference pink noise is ~2x rougher than ours above 5 kHz (measured: first-difference deviation 0.29 vs 0.13 at 12-19 kHz), so the smoothing strength fades from 100 % at 4 kHz to (1 - kHfSmoothRelax) at 10 kHz and above.
    static constexpr float kHfSmoothRelax = 0.55f;
    // Music lift (video measurement, same music in both analysers: the reference reads 3-4 dB higher in the mids, 6-12 dB higher above 5 kHz, uniformly over peaks AND valleys, while pink noise matches):
    // broadband noise is the only thing the 8 dB noise compensation was calibrated for. Programme material is told from stationary noise by the slow modulation of its broadband level (pink noise: std ~0.2 dB,
    // music: ~1-4 dB over a few seconds). musF = 0..1 (smoothstep of that std, 0.35 -> 0.95 dB) scales a frequency profile (dB, anchors log2 of Hz below) added to every non-floor column.
    static constexpr float kMusicModStartDb = 0.35f, kMusicModRangeDb = 0.6f;   // displayed-curve std of the broadband level: pink 0.11 dB, music 1.1-1.4 dB (full lift from ~0.95 dB)   // measured on the displayed curves: pink 0.11 dB, music 1.1-1.4 dB
    static float musicLiftDb(float f, int speed) noexcept {
        static constexpr float mx[11] = { 3.3219f, 6.6439f, 8.2288f, 9.6439f, 11.5507f, 12.2877f, 12.9658f, 13.4252f, 13.6662f, 13.8727f, 14.2877f };   // 10 100 300 800 3k 5k 8k 11k 13k 15k 20k
        // measured music deficit vs the reference (ours - the reference, 3 clips x 3 speeds): row 0 = Slow, 1 = Medium (old Slow vs the reference Medium), 2 = Fast (old Medium vs the reference Fast). Step of ~3 dB at 13.5-14 kHz in every clip.
        static constexpr float my[3][11] = { { 0.5f, 0.5f, 0.8f, 1.7f, 1.4f, 2.0f, 2.6f, 3.2f, 3.5f, 6.4f, 6.6f },
                                              { 0.0f, 0.0f, 0.3f, 1.2f, 0.9f, 1.5f, 2.1f, 2.7f, 3.0f, 5.9f, 6.1f },
                                              { 2.5f, 1.7f, 4.2f, 3.2f, 3.7f, 3.0f, 3.7f, 4.0f, 3.9f, 7.2f, 7.8f } };
        const float* y = my[juce::jlimit(0, 2, speed)];
        const float lf = juce::jlimit(mx[0], mx[10], std::log2(std::max(10.0f, f)));
        for (int k = 0; k < 10; ++k) if (lf <= mx[k + 1]) return y[k] + (y[k + 1] - y[k]) * (lf - mx[k]) / (mx[k + 1] - mx[k]);
        return y[10];
    }
    int curSpeed = 1;
    float speedCompDb = 0.0f;   // extra noise compensation per analyser speed
    double lbMean = 0.0, lbVar = 0.0; bool lbInit = false; float musF = 0.0f;
    void updateMusicMod(const FineArr& pre, double dtMs) noexcept {
        double p = 0.0; for (size_t i = 0; i < kFine; ++i) p += std::pow(10.0, (double) juce::jlimit(-130.0f, 20.0f, fin(pre[i], -130.0f)) * 0.1);
        const double lb = 10.0 * std::log10(p + 1e-13);
        if (lb < -85.0) return;   // silence: keep the last value
        if (! lbInit) { lbMean = lb; lbVar = 0.0; lbInit = true; return; }
        if (std::fabs(lb - lbMean) > 6.0) { lbMean = lb; lbVar = 0.0; }   // level step (playback start / stop, fade): a new programme, not modulation (the old variance made pink noise look like music for ~10 s after it started)
        const double a = 1.0 - std::exp(-dtMs / 2000.0), d = lb - lbMean; lbMean += d * a; lbVar += (d * d - lbVar) * a;
        const float m = (float) std::sqrt(std::max(0.0, lbVar)), t = juce::jlimit(0.0f, 1.0f, (m - kMusicModStartDb) / kMusicModRangeDb), tgt = t * t * (3.0f - 2.0f * t);
        musF += (tgt - musF) * (float) (1.0 - std::exp(-dtMs / 600.0));
    }
    static constexpr float kLowSkirtOn = 0.0f, kLowSkirt0Db = 4.0f, kLowSkirtDbPerHz = 0.8f, kLowSkirtSpanHz = 40.0f;   // low-end skirt: a tone's flanks are held at (tone - 4 dB - 0.8 dB/Hz) within 40 Hz (the reference bass-only clip: 77 Hz sat ~20 dB under the 56 Hz tone, here ~27); full below 300 Hz, none from 600 Hz; 0 = off
    void lowSkirt(FineArr& a) const noexcept {
        if (kLowSkirtOn <= 0.0f) return;
        const FineArr src = a;
        for (size_t i = 0; i < kFine; ++i) {
            const float f = fineF[i]; if (f > 600.0f) break;
            const float w = juce::jlimit(0.0f, 1.0f, 1.0f - std::log2(std::max(f, 10.0f) / 300.0f)) * kLowSkirtOn;
            const float v0 = fin(src[i], -160.0f); float best = v0;
            for (size_t j = i; j-- > 0;) { const float d = f - fineF[j]; if (d > kLowSkirtSpanHz) break; best = std::max(best, fin(src[j], -160.0f) - (kLowSkirt0Db + kLowSkirtDbPerHz * d)); }
            for (size_t j = i + 1; j < kFine; ++j) { const float d = fineF[j] - f; if (d > kLowSkirtSpanHz) break; best = std::max(best, fin(src[j], -160.0f) - (kLowSkirt0Db + kLowSkirtDbPerHz * d)); }
            if (best > v0 && best > -100.0f) a[i] = v0 + (best - v0) * w;   // columns cut by noiseComp (side-lobe skirt, driven to ~-130 dB) must be liftable too
        }
    }
    void noiseComp(FineArr& a) const noexcept {
        std::array<double, kFine + 1> cs{}; for (size_t i = 0; i < kFine; ++i) cs[i + 1] = cs[i] + std::pow(10.0, (double) juce::jlimit(-160.0f, 30.0f, fin(a[i], -160.0f)) * 0.1);
        std::array<double, kFine + 1> cd{}; for (size_t i = 0; i < kFine; ++i) cd[i + 1] = cd[i] + (double) juce::jlimit(-130.0f, 30.0f, fin(a[i], -130.0f));
        std::array<float, kFine> lmx{}; std::array<bool, kFine> cut{}; std::array<float, kFine> pk{};
        for (size_t i = 0; i < kFine; ++i) { const size_t l = i > (size_t) kLeakHalf ? i - (size_t) kLeakHalf : 0, h = std::min(kFine, i + (size_t) kLeakHalf + 1); float m = -200.0f; for (size_t k = l; k < h; ++k) m = std::max(m, fin(a[k], -200.0f)); lmx[i] = m; }
        for (size_t i = 0; i < kFine; ++i) {
            const float v = fin(a[i], -160.0f);
            if (v < lmx[i] - kLeakDb) { cut[i] = true; continue; }                                          // side-lobe skirt of a strong peak (checked first: the skirt lives below -100 dB)
            if (v < -100.0f) continue;                                                                       // the floor / gate region is left alone
            const size_t lo = i > (size_t) kNoiseCompHalf ? i - (size_t) kNoiseCompHalf : 0, hi = std::min(kFine, i + (size_t) kNoiseCompHalf + 1);
            const double n = (double) (hi - lo), mean = (cs[hi] - cs[lo]) / std::max(1.0, n);                  // local mean power (includes the column itself)
            const float prom = v - (float) (10.0 * std::log10(mean + 1e-16));
            const float t = juce::jlimit(0.0f, 1.0f, (prom - 3.0f) / 6.0f), tone = t * t * (3.0f - 2.0f * t);   // 0 = noise-like (prom <= 3 dB), 1 = tone (prom >= 9 dB)
            const float fx = juce::jlimit(0.0f, 1.0f, std::log2(std::max(10.0f, fineF[i]) / 200.0f) / 5.3219281f);   // 0 at 200 Hz ... 1 at 8 kHz (log2(40) = 5.32)
            const float fh = juce::jlimit(0.0f, 1.0f, std::log2(std::max(10.0f, fineF[i]) / 300.0f) / 1.4150375f);   // 0 at <= 300 Hz ... 1 at >= 800 Hz: lows / low-mids keep more detail
            const float fl = juce::jlimit(0.0f, 1.0f, std::log2(std::max(10.0f, fineF[i]) / 150.0f));   // 0 at <= 150 Hz ... 1 at >= 300 Hz
            const float fhh = juce::jlimit(0.0f, 1.0f, std::log2(std::max(10.0f, fineF[i]) / 6000.0f));   // 0 at <= 6 kHz ... 1 at >= 12 kHz: a little less smoothing at the very top
            const int sh = juce::jlimit((int) (6.0f + 3.0f * fh - 2.0f * fhh), 24, (int) (700.0f / std::max(10.0f, fineF[i])));   // ~0.6 FFT bin each side below 200 Hz (rounded but defined: a kick fundamental stays apart from a bass), 6 columns at 200-500 Hz, 9 above 800 Hz
            const size_t slo = i > (size_t) sh ? i - (size_t) sh : 0, shi = std::min(kFine, i + (size_t) sh + 1);
            const float avgDb = (float) ((cd[shi] - cd[slo]) / std::max<double>(1.0, (double) (shi - slo)));      // local mean in dB (log-average)
            // Tone test for the smoothing: height over the SAME dB-average the column would be blended toward (a narrow needle has little prominence over a +-8 power mean,
            // but sits tens of dB over its dB-average). Noise peaks stay under ~8-12 dB; >= 16 dB = tone, untouched (lower threshold = more detail kept on music).
            const float dev = v - avgDb, t2 = juce::jlimit(0.0f, 1.0f, (dev - 8.0f) / 8.0f), tone2 = t2 * t2 * (3.0f - 2.0f * t2);
            const float sg = juce::jlimit(0.0f, 1.0f, (std::fabs(dev) - 2.0f) / 3.0f), sgs = sg * sg * (3.0f - 2.0f * sg);   // 0 = pixel grain, 1 = a real bubble / dip
            float str = dev < 0.0f ? kNoiseSmoothValley + (kNoiseSmoothValleyBig - kNoiseSmoothValley) * sgs : kNoiseSmoothGrain + (kNoiseSmoothPeak - kNoiseSmoothGrain) * sgs;
            // Low end: a real dip between two low peaks (kick fundamental vs bass, 55 Hz vs its 110 Hz harmonic) must stay deep. Clip vs the reference (kick + bass test): the valley was ~3.6 dB deep here, ~6.6 dB there.
            // Only real dips (sgs) are kept deeper, pixel grain is still smoothed; full effect up to 120 Hz, none from 300 Hz.
            if (dev < 0.0f) str *= 1.0f - (1.0f - kLowValleyKeep) * sgs * juce::jlimit(0.0f, 1.0f, 1.0f - std::log2(std::max(10.0f, fineF[i]) / 120.0f) / 1.3219281f);
            const float hfRelax = 1.0f - kHfSmoothRelax * juce::jlimit(0.0f, 1.0f, std::log2(std::max(10.0f, fineF[i]) / 4000.0f) / 1.3219281f);
            const size_t plo = i > (size_t) kLeakHalf ? i - (size_t) kLeakHalf : 0, phi = std::min(kFine, i + (size_t) kLeakHalf + 1);
            const float dev48 = v - (float) ((cd[phi] - cd[plo]) / std::max<double>(1.0, (double) (phi - plo)));
            const float tp = juce::jlimit(0.0f, 1.0f, (dev48 - kPureStartDb) / kPureRampDb), pure = tp * tp * (3.0f - 2.0f * tp); pk[i] = pure;
            const float vs = v + (avgDb - v) * str * hfRelax * (0.55f + 0.25f * fl + 0.2f * fh) * (1.0f - tone2) * (1.0f - kLowSmoothOff * (1.0f - fl));   // 55 % strength at <= 150 Hz, 80 % at 300 Hz, full from 800 Hz                                       // only noise-like columns move
            // Slope shaping measured against the reference on pink noise (Tilt 4.5, Maximum, Slow); raise (dB, negative = more compensation) of noise-like columns at anchors 10 Hz..20 kHz, linear in log-frequency.
            static constexpr float ax[10] = { 3.3219f, 6.6439f, 7.6439f, 8.2288f, 9.2288f, 9.9658f, 10.9658f, 12.2877f, 13.2877f, 14.2877f }, ay[10] = { 2.0f, 2.2f, 2.7f, 2.2f, 0.9f, 0.1f, -0.5f, -1.8f, -2.0f, -0.6f };   // log2(10, 100, 200, 300, 600, 1k, 2k, 5k, 10k, 20k). Re-measured with the true px/dB of every frame (clip with a resized the reference window): pink was 3 dB low below 300 Hz, ~1 dB at 1-2 kHz and 5-14 kHz, ~2 dB at 17-19 kHz
            const float lf = juce::jlimit(ax[0], ax[9], std::log2(std::max(10.0f, fineF[i])));
            float raise = ay[9]; for (int k = 0; k < 9; ++k) if (lf <= ax[k + 1]) { raise = ay[k] + (ay[k + 1] - ay[k]) * (lf - ax[k]) / (ax[k + 1] - ax[k]); break; }
            a[i] = vs - ((kNoiseCompDb + (kNoiseCompHiDb - kNoiseCompDb) * fx) - raise + aggBias(fineF[i]) + speedCompDb) * (1.0f - tone);
        }
        // pure-tone calibration: the whole needle (flank columns have a smaller dev48 than the peak, so the flag is spread over +-8 columns) drops by kPureToneDb as one piece, no step on the flanks
        { std::array<float, kFine> pm{}; for (size_t i = 0; i < kFine; ++i) if (pk[i] > 0.0f) { const size_t l = i > 8 ? i - 8 : 0, h = std::min(kFine, i + 9); for (size_t k = l; k < h; ++k) pm[k] = std::max(pm[k], pk[i]); }
          // HF comb guard: a resolved harmonic of a dense comb (saw) is flagged 'pure' too (the valleys between harmonics lower the +-48 column average), but unlike a lone sine its neighbours 9-30 columns away are
          // only a few dB below it. Above 3.5 kHz the pure-tone drop fades out for such columns (sine 10 kHz keeps the full drop; saw 220 plateau at 10-12 kHz no longer dips ~10 dB under the reference).
          std::array<float, kFine> iso{}; iso.fill(1.0f);
          for (size_t i = 0; i < kFine; ++i) if (pm[i] > 0.0f && fineF[i] >= kBridgeOnHz && ! cut[i] && a[i] > -100.0f) {
              float ref = -200.0f, nb = -200.0f; const long ii = (long) i;
              for (long k = std::max(0L, ii - 30); k <= std::min((long) kFine - 1, ii + 30); ++k) { const float x = fin(a[(size_t) k], -200.0f); if (std::labs(k - ii) <= 8) ref = std::max(ref, x); else nb = std::max(nb, x); }
              const float comb = sstep((nb - (ref - 40.0f)) / 15.0f);
              iso[i] = 1.0f - comb * sstep(std::log2(fineF[i] / kBridgeOnHz));
          }
          for (size_t i = 0; i < kFine; ++i) if (! cut[i] && pm[i] > 0.0f && a[i] > -100.0f) a[i] -= pureToneDbAt(fineF[i]) * pm[i] * iso[i];
          if (musF > 0.001f) for (size_t i = 0; i < kFine; ++i) if (! cut[i] && pm[i] <= 0.0f && a[i] > -100.0f) a[i] += musF * musicLiftDb(fineF[i], curSpeed); }
        // Side-lobe skirt: replace the cut columns by the flank of the nearest kept column, falling kLeakSkirtDbPerCol per column (from both sides, the higher wins), floor -130.
        std::array<float, kFine> fw{}, bw{}; float c = -1000.0f;
        for (size_t i = 0; i < kFine; ++i) { c = cut[i] ? c - skirtDbAt(fineF[i]) : fin(a[i], -130.0f); fw[i] = c; }
        c = -1000.0f;
        for (size_t i = kFine; i-- > 0;) { c = cut[i] ? c - skirtDbAt(fineF[i]) : fin(a[i], -130.0f); bw[i] = c; }
        for (size_t i = 0; i < kFine; ++i) if (cut[i]) a[i] = juce::jlimit(-130.0f, 20.0f, std::max(fw[i], bw[i]));
        // needle fattening (see kNeedleFatDb): lift the immediate neighbours of an isolated tone to flank - kNeedleFatDb
        const FineArr b = a;
        for (size_t i = 1; i + 1 < kFine; ++i) {
            if (fineF[i] < kFatLoHz || fineF[i] > kFatHiHz) continue;
            float m = fin(a[i], -130.0f);
            if (pk[i - 1] > 0.5f) m = std::max(m, fin(b[i - 1], -130.0f) - kNeedleFatDb);
            if (pk[i + 1] > 0.5f) m = std::max(m, fin(b[i + 1], -130.0f) - kNeedleFatDb);
            a[i] = m;
        }
    }
    // Resolved-tone handling for stationary tonal programme (a synth saw, an organ, a test tone comb). A column at high frequency covers 10-25 zero-padded bins; its displayed value is a power
    // mean, which dilutes a single harmonic by 5-8 dB (the 3.5-10 kHz part of a saw sagged ~7 dB under the reference). Columns that stand far over their local dB-average are tones: from 2.5 kHz up (full
    // from 5 kHz) they are raised toward the column PEAK (pkDelta), so a harmonic keeps its true height. tone[] (0..1) is also what bridgeValleys uses. Programme material (musF -> 1, calibrated
    // against the reference separately) is not touched: the weight is scaled by (1 - musF). Noise has no columns 16 dB over its average, so pink / white noise is unchanged (checked offline: 0.00 dB).
    // pure-tone drop by frequency (log2 interpolation 2k/5k/10k/20k -> 8/5/13.5/13 dB) and leakage-skirt slope (12 dB/col up to 3.5 kHz, rising to 40 dB/col by 8 kHz): measured against the reference on sines at 5k/10k/19k
    static float pureToneDbAt(float f) noexcept { static constexpr float x[4] = { 10.9658f, 12.2877f, 13.2877f, 14.2877f }, y[4] = { 8.0f, 5.0f, 13.5f, 13.0f }; const float l = std::log2(std::max(10.0f, f)); if (l <= x[0]) return y[0]; for (int k = 0; k < 3; ++k) if (l <= x[k + 1]) return y[k] + (y[k + 1] - y[k]) * (l - x[k]) / (x[k + 1] - x[k]); return y[3]; }
    static float skirtDbAt(float f) noexcept { return 12.0f + 28.0f * juce::jlimit(0.0f, 1.0f, std::log2(std::max(10.0f, f) / 3500.0f) / 1.19265f); }
    static float sstep(float t) noexcept { t = juce::jlimit(0.0f, 1.0f, t); return t * t * (3.0f - 2.0f * t); }
    void tonePeakBlend(FineArr& a, const FineArr& pkDelta, std::array<float, kFine>& tone) const noexcept {
        std::array<double, kFine + 1> cd{}; for (size_t i = 0; i < kFine; ++i) cd[i + 1] = cd[i] + (double) juce::jlimit(-130.0f, 30.0f, fin(a[i], -130.0f));
        const float keep = 1.0f - musF;
        for (size_t i = 0; i < kFine; ++i) {
            tone[i] = 0.0f; const float v = fin(a[i], -160.0f); if (v <= -100.0f) continue;
            const float f = std::max(10.0f, fineF[i]);
            const float fh = juce::jlimit(0.0f, 1.0f, std::log2(f / 300.0f) / 1.4150375f), fhh = juce::jlimit(0.0f, 1.0f, std::log2(f / 6000.0f));
            const int sh = juce::jlimit((int) (6.0f + 3.0f * fh - 2.0f * fhh), 24, (int) (700.0f / f));
            const size_t slo = i > (size_t) sh ? i - (size_t) sh : 0, shi = std::min(kFine, i + (size_t) sh + 1);
            const float avgDb = (float) ((cd[shi] - cd[slo]) / std::max<double>(1.0, (double) (shi - slo)));
            const float T = sstep((v - avgDb - 8.0f) / 8.0f) * keep; tone[i] = T;
            a[i] = v + pkDelta[i] * T * sstep(std::log2(f / 2500.0f)) - 3.0f * T * sstep(std::log2(f / 12000.0f) / 0.737f);   // HF: tones above ~12 kHz drop a further 3 dB (no 20 kHz hook; the reference sine 2nd harmonic)
        }
    }
    // Tent envelope with tonal sources: the skirt of a resolved tone falls kBridgeTonalDbPerBin (30 dB/bin) instead of the 4.5 dB/bin that ties noisy valleys together, and a tonal peak gets a flat top of
    // +-1 bin (a needle ~3 px wide, as in the reference). Harmonics 4 bins apart or closer therefore fuse into a plateau (the reference does the same from ~5 px), wider ones keep deep valleys down to the floor.
    static constexpr float kBridgeTonalDbPerBin = 30.0f;
    void bridgeValleys(FineArr& a, const std::array<float, kFine>* tone = nullptr) const noexcept {
        std::array<float, kFine> e{}, w{};
        for (size_t i = 0; i < kFine; ++i) { e[i] = fin(a[i], -150.0f); w[i] = (tone && e[i] > -150.0f) ? (*tone)[i] : 0.0f; }
        if (tone) { const auto e0 = e; for (size_t i = 0; i < kFine; ++i) if (fineF[i] >= kBridgeOnHz) for (int k = -1; k <= 1; ++k) { const long j = (long) i + k; if (j >= 0 && j < (long) kFine && w[(size_t) j] > 0.5f && e0[(size_t) j] > e[i]) e[i] = e0[(size_t) j]; } }
        auto step = [&](size_t i, size_t from, std::array<float, kFine>& ew) {
            const float s = bridgeSlope[i] < kBridgeTonalDbPerBin ? bridgeSlope[i] + (kBridgeTonalDbPerBin - bridgeSlope[i]) * ew[from] : bridgeSlope[i];
            const float c = e[from] - s; if (c > e[i]) { e[i] = c; ew[i] = ew[from]; } };
        auto ew = w; for (size_t i = 1; i < kFine; ++i) step(i, i - 1, ew);
        ew = w; for (size_t i = kFine - 1; i-- > 0;) step(i, i + 1, ew);
        for (size_t i = 0; i < kFine; ++i) if (e[i] > kBridgeMinDb) a[i] = e[i];
    }
    std::array<float, kFftWin> histPre{}, histPost{}; FineArr workFPre{}, workFPost{}, peakF{}; std::array<float, kFine> peakHold{};   // peakHold: seconds left before a peak starts to fall
    std::array<float, kFine> emaPeer{}, workFPeer{}; bool emaPeerInit = false;   // masking partner: power-domain EMA and the displayed (ballistic) curve
    std::array<float, kFine> emaPre{}, emaPost{}; bool emaPPInit = false;   // power-domain EMA of the clean Pre / Post frames
    std::array<float, kFine> dbPre{}, dbPost{};   // dB-domain EMA of the same frames (used below 300 Hz, see kLowDbAvg)
    std::array<float, kFine> avgPT{}, avgPN{}; bool avgInit = false;   // linear-power running average of the fine frames (calms noise-like regions)
    std::array<float, kFft> fineA{}, fineB{};

    struct Lut {
        std::array<float, kBins> f{}, nf{}, tilt{};
        std::array<float, 13> g6{}; std::array<float, 9> g4{}; std::array<float, 5> g2{}; std::array<float, 17> gv{};   // gv: wide kernel for valley calming
    } lut;

    // Blackman-Nuttall 4-term window (-98 dB sidelobes), normalised to unity DC gain like the JUCE tables (sine level unchanged). Measured on a 1 kHz sine at 8192 points / 2x padding,
    // full width in fine columns at -20 / -40 / -60 / -80 / -100 dB: Hann 2 / 4 / 9 / 20 / 45, Blackman-Nuttall 3.5 / 4.3 / 5.1 / 5.9 / 7.8 -> a needle all the way down to the floor.
    std::array<float, kFftWin> tabHi{};
    void buildWindowTab() noexcept {
        double sum = 0.0; std::array<double, kFftWin> w{};
        for (size_t i = 0; i < (size_t) kFftWin; ++i) {
            const double x = 2.0 * 3.14159265358979323846 * (double) i / (double) (kFftWin - 1);
            w[i] = 0.3635819 - 0.4891775 * std::cos(x) + 0.1365995 * std::cos(2.0 * x) - 0.0106411 * std::cos(3.0 * x); sum += w[i];
        }
        const double g = (double) kFftWin / sum; for (size_t i = 0; i < (size_t) kFftWin; ++i) tabHi[i] = (float) (w[i] * g);
    }
    void buildLut() {
        buildWindowTab();
        const float lo = std::log10(10.0f), hi = std::log10(20000.0f), inv = 1.0f / (float) (kBins - 1);
        for (size_t i = 0; i < kBins; ++i) {
            const float t = (float) i * inv;
            lut.f[i] = std::pow(10.0f, lo + t * (hi - lo));
            lut.nf[i] = std::pow(10.0f, lo + std::min(1.0f, t + inv) * (hi - lo));
            lut.tilt[i] = 4.5f * std::log2(std::max(20.0f, lut.f[i]) / 1000.0f);   // tilt stops at 20 Hz (no extra -4.5 dB towards 10 Hz)
        }
        auto gauss = [](float* d, int r) { const float s = (float) r * 0.55f, k = 1.0f / (2 * s * s); for (int j = -r; j <= r; ++j) d[j + r] = std::exp(-(float) (j * j) * k); };
        for (size_t i = 0; i < kFine; ++i) {
            const float inv2 = 1.0f / (float) (kFineCore - 1), t = (float) i * inv2;   // the step is fixed by the 10 Hz..20 kHz core; columns beyond 20 kHz simply continue it
            fineF[i] = std::pow(10.0f, lo + t * (hi - lo)); fineNF[i] = std::pow(10.0f, lo + (t + inv2) * (hi - lo));
            fineTilt[i] = 4.5f * std::log2(std::max(20.0f, fineF[i]) / 1000.0f);   // tilt stops at 20 Hz
        }
        buildBridgeSlope();
        gauss(lut.g6.data(), 6); gauss(lut.g4.data(), 4); gauss(lut.g2.data(), 2); gauss(lut.gv.data(), 8);
    }

    static float catmull(float p0, float p1, float p2, float p3, float t) noexcept {
        const float t2 = t * t, t3 = t2 * t;
        return 0.5f * ((2 * p1) + (-p0 + p2) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t2 + (-p0 + 3 * p1 - 3 * p2 + p3) * t3);
    }

    void rawSpectrum(const std::array<float, kFft>& in, Arr& out, double sr) {
        auto& data = dataRaw;
        std::fill(data.begin(), data.end(), 0.0f);
        for (size_t i = 0; i < (size_t) kFft; ++i) data[i] = fin(in[i]);
        window.multiplyWithWindowingTable(data.data(), (size_t) kFft);
        fft.performFrequencyOnlyForwardTransform(data.data());
        const float fs = (float) (sr > 8000.0 ? sr : 48000.0), fo = (float) kFft / fs; const int half = kFft / 2; const float invHalf = 1.0f / (float) half;
        auto db = [&](int b) { const int c = juce::jlimit(1, half - 1, b); return juce::jlimit(-96.0f, 12.0f, std::log(std::max(0.0f, fin(data[(size_t) c] * invHalf)) + 1e-6f) * 8.685889638f + 18.0f); };
        Arr raw{};
        for (size_t i = 0; i < kBins; ++i) {
            const float exact = lut.f[i] * fo, span = (lut.nf[i] - lut.f[i]) * fo; float v;
            if (span <= 1.25f) {
                const int b = juce::jlimit(1, half - 3, (int) std::floor(exact));
                v = catmull(db(b - 1), db(b), db(b + 1), db(b + 2), juce::jlimit(0.0f, 1.0f, exact - (float) b));
            } else {
                const int b0 = juce::jlimit(1, half - 1, (int) std::floor(exact - 0.5f * span)), b1 = juce::jlimit(b0, half - 1, (int) std::ceil(exact + 0.5f * span));
                float sq = 0; int n = 0;
                for (int b = b0; b <= b1; ++b) { const float m = fin(data[(size_t) b] * invHalf); sq += m * m; ++n; }
                v = juce::jlimit(-96.0f, 12.0f, std::log(std::sqrt(sq / (float) juce::jmax(1, n)) + 1e-6f) * 8.685889638f + 18.0f);
            }
            raw[i] = juce::jlimit(-72.0f, 6.0f, fin(v + lut.tilt[i], -72.0f));
        }
        Arr a{};
        for (int pass = 0; pass < 2; ++pass) {
            const Arr& src = pass == 0 ? raw : a; Arr& dst = pass == 0 ? a : out;
            for (int i = 0; i < (int) kBins; ++i) {
                const int r = i < 75 ? 4 : 2;   // crisper peaks (the reference medium resolution)
                const float* w = r == 4 ? lut.g4.data() : lut.g2.data();
                float ws = 0, vs = 0;
                for (int k = -r; k <= r; ++k) { const int idx = juce::jlimit(0, (int) kBins - 1, i + k); vs += src[(size_t) idx] * w[k + r]; ws += w[k + r]; }
                dst[(size_t) i] = vs / juce::jmax(1e-5f, ws);
            }
        }
    }

    // Display-only fine spectrum: log-resolved peaks (Catmull-Rom between FFT bins at low frequencies, band RMS+peak blend above)
    void fineSpectrum(const std::array<float, kFft>& in, FineArr& out, double sr) { fineSpectrumN(in.data(), kFft, kFft, fft, window, dataLo.data(), out, sr); }
    // Hi-res path: 16384-point FFT over a history stitched from the shared 4096 ring (4x finer bins: thin harmonic peaks, deep clean valleys)
    void fineSpectrumHi(const std::array<float, kFftWin>& in, FineArr& out, double sr, FineArr* pkDelta = nullptr) { fineSpectrumN(in.data(), kFftWin, kFftHi, fftHi, windowHi, dataHi.data(), out, sr, tabHi.data(), pkDelta); }

    // pkDelta (optional): per column, how many dB the PEAK of the column's bins sits over the value that is displayed (RMS blend). Only columns that cover several bins have one (0 elsewhere).
    // tonePeakBlend uses it to give resolved tones (harmonic combs) their true height at high frequencies, where a power average over 10-25 bins dilutes a single harmonic by 5-8 dB.
    void fineSpectrumN(const float* in, int nWin, int N, juce::dsp::FFT& fftN, juce::dsp::WindowingFunction<float>& winN, float* data, FineArr& out, double sr, const float* tab = nullptr, FineArr* pkDelta = nullptr) {
        std::fill(data, data + (size_t) N * 2, 0.0f);
        if (tab != nullptr) { for (int i = 0; i < nWin; ++i) data[i] = fin(in[i]) * tab[i]; }   // own window table (unity DC gain), samples nWin..N-1 stay 0 (zero-padding)
        else { for (int i = 0; i < nWin; ++i) data[i] = fin(in[i]); winN.multiplyWithWindowingTable(data, (size_t) nWin); }
        fftN.performFrequencyOnlyForwardTransform(data);
        const float fs = (float) (sr > 8000.0 ? sr : 48000.0), fo = (float) N / fs; const int half = N / 2; const float invHalf = 2.0f / (float) nWin;   // amplitude scale follows the WINDOW length, bins follow the padded FFT length
        auto db = [&](int b) { const int c = juce::jlimit(1, half - 1, b); return juce::jlimit(-160.0f, 12.0f, std::log(std::max(0.0f, fin(data[(size_t) c] * invHalf)) + 1e-9f) * 8.685889638f + kLevelOffsetDb); };   // raw level, no tilt; floor at -160 so the noise gate can see below -124
        for (size_t i = 0; i < kFine; ++i) {
            // Below the first resolvable frequency of the window (2 bins of the window length, ~11.7 Hz at 48 kHz / 8192) the level of that point is held: a flat plateau at the left end.
            const float fHold = 2.0f * fs / (float) nWin, fCol = fineF[i] < fHold ? fHold : fineF[i];
            const float exact = fCol * fo, span = (fineNF[i] - fineF[i]) * fo; float v;
            if (span <= 1.0f) {
                const int b = juce::jlimit(1, half - 3, (int) std::floor(exact)); const float tt = juce::jlimit(0.0f, 1.0f, exact - (float) b);
                // linear interpolation between bins below 60 Hz (no Catmull-Rom overshoot / bump), Catmull-Rom from 60 Hz up
                v = fineF[i] < 60.0f ? db(b) + (db(b + 1) - db(b)) * tt : catmull(db(b - 1), db(b), db(b + 1), db(b + 2), tt);
            }
            else {
                const int b0 = juce::jlimit(1, half - 1, (int) std::floor(exact)), b1 = juce::jlimit(b0, half - 1, (int) std::ceil(exact + span));
                float sq = 0, pk = 0; int n = 0; for (int b = b0; b <= b1; ++b) { const float m = fin(data[(size_t) b] * invHalf); sq += m * m; pk = std::max(pk, m); ++n; }
                // A column at high frequency spans dozens of zero-padded bins, while a harmonic occupies only ~4-6 of them: a power average would dilute it
                // by 10 dB or more and make the highs sag (tilt looks "cancelled"). Peak-weighted, like a point-sampled analyzer: peaks keep their true level.
                // column with several bins: mostly the RMS (mean power) so broadband noise sits at its true level, a little of the peak so tones keep (most of) their height
                const float rms = std::sqrt(sq / (float) juce::jmax(1, n)), wr = kAggRmsWeight * aggRmsWeight(fineF[i]), m = wr * rms + (1.0f - wr) * pk;
                v = juce::jlimit(-160.0f, 12.0f, std::log(m + 1e-9f) * 8.685889638f + kLevelOffsetDb);
                if (pkDelta) (*pkDelta)[i] = juce::jmax(0.0f, juce::jlimit(-160.0f, 12.0f, std::log(pk + 1e-9f) * 8.685889638f + kLevelOffsetDb) - v);
            }
            if (pkDelta && span <= 1.0f) (*pkDelta)[i] = 0.0f;
            // Soft-knee Noise Floor Gate on the RAW level (before the +4.5 dB/oct tilt): >= -122 dB untouched (tilt applied as usual), <= -128 dB sent to -150 dB
            // (dither / residual noise of other plug-ins gone), and in the 6 dB knee in between the tilted value is cross-faded to -150 dB with s = t^2, so the
            // tail of a reverb sinks smoothly to the floor instead of ending in a vertical wall.
            const float tilted = juce::jlimit(-124.0f, 6.0f, fin(v + fineTilt[i], -124.0f));
            if (v >= kGateTopDb) out[i] = tilted;
            else if (v <= kGateBottomDb) out[i] = -150.0f;
            else { const float t = (kGateTopDb - v) / (kGateTopDb - kGateBottomDb); const float k = t * t; out[i] = tilted + (-150.0f - tilted) * k; }
        }
    }

    // the reference draws the spectrum right up to Nyquist (24 kHz at 48 kHz) and only there drops to the floor, in a ~2 px slanted edge, not a vertical wall at 20 kHz.
    // Columns above Nyquist carry no data: from the last real column the curve falls ~95 dB over 3.5 % of the frequency, then sits on the floor. 96 kHz sessions never get there (view ends at 30 kHz).
    void nyquistCut(FineArr& a, double sr) const noexcept {
        const float nyq = (float) (0.5 * sr), w = nyq * 0.035f;
        size_t first = kFine; for (size_t i = 0; i < kFine; ++i) if (fineF[i] > nyq) { first = i; break; }
        if (first >= kFine) return;
        const float ref = first > 0 ? juce::jlimit(-150.0f, 20.0f, fin(a[first - 1], -150.0f)) : -150.0f;
        for (size_t i = first; i < kFine; ++i) { const float u = (fineF[i] - nyq) / w; a[i] = u >= 1.0f ? -150.0f : std::max(-150.0f, ref - 95.0f * u); }
    }

    static void combine(const Arr& t, const Arr& n, Arr& out) {
        for (size_t i = 0; i < kBins; ++i) {
            const double pT = std::exp((double) t[i] * fidiu::PsychoacousticMaskingEngine::kLn10Over10);
            const double pN = std::exp((double) n[i] * fidiu::PsychoacousticMaskingEngine::kLn10Over10);
            out[i] = (float) std::clamp(std::log(std::max(1e-10, pT + pN)) * fidiu::PsychoacousticMaskingEngine::k10OverLn10, -76.0, 6.0);
        }
    }

    void run() override {
        std::array<float, kFft> tB{}, nB{}, pT{}, pN{}, pMix{};
        Arr primaryComb{}, rawHeat{}; double lastRunMs = 0.0;
        auto& reg = fidiu::InstanceRegistry::getInstance();
        while (!threadShouldExit()) {
            if (!active.load(std::memory_order_relaxed)) { wait(220); continue; }
            if (!proc.isPrepared.load(std::memory_order_acquire)) { wait(50); continue; }   // processor is (re)building its buffers: do not touch the rings
            const int speed = juce::jlimit(0, 2, (int) (speedP ? speedP->load() : 1.0f));
            const bool maskOn = maskP && maskP->load() > 0.5f;
            const uint64_t selfId = proc.getInstanceId(), peerId = proc.getSelectedMaskingPeerId();
            const double now = juce::Time::getMillisecondCounterHiRes();

            fidiu::CachedSpectrum256 self;
            if (!reg.tryGetCachedSpectrum(selfId, now, 34.0, true, self)) {
                proc.copyFftSamples(tB, nB);
                float e = 0; for (float v : tB) e += std::abs(v); for (float v : nB) e += std::abs(v);
                self.hasAudio = e > 1e-4f; self.hasSplit = true; self.sampleRate = proc.getSampleRateSafe(); self.timestampMs = now;
                if (self.hasAudio) { rawSpectrum(tB, self.transDb, self.sampleRate); rawSpectrum(nB, self.tonalDb, self.sampleRate); combine(self.transDb, self.tonalDb, self.combinedDb); }
                else { self.transDb.fill(-70.0f); self.tonalDb.fill(-70.0f); self.combinedDb.fill(-72.0f); }
                reg.publishCachedSpectrum(selfId, self);
            }
            for (size_t i = 0; i < kBins; ++i) { self.transDb[i] = fin(self.transDb[i], -70.0f); self.tonalDb[i] = fin(self.tonalDb[i], -70.0f); self.combinedDb[i] = fin(self.combinedDb[i], -72.0f); }
            const bool fr = frozen.load(std::memory_order_relaxed);
            // Time-based ballistics (independent of the ~33 ms loop / throttled 90 ms): one-pole smoothing with time constants in ms,
            // slow & rounded like the reference. coef = 1 - exp(-dt / tau).
            const double dtMs = lastRunMs > 0.0 ? juce::jlimit(5.0, 250.0, now - lastRunMs) : 33.0; lastRunMs = now;
            auto coef = [dtMs](double tau) { return (float) (1.0 - std::exp(-dtMs / tau)); };
            // Speed remap (music clips vs the reference: the old Slow / Medium / Fast behaved like the reference's Medium / Fast / Very Fast): Medium = the old Slow, Fast = the old Medium, and the new Slow is ~1.6x slower than the old Slow (the reference Slow).
            static constexpr double kRiseTau[3] = { 480.0, 300.0, 170.0 }, kFallTau[3] = { 2400.0, 1500.0, 900.0 }, kPullTau[3] = { 4200.0, 2600.0, 1600.0 };
            const float rise = coef(kRiseTau[speed]), fall = coef(kFallTau[speed]);
            curSpeed = speed;
            speedCompDb = speed == 2 ? 0.6f : 0.0f;   // Fast (= old Medium): pink ~0.6 dB over the reference (old Fast measured +1.2, old Slow 0)
            // fine (displayed) curve only: fast attack, quicker fall so valleys between harmonics drop promptly (reference-like)
            // reference style ballistics: near-instant attack, then a LINEAR fall in dB per second (Slow / Medium / Fast = 10 / 20 / 40 dB/s)
            static constexpr float kDecayDbPerSec[3] = { 11.0f, 18.5f, 34.0f };   // new Slow / Medium (= old Slow) / Fast (= old Medium); the reference Slow falls ~0.6x as fast as its Medium (median fall 5.9 vs 9.4-10 dB/s on the same kind of music)   // Medium = 34 dB/s: the spectrum is gone ~2 s after the signal stops (the reference)
            const float dtSec = (float) (dtMs * 0.001), decDb = kDecayDbPerSec[speed] * dtSec;
            std::array<float, kFine> riseTab{};   // attack tau per column: 34 ms from 1 kHz up, easing to 74 ms at <= 150 Hz (the reference does not throw thin spikes up at the lows)
            for (size_t i = 0; i < kFine; ++i) riseTab[i] = coef((speed == 0 ? 1.4 : 1.0) * (34.0 + kLowAttackSlow * 40.0 * (double) juce::jlimit(0.0f, 1.0f, std::log2(1000.0f / std::max(10.0f, fineF[i])) / 2.7369656f)));   // attack: one-pole, tau 30 ms (faster than the release: peaks form quickly, then fall slowly): peaks rise quickly but smoothly, no nervous per-frame jumps
            constexpr float kPeakHoldSec = 1.8f, kPeakFallDbPerSec = 20.0f;
            const float pull = coef(kPullTau[speed]);   // long, smooth fade towards the floor when the signal stops
            if (!fr) {
                for (size_t i = 0; i < kBins; ++i) {
                    if (self.hasAudio) {
                        workT[i] += (self.transDb[i] - workT[i]) * (self.transDb[i] > workT[i] ? rise : fall);
                        workN[i] += (self.tonalDb[i] - workN[i]) * (self.tonalDb[i] > workN[i] ? rise : fall);
                    } else { workT[i] = workT[i] * (1 - pull) - 70.0f * pull; workN[i] = workN[i] * (1 - pull) - 70.0f * pull; }
                }
            }
            if (!fr) {
                if (self.hasAudio) {
                    FineArr ft{}, fn{};
                    {
                        const int wp = proc.copyFftSamplesWithPos(fineA, fineB);
                        const double elapsedSamples = histLastMs > 0.0 ? (now - histLastMs) * 0.001 * self.sampleRate : 1.0e9;
                        int delta = histLastWp < 0 ? kFft : ((wp - histLastWp) & (kFft - 1));
                        bool gap = histLastWp < 0 || elapsedSamples > (double) kFft * 0.9;
                        if (gap) { histContig = 0; delta = kFft; histA.fill(0.0f); histB.fill(0.0f); }   // restart cleanly: zeros + the fresh 4096 samples
                        if (delta > 0) {
                            std::memmove(histA.data(), histA.data() + delta, sizeof(float) * (size_t) (kFftWin - delta));
                            std::memmove(histB.data(), histB.data() + delta, sizeof(float) * (size_t) (kFftWin - delta));
                            std::copy(fineA.end() - delta, fineA.end(), histA.end() - delta);
                            std::copy(fineB.end() - delta, fineB.end(), histB.end() - delta);
                            histContig = std::min(kFftWin, histContig + delta);
                        }
                        histLastWp = wp; histLastMs = now;
                    }
                    // always the single 8192-point Blackman-Harris analysis (no window switching); right after a gap the missing
                    // part of the window is simply zero for the first ~100 ms
                    FineArr dT{}, dN{}; fineSpectrumHi(histA, ft, self.sampleRate, &dT); fineSpectrumHi(histB, fn, self.sampleRate, &dN);
                    // Average in the POWER domain over ~130 ms (reference style): stable harmonics are untouched, while the random bin-to-bin
                    // fluctuations of noise-like regions (Rayleigh dips / spikes of a single FFT frame) collapse onto their mean level.
                    {
                        const float a = avgInit ? coef(130.0) : 1.0f; avgInit = true;
                        for (size_t i = 0; i < kFine; ++i) {
                            const float pt = std::exp(juce::jlimit(-124.0f, 12.0f, fin(ft[i], -124.0f)) * 0.230258509f), pn = std::exp(juce::jlimit(-124.0f, 12.0f, fin(fn[i], -124.0f)) * 0.230258509f);
                            avgPT[i] = fin(avgPT[i] + (pt - avgPT[i]) * a, 1e-13f); avgPN[i] = fin(avgPN[i] + (pn - avgPN[i]) * a, 1e-13f);
                            ft[i] = std::log(std::max(avgPT[i], 1e-13f)) * 4.34294482f; fn[i] = std::log(std::max(avgPN[i], 1e-13f)) * 4.34294482f;
                        }
                    }
                    std::array<float, kFine> toneT{}, toneN{}; tonePeakBlend(ft, dT, toneT); tonePeakBlend(fn, dN, toneN); noiseComp(ft); noiseComp(fn); bridgeValleys(ft, &toneT); bridgeValleys(fn, &toneN);
                    auto upd = [&](FineArr& w, const FineArr& tg) {
                        for (size_t i = 0; i < kFine; ++i) {
                            const float t = fin(tg[i], -124.0f), cur = fin(w[i], -124.0f);
                            // Low end: besides the constant fall (dB/s) the display also falls in proportion to the distance still to cover, so a column that the signal has left (the kick sweep through 80 Hz between two
                            // hits) drops fast at first and slows near the target, like the reference (clip: its valley swings 5 <-> 22 dB with the kick, ours only 7 <-> 10). Full effect up to 200 Hz, none from 600 Hz.
                            const float lwF = kLowGapFall * juce::jlimit(0.0f, 1.0f, 1.0f - std::log2(std::max(10.0f, fineF[i]) / 200.0f) / 1.5849625f);
                            const float fallStep = decDb * decayFactor(cur) + (cur > t + kLowGapDeadDb ? lwF * (cur - t - kLowGapDeadDb) * dtSec : 0.0f);
                            w[i] = juce::jlimit(-130.0f, 20.0f, t > cur ? cur + (t - cur) * riseTab[i] : std::max(t, cur - fallStep));
                        }
                        smoothLow(w);
                    };
                    upd(workFT, ft); upd(workFN, fn);
                    // Main curve: same 8192-pt Blackman-Harris analysis, but fed from the clean mono Pre / Post rings (no splitter in the path)
                    {
                        proc.copyAnalyzerRings(histPre.data(), histPost.data(), kFftWin);
                        FineArr fp{}, fq{};
                        FineArr dP{}, dQ{}; fineSpectrumHi(histPre, fp, self.sampleRate, &dP); fineSpectrumHi(histPost, fq, self.sampleRate, &dQ);
                        updateMusicMod(fp, dtMs); std::array<float, kFine> toneP{}, toneQ{}; tonePeakBlend(fp, dP, toneP); tonePeakBlend(fq, dQ, toneQ); noiseComp(fp); noiseComp(fq); bridgeValleys(fp, &toneP); bridgeValleys(fq, &toneQ); lowSkirt(fp); lowSkirt(fq);
                        // temporal smoothing in the POWER domain, tau ~50 ms (attack of the main curve; no jitter from the FFT window phase). The release is not touched here:
                        // the dB-domain fall (34 dB/s) in upd() is far slower than this filter, so it alone sets the decay.
                        {
                            const float a50 = emaPPInit ? coef(50.0) : 1.0f; const bool emaPPInitDb = emaPPInit; emaPPInit = true;
                            for (size_t i = 0; i < kFine; ++i) {
                                const float lwT = juce::jlimit(0.0f, 1.0f, 1.0f - std::log2(std::max(10.0f, fineF[i]) / 60.0f) / 0.2630344f);   // 1 up to 60 Hz, 0 from 72 Hz
                                const float a = (emaPPInitDb && lwT > 0.0f && kLowEmaExtraMs > 0.0f) ? coef(50.0 + (double) (kLowEmaExtraMs * lwT)) : a50;
                                const float pp = std::exp(juce::jlimit(-160.0f, 20.0f, fin(fp[i], -160.0f)) * 0.230258509f), pq = std::exp(juce::jlimit(-160.0f, 20.0f, fin(fq[i], -160.0f)) * 0.230258509f);
                                emaPre[i] = fin(emaPre[i] + (pp - emaPre[i]) * a, 1e-16f); emaPost[i] = fin(emaPost[i] + (pq - emaPost[i]) * a, 1e-16f);
                                const float dp = juce::jlimit(-160.0f, 20.0f, fin(fp[i], -160.0f)), dq = juce::jlimit(-160.0f, 20.0f, fin(fq[i], -160.0f));
                                dbPre[i] = emaPPInitDb ? dbPre[i] + (dp - dbPre[i]) * a : dp; dbPost[i] = emaPPInitDb ? dbPost[i] + (dq - dbPost[i]) * a : dq;
                                const float lw = kLowDbAvg * juce::jlimit(0.0f, 1.0f, 1.0f - std::log2(std::max(10.0f, fineF[i]) / 150.0f));   // 1 up to 150 Hz, 0 from 300 Hz
                                const float pPow = std::log(std::max(emaPre[i], 1e-16f)) * 4.34294482f, qPow = std::log(std::max(emaPost[i], 1e-16f)) * 4.34294482f;
                                fp[i] = pPow + (std::min(dbPre[i], pPow) - pPow) * lw; fq[i] = qPow + (std::min(dbPost[i], qPow) - qPow) * lw;   // never above the power mean (the dB mean is <= it by Jensen, min() only guards rounding)
                                if (kHighCutDb != 0.0f && fineF[i] > 9000.0f) { const float lwH = juce::jlimit(0.0f, 1.0f, std::log2(fineF[i] / 9000.0f) / 0.7369656f); if (fp[i] > -110.0f) fp[i] -= kHighCutDb * lwH; if (fq[i] > -110.0f) fq[i] -= kHighCutDb * lwH; }
                                if (kLowLiftDb != 0.0f) { const float lwL = juce::jlimit(0.0f, 1.0f, 1.0f - std::log2(std::max(10.0f, fineF[i]) / 60.0f) / 0.5849625f); if (fp[i] > -110.0f) fp[i] += kLowLiftDb * lwL; if (fq[i] > -110.0f) fq[i] += kLowLiftDb * lwL; }   // 1 up to 60 Hz, 0 from 90 Hz
                            }
                        }
                        upd(workFPre, fp); upd(workFPost, fq);   // raw frames: no 130 ms averaging on the clean Pre / Post curves
                        for (size_t i = 0; i < kFine; ++i) {      // peak hold: freeze 1.8 s after the peak, then fall 20 dB/s
                            const float c = workFPost[i];
                            if (c >= peakF[i]) { peakF[i] = c; peakHold[i] = kPeakHoldSec; }
                            else if (peakHold[i] > 0.0f) peakHold[i] -= dtSec;
                            else peakF[i] = std::max(c, peakF[i] - kPeakFallDbPerSec * dtSec * decayFactor(peakF[i]));
                        }
                    }
                } else { emaPPInit = false; for (size_t i = 0; i < kFine; ++i) {   // no signal: everything keeps falling linearly (same dB/s as the live decay) to the floor
                    for (auto* w : { &workFT, &workFN, &workFPre, &workFPost }) (*w)[i] = std::max(-124.0f, fin((*w)[i], -124.0f) - decDb * decayFactor(fin((*w)[i], -124.0f)));
                    if (peakHold[i] > 0.0f) peakHold[i] -= dtSec; else peakF[i] = std::max(-124.0f, fin(peakF[i], -124.0f) - kPeakFallDbPerSec * dtSec * decayFactor(fin(peakF[i], -124.0f)));
                }
                }
                for (auto* w : { &workFT, &workFN, &workFPre, &workFPost, &peakF }) smoothLow(*w);
            }
            bool peerOk = false;
            if (!maskOn || peerId == 0) {
                for (size_t i = 0; i < kBins; ++i) { workC[i] = workC[i] * (1 - pull) - 72.0f * pull; workH[i] *= 0.76f; if (workH[i] < 0.002f) workH[i] = 0; }
            } else {
                fidiu::CachedSpectrum256 ps;
                bool found = reg.tryGetCachedSpectrum(peerId, now, 38.0, false, ps);
                if (!found) {
                    double sr = proc.getSampleRateSafe();
                    found = reg.copyPeerAudioRings(peerId, pT, pN, sr);
                    if (found) {
                        float e = 0; for (size_t k = 0; k < (size_t) kFft; ++k) { pMix[k] = pT[k] + pN[k]; e += std::abs(pMix[k]); }
                        ps.hasAudio = e > 1e-4f; ps.hasSplit = false; ps.sampleRate = sr; ps.timestampMs = now;
                        if (ps.hasAudio) rawSpectrum(pMix, ps.combinedDb, sr); else ps.combinedDb.fill(-72.0f);
                        reg.publishCachedSpectrum(peerId, ps);
                    }
                }
                if (!found || !ps.hasAudio) {
                    for (size_t i = 0; i < kBins; ++i) { workC[i] = workC[i] * (1 - pull) - 72.0f * pull; workH[i] *= 0.78f; if (workH[i] < 0.002f) workH[i] = 0; }
                } else {
                    peerOk = true;
                    for (size_t i = 0; i < kBins; ++i) { const float pc = fin(ps.combinedDb[i], -72.0f); workC[i] += (pc - workC[i]) * (pc > workC[i] ? rise : fall); }
                    if (self.hasAudio) {
                        combine(workT, workN, primaryComb);
                        fidiu::PsychoacousticMaskingEngine::computePsychoacousticMasking256(primaryComb, workC, rawHeat, 0.68f);
                        const float hr = coef(kRiseTau[speed] * 1.4), hf = coef(kFallTau[speed] * 0.6);
                        for (size_t i = 0; i < kBins; ++i) workH[i] += (rawHeat[i] - workH[i]) * (rawHeat[i] > workH[i] ? hr : hf);
                    } else { const float hold = (float) std::exp(-dtMs / 2500.0); for (size_t i = 0; i < kBins; ++i) { workH[i] *= hold; if (workH[i] < 0.002f) workH[i] = 0; } }   // own track silent (a kick between hits): the map is held and fades slowly (tau 2.5 s) instead of flickering with every hit
                }
            }
            {   // The partner's fine curve (cheapest route: the shared 4096-sample ring, one 4096-point FFT): the same fine columns, tilt and gate as the displayed spectra, a 50 ms power EMA and the same attack / linear fall
                bool peerFine = false;
                if (maskOn && peerId != 0 && !fr) {
                    double psr = 48000.0;
                    if (reg.copyPeerAudioRings(peerId, pT, pN, psr)) {
                        float e = 0.0f; for (size_t k = 0; k < (size_t) kFft; ++k) { pMix[k] = pT[k] + pN[k]; e += std::abs(pMix[k]); }
                        if (e > 1e-4f) {
                            FineArr fp{}; fineSpectrum(pMix, fp, psr);
                            const float a50 = emaPeerInit ? coef(50.0) : 1.0f; emaPeerInit = true;
                            for (size_t i = 0; i < kFine; ++i) {
                                const float pp = std::exp(juce::jlimit(-124.0f, 12.0f, fin(fp[i], -124.0f)) * 0.230258509f);
                                emaPeer[i] = fin(emaPeer[i] + (pp - emaPeer[i]) * a50, 1e-16f);
                                const float t = std::log(std::max(emaPeer[i], 1e-16f)) * 4.34294482f, cur = fin(workFPeer[i], -124.0f);
                                workFPeer[i] = juce::jlimit(-130.0f, 20.0f, t > cur ? cur + (t - cur) * riseTab[i] : std::max(t, cur - decDb * decayFactor(cur)));
                            }
                            peerFine = true;
                        }
                    }
                }
                if (!peerFine) { emaPeerInit = false; for (size_t i = 0; i < kFine; ++i) workFPeer[i] = std::max(-124.0f, fin(workFPeer[i], -124.0f) - decDb * decayFactor(fin(workFPeer[i], -124.0f))); }
            }
            {
                const juce::SpinLock::ScopedLockType sl(lock);
                const int back = 1 - frontIdx; auto& d = snap[back];
                d.fPeer = workFPeer;
                d.fTrans = workFT; d.fTonal = workFN; d.fPre = workFPre; d.fPost = workFPost; d.fPeak = peakF; d.trans = workT; d.tonal = workN; d.comp = workC; d.heat = workH; d.hasAudio = self.hasAudio; d.hasPeer = peerOk; d.seq = ++seqCounter;
                { const double srNow = self.sampleRate > 8000.0 ? self.sampleRate : 48000.0;   // the curve ends at Nyquist (shown copies only; the running state is untouched)
                  nyquistCut(d.fTrans, srNow); nyquistCut(d.fTonal, srNow); nyquistCut(d.fPre, srNow); nyquistCut(d.fPost, srNow); nyquistCut(d.fPeak, srNow); nyquistCut(d.fPeer, srNow); }
                frontIdx = back;
            }
            // hop of 1024 samples on the 8192-point Blackman-Harris window (87.5 % overlap): one analysis every ~21 ms at 48 kHz, so harmonics gliding between bins
            // never jump and the scalloping ripple is averaged out by the next frames
            const double srRaw = proc.getSampleRateSafe(); const double srNow = (std::isfinite(srRaw) && srRaw > 8000.0) ? srRaw : 48000.0; const int hopMs = juce::jlimit(10, 40, (int) std::round(1024.0 * 1000.0 / srNow));   // never 0 / NaN
            wait(throttled.load(std::memory_order_relaxed) ? 90 : hopMs);
        }
    }
};

} // namespace fidiu::ui
