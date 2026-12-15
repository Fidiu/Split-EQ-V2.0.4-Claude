#pragma once
// Inspector widgets for the dynamics section: gain knob with the signed Dynamic Range ring around it, the luminous threshold slider
// (top = Auto) with its level light and gain-reduction bar, and the slim ratio slider.
#include "Widgets.h"

namespace fidiu::ui {

// ----------------------------------------------------------------------------------------------
// FGainKnob: inner arc = band gain (bipolar), outer red ring = Dynamic Range (-30..+30 dB: left = compression, right = expansion).
// Dragging the inner disc edits the gain, dragging the outer ring edits the range. Both are bipolar: the little dot at 12 o'clock is the 0 dB mark.
// ----------------------------------------------------------------------------------------------
class FGainKnob : public juce::Component, public juce::SettableTooltipClient, private juce::TextEditor::Listener {
public:
    struct Cfg {
        PH gain, range;
        juce::Colour colour;
        std::function<juce::String()> glyphFn;              // "" = draw the combined diamond + dot pair
        std::function<bool()> enabledFn;                    // gain editable (type has gain)
        std::function<bool()> dynOnFn;                      // dynamics active for this stream (ring brightness)
        std::function<bool()> selectedFn;                   // this stream is the one the dynamics controls edit
        std::function<float()> grFn;                        // gain change of the dynamics (dB, negative = reduction): drawn as the GR lane on the outer third of the ring
        std::function<void(float, float)> onGainChanged;    // old, new
        std::function<void(float)> onRangeChanged;          // new value (the panel mirrors it to the other stream for a combined node and switches dynamics on)
        std::function<void()> onSelect;
        std::function<void()> onCommit;
        std::function<juce::String()> subFn;                // optional text under the dyn line (unused when empty)
        std::function<juce::String()> labelFn;              // label under the knob (default GAIN; TRANS / TONAL on a split band)
        ValueBalloon* balloon = nullptr; std::function<juce::String()> gainTitleFn;
    };
    explicit FGainKnob(Cfg c) : cfg(std::move(c)) {
        addChildComponent(editor);
        editor.setJustification(juce::Justification::centred); editor.setFont(mono(11.0f)); editor.addListener(this);
        editor.setIndents(0, 0); editor.setBorder(juce::BorderSize<int>(0));
    }
    ~FGainKnob() override { if (cfg.balloon) cfg.balloon->forget(this); editor.removeListener(this); editor.setVisible(false); if (dragging) { dragging = false; activeParam().end(); } }
    Cfg cfg;
    // geometry (the reference look): face r 31, ring 8 px (r 34..42): bright-red Dynamic Range (gradient, dull at 12 o'clock, intense at the tip) + dark-red rest up to 30 dB; the GR (orange, 7 px)
    // sits on the face edge (r 31..38) and runs along the ring from 12 o'clock.
    static constexpr int kW = 84, kH = 110, kCy = 48, kOuter = 42, kRingIn = 34;
    static constexpr float kFace = 31.0f, kGainR = 27.4f;

    void refresh() {
        const float g = cfg.gain.get(), r = cfg.range.get(); const bool on = !cfg.dynOnFn || cfg.dynOnFn(); const bool sel = cfg.selectedFn && cfg.selectedFn();
        const float gr = cfg.grFn ? cfg.grFn() : 0.0f;
        if (g != lastG || r != lastR || on != lastOn || sel != lastSel || std::abs(gr - lastGr) > 0.05f) { lastG = g; lastR = r; lastOn = on; lastSel = sel; lastGr = gr; repaint(); }
    }
    void cancelInteraction() { if (dragging) { dragging = false; activeParam().end(); } }

    void paint(juce::Graphics& g) override {
        const auto& p = pal();
        const bool en = !cfg.enabledFn || cfg.enabledFn(); const bool dynOn = !cfg.dynOnFn || cfg.dynOnFn();
        g.setOpacity(en ? 1.0f : 0.38f);
        const float cx = (float) getWidth() * 0.5f, cy = (float) kCy;
        const float start = juce::degreesToRadians(-135.0f), end = juce::degreesToRadians(135.0f);
        const auto trackC = p.light ? juce::Colours::black.withAlpha(0.12f) : juce::Colours::white.withAlpha(0.10f);
        auto arcPath = [&](float r, float a0, float a1) { juce::Path pa; pa.addCentredArc(cx, cy, r, r, 0.0f, juce::jmin(a0, a1), juce::jmax(a0, a1) + 0.0005f, true); return pa; };
        const auto stR = [](float w) { return juce::PathStrokeType(w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded); };
        const auto stB = [](float w) { return juce::PathStrokeType(w, juce::PathStrokeType::curved, juce::PathStrokeType::butt); };
        // ring (8 px): dark trough; Dynamic Range = bright red with a gradient (dull at 12 o'clock -> intense at the tip), the rest up to 30 dB dark red; "<|>" handle at 12 o'clock
        const float rm = (float) (kRingIn + kOuter) * 0.5f, rw = (float) (kOuter - kRingIn);
        const bool ringHot = hoverRing && !(cfg.range.valid() && std::abs(cfg.range.get()) > 0.05f);   // cursor on the ring with Range 0: the ring turns almost black
        g.setColour(juce::Colours::black.withAlpha(p.light ? 0.10f : 0.42f)); g.strokePath(arcPath(rm, start, end), stB(rw));
        if (p.light) { g.setColour(juce::Colours::black.withAlpha(ringHot ? 0.45f : 0.14f)); g.strokePath(arcPath(rm, start, end), stB(rw)); }
        else { g.setColour(ringHot ? juce::Colour(0xff0c0a12) : juce::Colour(0xff423e52)); g.strokePath(arcPath(rm, start, end), stB(rw)); }   // clearly visible trough, also without a Dynamic Range
        // everything on the ring starts at the GAIN angle (30 dB = 135 degrees, same scale as the ring): the "<|>" handle, the Dynamic Range and the GR lane
        const float gAng = juce::degreesToRadians(juce::jlimit(-30.0f, 30.0f, cfg.gain.valid() ? cfg.gain.get() : 0.0f) / 30.0f * 135.0f);
        const float rngV = cfg.range.valid() ? cfg.range.get() : 0.0f; const bool hasRange = std::abs(rngV) > 0.05f;
        const float tAng = juce::degreesToRadians(juce::jlimit(-30.0f, 30.0f, (cfg.gain.valid() ? cfg.gain.get() : 0.0f) + rngV) / 30.0f * 135.0f);
        const float dimA = dynOn ? 1.0f : 0.45f;
        if (hasRange) {
            const float sgn = rngV < 0.0f ? -1.0f : 1.0f;
            g.setColour(juce::Colour(p.light ? 0xff2a2230 : 0xff10101a).withAlpha((p.light ? 0.35f : 0.95f) * dimA)); g.strokePath(arcPath(rm, gAng, -sgn * end), stB(rw));
            { const int m = 36; const float full = sgn * end - gAng;   // dim red on the side of the range sign: brightest at the gain angle, fading towards the limit
              for (int i = 0; i < m; ++i) {
                  const float t0 = (float) i / (float) m, t1 = (float) (i + 1) / (float) m;
                  g.setColour(juce::Colour(0xff7a2438).withAlpha(0.85f * (1.0f - t0) * dimA));   // translucent: fades into the grey of the ring
                  g.strokePath(arcPath(rm, gAng + full * t0, gAng + full * t1 + (t1 < 1.0f ? 0.012f * sgn : 0.0f)), stB(rw));
              } }
            const float span = tAng - gAng; const float sg2 = span < 0.0f ? -1.0f : 1.0f;
            const auto cDull = juce::Colour(0xff7a2a3a), cHot = juce::Colour(0xffee2234); const int n = 28;
            if (std::abs(span) > 0.002f) for (int i = 0; i < n; ++i) {
                const float t0 = (float) i / (float) n, t1 = (float) (i + 1) / (float) n;   // 0 at the handle .. 1 at the tip
                g.setColour(cDull.interpolatedWith(cHot, t1).withAlpha(dimA));
                g.strokePath(arcPath(rm, gAng + span * t0, gAng + span * t1 + (t1 < 1.0f ? 0.012f * sg2 : 0.0f)), stB(rw));
            }
            if (std::abs(span) > 0.002f) { g.setColour(juce::Colour(0xff968c96).withAlpha(0.8f * dimA)); g.drawLine(cx + (rm - rw * 0.5f) * std::sin(tAng), cy - (rm - rw * 0.5f) * std::cos(tAng), cx + (rm + rw * 0.5f) * std::sin(tAng), cy - (rm + rw * 0.5f) * std::cos(tAng), 0.8f); }
        }
        {   // thin edges and scale ticks (0 and the +-30 dB ends) so the ring reads as a scale
            const auto edge = p.light ? juce::Colours::black.withAlpha(0.22f) : juce::Colour(0xff68647c);
            g.setColour(edge); g.strokePath(arcPath(rm + rw * 0.5f - 0.3f, start, end), stB(0.6f)); g.strokePath(arcPath(rm - rw * 0.5f + 0.3f, start, end), stB(0.6f));
            g.setColour(p.light ? juce::Colours::black.withAlpha(0.30f) : juce::Colour(0xff9692aa));
            for (const float a : { start, 0.0f, end }) g.drawLine(cx + (rm - rw * 0.5f) * std::sin(a), cy - (rm - rw * 0.5f) * std::cos(a), cx + (rm + rw * 0.5f) * std::sin(a), cy - (rm + rw * 0.5f) * std::cos(a), 0.7f);
        }
        {   // gain-reduction: amber, from the gain angle (left = reduction, same scale as the ring: 30 dB = 135 degrees), 7 px, sitting on the knob face
            const float gr = (dynOn && cfg.grFn) ? cfg.grFn() : 0.0f;
            const float ang = juce::degreesToRadians(juce::jlimit(-30.0f, 30.0f, gr) / 30.0f * 135.0f);
            if (std::abs(ang) > 0.01f) { g.setColour(juce::Colour(0xfff6ba1e)); g.strokePath(arcPath(kFace + 3.5f, gAng, juce::jlimit(start, end, gAng + ang)), stB(7.0f)); }
        }
        {   // "<|>" range handle: sits on the ring at the gain angle and turns with it
            g.saveState(); g.addTransform(juce::AffineTransform::rotation(gAng, cx, cy));
            const float hy = cy - rm; g.setColour(p.light ? p.text : juce::Colour(0xffF0F0F5).withAlpha(hasRange ? 0.95f : 0.6f));
            g.fillRect(cx - 0.8f, hy - rw * 0.5f - 1.0f, 1.6f, rw + 2.0f);
            for (int sg = -1; sg <= 1; sg += 2) { juce::Path tri; tri.addTriangle(cx + (float) sg * 8.0f, hy, cx + (float) sg * 3.0f, hy - 3.5f, cx + (float) sg * 3.0f, hy + 3.5f); g.fillPath(tri); }
            g.restoreState();
        }
        // knob face with the gain arc on its edge
        g.setColour(p.panel2.darker(p.light ? 0.0f : 0.15f)); g.fillEllipse(cx - kFace, cy - kFace, kFace * 2, kFace * 2);
        g.setColour(p.line2); g.drawEllipse(cx - kFace, cy - kFace, kFace * 2, kFace * 2, 1.0f);
        g.setColour(trackC); g.strokePath(arcPath(kGainR, start, end), stR(1.8f));
        const float gn = cfg.gain.valid() ? cfg.gain.norm() : 0.5f; const float ga = start + gn * (end - start);
        if (std::abs(gn - 0.5f) > 0.002f) { g.setColour(cfg.colour); g.strokePath(arcPath(kGainR, 0.0f, ga), stR(2.2f)); }
        g.setColour(cfg.colour.withAlpha(std::abs(gn - 0.5f) > 0.002f ? 1.0f : 0.5f)); g.fillEllipse(cx - 2.1f, cy - kGainR - 2.1f, 4.2f, 4.2f);
        // glyph in the middle
        const auto gl = cfg.glyphFn ? cfg.glyphFn() : juce::String();
        g.setFont(uiBold(17.0f));
        if (gl.isEmpty()) {   // combined: diamond (Transient colour) + dot (Tonal colour)
            drawTransShape(g, cx - 7.0f, cy - 2.0f, 5.2f, transColour(p), 1.8f); drawTonalShape(g, cx + 7.0f, cy + 2.5f, 5.0f, tonalColour(p), 1.8f);
        } else if (gl == juce::String::fromUTF8(FIDIU_GLYPH_T)) { drawTransShape(g, cx, cy, 6.8f, cfg.colour, 2.0f);
        } else if (gl == juce::String::fromUTF8(FIDIU_GLYPH_N)) { drawTonalShape(g, cx, cy, 6.8f, cfg.colour, 2.0f);
        } else { g.setColour(cfg.colour); g.drawText(gl, juce::Rectangle<float>(cx - 18, cy - 11, 36, 22), juce::Justification::centred); }
        // label (no value text: the hover balloon shows the value)
        g.setColour(p.light ? p.text2 : juce::Colour(0xffB9C3D1).withAlpha(0.92f)); g.setFont(uiBold(10.0f));
        g.drawText(cfg.labelFn ? cfg.labelFn() : juce::String("GAIN"), juce::Rectangle<float>(0.0f, (float) (kCy + kOuter + 1), (float) getWidth(), 16.0f), juce::Justification::centred, false);
    }
    void resized() override { editor.setBounds(getWidth() / 2 - 30, kCy + kOuter + 1, 60, 16); }
    juce::Rectangle<int> ringRect() const { return juce::Rectangle<int>(getWidth() / 2 - kOuter, kCy - kOuter, kOuter * 2, kOuter * 2); }
    void mouseEnter(const juce::MouseEvent& e) override { hoverRing = isRing(e.getPosition()); armBalloon(); }
    void mouseMove(const juce::MouseEvent& e) override { const bool h = isRing(e.getPosition()); if (h != hoverRing) { hoverRing = h; repaint(); } }
    void mouseExit(const juce::MouseEvent&) override { if (hoverRing) { hoverRing = false; repaint(); } if (!dragging && cfg.balloon) cfg.balloon->release(this); }
    void mouseDown(const juce::MouseEvent& e) override {
        if (e.mods.isPopupMenu() && e.mods.isCtrlDown()) {   // Ctrl + right-click = reset: the ring to 0 (no dynamics), the body to the default gain
            if (isRing(e.getPosition())) { cfg.range.commit(0.0f); if (cfg.onRangeChanged) cfg.onRangeChanged(cfg.range.get()); }
            else if (!cfg.enabledFn || cfg.enabledFn()) { const float o = cfg.gain.get(); cfg.gain.reset(); if (cfg.onGainChanged) cfg.onGainChanged(o, cfg.gain.get()); }
            if (cfg.onCommit) cfg.onCommit(); repaint(); return;
        }
        if (e.mods.isPopupMenu()) { const bool ring = isRing(e.getPosition()); hostParamMenu(*this, ring ? cfg.range : cfg.gain, e.getPosition(), [this, ring] { editRing = ring; startEdit(); }); return; }
        if (cfg.onSelect) cfg.onSelect();
        ringDrag = isRing(e.getPosition());
        if (e.mods.isAltDown() || e.mods.isCommandDown()) {
            if (ringDrag) { cfg.range.commit(0.0f); if (cfg.onRangeChanged) cfg.onRangeChanged(cfg.range.get()); }
            else { const float o = cfg.gain.get(); cfg.gain.reset(); if (cfg.onGainChanged) cfg.onGainChanged(o, cfg.gain.get()); }
            if (cfg.onCommit) cfg.onCommit(); return;
        }
        if (!ringDrag && cfg.enabledFn && !cfg.enabledFn()) return;
        dragging = true; startY = e.y; lastY = e.y; startN = activeParam().norm(); accN = startN; accV = activeParam().get(); activeParam().begin();
    }
    static constexpr float kKnobDbPerPx = 0.2f;   // 60 dB (-30..+30) over 300 px, independent of the display range; Shift = 1/6
    void mouseDrag(const juce::MouseEvent& e) override {
        if (!dragging) return;
        const float d = (float) (lastY - e.y) * (e.mods.isShiftDown() ? kDragFine : 1.0f); lastY = e.y;
        const auto& P = activeParam(); const float old = P.get();
        if (ringDrag) { accV = juce::jlimit(P.lo(), P.hi(), accV + d * kKnobDbPerPx); P.set(accV); }
        else { accV = juce::jlimit(P.lo(), P.hi(), accV + d * kKnobDbPerPx); P.set(accV); }
        if (ringDrag) { if (cfg.onRangeChanged) cfg.onRangeChanged(P.get()); } else if (cfg.onGainChanged) cfg.onGainChanged(old, P.get());
    }
    void mouseUp(const juce::MouseEvent&) override { if (dragging) { dragging = false; activeParam().end(); if (cfg.onCommit) cfg.onCommit(); if (cfg.balloon && !isMouseOver(true)) cfg.balloon->release(this); } }
    void mouseDoubleClick(const juce::MouseEvent& e) override {   // double-click = type a value (ring or body); reset is Ctrl + right-click or Alt / Cmd + click
        editRing = isRing(e.getPosition());
        if (!editRing && cfg.enabledFn && !cfg.enabledFn()) return;
        startEdit(); }
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override {
        const bool ring = isRing(e.getPosition()); const auto& P = ring ? cfg.range : cfg.gain; const float old = P.get();
        if (!ring && cfg.enabledFn && !cfg.enabledFn()) return;
        const float step = (e.mods.isShiftDown() ? 0.002f : 0.012f) * (w.deltaY > 0 ? 1.0f : -1.0f);
        P.begin(); P.setNorm(P.norm() + step); P.end();
        if (ring) { if (cfg.onRangeChanged) cfg.onRangeChanged(P.get()); } else if (cfg.onGainChanged) cfg.onGainChanged(old, P.get());
        if (cfg.onCommit) cfg.onCommit();
    }
private:
    juce::TextEditor editor; bool dragging = false, ringDrag = false, editRing = false, hoverRing = false; int startY = 0, lastY = 0; float accN = 0, accV = 0, startN = 0, lastG = -1e9f, lastR = -1e9f, lastGr = 0.0f; bool lastOn = true, lastSel = false;
    void armBalloon() {
        if (!cfg.balloon) return;
        cfg.balloon->arm(this, ringRect(), [this] {
            const bool ring = dragging ? ringDrag : hoverRing;
            if (ring) return std::make_pair(tr("Dynamic Range", "Dynamic Range"), fmtDb(cfg.range.get()));
            return std::make_pair(cfg.gainTitleFn ? cfg.gainTitleFn() : tr("Gain", "Gain"), fmtDb(cfg.gain.get()));
        });
    }
    const PH& activeParam() const { return ringDrag ? cfg.range : cfg.gain; }
    bool isRing(juce::Point<int> pt) const {
        const float dx = (float) pt.x - (float) getWidth() * 0.5f, dy = (float) pt.y - (float) kCy; const float d = std::sqrt(dx * dx + dy * dy);
        return d > kFace + 1.0f;
    }
    void startEdit() {
        editor.setText((editRing ? cfg.range.get() : cfg.gain.get()) == 0.0f ? "0" : juce::String(editRing ? cfg.range.get() : cfg.gain.get(), 1), false);
        editor.setBounds(getWidth() / 2 - 30, kCy + kOuter + 1, 60, 16);
        editor.setVisible(true); editor.grabKeyboardFocus(); editor.selectAll(); repaint();
    }
    void finishEdit(bool apply) {
        if (!editor.isVisible()) return;
        const auto txt = editor.getText(); editor.setVisible(false);
        if (apply) {
            auto t = txt.trim().replace(",", ".").replace(juce::String::fromUTF8("\342\210\222"), "-");
            if (t.isNotEmpty() && t.containsOnly("0123456789.-+")) {
                const float v = (float) t.getDoubleValue();
                if (editRing) { cfg.range.commit(v); if (cfg.onRangeChanged) cfg.onRangeChanged(cfg.range.get()); }
                else { const float o = cfg.gain.get(); cfg.gain.commit(v); if (cfg.onGainChanged) cfg.onGainChanged(o, cfg.gain.get()); }
                if (cfg.onCommit) cfg.onCommit();
            }
        }
        repaint();
    }
    void deferFinish(bool apply) { juce::Component::SafePointer<FGainKnob> sp(this); juce::MessageManager::callAsync([sp, apply] { if (sp != nullptr) sp->finishEdit(apply); }); }
    void textEditorReturnKeyPressed(juce::TextEditor&) override { deferFinish(true); }
    void textEditorEscapeKeyPressed(juce::TextEditor&) override { deferFinish(false); }
    void textEditorFocusLost(juce::TextEditor&) override { deferFinish(false); }   // click outside = cancel
};

// ----------------------------------------------------------------------------------------------
// FThreshSlider: vertical luminous slider. Top = Auto (yellow handle); pulling it down switches to manual, 0.5 dB steps down to -2 dB, then 0.1 dB steps
// (Shift = 0.01 dB), over 0 .. -90 dB on a curve that keeps the usual -10 .. -40 dB zone roomy. The green light inside follows the detector level;
// the slim bar beside it shows the gain change.
// ----------------------------------------------------------------------------------------------
class FThreshSlider : public juce::Component, public juce::SettableTooltipClient {
public:
    struct Cfg {
        PH thresh, autoP;
        std::function<float()> levelFn, grFn;               // detector level (dB), gain change (dB)
        std::function<bool()> enabledFn;
        std::function<void()> onChanged;                    // after the value / Auto changed (the panel mirrors it to the other stream of a combined node)
        std::function<void()> onCommit;
        ValueBalloon* balloon = nullptr;
    };
    explicit FThreshSlider(Cfg c) : cfg(std::move(c)) {}
    ~FThreshSlider() override { if (cfg.balloon) cfg.balloon->forget(this); if (dragging) { dragging = false; cfg.thresh.end(); } }
    Cfg cfg;
    static constexpr int kTubeW = 10, kTubeTop = 10; int kTubeH = 120;   // the tube height follows the slider (the compact inspector uses 100)

    void refresh() {
        const float v = cfg.thresh.get(); const bool a = cfg.autoP.getBool(); const float gr = cfg.grFn ? cfg.grFn() : 0.0f;
        // display ballistics (the reference feel): only the indicator is smoothed, never the detector
        const float raw = cfg.levelFn ? cfg.levelFn() : -120.0f; const double now = juce::Time::getMillisecondCounterHiRes();
        const float dt = lastRefMs > 0.0 ? (float) juce::jlimit(1.0, 100.0, now - lastRefMs) : 16.0f; lastRefMs = now;
        // measured on the reference (constant tone): instant rise, the light then HOLDS ~1.8 s after the signal drops and falls in ~0.3 s
        if (smLv < -200.0f) { smLv = raw; holdUntil = now; }
        else if (raw >= smLv - 1.0f) { smLv += (raw - smLv) * (1.0f - std::exp(-dt / 25.0f)); holdUntil = now + 1800.0; }
        else if (now > holdUntil) smLv += (raw - smLv) * (1.0f - std::exp(-dt / 100.0f));
        const float lv = smLv;
        if (v != lastV || a != lastA || std::abs(lv - lastLv) > 0.4f || std::abs(gr - lastGr) > 0.04f) { lastV = v; lastA = a; lastLv = lv; lastGr = gr; repaint(); }
    }
    void cancelInteraction() { if (dragging) { dragging = false; cfg.thresh.end(); } }

    // position (0 = top .. 1 = bottom) <-> manual threshold
    static float tOf(float dB) { const float u = std::pow(juce::jlimit(0.0f, 1.0f, std::abs(dB) / 90.0f), 1.0f / 1.5f); return 0.08f + 0.92f * u; }
    static float dbOf(float t, bool fine) {
        const float u = juce::jlimit(0.0f, 1.0f, (t - 0.08f) / 0.92f); float v = 90.0f * std::pow(u, 1.5f);
        if (fine) v = std::round(v * 100.0f) / 100.0f; else if (v < 2.0f) v = std::round(v * 2.0f) / 2.0f; else v = std::round(v * 10.0f) / 10.0f;
        return -juce::jlimit(0.0f, 90.0f, v);
    }
    void paint(juce::Graphics& g) override {
        const auto& p = pal(); const bool en = !cfg.enabledFn || cfg.enabledFn(); const bool aut = cfg.autoP.getBool();
        g.setOpacity(en ? 1.0f : 0.45f);
        const float tx = (float) getWidth() * 0.5f - (float) kTubeW * 0.5f;
        auto tube = juce::Rectangle<float>(tx, (float) kTubeTop, (float) kTubeW, (float) kTubeH);
        g.setColour(juce::Colours::black.withAlpha(p.light ? 0.10f : 0.55f)); g.fillRoundedRectangle(tube, 5.0f);
        g.setColour(p.line2); g.drawRoundedRectangle(tube.reduced(0.5f), 5.0f, 1.0f);
        const float yOf = [&] { return tube.getY() + 3.0f + (tube.getHeight() - 6.0f) * (aut ? 0.0f : tOf(cfg.thresh.get())); }();
        const float lv = smLv > -200.0f ? smLv : (cfg.levelFn ? cfg.levelFn() : -120.0f);
        // the reference look: dark green at the bottom, yellow-green in the middle, orange near the top, dark red at the very top
        auto grad = [&](float y0, float y1) {
            juce::ColourGradient cg(p.coral.darker(0.55f), 0.0f, y0, p.green.darker(0.45f), 0.0f, y1, false);
            cg.addColour(0.12, p.amber.darker(0.15f)); cg.addColour(0.40, p.green.brighter(0.05f).interpolatedWith(p.amber, 0.35f)); cg.addColour(0.65, p.green); return cg; };
        if (lv > -84.0f) {   // level light, from the bottom up to the detector level: linear, empty at -85 dB, full at -24 dB (measured on the reference, ~1.5 px per dB)
            const float yl = tube.getY() + 3.0f + (tube.getHeight() - 6.0f) * (1.0f - juce::jlimit(0.0f, 1.0f, (lv + 85.0f) / 61.0f));
            auto lr = juce::Rectangle<float>(tube.getX() + 2.0f, yl, tube.getWidth() - 4.0f, tube.getBottom() - 2.0f - yl);
            if (lr.getHeight() > 1.0f && tube.getHeight() - 6.0f >= 1.0f) {
                g.setGradientFill(grad(tube.getY() + 2.0f, tube.getBottom() - 2.0f)); g.fillRoundedRectangle(lr, 3.0f);
            }
        }
        {   // the handle is an icon: a rounded square with an "A" while Auto, a horizontal dash once the threshold is set by hand (no number is shown)
            const auto hc = aut ? p.amber : (p.light ? p.text : juce::Colours::white);
            const auto ib = juce::Rectangle<float>(tube.getCentreX() - 12.0f, yOf - 8.0f, 24.0f, 16.0f);
            g.setColour(hc.withAlpha(0.22f)); g.fillRoundedRectangle(ib.expanded(2.5f), 6.5f);
            g.setColour(p.light ? p.panel : juce::Colour(0xff14161c)); g.fillRoundedRectangle(ib, 4.5f);
            g.setColour(hc); g.drawRoundedRectangle(ib.reduced(0.5f), 4.5f, 1.4f);
            if (aut) { g.setFont(uiSemi(11.5f)); g.drawText("A", ib, juce::Justification::centred, false); }
            else g.fillRoundedRectangle(ib.getCentreX() - 6.0f, ib.getCentreY() - 1.0f, 12.0f, 2.0f, 1.0f);
        }
    }
    void mouseEnter(const juce::MouseEvent&) override {
        if (!cfg.balloon) return;
        cfg.balloon->arm(this, juce::Rectangle<int>(getWidth() / 2 - 8, kTubeTop + kTubeH - 6, 16, 6), [this] { return std::make_pair(tr("Threshold", "Threshold"), cfg.autoP.getBool() ? tr("Auto", "Auto") : fmtDb(cfg.thresh.get(), 1)); });
    }
    void mouseExit(const juce::MouseEvent&) override { if (!dragging && cfg.balloon) cfg.balloon->release(this); }
    void mouseDown(const juce::MouseEvent& e) override {
        if (e.mods.isPopupMenu() && e.mods.isCtrlDown()) { cfg.autoP.commitBool(true); if (cfg.onChanged) cfg.onChanged(); if (cfg.onCommit) cfg.onCommit(); repaint(); return; }
        if (e.mods.isPopupMenu()) { hostParamMenu(*this, cfg.thresh, e.getPosition()); return; }
        if (e.mods.isAltDown() || e.mods.isCommandDown()) { cfg.autoP.commitBool(true); if (cfg.onChanged) cfg.onChanged(); if (cfg.onCommit) cfg.onCommit(); repaint(); return; }
        dragging = true; cfg.thresh.begin(); apply(e);
    }
    void mouseDrag(const juce::MouseEvent& e) override { if (dragging) apply(e); }
    void mouseUp(const juce::MouseEvent&) override { if (dragging) { dragging = false; cfg.thresh.end(); if (cfg.onCommit) cfg.onCommit(); if (cfg.balloon && !isMouseOver(true)) cfg.balloon->release(this); } }
    void mouseDoubleClick(const juce::MouseEvent&) override { cfg.autoP.commitBool(true); if (cfg.onChanged) cfg.onChanged(); if (cfg.onCommit) cfg.onCommit(); repaint(); }
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override {
        const float dir = w.deltaY > 0 ? -1.0f : 1.0f;   // wheel up = towards Auto / 0 dB
        const bool aut = cfg.autoP.getBool(); float t = aut ? 0.0f : tOf(cfg.thresh.get());
        t += dir * (e.mods.isShiftDown() ? 0.004f : 0.02f);
        setFromT(t, e.mods.isShiftDown()); if (cfg.onCommit) cfg.onCommit();
    }
private:
    bool dragging = false; float lastV = -1e9f, lastLv = -1e9f, lastGr = -1e9f, smLv = -1000.0f; double lastRefMs = 0.0, holdUntil = 0.0; bool lastA = false;
    void apply(const juce::MouseEvent& e) {
        const float t = ((float) e.y - ((float) kTubeTop + 3.0f)) / ((float) kTubeH - 6.0f);
        setFromT(t, e.mods.isShiftDown());
    }
    void setFromT(float t, bool fine) {
        t = juce::jlimit(0.0f, 1.0f, t);
        if (t < 0.04f) { if (!cfg.autoP.getBool()) cfg.autoP.commitBool(true); }
        else { if (cfg.autoP.getBool()) cfg.autoP.commitBool(false); cfg.thresh.set(dbOf(t, fine)); }
        if (cfg.onChanged) cfg.onChanged(); repaint();
    }
};

// ----------------------------------------------------------------------------------------------
// FRatioSlider: slim horizontal slider, 1:1 .. 12:1 on a logarithmic scale
// ----------------------------------------------------------------------------------------------
class FRatioSlider : public juce::Component, public juce::SettableTooltipClient {
public:
    struct Cfg { PH ratio; std::function<bool()> enabledFn; std::function<void()> onChanged, onCommit; ValueBalloon* balloon = nullptr; };
    explicit FRatioSlider(Cfg c) : cfg(std::move(c)) {}
    ~FRatioSlider() override { if (cfg.balloon) cfg.balloon->forget(this); if (dragging) { dragging = false; cfg.ratio.end(); } }
    Cfg cfg;
    void refresh() { const float v = cfg.ratio.get(); if (v != lastV) { lastV = v; repaint(); } }
    void cancelInteraction() { if (dragging) { dragging = false; cfg.ratio.end(); } }
    static float tOf(float r) { return std::log(juce::jlimit(1.0f, 12.0f, r)) / std::log(12.0f); }
    static float rOf(float t) { return std::exp(juce::jlimit(0.0f, 1.0f, t) * std::log(12.0f)); }
    void paint(juce::Graphics& g) override {
        const auto& p = pal(); const bool en = !cfg.enabledFn || cfg.enabledFn(); g.setOpacity(en ? 1.0f : 0.45f);
        auto tr_ = getLocalBounds().toFloat().reduced(7.0f, 0.0f);   // the value is in the hover balloon only
        const float cy = tr_.getCentreY();
        g.setColour(p.light ? juce::Colours::black.withAlpha(0.14f) : juce::Colours::white.withAlpha(0.12f)); g.fillRoundedRectangle(tr_.getX(), cy - 2.0f, tr_.getWidth(), 4.0f, 2.0f);
        const float x = tr_.getX() + tr_.getWidth() * tOf(cfg.ratio.get());
        g.setColour(p.green); g.fillRoundedRectangle(tr_.getX(), cy - 2.0f, x - tr_.getX(), 4.0f, 2.0f);
        g.setColour(p.green.withAlpha(0.28f)); g.fillEllipse(x - 8.0f, cy - 8.0f, 16.0f, 16.0f);
        g.setColour(p.light ? p.text : juce::Colours::white); g.fillEllipse(x - 5.5f, cy - 5.5f, 11.0f, 11.0f);
    }
    void mouseEnter(const juce::MouseEvent&) override {
        if (!cfg.balloon) return;
        cfg.balloon->arm(this, juce::Rectangle<int>(getWidth() / 2 - 20, 0, 40, getHeight()), [this] { return std::make_pair(tr("Ratio", "Ratio"), juce::String(cfg.ratio.get(), 1) + ":1"); });
    }
    void mouseExit(const juce::MouseEvent&) override { if (!dragging && cfg.balloon) cfg.balloon->release(this); }
    void mouseDown(const juce::MouseEvent& e) override {
        if (e.mods.isPopupMenu() && e.mods.isCtrlDown()) { cfg.ratio.reset(); if (cfg.onChanged) cfg.onChanged(); if (cfg.onCommit) cfg.onCommit(); return; }
        if (e.mods.isPopupMenu()) { hostParamMenu(*this, cfg.ratio, e.getPosition()); return; }
        if (e.mods.isAltDown() || e.mods.isCommandDown()) { cfg.ratio.reset(); if (cfg.onChanged) cfg.onChanged(); if (cfg.onCommit) cfg.onCommit(); return; }
        dragging = true; cfg.ratio.begin(); apply(e);
    }
    void mouseDrag(const juce::MouseEvent& e) override { if (dragging) apply(e); }
    void mouseUp(const juce::MouseEvent&) override { if (dragging) { dragging = false; cfg.ratio.end(); if (cfg.onCommit) cfg.onCommit(); if (cfg.balloon && !isMouseOver(true)) cfg.balloon->release(this); } }
    void mouseDoubleClick(const juce::MouseEvent&) override { cfg.ratio.commit(cfg.ratio.defaultPlain()); if (cfg.onChanged) cfg.onChanged(); if (cfg.onCommit) cfg.onCommit(); }
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override {
        const float step = (e.mods.isShiftDown() ? 0.004f : 0.025f) * (w.deltaY > 0 ? 1.0f : -1.0f);
        cfg.ratio.begin(); cfg.ratio.set(std::round(rOf(tOf(cfg.ratio.get()) + step) * 10.0f) / 10.0f); cfg.ratio.end();
        if (cfg.onChanged) cfg.onChanged(); if (cfg.onCommit) cfg.onCommit();
    }
private:
    bool dragging = false; float lastV = -1e9f;
    void apply(const juce::MouseEvent& e) {
        auto tr_ = getLocalBounds().toFloat().reduced(7.0f, 0.0f);
        const float t = (e.position.x - tr_.getX()) / std::max(1.0f, tr_.getWidth());
        cfg.ratio.set(std::round(rOf(t) * (e.mods.isShiftDown() ? 100.0f : 10.0f)) / (e.mods.isShiftDown() ? 100.0f : 10.0f));
        if (cfg.onChanged) cfg.onChanged(); repaint();
    }
};

} // namespace fidiu::ui
