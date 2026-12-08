#pragma once
// Pro-Q-style quick-edit bubble that floats next to a node: dyn power, frequency, solo T/N, close,
// Transient / Tonal gain, Q, and band-type stepper. Shown near the cursor / on creation, fades ~2 s after leaving.
#include "Theme.h"
#include "Params.h"
#include "Widgets.h"
#include "PlotComponent.h"

namespace fidiu::ui {

class NodeBubble : public juce::Component, private juce::TextEditor::Listener {
public:
    static constexpr int kW = 250, kH = 74;   // compact Pro-Q 4 style capsule: 2 rows
    std::function<void()> onCommit;

    NodeBubble(ParamSet& s, PlotComponent& p) : ps(s), plot(p) { setOpaque(false); setVisible(false); setAlpha(0.0f); }

    int band = -1;
    bool wantShown = false;
    bool isEditing() const { return editor != nullptr; }
    // nodes win over the bubble: near any other node (or the paired T / N node) the click falls through to the plot
    bool hitTest(int x, int y) override {
        if (band >= 0 && !isEditing()) {
            const auto p = juce::Point<float>((float) (getX() + x), (float) (getY() + y)) - plot.getPosition().toFloat();
            for (auto& o : plot.otherHandlePoints(band)) if (o.getDistanceFrom(p) < 16.0f) return false;
        }
        return juce::Component::hitTest(x, y);
    }
    bool busy() const { return editor != nullptr || dragging >= 0; }
    ~NodeBubble() override { if (dragging >= 0 && band >= 0) { phOf(dragging).end(); dragging = -1; } }
    void cancelInteraction() { if (dragging >= 0 && band >= 0) { phOf(dragging).end(); } dragging = -1; }

    void tick() {
        const float tgt = wantShown ? (isMouseOver(true) || busy() ? 1.0f : 0.86f) : 0.0f; float a = getAlpha();
        a += (tgt - a) * 0.28f; if (std::abs(tgt - a) < 0.02f) a = tgt;
        setAlpha(a); const bool vis = a > 0.01f || wantShown; if (vis != isVisible()) setVisible(vis);
        if (isVisible()) repaint();
    }

    void paint(juce::Graphics& g) override {
        if (band < 0) return; const auto& p = pal(); const auto& h = ps.b[(size_t) band]; const auto& b = plot.bands()[(size_t) band];
        auto r = getLocalBounds().toFloat().reduced(1.0f);
        g.setColour(juce::Colours::black.withAlpha(0.40f)); g.fillRoundedRectangle(r.translated(0, 2.0f), 8.0f);
        g.setColour(p.light ? p.panel.withAlpha(0.95f) : juce::Colour(0xe012141a)); g.fillRoundedRectangle(r, 8.0f);   // rgba(18,20,26,0.88)
        g.setColour(juce::Colours::white.withAlpha(p.light ? 0.0f : 0.10f)); if (p.light) g.setColour(p.line2); g.drawRoundedRectangle(r, 8.0f, 1.0f);
        const bool on = h.on.getBool(); const bool both = h.soloT.getBool() && h.soloN.getBool();
        auto hl = [&](juce::Rectangle<int> rc, int id) { if (hot == id) { g.setColour(juce::Colours::white.withAlpha(p.light ? 0.0f : 0.08f)); if (p.light) g.setColour(p.raise); g.fillRoundedRectangle(rc.toFloat(), 6.0f); } };
        // row 1: [Bypass | Freq | Solo | More | x]
        hl(pw(), 20); icons::power(g, pw().toFloat().reduced(6.0f), on ? p.green : p.coral, 1.8f);
        hl(fq(), 0); g.setColour(p.text); g.setFont(mono(13.5f)); g.drawText(fmtHz(b.freq), fq(), juce::Justification::centred);
        { auto hr = hp().toFloat(); if (both) { g.setColour(p.green); g.fillRoundedRectangle(hr, 6.0f); } else hl(hp(), 24); headphones(g, hr.reduced(5.5f), both ? p.bg : p.text); }
        solo(g, st().toFloat(), "T", h.soloT.getBool() && !both, transColour(p), both ? h.soloT.getBool() : false); solo(g, sn().toFloat(), "N", h.soloN.getBool() && !both, p.sky, both ? h.soloN.getBool() : false);
        hl(tp(), 10); g.setColour(p.text2); g.setFont(uiBold(15.0f)); g.drawText(juce::String::fromUTF8("\342\213\257"), tp(), juce::Justification::centred);   // "..." opens the full band menu
        g.setColour(hot == 23 ? p.coral : p.text2); g.setFont(uiBold(16.0f)); g.drawText(juce::String::fromUTF8("\303\227"), cl(), juce::Justification::centred);
        // row 2: [T gain | N gain | Q] - plain values, no boxes
        const bool gain = hasGain(b.type);
        hl(gt(), 1); hl(gn(), 2); hl(fqq(), 3);
        g.setFont(mono(13.0f));
        g.setColour(gain ? transColour(p) : p.text3); g.drawText(gain ? "T " + fmtDb(b.tG) : juce::String("T --"), gt(), juce::Justification::centred);
        g.setColour(gain ? p.sky : p.text3); g.drawText(gain ? "N " + fmtDb(b.nG) : juce::String("N --"), gn(), juce::Justification::centred);
        g.setColour(p.text); g.drawText("Q " + juce::String(b.q, 2), fqq(), juce::Justification::centred);
    }

    void mouseMove(const juce::MouseEvent& e) override { const int h = hit(e.getPosition()); if (h != hot) { hot = h; repaint(); } }
    void mouseExit(const juce::MouseEvent&) override { hot = -1; repaint(); }

    void mouseDown(const juce::MouseEvent& e) override {
        if (band < 0) return; auto& h = ps.b[(size_t) band]; if (e.mods.isPopupMenu()) { typeMenu(); return; } const int k = hit(e.getPosition()); lastY = e.getScreenY(); moved = false; dragging = -1;
        switch (k) {
            case 20: toggleBandOn(h); done(); break;
            case 24: { const bool cur = h.soloT.getBool() && h.soloN.getBool(); for (auto& x : ps.b) { x.soloT.commitBool(false); x.soloN.commitBool(false); } h.soloT.commitBool(!cur); h.soloN.commitBool(!cur); done(); break; }
            case 21: soloX(true); break;
            case 22: soloX(false); break;
            case 23: plot.selectOnly(band); plot.removeSelected(); band = -1; wantShown = false; break;
            case 10: typeMenu(); break;
            case 0: case 1: case 2: case 3: { dragging = k; phOf(k).begin(); break; }
            default: break;
        }
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (dragging < 0 || band < 0) return; const int dy = e.y - lastY; if (dy == 0) return; lastY = e.getScreenY(); moved = true;
        const float fine = e.mods.isCtrlDown() ? 0.2f : 1.0f; auto ph = phOf(dragging);
        switch (dragging) {
            case 0: ph.set(ph.get() * std::pow(2.0f, -(float) dy * fine / 90.0f)); break;
            case 1: case 2: if (hasGain(plot.bands()[(size_t) band].type)) ph.set(ph.get() - (float) dy * 0.08f * fine); break;
            case 3: ph.set(ph.get() * std::pow(2.0f, -(float) dy * fine / 70.0f)); break;
        }
        if (onCommit) onCommit();
    }
    void mouseUp(const juce::MouseEvent&) override {
        if (dragging >= 0) { phOf(dragging).end(); dragging = -1; done(); }
    }
    void mouseDoubleClick(const juce::MouseEvent& e) override {
        const int k = hit(e.getPosition()); if (k < 0 || k > 3 || band < 0) return;
        if ((k == 1 || k == 2) && !hasGain(plot.bands()[(size_t) band].type)) return;
        auto rc = rectOf(k); editor = std::make_unique<juce::TextEditor>(); editField = k;
        editor->setBounds(rc); editor->setFont(mono(12.0f)); editor->setJustification(juce::Justification::centred); editor->setSelectAllWhenFocused(true);
        editor->setText(k == 0 ? juce::String(plot.bands()[(size_t) band].freq, 1) : juce::String(phOf(k).get(), k == 3 ? 3 : 1), false);
        editor->addListener(this); addAndMakeVisible(*editor); editor->grabKeyboardFocus(); editor->selectAll();
    }

private:
    ParamSet& ps; PlotComponent& plot; int hot = -1, dragging = -1, lastY = 0, editField = -1; bool moved = false;
    std::unique_ptr<juce::TextEditor> editor;

    juce::Rectangle<int> pw() const { return { 8, 6, 26, 28 }; }
    juce::Rectangle<int> fq() const { return { 38, 6, 76, 28 }; }
    juce::Rectangle<int> hp() const { return { 118, 6, 26, 28 }; }
    juce::Rectangle<int> st() const { return { 146, 8, 22, 24 }; }
    juce::Rectangle<int> sn() const { return { 170, 8, 22, 24 }; }
    juce::Rectangle<int> tp() const { return { 196, 6, 22, 28 }; }
    juce::Rectangle<int> cl() const { return { 220, 6, 22, 28 }; }
    juce::Rectangle<int> gt() const { return { 8, 38, 76, 28 }; }
    juce::Rectangle<int> gn() const { return { 88, 38, 76, 28 }; }
    juce::Rectangle<int> fqq() const { return { 168, 38, 74, 28 }; }
    juce::Rectangle<int> rectOf(int k) const { return k == 0 ? fq() : k == 1 ? gt() : k == 2 ? gn() : fqq(); }
    int hit(juce::Point<int> p) const {
        if (hp().contains(p)) return 24; if (pw().contains(p)) return 20; if (st().contains(p)) return 21; if (sn().contains(p)) return 22; if (cl().contains(p)) return 23;
        if (fq().contains(p)) return 0; if (gt().contains(p)) return 1; if (gn().contains(p)) return 2; if (fqq().contains(p)) return 3;
        if (tp().contains(p)) return 10; return -1;
    }
    PH phOf(int k) const { auto& h = ps.b[(size_t) band]; return k == 0 ? h.freq : k == 1 ? h.tGain : k == 2 ? h.nGain : h.q; }
    void field(juce::Graphics& g, juce::Rectangle<int> r, const juce::String& t, juce::Colour c, int id) {
        const auto& p = pal(); auto rf = r.toFloat();
        g.setColour(hot == id ? p.raise : p.panel2); g.fillRoundedRectangle(rf, 6.0f);
        g.setColour(c); g.setFont(mono(14.0f)); g.drawText(t, r.reduced(8, 0), id == 3 ? juce::Justification::centredLeft : juce::Justification::centred);
    }
    void solo(juce::Graphics& g, juce::Rectangle<float> r, const char* t, bool on, juce::Colour c, bool ring) {
        const auto& p = pal(); g.setColour(on ? c : juce::Colours::white.withAlpha(p.light ? 0.0f : 0.07f)); if (!on && p.light) g.setColour(p.panel2); g.fillRoundedRectangle(r, 6.0f);
        if (ring) { g.setColour(c); g.drawRoundedRectangle(r, 6.0f, 1.4f); }
        g.setColour(on ? p.bg : p.text); g.setFont(uiBold(12.0f)); g.drawText(t, r, juce::Justification::centred);
    }
    static void headphones(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) {
        g.setColour(c); juce::Path a; a.addCentredArc(r.getCentreX(), r.getCentreY() + 1.0f, r.getWidth() * 0.5f - 0.5f, r.getHeight() * 0.5f - 1.0f, 0.0f, -1.5708f, 1.5708f, true);
        g.strokePath(a, juce::PathStrokeType(1.8f));
        const float cw = 4.2f, ch = r.getHeight() * 0.42f;
        g.fillRoundedRectangle(r.getX() - 0.5f, r.getCentreY() + 1.0f, cw, ch, 1.6f); g.fillRoundedRectangle(r.getRight() - cw + 0.5f, r.getCentreY() + 1.0f, cw, ch, 1.6f);
    }
    void soloX(bool t) {
        const bool cur = t ? ps.b[(size_t) band].soloT.getBool() : ps.b[(size_t) band].soloN.getBool();
        for (auto& x : ps.b) { x.soloT.commitBool(false); x.soloN.commitBool(false); }
        (t ? ps.b[(size_t) band].soloT : ps.b[(size_t) band].soloN).commitBool(!cur); done();
    }
    void typeMenu() { plot.openBandMenu(band, localAreaToGlobal(tp())); }   // dropdown continues with the full node (right-click) menu
    void stepType(int d) { auto& h = ps.b[(size_t) band]; setBandType(h, (h.type.getInt() + d + 6) % 6); done(); }
    void done() { if (onCommit) onCommit(); }

    void finish(bool apply) {
        if (!editor) return; const auto txt = editor->getText(); const int k = editField; auto ed = std::move(editor);
        if (apply && band >= 0) {
            double v = 0; bool ok = true;
            if (k == 0) ok = parseFreq(txt, v); else v = txt.retainCharacters("0123456789.-+").getDoubleValue();
            if (ok) phOf(k).commit((float) v);
        }
        removeChildComponent(ed.get()); done();
    }
    void textEditorReturnKeyPressed(juce::TextEditor&) override { juce::MessageManager::callAsync([this, sp = juce::Component::SafePointer<NodeBubble>(this)] { if (sp) sp->finish(true); }); }
    void textEditorEscapeKeyPressed(juce::TextEditor&) override { juce::MessageManager::callAsync([this, sp = juce::Component::SafePointer<NodeBubble>(this)] { if (sp) sp->finish(false); }); }
    void textEditorFocusLost(juce::TextEditor&) override { juce::MessageManager::callAsync([this, sp = juce::Component::SafePointer<NodeBubble>(this)] { if (sp) sp->finish(true); }); }
};

} // namespace fidiu::ui
