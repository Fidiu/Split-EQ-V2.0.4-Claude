#pragma once
// Fidiu Split EQ V2.0.4 - true linear-phase engine (64-bit).
//
// The Transient and Tonal streams are filtered with symmetric (linear-phase) FIR kernels designed every few ms from the
// *exact* magnitude responses of the 24 dynamic bands (static gain + live dynamics gain, all filter types and slopes,
// Left / Right / Mid / Side targeting).  Convolution is uniform-partitioned FFT (block 256, 12 partitions, kernel 3071
// taps) in double precision, with an output cross-fade whenever the kernel changes.  Nothing allocates after prepare().
// Latency = kLatency samples (reported to the host by the processor).  Band dynamics detection keeps running on the
// un-delayed signal, which behaves as look-ahead for the gain that is applied to the delayed audio.
#include <array>
#include "BandCount.h"
#include <cmath>
#include <complex>
#include <vector>
#include <algorithm>
#include "DynamicSplitBand.h"

namespace fidiu {

class FftD {
public:
    void init(int n) {
        N = n; lg = 0; while ((1 << lg) < n) ++lg;
        rev.resize((size_t) n); cs.resize((size_t) n / 2); sn.resize((size_t) n / 2);
        for (int i = 0; i < n; ++i) { int r = 0; for (int b = 0; b < lg; ++b) if (i & (1 << b)) r |= 1 << (lg - 1 - b); rev[(size_t) i] = r; }
        for (int i = 0; i < n / 2; ++i) { cs[(size_t) i] = std::cos(2.0 * 3.14159265358979323846 * i / n); sn[(size_t) i] = std::sin(2.0 * 3.14159265358979323846 * i / n); }
    }
    // in-place; sign = -1 forward, +1 inverse (unscaled)
    void run(std::complex<double>* a, int sign) const noexcept {
        for (int i = 0; i < N; ++i) { const int j = rev[(size_t) i]; if (j > i) std::swap(a[i], a[j]); }
        for (int len = 2; len <= N; len <<= 1) {
            const int half = len >> 1, step = N / len;
            for (int i = 0; i < N; i += len) {
                for (int k = 0; k < half; ++k) {
                    const double wr = cs[(size_t) (k * step)], wi = sign * sn[(size_t) (k * step)];
                    const std::complex<double> u = a[i + k], v = a[i + k + half];
                    const std::complex<double> t(v.real() * wr - v.imag() * wi, v.real() * wi + v.imag() * wr);
                    a[i + k] = u + t; a[i + k + half] = u - t;
                }
            }
        }
    }
    int size() const noexcept { return N; }
private:
    int N = 0, lg = 0; std::vector<int> rev; std::vector<double> cs, sn;
};

class LinearPhaseEngine {
public:
    static constexpr int B = 256;                 // hop / partition length
    static constexpr int NP = 2 * B;              // partition FFT size
    static constexpr int NB = NP / 2 + 1;         // half-spectrum bins
    static constexpr int Half = 1535;             // kernel half length
    static constexpr int Kt = 2 * Half + 1;       // 3071 taps
    static constexpr int P = (Kt + B - 1) / B;    // 12 partitions
    static constexpr int Fd = 4096;               // design FFT
    static constexpr int FdBins = Fd / 2 + 1;
    static constexpr int kLatency = Half + B;     // total latency in samples (measured by the offline test)
    static constexpr int G = 512;                 // log-frequency grid points for magnitude evaluation
    using Cx = std::complex<double>;

    void prepare(double sampleRate, const std::array<DynamicSplitBand64, kNumBands>* b) {
        sr = std::max(8000.0, sampleRate); bands = b;
        fftP.init(NP); fftD.init(Fd);
        win.resize((size_t) Kt); for (int j = 0; j < Kt; ++j) win[(size_t) j] = 0.5 * (1.0 + std::cos(3.14159265358979323846 * (j - Half) / (double) (Half + 1)));
        for (int s = 0; s < 2; ++s) {
            for (int c = 0; c < 2; ++c) { inCur[s][c].assign(B, 0.0); inPrev[s][c].assign(B, 0.0); out[s][c].assign(B, 0.0); }
            for (int i = 0; i < 2; ++i) { fdl[s][i].assign((size_t) P * NB, Cx()); }
            for (int k = 0; k < 2; ++k) for (int q = 0; q < 4; ++q) ker[s][k][q].assign((size_t) P * NB, Cx());
        }
        work.assign(NP, Cx()); design.assign(Fd, Cx()); tmpOutL.assign(B, 0.0); tmpOutR.assign(B, 0.0);
        acc[0].assign(NB, Cx()); acc[1].assign(NB, Cx()); oldOut[0].assign(B, 0.0); oldOut[1].assign(B, 0.0);
        grid.assign(G, 0.0); for (int j = 0; j < G; ++j) grid[(size_t) j] = 10.0 * std::pow(std::min(sr * 0.5, 22000.0) / 10.0, (double) j / (G - 1));
        for (auto& v : dbCurve) for (auto& w : v) w.assign(G, 0.0);
        binIdx.assign(FdBins, 0.0);   // fractional grid position per design bin
        const double fmax = grid[G - 1];
        for (int k = 0; k < FdBins; ++k) {
            const double f = std::max(10.0, (double) k * sr / (double) Fd);
            binIdx[(size_t) k] = std::clamp(std::log(std::min(f, fmax) / 10.0) / std::log(fmax / 10.0) * (G - 1), 0.0, (double) (G - 1));
        }
        for (auto& m : mat) m.assign(FdBins, 0.0);
        reset();
    }

    void reset() noexcept {
        pos = 0; blockCounter = 0; ringPos = 0; stage = 0; active = {0, 0}; fadeBlocks = {0, 0}; sigValid = false;
        for (int s = 0; s < 2; ++s) {
            for (int c = 0; c < 2; ++c) { std::fill(inCur[s][c].begin(), inCur[s][c].end(), 0.0); std::fill(inPrev[s][c].begin(), inPrev[s][c].end(), 0.0); std::fill(out[s][c].begin(), out[s][c].end(), 0.0); }
            for (int i = 0; i < 2; ++i) std::fill(fdl[s][i].begin(), fdl[s][i].end(), Cx());
            installIdentity(s, 0);
        }
    }

    // one sample of both streams: Transient (tL,tR), Tonal (nL,nR) -> delayed, linear-phase filtered
    inline void process(double& tL, double& tR, double& nL, double& nR) noexcept {
        const double oTL = out[0][0][(size_t) pos], oTR = out[0][1][(size_t) pos], oNL = out[1][0][(size_t) pos], oNR = out[1][1][(size_t) pos];
        inCur[0][0][(size_t) pos] = tL; inCur[0][1][(size_t) pos] = tR; inCur[1][0][(size_t) pos] = nL; inCur[1][1][(size_t) pos] = nR;
        tL = oTL; tR = oTR; nL = oNL; nR = oNR;
        if (++pos >= B) { pos = 0; runBlock(); }
    }

private:
    double sr = 48000.0; const std::array<DynamicSplitBand64, kNumBands>* bands = nullptr;
    FftD fftP, fftD; std::vector<double> win, grid, binIdx;
    std::array<std::array<std::vector<double>, 2>, 2> inCur, inPrev, out;      // [stream][channel]
    std::array<std::array<std::vector<Cx>, 2>, 2> fdl;                         // [stream][inputCh] ring of P spectra
    std::array<std::array<std::array<std::vector<Cx>, 4>, 2>, 2> ker;          // [stream][slot][o*2+i] P spectra
    std::array<int, 2> active{ 0, 0 }, fadeBlocks{ 0, 0 };
    std::vector<Cx> work, design; std::array<std::vector<Cx>, 2> acc; std::vector<double> tmpOutL, tmpOutR; std::array<std::vector<double>, 2> oldOut;
    std::array<std::array<std::vector<double>, 2>, 2> dbCurve;                 // [stream][unused/b] scratch (dB per band is kept below)
    std::array<std::vector<double>, 4> mat;                                    // per-bin 2x2 matrix scratch
    int pos = 0, blockCounter = 0, ringPos = 0, stage = 0; bool sigValid = false, stageAny = false;
    std::array<double, kNumBands * 10> sig{};
    std::array<std::array<std::array<double, G>, 2>, kNumBands> bandDb{};              // [band][stream][grid]

    static Cx cj(const Cx& a) noexcept { return Cx(a.real(), -a.imag()); }

    void installIdentity(int s, int slot) noexcept {
        for (int q = 0; q < 4; ++q) std::fill(ker[s][slot][q].begin(), ker[s][slot][q].end(), Cx());
        // delta at tap Half  ->  partition Half / B, offset Half % B
        const int p = Half / B, off = Half % B;
        for (int q : { 0, 3 }) for (int k = 0; k < NB; ++k) { const double a = -2.0 * 3.14159265358979323846 * (double) k * off / (double) NP; ker[s][slot][q][(size_t) (p * NB + k)] = Cx(std::cos(a), std::sin(a)); }
    }

    void gatherSig(std::array<double, kNumBands * 10>& o) const noexcept {
        for (int b = 0; b < kNumBands; ++b) (*bands)[(size_t) b].linearParams(&o[(size_t) b * 10]);
    }

    void evalCurves() noexcept {
        for (int b = 0; b < kNumBands; ++b) {
            const auto& bd = (*bands)[(size_t) b]; const double mix = sig[(size_t) b * 10];
            for (int s = 0; s < 2; ++s) {
                auto& c = bandDb[(size_t) b][(size_t) s];
                if (mix < 1.0e-4) { c.fill(0.0); continue; }
                for (int j = 0; j < G; ++j) c[(size_t) j] = bd.linearMagDb(s == 1, grid[(size_t) j]);
            }
        }
    }

    // per-bin linear gain of band b / stream s
    inline double binGain(int b, int s, int k) const noexcept {
        const auto& c = bandDb[(size_t) b][(size_t) s]; const double x = binIdx[(size_t) k]; const int i0 = (int) x; const int i1 = std::min(G - 1, i0 + 1); const double fr = x - i0;
        const double db = c[(size_t) i0] + (c[(size_t) i1] - c[(size_t) i0]) * fr;
        const double mix = sig[(size_t) b * 10];
        return 1.0 + (std::pow(10.0, db / 20.0) - 1.0) * mix;
    }

    bool buildMatrices(int s) noexcept {      // returns true if not identity
        for (auto& m : mat) { std::fill(m.begin(), m.end(), 0.0); }
        for (int k = 0; k < FdBins; ++k) { mat[0][(size_t) k] = 1; mat[3][(size_t) k] = 1; }
        bool any = false;
        for (int b = 0; b < kNumBands; ++b) {
            const double mix = sig[(size_t) b * 10]; if (mix < 1.0e-4) continue;
            const int type = (int) sig[(size_t) b * 10 + 5]; const double gdb = sig[(size_t) b * 10 + 3 + s];
            const bool cut = type == 3 || type == 4 || type == 5;
            if (!cut && std::abs(gdb) < 0.004) continue;
            any = true;
            const int mode = (int) sig[(size_t) b * 10 + 7 + s];     // StereoMode of this stream
            for (int k = 0; k < FdBins; ++k) {
                const double g = binGain(b, s, k); double a00 = g, a01 = 0, a10 = 0, a11 = g;
                switch (mode) {
                    case 1: a00 = g; a11 = 1; break;                                        // Left
                    case 2: a00 = 1; a11 = g; break;                                        // Right
                    case 3: a00 = a11 = 0.5 * (g + 1); a01 = a10 = 0.5 * (g - 1); break;   // Mid
                    case 4: a00 = a11 = 0.5 * (1 + g); a01 = a10 = 0.5 * (1 - g); break;   // Side
                    default: break;                                                          // Stereo / Pan-Width
                }
                const double m00 = mat[0][(size_t) k], m01 = mat[1][(size_t) k], m10 = mat[2][(size_t) k], m11 = mat[3][(size_t) k];
                mat[0][(size_t) k] = a00 * m00 + a01 * m10; mat[1][(size_t) k] = a00 * m01 + a01 * m11;
                mat[2][(size_t) k] = a10 * m00 + a11 * m10; mat[3][(size_t) k] = a10 * m01 + a11 * m11;
            }
        }
        return any;
    }

    void designKernels(int s, int slot) noexcept { designPair(s, slot, 0); designPair(s, slot, 1); }

    // one of the two IFFT designs: (m00 + i m01) or (m10 + i m11)  ->  real taps h00,h01 / h10,h11
    void designPair(int s, int slot, int pair) noexcept {
        {
            const auto& ma = mat[(size_t) (pair * 2)]; const auto& mb = mat[(size_t) (pair * 2 + 1)];
            for (int k = 0; k < FdBins; ++k) design[(size_t) k] = Cx(ma[(size_t) k], mb[(size_t) k]);
            for (int k = 1; k < Fd / 2; ++k) design[(size_t) (Fd - k)] = design[(size_t) k];
            fftD.run(design.data(), +1);
            // taps for kernel a (real) and b (imag)
            for (int part = 0; part < 1; ++part) {
                for (int p = 0; p < P; ++p) {
                    for (int j = 0; j < NP; ++j) work[(size_t) j] = Cx();
                    for (int j = 0; j < B; ++j) {
                        const int t = p * B + j; if (t >= Kt) break;
                        const int idx = ((t - Half) % Fd + Fd) % Fd; const double w = win[(size_t) t] / (double) Fd;
                        work[(size_t) j] = Cx(design[(size_t) idx].real() * w, design[(size_t) idx].imag() * w);
                    }
                    fftP.run(work.data(), -1);
                    auto& ka = ker[s][slot][pair * 2]; auto& kb = ker[s][slot][pair * 2 + 1];
                    for (int k = 0; k < NB; ++k) {
                        const Cx z = work[(size_t) k], zc = cj(work[(size_t) ((NP - k) % NP)]);
                        ka[(size_t) (p * NB + k)] = 0.5 * (z + zc);
                        const Cx d = 0.5 * (z - zc); kb[(size_t) (p * NB + k)] = Cx(d.imag(), -d.real());   // / i
                    }
                }
            }
        }
    }

    // The kernel redesign is spread over several blocks (one step per block) so no single audio callback carries the whole cost:
    //   0 check + curves | 1 matrices (Transient) | 2 design pair 0 | 3 design pair 1 + swap | 4 matrices (Tonal) | 5 pair 0 | 6 pair 1 + swap
    void maybeUpdateKernels() noexcept {
        if (!bands) return;
        if (stage == 0) {
            if ((blockCounter & 1) != 0) return;
            std::array<double, kNumBands * 10> now{}; gatherSig(now);
            bool changed = !sigValid;
            if (sigValid) for (size_t i = 0; i < now.size(); ++i) if (std::abs(now[i] - sig[i]) > ((i % 10 == 1) ? 1e-5 : (i % 10 == 2 ? 1e-4 : 2e-4))) { changed = true; break; }
            if (!changed) return;
            sig = now; sigValid = true; evalCurves(); stage = 1; return;
        }
        const int s = stage <= 3 ? 0 : 1, step = stage <= 3 ? stage : stage - 3, other = 1 - active[(size_t) s];
        if (step == 1) { stageAny = buildMatrices(s); if (!stageAny) { installIdentity(s, other); swapKernel(s, other); stage = s == 0 ? 4 : 0; return; } }
        else if (step == 2) designPair(s, other, 0);
        else { designPair(s, other, 1); swapKernel(s, other); }
        stage = stage >= 6 ? 0 : stage + 1;
    }
    void swapKernel(int s, int other) noexcept { fadeBlocks[(size_t) s] = 1; active[(size_t) s] = other; }

    void convolve(int s, int slot, std::vector<double>& oL, std::vector<double>& oR) noexcept {
        for (auto& a : acc) std::fill(a.begin(), a.end(), Cx());
        for (int p = 0; p < P; ++p) {
            const int rp = (ringPos - p + P) % P;
            for (int o = 0; o < 2; ++o) for (int i = 0; i < 2; ++i) {
                const Cx* h = &ker[s][slot][(size_t) (o * 2 + i)][(size_t) p * NB]; const Cx* x = &fdl[s][i][(size_t) rp * NB]; Cx* a = acc[(size_t) o].data();
                for (int k = 0; k < NB; ++k) a[k] += h[k] * x[k];
            }
        }
        for (int k = 0; k < NP; ++k) {
            const int kk = k <= NP / 2 ? k : NP - k; const Cx l = k <= NP / 2 ? acc[0][(size_t) kk] : cj(acc[0][(size_t) kk]); const Cx r = k <= NP / 2 ? acc[1][(size_t) kk] : cj(acc[1][(size_t) kk]);
            work[(size_t) k] = Cx(l.real() - r.imag(), l.imag() + r.real());     // L + i R
        }
        fftP.run(work.data(), +1);
        const double sc = 1.0 / (double) NP;
        for (int j = 0; j < B; ++j) { oL[(size_t) j] = work[(size_t) (B + j)].real() * sc; oR[(size_t) j] = work[(size_t) (B + j)].imag() * sc; }
    }

    void runBlock() noexcept {
        ++blockCounter; maybeUpdateKernels();
        ringPos = (ringPos + 1) % P;
        for (int s = 0; s < 2; ++s) {
            for (int j = 0; j < B; ++j) { work[(size_t) j] = Cx(inPrev[s][0][(size_t) j], inPrev[s][1][(size_t) j]); work[(size_t) (B + j)] = Cx(inCur[s][0][(size_t) j], inCur[s][1][(size_t) j]); }
            fftP.run(work.data(), -1);
            for (int k = 0; k < NB; ++k) {
                const Cx z = work[(size_t) k], zc = cj(work[(size_t) ((NP - k) % NP)]);
                fdl[s][0][(size_t) ringPos * NB + (size_t) k] = 0.5 * (z + zc);
                const Cx d = 0.5 * (z - zc); fdl[s][1][(size_t) ringPos * NB + (size_t) k] = Cx(d.imag(), -d.real());
            }
            convolve(s, active[(size_t) s], tmpOutL, tmpOutR);
            if (fadeBlocks[(size_t) s] > 0) {
                convolve(s, 1 - active[(size_t) s], oldOut[0], oldOut[1]);
                for (int j = 0; j < B; ++j) { const double w = (double) (j + 1) / (double) B; tmpOutL[(size_t) j] = oldOut[0][(size_t) j] + (tmpOutL[(size_t) j] - oldOut[0][(size_t) j]) * w; tmpOutR[(size_t) j] = oldOut[1][(size_t) j] + (tmpOutR[(size_t) j] - oldOut[1][(size_t) j]) * w; }
                --fadeBlocks[(size_t) s];
            }
            out[s][0] = tmpOutL; out[s][1] = tmpOutR;   // same size, no reallocation
            std::swap(inPrev[s][0], inCur[s][0]); std::swap(inPrev[s][1], inCur[s][1]);
        }
    }
};

// Multi-channel fixed delay (allocation-free after prepare) used to time-align dry / bypass / solo paths in Linear Phase mode.
class LatencyDelay {
public:
    void prepare(int channels, int length) { nch = channels; len = std::max(1, length); buf.assign((size_t) nch * (size_t) len, 0.0); pos = 0; }
    void reset() noexcept { std::fill(buf.begin(), buf.end(), 0.0); pos = 0; }
    // in/out arrays of `nch` values; out may alias in
    inline void process(double* io) noexcept {
        double* slot = &buf[(size_t) pos * (size_t) nch];
        for (int c = 0; c < nch; ++c) { const double d = slot[c]; slot[c] = io[c]; io[c] = d; }
        if (++pos >= len) pos = 0;
    }
private:
    std::vector<double> buf; int nch = 1, len = 1, pos = 0;
};

} // namespace fidiu
