#pragma once
// Quick-edit bubble that floats next to a node. Deliberately small: the band panel is the main editor, the bubble only offers
// the frequency read-out / entry, the solo (headphones) and the T+N lock (padlock).
#include "Theme.h"
#include "Params.h"
#include "Widgets.h"
#include "PlotComponent.h"

namespace fidiu::ui {

class NodeBubble : public juce::Component, private juce::TextEditor::Listener {
public:
    static constexpr int kW = 150, kH = 38;   // one row: [frequency | solo | lock]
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
    bool busy() const { return editor != nullptr || dragging; }
    ~NodeBubble() override { if (dragging && band >= 0) { ps.b[(size_t) band].freq.end(); dragging = false; } }
    void cancelInteraction() { if (dragging && band >= 0) { ps.b[(size_t) band].freq.end(); } dragging = false; }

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
        g.setColour(p.light ? p.panel.withAlpha(0.95f) : juce::Colour(0xe012141a)); g.fillRoundedRectangle(r, 8.0f);
        g.setColour(juce::Colours::white.withAlpha(p.light ? 0.0f : 0.10f)); if (p.light) g.setColour(p.line2); g.drawRoundedRectangle(r, 8.0f, 1.0f);
        const bool both = h.soloT.getBool() && h.soloN.getBool(); const bool lk = h.lock.getBool();
        auto hl = [&](juce::Rectangle<int> rc, int id) { if (hot == id) { g.setColour(juce::Colours::white.withAlpha(p.light ? 0.0f : 0.08f)); if (p.light) g.setColour(p.raise); g.fillRoundedRectangle(rc.toFloat(), 6.0f); } };
        hl(fq(), 0); g.setColour(p.text); g.setFont(mono(13.5f)); g.drawText(fmtHz(b.freq), fq(), juce::Justification::centred);
        { auto hr = hp().toFloat(); if (both) { g.setColour(p.green); g.fillRoundedRectangle(hr, 6.0f); } else hl(hp(), 24); headphones(g, hr.reduced(5.5f), both ? p.bg : p.text); }
        { auto lr = lk_().toFloat(); if (lk) { g.setColour(p.amber.withAlpha(0.22f)); g.fillRoundedRectangle(lr, 6.0f); } else hl(lk_(), 25); PlotComponent::padlock(g, lr, lk ? p.amber : p.text2, lk); }
    }

    void mouseMove(const juce::MouseEvent& e) override { const int h = hit(e.getPosition()); if (h != hot) { hot = h; repaint(); } }
    void mouseExit(const juce::MouseEvent&) override { hot = -1; repaint(); }

    void mouseDown(const juce::MouseEvent& e) override {
        if (band < 0) return; auto& h = ps.b[(size_t) band]; if (e.mods.isPopupMenu()) { typeMenu(); return; } const int k = hit(e.getPosition()); lastY = e.getScreenY(); dragging = false;
        switch (k) {
            case 24: { const bool cur = h.soloT.getBool() && h.soloN.getBool(); for (auto& x : ps.b) { x.soloT.commitBool(false); x.soloN.commitBool(false); } h.soloT.commitBool(!cur); h.soloN.commitBool(!cur); done(); break; }
            case 25: plot.toggleLock(band, -1); done(); break;
            case 0: dragging = true; h.freq.begin(); break;
            default: break;
        }
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (!dragging || band < 0) return; const int dy = e.y - lastY; if (dy == 0) return; lastY = e.getScreenY();
        const float fine = e.mods.isCtrlDown() ? 0.2f : 1.0f; auto ph = ps.b[(size_t) band].freq;
        ph.set(ph.get() * std::pow(2.0f, -(float) dy * fine / 90.0f));
        if (onCommit) onCommit();
    }
    void mouseUp(const juce::MouseEvent&) override {
        if (dragging && band >= 0) { ps.b[(size_t) band].freq.end(); dragging = false; done(); }
    }
    void mouseDoubleClick(const juce::MouseEvent& e) override {
        if (hit(e.getPosition()) != 0 || band < 0) return;
        auto rc = fq(); editor = std::make_unique<juce::TextEditor>();
        editor->setBounds(rc); editor->setFont(mono(12.0f)); editor->setJustification(juce::Justification::centred); editor->setSelectAllWhenFocused(true);
        editor->setText(juce::String(plot.bands()[(size_t) band].freq, 1), false);
        editor->addListener(this); addAndMakeVisible(*editor); editor->grabKeyboardFocus(); editor->selectAll();
    }

private:
    ParamSet& ps; PlotComponent& plot; int hot = -1, lastY = 0; bool dragging = false;
    std::unique_ptr<juce::TextEditor> editor;

    juce::Rectangle<int> fq() const { return { 6, 5, 82, 28 }; }
    juce::Rectangle<int> hp() const { return { 92, 5, 26, 28 }; }
    juce::Rectangle<int> lk_() const { return { 120, 5, 26, 28 }; }
    int hit(juce::Point<int> p) const {
        if (hp().contains(p)) return 24; if (lk_().contains(p)) return 25; if (fq().contains(p)) return 0; return -1;
    }
    static void headphones(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) {
        g.setColour(c); juce::Path a; a.addCentredArc(r.getCentreX(), r.getCentreY() + 1.0f, r.getWidth() * 0.5f - 0.5f, r.getHeight() * 0.5f - 1.0f, 0.0f, -1.5708f, 1.5708f, true);
        g.strokePath(a, juce::PathStrokeType(1.8f));
        const float cw = 4.2f, ch = r.getHeight() * 0.42f;
        g.fillRoundedRectangle(r.getX() - 0.5f, r.getCentreY() + 1.0f, cw, ch, 1.6f); g.fillRoundedRectangle(r.getRight() - cw + 0.5f, r.getCentreY() + 1.0f, cw, ch, 1.6f);
    }
    void typeMenu() { plot.openBandMenu(band, localAreaToGlobal(fq())); }   // right-click: the full node menu
    void done() { if (onCommit) onCommit(); }

    void finish(bool apply) {
        if (!editor) return; const auto txt = editor->getText(); auto ed = std::move(editor);
        if (apply && band >= 0) { double v = 0; if (parseFreq(txt, v)) ps.b[(size_t) band].freq.commit((float) v); }
        removeChildComponent(ed.get()); done();
    }
    void textEditorReturnKeyPressed(juce::TextEditor&) override { juce::MessageManager::callAsync([this, sp = juce::Component::SafePointer<NodeBubble>(this)] { if (sp) sp->finish(true); }); }
    void textEditorEscapeKeyPressed(juce::TextEditor&) override { juce::MessageManager::callAsync([this, sp = juce::Component::SafePointer<NodeBubble>(this)] { if (sp) sp->finish(false); }); }
    void textEditorFocusLost(juce::TextEditor&) override { juce::MessageManager::callAsync([this, sp = juce::Component::SafePointer<NodeBubble>(this)] { if (sp) sp->finish(true); }); }
};

} // namespace fidiu::ui
