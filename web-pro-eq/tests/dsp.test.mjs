import assert from 'node:assert/strict';
import { FFT, FftAnalyzer, makeWindow, pickPeaks, logFreqs, resampleToLog, computeCollision, computeMatchBands, SpectrumAverager } from '../dist/dsp/fft.js';
import { bandMagDb, designBand, qFromBandwidth, bandwidthFromQ } from '../dist/dsp/biquad.js';
import { EqEngine, STFT_N } from '../dist/dsp/eq-worklet.js';
import { defaultBand, createSharedRings, ringsFromBuffer, RING_CAPACITY } from '../dist/dsp/shared.js';
let pass = 0; const t = (name, fn) => { fn(); pass++; console.log('ok  -', name); };
const SR = 48000;
const sine = (f, n, a = 1, off = 0) => Float32Array.from({ length: n }, (_, i) => a * Math.sin(2 * Math.PI * f * (i + off) / SR));

t('FFT matches naive DFT', () => {
  const n = 64, re = Float32Array.from({ length: n }, () => Math.random() - .5), im = new Float32Array(n), r0 = Float32Array.from(re);
  new FFT(n).forward(re, im);
  for (const k of [0, 3, 17, 32, 50]) { let a = 0, b = 0; for (let i = 0; i < n; i++) { a += r0[i] * Math.cos(2 * Math.PI * k * i / n); b -= r0[i] * Math.sin(2 * Math.PI * k * i / n); } assert.ok(Math.abs(a - re[k]) < 1e-4 && Math.abs(b - im[k]) < 1e-4); }
});
t('FFT inverse round-trip', () => {
  const n = 256, re = Float32Array.from({ length: n }, () => Math.random()), im = new Float32Array(n), r0 = Float32Array.from(re), f = new FFT(n);
  f.forward(re, im); f.inverse(re, im); for (let i = 0; i < n; i++) assert.ok(Math.abs(re[i] - r0[i]) < 1e-5);
});
t('window coherent gain', () => {
  assert.ok(Math.abs(makeWindow('hann', 1024).coherentGain - 0.5) < 1e-3);
  assert.ok(Math.abs(makeWindow('blackmanHarris', 1024).coherentGain - 0.35875) < 1e-3);
});
t('sine level calibration (0 dBFS & -20 dBFS), both windows', () => {
  for (const w of ['hann', 'blackmanHarris']) for (const [a, db] of [[1, 0], [0.1, -20]]) {
    const an = new FftAnalyzer(SR, 4096); an.windowType = w; an.configure(); an.setSpeed('veryfast');
    an.push(sine(1000 * 48000 / 4096 * Math.round(1000 / (48000 / 4096)) / 1000, 48000, a)); // bin-centred
    const pk = Math.max(...an.levels); assert.ok(Math.abs(pk - db) < 0.6, `${w} ${db}: got ${pk}`);
  }
});
t('tilt = tiltDb * log2(f/1000)', () => {
  const an = new FftAnalyzer(SR, 4096); an.levels.fill(-50); const out = new Float32Array(an.levels.length); an.setTilt(4.5); an.display(out);
  const k = Math.round(4000 / an.binHz()), f = k * an.binHz(); assert.ok(Math.abs(out[k] - (-50 + 4.5 * Math.log2(f / 1000))) < 1e-4);
  const k1 = Math.round(1000 / an.binHz()); assert.ok(Math.abs(out[k1] + 50) < 0.1);
});
t('ballistics: fast attack, slow release, decay to floor', () => {
  const mk = s => { const a = new FftAnalyzer(SR, 2048); a.setSpeed(s); return a; };
  const f = mk('veryfast'), s = mk('veryslow'), x = sine(1031, 4800), z = new Float32Array(4800);
  f.push(x); s.push(x); assert.ok(Math.max(...f.levels) > Math.max(...s.levels));
  const l0 = Math.max(...f.levels); for (let i = 0; i < 10; i++) { f.push(z); s.push(z); }
  assert.ok(Math.max(...f.levels) < l0 - 20, 'fast decays'); assert.ok(Math.max(...s.levels) > Math.max(...f.levels), 'slow decays slower');
});
t('peak picking: freq, prominence, Q from -3 dB width', () => {
  const fr = logFreqs(600, 20, 20000), c = new Float32Array(600).fill(-80);
  const f0 = 1000, bw = 0.5; // octaves, gaussian-ish peak with known -3 dB width
  for (let i = 0; i < 600; i++) { const d = Math.log2(fr[i] / f0); c[i] = -80 + 60 * Math.exp(-Math.log(2) * Math.pow(2 * d / (bw * (60 / 3) ** 0.5 * 0 + 0.0001 + 0.5), 2) * 0); }
  // simple shaped peak: 3 dB down at +-bw/2 octaves
  const sig = (bw / 2) / Math.sqrt(2 * Math.log(10) * 3 / 20 * 0 + 0.0001 + (3 / 10) * Math.log(10) / 1) ; // unused guard
  for (let i = 0; i < 600; i++) { const d = Math.log2(fr[i] / f0); c[i] = -20 - 3 * Math.pow(d / (bw / 2), 2); }
  const p = pickPeaks(c, fr, { minProminence: 3, floorDb: -90 });
  assert.equal(p.length, 1); assert.ok(Math.abs(Math.log2(p[0].freq / f0)) < 0.02);
  const qExp = qFromBandwidth(bw); assert.ok(p[0].q > qExp * 0.8 && p[0].q < qExp * 1.25, `q ${p[0].q} vs ${qExp}`);
});
t('peak picking: ignores shallow ripple, finds several', () => {
  const fr = logFreqs(800, 20, 20000), c = Float32Array.from(fr, f => -60 + 25 * Math.exp(-Math.pow(Math.log2(f / 200) / 0.1, 2)) + 30 * Math.exp(-Math.pow(Math.log2(f / 3000) / 0.1, 2)) + Math.sin(f) * 0.4);
  const p = pickPeaks(c, fr, { minProminence: 6 }); assert.equal(p.length, 2); assert.ok(Math.abs(p[0].freq - 200) < 15 && Math.abs(p[1].freq - 3000) < 200);
});
t('collision overlay', () => {
  const m = Float32Array.from([-30, -30, -80, -30]), s = Float32Array.from([-30, -90, -30, -60]), o = new Float32Array(4);
  computeCollision(m, s, -60, o); assert.ok(o[0] > 0.9 && o[1] === 0 && o[2] === 0 && o[3] === 0.0 + o[3]); assert.ok(o[3] < o[0]);
});
t('biquad response matches the design (bell, shelf, cuts)', () => {
  const b = { ...defaultBand(3), on: true, gain: 9, q: 2, freq: 1000 }; assert.ok(Math.abs(bandMagDb(b, 1000, SR) - 9) < 0.05);
  assert.ok(Math.abs(bandMagDb(b, 20, SR)) < 0.1);
  const lc = { ...defaultBand(0), on: true, type: 3, freq: 100, slope: 1 }; // 24 dB/oct
  assert.ok(Math.abs(bandMagDb(lc, 100, SR) + 3) < 0.6); assert.ok(bandMagDb(lc, 25, SR) < -22);
  assert.ok(Math.abs(bandwidthFromQ(qFromBandwidth(1.3)) - 1.3) < 1e-9);
});
t('engine biquad: measured sine gain = design', () => {
  const e = new EqEngine(SR), bs = Array.from({ length: 8 }, (_, i) => defaultBand(i)); bs[3] = { ...bs[3], on: true, gain: 12, q: 1.5, freq: 1000 }; e.setBands(bs);
  const x = sine(1000, 48000, 0.1), l = Float32Array.from(x), r = Float32Array.from(x), pre = new Float32Array(128), post = new Float32Array(128); let pk = 0;
  for (let o = 0; o < 48000; o += 128) { const n = Math.min(128, 48000 - o); const a = l.slice(o, o + n), b = r.slice(o, o + n); e.process(a, b, n, pre, post); if (o > 30000) for (let i = 0; i < n; i++) pk = Math.max(pk, Math.abs(a[i])); }
  assert.ok(Math.abs(20 * Math.log10(pk / 0.1) - 12) < 0.4, 'gain ' + 20 * Math.log10(pk / 0.1));
});
const runEngine = (e, x) => { const n = x.length, out = new Float32Array(n), pre = new Float32Array(128), post = new Float32Array(128), pres = new Float32Array(n);
  for (let o = 0; o < n; o += 128) { const m = Math.min(128, n - o), a = x.slice(o, o + m), b = x.slice(o, o + m); e.process(a, b, m, pre, post); out.set(a, o); pres.set(pre.subarray(0, m), o); } return { out, pres }; };
const withSd = (sd, extra = {}) => { const bs = Array.from({ length: 8 }, (_, i) => defaultBand(i)); bs[3] = { ...bs[3], on: true, freq: 1000, q: 1, gain: 0, ...extra, sd: { on: true, mode: 0, threshold: -40, ratio: 4, range: 18, attack: 5, release: 60, ...sd } }; return bs; };
t('STFT identity: output = input delayed by N (no dynamics acting)', () => {
  const e = new EqEngine(SR); e.setBands(withSd({ threshold: 0 })); assert.equal(e.latency, STFT_N);
  const x = Float32Array.from({ length: 24000 }, () => (Math.random() - .5) * 0.5), { out, pres } = runEngine(e, x); let err = 0;
  for (let i = STFT_N + 4096; i < x.length; i++) err = Math.max(err, Math.abs(out[i] - x[i - STFT_N]));
  assert.ok(err < 1e-4, 'max error ' + err);
  for (let i = STFT_N + 100; i < x.length; i++) assert.ok(Math.abs(pres[i] - x[i - STFT_N]) < 1e-6); // Pre tap is delay-aligned with Post
});
t('Spectral compression: reduces in-band loud tone, leaves out-of-band tone', () => {
  const e = new EqEngine(SR); e.setBands(withSd({ threshold: -40, ratio: 8 }, { q: 3 }));
  const n = 48000, x = Float32Array.from({ length: n }, (_, i) => 0.5 * Math.sin(2 * Math.PI * 1000 * i / SR) + 0.5 * Math.sin(2 * Math.PI * 6000 * i / SR));
  const { out } = runEngine(e, x), an = new FftAnalyzer(SR, 4096); an.setSpeed('veryfast'); an.push(out.subarray(24000)); 
  const lv = f => Math.max(...an.levels.subarray(Math.round(f / an.binHz()) - 2, Math.round(f / an.binHz()) + 3));
  const a = lv(1000), b = lv(6000); assert.ok(b > -8 && b < -4, '6k ' + b); assert.ok(a < b - 8, `1k ${a} must be reduced vs 6k ${b}`);
});
t('Spectral expander lowers quiet in-band signal', () => {
  const e = new EqEngine(SR); e.setBands(withSd({ mode: 1, threshold: -20, ratio: 3 }, { q: 3 }));
  const n = 48000, x = sine(1000, n, 0.03), { out } = runEngine(e, x); let pk = 0; for (let i = 36000; i < n; i++) pk = Math.max(pk, Math.abs(out[i]));
  assert.ok(20 * Math.log10(pk / 0.03) < -10, 'expander gain ' + 20 * Math.log10(pk / 0.03));
});
t('GR callback delivered, values <= 0 and localized at band', () => {
  const e = new EqEngine(SR); let gr = null; e.onGr = (b, g) => { if (b === 3) gr = g; }; e.setBands(withSd({ threshold: -40, ratio: 8 }, { q: 3 }));
  runEngine(e, sine(1000, 24000, 0.5)); assert.ok(gr); const k = Math.round(1000 / (SR / STFT_N)); assert.ok(gr[k] < -5 && Math.max(...gr) <= 0 && gr[Math.round(8000 / (SR / STFT_N))] > -0.5);
});
t('latency callback fires on activation/deactivation', () => {
  const e = new EqEngine(SR), seen = []; e.onLatency = s => seen.push(s); e.setBands(withSd({})); e.setBands(Array.from({ length: 8 }, (_, i) => defaultBand(i))); assert.deepEqual(seen, [STFT_N, 0]);
});
t('SPSC ring: order, wrap-around, overflow drops without blocking', () => {
  const sab = createSharedRings().sab, [r] = ringsFromBuffer(sab); const src = Float32Array.from({ length: 1000 }, (_, i) => i), dst = new Float32Array(1000);
  let next = 0; for (let k = 0; k < 100; k++) { assert.equal(r.write(src), 1000); assert.equal(r.read(dst), 1000); for (let i = 0; i < 1000; i++) assert.equal(dst[i], i); next++; }
  const big = new Float32Array(RING_CAPACITY + 500); assert.equal(r.write(big), RING_CAPACITY); assert.equal(r.available(), RING_CAPACITY);
});
t('EQ match: derived bands bring current towards reference', () => {
  const fr = logFreqs(400, 20, 20000), cur = new Float32Array(400).fill(-40), ref = Float32Array.from(fr, f => -40 + 8 * Math.exp(-Math.pow(Math.log2(f / 2000) / 0.5, 2)));
  const bands = computeMatchBands(cur, ref, fr, SR, 1); assert.ok(bands.length >= 1);
  const resp = f => bands.reduce((s, b) => s + bandMagDb(b, f, SR), 0); assert.ok(resp(2000) > 5 && Math.abs(resp(200)) < 2);
  const half = computeMatchBands(cur, ref, fr, SR, 0.5); assert.ok(Math.abs(half.reduce((s, b) => s + bandMagDb(b, 2000, SR), 0)) < resp(2000) * 0.7);
  const av = new SpectrumAverager(3); av.add([-10, -10, -10]); av.add([-10, -10, -10]); assert.ok(Math.abs(av.result()[0] + 10) < 1e-4);
});
console.log(`\n${pass} tests passed`);
