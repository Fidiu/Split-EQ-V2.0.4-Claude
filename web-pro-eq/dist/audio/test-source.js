export function pinkNoiseBuffer(ctx, seconds = 6) {
    const n = Math.floor(ctx.sampleRate * seconds), buf = ctx.createBuffer(2, n, ctx.sampleRate);
    for (let ch = 0; ch < 2; ch++) { // Paul Kellet's economy pink filter, -3 dB/oct
        const d = buf.getChannelData(ch);
        let b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0;
        for (let i = 0; i < n; i++) {
            const w = Math.random() * 2 - 1;
            b0 = 0.99886 * b0 + w * 0.0555179;
            b1 = 0.99332 * b1 + w * 0.0750759;
            b2 = 0.96900 * b2 + w * 0.1538520;
            b3 = 0.86650 * b3 + w * 0.3104856;
            b4 = 0.55000 * b4 + w * 0.5329522;
            b5 = -0.7616 * b5 - w * 0.0168980;
            d[i] = (b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362) * 0.11;
            b6 = w * 0.115926;
        }
    }
    return buf;
}
const midi = (m) => 440 * Math.pow(2, (m - 69) / 12);
export function createSource(ctx, kind, opts = {}) {
    const out = ctx.createGain();
    out.gain.value = 0.5;
    const nodes = [out];
    const timers = [];
    let side = null;
    const stopAll = () => { timers.forEach(t => clearInterval(t)); nodes.forEach(n => { try {
        n.stop?.();
    }
    catch { /* not started */ } try {
        n.disconnect();
    }
    catch { /* ok */ } }); };
    if (kind === 'pink') {
        const s = ctx.createBufferSource();
        s.buffer = pinkNoiseBuffer(ctx);
        s.loop = true;
        s.connect(out);
        s.start();
        nodes.push(s);
        out.gain.value = 0.35;
    }
    else if (kind === 'file' && opts.file) {
        const s = ctx.createBufferSource();
        s.buffer = opts.file;
        s.loop = true;
        s.connect(out);
        s.start();
        nodes.push(s);
    }
    else if (kind === 'mic' && opts.stream) {
        const s = ctx.createMediaStreamSource(opts.stream);
        s.connect(out);
        nodes.push(s);
    }
    else if (kind === 'synth') {
        const chords = [[57, 60, 64, 67], [53, 57, 60, 64], [55, 59, 62, 65], [52, 55, 59, 64]];
        let step = 0, nextT = ctx.currentTime + 0.05;
        const play = (t) => {
            const ch = chords[step++ % chords.length], dur = 1.9;
            for (const m of ch)
                for (const det of [-7, 0, 7]) {
                    const o = ctx.createOscillator(), g = ctx.createGain(), f = ctx.createBiquadFilter();
                    o.type = 'sawtooth';
                    o.frequency.value = midi(m);
                    o.detune.value = det;
                    f.type = 'lowpass';
                    f.Q.value = 2;
                    f.frequency.setValueAtTime(600, t);
                    f.frequency.exponentialRampToValueAtTime(4500, t + 0.6);
                    f.frequency.exponentialRampToValueAtTime(900, t + dur);
                    g.gain.setValueAtTime(0.0001, t);
                    g.gain.linearRampToValueAtTime(0.06, t + 0.04);
                    g.gain.exponentialRampToValueAtTime(0.0001, t + dur + 0.3);
                    o.connect(f).connect(g).connect(out);
                    o.start(t);
                    o.stop(t + dur + 0.35);
                }
        };
        timers.push(window.setInterval(() => { while (nextT < ctx.currentTime + 0.4) {
            play(nextT);
            nextT += 2;
        } }, 100));
    }
    else if (kind === 'kickbass') {
        side = ctx.createGain();
        side.gain.value = 0.6;
        const bpm = 110, beat = 60 / bpm;
        let n = 0, nextT = ctx.currentTime + 0.05;
        const bassNotes = [33, 33, 36, 31]; // A1 A1 C2 G1
        const kick = (t) => {
            const o = ctx.createOscillator(), g = ctx.createGain();
            o.type = 'sine';
            o.frequency.setValueAtTime(150, t);
            o.frequency.exponentialRampToValueAtTime(42, t + 0.12);
            g.gain.setValueAtTime(0.9, t);
            g.gain.exponentialRampToValueAtTime(0.001, t + 0.45);
            o.connect(g);
            g.connect(out);
            g.connect(side);
            o.start(t);
            o.stop(t + 0.5);
        };
        const bass = (t, m, len) => {
            const o = ctx.createOscillator(), g = ctx.createGain(), f = ctx.createBiquadFilter();
            o.type = 'sawtooth';
            o.frequency.value = midi(m);
            f.type = 'lowpass';
            f.frequency.value = 420;
            g.gain.setValueAtTime(0.0001, t);
            g.gain.linearRampToValueAtTime(0.32, t + 0.01);
            g.gain.exponentialRampToValueAtTime(0.0001, t + len);
            o.connect(f).connect(g).connect(out);
            o.start(t);
            o.stop(t + len + 0.05);
        };
        timers.push(window.setInterval(() => {
            while (nextT < ctx.currentTime + 0.4) {
                if (n % 2 === 0)
                    kick(nextT);
                bass(nextT + (n % 2 ? 0 : beat * 0.5), bassNotes[(n >> 1) % 4], beat * 0.45);
                nextT += beat;
                n++;
            }
        }, 80));
    }
    return { main: out, side, stop: stopAll };
}
export async function loadAudioFile(ctx, f) { return ctx.decodeAudioData(await f.arrayBuffer()); }
export const requestMic = () => navigator.mediaDevices.getUserMedia({ audio: { echoCancellation: false, noiseSuppression: false, autoGainControl: false } });
