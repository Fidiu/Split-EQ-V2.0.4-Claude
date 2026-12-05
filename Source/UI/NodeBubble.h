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
    static constexpr int kW = 212, kH = 92;
    std::function<void()> onCommit;

    NodeBubble(ParamSet& s, PlotComponent& p) : ps(s), plot(p) { setOpaque(false); setVisible(false); setAlpha(0.0f); }

    int band = -1;
    bool wantShown = false;
    bool isEditing() const { return editor != nullptr; }
    bool busy() const { return editor != nullptr || dragging >= 0; }

    void tick() {
        const float tgt = wantShown ? (isMouseOver(true) || busy() ? 1.0f : 0.86f) : 0.0f; float a = getAlpha();
        a += (tgt - a) * 0.28f; if (std::abs(tgt - a) < 0.02f) a = tgt;
        setAlpha(a); const bool vis = a > 0.01f || wantShown; if (vis != isVisible()) setVisible(vis);
        if (isVisible()) repaint();
    }

    void paint(juce::Graphics& g) override {
        if (band < 0) return; const auto& p = pal(); const auto& h = ps.b[(size_t) band]; const auto& b = plot.bands()[(size_t) band];
        auto r = getLocalBounds().toFloat().reduced(1.0f);
        g.setColour(juce::Colours::black.withAlpha(0.45f)); g.fillRoundedRectangle(r.translated(0, 2.0f), 10.0f);
        g.setColour(p.panel.withAlpha(0.97f)); g.fillRoundedRectangle(r, 10.0f);
        g.setColour(p.line2); g.drawRoundedRectangle(r, 10.0f, 1.0f);
        const bool dyn = h.dynT.on.getBool() || h.dynN.on.getBool();
        // row 1
        icons::power(g, pw().toFloat(), dyn ? p.green : p.text3);
        field(g, fq(), fmtHz(b.freq) + " ", p.text, 0);
        solo(g, st().toFloat(), "T", h.soloT.getBool(), p.amber); solo(g, sn().toFloat(), "N", h.soloN.getBool(), p.sky);
        g.setColour(p.text2); g.setFont(uiBold(15.0f)); g.drawText("x", cl(), juce::Justification::centred);
        // row 2
        const bool gain = hasGain(b.type);
        field(g, gt(), gain ? "T " + fmtDb(b.tG) : juce::String("T --"), gain ? p.amber : p.text3, 1);
        field(g, gn(), gain ? "N " + fmtDb(b.nG) : juce::String("N --"), gain ? p.sky : p.text3, 2);
        // row 3
        field(g, fqq(), "Q: " + juce::String(b.q, 3), p.text, 3);
        g.setColour(p.text3); g.setFont(ui(9.5f)); g.drawText("Ctrl", fqq().withTrimmedLeft(86), juce::Justification::centredLeft);
        g.setColour(hot == 10 ? p.text : p.text2); g.setFont(uiBold(13.0f)); g.drawText("^", up(), juce::Justification::centred);
        g.setColour(hot == 11 ? p.text : p.text2); g.drawText("v", dn(), juce::Justification::centred);
        g.setColour(p.text2); g.setFont(ui(10.5f)); g.drawText(PlotComponent::typeName(b.type), nm(), juce::Justification::centred);
    }

    void mouseMove(const juce::MouseEvent& e) override { const int h = hit(e.getPosition()); if (h != hot) { hot = h; repaint(); } }
    void mouseExit(const juce::MouseEvent&) override { hot = -1; repaint(); }

    void mouseDown(const juce::MouseEvent& e) override {
        if (band < 0) return; auto& h = ps.b[(size_t) band]; const int k = hit(e.getPosition()); lastY = e.getScreenY(); moved = false; dragging = -1;
        switch (k) {
            case 20: { const bool on = !(h.dynT.on.getBool() || h.dynN.on.getBool()); h.dynT.on.commitBool(on); h.dynN.on.commitBool(on); done(); break; }
            case 21: soloX(true); break;
            case 22: soloX(false); break;
            case 23: plot.selectOnly(band); plot.removeSelected(); break;
            case 10: stepType(-1); break;
            case 11: stepType(1); break;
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

    juce::Rectangle<int> pw() const { return { 8, 6, 24, 24 }; }
    juce::Rectangle<int> fq() const { return { 36, 6, 86, 24 }; }
    juce::Rectangle<int> st() const { return { 126, 8, 24, 20 }; }
    juce::Rectangle<int> sn() const { return { 152, 8, 24, 20 }; }
    juce::Rectangle<int> cl() const { return { 182, 6, 24, 24 }; }
    juce::Rectangle<int> gt() const { return { 8, 34, 96, 24 }; }
    juce::Rectangle<int> gn() const { return { 108, 34, 96, 24 }; }
    juce::Rectangle<int> fqq() const { return { 8, 62, 120, 24 }; }
    juce::Rectangle<int> up() const { return { 128, 62, 22, 24 }; }
    juce::Rectangle<int> nm() const { return { 150, 62, 34, 24 }; }
    juce::Rectangle<int> dn() const { return { 184, 62, 22, 24 }; }
    juce::Rectangle<int> rectOf(int k) const { return k == 0 ? fq() : k == 1 ? gt() : k == 2 ? gn() : fqq(); }
    int hit(juce::Point<int> p) const {
        if (pw().contains(p)) return 20; if (st().contains(p)) return 21; if (sn().contains(p)) return 22; if (cl().contains(p)) return 23;
        if (fq().contains(p)) return 0; if (gt().contains(p)) return 1; if (gn().contains(p)) return 2; if (fqq().contains(p)) return 3;
        if (up().contains(p)) return 10; if (dn().contains(p)) return 11; return -1;
    }
    PH phOf(int k) const { auto& h = ps.b[(size_t) band]; return k == 0 ? h.freq : k == 1 ? h.tGain : k == 2 ? h.nGain : h.q; }
    void field(juce::Graphics& g, juce::Rectangle<int> r, const juce::String& t, juce::Colour c, int id) {
        const auto& p = pal(); auto rf = r.toFloat();
        g.setColour(hot == id ? p.raise : p.panel2); g.fillRoundedRectangle(rf, 5.0f);
        g.setColour(c); g.setFont(mono(12.0f)); g.drawText(t, r.reduced(6, 0), id == 3 ? juce::Justification::centredLeft : juce::Justification::centred);
    }
    void solo(juce::Graphics& g, juce::Rectangle<float> r, const char* t, bool on, juce::Colour c) {
        const auto& p = pal(); g.setColour(on ? c : p.panel2); g.fillRoundedRectangle(r, 5.0f);
        g.setColour(on ? p.bg : p.text2); g.setFont(uiBold(10.5f)); g.drawText(t, r, juce::Justification::centred);
    }
    void soloX(bool t) {
        const bool cur = t ? ps.b[(size_t) band].soloT.getBool() : ps.b[(size_t) band].soloN.getBool();
        for (auto& x : ps.b) { x.soloT.commitBool(false); x.soloN.commitBool(false); }
        (t ? ps.b[(size_t) band].soloT : ps.b[(size_t) band].soloN).commitBool(!cur); done();
    }
    void stepType(int d) { auto& h = ps.b[(size_t) band]; h.type.commit((float) ((h.type.getInt() + d + 6) % 6)); done(); }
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
