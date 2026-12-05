// EQ controller: coordinate mapping, per-frame analysis -> curves, drawing (WebGL layers + 2D overlay for text/nodes),
// node interaction, Spectrum Grab (peak picking with grace period) and EQ Match. UI-framework agnostic.
import { NUM_BANDS, defaultBand } from '../dsp/shared.js';
import { bandMagDb } from '../dsp/biquad.js';
import { SpectrumAverager, computeCollision, computeMatchBands, logFreqs, pickPeaks, resampleToLog, smooth3 } from '../dsp/fft.js';
export const VIEW_MIN = 20, VIEW_MAX = 20000, COLS = 512;
export const GAIN_TOP = 0.03, GAIN_SPAN = 0.68, SPEC_TOP = 0.02, SPEC_SPAN = 0.916; // same layout constants as the plugin (0 dB at 37 %)
export const SPEC_RANGES = {
    pro: { label: '0 … −120 dB (Split)', top: 0, bottom: -120 }, a: { label: '+12 … −60 dB', top: 12, bottom: -60 }, b: { label: '+24 … −90 dB', top: 24, bottom: -90 },
};
// Pro Studio palette (same hexes as the plugin / browser preview)
const hex = (h, a = 1) => [parseInt(h.slice(1, 3), 16) / 255, parseInt(h.slice(3, 5), 16) / 255, parseInt(h.slice(5, 7), 16) / 255, a];
export const PAL = { amber: '#ffd23f', sky: '#58c9ff', green: '#3ddc97', coral: '#ff5a6e', violet: '#b266ff', silver: '#e6e4ee', text2: '#aeabbd', text3: '#777487', line2: '#474355' };
export const BAND_COLORS = ['#ffd23f', '#ff9f4a', '#ff5a6e', '#e06bff', '#b266ff', '#58c9ff', '#3ddc97', '#c6f26a'];
export class EqController {
    gl;
    ov;
    engine;
    bands = Array.from({ length: NUM_BANDS }, (_, i) => defaultBand(i));
    st = { selected: -1, hover: -1, showPre: true, showPost: true, showSide: false, collision: true, collisionThr: -70, specRange: 'pro', gainRange: 12, grab: false, tilt: 4.5 };
    onChange; // bands / selection changed (UI refresh + worklet update)
    freqs = logFreqs(COLS, VIEW_MIN, VIEW_MAX);
    pre = new Float32Array(COLS);
    post = new Float32Array(COLS);
    side = new Float32Array(COLS);
    col = new Float32Array(COLS);
    yPre = new Float32Array(COLS);
    yPost = new Float32Array(COLS);
    ySide = new Float32Array(COLS);
    yEq = new Float32Array(COLS);
    yBand = new Float32Array(COLS);
    yCol = new Float32Array(COLS);
    tmpDisp = new Float32Array(8193);
    respBand = Array.from({ length: NUM_BANDS }, () => new Float32Array(COLS));
    eqDb = new Float32Array(COLS);
    W = 1;
    H = 1;
    lastFrame = performance.now();
    silent = false;
    // grab
    peaks = [];
    grabAt = 0;
    grabHold = 0;
    grabLeave = 0;
    lastPtr = { x: -1, y: -1, inside: false };
    // match
    matchPhase = 'idle';
    matchAmount = 1;
    refAvg = null;
    curAvg = null;
    avg = new SpectrumAverager(COLS);
    matchEnd = 0;
    matchBackup = null;
    matchMsg = '';
    drag = null;
    constructor(gl, ov, engine) {
        this.gl = gl;
        this.ov = ov;
        this.engine = engine;
        ov.addEventListener('pointerdown', e => this.down(e));
        ov.addEventListener('pointermove', e => this.move(e));
        ov.addEventListener('pointerup', e => this.up(e));
        ov.addEventListener('pointerleave', () => { this.lastPtr.inside = false; this.grabLeave = performance.now(); if (!this.drag)
            this.st.hover = -1; });
        ov.addEventListener('wheel', e => this.wheel(e), { passive: false });
        ov.addEventListener('dblclick', e => this.dbl(e));
        ov.addEventListener('contextmenu', e => { e.preventDefault(); });
    }
    setEngine(e) { this.engine = e; }
    resize(w, h, dpr) {
        this.W = w;
        this.H = h;
        this.gl.resize(w, h, dpr);
        this.ov.width = Math.round(w * dpr);
        this.ov.height = Math.round(h * dpr);
        this.ov.style.width = w + 'px';
        this.ov.style.height = h + 'px';
    }
    // ---------------------------------------------------------------- mapping
    xOf(f) { return Math.log(f / VIEW_MIN) / Math.log(VIEW_MAX / VIEW_MIN); }
    fOf(x01) { return VIEW_MIN * Math.pow(VIEW_MAX / VIEW_MIN, Math.min(1, Math.max(0, x01))); }
    yGain(g) { return GAIN_TOP + ((this.st.gainRange - g) / (2 * this.st.gainRange)) * GAIN_SPAN; }
    gainOfY(y01) { return this.st.gainRange - ((y01 - GAIN_TOP) / GAIN_SPAN) * 2 * this.st.gainRange; }
    ySpec(db) { const r = SPEC_RANGES[this.st.specRange]; return SPEC_TOP + ((r.top - db) / (r.top - r.bottom)) * SPEC_SPAN; }
    hasGain(b) { return b.type === 0 /* BandType.Bell */ || b.type === 1 /* BandType.LowShelf */ || b.type === 2 /* BandType.HighShelf */; }
    nodePos(i) { const b = this.bands[i]; return { x: this.xOf(b.freq) * this.W, y: this.yGain(this.hasGain(b) ? b.gain : 0) * this.H }; }
    // ---------------------------------------------------------------- band editing
    freeSlot() { return this.bands.findIndex(b => !b.on); }
    addBand(freq, gain, q = 1, type = 0 /* BandType.Bell */) {
        const i = this.freeSlot();
        if (i < 0)
            return -1;
        const b = defaultBand(i);
        b.on = true;
        b.freq = Math.min(VIEW_MAX, Math.max(VIEW_MIN, freq));
        b.gain = Math.max(-30, Math.min(30, gain));
        b.q = q;
        b.type = type;
        this.bands[i] = b;
        this.st.selected = i;
        this.changed();
        return i;
    }
    removeBand(i) { this.bands[i] = defaultBand(i); if (this.st.selected === i)
        this.st.selected = -1; this.changed(); }
    changed() { this.onChange?.(); }
    pt(e) { const r = this.ov.getBoundingClientRect(); return { x: e.clientX - r.left, y: e.clientY - r.top }; }
    hit(x, y, rad = 11) {
        let best = -1, bd = rad * rad;
        for (let i = 0; i < NUM_BANDS; i++) {
            if (!this.bands[i].on)
                continue;
            const p = this.nodePos(i), d = (p.x - x) ** 2 + (p.y - y) ** 2;
            if (d <= bd) {
                bd = d;
                best = i;
            }
        }
        return best;
    }
    peakAt(x, y) {
        if (!this.st.grab)
            return null;
        let best = null, bd = 28 * 28;
        for (const p of this.peaks) {
            const px = this.xOf(p.freq) * this.W, py = this.ySpec(p.level) * this.H, d = (px - x) ** 2 + (py - y) ** 2;
            if (d < bd) {
                bd = d;
                best = p;
            }
        }
        return best;
    }
    down(e) {
        const { x, y } = this.pt(e);
        if (e.button !== 0)
            return;
        this.ov.setPointerCapture(e.pointerId);
        const h = this.hit(x, y);
        if (h >= 0) {
            this.st.selected = h;
            const p = this.nodePos(h);
            this.drag = { band: h, dx: x - p.x, dy: y - p.y, fromGrab: false };
            this.changed();
            return;
        }
        const pk = this.peakAt(x, y);
        if (pk) { // Spectrum Grab: click a peak -> band with the measured Q; keep dragging for gain
            const i = this.addBand(pk.freq, this.gainOfY(y / this.H), pk.q);
            if (i >= 0)
                this.drag = { band: i, dx: 0, dy: 0, fromGrab: true };
            return;
        }
        this.st.selected = -1;
        this.changed();
    }
    move(e) {
        const { x, y } = this.pt(e);
        this.lastPtr = { x, y, inside: true };
        if (this.drag) {
            const b = this.bands[this.drag.band], fine = e.shiftKey ? 0.2 : 1;
            const nx = x - this.drag.dx, ny = y - this.drag.dy;
            const f = this.fOf(nx / this.W);
            b.freq = Math.min(VIEW_MAX, Math.max(VIEW_MIN, e.shiftKey ? b.freq * Math.pow(f / b.freq, fine) : f));
            if (this.hasGain(b)) {
                const g = this.gainOfY(ny / this.H);
                b.gain = Math.max(-30, Math.min(30, e.shiftKey ? b.gain + (g - b.gain) * fine : g));
            }
            this.changed();
            return;
        }
        this.st.hover = this.hit(x, y);
        this.ov.style.cursor = this.st.hover >= 0 || this.peakAt(x, y) ? 'pointer' : 'crosshair';
    }
    up(e) { this.drag = null; try {
        this.ov.releasePointerCapture(e.pointerId);
    }
    catch { /* ok */ } }
    wheel(e) {
        const { x, y } = this.pt(e);
        const h = this.hit(x, y, 16) >= 0 ? this.hit(x, y, 16) : this.st.selected;
        if (h < 0 || !this.bands[h].on)
            return;
        e.preventDefault();
        const b = this.bands[h];
        b.q = Math.min(30, Math.max(0.1, b.q * Math.exp(-e.deltaY * (e.shiftKey ? 0.0006 : 0.002))));
        this.st.selected = h;
        this.changed();
    }
    dbl(e) {
        const { x, y } = this.pt(e), h = this.hit(x, y);
        if (h >= 0) {
            this.removeBand(h);
            return;
        }
        this.addBand(this.fOf(x / this.W), this.gainOfY(y / this.H));
    }
    // ---------------------------------------------------------------- Spectrum Grab / EQ Match
    setGrab(on) { this.st.grab = on; if (!on)
        this.peaks = []; }
    updateGrab(now) {
        if (!this.st.grab)
            return;
        const near = this.lastPtr.inside && this.peakAt(this.lastPtr.x, this.lastPtr.y) !== null;
        if (near)
            this.grabHold = now + 1600; // freeze markers while the pointer is on a peak (grace period)
        if (now < this.grabHold || now - this.grabAt < 120)
            return;
        this.grabAt = now;
        const src = this.st.showPost || !this.st.showPre ? this.yPost : this.yPre, c = new Float32Array(COLS);
        const r = SPEC_RANGES[this.st.specRange];
        for (let i = 0; i < COLS; i++)
            c[i] = r.top - ((src[i] - SPEC_TOP) / SPEC_SPAN) * (r.top - r.bottom);
        this.peaks = pickPeaks(c, this.freqs, { minProminence: 5, maxPeaks: 8, floorDb: r.bottom + 12 });
    }
    startLearn(kind, seconds = 5) { this.matchPhase = kind; this.avg.reset(); this.matchEnd = performance.now() + seconds * 1000; this.matchMsg = kind === 'learnRef' ? 'Learning reference…' : 'Learning current…'; }
    updateMatch(now) {
        if (this.matchPhase === 'idle')
            return;
        if (this.engine && this.silent === false)
            this.avg.add(this.matchPhase === 'learnRef' && this.st.showSide ? this.side : this.pre);
        if (now >= this.matchEnd) {
            if (this.matchPhase === 'learnRef') {
                this.refAvg = this.avg.result();
                this.matchMsg = 'Reference captured';
            }
            else {
                this.curAvg = this.avg.result();
                this.matchMsg = 'Current captured';
            }
            this.matchPhase = 'idle';
            this.applyMatch();
        }
    }
    setMatchAmount(a) { this.matchAmount = a; this.applyMatch(); }
    applyMatch() {
        if (!this.refAvg || !this.curAvg)
            return;
        const sr = this.engine?.ctx.sampleRate ?? 48000;
        if (!this.matchBackup)
            this.matchBackup = this.bands.map(b => ({ ...b, sd: { ...b.sd } }));
        const m = computeMatchBands(this.curAvg, this.refAvg, this.freqs, sr, this.matchAmount);
        this.bands = Array.from({ length: NUM_BANDS }, (_, i) => m[i] ?? defaultBand(i));
        this.matchMsg = `Match: ${m.length} bands @ ${(this.matchAmount * 100) | 0} %`;
        this.changed();
    }
    resetMatch() { if (this.matchBackup) {
        this.bands = this.matchBackup;
        this.matchBackup = null;
    } this.refAvg = this.curAvg = null; this.matchMsg = ''; this.changed(); }
    get hasRef() { return !!this.refAvg; }
    get hasCur() { return !!this.curAvg; }
    // ---------------------------------------------------------------- per-frame
    spectrumColumns(an, out) {
        const d = an.display(this.tmpDisp.length >= 0 ? (this.tmpDisp = this.tmpDisp.length >= an.levels.length ? this.tmpDisp : new Float32Array(an.levels.length)) : this.tmpDisp);
        resampleToLog(d.subarray(0, an.levels.length), an.binHz(), this.freqs, out);
        smooth3(out, 1);
    }
    computeResponse() {
        const sr = this.engine?.ctx.sampleRate ?? 48000;
        this.eqDb.fill(0);
        for (let i = 0; i < NUM_BANDS; i++) {
            const b = this.bands[i], r = this.respBand[i];
            if (!b.on) {
                r.fill(0);
                continue;
            }
            const gr = b.sd.on ? this.engine?.gr.get(i) : undefined, binHz = sr / 2048;
            for (let c = 0; c < COLS; c++) {
                let v = bandMagDb(b, this.freqs[c], sr);
                if (gr)
                    v += gr[Math.min(gr.length - 1, Math.round(this.freqs[c] / binHz))] ?? 0;
                r[c] = v;
                this.eqDb[c] += v;
            }
        }
    }
    toY(db, out) { for (let i = 0; i < COLS; i++)
        out[i] = Math.min(1.075, this.ySpec(db[i])); }
    render(now = performance.now()) {
        const dt = Math.min(0.1, (now - this.lastFrame) / 1000);
        this.lastFrame = now;
        const e = this.engine;
        if (e && e.pre) {
            e.configure({ tilt: this.st.tilt });
            e.pump();
            this.silent = now - e.lastAudioAt > 200;
            if (this.silent)
                for (const a of [e.pre, e.post, e.side])
                    for (let k = 0; k < a.levels.length; k++)
                        a.levels[k] = Math.max(-140, a.levels[k] - 22 * dt); // decay when the audio stops
            this.spectrumColumns(e.pre, this.pre);
            this.spectrumColumns(e.post, this.post);
            this.spectrumColumns(e.side, this.side);
        }
        else {
            this.pre.fill(-140);
            this.post.fill(-140);
            this.side.fill(-140);
        }
        this.toY(this.pre, this.yPre);
        this.toY(this.post, this.yPost);
        this.toY(this.side, this.ySide);
        this.updateGrab(now);
        this.updateMatch(now);
        this.computeResponse();
        for (let i = 0; i < COLS; i++)
            this.yEq[i] = this.yGain(this.eqDb[i]);
        const g = this.gl;
        g.begin();
        // grid
        const gx = [], gy = [];
        for (const f of [20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000])
            gx.push(this.xOf(f));
        const gr = this.st.gainRange, step = gr <= 6 ? 3 : gr <= 12 ? 6 : 10;
        for (let v = -gr; v <= gr; v += step)
            gy.push(this.yGain(v));
        g.grid('grid', gx, gy, [1, 1, 1, 0.05], 1);
        g.grid('zero', [], [this.yGain(0)], [1, 1, 1, 0.16], 1);
        // spectra
        const base = Math.min(1, SPEC_TOP + SPEC_SPAN);
        if (this.st.showSide) {
            g.fill('sideF', this.ySide, hex(PAL.violet, 0.32), hex(PAL.violet, 0.02), base);
            g.line('sideL', this.ySide, hex(PAL.violet, 0.8), 1.2);
        }
        if (this.st.showPre) {
            g.fill('preF', this.yPre, hex(PAL.silver, 0.16), hex(PAL.silver, 0.01), base);
            g.line('preL', this.yPre, hex(PAL.silver, 0.45), 1.1);
        }
        if (this.st.showPost) {
            g.fill('postF', this.yPost, hex(PAL.sky, 0.36), hex(PAL.sky, 0.02), base);
            g.line('postL', this.yPost, hex(PAL.sky, 0.95), 1.4);
        }
        if (this.st.collision && this.st.showSide) {
            const a = this.st.showPost ? this.post : this.pre;
            computeCollision(a, this.side, this.st.collisionThr, this.col);
            for (let i = 0; i < COLS; i++)
                this.yCol[i] = Math.min(this.yPost[i], this.ySide[i]);
            g.fill('coll', this.yCol, hex(PAL.coral, 0.75), hex(PAL.coral, 0.12), base, this.col);
        }
        // band curves
        for (let i = 0; i < NUM_BANDS; i++) {
            const b = this.bands[i];
            if (!b.on || (i !== this.st.selected && i !== this.st.hover))
                continue;
            for (let c = 0; c < COLS; c++)
                this.yBand[c] = this.yGain(this.respBand[i][c]);
            const col = BAND_COLORS[i];
            g.fill('band' + i, this.yBand, hex(col, 0.26), hex(col, 0.26), this.yGain(0));
            g.line('bandL' + i, this.yBand, hex(col, 0.9), 1.4);
        }
        if (this.bands.some(b => b.on))
            g.line('eq', this.yEq, hex(PAL.amber, 1), 2.4);
        this.drawOverlay();
    }
    drawOverlay() {
        const ctx = this.ov.getContext('2d'), dpr = this.ov.width / this.W;
        ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
        ctx.clearRect(0, 0, this.W, this.H);
        ctx.font = '600 10.5px "JetBrains Mono", ui-monospace, monospace';
        ctx.textBaseline = 'middle';
        // frequency labels (bottom)
        ctx.fillStyle = PAL.text3;
        ctx.textAlign = 'center';
        for (const [f, l] of [[20, '20'], [50, '50'], [100, '100'], [200, '200'], [500, '500'], [1000, '1k'], [2000, '2k'], [5000, '5k'], [10000, '10k']])
            ctx.fillText(l, Math.max(10, this.xOf(f) * this.W), this.H - 8);
        // gain labels (right) and spectrum labels (left)
        ctx.textAlign = 'right';
        const gr = this.st.gainRange, step = gr <= 6 ? 3 : gr <= 12 ? 6 : 10;
        for (let v = -gr; v <= gr; v += step) {
            ctx.fillStyle = v === 0 ? PAL.text2 : PAL.text3;
            ctx.fillText((v > 0 ? '+' : '') + v, this.W - 6, this.yGain(v) * this.H - 7);
        }
        const r = SPEC_RANGES[this.st.specRange];
        ctx.textAlign = 'left';
        ctx.fillStyle = PAL.text3;
        for (let db = Math.ceil(r.top / 20) * 20; db >= r.bottom; db -= 20) {
            if (db > r.top)
                continue;
            ctx.fillText(String(db), 6, this.ySpec(db) * this.H - 7);
        }
        // grab peaks
        if (this.st.grab)
            for (const p of this.peaks) {
                const x = this.xOf(p.freq) * this.W, y = this.ySpec(p.level) * this.H, hot = this.lastPtr.inside && this.peakAt(this.lastPtr.x, this.lastPtr.y) === p;
                ctx.fillStyle = hot ? PAL.amber : 'rgba(255,255,255,.75)';
                ctx.beginPath();
                ctx.moveTo(x, y - 4);
                ctx.lineTo(x - 5, y - 13);
                ctx.lineTo(x + 5, y - 13);
                ctx.closePath();
                ctx.fill();
                if (hot) {
                    ctx.textAlign = 'center';
                    ctx.fillStyle = PAL.amber;
                    ctx.fillText(`${p.freq < 1000 ? p.freq.toFixed(0) : (p.freq / 1000).toFixed(2) + 'k'} Hz  Q ${p.q.toFixed(1)}`, x, y - 24);
                }
            }
        // nodes
        for (let i = 0; i < NUM_BANDS; i++) {
            const b = this.bands[i];
            if (!b.on)
                continue;
            const p = this.nodePos(i), sel = i === this.st.selected, hv = i === this.st.hover, col = BAND_COLORS[i];
            ctx.beginPath();
            ctx.arc(p.x, p.y, sel || hv ? 8.5 : 7, 0, Math.PI * 2);
            ctx.fillStyle = col;
            ctx.globalAlpha = b.sd.on ? 0.85 : 1;
            ctx.fill();
            ctx.globalAlpha = 1;
            ctx.lineWidth = sel ? 2.5 : 1.2;
            ctx.strokeStyle = sel ? '#fff' : 'rgba(0,0,0,.55)';
            ctx.stroke();
            if (b.sd.on) {
                ctx.beginPath();
                ctx.arc(p.x, p.y, 11.5, 0, Math.PI * 2);
                ctx.setLineDash([2.5, 2.5]);
                ctx.strokeStyle = col;
                ctx.lineWidth = 1.2;
                ctx.stroke();
                ctx.setLineDash([]);
            }
            ctx.fillStyle = '#17141f';
            ctx.textAlign = 'center';
            ctx.fillText(String(i + 1), p.x, p.y + 0.5);
            if (hv || sel) {
                ctx.fillStyle = PAL.silver;
                ctx.textAlign = 'left';
                const t = `${b.freq < 1000 ? b.freq.toFixed(0) : (b.freq / 1000).toFixed(2) + 'k'} Hz${this.hasGain(b) ? `  ${b.gain >= 0 ? '+' : ''}${b.gain.toFixed(1)} dB` : ''}  Q ${b.q.toFixed(2)}`;
                ctx.fillText(t, Math.min(this.W - 150, p.x + 14), Math.max(12, p.y - 16));
            }
        }
    }
}
