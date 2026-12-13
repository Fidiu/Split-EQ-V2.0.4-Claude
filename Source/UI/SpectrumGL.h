#pragma once
// GPU spectrum layer. A juce::OpenGLRenderer draws the plot background and the three analyzer curves
// (Transient, Tonal, Post-EQ) directly with OpenGL; the JUCE components paint transparent overlays above it.
// The CPU therefore only produces ~700 floats per curve per frame and stays free for audio processing.
#include <juce_opengl/juce_opengl.h>
#include <vector>
#include <cmath>
#include <algorithm>

namespace fidiu::ui {

struct GLLayer {
    juce::Colour colour;
    float fillAlpha = 0.0f, lineAlpha = 1.0f, lineWidth = 1.2f;
    float fillBottomMul = 1.0f, gradTop = 0.0f;   // vertical fill gradient: alpha x1 at gradTop -> x fillBottomMul at baseline
    std::vector<juce::Point<float>> pts;   // root (design-space) coordinates, left -> right
    float baseline = 0.0f;                 // y of the fill baseline
};

struct GLScene {
    juce::SpinLock lock;
    bool valid = false;
    juce::Rectangle<float> plot;           // root coordinates
    juce::Rectangle<float> bg;             // area the background is painted on (plot + the strip above it + the meter column); empty = the plot only
    juce::Colour page, bg0, bg1, bg2;      // background gradient stops (centre -> edge); radial if radial==true
    bool radial = true;
    float rootScale = 1.0f;                // root -> editor-local scale
    int editorW = 1, editorH = 1;          // editor size in logical px
    std::vector<GLLayer> layers;
};

class SpectrumGL : public juce::OpenGLRenderer {
public:
    SpectrumGL(GLScene& s, juce::OpenGLContext& c) : scene(s), ctx(c) {}
    std::atomic<double> lastFrameMs{ 0.0 };
    std::atomic<bool> failed{ false };
    std::atomic<bool> shuttingDown{ false };   // set by the editor destructor before the context is detached
    std::atomic<bool> sceneOn{ true };         // false (CPU mode): the context stays attached (no flicker when switching) but only clears the page colour
    std::atomic<bool> visible{ false };        // written by the editor timer (message thread): editor showing, has a peer and a non-empty size. The GL thread never asks a Component.

    void newOpenGLContextCreated() override {
        using namespace juce::gl;
        const char* vs = "attribute vec2 p; uniform vec2 r; varying vec2 v; void main(){ v = p; gl_Position = vec4(p.x / r.x * 2.0 - 1.0, 1.0 - p.y / r.y * 2.0, 0.0, 1.0); }";
        const char* fsFlat = "uniform vec4 c; uniform vec3 gr; varying vec2 v; void main(){ float t = clamp((v.y - gr.x) / max(1.0, gr.y - gr.x), 0.0, 1.0); gl_FragColor = c * mix(1.0, gr.z, t); }";
        const char* fsGrad = "uniform vec2 ctr; uniform vec2 rad; uniform vec4 c0; uniform vec4 c1; uniform vec4 c2; varying vec2 v;"
                             "void main(){ float t = length((v - ctr) / rad); vec4 col = t < 0.52 ? mix(c0, c1, t / 0.52) : mix(c1, c2, min(1.0, (t - 0.52) / 0.48)); gl_FragColor = col; }";
        // anti-aliased line: a triangle strip along the polyline, every vertex carries its signed distance from the centre line; the fragment shader fades the edge with smoothstep
        const char* vsAA = "attribute vec2 p; attribute float e; uniform vec2 r; varying float ve; void main(){ ve = e; gl_Position = vec4(p.x / r.x * 2.0 - 1.0, 1.0 - p.y / r.y * 2.0, 0.0, 1.0); }";
        const char* fsAA = "uniform vec4 c; uniform float hw; varying float ve; void main(){ float a = 1.0 - smoothstep(hw - 0.55, hw + 0.7, abs(ve)); gl_FragColor = c * a; }";
        aa = std::make_unique<juce::OpenGLShaderProgram>(ctx);
        if (!(aa->addVertexShader(juce::OpenGLHelpers::translateVertexShaderToV3(vsAA)) && aa->addFragmentShader(juce::OpenGLHelpers::translateFragmentShaderToV3(fsAA)) && aa->link())) aa.reset();   // optional: without it the plain quads are used
        flat = std::make_unique<juce::OpenGLShaderProgram>(ctx);
        grad = std::make_unique<juce::OpenGLShaderProgram>(ctx);
        bool ok = flat->addVertexShader(juce::OpenGLHelpers::translateVertexShaderToV3(vs))
               && flat->addFragmentShader(juce::OpenGLHelpers::translateFragmentShaderToV3(fsFlat)) && flat->link();
        ok = ok && grad->addVertexShader(juce::OpenGLHelpers::translateVertexShaderToV3(vs))
               && grad->addFragmentShader(juce::OpenGLHelpers::translateFragmentShaderToV3(fsGrad)) && grad->link();
        vbo = 0; vao = 0;
        glGenBuffers(1, &vbo);
        if (vbo == 0) ok = false;                                              // no buffer object -> never draw
        if (ok && glGenVertexArrays != nullptr) glGenVertexArrays(1, &vao);
        if (!ok) { flat.reset(); grad.reset(); }                               // compile / link failure: release and let the editor fall back to CPU
        failed.store(!ok);
    }

    void openGLContextClosing() override {
        using namespace juce::gl;
        flat.reset(); grad.reset(); aa.reset();
        if (vbo) { glDeleteBuffers(1, &vbo); vbo = 0; }
        if (vao && glDeleteVertexArrays != nullptr) { glDeleteVertexArrays(1, &vao); vao = 0; }
    }

    void renderOpenGL() override {
        using namespace juce::gl;
        // strict frame guard: only atomics + the already-copied scene are read here; no Component / Font / MouseInputSource is touched on the GL thread
        if (shuttingDown.load(std::memory_order_acquire) || !visible.load(std::memory_order_acquire) || failed.load() || !flat || !grad || vbo == 0) return;

        std::vector<GLLayer> layers; juce::Rectangle<float> plot, bgR; juce::Colour page, c0, c1, c2; bool radial = true, valid = false; float rs = 1.0f; int eh = 1, ew = 1;
        {
            const juce::SpinLock::ScopedLockType sl(scene.lock);
            valid = scene.valid; plot = scene.plot; bgR = scene.bg.isEmpty() ? scene.plot : scene.bg; page = scene.page; c0 = scene.bg0; c1 = scene.bg1; c2 = scene.bg2; radial = scene.radial;
            rs = scene.rootScale; ew = scene.editorW; eh = scene.editorH; layers = scene.layers;
        }
        const float sc = juce::jmax(0.5f, (float) ctx.getRenderingScale());
        const float W = (float) ew * sc, H = (float) eh * sc;
        if (W < 2.0f || H < 2.0f || vbo == 0) return;                          // window not laid out yet / minimised

        glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glClearColor(page.getFloatRed(), page.getFloatGreen(), page.getFloatBlue(), 1.0f); glClear(GL_COLOR_BUFFER_BIT);
        lastFrameMs.store(juce::Time::getMillisecondCounterHiRes());
        if (!valid || !sceneOn.load(std::memory_order_acquire)) return;
        if (vao) glBindVertexArray(vao);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);

        const float k = rs * sc;                                   // root -> framebuffer px
        const float px = plot.getX() * k, py = plot.getY() * k, pw = plot.getWidth() * k, ph = plot.getHeight() * k;
        glEnable(GL_SCISSOR_TEST);
        const float bx = bgR.getX() * k, by = bgR.getY() * k, bw = bgR.getWidth() * k, bh = bgR.getHeight() * k;
        glScissor((GLint) std::max(0.0f, std::floor(bx)), (GLint) std::max(0.0f, std::floor(H - (by + bh))), (GLsizei) std::max(0.0f, std::ceil(bw)), (GLsizei) std::max(0.0f, std::ceil(bh)));

        // --- background (radial gradient like the preview's Pro Studio plot), carried on above the plot and under the meter column ---
        {
            const float q[12] = { bx, by, bx + bw, by, bx, by + bh, bx + bw, by, bx + bw, by + bh, bx, by + bh };
            grad->use();
            setU2(*grad, "r", W, H);
            if (radial) { setU2(*grad, "ctr", px + pw * 0.5f, py + ph * 1.05f); setU2(*grad, "rad", pw * 1.3f, ph * 1.0f); }
            else { setU2(*grad, "ctr", px, py); setU2(*grad, "rad", 1e9f, 1e9f); }
            setU4(*grad, "c0", c0); setU4(*grad, "c1", radial ? c1 : c0); setU4(*grad, "c2", radial ? c2 : c0);
            draw(*grad, q, 6, GL_TRIANGLES);
        }
        glScissor((GLint) std::max(0.0f, std::floor(px)), (GLint) std::max(0.0f, std::floor(H - (py + ph))), (GLsizei) std::max(0.0f, std::ceil(pw)), (GLsizei) std::max(0.0f, std::ceil(ph)));   // the curves stay clipped to the plot

        // --- spectra ---
        flat->use();
        setU2(*flat, "r", W, H);
        std::vector<float> v;
        for (const auto& L : layers) {
            const size_t n = L.pts.size(); if (n < 2) continue;
            bool finite = true; for (auto& q : L.pts) if (!std::isfinite(q.x) || !std::isfinite(q.y)) { finite = false; break; }
            if (!finite || !std::isfinite(L.baseline)) continue;                 // never feed NaN / inf to the driver
            v.clear(); v.reserve(n * 4);
            for (auto& p : L.pts) { v.push_back(p.x * k); v.push_back(p.y * k); v.push_back(p.x * k); v.push_back(L.baseline * k); }
            setU4(*flat, "c", L.colour, L.fillAlpha); setU3(*flat, "gr", L.gradTop * k, L.baseline * k, L.fillBottomMul);
            draw(*flat, v.data(), (int) n * 2, GL_TRIANGLE_STRIP);

            const float h = L.lineWidth * 0.5f * k;
            if (aa) {   // anti-aliased strip (soft 1.25 px edge), same smoothed points as the CPU outline
                const float w = h + 0.8f; std::vector<float> s; s.reserve(n * 6);
                for (size_t i = 0; i < n; ++i) {
                    const size_t a0 = i > 0 ? i - 1 : i, a1 = i + 1 < n ? i + 1 : i;
                    float dx = (L.pts[a1].x - L.pts[a0].x) * k, dy = (L.pts[a1].y - L.pts[a0].y) * k; const float len = std::max(1e-4f, std::sqrt(dx * dx + dy * dy)); dx /= len; dy /= len;
                    const float nx = -dy * w, ny = dx * w, x = L.pts[i].x * k, y = L.pts[i].y * k;
                    s.insert(s.end(), { x + nx, y + ny, w, x - nx, y - ny, -w });
                }
                aa->use(); setU2(*aa, "r", W, H); setU4(*aa, "c", L.colour, L.lineAlpha); { juce::OpenGLShaderProgram::Uniform u(*aa, "hw"); if (u.uniformID >= 0) u.set(h); }
                glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr) (s.size() * sizeof(float)), s.data(), GL_STREAM_DRAW);
                juce::OpenGLShaderProgram::Attribute ap(*aa, "p"), ae(*aa, "e");
                if (ap.attributeID >= 0 && ae.attributeID >= 0) {
                    glEnableVertexAttribArray((GLuint) ap.attributeID); glEnableVertexAttribArray((GLuint) ae.attributeID);
                    glVertexAttribPointer((GLuint) ap.attributeID, 2, GL_FLOAT, GL_FALSE, 3 * sizeof(float), nullptr);
                    glVertexAttribPointer((GLuint) ae.attributeID, 1, GL_FLOAT, GL_FALSE, 3 * sizeof(float), (const void*) (2 * sizeof(float)));
                    glDrawArrays(GL_TRIANGLE_STRIP, 0, (GLsizei) (n * 2));
                    glDisableVertexAttribArray((GLuint) ap.attributeID); glDisableVertexAttribArray((GLuint) ae.attributeID);
                }
                flat->use(); setU2(*flat, "r", W, H);
                continue;
            }
            v.clear(); v.reserve((n - 1) * 12);
            for (size_t i = 0; i + 1 < n; ++i) {
                const float x0 = L.pts[i].x * k, y0 = L.pts[i].y * k, x1 = L.pts[i + 1].x * k, y1 = L.pts[i + 1].y * k;
                const float dx = x1 - x0, dy = y1 - y0, len = std::max(1e-4f, std::sqrt(dx * dx + dy * dy)), nx = -dy / len * h, ny = dx / len * h;
                const float quad[12] = { x0 + nx, y0 + ny, x0 - nx, y0 - ny, x1 + nx, y1 + ny, x0 - nx, y0 - ny, x1 - nx, y1 - ny, x1 + nx, y1 + ny };
                v.insert(v.end(), quad, quad + 12);
            }
            setU4(*flat, "c", L.colour, L.lineAlpha); setU3(*flat, "gr", 0.0f, 1.0f, 1.0f);
            draw(*flat, v.data(), (int) (n - 1) * 6, GL_TRIANGLES);
        }
        glDisable(GL_SCISSOR_TEST);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        if (vao) glBindVertexArray(0);
        glUseProgram(0);
    }

private:
    GLScene& scene; juce::OpenGLContext& ctx;
    std::unique_ptr<juce::OpenGLShaderProgram> flat, grad, aa;
    GLuint vbo = 0, vao = 0;

    static void setU2(juce::OpenGLShaderProgram& p, const char* n, float a, float b) { juce::OpenGLShaderProgram::Uniform u(p, n); if (u.uniformID >= 0) u.set(a, b); }
    static void setU3(juce::OpenGLShaderProgram& p, const char* n, float a, float b, float c) { juce::OpenGLShaderProgram::Uniform u(p, n); if (u.uniformID >= 0) u.set(a, b, c); }
    static void setU4(juce::OpenGLShaderProgram& p, const char* n, juce::Colour c, float alpha = 1.0f) {
        juce::OpenGLShaderProgram::Uniform u(p, n);
        const float a = c.getFloatAlpha() * alpha;
        if (u.uniformID >= 0) u.set(c.getFloatRed() * a, c.getFloatGreen() * a, c.getFloatBlue() * a, a);   // premultiplied
    }
    void draw(juce::OpenGLShaderProgram& p, const float* verts, int count, GLenum mode) {
        using namespace juce::gl;
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr) ((size_t) count * 2 * sizeof(float)), verts, GL_STREAM_DRAW);
        juce::OpenGLShaderProgram::Attribute a(p, "p");
        if (a.attributeID < 0) return;
        glEnableVertexAttribArray((GLuint) a.attributeID);
        glVertexAttribPointer((GLuint) a.attributeID, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
        glDrawArrays(mode, 0, count);
        glDisableVertexAttribArray((GLuint) a.attributeID);
    }
};

} // namespace fidiu::ui
