#pragma once
// Quick-edit bubble that floats next to a node (reference style, compact): [power  frequency  headphones  x] / [Q: value] / [shape  slope|name  stepper  v].
// It follows the hovered node whether or not the band panel is open.
#include "Theme.h"
#include "Params.h"
#include "Widgets.h"
#include "PlotComponent.h"

namespace fidiu::ui {

class NodeBubble : public juce::Component, private juce::TextEditor::Listener {
public:
    static constexpr int kW = 124, kBody = 54, kBodyG = 71, kArrow = 7, kH = kBody + kArrow, kHG = kBodyG + kArrow;   // component = body + the room for the pointer; bands with a gain get one more row
    static int heightFor(int type) noexcept { return type <= 2 ? kHG : kH; }
    int stream = -1;   // which node the Gain row edits: 0 Transient, 1 Tonal, -1 combined (both)
    int heightNow() const { return band >= 0 ? heightFor(plot.bands()[(size_t) band].type) : kH; }
    std::function<void()> onCommit;
    int arrowSide = 2; float arrowX = 0.0f;   // 0: pointer at the bottom (bubble above its node), 1: at the top (bubble below), 2: none (bubble beside the node)

    NodeBubble(ParamSet& s, PlotComponent& p) : ps(s), plot(p) { setOpaque(false); setVisible(false); setAlpha(0.0f); }

    int band = -1;
    bool wantShown = false, slowFade = false, dragFollow = false;
    bool isEditing() const { return editor != nullptr; }
    // nodes win over the bubble: near any other node (or the paired T / N node) the click falls through to the plot
    bool hitTest(int x, int y) override {
        if (dragFollow) return false;
        if (band >= 0 && !isEditing()) {
            const auto p = juce::Point<float>((float) (getX() + x), (float) (getY() + y)) - plot.getPosition().toFloat();
            for (auto& o : plot.otherHandlePoints(band, stream)) if (o.getDistanceFrom(p) < 16.0f) return false;
        }
        return juce::Component::hitTest(x, y);
    }
    bool busy() const { return editor != nullptr || dragging; }
    ~NodeBubble() override { cancelInteraction(); }
    void cancelInteraction() { if (dragging && band >= 0) endDrag(); dragging = false; }

    void tick() {
        const float tgt = wantShown ? (isMouseOver(true) || busy() ? 1.0f : 0.86f) : 0.0f; float a = getAlpha();
        a += (tgt - a) * (slowFade && tgt < a ? 0.09f : 0.28f); if (std::abs(tgt - a) < 0.02f) a = tgt;
        setAlpha(a); const bool vis = a > 0.01f || wantShown; if (vis != isVisible()) setVisible(vis);
        if (isVisible()) repaint();
    }

    void paint(juce::Graphics& g) override {
        if (band < 0) return; const auto& p = pal(); const auto& h = ps.b[(size_t) band]; const auto& b = plot.bands()[(size_t) band];
        const auto body = bodyR().toFloat(); const float rad = 6.0f;
        // glass body tinted with the band colour + pointer towards the node
        const auto fill = frostedBase(p.light, p.panel2).withAlpha(0xE3 / 255.0f);   // same frosted glass as the right-click menu (no band tint), the reference size
        g.setColour(juce::Colours::black.withAlpha(0.35f)); g.fillRoundedRectangle(body.translated(0, 2.0f), rad);
        g.setColour(fill); g.fillRoundedRectangle(body, rad);
        const auto edge = p.light ? p.line2 : juce::Colours::white.withAlpha(0.13f);
        g.setColour(edge); g.drawRoundedRectangle(body.reduced(0.5f), rad, 1.0f);
        if (arrowSide < 2) {
            const float ax = juce::jlimit(rad + 8.0f, (float) kW - rad - 8.0f, arrowX), s = 6.5f;
            juce::Path t; if (arrowSide == 0) { const float y0 = body.getBottom() - 0.5f; t.addTriangle(ax - s, y0, ax + s, y0, ax, y0 + (float) kArrow); }
                          else { const float y0 = body.getY() + 0.5f; t.addTriangle(ax - s, y0, ax + s, y0, ax, y0 - (float) kArrow); }
            g.setColour(fill); g.fillPath(t);
            juce::Path e; if (arrowSide == 0) { const float y0 = body.getBottom() - 0.5f; e.startNewSubPath(ax - s, y0); e.lineTo(ax, y0 + (float) kArrow); e.lineTo(ax + s, y0); }
                          else { const float y0 = body.getY() + 0.5f; e.startNewSubPath(ax - s, y0); e.lineTo(ax, y0 - (float) kArrow); e.lineTo(ax + s, y0); }
            g.setColour(edge); g.strokePath(e, juce::PathStrokeType(1.0f));
            g.setColour(fill); g.drawLine(ax - s + 1.0f, arrowSide == 0 ? body.getBottom() - 0.5f : body.getY() + 0.5f, ax + s - 1.0f, arrowSide == 0 ? body.getBottom() - 0.5f : body.getY() + 0.5f, 1.6f);   // hides the rim under the pointer
        }
        auto hl = [&](juce::Rectangle<int> rc, int id) { if (hot == id) { g.setColour(juce::Colours::white.withAlpha(p.light ? 0.0f : 0.09f)); if (p.light) g.setColour(p.raise); g.fillRoundedRectangle(rc.toFloat(), 5.0f); } };
        // row 1: power, frequency, solo, close
        hl(pw(), 2); icons::power(g, pw().toFloat().reduced(2.5f), h.on.getBool() ? p.amber : p.coral, 1.6f);
        hl(fq(), 0); g.setColour(p.text); g.setFont(mono(12.0f)); g.drawText(fmtHz(b.freq), fq(), juce::Justification::centred);
        const bool both = h.soloT.getBool() && h.soloN.getBool();
        { auto hr = hp().toFloat(); if (both) { g.setColour(p.green.withAlpha(0.9f)); g.fillRoundedRectangle(hr, 5.0f); } else hl(hp(), 3); headphones(g, juce::Rectangle<float>(0, 0, 12.0f, 11.0f).withCentre(hr.getCentre()), both ? p.bg : p.text2); }
        hl(cl(), 4); { auto c = cl().toFloat().getCentre(); g.setColour(p.text2); g.drawLine(c.x - 3.5f, c.y - 3.5f, c.x + 3.5f, c.y + 3.5f, 1.4f); g.drawLine(c.x - 3.5f, c.y + 3.5f, c.x + 3.5f, c.y - 3.5f, 1.4f); }
        // row 2 (bands with a gain): Gain of the node this bubble belongs to (Transient / Tonal / combined)
        if (hasG()) { hl(gr(), 8); const double gv = stream == 1 ? b.nG : b.tG; g.setColour(stream == 0 ? transColour(p) : (stream == 1 ? tonalColour(p) : p.text)); g.setFont(mono(11.5f)); g.drawText("Gain: " + juce::String(gv >= 0 ? "+" : "") + juce::String(gv, 1) + " dB", gr(), juce::Justification::centred); }
        // row 2 / 3: Q
        hl(qr(), 1); g.setColour(p.text); g.setFont(mono(11.5f)); g.drawText("Q: " + juce::String(b.q, 3), qr(), juce::Justification::centred);
        // row 3: shape icon, slope (cuts) or name, stepper (cuts), chevron
        hl(ty(), 5); const bool cut = b.type == 3 || b.type == 4;
        icons::shape(g, juce::Rectangle<float>(0, 0, 20.0f, 11.0f).withCentre({ (float) ty().getX() + 11.0f, (float) ty().getCentreY() }), p.text, b.type);
        g.setColour(p.text); g.setFont(mono(11.5f)); g.drawText(cut ? juce::String(eq::kSlopeDb[h.slope.getInt()]) + " dB/oct" : PlotComponent::typeName(b.type), ty().withTrimmedLeft(24), juce::Justification::centredLeft);
        if (cut) { hl(st(), 6); const auto c = st().toFloat().getCentre(); g.setColour(p.text2);
            juce::Path u; u.addTriangle(c.x - 3.2f, c.y - 1.5f, c.x + 3.2f, c.y - 1.5f, c.x, c.y - 4.6f); juce::Path d; d.addTriangle(c.x - 3.2f, c.y + 1.5f, c.x + 3.2f, c.y + 1.5f, c.x, c.y + 4.6f); g.fillPath(u); g.fillPath(d); }
        hl(ch(), 7); icons::chevronDown(g, juce::Rectangle<float>(0, 0, 9.0f, 6.0f).withCentre(ch().toFloat().getCentre()), p.text2);
    }

    void mouseMove(const juce::MouseEvent& e) override { const int h = hit(e.getPosition()); if (h != hot) { hot = h; repaint(); } }
    void mouseExit(const juce::MouseEvent&) override { hot = -1; repaint(); }

    void mouseDown(const juce::MouseEvent& e) override {
        if (band < 0) return; auto& h = ps.b[(size_t) band]; if (e.mods.isPopupMenu()) { plot.openBandMenu(band, localAreaToGlobal(ty())); return; } const int k = hit(e.getPosition()); lastY = e.getScreenY(); dragging = false;
        switch (k) {
            case 2: toggleBandOn(h); done(); break;
            case 3: { const bool cur = h.soloT.getBool() && h.soloN.getBool(); if (!(e.mods.isCtrlDown() || e.mods.isCommandDown())) for (auto& x : ps.b) { x.soloT.commitBool(false); x.soloN.commitBool(false); } h.soloT.commitBool(!cur); h.soloN.commitBool(!cur); done(); break; }
            case 4: { const int bi = band;   // deferred: the band (and the panel / bubble state that depends on it) is removed after this mouse event has returned
                juce::MessageManager::callAsync([sp = juce::Component::SafePointer<NodeBubble>(this), bi] { if (sp == nullptr || ! sp->plot.isPlaced(bi)) return; sp->plot.selectOnly(bi); sp->plot.removeSelected(); }); break; }
            case 8: dragId = 2; dragging = true; if (stream != 1) h.tGain.begin(); if (stream != 0) h.nGain.begin(); break;
            case 0: dragId = 0; dragging = true; h.freq.begin(); break;
            case 1: dragId = 1; dragging = true; h.q.begin(); break;
            case 5: case 7: typeMenu(); break;
            case 6: { const bool up = e.y < st().getCentreY(); stepSlope(up ? 1 : -1); break; }
            default: break;
        }
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (!dragging || band < 0) return; const int dy = e.getScreenY() - lastY; if (dy == 0) return; lastY = e.getScreenY();
        const float fine = e.mods.isCtrlDown() ? 0.2f : 1.0f; auto& h = ps.b[(size_t) band];
        if (dragId == 2) { const float d = -(float) dy * 0.1f * fine; if (stream != 1) h.tGain.set(juce::jlimit(-30.0f, 30.0f, h.tGain.get() + d)); if (stream != 0) h.nGain.set(juce::jlimit(-30.0f, 30.0f, h.nGain.get() + d)); if (onCommit) onCommit(); return; }
        auto ph = dragId == 0 ? h.freq : h.q;
        ph.set(ph.get() * std::pow(2.0f, -(float) dy * fine / 90.0f));
        if (onCommit) onCommit();
    }
    void mouseUp(const juce::MouseEvent&) override { if (dragging && band >= 0) { endDrag(); dragging = false; done(); } }
    void mouseDoubleClick(const juce::MouseEvent& e) override {
        const int k = hit(e.getPosition()); if ((k != 0 && k != 1 && k != 8) || band < 0) return;
        editId = k; auto rc = k == 0 ? fq() : (k == 8 ? gr() : qr()); editor = std::make_unique<juce::TextEditor>();
        editor->setBounds(rc); editor->setFont(mono(12.0f)); editor->setJustification(juce::Justification::centred); editor->setSelectAllWhenFocused(true);
        editor->setText(k == 0 ? juce::String(plot.bands()[(size_t) band].freq, 1) : (k == 8 ? juce::String(stream == 1 ? plot.bands()[(size_t) band].nG : plot.bands()[(size_t) band].tG, 1) : juce::String(plot.bands()[(size_t) band].q, 3)), false);
        editor->addListener(this); addAndMakeVisible(*editor); editor->grabKeyboardFocus(); editor->selectAll();
    }

private:
    ParamSet& ps; PlotComponent& plot; int hot = -1, lastY = 0, dragId = 0, editId = 0; bool dragging = false;
    std::unique_ptr<juce::TextEditor> editor;

    bool hasG() const { return band >= 0 && plot.bands()[(size_t) band].type <= 2; }
    juce::Rectangle<int> bodyR() const { return { 0, arrowSide == 1 ? kArrow : 0, kW, hasG() ? kBodyG : kBody }; }
    juce::Rectangle<int> gr() const { return { 6, bt() + 19, kW - 12, 17 }; }
    int bt() const { return bodyR().getY(); }
    juce::Rectangle<int> pw() const { return { 3, bt() + 2, 18, 17 }; }
    juce::Rectangle<int> fq() const { return { 21, bt() + 2, 64, 17 }; }
    juce::Rectangle<int> hp() const { return { 85, bt() + 2, 18, 17 }; }
    juce::Rectangle<int> cl() const { return { 103, bt() + 2, 18, 17 }; }
    int rowY(int r) const { return bt() + 19 + 17 * (r + (hasG() ? 1 : 0)); }   // r = 0 Q, 1 type row (one lower when the Gain row exists)
    juce::Rectangle<int> qr() const { return { 6, rowY(0), kW - 12, 17 }; }
    juce::Rectangle<int> ty() const { return { 3, rowY(1), 87, 17 }; }
    juce::Rectangle<int> st() const { return { 90, rowY(1), 12, 17 }; }
    juce::Rectangle<int> ch() const { return { 102, rowY(1), 19, 17 }; }
    int hit(juce::Point<int> p) const {
        if (hasG() && gr().contains(p)) return 8; if (pw().contains(p)) return 2; if (hp().contains(p)) return 3; if (cl().contains(p)) return 4; if (fq().contains(p)) return 0; if (qr().contains(p)) return 1;
        const auto& b = plot.bands()[(size_t) std::max(0, band)]; if (ty().contains(p)) return 5; if ((b.type == 3 || b.type == 4) && st().contains(p)) return 6; if (ch().contains(p)) return 7;
        return -1;
    }
    void endDrag() { auto& h = ps.b[(size_t) band]; if (dragId == 2) { if (stream != 1) h.tGain.end(); if (stream != 0) h.nGain.end(); } else (dragId == 0 ? h.freq : h.q).end(); }
    static void headphones(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) {
        g.setColour(c); juce::Path a; a.addCentredArc(r.getCentreX(), r.getCentreY() + 0.5f, r.getWidth() * 0.5f - 0.5f, r.getHeight() * 0.5f - 0.8f, 0.0f, -1.5708f, 1.5708f, true);
        g.strokePath(a, juce::PathStrokeType(1.3f));
        const float cw = 3.2f, ch2 = r.getHeight() * 0.40f;
        g.fillRoundedRectangle(r.getX() - 0.3f, r.getCentreY() + 0.6f, cw, ch2, 1.2f); g.fillRoundedRectangle(r.getRight() - cw + 0.3f, r.getCentreY() + 0.6f, cw, ch2, 1.2f);
    }
    void typeMenu() {
        const auto& p = pal(); const int cur = band >= 0 ? ps.b[(size_t) band].type.getInt() : 0; juce::PopupMenu m;
        juce::Component::SafePointer<NodeBubble> sp(this);
        for (const int t : { 0, 1, 3, 2, 4, 5 }) {   // Bell, Low Shelf, Low Cut, High Shelf, High Cut, Notch
            juce::PopupMenu::Item it(PlotComponent::typeName(t)); it.setTicked(cur == t);
            icons::setShapeMenuItem(it, PlotComponent::typeName(t), t, cur == t ? p.amber : p.text2);
            it.setAction([sp, t] { if (sp == nullptr || sp->band < 0) return; auto& h = sp->ps.b[(size_t) sp->band]; setBandType(h, t); h.on.commitBool(true); sp->done(); });
            m.addItem(std::move(it));
        }
        if (band >= 0 && (ps.b[(size_t) band].type.getInt() == 3 || ps.b[(size_t) band].type.getInt() == 4)) {   // quick slopes for Low Cut / High Cut
            m.addSeparator(); m.addSectionHeader(prefs().ro ? juce::String::fromUTF8("Pant\304\203") : "Slope");
            const int curSl = ps.b[(size_t) band].slope.getInt();
            for (int db : { 12, 24, 48 }) { int idx = 1; for (int i = 0; i < eq::kNumSlopes; ++i) if (eq::kSlopeDb[i] == db) idx = i;
                m.addItem(juce::String(db) + " dB/oct", true, curSl == idx, [sp, idx] { if (sp == nullptr || sp->band < 0) return; auto& s = *sp;
                    for (int i = 0; i < kNumBands; ++i) if ((i == s.band || s.plot.isMulti(i)) && (s.ps.b[(size_t) i].type.getInt() == 3 || s.ps.b[(size_t) i].type.getInt() == 4)) s.ps.b[(size_t) i].slope.commit((float) idx);
                    s.done(); }); }
        }
        fidiu::ui::showMenuIn(m, juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(localAreaToGlobal(ty())).withMinimumWidth(150));
    }
    void stepSlope(int d) {
        if (band < 0) return; auto& h = ps.b[(size_t) band]; const int cur = h.slope.getInt(); int r = 0; for (int i = 0; i < eq::kNumSlopes; ++i) if (eq::kSlopeOrder[i] == cur) r = i;
        r = juce::jlimit(0, eq::kNumSlopes - 1, r + d); h.slope.commit((float) eq::kSlopeOrder[r]); done();
    }
    void done() { if (onCommit) onCommit(); }

    void finish(bool apply) {
        if (!editor) return; const auto txt = editor->getText(); auto ed = std::move(editor);
        if (apply && band >= 0) {
            if (editId == 0) { double v = 0; if (parseFreq(txt, v)) ps.b[(size_t) band].freq.commit((float) v); }
            else if (editId == 8) { auto& hb = ps.b[(size_t) band]; const float v = juce::jlimit(-30.0f, 30.0f, (float) txt.trim().replace(",", ".").getDoubleValue()); if (stream != 1) hb.tGain.commit(v); if (stream != 0) hb.nGain.commit(v); }
            else { const double v = txt.trim().replace(",", ".").getDoubleValue(); if (v > 0.0) ps.b[(size_t) band].q.commit((float) v); }
        }
        removeChildComponent(ed.get()); done();
    }
    void textEditorReturnKeyPressed(juce::TextEditor&) override { juce::MessageManager::callAsync([this, sp = juce::Component::SafePointer<NodeBubble>(this)] { if (sp) sp->finish(true); }); }
    void textEditorEscapeKeyPressed(juce::TextEditor&) override { juce::MessageManager::callAsync([this, sp = juce::Component::SafePointer<NodeBubble>(this)] { if (sp) sp->finish(false); }); }
    void textEditorFocusLost(juce::TextEditor&) override { juce::MessageManager::callAsync([this, sp = juce::Component::SafePointer<NodeBubble>(this)] { if (sp) sp->finish(false); }); }   // click outside = cancel
};

} // namespace fidiu::ui
