import { h } from './ui/jsx.js';
import { AudioEngine } from './audio/engine.js';
import { createRenderer } from './renderer/webgl-spectrum.js';
import { BAND_COLORS, EqController, SPEC_RANGES } from './ui/eq-controller.js';
import { BAND_TYPE_NAMES, NUM_BANDS, SLOPES_DB } from './dsp/shared.js';
import { FFT_SIZES } from './dsp/fft.js';
import { loadAudioFile, requestMic } from './audio/test-source.js';
const $ = (s) => document.querySelector(s);
const engine = new AudioEngine();
let started = false;
let ctl;
// ------------------------------------------------------------------ small widgets
const Sel = (p) => h("select", { id: p.id, title: p.title, onChange: (e) => p.on(e.target.value) }, p.opts.map(([v, l]) => h("option", { value: v, selected: v === p.value }, l)));
const Tog = (p) => {
    const b = h("button", { id: p.id, class: 'tg' + (p.on ? ' on' : ''), onClick: () => { const v = !b.classList.contains('on'); b.classList.toggle('on', v); p.set(v); } }, p.label);
    return b;
};
const Num = (p) => h("label", { class: "nf" },
    h("span", null, p.label),
    h("input", { "data-k": p.key, type: "number", min: p.min, max: p.max, step: p.step, value: String(+p.get().toFixed(3)), onInput: (e) => { const v = parseFloat(e.target.value); if (!isNaN(v))
            p.set(Math.min(p.max, Math.max(p.min, v))); } }),
    h("em", null, p.unit ?? ''));
// ------------------------------------------------------------------ band panel (rebuilt on selection / type / SD changes, values synced in place otherwise)
function bandPanel() {
    const i = ctl.st.selected, root = $('#bandpanel');
    root.replaceChildren();
    if (i < 0 || !ctl.bands[i].on) {
        root.append(h("div", { class: "hint" }, "Double-click the plot to add a band \u00B7 drag nodes \u00B7 wheel = Q \u00B7 Shift = fine \u00B7 Spectrum Grab: click a peak"));
        return root;
    }
    const b = ctl.bands[i];
    const upd = () => ctl.changed();
    const hasGain = b.type <= 2 /* BandType.HighShelf */, isCut = b.type === 3 /* BandType.LowCut */ || b.type === 4 /* BandType.HighCut */;
    root.append(h("div", { class: "bp" },
        h("span", { class: "dot", style: { background: BAND_COLORS[i] } }, i + 1),
        h(Sel, { opts: BAND_TYPE_NAMES.map((n, k) => [String(k), n]), value: String(b.type), on: v => { b.type = +v; bandPanel(); upd(); } }),
        h(Num, { key: "freq", label: "Freq", min: 10, max: 20000, step: 1, get: () => b.freq, set: v => { b.freq = v; upd(); }, unit: "Hz" }),
        hasGain ? h(Num, { key: "gain", label: "Gain", min: -30, max: 30, step: 0.1, get: () => b.gain, set: v => { b.gain = v; upd(); }, unit: "dB" }) : null,
        isCut ? h(Sel, { opts: SLOPES_DB.map((s, k) => [String(k), s + ' dB/oct']), value: String(b.slope), on: v => { b.slope = +v; upd(); } })
            : h(Num, { key: "q", label: "Q", min: 0.1, max: 30, step: 0.05, get: () => b.q, set: v => { b.q = v; upd(); } }),
        h("span", { class: "sep" }),
        h(Tog, { label: "Spectral Dynamics", on: b.sd.on, set: v => { b.sd.on = v; bandPanel(); upd(); } }),
        b.sd.on ? h("span", { class: "sd" },
            h(Sel, { opts: [['0', 'Compress'], ['1', 'Expand']], value: String(b.sd.mode), on: v => { b.sd.mode = +v; upd(); } }),
            h(Num, { key: "thr", label: "Thr", min: -90, max: 0, step: 1, get: () => b.sd.threshold, set: v => { b.sd.threshold = v; upd(); }, unit: "dB" }),
            h(Num, { key: "ratio", label: "Ratio", min: 1, max: 20, step: 0.5, get: () => b.sd.ratio, set: v => { b.sd.ratio = v; upd(); }, unit: ":1" }),
            h(Num, { key: "range", label: "Range", min: 1, max: 30, step: 1, get: () => b.sd.range, set: v => { b.sd.range = v; upd(); }, unit: "dB" }),
            h(Num, { key: "att", label: "Atk", min: 1, max: 500, step: 1, get: () => b.sd.attack, set: v => { b.sd.attack = v; upd(); }, unit: "ms" }),
            h(Num, { key: "rel", label: "Rel", min: 5, max: 2000, step: 5, get: () => b.sd.release, set: v => { b.sd.release = v; upd(); }, unit: "ms" })) : null,
        h("button", { class: "del", onClick: () => ctl.removeBand(i) }, "Remove")));
    return root;
}
function syncPanel() {
    const i = ctl.st.selected;
    if (i < 0)
        return;
    const b = ctl.bands[i];
    const map = { freq: b.freq, gain: b.gain, q: b.q, thr: b.sd.threshold, ratio: b.sd.ratio, range: b.sd.range, att: b.sd.attack, rel: b.sd.release };
    document.querySelectorAll('#bandpanel input[data-k]').forEach(el => { if (document.activeElement !== el)
        el.value = String(+map[el.dataset.k].toFixed(3)); });
}
// ------------------------------------------------------------------ main
export function mount(rootEl) {
    const sel = { size: 4096, speed: 'medium', window: 'blackmanHarris', overlap: 0.75, source: 'synth' };
    let fileBuf = null, micStream = null;
    const cfg = () => engine.pre && engine.configure(sel);
    const useSource = async (k) => {
        sel.source = k;
        if (!started)
            return;
        if (k === 'file' && !fileBuf)
            return;
        if (k === 'mic' && !micStream)
            micStream = await requestMic();
        engine.setSource(k, { file: fileBuf ?? undefined, stream: micStream ?? undefined });
    };
    rootEl.append(h("div", { class: "app" },
        h("header", null,
            h("div", { class: "brand" },
                h("svg", { viewBox: "0 0 32 32", width: "30", height: "30" },
                    h("rect", { width: "32", height: "32", rx: "8", fill: "#2d2a38", stroke: "#474355" }),
                    h("path", { d: "M4.5 22 H8 L10.2 8.5 L12.6 24 L14 18 H15.2", fill: "none", stroke: "#ffd23f", "stroke-width": "2.3", "stroke-linecap": "round", "stroke-linejoin": "round" }),
                    h("path", { d: "M16.8 16 C18.6 9.5 21.4 9.5 23.2 16 S27.8 22.5 28.5 16", fill: "none", stroke: "#58c9ff", "stroke-width": "2.3", "stroke-linecap": "round" })),
                h("div", { class: "bt" },
                    h("b", null, "Fidiu Split EQ"),
                    h("small", null, "by Fidiu Audio \u00B7 Analyzer lab"))),
            h("button", { id: "start", class: "primary", onClick: async () => {
                    if (!started) {
                        try {
                            await engine.start('./dsp/eq-worklet.js');
                        }
                        catch (e) {
                            $('#status').textContent = 'Audio error: ' + e.message;
                            return;
                        }
                        started = true;
                        ctl.setEngine(engine);
                        cfg();
                        engine.setBands(ctl.bands);
                    }
                    await engine.resume();
                    await useSource(sel.source);
                    $('#start').textContent = 'Audio running';
                } }, "\u25B6 Start audio"),
            h(Sel, { title: "Test source", opts: [['synth', 'Polyphonic synth'], ['pink', 'Pink noise'], ['kickbass', 'Kick + bass (kick = sidechain)'], ['file', 'Audio file'], ['mic', 'Microphone']], value: sel.source, on: v => useSource(v) }),
            h("label", { class: "file" },
                "Load file",
                h("input", { type: "file", accept: "audio/*", onChange: async (e) => { const f = e.target.files?.[0]; if (!f || !started)
                        return; fileBuf = await loadAudioFile(engine.ctx, f); document.querySelector('select[title="Test source"]').value = 'file'; await useSource('file'); } })),
            h(Tog, { label: "Bypass", on: false, set: v => engine.node && engine.setBypass(v) })),
        h("div", { class: "bar" },
            h("span", { class: "grp" },
                "FFT",
                h(Sel, { opts: FFT_SIZES.map(s => [String(s), String(s)]), value: "4096", on: v => { sel.size = +v; cfg(); } })),
            h("span", { class: "grp" },
                "Speed",
                h(Sel, { opts: [['veryslow', 'Very slow'], ['slow', 'Slow'], ['medium', 'Medium'], ['fast', 'Fast'], ['veryfast', 'Very fast']], value: "medium", on: v => { sel.speed = v; cfg(); } })),
            h("span", { class: "grp" },
                "Window",
                h(Sel, { opts: [['blackmanHarris', 'Blackman-Harris'], ['hann', 'Hann']], value: "blackmanHarris", on: v => { sel.window = v; cfg(); } })),
            h("span", { class: "grp" },
                "Overlap",
                h(Sel, { opts: [['0.5', '50 %'], ['0.75', '75 %']], value: "0.75", on: v => { sel.overlap = +v; cfg(); } })),
            h("span", { class: "grp" },
                "Tilt",
                h("input", { type: "range", min: "0", max: "9", step: "0.5", value: "4.5", onInput: (e) => { const v = +e.target.value; ctl.st.tilt = v; $('#tiltv').textContent = v.toFixed(1); } }),
                h("b", { id: "tiltv" }, "4.5"),
                h("small", null, "dB/oct")),
            h("span", { class: "grp" },
                "Range",
                h(Sel, { opts: Object.entries(SPEC_RANGES).map(([k, r]) => [k, r.label]), value: "pro", on: v => { ctl.st.specRange = v; } })),
            h("span", { class: "grp" },
                "Gain",
                h(Sel, { opts: [['6', '±6 dB'], ['12', '±12 dB'], ['30', '±30 dB']], value: "12", on: v => { ctl.st.gainRange = +v; } })),
            h("span", { class: "sep" }),
            h(Tog, { label: "Pre", on: true, set: v => ctl.st.showPre = v }),
            h(Tog, { label: "Post", on: true, set: v => ctl.st.showPost = v }),
            h(Tog, { id: "side", label: "Side", on: false, set: v => ctl.st.showSide = v }),
            h(Tog, { label: "Collision", on: true, set: v => ctl.st.collision = v }),
            h(Tog, { label: "Spectrum Grab", on: false, set: v => ctl.setGrab(v) })),
        h("div", { class: "plot", id: "plot" },
            h("canvas", { id: "gl" }),
            h("canvas", { id: "ov" })),
        h("div", { id: "bandpanel" }),
        h("div", { class: "match" },
            h("b", null, "EQ Match"),
            h("button", { id: "mref", onClick: () => ctl.startLearn('learnRef') }, "1 \u00B7 Learn reference (5 s)"),
            h("button", { id: "mcur", onClick: () => ctl.startLearn('learnCur') }, "2 \u00B7 Learn current (5 s)"),
            h("label", { class: "nf" },
                h("span", null, "Match Amount"),
                h("input", { id: "mamt", type: "range", min: "0", max: "1", step: "0.01", value: "1", onInput: (e) => ctl.setMatchAmount(+e.target.value) })),
            h("button", { onClick: () => ctl.resetMatch() }, "Reset"),
            h("span", { id: "mmsg", class: "msg" }),
            h("span", { class: "small" }, "Reference = Pre signal while the reference plays (or the Side tap when \"Side\" is on). Bands are derived from the smoothed spectral difference.")),
        h("footer", { id: "status" }, "Ready. Press \u201CStart audio\u201D.")));
    const plot = $('#plot'), glc = $('#gl'), ov = $('#ov');
    const renderer = createRenderer(glc, location.search.includes('cpu'));
    ctl = new EqController(renderer, ov, null);
    ctl.onChange = () => { if (started)
        engine.setBands(ctl.bands); syncPanel(); if (lastSel !== ctl.st.selected || lastOn !== (ctl.bands[ctl.st.selected]?.on ?? false)) {
        lastSel = ctl.st.selected;
        lastOn = ctl.bands[ctl.st.selected]?.on ?? false;
        bandPanel();
    } };
    let lastSel = -2, lastOn = false;
    bandPanel();
    const fit = () => { const r = plot.getBoundingClientRect(); ctl.resize(Math.max(200, r.width), Math.max(200, r.height), Math.min(2, window.devicePixelRatio || 1)); };
    new ResizeObserver(fit).observe(plot);
    fit();
    let n = 0;
    const tick = (t) => {
        ctl.render(t);
        if (++n % 20 === 0) {
            $('#mmsg').textContent = ctl.matchMsg;
            $('#status').textContent = `${renderer.kind === 'webgl2' ? 'WebGL2' : 'Canvas2D (CPU fallback)'} · ${started ? (engine.mode === 'shared' ? 'SharedArrayBuffer SPSC ring' : 'MessagePort fallback (no cross-origin isolation)') : 'audio stopped'}${started ? ` · latency ${engine.latency} smp (${(engine.latency / engine.ctx.sampleRate * 1000).toFixed(1)} ms)` : ''} · bands ${ctl.bands.filter(b => b.on).length}/${NUM_BANDS}`;
        }
        requestAnimationFrame(tick);
    };
    requestAnimationFrame(tick);
    window.__eq = { ctl, engine };
}
