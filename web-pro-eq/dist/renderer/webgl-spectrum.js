const VS = `#version 300 es
layout(location=0) in vec4 a;           // x01, y01, t (gradient 0 top .. 1 bottom), alpha
uniform vec2 uInv;                      // unused scale slot (kept for clarity)
out float vT; out float vA;
void main(){ vT=a.z; vA=a.w; gl_Position=vec4(a.x*2.0-1.0, 1.0-a.y*2.0, 0.0, 1.0); }`;
const FS = `#version 300 es
precision highp float;
in float vT; in float vA;
uniform vec4 uC0; uniform vec4 uC1;
out vec4 o;
void main(){ vec4 c=mix(uC0,uC1,clamp(vT,0.0,1.0)); float a=c.a*vA; o=vec4(c.rgb*a, a); }`;
export class SpectrumRenderer {
    canvas;
    kind = 'webgl2';
    gl;
    prog;
    vao;
    uC0;
    uC1;
    layers = new Map();
    width = 1;
    height = 1;
    dpr = 1;
    cols;
    lineTmp;
    constructor(canvas, cols = 512) {
        this.canvas = canvas;
        const gl = canvas.getContext('webgl2', { antialias: true, alpha: true, premultipliedAlpha: true });
        if (!gl)
            throw new Error('WebGL2 unavailable');
        this.gl = gl;
        this.cols = cols;
        this.lineTmp = new Float32Array(cols * 2 * 4);
        const sh = (t, s) => { const o = gl.createShader(t); gl.shaderSource(o, s); gl.compileShader(o); if (!gl.getShaderParameter(o, gl.COMPILE_STATUS))
            throw new Error(gl.getShaderInfoLog(o) || 'shader'); return o; };
        this.prog = gl.createProgram();
        gl.attachShader(this.prog, sh(gl.VERTEX_SHADER, VS));
        gl.attachShader(this.prog, sh(gl.FRAGMENT_SHADER, FS));
        gl.linkProgram(this.prog);
        if (!gl.getProgramParameter(this.prog, gl.LINK_STATUS))
            throw new Error(gl.getProgramInfoLog(this.prog) || 'link');
        this.uC0 = gl.getUniformLocation(this.prog, 'uC0');
        this.uC1 = gl.getUniformLocation(this.prog, 'uC1');
        this.vao = gl.createVertexArray();
        gl.bindVertexArray(this.vao);
        gl.enable(gl.BLEND);
        gl.blendFunc(gl.ONE, gl.ONE_MINUS_SRC_ALPHA);
    }
    layer(id, verts) {
        let l = this.layers.get(id);
        if (!l || l.data.length < verts * 4) {
            const gl = this.gl;
            const data = new Float32Array(verts * 4);
            const vbo = l?.vbo ?? gl.createBuffer();
            gl.bindBuffer(gl.ARRAY_BUFFER, vbo);
            gl.bufferData(gl.ARRAY_BUFFER, data.byteLength, gl.DYNAMIC_DRAW);
            l = { vbo, data, count: 0 };
            this.layers.set(id, l);
        }
        return l;
    }
    resize(cssW, cssH, dpr) {
        this.dpr = dpr;
        this.width = cssW;
        this.height = cssH;
        this.canvas.width = Math.max(1, Math.round(cssW * dpr));
        this.canvas.height = Math.max(1, Math.round(cssH * dpr));
        this.gl.viewport(0, 0, this.canvas.width, this.canvas.height);
    }
    begin() { const gl = this.gl; gl.bindVertexArray(this.vao); gl.useProgram(this.prog); gl.clearColor(0, 0, 0, 0); gl.clear(gl.COLOR_BUFFER_BIT); }
    flush(l, verts, mode, c0, c1) {
        const gl = this.gl;
        gl.bindBuffer(gl.ARRAY_BUFFER, l.vbo);
        gl.bufferSubData(gl.ARRAY_BUFFER, 0, l.data, 0, verts * 4);
        gl.enableVertexAttribArray(0);
        gl.vertexAttribPointer(0, 4, gl.FLOAT, false, 16, 0);
        gl.uniform4fv(this.uC0, c0);
        gl.uniform4fv(this.uC1, c1);
        gl.drawArrays(mode, 0, verts);
    }
    /** Filled area between curve y[i] and `base` (default bottom = 1). Optional per-column alpha (collision intensity). */
    fill(id, y, c0, c1, base = 1, alpha, x) {
        const n = y.length, l = this.layer(id, n * 2), d = l.data;
        for (let i = 0; i < n; i++) {
            const xx = x ? x[i] : i / (n - 1), a = alpha ? alpha[i] : 1;
            d[i * 8] = xx;
            d[i * 8 + 1] = Math.min(y[i], base);
            d[i * 8 + 2] = 0;
            d[i * 8 + 3] = a;
            d[i * 8 + 4] = xx;
            d[i * 8 + 5] = base;
            d[i * 8 + 6] = 1;
            d[i * 8 + 7] = a;
        }
        this.flush(l, n * 2, this.gl.TRIANGLE_STRIP, c0, c1);
    }
    /** Constant-thickness polyline (thickness in CSS px). */
    line(id, y, color, widthPx = 1.5, x) {
        const n = y.length, l = this.layer(id, n * 2), d = l.data, W = this.width, H = this.height, h = widthPx / 2;
        for (let i = 0; i < n; i++) {
            const i0 = Math.max(0, i - 1), i1 = Math.min(n - 1, i + 1);
            const x0 = (x ? x[i0] : i0 / (n - 1)) * W, x1 = (x ? x[i1] : i1 / (n - 1)) * W, y0 = y[i0] * H, y1 = y[i1] * H;
            let dx = x1 - x0, dy = y1 - y0;
            const len = Math.hypot(dx, dy) || 1;
            dx /= len;
            dy /= len;
            const nx = -dy * h / W, ny = dx * h / H, xx = x ? x[i] : i / (n - 1);
            d[i * 8] = xx + nx;
            d[i * 8 + 1] = y[i] + ny;
            d[i * 8 + 2] = 0.5;
            d[i * 8 + 3] = 1;
            d[i * 8 + 4] = xx - nx;
            d[i * 8 + 5] = y[i] - ny;
            d[i * 8 + 6] = 0.5;
            d[i * 8 + 7] = 1;
        }
        this.flush(l, n * 2, this.gl.TRIANGLE_STRIP, color, color);
    }
    /** Axis-aligned lines (grid): list of x01 (vertical) or y01 (horizontal) positions, 1 px wide. */
    grid(id, xs, ys, color, widthPx = 1) {
        const l = this.layer(id, (xs.length + ys.length) * 6), d = l.data;
        let v = 0;
        const quad = (x0, y0, x1, y1) => {
            const p = [[x0, y0], [x1, y0], [x0, y1], [x1, y0], [x1, y1], [x0, y1]];
            for (const q of p) {
                d[v * 4] = q[0];
                d[v * 4 + 1] = q[1];
                d[v * 4 + 2] = 0.5;
                d[v * 4 + 3] = 1;
                v++;
            }
        };
        const hx = (widthPx / 2) / this.width, hy = (widthPx / 2) / this.height;
        for (const x of xs)
            quad(x - hx, 0, x + hx, 1);
        for (const y of ys)
            quad(0, y - hy, 1, y + hy);
        this.flush(l, v, this.gl.TRIANGLES, color, color);
    }
    /** Solid vertical band (e.g. highlighted band range). */
    rect(id, x0, y0, x1, y1, color) {
        const l = this.layer(id, 6), d = l.data, p = [[x0, y0], [x1, y0], [x0, y1], [x1, y0], [x1, y1], [x0, y1]];
        p.forEach((q, i) => { d[i * 4] = q[0]; d[i * 4 + 1] = q[1]; d[i * 4 + 2] = 0.5; d[i * 4 + 3] = 1; });
        this.flush(l, 6, this.gl.TRIANGLES, color, color);
    }
    dispose() { for (const l of this.layers.values())
        this.gl.deleteBuffer(l.vbo); this.layers.clear(); this.gl.deleteProgram(this.prog); }
}
/** CPU fallback with the same interface (used when WebGL2 is unavailable). */
export class Canvas2DRenderer {
    canvas;
    kind = 'canvas2d';
    width = 1;
    height = 1;
    ctx;
    dpr = 1;
    constructor(canvas) {
        this.canvas = canvas;
        const c = canvas.getContext('2d');
        if (!c)
            throw new Error('Canvas 2D unavailable');
        this.ctx = c;
    }
    css = (c, m = 1) => `rgba(${(c[0] * 255) | 0},${(c[1] * 255) | 0},${(c[2] * 255) | 0},${c[3] * m})`;
    resize(w, h, dpr) { this.width = w; this.height = h; this.dpr = dpr; this.canvas.width = Math.round(w * dpr); this.canvas.height = Math.round(h * dpr); }
    begin() { this.ctx.setTransform(this.dpr, 0, 0, this.dpr, 0, 0); this.ctx.clearRect(0, 0, this.width, this.height); }
    fill(_id, y, c0, c1, base = 1, alpha) {
        const n = y.length, W = this.width, H = this.height, c = this.ctx;
        let top = 1;
        for (let i = 0; i < n; i++)
            top = Math.min(top, y[i]);
        const g = c.createLinearGradient(0, top * H, 0, base * H);
        g.addColorStop(0, this.css(c0));
        g.addColorStop(1, this.css(c1));
        c.fillStyle = g;
        c.beginPath();
        c.moveTo(0, base * H);
        for (let i = 0; i < n; i++)
            c.lineTo((i / (n - 1)) * W, Math.min(y[i], base) * H);
        c.lineTo(W, base * H);
        c.closePath();
        if (alpha) {
            let m = 0;
            for (let i = 0; i < n; i++)
                m = Math.max(m, alpha[i]);
            c.globalAlpha = Math.min(1, m);
        }
        c.fill();
        c.globalAlpha = 1;
    }
    line(_id, y, color, w = 1.5) {
        const n = y.length, c = this.ctx;
        c.strokeStyle = this.css(color);
        c.lineWidth = w;
        c.lineJoin = 'round';
        c.beginPath();
        for (let i = 0; i < n; i++) {
            const px = (i / (n - 1)) * this.width, py = y[i] * this.height;
            i ? c.lineTo(px, py) : c.moveTo(px, py);
        }
        c.stroke();
    }
    grid(_id, xs, ys, color, w = 1) {
        const c = this.ctx;
        c.fillStyle = this.css(color);
        for (const x of xs)
            c.fillRect(x * this.width - w / 2, 0, w, this.height);
        for (const y of ys)
            c.fillRect(0, y * this.height - w / 2, this.width, w);
    }
    rect(_id, x0, y0, x1, y1, color) { this.ctx.fillStyle = this.css(color); this.ctx.fillRect(x0 * this.width, y0 * this.height, (x1 - x0) * this.width, (y1 - y0) * this.height); }
    dispose() { }
}
export function createRenderer(canvas, force2d = false) {
    if (!force2d) {
        try {
            return new SpectrumRenderer(canvas);
        }
        catch { /* fall through to CPU */ }
    }
    return new Canvas2DRenderer(canvas);
}
