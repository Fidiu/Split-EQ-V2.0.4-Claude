// AudioWorklet processor 'eq-processor' + the pure DSP engine behind it (testable in node: no worklet globals needed).
//   input 0 = main (stereo), input 1 = optional sidechain / reference.
//   chain  = per-band IIR biquads (parameter-smoothed) -> ONE shared STFT stage for every band with Spectral Dynamics on.
//   taps   = Pre (input, delay-aligned to Post when STFT is active), Post (output), Side -> SPSC ring (SharedArrayBuffer)
//            or batched ArrayBuffer transfer through the MessagePort when the page is not cross-origin isolated.
import { FFT } from './fft.js';
import { NUM_BANDS, ringsFromBuffer, defaultBands } from './shared.js';
import { bandMagDb, designBand } from './biquad.js';
export { designBand, bandMagDb };
// ------------------------------------------------------------------------------------------------ biquad band runtime
class BandRuntime {
    channels;
    stages = [];
    z1 = [];
    z2 = [];
    cur = { freq: 1000, q: 1, gain: 0 };
    init = false;
    active = false;
    type = 0 /* BandType.Bell */;
    slope = 1;
    constructor(channels) {
        this.channels = channels;
    }
    design(b, sr) {
        const tmp = { ...b, freq: this.cur.freq, q: this.cur.q, gain: this.cur.gain };
        this.stages = designBand(tmp, sr);
        while (this.z1.length < this.stages.length) {
            this.z1.push(new Float64Array(this.channels));
            this.z2.push(new Float64Array(this.channels));
        }
    }
    run(ch, buf, n) {
        for (let s = 0; s < this.stages.length; s++) {
            const c = this.stages[s], z1 = this.z1[s], z2 = this.z2[s];
            let a = z1[ch], b = z2[ch];
            for (let i = 0; i < n; i++) {
                const x = buf[i], y = c.b0 * x + a;
                a = c.b1 * x - c.a1 * y + b;
                b = c.b2 * x - c.a2 * y;
                buf[i] = y;
            }
            z1[ch] = a;
            z2[ch] = b;
        }
    }
}
// ------------------------------------------------------------------------------------------------ STFT spectral dynamics
export const STFT_N = 2048, STFT_HOP = STFT_N / 4;
/** One channel of STFT overlap-add processing. Latency = STFT_N samples (deterministic). */
export class StftChannel {
    fft;
    win;
    inBuf = new Float32Array(STFT_N);
    ola = new Float32Array(STFT_N);
    pos = 0;
    count = 0;
    re = new Float32Array(STFT_N);
    im = new Float32Array(STFT_N);
    gdb = new Float32Array(STFT_N / 2 + 1);
    constructor(fft, win) {
        this.fft = fft;
        this.win = win;
    }
    reset() { this.inBuf.fill(0); this.ola.fill(0); this.pos = 0; this.count = 0; }
    process(x, y, n, bands, sr, captureGr) {
        const N = STFT_N, hop = STFT_HOP, re = this.re, im = this.im, win = this.win, half = N / 2;
        for (let i = 0; i < n; i++) {
            this.inBuf[this.pos] = x[i];
            y[i] = this.ola[this.pos];
            this.ola[this.pos] = 0;
            this.pos = (this.pos + 1) % N;
            if (++this.count % hop !== 0)
                continue;
            for (let j = 0; j < N; j++) {
                re[j] = this.inBuf[(this.pos + j) % N] * win[j];
                im[j] = 0;
            }
            this.fft.forward(re, im);
            this.gdb.fill(0);
            for (const b of bands) {
                const sd = b.params.sd, thr = sd.threshold, ratio = Math.max(1, sd.ratio), range = Math.max(0, sd.range);
                for (let k = 0; k <= half; k++) {
                    const lvl = 20 * Math.log10((4 * Math.hypot(re[k], im[k])) / N + 1e-12);
                    let t = 0;
                    if (sd.mode === 0) {
                        const over = lvl - thr;
                        if (over > 0)
                            t = -over * (1 - 1 / ratio);
                    } // downward compressor
                    else {
                        const under = thr - lvl;
                        if (under > 0)
                            t = -under * (ratio - 1);
                    } // downward expander
                    if (t < -range)
                        t = -range;
                    const s = b.sm[k], a = t < s ? b.aAtk : b.aRel; // more reduction = attack, less = release
                    b.sm[k] = s + (t - s) * a;
                    this.gdb[k] += b.stat[k] + b.w[k] * b.sm[k];
                    if (captureGr)
                        b.gr[k] = b.w[k] * b.sm[k];
                }
            }
            for (let k = 0; k <= half; k++) {
                const g = Math.pow(10, this.gdb[k] / 20);
                re[k] *= g;
                im[k] *= g;
                if (k > 0 && k < half) {
                    re[N - k] = re[k];
                    im[N - k] = -im[k];
                }
            }
            im[0] = 0;
            im[half] = 0;
            this.fft.inverse(re, im);
            const sc = 1 / 1.5; // sum of Hann^2 at 75 % overlap
            for (let j = 0; j < N; j++)
                this.ola[(this.pos + j) % N] += re[j] * win[j] * sc;
        }
    }
}
/** Frequency weight of a band over the STFT bins (1 inside the band's influence, 0 outside). */
export function bandWeight(b, hz) {
    const d = Math.log2(Math.max(hz, 1) / b.freq);
    switch (b.type) {
        case 1 /* BandType.LowShelf */:
        case 3 /* BandType.LowCut */: return 1 / (1 + Math.exp(d * 4));
        case 2 /* BandType.HighShelf */:
        case 4 /* BandType.HighCut */: return 1 / (1 + Math.exp(-d * 4));
        default: {
            const bw = 2 / Math.LN2 * Math.asinh(1 / (2 * Math.max(0.1, b.q))), sig = Math.max(0.08, bw / 2);
            return Math.exp(-0.5 * (d / sig) * (d / sig));
        }
    }
}
// ------------------------------------------------------------------------------------------------ engine
export class EqEngine {
    sr;
    channels = 2;
    bands = defaultBands();
    bypass = false;
    rt = [];
    sdBands = [];
    stft = [];
    fft = new FFT(STFT_N);
    win = new Float32Array(STFT_N);
    preDelay = new Float32Array(STFT_N);
    pd = 0;
    smoothA;
    spectralActive = false;
    grCounter = 0;
    tmpL = new Float32Array(128);
    tmpR = new Float32Array(128);
    onLatency;
    onGr;
    constructor(sr) {
        this.sr = sr;
        for (let i = 0; i < STFT_N; i++)
            this.win[i] = 0.5 - 0.5 * Math.cos((2 * Math.PI * i) / STFT_N);
        for (let c = 0; c < this.channels; c++)
            this.stft.push(new StftChannel(this.fft, this.win));
        for (let i = 0; i < NUM_BANDS; i++)
            this.rt.push(new BandRuntime(this.channels));
        this.smoothA = 1 - Math.exp(-128 / sr / 0.02);
        this.setBands(this.bands);
    }
    get latency() { return this.spectralActive ? STFT_N : 0; }
    setBands(bs) {
        this.bands = bs.map(b => ({ ...b, sd: { ...b.sd } }));
        const hopSec = STFT_HOP / this.sr, half = STFT_N / 2 + 1, was = this.spectralActive;
        const old = new Map(this.sdBands.map(s => [s.idx, s]));
        this.sdBands = [];
        this.bands.forEach((b, i) => {
            const r = this.rt[i];
            if (!r.init) {
                r.cur = { freq: b.freq, q: b.q, gain: b.on ? b.gain : 0 };
                r.init = true;
            }
            r.type = b.type;
            r.slope = b.slope;
            if (b.on && b.sd.on) {
                const prev = old.get(i);
                const w = new Float32Array(half), stat = new Float32Array(half);
                for (let k = 0; k < half; k++) {
                    const f = (k * this.sr) / STFT_N;
                    w[k] = bandWeight(b, f);
                    stat[k] = b.gain !== 0 || b.type >= 3 /* BandType.LowCut */ ? bandMagDb(b, Math.max(f, 1), this.sr) : 0;
                }
                this.sdBands.push({ idx: i, params: this.bands[i], w, stat, sm: prev ? prev.sm : new Float32Array(half),
                    aAtk: 1 - Math.exp(-hopSec / Math.max(0.001, b.sd.attack / 1000)), aRel: 1 - Math.exp(-hopSec / Math.max(0.001, b.sd.release / 1000)), gr: new Float32Array(half) });
            }
        });
        this.spectralActive = this.sdBands.length > 0;
        if (this.spectralActive && !was) {
            this.stft.forEach(s => s.reset());
            this.preDelay.fill(0);
        }
        if (this.spectralActive !== was)
            this.onLatency?.(this.latency);
    }
    /** Processes up to 128 samples in place on l/r. Returns Pre (delay-aligned) and mono taps through the callbacks' buffers. */
    process(l, r, n, pre, post) {
        for (let i = 0; i < n; i++) { // Pre tap (mono), aligned with Post when STFT adds latency
            const m = 0.5 * (l[i] + r[i]);
            if (this.spectralActive) {
                pre[i] = this.preDelay[this.pd];
                this.preDelay[this.pd] = m;
                this.pd = (this.pd + 1) % STFT_N;
            }
            else
                pre[i] = m;
        }
        if (!this.bypass) {
            for (let i = 0; i < this.bands.length; i++) {
                const b = this.bands[i], rt = this.rt[i], a = this.smoothA, spectral = b.on && b.sd.on;
                const tg = b.on && !spectral ? b.gain : 0;
                rt.cur.freq *= Math.pow(b.freq / rt.cur.freq, a);
                rt.cur.q += (b.q - rt.cur.q) * a;
                rt.cur.gain += (tg - rt.cur.gain) * a;
                const isCut = b.type === 3 /* BandType.LowCut */ || b.type === 4 /* BandType.HighCut */;
                rt.active = !spectral && (isCut ? b.on : (b.on || Math.abs(rt.cur.gain) > 0.01)) && (isCut || b.type === 5 /* BandType.Notch */ || Math.abs(rt.cur.gain) > 0.005);
                if (rt.active) {
                    rt.design(b, this.sr);
                    rt.run(0, l, n);
                    rt.run(1, r, n);
                }
            }
        }
        if (!this.bypass && this.spectralActive) {
            this.tmpL.set(l.subarray(0, n));
            this.tmpR.set(r.subarray(0, n));
            const cap = (this.grCounter += n) >= this.sr * 0.05;
            this.stft[0].process(this.tmpL, l, n, this.sdBands, this.sr, cap);
            this.stft[1].process(this.tmpR, r, n, this.sdBands, this.sr, false);
            if (cap) {
                this.grCounter = 0;
                for (const b of this.sdBands)
                    this.onGr?.(b.idx, Float32Array.from(b.gr));
            }
        }
        else if (this.bypass && this.spectralActive) { /* bypass keeps latency alignment off: output = input */ }
        for (let i = 0; i < n; i++)
            post[i] = 0.5 * (l[i] + r[i]);
    }
}
// ------------------------------------------------------------------------------------------------ worklet glue
const TAP_BLOCK = 2048;
const Base = typeof AudioWorkletProcessor !== 'undefined' ? AudioWorkletProcessor : class {
};
class EqProcessor extends Base {
    eng;
    rings = null;
    pre = new Float32Array(128);
    post = new Float32Array(128);
    side = new Float32Array(128);
    fb = [new Float32Array(TAP_BLOCK), new Float32Array(TAP_BLOCK), new Float32Array(TAP_BLOCK)];
    fbN = 0;
    constructor() {
        super();
        this.eng = new EqEngine(sampleRate);
        this.eng.onGr = (band, gr) => this.port.postMessage({ type: 'gr', band, gr }, [gr.buffer]);
        this.eng.onLatency = samples => this.port.postMessage({ type: 'latency', samples });
        this.port.onmessage = (e) => {
            const m = e.data;
            if (m.type === 'init')
                this.rings = m.sab ? ringsFromBuffer(m.sab) : null;
            else if (m.type === 'bands')
                this.eng.setBands(m.bands);
            else if (m.type === 'bypass')
                this.eng.bypass = m.value;
        };
    }
    process(inputs, outputs) {
        const inp = inputs[0], out = outputs[0], n = out[0].length;
        const sc = inputs[1];
        const l = out[0], r = out[1] ?? out[0];
        for (let i = 0; i < n; i++) {
            l[i] = inp?.[0]?.[i] ?? 0;
            r[i] = inp?.[1]?.[i] ?? inp?.[0]?.[i] ?? 0;
        }
        this.eng.process(l, r, n, this.pre, this.post);
        for (let i = 0; i < n; i++)
            this.side[i] = sc?.[0] ? 0.5 * (sc[0][i] + (sc[1]?.[i] ?? sc[0][i])) : 0;
        if (this.rings) {
            this.rings[0].write(this.pre, n);
            this.rings[1].write(this.post, n);
            this.rings[2].write(this.side, n);
        }
        else {
            this.fb[0].set(this.pre.subarray(0, n), this.fbN);
            this.fb[1].set(this.post.subarray(0, n), this.fbN);
            this.fb[2].set(this.side.subarray(0, n), this.fbN);
            this.fbN += n;
            if (this.fbN + 128 > TAP_BLOCK) {
                const a = this.fb[0].slice(0, this.fbN), b = this.fb[1].slice(0, this.fbN), c = this.fb[2].slice(0, this.fbN);
                this.fbN = 0;
                this.port.postMessage({ type: 'taps', pre: a, post: b, side: c }, [a.buffer, b.buffer, c.buffer]);
            }
        }
        return true;
    }
}
if (typeof registerProcessor !== 'undefined')
    registerProcessor('eq-processor', EqProcessor);
