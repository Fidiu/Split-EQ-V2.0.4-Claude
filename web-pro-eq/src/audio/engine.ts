// WebAudio graph + analysis threading. Source -> eq-processor (AudioWorklet) -> destination.
// Taps (Pre/Post/Side) reach the analysis side through the lock-free SPSC rings (SharedArrayBuffer) when the page is
// cross-origin isolated, otherwise through batched ArrayBuffer transfers over the MessagePort. Either way, three FftAnalyzers run here.
import { BandParams, FromWorklet, SpscRing, ToWorklet, createSharedRings, ringsFromBuffer } from '../dsp/shared.js';
import { FftAnalyzer, SpeedName, WindowType } from '../dsp/fft.js';
import { SourceHandle, SourceKind, createSource } from './test-source.js';

export class AudioEngine {
  ctx!: AudioContext; node!: AudioWorkletNode; src: SourceHandle | null = null;
  pre!: FftAnalyzer; post!: FftAnalyzer; side!: FftAnalyzer;
  rings: SpscRing[] | null = null; mode: 'shared' | 'fallback' = 'fallback'; latency = 0;
  gr = new Map<number, Float32Array>(); lastAudioAt = 0;
  private queue: [Float32Array, Float32Array, Float32Array][] = []; private scratch = new Float32Array(8192);
  private sideIn!: GainNode; private mainIn!: GainNode; private out!: GainNode;

  async start(workletUrl: string): Promise<void> {
    this.ctx = new AudioContext({ latencyHint: 'interactive' });
    await this.ctx.audioWorklet.addModule(workletUrl);
    const sr = this.ctx.sampleRate;
    this.pre = new FftAnalyzer(sr); this.post = new FftAnalyzer(sr); this.side = new FftAnalyzer(sr);
    this.node = new AudioWorkletNode(this.ctx, 'eq-processor', { numberOfInputs: 2, numberOfOutputs: 1, outputChannelCount: [2] });
    this.mainIn = this.ctx.createGain(); this.sideIn = this.ctx.createGain(); this.out = this.ctx.createGain(); this.out.gain.value = 0.8;
    this.mainIn.connect(this.node, 0, 0); this.sideIn.connect(this.node, 0, 1); this.node.connect(this.out).connect(this.ctx.destination);
    const isolated = typeof SharedArrayBuffer !== 'undefined' && (globalThis as any).crossOriginIsolated === true;
    let sab: SharedArrayBuffer | null = null;
    if (isolated) { sab = createSharedRings().sab; this.rings = ringsFromBuffer(sab); this.mode = 'shared'; }
    this.node.port.onmessage = (e: MessageEvent<FromWorklet>) => {
      const m = e.data;
      if (m.type === 'taps') this.queue.push([m.pre, m.post, m.side]);
      else if (m.type === 'gr') this.gr.set(m.band, m.gr);
      else if (m.type === 'latency') this.latency = m.samples;
    };
    this.send({ type: 'init', sab });
  }
  send(m: ToWorklet) { this.node.port.postMessage(m); }
  setBands(b: BandParams[]) { this.send({ type: 'bands', bands: b }); }
  setBypass(v: boolean) { this.send({ type: 'bypass', value: v }); }
  async resume() { if (this.ctx.state !== 'running') await this.ctx.resume(); }

  setSource(kind: SourceKind, opts: { file?: AudioBuffer; stream?: MediaStream } = {}) {
    this.src?.stop(); this.src = createSource(this.ctx, kind, opts);
    this.src.main.connect(this.mainIn); if (this.src.side) this.src.side.connect(this.sideIn);
  }
  stopSource() { this.src?.stop(); this.src = null; }

  /** Pull everything produced since the last call into the analyzers (call once per animation frame). */
  pump(): void {
    const an = [this.pre, this.post, this.side]; let got = 0;
    if (this.rings) {
      for (let t = 0; t < 3; t++) {
        let n: number; const r = this.rings[t];
        while ((n = r.read(this.scratch)) > 0) { an[t].push(this.scratch, n); if (t === 1) got += n; }
      }
    } else {
      for (const q of this.queue.splice(0)) { for (let t = 0; t < 3; t++) an[t].push(q[t]); got += q[1].length; }
    }
    if (got > 0) this.lastAudioAt = performance.now();
  }
  configure(o: { size?: number; speed?: SpeedName; window?: WindowType; overlap?: number; tilt?: number }) {
    for (const a of [this.pre, this.post, this.side]) {
      if (o.size && o.size !== a.size) a.setSize(o.size);
      if (o.window && o.window !== a.windowType) a.setWindow(o.window);
      if (o.overlap !== undefined && o.overlap !== a.overlap) a.setOverlap(o.overlap);
      if (o.speed) a.setSpeed(o.speed); if (o.tilt !== undefined) a.setTilt(o.tilt);
    }
  }
}
