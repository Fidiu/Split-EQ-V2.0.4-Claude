// RBJ biquad design + exact magnitude response. Pure functions shared by the worklet (processing) and the UI (curves, EQ Match).
import { SLOPES_DB } from './shared.js';
/** Butterworth pole-pair Q values for an even order N (N/2 biquads). */
export function butterworthQs(order) {
    const qs = [];
    for (let k = 1; k <= order / 2; k++)
        qs.push(1 / (2 * Math.cos(((2 * k - 1) * Math.PI) / (2 * order))));
    return qs;
}
export function designStage(type, f, q, gainDb, sr) {
    const w0 = (2 * Math.PI * Math.min(f, sr * 0.499)) / sr, cs = Math.cos(w0), sn = Math.sin(w0);
    const alpha = sn / (2 * Math.max(q, 0.01)), A = Math.pow(10, gainDb / 40);
    let b0 = 1, b1 = 0, b2 = 0, a0 = 1, a1 = 0, a2 = 0;
    switch (type) {
        case 0 /* BandType.Bell */:
            b0 = 1 + alpha * A;
            b1 = -2 * cs;
            b2 = 1 - alpha * A;
            a0 = 1 + alpha / A;
            a1 = -2 * cs;
            a2 = 1 - alpha / A;
            break;
        case 1 /* BandType.LowShelf */: {
            const s = 2 * Math.sqrt(A) * alpha;
            b0 = A * ((A + 1) - (A - 1) * cs + s);
            b1 = 2 * A * ((A - 1) - (A + 1) * cs);
            b2 = A * ((A + 1) - (A - 1) * cs - s);
            a0 = (A + 1) + (A - 1) * cs + s;
            a1 = -2 * ((A - 1) + (A + 1) * cs);
            a2 = (A + 1) + (A - 1) * cs - s;
            break;
        }
        case 2 /* BandType.HighShelf */: {
            const s = 2 * Math.sqrt(A) * alpha;
            b0 = A * ((A + 1) + (A - 1) * cs + s);
            b1 = -2 * A * ((A - 1) + (A + 1) * cs);
            b2 = A * ((A + 1) + (A - 1) * cs - s);
            a0 = (A + 1) - (A - 1) * cs + s;
            a1 = 2 * ((A - 1) - (A + 1) * cs);
            a2 = (A + 1) - (A - 1) * cs - s;
            break;
        }
        case 5 /* BandType.Notch */:
            b0 = 1;
            b1 = -2 * cs;
            b2 = 1;
            a0 = 1 + alpha;
            a1 = -2 * cs;
            a2 = 1 - alpha;
            break;
        case 'hp':
        case 3 /* BandType.LowCut */:
            b0 = (1 + cs) / 2;
            b1 = -(1 + cs);
            b2 = (1 + cs) / 2;
            a0 = 1 + alpha;
            a1 = -2 * cs;
            a2 = 1 - alpha;
            break;
        case 'lp':
        case 4 /* BandType.HighCut */:
            b0 = (1 - cs) / 2;
            b1 = 1 - cs;
            b2 = (1 - cs) / 2;
            a0 = 1 + alpha;
            a1 = -2 * cs;
            a2 = 1 - alpha;
            break;
    }
    return { b0: b0 / a0, b1: b1 / a0, b2: b2 / a0, a1: a1 / a0, a2: a2 / a0 };
}
/** Full cascade for a band (1 stage, or 1..4 Butterworth stages for cuts). */
export function designBand(b, sr) {
    if (b.type === 3 /* BandType.LowCut */ || b.type === 4 /* BandType.HighCut */) {
        const order = SLOPES_DB[Math.max(0, Math.min(3, b.slope))] / 6; // 12 dB/oct = order 2 ...
        return butterworthQs(order).map(q => designStage(b.type, b.freq, q, 0, sr));
    }
    const g = b.type === 5 /* BandType.Notch */ ? 0 : b.gain;
    return [designStage(b.type, b.freq, b.q, g, sr)];
}
export function stageMagDb(c, f, sr) {
    const w = (2 * Math.PI * f) / sr, cw = Math.cos(w), sw = Math.sin(w), c2 = Math.cos(2 * w), s2 = Math.sin(2 * w);
    const nr = c.b0 + c.b1 * cw + c.b2 * c2, ni = -(c.b1 * sw + c.b2 * s2);
    const dr = 1 + c.a1 * cw + c.a2 * c2, di = -(c.a1 * sw + c.a2 * s2);
    return 10 * Math.log10((nr * nr + ni * ni) / (dr * dr + di * di + 1e-30) + 1e-30);
}
export function bandMagDb(b, f, sr) {
    let s = 0;
    for (const c of designBand(b, sr))
        s += stageMagDb(c, f, sr);
    return s;
}
/** Bell bandwidth (octaves) <-> Q */
export const qFromBandwidth = (oct) => 1 / (2 * Math.sinh((Math.LN2 / 2) * oct));
export const bandwidthFromQ = (q) => (2 / Math.LN2) * Math.asinh(1 / (2 * q));
