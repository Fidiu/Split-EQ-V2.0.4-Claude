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
    static constexpr int kFftWin = 8192;              // analysis window = Pro-Q 4 "Maximum" resolution (8192 points)
    static constexpr int kFftHi = 16384;              // FFT length: the 8192-sample window is zero-padded 2x (smoother interpolation, same resolution)
    static constexpr size_t kFine = 1024;            // display-only high-resolution bins (10 Hz..20 kHz, log)
    using FineArr = std::array<float, kFine>;

    struct Snapshot {
        Arr trans{}, tonal{}, comp{}, heat{};
        FineArr fTrans{}, fTonal{};
        bool hasAudio = false, hasPeer = false;
        uint64_t seq = 0;
    };

    explicit SpectrumAnalyzer(FidiuSplitEQAudioProcessor& p)
        : juce::Thread("Fidiu Spectrum Analyzer"), proc(p), fft(FidiuSplitEQAudioProcessor::kFftOrder),
          window((size_t) kFft, juce::dsp::WindowingFunction<float>::hann),
          fftHi(14), windowHi((size_t) kFftWin, juce::dsp::WindowingFunction<float>::blackmanHarris)   // -92 dB sidelobes: no leakage "skirts" or hash between harmonics
    {
        speedP = proc.apvts.getRawParameterValue("analyzerSpeed");
        maskP = proc.apvts.getRawParameterValue("maskingOn");
        workFT.fill(-70.0f); workFN.fill(-70.0f); workT.fill(-70.0f); workN.fill(-70.0f); workC.fill(-72.0f); workH.fill(0.0f);
        snap[0].trans = snap[1].trans = workT; snap[0].tonal = snap[1].tonal = workN; snap[0].comp = snap[1].comp = workC;
        buildLut();
    }
    ~SpectrumAnalyzer() override { stopThread(1500); }

    void start() { if (!isThreadRunning()) startThread(juce::Thread::Priority::low); }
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
    std::vector<float> dataLo, dataHi;
    // stitched history for the hi-res path
    std::array<float, kFftWin> histA{}, histB{}; int histContig = 0, histLastWp = -1; double histLastMs = 0.0;
    std::atomic<float>* speedP = nullptr; std::atomic<float>* maskP = nullptr;
    std::atomic<bool> active{ true }, throttled{ false }, frozen{ false };
    mutable juce::SpinLock lock; Snapshot snap[2]; int frontIdx = 0; uint64_t seqCounter = 0;
    Arr workT{}, workN{}, workC{}, workH{};
    FineArr workFT{}, workFN{}, fineF{}, fineNF{}, fineTilt{};
    std::array<float, kFine> avgPT{}, avgPN{}; bool avgInit = false;   // linear-power running average of the fine frames (calms noise-like regions)
    std::array<float, kFft> fineA{}, fineB{};

    struct Lut {
        std::array<float, kBins> f{}, nf{}, tilt{};
        std::array<float, 13> g6{}; std::array<float, 9> g4{}; std::array<float, 5> g2{}; std::array<float, 17> gv{};   // gv: wide kernel for valley calming
    } lut;

    void buildLut() {
        const float lo = std::log10(10.0f), hi = std::log10(20000.0f), inv = 1.0f / (float) (kBins - 1);
        for (size_t i = 0; i < kBins; ++i) {
            const float t = (float) i * inv;
            lut.f[i] = std::pow(10.0f, lo + t * (hi - lo));
            lut.nf[i] = std::pow(10.0f, lo + std::min(1.0f, t + inv) * (hi - lo));
            lut.tilt[i] = 4.5f * std::log2(std::max(10.0f, lut.f[i]) / 1000.0f);
        }
        auto gauss = [](float* d, int r) { const float s = (float) r * 0.55f, k = 1.0f / (2 * s * s); for (int j = -r; j <= r; ++j) d[j + r] = std::exp(-(float) (j * j) * k); };
        for (size_t i = 0; i < kFine; ++i) {
            const float t = (float) i / (float) (kFine - 1), inv2 = 1.0f / (float) (kFine - 1);
            fineF[i] = std::pow(10.0f, lo + t * (hi - lo)); fineNF[i] = std::pow(10.0f, lo + std::min(1.0f, t + inv2) * (hi - lo));
            fineTilt[i] = 4.5f * std::log2(std::max(10.0f, fineF[i]) / 1000.0f);
        }
        gauss(lut.g6.data(), 6); gauss(lut.g4.data(), 4); gauss(lut.g2.data(), 2); gauss(lut.gv.data(), 8);
    }

    static float catmull(float p0, float p1, float p2, float p3, float t) noexcept {
        const float t2 = t * t, t3 = t2 * t;
        return 0.5f * ((2 * p1) + (-p0 + p2) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t2 + (-p0 + 3 * p1 - 3 * p2 + p3) * t3);
    }

    void rawSpectrum(const std::array<float, kFft>& in, Arr& out, double sr) {
        std::vector<float> data((size_t) kFft * 2, 0.0f);
        std::copy(in.begin(), in.end(), data.begin());
        window.multiplyWithWindowingTable(data.data(), (size_t) kFft);
        fft.performFrequencyOnlyForwardTransform(data.data());
        const float fs = (float) (sr > 8000.0 ? sr : 48000.0), fo = (float) kFft / fs; const int half = kFft / 2; const float invHalf = 1.0f / (float) half;
        auto db = [&](int b) { const int c = juce::jlimit(1, half - 1, b); return juce::jlimit(-96.0f, 12.0f, std::log(data[(size_t) c] * invHalf + 1e-6f) * 8.685889638f + 18.0f); };
        Arr raw{};
        for (size_t i = 0; i < kBins; ++i) {
            const float exact = lut.f[i] * fo, span = (lut.nf[i] - lut.f[i]) * fo; float v;
            if (span <= 1.25f) {
                const int b = juce::jlimit(1, half - 3, (int) std::floor(exact));
                v = catmull(db(b - 1), db(b), db(b + 1), db(b + 2), juce::jlimit(0.0f, 1.0f, exact - (float) b));
            } else {
                const int b0 = juce::jlimit(1, half - 1, (int) std::floor(exact - 0.5f * span)), b1 = juce::jlimit(b0, half - 1, (int) std::ceil(exact + 0.5f * span));
                float sq = 0; int n = 0;
                for (int b = b0; b <= b1; ++b) { const float m = data[(size_t) b] * invHalf; sq += m * m; ++n; }
                v = juce::jlimit(-96.0f, 12.0f, std::log(std::sqrt(sq / (float) juce::jmax(1, n)) + 1e-6f) * 8.685889638f + 18.0f);
            }
            raw[i] = juce::jlimit(-72.0f, 6.0f, v + lut.tilt[i]);
        }
        Arr a{};
        for (int pass = 0; pass < 2; ++pass) {
            const Arr& src = pass == 0 ? raw : a; Arr& dst = pass == 0 ? a : out;
            for (int i = 0; i < (int) kBins; ++i) {
                const int r = i < 75 ? 4 : 2;   // crisper peaks (Pro-Q 4 medium resolution)
                const float* w = r == 4 ? lut.g4.data() : lut.g2.data();
                float ws = 0, vs = 0;
                for (int k = -r; k <= r; ++k) { const int idx = juce::jlimit(0, (int) kBins - 1, i + k); vs += src[(size_t) idx] * w[k + r]; ws += w[k + r]; }
                dst[(size_t) i] = vs / juce::jmax(1e-5f, ws);
            }
        }
    }

    // Display-only fine spectrum: log-resolved peaks (Catmull-Rom between FFT bins at low frequencies, band RMS+peak blend above)
    void fineSpectrum(const std::array<float, kFft>& in, FineArr& out, double sr) { fineSpectrumN(in.data(), kFft, kFft, fft, window, dataLo, out, sr); }
    // Hi-res path: 16384-point FFT over a history stitched from the shared 4096 ring (4x finer bins: thin harmonic peaks, deep clean valleys)
    void fineSpectrumHi(const std::array<float, kFftWin>& in, FineArr& out, double sr) { fineSpectrumN(in.data(), kFftWin, kFftHi, fftHi, windowHi, dataHi, out, sr); }

    void fineSpectrumN(const float* in, int nWin, int N, juce::dsp::FFT& fftN, juce::dsp::WindowingFunction<float>& winN, std::vector<float>& data, FineArr& out, double sr) {
        data.assign((size_t) N * 2, 0.0f);
        std::copy(in, in + nWin, data.begin());                       // samples nWin..N-1 stay 0 (zero-padding)
        winN.multiplyWithWindowingTable(data.data(), (size_t) nWin);
        fftN.performFrequencyOnlyForwardTransform(data.data());
        const float fs = (float) (sr > 8000.0 ? sr : 48000.0), fo = (float) N / fs; const int half = N / 2; const float invHalf = 2.0f / (float) nWin;   // amplitude scale follows the WINDOW length, bins follow the padded FFT length
        auto db = [&](int b) { const int c = juce::jlimit(1, half - 1, b); return juce::jlimit(-124.0f, 12.0f, std::log(data[(size_t) c] * invHalf + 1e-7f) * 8.685889638f + 18.0f); };
        for (size_t i = 0; i < kFine; ++i) {
            const float exact = fineF[i] * fo, span = (fineNF[i] - fineF[i]) * fo; float v;
            if (span <= 1.0f) { const int b = juce::jlimit(1, half - 3, (int) std::floor(exact)); v = catmull(db(b - 1), db(b), db(b + 1), db(b + 2), juce::jlimit(0.0f, 1.0f, exact - (float) b)); }
            else {
                const int b0 = juce::jlimit(1, half - 1, (int) std::floor(exact)), b1 = juce::jlimit(b0, half - 1, (int) std::ceil(exact + span));
                float sq = 0, pk = 0; int n = 0; for (int b = b0; b <= b1; ++b) { const float m = data[(size_t) b] * invHalf; sq += m * m; pk = std::max(pk, m); ++n; }
                // A column at high frequency spans dozens of zero-padded bins, while a harmonic occupies only ~4-6 of them: a power average would dilute it
                // by 10 dB or more and make the highs sag (tilt looks "cancelled"). Peak-weighted, like a point-sampled analyzer: peaks keep their true level.
                const float m = 0.25f * std::sqrt(sq / (float) juce::jmax(1, n)) + 0.75f * pk;
                v = juce::jlimit(-124.0f, 12.0f, std::log(m + 1e-7f) * 8.685889638f + 18.0f);
            }
            out[i] = juce::jlimit(-124.0f, 6.0f, v + fineTilt[i]);
        }
        FineArr t = out; for (size_t i = 1; i + 1 < kFine; ++i) out[i] = 0.25f * t[i - 1] + 0.5f * t[i] + 0.25f * t[i + 1];   // light 3-tap, keeps narrow peaks
        // Valley calming: peaks stay as they are, but dips below the local mean are pulled towards it (kills the narrow micro-oscillations between
        // harmonics), then valleys are deepened by up to 3 dB relative to the local peak envelope (Pro-Q-like lower, quieter floor).
        t = out;
        for (size_t i = 0; i < kFine; ++i) {
            float wv = 0, ws = 0, env = t[i];
            for (int k = -8; k <= 8; ++k) { const size_t j = (size_t) juce::jlimit(0, (int) kFine - 1, (int) i + k); const float w = lut.gv[(size_t) (k + 8)]; wv += t[j] * w; ws += w; }
            wv /= ws;
            for (int k = -20; k <= 20; k += 2) env = std::max(env, t[(size_t) juce::jlimit(0, (int) kFine - 1, (int) i + k)]);
            const float dip = wv - t[i];
            float v = dip > 0.0f ? t[i] + dip * juce::jlimit(0.0f, 1.0f, dip / 8.0f) * 0.55f * juce::jlimit(0.0f, 1.0f, (18.0f - dip) / 6.0f) : t[i];   // deep valleys (dip > 18 dB) stay deep
            v -= juce::jlimit(0.0f, 1.0f, (env - wv) / 24.0f) * 3.0f;
            out[i] = v;
        }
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
            const bool fr = frozen.load(std::memory_order_relaxed);
            // Time-based ballistics (independent of the ~33 ms loop / throttled 90 ms): one-pole smoothing with time constants in ms,
            // slow & rounded like Pro-Q 4. coef = 1 - exp(-dt / tau).
            const double dtMs = lastRunMs > 0.0 ? juce::jlimit(5.0, 250.0, now - lastRunMs) : 33.0; lastRunMs = now;
            auto coef = [dtMs](double tau) { return (float) (1.0 - std::exp(-dtMs / tau)); };
            static constexpr double kRiseTau[3] = { 300.0, 170.0, 85.0 }, kFallTau[3] = { 1500.0, 900.0, 420.0 }, kPullTau[3] = { 2600.0, 1600.0, 750.0 };
            const float rise = coef(kRiseTau[speed]), fall = coef(kFallTau[speed]);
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
                    fineSpectrumHi(histA, ft, self.sampleRate); fineSpectrumHi(histB, fn, self.sampleRate);
                    // Average in the POWER domain over ~130 ms (Pro-Q style): stable harmonics are untouched, while the random bin-to-bin
                    // fluctuations of noise-like regions (Rayleigh dips / spikes of a single FFT frame) collapse onto their mean level.
                    {
                        const float a = avgInit ? coef(130.0) : 1.0f; avgInit = true;
                        for (size_t i = 0; i < kFine; ++i) {
                            const float pt = std::exp(ft[i] * 0.230258509f), pn = std::exp(fn[i] * 0.230258509f);
                            avgPT[i] += (pt - avgPT[i]) * a; avgPN[i] += (pn - avgPN[i]) * a;
                            ft[i] = std::log(std::max(avgPT[i], 1e-13f)) * 4.34294482f; fn[i] = std::log(std::max(avgPN[i], 1e-13f)) * 4.34294482f;
                        }
                    }
                    // valleys (far below the local envelope) rise 3x slower than peaks: spikes of noise between harmonics barely register
                    const float riseV = coef(kRiseTau[speed] * 3.0);
                    auto upd = [&](FineArr& w, const FineArr& tg) {
                        FineArr prev = w;
                        for (size_t i = 0; i < kFine; ++i) {
                            float env = prev[i]; for (int k = -10; k <= 10; k += 2) env = std::max(env, prev[(size_t) juce::jlimit(0, (int) kFine - 1, (int) i + k)]);
                            const float r = (env - prev[i] > 10.0f) ? riseV : rise;
                            w[i] += (tg[i] - w[i]) * (tg[i] > w[i] ? r : fall);
                        }
                    };
                    upd(workFT, ft); upd(workFN, fn);
                } else for (size_t i = 0; i < kFine; ++i) { workFT[i] = workFT[i] * (1 - pull) - 70.0f * pull; workFN[i] = workFN[i] * (1 - pull) - 70.0f * pull; }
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
                    for (size_t i = 0; i < kBins; ++i) workC[i] += (ps.combinedDb[i] - workC[i]) * (ps.combinedDb[i] > workC[i] ? rise : fall);
                    if (self.hasAudio) {
                        combine(workT, workN, primaryComb);
                        fidiu::PsychoacousticMaskingEngine::computePsychoacousticMasking256(primaryComb, workC, rawHeat, 0.68f);
                        const float hr = coef(kRiseTau[speed] * 1.4), hf = coef(kFallTau[speed] * 0.6);
                        for (size_t i = 0; i < kBins; ++i) workH[i] += (rawHeat[i] - workH[i]) * (rawHeat[i] > workH[i] ? hr : hf);
                    } else for (size_t i = 0; i < kBins; ++i) { workH[i] *= 0.8f; if (workH[i] < 0.002f) workH[i] = 0; }
                }
            }
            {
                const juce::SpinLock::ScopedLockType sl(lock);
                const int back = 1 - frontIdx; auto& d = snap[back];
                d.fTrans = workFT; d.fTonal = workFN; d.trans = workT; d.tonal = workN; d.comp = workC; d.heat = workH; d.hasAudio = self.hasAudio; d.hasPeer = peerOk; d.seq = ++seqCounter;
                frontIdx = back;
            }
            wait(throttled.load(std::memory_order_relaxed) ? 90 : 33);
        }
    }
};

} // namespace fidiu::ui
