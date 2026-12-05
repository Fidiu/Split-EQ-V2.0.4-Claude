import { h } from './ui/jsx.js';
import { AudioEngine } from './audio/engine.js';
import { createRenderer } from './renderer/webgl-spectrum.js';
import { BAND_COLORS, EqController, SPEC_RANGES, SpecRangeKey } from './ui/eq-controller.js';
import { BAND_TYPE_NAMES, BandParams, BandType, NUM_BANDS, SLOPES_DB } from './dsp/shared.js';
import { FFT_SIZES, SpeedName, WindowType } from './dsp/fft.js';
import { SourceKind, loadAudioFile, requestMic } from './audio/test-source.js';

const $ = <T extends HTMLElement>(s: string) => document.querySelector(s) as T;
const engine = new AudioEngine(); let started = false; let ctl!: EqController;

// ------------------------------------------------------------------ small widgets
const Sel = (p: { id?: string; opts: [string, string][]; value: string; on: (v: string) => void; title?: string }) =>
  <select id={p.id} title={p.title} onChange={(e: Event) => p.on((e.target as HTMLSelectElement).value)}>{p.opts.map(([v, l]) => <option value={v} selected={v === p.value}>{l}</option>)}</select>;
const Tog = (p: { label: string; on: boolean; set: (v: boolean) => void; id?: string }) => {
  const b = <button id={p.id} class={'tg' + (p.on ? ' on' : '')} onClick={() => { const v = !b.classList.contains('on'); b.classList.toggle('on', v); p.set(v); }}>{p.label}</button> as HTMLElement; return b;
};
const Num = (p: { key: string; label: string; min: number; max: number; step: number; get: () => number; set: (v: number) => void; unit?: string }) =>
  <label class="nf"><span>{p.label}</span><input data-k={p.key} type="number" min={p.min} max={p.max} step={p.step} value={String(+p.get().toFixed(3))}
    onInput={(e: Event) => { const v = parseFloat((e.target as HTMLInputElement).value); if (!isNaN(v)) p.set(Math.min(p.max, Math.max(p.min, v))); }} /><em>{p.unit ?? ''}</em></label>;

// ------------------------------------------------------------------ band panel (rebuilt on selection / type / SD changes, values synced in place otherwise)
function bandPanel(): Node {
  const i = ctl.st.selected, root = $('#bandpanel'); root.replaceChildren();
  if (i < 0 || !ctl.bands[i].on) { root.append(<div class="hint">Double-click the plot to add a band · drag nodes · wheel = Q · Shift = fine · Spectrum Grab: click a peak</div>); return root; }
  const b = ctl.bands[i]; const upd = () => ctl.changed(); const hasGain = b.type <= BandType.HighShelf, isCut = b.type === BandType.LowCut || b.type === BandType.HighCut;
  root.append(<div class="bp">
    <span class="dot" style={{ background: BAND_COLORS[i] }}>{i + 1}</span>
    <Sel opts={BAND_TYPE_NAMES.map((n, k) => [String(k), n] as [string, string])} value={String(b.type)} on={v => { b.type = +v as BandType; bandPanel(); upd(); }} />
    <Num key="freq" label="Freq" min={10} max={20000} step={1} get={() => b.freq} set={v => { b.freq = v; upd(); }} unit="Hz" />
    {hasGain ? <Num key="gain" label="Gain" min={-30} max={30} step={0.1} get={() => b.gain} set={v => { b.gain = v; upd(); }} unit="dB" /> : null}
    {isCut ? <Sel opts={SLOPES_DB.map((s, k) => [String(k), s + ' dB/oct'] as [string, string])} value={String(b.slope)} on={v => { b.slope = +v; upd(); }} />
      : <Num key="q" label="Q" min={0.1} max={30} step={0.05} get={() => b.q} set={v => { b.q = v; upd(); }} />}
    <span class="sep" />
    <Tog label="Spectral Dynamics" on={b.sd.on} set={v => { b.sd.on = v; bandPanel(); upd(); }} />
    {b.sd.on ? <span class="sd">
      <Sel opts={[['0', 'Compress'], ['1', 'Expand']]} value={String(b.sd.mode)} on={v => { b.sd.mode = +v as 0 | 1; upd(); }} />
      <Num key="thr" label="Thr" min={-90} max={0} step={1} get={() => b.sd.threshold} set={v => { b.sd.threshold = v; upd(); }} unit="dB" />
      <Num key="ratio" label="Ratio" min={1} max={20} step={0.5} get={() => b.sd.ratio} set={v => { b.sd.ratio = v; upd(); }} unit=":1" />
      <Num key="range" label="Range" min={1} max={30} step={1} get={() => b.sd.range} set={v => { b.sd.range = v; upd(); }} unit="dB" />
      <Num key="att" label="Atk" min={1} max={500} step={1} get={() => b.sd.attack} set={v => { b.sd.attack = v; upd(); }} unit="ms" />
      <Num key="rel" label="Rel" min={5} max={2000} step={5} get={() => b.sd.release} set={v => { b.sd.release = v; upd(); }} unit="ms" />
    </span> : null}
    <button class="del" onClick={() => ctl.removeBand(i)}>Remove</button>
  </div>);
  return root;
}
function syncPanel() {
  const i = ctl.st.selected; if (i < 0) return; const b = ctl.bands[i];
  const map: Record<string, number> = { freq: b.freq, gain: b.gain, q: b.q, thr: b.sd.threshold, ratio: b.sd.ratio, range: b.sd.range, att: b.sd.attack, rel: b.sd.release };
  document.querySelectorAll<HTMLInputElement>('#bandpanel input[data-k]').forEach(el => { if (document.activeElement !== el) el.value = String(+map[el.dataset.k!].toFixed(3)); });
}

// ------------------------------------------------------------------ main
export function mount(rootEl: HTMLElement) {
  const sel = { size: 4096, speed: 'medium' as SpeedName, window: 'blackmanHarris' as WindowType, overlap: 0.75, source: 'synth' as SourceKind };
  let fileBuf: AudioBuffer | null = null, micStream: MediaStream | null = null;
  const cfg = () => engine.pre && engine.configure(sel);
  const useSource = async (k: SourceKind) => {
    sel.source = k; if (!started) return;
    if (k === 'file' && !fileBuf) return; if (k === 'mic' && !micStream) micStream = await requestMic();
    engine.setSource(k, { file: fileBuf ?? undefined, stream: micStream ?? undefined });
  };
  rootEl.append(
    <div class="app">
      <header>
        <div class="brand"><svg viewBox="0 0 32 32" width="30" height="30"><rect width="32" height="32" rx="8" fill="#2d2a38" stroke="#474355" /><path d="M4.5 22 H8 L10.2 8.5 L12.6 24 L14 18 H15.2" fill="none" stroke="#ffd23f" stroke-width="2.3" stroke-linecap="round" stroke-linejoin="round" /><path d="M16.8 16 C18.6 9.5 21.4 9.5 23.2 16 S27.8 22.5 28.5 16" fill="none" stroke="#58c9ff" stroke-width="2.3" stroke-linecap="round" /></svg>
          <div class="bt"><b>Fidiu Split EQ</b><small>by Fidiu Audio · Analyzer lab</small></div></div>
        <button id="start" class="primary" onClick={async () => {
          if (!started) { try { await engine.start('./dsp/eq-worklet.js'); } catch (e) { $('#status').textContent = 'Audio error: ' + (e as Error).message; return; } started = true; ctl.setEngine(engine); cfg(); engine.setBands(ctl.bands); }
          await engine.resume(); await useSource(sel.source); $('#start').textContent = 'Audio running'; }}>▶ Start audio</button>
        <Sel title="Test source" opts={[['synth', 'Polyphonic synth'], ['pink', 'Pink noise'], ['kickbass', 'Kick + bass (kick = sidechain)'], ['file', 'Audio file'], ['mic', 'Microphone']]} value={sel.source} on={v => useSource(v as SourceKind)} />
        <label class="file">Load file<input type="file" accept="audio/*" onChange={async (e: Event) => { const f = (e.target as HTMLInputElement).files?.[0]; if (!f || !started) return; fileBuf = await loadAudioFile(engine.ctx, f); (document.querySelector('select[title="Test source"]') as HTMLSelectElement).value = 'file'; await useSource('file'); }} /></label>
        <Tog label="Bypass" on={false} set={v => engine.node && engine.setBypass(v)} />
      </header>
      <div class="bar">
        <span class="grp">FFT<Sel opts={FFT_SIZES.map(s => [String(s), String(s)] as [string, string])} value="4096" on={v => { sel.size = +v; cfg(); }} /></span>
        <span class="grp">Speed<Sel opts={[['veryslow', 'Very slow'], ['slow', 'Slow'], ['medium', 'Medium'], ['fast', 'Fast'], ['veryfast', 'Very fast']]} value="medium" on={v => { sel.speed = v as SpeedName; cfg(); }} /></span>
        <span class="grp">Window<Sel opts={[['blackmanHarris', 'Blackman-Harris'], ['hann', 'Hann']]} value="blackmanHarris" on={v => { sel.window = v as WindowType; cfg(); }} /></span>
        <span class="grp">Overlap<Sel opts={[['0.5', '50 %'], ['0.75', '75 %']]} value="0.75" on={v => { sel.overlap = +v; cfg(); }} /></span>
        <span class="grp">Tilt<input type="range" min="0" max="9" step="0.5" value="4.5" onInput={(e: Event) => { const v = +(e.target as HTMLInputElement).value; ctl.st.tilt = v; $('#tiltv').textContent = v.toFixed(1); }} /><b id="tiltv">4.5</b><small>dB/oct</small></span>
        <span class="grp">Range<Sel opts={Object.entries(SPEC_RANGES).map(([k, r]) => [k, r.label] as [string, string])} value="pro" on={v => { ctl.st.specRange = v as SpecRangeKey; }} /></span>
        <span class="grp">Gain<Sel opts={[['6', '±6 dB'], ['12', '±12 dB'], ['30', '±30 dB']]} value="12" on={v => { ctl.st.gainRange = +v; }} /></span>
        <span class="sep" />
        <Tog label="Pre" on={true} set={v => ctl.st.showPre = v} /><Tog label="Post" on={true} set={v => ctl.st.showPost = v} />
        <Tog id="side" label="Side" on={false} set={v => ctl.st.showSide = v} /><Tog label="Collision" on={true} set={v => ctl.st.collision = v} />
        <Tog label="Spectrum Grab" on={false} set={v => ctl.setGrab(v)} />
      </div>
      <div class="plot" id="plot"><canvas id="gl"></canvas><canvas id="ov"></canvas></div>
      <div id="bandpanel"></div>
      <div class="match">
        <b>EQ Match</b>
        <button id="mref" onClick={() => ctl.startLearn('learnRef')}>1 · Learn reference (5 s)</button>
        <button id="mcur" onClick={() => ctl.startLearn('learnCur')}>2 · Learn current (5 s)</button>
        <label class="nf"><span>Match Amount</span><input id="mamt" type="range" min="0" max="1" step="0.01" value="1" onInput={(e: Event) => ctl.setMatchAmount(+(e.target as HTMLInputElement).value)} /></label>
        <button onClick={() => ctl.resetMatch()}>Reset</button><span id="mmsg" class="msg"></span>
        <span class="small">Reference = Pre signal while the reference plays (or the Side tap when "Side" is on). Bands are derived from the smoothed spectral difference.</span>
      </div>
      <footer id="status">Ready. Press “Start audio”.</footer>
    </div>
  );
  const plot = $('#plot'), glc = $<HTMLCanvasElement>('#gl'), ov = $<HTMLCanvasElement>('#ov');
  const renderer = createRenderer(glc, location.search.includes('cpu')); ctl = new EqController(renderer, ov, null);
  ctl.onChange = () => { if (started) engine.setBands(ctl.bands); syncPanel(); if (lastSel !== ctl.st.selected || lastOn !== (ctl.bands[ctl.st.selected]?.on ?? false)) { lastSel = ctl.st.selected; lastOn = ctl.bands[ctl.st.selected]?.on ?? false; bandPanel(); } };
  let lastSel = -2, lastOn = false; bandPanel();
  const fit = () => { const r = plot.getBoundingClientRect(); ctl.resize(Math.max(200, r.width), Math.max(200, r.height), Math.min(2, window.devicePixelRatio || 1)); };
  new ResizeObserver(fit).observe(plot); fit();
  let n = 0;
  const tick = (t: number) => {
    ctl.render(t);
    if (++n % 20 === 0) {
      $('#mmsg').textContent = ctl.matchMsg;
      $('#status').textContent = `${renderer.kind === 'webgl2' ? 'WebGL2' : 'Canvas2D (CPU fallback)'} · ${started ? (engine.mode === 'shared' ? 'SharedArrayBuffer SPSC ring' : 'MessagePort fallback (no cross-origin isolation)') : 'audio stopped'}${started ? ` · latency ${engine.latency} smp (${(engine.latency / engine.ctx.sampleRate * 1000).toFixed(1)} ms)` : ''} · bands ${ctl.bands.filter(b => b.on).length}/${NUM_BANDS}`;
    }
    requestAnimationFrame(tick);
  };
  requestAnimationFrame(tick);
  (window as any).__eq = { ctl, engine };
}
