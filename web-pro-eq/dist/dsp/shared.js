// Shared constants / types used by the AudioWorklet (audio thread) and the UI (main thread).
// Pure module: no DOM, no AudioWorklet globals.
export const NUM_BANDS = 8;
export const FREQ_MIN = 10;
export const FREQ_MAX = 20000;
export const BAND_TYPE_NAMES = ['Bell', 'Low Shelf', 'High Shelf', 'Low Cut', 'High Cut', 'Notch'];
/** Cut slopes in dB/oct (1..4 cascaded Butterworth biquads) - same list idea as the plugin's slope menu. */
export const SLOPES_DB = [12, 24, 36, 48];
export const defaultSd = () => ({ on: false, mode: 0, threshold: -40, ratio: 3, range: 12, attack: 10, release: 120 });
export const defaultBand = (i) => ({
    on: false, type: 0 /* BandType.Bell */, freq: [60, 150, 400, 1000, 2500, 5000, 9000, 14000][i % 8], q: 1, gain: 0, slope: 1, sd: defaultSd(),
});
export const defaultBands = () => Array.from({ length: NUM_BANDS }, (_, i) => defaultBand(i));
// ---------------------------------------------------------------------------------------------
// Lock-free SPSC float ring (SharedArrayBuffer): producer = AudioWorklet, consumer = analysis thread (main).
// Counters are free-running int32 (wrap-safe because capacity is a power of two). No locks, no allocation.
// ---------------------------------------------------------------------------------------------
export const RING_CAPACITY = 1 << 15; // 32768 samples per tap (~0.68 s @ 48 kHz)
export const NUM_TAPS = 3; // 0 = Pre-EQ, 1 = Post-EQ, 2 = Sidechain / reference
export const SHARED_BYTES = NUM_TAPS * 2 * 4 + NUM_TAPS * RING_CAPACITY * 4;
export class SpscRing {
    head;
    slot;
    data;
    constructor(head, slot, data) {
        this.head = head;
        this.slot = slot;
        this.data = data;
    }
    /** Producer side. Returns the number of samples actually written (drops on overflow, never blocks). */
    write(src, n = src.length) {
        const w = Atomics.load(this.head, this.slot * 2), r = Atomics.load(this.head, this.slot * 2 + 1);
        const free = RING_CAPACITY - ((w - r) | 0);
        const m = Math.min(n, free);
        for (let i = 0; i < m; i++)
            this.data[(w + i) & (RING_CAPACITY - 1)] = src[i];
        Atomics.store(this.head, this.slot * 2, (w + m) | 0);
        return m;
    }
    available() { return (Atomics.load(this.head, this.slot * 2) - Atomics.load(this.head, this.slot * 2 + 1)) | 0; }
    /** Consumer side. Copies up to dst.length samples. */
    read(dst, max = dst.length) {
        const w = Atomics.load(this.head, this.slot * 2), r = Atomics.load(this.head, this.slot * 2 + 1);
        const m = Math.min(max, (w - r) | 0);
        for (let i = 0; i < m; i++)
            dst[i] = this.data[(r + i) & (RING_CAPACITY - 1)];
        Atomics.store(this.head, this.slot * 2 + 1, (r + m) | 0);
        return m;
    }
}
export function createSharedRings() {
    return { sab: new SharedArrayBuffer(SHARED_BYTES) };
}
export function ringsFromBuffer(sab) {
    const head = new Int32Array(sab, 0, NUM_TAPS * 2);
    const rings = [];
    for (let t = 0; t < NUM_TAPS; t++)
        rings.push(new SpscRing(head, t, new Float32Array(sab, NUM_TAPS * 2 * 4 + t * RING_CAPACITY * 4, RING_CAPACITY)));
    return rings;
}
