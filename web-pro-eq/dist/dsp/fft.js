// FFT engine for the analyzer + shared by the worklet's STFT. Radix-2 Cooley-Tukey, windows with coherent-gain
// correction, asymmetric per-bin ballistics, tilt, peak picking (prominence + -3 dB width -> Q), collision detection
// and EQ-Match helpers. Pure module (no DOM / worklet globals).
import { defaultBand } from './shared.js';
import { bandMagDb, bandwidthFromQ, qFromBandwidth } from './biquad.js';
// ------------------------------------------------------------------------------------------------ FFT
export class FFT {
    n;
    cos;
    sin;
    rev;
    constructor(n) {
        if (n < 2 || (n & (n - 1)) !== 0)
            throw new Error('FFT size must be a power of two');
        this.n = n;
        this.cos = new Float64Array(n / 2);
        this.sin = new Float64Array(n / 2);
        this.rev = new Uint32Array(n);
        for (let i = 0; i < n / 2; i++) {
            this.cos[i] = Math.cos((2 * Math.PI * i) / n);
            this.sin[i] = -Math.sin((2 * Math.PI * i) / n);
        }
        const bits = Math.log2(n) | 0;
        for (let i = 0; i < n; i++) {
            let r = 0, x = i;
            for (let b = 0; b < bits; b++) {
                r = (r << 1) | (x & 1);
                x >>= 1;
            }
            this.rev[i] = r >>> 0;
        }
    }
    /** In-place forward transform (no scaling). */
    forward(re, im) {
        const n = this.n, rev = this.rev;
        for (let i = 0; i < n; i++) {
            const j = rev[i];
            if (j > i) {
                let t = re[i];
                re[i] = re[j];
                re[j] = t;
                t = im[i];
                im[i] = im[j];
                im[j] = t;
            }
        }
        for (let size = 2; size <= n; size <<= 1) {
            const half = size >> 1, step = n / size;
            for (let start = 0; start < n; start += size) {
                for (let k = 0, t = 0; k < half; k++, t += step) {
                    const wr = this.cos[t], wi = this.sin[t], a = start + k, b = a + half;
                    const xr = re[b] * wr - im[b] * wi, xi = re[b] * wi + im[b] * wr;
                    re[b] = re[a] - xr;
                    im[b] = im[a] - xi;
                    re[a] += xr;
                    im[a] += xi;
                }
            }
        }
    }
    /** In-place inverse transform, scaled by 1/n (swap trick: IFFT(x) = swap(FFT(swap(x))) / n). */
    inverse(re, im) {
        this.forward(im, re);
        const s = 1 / this.n;
        for (let i = 0; i < this.n; i++) {
            re[i] *= s;
            im[i] *= s;
        }
    }
}
export function makeWindow(type, n) {
    const w = new Float32Array(n);
    let sum = 0;
    for (let i = 0; i < n; i++) {
        const x = (2 * Math.PI * i) / n;
        w[i] = type === 'hann' ? 0.5 - 0.5 * Math.cos(x)
            : 0.35875 - 0.48829 * Math.cos(x) + 0.14128 * Math.cos(2 * x) - 0.01168 * Math.cos(3 * x);
        sum += w[i];
    }
    return { w, coherentGain: sum / n };
}
export const SPEEDS = {
    veryslow: { attack: 60, release: 1200 }, slow: { attack: 40, release: 600 }, medium: { attack: 20, release: 300 },
    fast: { attack: 10, release: 150 }, veryfast: { attack: 4, release: 60 },
};
export const FFT_SIZES = [1024, 2048, 4096, 8192]; // Low / Medium / High / Maximum
export const DB_FLOOR = -140;
export class FftAnalyzer {
    sampleRate;
    fft;
    win;
    cg = 1;
    ring;
    wpos = 0;
    sinceFrame = 0;
    filled = 0;
    re;
    im;
    aAtk = 0.5;
    aRel = 0.1;
    size = 4096;
    overlap = 0.75;
    windowType = 'blackmanHarris';
    speed = 'medium';
    tiltDb = 4.5;
    /** Smoothed spectrum, dB re full scale (a 0 dBFS sine peaks at 0 dB). No tilt applied. */
    levels;
    frames = 0;
    constructor(sampleRate, size = 4096) {
        this.sampleRate = sampleRate;
        this.size = size;
        this.configure();
    }
    get bins() { return this.size / 2 + 1; }
    get hop() { return Math.max(1, Math.round(this.size * (1 - this.overlap))); }
    binHz() { return this.sampleRate / this.size; }
    configure() {
        const n = this.size;
        this.fft = new FFT(n);
        const w = makeWindow(this.windowType, n);
        this.win = w.w;
        this.cg = w.coherentGain;
        this.ring = new Float32Array(n);
        this.re = new Float32Array(n);
        this.im = new Float32Array(n);
        this.levels = new Float32Array(n / 2 + 1).fill(DB_FLOOR);
        this.wpos = 0;
        this.sinceFrame = 0;
        this.filled = 0;
        this.setSpeed(this.speed);
    }
    setSize(n) { this.size = n; this.configure(); }
    setOverlap(o) { this.overlap = o; this.setSpeed(this.speed); }
    setWindow(t) { this.windowType = t; this.configure(); }
    setTilt(db) { this.tiltDb = db; }
    setSpeed(s) {
        this.speed = s;
        const hopSec = this.hop / this.sampleRate, p = SPEEDS[s];
        this.aAtk = 1 - Math.exp(-hopSec / (p.attack / 1000));
        this.aRel = 1 - Math.exp(-hopSec / (p.release / 1000));
    }
    reset() { this.levels.fill(DB_FLOOR); this.filled = 0; this.sinceFrame = 0; this.wpos = 0; this.ring.fill(0); }
    /** Feed mono samples; runs one FFT frame per hop. Returns the number of frames computed. */
    push(x, n = x.length) {
        let frames = 0;
        const N = this.size, hop = this.hop;
        for (let i = 0; i < n; i++) {
            this.ring[this.wpos] = x[i];
            this.wpos = (this.wpos + 1) % N;
            if (this.filled < N)
                this.filled++;
            if (++this.sinceFrame >= hop && this.filled >= N) {
                this.sinceFrame = 0;
                this.frame();
                frames++;
            }
        }
        this.frames += frames;
        return frames;
    }
    frame() {
        const N = this.size, re = this.re, im = this.im, win = this.win;
        for (let i = 0; i < N; i++) {
            re[i] = this.ring[(this.wpos + i) % N] * win[i];
            im[i] = 0;
        }
        this.fft.forward(re, im);
        const norm = 2 / (N * this.cg), lv = this.levels;
        for (let k = 0; k <= N / 2; k++) {
            const mag = Math.sqrt(re[k] * re[k] + im[k] * im[k]) * norm * (k === 0 || k === N / 2 ? 0.5 : 1);
            const db = Math.max(DB_FLOOR, 20 * Math.log10(mag + 1e-12));
            const a = db > lv[k] ? this.aAtk : this.aRel;
            lv[k] += (db - lv[k]) * a;
        }
    }
    /** Tilt-compensated copy: tiltDb * log2(f / 1000). */
    display(out) {
        const hz = this.binHz();
        out[0] = this.levels[0] + this.tiltDb * Math.log2(Math.max(hz * 0.5, 1) / 1000);
        for (let k = 1; k < this.levels.length; k++)
            out[k] = this.levels[k] + this.tiltDb * Math.log2((k * hz) / 1000);
        return out;
    }
}
// ------------------------------------------------------------------------------------------------ log-frequency resampling
export function logFreqs(cols, fMin, fMax) {
    const f = new Float32Array(cols), lr = Math.log(fMax / fMin);
    for (let i = 0; i < cols; i++)
        f[i] = fMin * Math.exp((i / (cols - 1)) * lr);
    return f;
}
/** FFT bins (dB) -> display columns on a log axis: interpolation at low f, 50 % peak + 50 % RMS blend above. */
export function resampleToLog(db, binHz, freqs, out) {
    const cols = freqs.length, nb = db.length;
    for (let c = 0; c < cols; c++) {
        const f = freqs[c], fl = c > 0 ? Math.sqrt(f * freqs[c - 1]) : f, fh = c < cols - 1 ? Math.sqrt(f * freqs[c + 1]) : f;
        const lo = fl / binHz, hi = fh / binHz;
        if (hi - lo <= 1) {
            const p = Math.min(nb - 2, Math.max(0, f / binHz)), i = Math.floor(p), t = p - i;
            const p0 = db[Math.max(0, i - 1)], p1 = db[i], p2 = db[i + 1], p3 = db[Math.min(nb - 1, i + 2)];
            out[c] = 0.5 * (2 * p1 + (-p0 + p2) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t * t + (-p0 + 3 * p1 - 3 * p2 + p3) * t * t * t);
        }
        else {
            const a = Math.max(1, Math.floor(lo)), b = Math.min(nb - 1, Math.ceil(hi));
            let pk = -1e9, pw = 0, n = 0;
            for (let k = a; k <= b; k++) {
                const v = db[k];
                if (v > pk)
                    pk = v;
                pw += Math.pow(10, v / 10);
                n++;
            }
            out[c] = 0.5 * pk + 0.5 * (10 * Math.log10(pw / Math.max(1, n) + 1e-20));
        }
    }
    return out;
}
export function smooth3(a, passes = 1) {
    const t = new Float32Array(a.length);
    for (let p = 0; p < passes; p++) {
        t.set(a);
        for (let i = 1; i < a.length - 1; i++)
            a[i] = 0.25 * t[i - 1] + 0.5 * t[i] + 0.25 * t[i + 1];
    }
    return a;
}
export function pickPeaks(curve, freqs, o = {}) {
    const minProm = o.minProminence ?? 6, maxPeaks = o.maxPeaks ?? 8, spacing = o.minSpacingOct ?? 0.25, floor = o.floorDb ?? -90;
    const n = curve.length, found = [];
    for (let i = 1; i < n - 1; i++) {
        const v = curve[i];
        if (v < floor || !(v > curve[i - 1] && v >= curve[i + 1]))
            continue;
        let l = i, lmin = v;
        while (l > 0 && curve[l - 1] <= v) {
            l--;
            if (curve[l] < lmin)
                lmin = curve[l];
        }
        let r = i, rmin = v;
        while (r < n - 1 && curve[r + 1] <= v) {
            r++;
            if (curve[r] < rmin)
                rmin = curve[r];
        }
        const leftBase = l === 0 && curve[0] <= v ? lmin : lmin, rightBase = rmin;
        const prom = v - Math.max(leftBase, rightBase);
        if (prom < minProm)
            continue;
        // -3 dB width (or half the prominence when the peak is shallow), linear interpolation between columns
        const drop = Math.min(3, prom * 0.5), th = v - drop;
        let a = i;
        while (a > 0 && curve[a] > th)
            a--;
        let b = i;
        while (b < n - 1 && curve[b] > th)
            b++;
        const xa = a === i ? i : a + (th - curve[a]) / (curve[a + 1] - curve[a] || 1), xb = b === i ? i : b - 1 + (curve[b - 1] - th) / (curve[b - 1] - curve[b] || 1);
        const fAt = (x) => { const i0 = Math.max(0, Math.min(n - 2, Math.floor(x))); return freqs[i0] * Math.pow(freqs[i0 + 1] / freqs[i0], x - i0); };
        const f1 = fAt(xa), f2 = fAt(xb), f0 = freqs[i], bwOct = Math.max(0.02, Math.log2(Math.max(f2, f1 * 1.0001) / f1));
        const bw3 = drop < 3 ? bwOct * Math.sqrt(3 / Math.max(drop, 0.5)) : bwOct; // widen shallow peaks towards the -3 dB definition
        found.push({ index: i, freq: f0, level: v, prominence: prom, q: Math.min(30, Math.max(0.3, qFromBandwidth(bw3))) });
    }
    found.sort((p, q) => q.prominence - p.prominence);
    const out = [];
    for (const p of found) {
        if (out.every(o2 => Math.abs(Math.log2(p.freq / o2.freq)) >= spacing))
            out.push(p);
        if (out.length >= maxPeaks)
            break;
    }
    return out.sort((p, q) => p.freq - q.freq);
}
// ------------------------------------------------------------------------------------------------ collision (masking) detection
/** Intensity 0..1 per bin where main and sidechain/reference both exceed `thresholdDb` and are close in level. */
export function computeCollision(main, side, thresholdDb, out) {
    for (let i = 0; i < out.length; i++) {
        const m = main[i], s = side[i], over = Math.min(m, s) - thresholdDb;
        out[i] = over <= 0 ? 0 : Math.min(1, over / 20) * Math.max(0.25, 1 - Math.abs(m - s) / 18);
    }
    return out;
}
// ------------------------------------------------------------------------------------------------ EQ Match
/** Power-averages display columns over a time window. */
export class SpectrumAverager {
    acc;
    n = 0;
    constructor(cols) { this.acc = new Float64Array(cols); }
    add(db) { for (let i = 0; i < this.acc.length; i++)
        this.acc[i] += Math.pow(10, db[i] / 10); this.n++; }
    result() { const o = new Float32Array(this.acc.length); for (let i = 0; i < o.length; i++)
        o[i] = 10 * Math.log10(this.acc[i] / Math.max(1, this.n) + 1e-20); return o; }
    reset() { this.acc.fill(0); this.n = 0; }
}
/**
 * Smoothed difference (ref - current) -> up to `maxBands` Bell bands (greedy: strongest residual first, Q from half-amplitude width,
 * residual re-computed with the exact biquad response). `amount` 0..1 scales the gains (Match Amount).
 */
export function computeMatchBands(cur, ref, freqs, sr, amount, maxBands = 8) {
    const n = cur.length, diff = new Float32Array(n);
    for (let i = 0; i < n; i++)
        diff[i] = ref[i] - cur[i];
    smoothLog(diff, freqs, 1 / 3);
    // remove the overall level offset (median over 100 Hz..10 kHz) - matching tone, not loudness
    const sel = [];
    for (let i = 0; i < n; i++)
        if (freqs[i] >= 100 && freqs[i] <= 10000)
            sel.push(diff[i]);
    sel.sort((a, b) => a - b);
    const med = sel.length ? sel[sel.length >> 1] : 0;
    for (let i = 0; i < n; i++)
        diff[i] -= med;
    const res = Float32Array.from(diff), bands = [];
    for (let k = 0; k < maxBands; k++) {
        let bi = -1, bv = 0.8;
        for (let i = 2; i < n - 2; i++)
            if (freqs[i] > 30 && freqs[i] < 16000 && Math.abs(res[i]) > bv) {
                bv = Math.abs(res[i]);
                bi = i;
            }
        if (bi < 0)
            break;
        const sgn = Math.sign(res[bi]), half = bv / 2;
        let a = bi, b = bi;
        while (a > 0 && sgn * res[a] > half)
            a--;
        while (b < n - 1 && sgn * res[b] > half)
            b++;
        const bw = Math.max(0.3, Math.log2(freqs[b] / freqs[a]));
        const band = defaultBand(k);
        band.on = true;
        band.type = 0 /* BandType.Bell */;
        band.freq = freqs[bi];
        band.q = Math.min(12, Math.max(0.4, qFromBandwidth(bw)));
        const g = Math.max(-18, Math.min(18, res[bi]));
        band.gain = g * amount;
        bands.push(band);
        const unit = { ...band, gain: g }; // subtract the full-gain response from the residual
        for (let i = 0; i < n; i++)
            res[i] -= bandMagDb(unit, freqs[i], sr);
    }
    return bands;
}
function smoothLog(a, freqs, oct) {
    const t = Float32Array.from(a), n = a.length;
    for (let i = 0; i < n; i++) {
        const lo = freqs[i] * Math.pow(2, -oct / 2), hi = freqs[i] * Math.pow(2, oct / 2);
        let s = 0, c = 0;
        for (let j = i; j >= 0 && freqs[j] >= lo; j--) {
            s += t[j];
            c++;
        }
        for (let j = i + 1; j < n && freqs[j] <= hi; j++) {
            s += t[j];
            c++;
        }
        a[i] = s / Math.max(1, c);
    }
}
export { bandwidthFromQ };
