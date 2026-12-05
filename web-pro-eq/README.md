# web-pro-eq — Analyzer lab (TypeScript · WebGL2 · AudioWorklet)

Standalone browser build of the Split EQ analyzer/EQ engine (Pro Studio theme). Does not touch the plugin or the single-file UI preview.

    npm i -D typescript   # only dev dependency
    npm run build         # tsc -> dist/
    npm test              # 18 numeric DSP tests (node)
    npm start             # http://localhost:5173 with COOP/COEP (SharedArrayBuffer)

* `src/dsp/fft.ts` – FFT, windows (Hann / Blackman-Harris, coherent gain), analyzer with ballistics + tilt, peak picking (prominence, −3 dB width → Q), collision, EQ Match.
* `src/dsp/eq-worklet.ts` – `eq-processor`: RBJ biquads (parameter smoothing), STFT Spectral Dynamics (N=2048, 75 % OLA, latency = 2048 samples, reported to the UI), taps via SPSC ring or MessagePort fallback.
* `src/renderer/webgl-spectrum.ts` – GLSL ES 3.00 renderer (dynamic VBOs, `bufferSubData`) + Canvas2D CPU fallback (`?cpu=1` forces it).
* `src/ui/eq-controller.ts`, `src/App.tsx` – interaction, Spectrum Grab, EQ Match, interface.

Without cross-origin isolation (no COOP/COEP) the page automatically uses batched ArrayBuffer transfers over the MessagePort instead of the SharedArrayBuffer ring.
