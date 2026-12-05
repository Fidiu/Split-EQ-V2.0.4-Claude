// Shared constants / types used by the AudioWorklet (audio thread) and the UI (main thread).
// Pure module: no DOM, no AudioWorklet globals.

export const NUM_BANDS = 8;
export const FREQ_MIN = 10;
export const FREQ_MAX = 20000;

/** Same band types as the Split EQ plugin: Bell, Low Shelf, High Shelf, Low Cut, High Cut, Notch. */
export const enum BandType { Bell = 0, LowShelf = 1, HighShelf = 2, LowCut = 3, HighCut = 4, Notch = 5 }
export const BAND_TYPE_NAMES = ['Bell', 'Low Shelf', 'High Shelf', 'Low Cut', 'High Cut', 'Notch'] as const;
/** Cut slopes in dB/oct (1..4 cascaded Butterworth biquads) - same list idea as the plugin's slope menu. */
export const SLOPES_DB = [12, 24, 36, 48] as const;

export interface SpectralDynParams {
  on: boolean;
  /** 0 = compress (downward), 1 = expand (downward expander) */
  mode: 0 | 1;
  threshold: number; // dB (display level, 0 dBFS = 0)
  ratio: number;     // 1..20
  range: number;     // max |gain change| in dB (1..30)
  attack: number;    // ms
  release: number;   // ms
}

export interface BandParams {
  on: boolean;
  type: BandType;
  freq: number;  // Hz
  q: number;     // 0.1 .. 30 (cuts: unused, slope used)
  gain: number;  // dB (Bell / shelves)
  slope: number; // index into SLOPES_DB (cuts)
  sd: SpectralDynParams;
}

export const defaultSd = (): SpectralDynParams => ({ on: false, mode: 0, threshold: -40, ratio: 3, range: 12, attack: 10, release: 120 });
export const defaultBand = (i: number): BandParams => ({
  on: false, type: BandType.Bell, freq: [60, 150, 400, 1000, 2500, 5000, 9000, 14000][i % 8], q: 1, gain: 0, slope: 1, sd: defaultSd(),
});
export const defaultBands = (): BandParams[] => Array.from({ length: NUM_BANDS }, (_, i) => defaultBand(i));

// ---------------------------------------------------------------------------------------------
// Lock-free SPSC float ring (SharedArrayBuffer): producer = AudioWorklet, consumer = analysis thread (main).
// Counters are free-running int32 (wrap-safe because capacity is a power of two). No locks, no allocation.
// ---------------------------------------------------------------------------------------------
export const RING_CAPACITY = 1 << 15; // 32768 samples per tap (~0.68 s @ 48 kHz)
export const NUM_TAPS = 3;            // 0 = Pre-EQ, 1 = Post-EQ, 2 = Sidechain / reference
export const SHARED_BYTES = NUM_TAPS * 2 * 4 + NUM_TAPS * RING_CAPACITY * 4;

export class SpscRing {
  constructor(private readonly head: Int32Array, private readonly slot: number, private readonly data: Float32Array) {}
  /** Producer side. Returns the number of samples actually written (drops on overflow, never blocks). */
  write(src: Float32Array, n = src.length): number {
    const w = Atomics.load(this.head, this.slot * 2), r = Atomics.load(this.head, this.slot * 2 + 1);
    const free = RING_CAPACITY - ((w - r) | 0);
    const m = Math.min(n, free);
    for (let i = 0; i < m; i++) this.data[(w + i) & (RING_CAPACITY - 1)] = src[i];
    Atomics.store(this.head, this.slot * 2, (w + m) | 0);
    return m;
  }
  available(): number { return (Atomics.load(this.head, this.slot * 2) - Atomics.load(this.head, this.slot * 2 + 1)) | 0; }
  /** Consumer side. Copies up to dst.length samples. */
  read(dst: Float32Array, max = dst.length): number {
    const w = Atomics.load(this.head, this.slot * 2), r = Atomics.load(this.head, this.slot * 2 + 1);
    const m = Math.min(max, (w - r) | 0);
    for (let i = 0; i < m; i++) dst[i] = this.data[(r + i) & (RING_CAPACITY - 1)];
    Atomics.store(this.head, this.slot * 2 + 1, (r + m) | 0);
    return m;
  }
}

export function createSharedRings(): { sab: SharedArrayBuffer } {
  return { sab: new SharedArrayBuffer(SHARED_BYTES) };
}
export function ringsFromBuffer(sab: SharedArrayBuffer): SpscRing[] {
  const head = new Int32Array(sab, 0, NUM_TAPS * 2);
  const rings: SpscRing[] = [];
  for (let t = 0; t < NUM_TAPS; t++) rings.push(new SpscRing(head, t, new Float32Array(sab, NUM_TAPS * 2 * 4 + t * RING_CAPACITY * 4, RING_CAPACITY)));
  return rings;
}

// Messages worklet <-> main
export type ToWorklet =
  | { type: 'init'; sab: SharedArrayBuffer | null }
  | { type: 'bands'; bands: BandParams[] }
  | { type: 'bypass'; value: boolean };
export type FromWorklet =
  | { type: 'taps'; pre: Float32Array; post: Float32Array; side: Float32Array }   // fallback (no SharedArrayBuffer): zero-copy transfer
  | { type: 'gr'; band: number; gr: Float32Array }                                  // per-FFT-bin gain change of a spectral band (dB)
  | { type: 'latency'; samples: number };
