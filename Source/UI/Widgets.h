#pragma once
#include "PaintProf.h"
// Fidiu Split EQ V2.0.4 - widget set: knob, buttons, segmented control, slider, popover card, look-and-feel.
#include <juce_gui_basics/juce_gui_basics.h>
#include "Theme.h"
#include "UiPrefs.h"
#include "Params.h"
#include <functional>
#include <atomic>

namespace fidiu::ui {

inline Palette& pal() { static Palette p = makePalette(kDefaultThemeIndex); return p; }

// ---- Knob drag feel (measured on the reference): frequency / Q style (log) parameters move 0.035 octave per pixel, a gain knob moves (display range / 214) dB per pixel
// (0.014 dB per pixel on the 3 dB scale), every other parameter takes 285 px for its full travel; Shift = 6 x finer.
inline std::atomic<float> gDisplayRange{ 12.0f };   // the EQ display range in dB, set by the plot on every tick (read by the gain knobs)
constexpr float kDragOctPerPx = 0.035f, kDragNormPx = 285.0f, kDragGainPx = 214.0f, kDragFine = 1.0f / 6.0f;

// ---- every PopupMenu of the plug-in goes through showMenuIn(): the menu is a CHILD of the editor (never a separate native Win32 window over the OpenGL HWND) and
// a counter tells the editor that a menu is open (no GL frame is requested by the 60 Hz timer meanwhile). The counter is trivially destructible (safe at DLL unload);
// a timestamp guard makes a lost close-callback harmless (the flag expires after 60 s).
inline std::atomic<int> gMenuOpenCount{ 0 };
inline std::atomic<double> gMenuOpenSince{ 0.0 }, gMenuClosedAt{ 0.0 };
inline bool menuClosedWithin(double ms) noexcept { const double c = gMenuClosedAt.load(std::memory_order_relaxed); return c > 0.0 && juce::Time::getMillisecondCounterHiRes() - c < ms; }
// Interface scale (100..200 %): menus and tooltips live on the (unscaled) editor, so their look-and-feel multiplies its pixel sizes by this value.
inline std::atomic<float> gUiScale{ 1.0f };
inline float uiS() noexcept { return gUiScale.load(std::memory_order_relaxed); }
inline int uiPx(int v) noexcept { return (int) std::lround((float) v * uiS()); }
inline bool isMenuOpen() noexcept {
    if (gMenuOpenCount.load(std::memory_order_acquire) <= 0) return false;
    if (juce::Time::getMillisecondCounterHiRes() - gMenuOpenSince.load(std::memory_order_relaxed) > 60000.0) { gMenuOpenCount.store(0, std::memory_order_release); return false; }
    return true;
}
// The editor marks itself with this property: it is the component the OpenGLContext is attached to, so a menu parented to it is painted INTO the GL frame
// (componentPainting) and therefore appears above the GL surface. The top-level component is the host's wrapper and sits BEHIND the GL child window.
inline juce::Component* menuParentFor(juce::Component* c) {
    for (auto* p = c; p != nullptr; p = p->getParentComponent()) if (p->getProperties().contains("fidiuMenuHost")) return p;
    return c != nullptr ? c->getTopLevelComponent() : nullptr;
}
inline void showMenuIn(juce::PopupMenu m, juce::PopupMenu::Options o) {
    if (auto* tc = o.getTargetComponent()) o = o.withParentComponent(menuParentFor(tc));
    if (auto* par = o.getParentComponent()) m.setLookAndFeel(&par->getLookAndFeel());   // the editor carries our look-and-feel: menus no longer fall back to the JUCE default (grey rows, tiny icons, no icon rows)
    gMenuOpenSince.store(juce::Time::getMillisecondCounterHiRes(), std::memory_order_relaxed);
    gMenuOpenCount.fetch_add(1, std::memory_order_acq_rel);
    m.showMenuAsync(o, [](int) { if (gMenuOpenCount.load() > 0) gMenuOpenCount.fetch_sub(1, std::memory_order_acq_rel); gMenuClosedAt.store(juce::Time::getMillisecondCounterHiRes(), std::memory_order_relaxed); });
}
// ---- Right-click on a control = the HOST's parameter menu (automation clip, link to controller, copy / paste / type in value ... whatever the DAW offers).
// Hosts without that menu (or controls without a parameter) get a small menu of our own: reset / copy / paste / type in value.
inline bool hostParamMenu(juce::Component& src, const PH& ph, juce::Point<int> posInSrc, std::function<void()> typeIn = {}) {
    if (! ph.valid()) return false;
    if (auto* ed = src.findParentComponentOfClass<juce::AudioProcessorEditor>())
        if (auto* ctx = ed->getHostContext())
            if (auto menu = ctx->getContextMenuForParameter(ph.p)) {
                gMenuOpenSince.store(juce::Time::getMillisecondCounterHiRes(), std::memory_order_relaxed); gMenuOpenCount.fetch_add(1, std::memory_order_acq_rel);
                menu->showNativeMenu(ed->getLocalPoint(&src, posInSrc));
                if (gMenuOpenCount.load() > 0) gMenuOpenCount.fetch_sub(1, std::memory_order_acq_rel);
                gMenuClosedAt.store(juce::Time::getMillisecondCounterHiRes(), std::memory_order_relaxed);
                return true;
            }
    juce::PopupMenu m; auto* par = ph.p;
    m.addItem(tr("Reset to default", "Resetare la implicit"), [ph] { ph.reset(); });
    m.addItem(tr("Copy value", "Copiaz\304\203 valoarea"), [par] { juce::SystemClipboard::copyTextToClipboard(par->getText(par->getValue(), 32)); });
    m.addItem(tr("Paste value", "Lipe\310\231te valoarea"), [ph, par] { const auto t = juce::SystemClipboard::getTextFromClipboard().trim(); if (t.isNotEmpty()) { ph.begin(); par->setValueNotifyingHost(par->getValueForText(t)); ph.end(); } });
    if (typeIn) m.addItem(tr("Type in value...", "Scrie valoarea..."), typeIn);
    showMenuIn(m, juce::PopupMenu::Options().withTargetComponent(&src).withTargetScreenArea(juce::Rectangle<int>(src.localPointToGlobal(posInSrc), src.localPointToGlobal(posInSrc)).expanded(1)));
    return true;
}
inline void setCurrentTheme(int idx) { pal() = makePalette(idx); }

// ----------------------------------------------------------------------------------------------
// Look & feel: popup menus, text editors and scrollbars in the Pro Studio style
// ----------------------------------------------------------------------------------------------
// dark frosted-glass base colour (#121317) for menus, popovers and the floating band panel; light themes keep their own panel colour
inline juce::Colour frostedBase(bool light, juce::Colour lightFallback) { return light ? lightFallback : juce::Colour(0xff121317); }

class FidiuLookAndFeel : public juce::LookAndFeel_V4 {
public:
    FidiuLookAndFeel() { refreshColours(); }
    void refreshColours() {
        const auto& p = pal();
        setColour(juce::PopupMenu::backgroundColourId, frostedBase(p.light, p.panel2).withAlpha(0xE3 / 255.0f));   // 89 % frosted glass (also makes the menu window non-opaque)
        setColour(juce::PopupMenu::textColourId, p.text);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, p.raise);
        setColour(juce::PopupMenu::highlightedTextColourId, p.text);
        setColour(juce::TextEditor::backgroundColourId, p.bg);
        setColour(juce::TextEditor::textColourId, p.text);
        setColour(juce::TextEditor::outlineColourId, p.line2);
        setColour(juce::TextEditor::focusedOutlineColourId, p.sky);
        setColour(juce::CaretComponent::caretColourId, p.sky);
        setColour(juce::ScrollBar::thumbColourId, p.line2);
        setColour(juce::AlertWindow::backgroundColourId, p.panel);
        setColour(juce::AlertWindow::textColourId, p.text);
        setColour(juce::TextButton::buttonColourId, p.panel2);
        setColour(juce::TextButton::textColourOffId, p.text);
    }
    juce::Font getPopupMenuFont() override { return uiSemi(15.0f * uiS()); }
    // frosted-glass tooltips (same family as the popovers); wrapped at 320 px
    static juce::TextLayout tipLayout(const juce::String& text, float maxW) {
        juce::AttributedString a; a.setJustification(juce::Justification::topLeft); a.append(text, uiSemi(11.5f * uiS()), pal().text);
        juce::TextLayout l; l.createLayout(a, maxW); return l;
    }
    juce::Rectangle<int> getTooltipBounds(const juce::String& text, juce::Point<int> screenPos, juce::Rectangle<int> parentArea) override {
        const auto l = tipLayout(text, 320.0f * uiS());
        const int w = (int) std::ceil(l.getWidth()) + uiPx(20), h = (int) std::ceil(l.getHeight()) + uiPx(14);
        return juce::Rectangle<int>(screenPos.x > parentArea.getCentreX() ? screenPos.x - w - uiPx(12) : screenPos.x + uiPx(14),
                                    screenPos.y + uiPx(24) > parentArea.getBottom() - h ? screenPos.y - h - uiPx(6) : screenPos.y + uiPx(24), w, h).constrainedWithin(parentArea);
    }
    void drawTooltip(juce::Graphics& g, const juce::String& text, int w, int h) override {
        const auto r = juce::Rectangle<float>(0.0f, 0.0f, (float) w, (float) h).reduced(0.5f);
        g.setColour(frostedBase(pal().light, pal().panel2).withAlpha(0xF0 / 255.0f)); g.fillRoundedRectangle(r, 6.0f);
        g.setColour(juce::Colours::white.withAlpha(0.12f)); g.drawRoundedRectangle(r, 6.0f, 1.0f);
        const float s = uiS();
        tipLayout(text, 320.0f * s).draw(g, juce::Rectangle<float>(10.0f * s, 7.0f * s, (float) w - 20.0f * s, (float) h - 14.0f * s));
    }
    juce::Typeface::Ptr getTypefaceForFont(const juce::Font& f) override {
        return f.isBold() ? fonts().bold : fonts().regular;
    }
    void drawPopupMenuBackground(juce::Graphics& g, int w, int h) override {
        const auto& p = pal();
        g.fillAll(frostedBase(p.light, p.panel2).withAlpha(0xE3 / 255.0f));
        g.setColour(p.light ? juce::Colours::black.withAlpha(0.12f) : juce::Colours::white.withAlpha(0.12f)); g.drawRect(0, 0, w, h, 1);
    }
    void drawPopupMenuItem(juce::Graphics& g, const juce::Rectangle<int>& area, bool isSeparator, bool isActive, bool isHighlighted,
                           bool isTicked, bool hasSubMenu, const juce::String& text, const juce::String& shortcutKeyText,
                           const juce::Drawable* icon, const juce::Colour* textColour) override {
        const auto& p = pal();
        if (isSeparator) { g.setColour(p.line2); g.fillRect(area.reduced(uiPx(8), 0).withHeight(1).withY(area.getCentreY())); return; }
        const bool iconRow = text.startsWithChar('\x01');   // filter-type menus: taller rows with a 34 x 20 px icon
        const juce::String label = iconRow ? text.substring(1) : text;
        auto r = area.reduced(uiPx(4), uiPx(1));
        if (isHighlighted && isActive) { g.setColour(p.raise); g.fillRoundedRectangle(r.toFloat(), 5.0f * uiS()); }
        g.setColour(!isActive ? p.text3 : (textColour ? *textColour : p.text));
        g.setFont(uiSemi((iconRow ? 15.5f : 15.0f) * uiS()));
        auto tr = r.reduced(uiPx(8), 0);
        if (isTicked) { g.setColour(p.sky); g.drawText(juce::String::fromUTF8("\342\234\223"), tr.removeFromLeft(uiPx(14)), juce::Justification::centredLeft); }
        else tr.removeFromLeft(uiPx(14));
        if (icon != nullptr) { const int iw = uiPx(iconRow ? 42 : 30); icon->drawWithin(g, tr.removeFromLeft(iw).toFloat().reduced((iconRow ? 4.0f : 2.0f) * uiS(), 2.0f * uiS()), juce::RectanglePlacement::centred, 1.0f); }
        g.setColour(!isActive ? p.text3 : p.text);
        g.drawText(label, tr, juce::Justification::centredLeft);
        if (shortcutKeyText.isNotEmpty()) { g.setColour(p.text3); g.setFont(mono(11.5f * uiS())); g.drawText(shortcutKeyText, tr, juce::Justification::centredRight); }
        if (hasSubMenu) { g.setColour(p.text2); g.drawText(">", tr, juce::Justification::centredRight); }
    }
    void getIdealPopupMenuItemSize(const juce::String& text, bool isSeparator, int standardMenuItemHeight, int& idealWidth, int& idealHeight) override {
        if (isSeparator) { idealWidth = uiPx(50); idealHeight = uiPx(7); return; }   // 1 px rule with 3 px above and below
        if (text.startsWithChar('\x01')) {                                 // filter-type rows: icon 34 x 20 px, text 13 px, rows 28 px
            idealHeight = uiPx(32); idealWidth = (int) uiSemi(15.5f * uiS()).getStringWidthFloat(text.substring(1)) + uiPx(38 + 12); return;
        }
        idealHeight = uiPx(27);                                                  // compact rows
        idealWidth = (int) uiSemi(15.0f * uiS()).getStringWidthFloat(text) + uiPx(40);   // text + check / arrow gutters only: no empty space on the right
        juce::ignoreUnused(standardMenuItemHeight);
    }
    void drawScrollbar(juce::Graphics& g, juce::ScrollBar&, int x, int y, int w, int h, bool isVertical, int thumbStart, int thumbSize, bool, bool) override {
        g.setColour(pal().line2.withAlpha(0.8f));
        if (isVertical) g.fillRoundedRectangle((float) x + 2, (float) thumbStart, (float) w - 4, (float) thumbSize, 3.0f);
        else g.fillRoundedRectangle((float) thumbStart, (float) y + 2, (float) thumbSize, (float) h - 4, 3.0f);
        juce::ignoreUnused(h);
    }
    int getDefaultScrollbarWidth() override { return 9; }
};

// ----------------------------------------------------------------------------------------------
// Icons (vector, drawn with Paths - no image assets)
// ----------------------------------------------------------------------------------------------
namespace icons {
inline void power(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, float th = 1.7f) {
    const auto cx = r.getCentreX(), cy = r.getCentreY(), rad = juce::jmin(r.getWidth(), r.getHeight()) * 0.34f;
    juce::Path p; p.addCentredArc(cx, cy + 0.5f, rad, rad, 0.0f, juce::degreesToRadians(35.0f), juce::degreesToRadians(325.0f), true);
    g.setColour(c); g.strokePath(p, juce::PathStrokeType(th, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.drawLine(cx, cy - rad - 1.0f, cx, cy - 0.5f, th);
}
inline void shape(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, int type) {
    // Filter-type icons (Bell, Low Shelf, High Shelf, Low Cut, High Cut, Notch): drawn in a 26 x 20 design box, fitted into r keeping the aspect ratio.
    // The shelves show both the boost and the cut branch merging into the flat line; the Notch is a Y.
    const float s = juce::jmin(r.getWidth() / 26.0f, r.getHeight() / 20.0f), ox = r.getCentreX() - 13.0f * s, oy = r.getCentreY() - 10.0f * s;
    auto X = [&](float x) { return ox + x * s; }; auto Y = [&](float y) { return oy + y * s; };
    juce::Path p;
    auto M = [&](float x, float y) { p.startNewSubPath(X(x), Y(y)); }; auto L = [&](float x, float y) { p.lineTo(X(x), Y(y)); };
    auto C = [&](float a, float b, float c2, float d, float e, float f) { p.cubicTo(X(a), Y(b), X(c2), Y(d), X(e), Y(f)); };
    switch (type) {
        case 0: M(3, 15); C(8, 15, 8, 5, 13, 5); C(18, 5, 18, 15, 23, 15); break;                                                       // Bell
        case 1: M(3, 5); L(8, 5); C(12, 5, 13, 10, 16, 10); M(3, 15); L(8, 15); C(12, 15, 13, 10, 16, 10); M(16, 10); L(24, 10); break;   // Low Shelf
        case 2: M(24, 5); L(19, 5); C(15, 5, 14, 10, 11, 10); M(24, 15); L(19, 15); C(15, 15, 14, 10, 11, 10); M(11, 10); L(3, 10); break;   // High Shelf
        case 3: M(4, 16); C(7, 16, 8, 6, 12, 6); L(24, 6); break;                                                                       // Low Cut
        case 4: M(3, 6); L(14, 6); C(19, 6, 19, 16, 23, 16); break;                                                                    // High Cut
        default: M(3, 5); C(9, 5, 11, 10, 13, 10); C(15, 10, 17, 5, 23, 5); M(13, 10); L(13, 17); break;                              // Notch
    }
    g.setColour(c); g.strokePath(p, juce::PathStrokeType(juce::jmax(1.5f, 2.0f * juce::jmin(1.0f, s * 1.4f)), juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}
// Menu item for a filter type: marker char (taller row in the look-and-feel) + name, and a 34 x 20 px icon (image 4x, no extra transform: it is fitted once into the row)
inline void setShapeMenuItem(juce::PopupMenu::Item& it, const juce::String& name, int type, juce::Colour c) {
    it.text = juce::String::charToString('\x01') + name;
    juce::Image img(juce::Image::ARGB, 136, 80, true);
    { juce::Graphics gi(img); gi.addTransform(juce::AffineTransform::scale(4.0f)); shape(gi, juce::Rectangle<float>(0.0f, 0.0f, 34.0f, 20.0f), c, type); }
    auto d = std::make_unique<juce::DrawableImage>(); d->setImage(img); it.setImage(std::move(d));
}
inline void chevronDown(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) {
    juce::Path p; p.startNewSubPath(r.getX(), r.getCentreY() - 2); p.lineTo(r.getCentreX(), r.getCentreY() + 2); p.lineTo(r.getRight(), r.getCentreY() - 2);
    g.setColour(c); g.strokePath(p, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}
inline void undo(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, bool redo) {
    juce::Path p; const float s = r.getWidth() / 16.0f; auto X = [&](float x) { return r.getX() + (redo ? 16.0f - x : x) * s; }; auto Y = [&](float y) { return r.getY() + y * s; };
    p.startNewSubPath(X(3), Y(6)); p.lineTo(X(10), Y(6)); p.cubicTo(X(12.2f), Y(6), X(13.5f), Y(7.6f), X(13.5f), Y(9.5f)); p.cubicTo(X(13.5f), Y(11.4f), X(12.2f), Y(13), X(10), Y(13)); p.lineTo(X(6), Y(13));
    p.startNewSubPath(X(5.5f), Y(3.5f)); p.lineTo(X(3), Y(6)); p.lineTo(X(5.5f), Y(8.5f));
    g.setColour(c); g.strokePath(p, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}
inline void pencil(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) {
    const float s = r.getWidth() / 16.0f; juce::Path p; auto X = [&](float x) { return r.getX() + x * s; }; auto Y = [&](float y) { return r.getY() + y * s; };
    p.startNewSubPath(X(2), Y(14)); p.cubicTo(X(5), Y(13), X(6), Y(8), X(9), Y(5));
    p.startNewSubPath(X(9.5f), Y(4.5f)); p.lineTo(X(11.5f), Y(2.5f)); p.lineTo(X(13.5f), Y(4.5f)); p.lineTo(X(11.5f), Y(6.5f)); p.closeSubPath();
    g.setColour(c); g.strokePath(p, juce::PathStrokeType(1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}
inline void piano(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) {
    const float s = r.getWidth() / 16.0f; auto X = [&](float x) { return r.getX() + x * s; }; auto Y = [&](float y) { return r.getY() + y * s; };
    g.setColour(c); g.drawRoundedRectangle(X(2), Y(3), 12 * s, 10 * s, 1.5f * s, 1.4f);
    for (float x : { 5.0f, 8.0f, 11.0f }) g.drawLine(X(x), Y(3), X(x), Y(13), 1.1f);
    for (float x : { 5.0f, 8.0f, 11.0f }) g.drawLine(X(x), Y(3), X(x), Y(8), 2.2f);
}
inline void expand(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) {
    const float s = r.getWidth() / 16.0f; auto X = [&](float x) { return r.getX() + x * s; }; auto Y = [&](float y) { return r.getY() + y * s; };
    juce::Path p; p.startNewSubPath(X(2.5f), Y(6)); p.lineTo(X(2.5f), Y(2.5f)); p.lineTo(X(6), Y(2.5f)); p.startNewSubPath(X(10), Y(2.5f)); p.lineTo(X(13.5f), Y(2.5f)); p.lineTo(X(13.5f), Y(6));
    p.startNewSubPath(X(13.5f), Y(10)); p.lineTo(X(13.5f), Y(13.5f)); p.lineTo(X(10), Y(13.5f)); p.startNewSubPath(X(6), Y(13.5f)); p.lineTo(X(2.5f), Y(13.5f)); p.lineTo(X(2.5f), Y(10));
    g.setColour(c); g.strokePath(p, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}
inline void delta(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) {
    const float s = r.getWidth() / 16.0f; auto X = [&](float x) { return r.getX() + x * s; }; auto Y = [&](float y) { return r.getY() + y * s; };
    juce::Path p; p.startNewSubPath(X(8), Y(2.5f)); p.lineTo(X(14), Y(13)); p.lineTo(X(2), Y(13)); p.closeSubPath();
    g.setColour(c); g.strokePath(p, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}
// Analyze: a small waveform with a magnifying glass (Source > Smart Analyze)
inline void analyze(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) {
    const float s = r.getWidth() / 16.0f; auto X = [&](float x) { return r.getX() + x * s; }; auto Y = [&](float y) { return r.getY() + y * s; };
    juce::Path w; w.startNewSubPath(X(1), Y(8)); w.lineTo(X(3), Y(8)); w.lineTo(X(4.5f), Y(3.5f)); w.lineTo(X(6.5f), Y(12.5f)); w.lineTo(X(8), Y(6.5f)); w.lineTo(X(9), Y(8));
    g.setColour(c); g.strokePath(w, juce::PathStrokeType(1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.drawEllipse(X(8.2f), Y(6.2f), 5.2f * s, 5.2f * s, 1.3f); juce::Path h; h.startNewSubPath(X(12.4f), Y(11.4f)); h.lineTo(X(15), Y(14)); g.strokePath(h, juce::PathStrokeType(1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}
inline void gear(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) {
    const float cx = r.getCentreX(), cy = r.getCentreY(), s = r.getWidth() / 16.0f;
    juce::Path p; const int teeth = 8;
    for (int i = 0; i < teeth; ++i) {
        const float a = juce::MathConstants<float>::twoPi * (float) i / (float) teeth;
        juce::Path t; t.addRoundedRectangle(-1.5f * s, -7.2f * s, 3.0f * s, 3.4f * s, 0.6f * s); t.applyTransform(juce::AffineTransform::rotation(a).translated(cx, cy)); p.addPath(t);
    }
    g.setColour(c); g.fillPath(p);
    g.drawEllipse(cx - 4.6f * s, cy - 4.6f * s, 9.2f * s, 9.2f * s, 1.6f * s);
    g.drawEllipse(cx - 1.9f * s, cy - 1.9f * s, 3.8f * s, 3.8f * s, 1.4f * s);
}
inline void wave(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) {
    const float s = r.getWidth() / 16.0f; auto X = [&](float x) { return r.getX() + x * s; }; auto Y = [&](float y) { return r.getY() + y * s; };
    juce::Path p; p.startNewSubPath(X(2), Y(8)); p.lineTo(X(4), Y(8)); p.lineTo(X(6), Y(3)); p.lineTo(X(9), Y(13)); p.lineTo(X(11), Y(8)); p.lineTo(X(14), Y(8));
    g.setColour(c); g.strokePath(p, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}
} // namespace icons

// ----------------------------------------------------------------------------------------------
// FButton - one button class for every flat control in the plug-in
// ----------------------------------------------------------------------------------------------
class FButton : public juce::Button {
public:
    enum Style { Flat, Chip, Bar, Mini, Power, Icon };
    using IconFn = std::function<void(juce::Graphics&, juce::Rectangle<float>, juce::Colour)>;

    FButton(const juce::String& text = {}, Style s = Flat) : juce::Button(text), style(s) { setClickingTogglesState(false); }
    juce::MouseCursor getMouseCursor() override { return isEnabled() ? juce::MouseCursor(juce::MouseCursor::PointingHandCursor) : juce::MouseCursor(juce::MouseCursor::NormalCursor); }   // the hand only on live buttons; everything else keeps the OS cursor
    FButton& accent(juce::Colour c) { acc = c; useAcc = true; repaint(); return *this; }
    FButton& accentFn(std::function<juce::Colour()> f) { accFn = std::move(f); repaint(); return *this; }
    FButton& icon(IconFn f) { iconFn = std::move(f); return *this; }
    FButton& dot(std::function<juce::Colour()> f) { dotFn = std::move(f); return *this; }
    FButton& fgColour(std::function<juce::Colour()> f) { fgFn = std::move(f); return *this; }   // fixed text colour (e.g. the yellow range selector)
    FButton& hostParam(std::function<PH()> f) { hostFn = std::move(f); return *this; }   // right-click opens the host's parameter menu for this parameter
    void mouseDown(const juce::MouseEvent& e) override { if (e.mods.isPopupMenu() && hostFn) { hostParamMenu(*this, hostFn(), e.getPosition()); return; } juce::Button::mouseDown(e); }
    void mouseUp(const juce::MouseEvent& e) override { if (e.mods.isPopupMenu() && hostFn) return; juce::Button::mouseUp(e); }
    FButton& diamondDot() { dotDiamond = true; return *this; }   // Transient marker: a diamond instead of a dot
    FButton& leading(const juce::String& s) { lead = s; return *this; }
    FButton& iconAfter(IconFn f) { iconFn = std::move(f); iconAfterLead = true; return *this; }   // the icon sits between the leading label and the text
    FButton& trailing(std::function<juce::String()> f) { trailFn = std::move(f); return *this; }
    FButton& chevron(bool b = true) { hasChevron = b; return *this; }
    FButton& textFn(std::function<juce::String()> f) { txtFn = std::move(f); return *this; }
    FButton& alignLeft(bool b = true) { leftAlign = b; return *this; }
    FButton& fontSize(float f) { fsOverride = f; return *this; }
    FButton& chevronPair(bool b = true) { chevPair = b; return *this; }   // vector double chevron (>> closed, << when on), the button keeps its size
    void setOn(bool b) { if (on != b) { on = b; repaint(); } }
    bool isOn() const noexcept { return on; }
    FButton& ghostStyle(bool b = true) { ghost = b; repaint(); return *this; }
    void setWarn(bool b) { if (warn != b) { warn = b; repaint(); } }

    void paintButton(juce::Graphics& g, bool over, bool down) override {
        const auto& p = pal();
        auto r = getLocalBounds().toFloat().reduced(0.5f);
        const juce::Colour ac = accFn ? accFn() : (useAcc ? acc : p.amber);
        const float rad = style == Chip ? r.getHeight() * 0.5f : (style == Power || style == Icon && getWidth() == getHeight()) ? r.getHeight() * 0.5f : (style == Bar ? 7.0f : 7.0f);
        juce::Colour bg = style == Bar ? juce::Colours::transparentBlack : juce::Colours::black.withAlpha(p.light ? 0.02f : 0.12f);   // pills: a faint fill, the text and the luminous rim carry the look
        juce::Colour border = style == Bar ? juce::Colours::transparentBlack : (p.light ? juce::Colours::black.withAlpha(0.12f) : juce::Colours::white.withAlpha(0.10f));
        juce::Colour fg = p.text2;
        if (style == Chip) { bg = juce::Colours::black.withAlpha(0.14f); border = p.line2; }
        if (on) { bg = ac.withAlpha(0.05f); border = ac.withAlpha(style == Bar ? 0.0f : 0.62f); fg = ac; if (style == Bar) bg = juce::Colours::transparentBlack; }
        if (style == Power) { fg = on ? ac : p.text3; if (warn) fg = p.coral; bg = on ? ac.withAlpha(0.07f) : juce::Colours::black.withAlpha(0.18f); border = on ? ac.withAlpha(0.32f) : border; }   // discreet: faint tint and a thin soft rim
        if (over || down) { bg = bg.interpolatedWith(juce::Colours::white, p.light ? 0.0f : 0.07f); if (!on) fg = p.text; }
        if (down) bg = bg.brighter(0.05f);
        if (fgFn) fg = fgFn();
        if (!isEnabled()) { fg = fg.withAlpha(0.4f); }
        if (ghost && !on && style != Power) { border = juce::Colours::transparentBlack; if (!(over || down)) bg = juce::Colours::transparentBlack; else border = p.line; }
        if (bg.getAlpha() > 0) { g.setColour(bg); g.fillRoundedRectangle(r, rad); }
        if (border.getAlpha() > 0) { g.setColour(border); g.drawRoundedRectangle(r, rad, 1.0f); }
        if (style == Bar && (over || down)) { g.setColour(p.text.withAlpha(0.06f)); g.fillRoundedRectangle(r, rad); }
        if (style == Power && warn) { g.setColour(p.coral.withAlpha(0.18f)); g.drawEllipse(r.expanded(2), 3.0f); }

        if (chevPair) {   // two chevrons ~13 x 11 px, 2 px stroke, centred in the (unchanged) button
            const float cx = r.getCentreX(), cy = r.getCentreY(), hw = 2.6f, hh = 5.4f, gap = 3.9f, dir = on ? -1.0f : 1.0f;
            juce::Path c; for (int k = 0; k < 2; ++k) { const float ck = cx + (k == 0 ? -gap : gap); c.startNewSubPath(ck - dir * hw, cy - hh); c.lineTo(ck + dir * hw, cy); c.lineTo(ck - dir * hw, cy + hh); }
            g.setColour(fg); g.strokePath(c, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); return;
        }
        auto area = getLocalBounds().toFloat().reduced(style == Mini ? 6.0f : 9.0f, 0.0f);
        if (style == Power || (style == Icon)) {
            auto ir = r.withSizeKeepingCentre(juce::jmin(style == Power ? 13.0f : 16.0f, r.getWidth() - 6), juce::jmin(style == Power ? 13.0f : 16.0f, r.getHeight() - 6));
            if (style == Power) icons::power(g, ir, fg.withMultipliedAlpha(on ? 0.9f : 0.8f), 1.4f);
            else if (iconFn) iconFn(g, ir, fg);
            else { g.setColour(fg); g.setFont(uiSemi(13)); g.drawText(getButtonText(), getLocalBounds(), juce::Justification::centred); }
            return;
        }
        if (dotFn) { const auto dc = dotFn(); const float d = 8.0f, cx = area.getX() + d / 2, cy = r.getCentreY(); if (dotDiamond) drawTransShape(g, cx, cy, d / 2 + 0.4f, dc, 1.6f); else drawTonalShape(g, cx, cy, d / 2 + 0.4f, dc, 1.6f); area.removeFromLeft(d + 7); }
        if (iconFn && !iconAfterLead) { auto ir = area.removeFromLeft(18.0f).withSizeKeepingCentre(16.0f, 16.0f); iconFn(g, ir, fg); area.removeFromLeft(5); }
        juce::String t = txtFn ? txtFn() : getButtonText();
        const float fs = fsOverride > 0.0f ? fsOverride : (style == Mini ? 11.0f : (style == Chip ? 12.0f : 12.0f));
        std::vector<std::pair<juce::String, juce::Font>> parts;
        if (lead.isNotEmpty()) { g.setFont(uiSemi(11.0f)); g.setColour(p.text3); const float w = uiSemi(11.0f).getStringWidthFloat(lead); g.drawText(lead, area.removeFromLeft(w + 6), juce::Justification::centredLeft); }
        if (iconFn && iconAfterLead) { auto ir = area.removeFromLeft(18.0f).withSizeKeepingCentre(15.0f, 15.0f); iconFn(g, ir, fg.withAlpha(0.85f)); area.removeFromLeft(4); }
        juce::String tail = trailFn ? trailFn() : juce::String();
        float tailW = tail.isNotEmpty() ? mono(10.5f).getStringWidthFloat(tail) + 4 : 0.0f;
        float chevW = hasChevron ? 14.0f : 0.0f;
        g.setColour(fg); g.setFont(style == Bar ? uiSemi(fs) : uiSemi(fs));
        auto tr = area; tr.removeFromRight(tailW + chevW);
        g.drawText(t, tr, leftAlign ? juce::Justification::centredLeft : ((tailW + chevW) > 0 ? juce::Justification::centredLeft : juce::Justification::centred), true);
        if (tail.isNotEmpty()) { g.setFont(mono(10.5f)); g.setColour(p.text2); g.drawText(tail, area.withTrimmedRight(chevW), juce::Justification::centredRight); }
        if (hasChevron) icons::chevronDown(g, juce::Rectangle<float>(area.getRight() - 9, r.getCentreY() - 3, 8, 6), p.text3);
    }
    int idealWidth() const {
        juce::String t = txtFn ? txtFn() : getButtonText();
        float w = uiSemi(12.0f).getStringWidthFloat(t) + 20;
        if (lead.isNotEmpty()) w += uiSemi(11.0f).getStringWidthFloat(lead) + 6;
        if (iconFn) w += 23;
        if (dotFn) w += 15;
        if (trailFn) w += mono(10.5f).getStringWidthFloat(trailFn()) + 8;
        if (hasChevron) w += 14;
        return (int) std::ceil(w);
    }
private:
    std::function<PH()> hostFn;
    Style style; bool iconAfterLead = false; juce::Colour acc; bool useAcc = false; std::function<juce::Colour()> accFn; IconFn iconFn;
    float fsOverride = 0.0f; std::function<juce::Colour()> fgFn; bool dotDiamond = false; std::function<juce::Colour()> dotFn; juce::String lead; std::function<juce::String()> trailFn, txtFn; bool hasChevron = false, chevPair = false, leftAlign = false, on = false, warn = false, ghost = false;
};

// ----------------------------------------------------------------------------------------------
// FSeg - segmented control
// ----------------------------------------------------------------------------------------------
// ---- small line icons for the segmented selectors (drawn in a 22 x 18 box centred in `r`)
namespace seg_icons {
using R = juce::Rectangle<float>;
inline R box(R r) { return R(r.getCentreX() - 11.0f, r.getCentreY() - 9.0f, 22.0f, 18.0f); }
inline void broadband(juce::Graphics& g, R r, juce::Colour c) { const auto b = box(r); g.setColour(c); const float h[5] = { 7, 11, 9, 12, 5 }; for (int i = 0; i < 5; ++i) g.fillRoundedRectangle(b.getX() + 2.0f + 4.2f * (float) i, b.getBottom() - 2.0f - h[i], 2.2f, h[i], 1.0f); }
inline void inBand(juce::Graphics& g, R r, juce::Colour c) { const auto b = box(r); g.setColour(c.withAlpha(0.20f)); g.fillRoundedRectangle(b.getX() + 6.5f, b.getY() + 1.0f, 9.0f, 16.0f, 1.5f);
    juce::Path p; p.startNewSubPath(b.getX() + 1.0f, b.getBottom() - 3.0f); p.cubicTo(b.getX() + 6.0f, b.getBottom() - 3.0f, b.getX() + 7.0f, b.getY() + 3.0f, b.getCentreX(), b.getY() + 3.0f);
    p.cubicTo(b.getX() + 15.0f, b.getY() + 3.0f, b.getX() + 16.0f, b.getBottom() - 3.0f, b.getRight() - 1.0f, b.getBottom() - 3.0f); g.setColour(c); g.strokePath(p, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); }
inline void wave(juce::Graphics& g, R r, juce::Colour c) { const auto b = box(r); juce::Path p; p.startNewSubPath(b.getX() + 1.0f, b.getCentreY());
    for (int k = 0; k < 4; ++k) { const float x0 = b.getX() + 1.0f + 5.0f * (float) k, a = (k % 2 == 0 ? -1.0f : 1.0f) * 6.5f; p.cubicTo(x0 + 1.0f, b.getCentreY() + a, x0 + 4.0f, b.getCentreY() + a, x0 + 5.0f, b.getCentreY()); }
    g.setColour(c); g.strokePath(p, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); }
inline void splitT(juce::Graphics& g, R r, juce::Colour c) { drawTransShape(g, r.getCentreX(), r.getCentreY(), 5.4f, c, 1.7f); }
inline void splitN(juce::Graphics& g, R r, juce::Colour c) { drawTonalShape(g, r.getCentreX(), r.getCentreY(), 5.4f, c, 1.7f); }
inline void splitBoth(juce::Graphics& g, R r, juce::Colour c) { drawTransShape(g, r.getCentreX() - 4.6f, r.getCentreY() - 1.4f, 3.7f, c, 1.5f); drawTonalShape(g, r.getCentreX() + 4.4f, r.getCentreY() + 1.6f, 3.5f, c, 1.5f); }
inline void external(juce::Graphics& g, R r, juce::Colour c) { const auto b = box(r); g.setColour(c); g.drawRoundedRectangle(b.getX() + 10.0f, b.getY() + 3.0f, 10.5f, 12.0f, 2.0f, 1.6f);
    juce::Path p; p.startNewSubPath(b.getX() + 1.0f, b.getCentreY()); p.lineTo(b.getX() + 10.0f, b.getCentreY()); p.startNewSubPath(b.getX() + 7.0f, b.getCentreY() - 3.0f); p.lineTo(b.getX() + 10.0f, b.getCentreY()); p.lineTo(b.getX() + 7.0f, b.getCentreY() + 3.0f);
    g.strokePath(p, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); }
}

class FSeg : public juce::Component, public juce::SettableTooltipClient {
public:
    FSeg() {}
    juce::MouseCursor getMouseCursor() override { return juce::MouseCursor(juce::MouseCursor::PointingHandCursor); }
    void setItems(juce::StringArray s) { items = std::move(s); repaint(); }
    void setSelected(int i) { if (sel != i) { sel = i; repaint(); } }
    int getSelected() const noexcept { return sel; }
    void setAccents(std::vector<juce::Colour> c) { acc = std::move(c); }
    void setSmall(bool b) { small = b; }
    using IconFn = std::function<void(juce::Graphics&, juce::Rectangle<float>, juce::Colour)>;
    void setIcons(std::vector<IconFn> f) { icons = std::move(f); repaint(); }                       // icons instead of the item texts
    void setItemTips(std::vector<std::function<juce::String()>> t) { itemTips = std::move(t); }   // tooltip per item (the name of the function)
    juce::String getTooltip() override { if (hoverIdx >= 0 && (size_t) hoverIdx < itemTips.size() && itemTips[(size_t) hoverIdx]) return itemTips[(size_t) hoverIdx](); return juce::SettableTooltipClient::getTooltip(); }
    void mouseMove(const juce::MouseEvent& e) override { const int n = items.size(); hoverIdx = n > 0 ? juce::jlimit(0, n - 1, (int) ((float) (e.x - 2) / ((float) (getWidth() - 4) / (float) n))) : -1; }
    void mouseExit(const juce::MouseEvent&) override { hoverIdx = -1; }
    std::function<void(int)> onChange;
    int idealWidth() const { float w = 4; for (auto& s : items) w += uiSemi(small ? 11.0f : 12.0f).getStringWidthFloat(s) + 20; return (int) w; }
    void paint(juce::Graphics& g) override {
        const auto& p = pal();
        auto r = getLocalBounds().toFloat().reduced(0.5f);
        g.setColour(juce::Colours::black.withAlpha(p.light ? 0.02f : 0.14f)); g.fillRoundedRectangle(r, 7.0f);
        g.setColour(p.line2); g.drawRoundedRectangle(r, 7.0f, 1.0f);
        const int n = items.size(); if (n == 0) return;
        auto in = r.reduced(2.0f);
        const float w = in.getWidth() / (float) n;
        for (int i = 0; i < n; ++i) {
            auto b = juce::Rectangle<float>(in.getX() + w * (float) i, in.getY(), w, in.getHeight());
            const bool on = (i == sel);
            const auto c = (size_t) i < acc.size() ? acc[(size_t) i] : p.text;
            if (on) { g.setColour(c.withAlpha(acc.empty() ? 0.0f : 0.07f).interpolatedWith(p.raise, acc.empty() ? 1.0f : 0.0f)); g.fillRoundedRectangle(b, 5.0f); if (!acc.empty()) { g.setColour(c.withAlpha(0.55f)); g.drawRoundedRectangle(b.reduced(0.5f), 5.0f, 1.0f); } }
            g.setColour(on ? (acc.empty() ? p.text : c) : p.text2);
            if ((size_t) i < icons.size() && icons[(size_t) i]) {
                juce::Graphics::ScopedSaveState ss(g); if (small) g.addTransform(juce::AffineTransform::scale(0.86f, 0.86f, b.getCentreX(), b.getCentreY()));   // compact selectors: slightly smaller icons
                icons[(size_t) i](g, b, on ? (acc.empty() ? p.text : c) : p.text2); continue; }
            g.setFont(uiSemi(small ? 11.0f : 12.0f));
            g.drawText(items[i], b, juce::Justification::centred, true);
        }
    }
    void setHostParams(std::function<PH(int)> f) { hostFn = std::move(f); }   // right-click on item i = the host menu of that item's parameter
    void mouseDown(const juce::MouseEvent& e) override {
        const int n = items.size(); if (n == 0) return;
        const int i = juce::jlimit(0, n - 1, (int) ((float) (e.x - 2) / ((float) (getWidth() - 4) / (float) n)));
        if (e.mods.isPopupMenu()) { if (hostFn) hostParamMenu(*this, hostFn(i), e.getPosition()); return; }
        if (i != sel || reselect) { sel = i; repaint(); if (onChange) onChange(i); }
    }
    void setReselect(bool b) { reselect = b; }   // a click on the item that is already selected still calls onChange (toggle-style selectors such as Solo)
private:
    bool reselect = false; std::function<PH(int)> hostFn; std::vector<IconFn> icons; std::vector<std::function<juce::String()>> itemTips; int hoverIdx = -1;
    juce::StringArray items; int sel = 0; std::vector<juce::Colour> acc; bool small = false;
};

// ----------------------------------------------------------------------------------------------
// FSlider - slim horizontal slider (drag / wheel / double-click reset)
// ----------------------------------------------------------------------------------------------
class FSlider : public juce::Component {
public:
    double minV = 0, maxV = 1, defV = 0, stepV = 0; juce::Colour accent;
    std::function<void(double)> onInput; std::function<void()> onBegin, onEnd;
    void setRange(double a, double b, double d, double s = 0) { minV = a; maxV = b; defV = d; stepV = s; }
    void setValue(double v) { v = juce::jlimit(minV, maxV, v); if (v != val) { val = v; repaint(); } }
    double getValue() const noexcept { return val; }
    void paint(juce::Graphics& g) override {
        const auto& p = pal();
        auto r = getLocalBounds().toFloat();
        const float cy = r.getCentreY(), x0 = 6.0f, x1 = r.getWidth() - 6.0f;
        g.setColour(p.line2); g.fillRoundedRectangle(x0, cy - 2, x1 - x0, 4, 2.0f);
        const float t = (float) ((val - minV) / (maxV - minV));
        const auto c = accent == juce::Colour() ? p.sky : accent;
        g.setColour(c); g.fillRoundedRectangle(x0, cy - 2, (x1 - x0) * t, 4, 2.0f);
        g.setColour(p.text); g.fillEllipse(x0 + (x1 - x0) * t - 6, cy - 6, 12, 12);
        g.setColour(c); g.drawEllipse(x0 + (x1 - x0) * t - 6, cy - 6, 12, 12, 1.5f);
    }
    void mouseDown(const juce::MouseEvent& e) override { if (onBegin) onBegin(); apply(e.x); }
    void mouseDrag(const juce::MouseEvent& e) override { apply(e.x); }
    void mouseUp(const juce::MouseEvent&) override { if (onEnd) onEnd(); }
    void mouseDoubleClick(const juce::MouseEvent&) override { if (onBegin) onBegin(); setValue(defV); if (onInput) onInput(val); if (onEnd) onEnd(); }
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& w) override {
        const double st = stepV > 0 ? stepV : (maxV - minV) / 100.0;
        if (onBegin) onBegin(); setValue(val + (w.deltaY > 0 ? st : -st)); if (onInput) onInput(val); if (onEnd) onEnd();
    }
private:
    double val = 0;
    void apply(int x) {
        double t = juce::jlimit(0.0, 1.0, (double) (x - 6) / (double) juce::jmax(1, getWidth() - 12));
        double v = minV + t * (maxV - minV);
        if (stepV > 0) v = std::round(v / stepV) * stepV;
        setValue(v); if (onInput) onInput(val);
    }
};

// ----------------------------------------------------------------------------------------------
// ValueBalloon - the small hover balloon (name in bold + value) shown ~150 ms after the pointer enters a control, below it, live while it is dragged.
// One balloon per panel; the controls arm / release it. A control must call forget() from its destructor.
// ----------------------------------------------------------------------------------------------
class ValueBalloon : public juce::Component, private juce::Timer {
public:
    using TextFn = std::function<std::pair<juce::String, juce::String>()>;
    ValueBalloon() { setInterceptsMouseClicks(false, false); setVisible(false); setOpaque(false); }
    ~ValueBalloon() override { stopTimer(); }
    void arm(juce::Component* src, juce::Rectangle<int> anchorInSrc, TextFn fn) {
        source = src; anchor = anchorInSrc; textFn = std::move(fn); armedAt = juce::Time::getMillisecondCounterHiRes(); hiding = false; startTimerHz(60);
    }
    void release(const juce::Component* src) { if (source == src && source != nullptr) hiding = true; }
    void forget(const juce::Component* src) { if (source == src) { source = nullptr; textFn = nullptr; alpha = 0.0f; setVisible(false); stopTimer(); } }
    void paint(juce::Graphics& g) override {
        const auto& p = pal(); auto r = getLocalBounds().toFloat().reduced(0.5f);
        g.setOpacity(alpha);
        g.setColour(frostedBase(p.light, p.panel2).withAlpha(alpha)); g.fillRoundedRectangle(r, 8.0f);   // opaque: it covers the label under the control, like the reference
        g.setColour((p.light ? juce::Colours::black : juce::Colours::white).withAlpha(0.16f * alpha)); g.drawRoundedRectangle(r, 8.0f, 1.0f);
        g.setColour(p.text.withAlpha(alpha)); g.setFont(uiBold(11.0f)); g.drawText(title, r.removeFromTop(r.getHeight() * 0.5f).withTrimmedTop(3.0f), juce::Justification::centred, false);
        g.setColour(p.amber.withAlpha(alpha)); g.setFont(mono(11.5f)); g.drawText(value, r.withTrimmedBottom(2.0f), juce::Justification::centred, false);
    }
private:
    juce::Component* source = nullptr; juce::Rectangle<int> anchor; TextFn textFn; double armedAt = 0.0; bool hiding = false; float alpha = 0.0f; juce::String title, value;
    void timerCallback() override {
        if (source == nullptr || !textFn) { stopTimer(); setVisible(false); return; }
        if (hiding) { alpha -= 0.25f; if (alpha <= 0.0f) { alpha = 0.0f; setVisible(false); source = nullptr; textFn = nullptr; stopTimer(); return; } repaint(); return; }
        if (juce::Time::getMillisecondCounterHiRes() - armedAt < 150.0) return;
        const auto tv = textFn();
        auto* par = getParentComponent(); if (par == nullptr) return;
        const float w = juce::jmax(uiBold(11.0f).getStringWidthFloat(tv.first), mono(11.5f).getStringWidthFloat(tv.second)) + 22.0f;
        const auto a = par->getLocalArea(source, anchor);
        auto b = juce::Rectangle<int>((int) std::ceil(w), 34).withCentre({ a.getCentreX(), 0 }).withY(a.getBottom() + 3);
        b = b.constrainedWithin(par->getLocalBounds().reduced(3));
        if (tv.first != title || tv.second != value || b != getBounds()) { title = tv.first; value = tv.second; setBounds(b); repaint(); }
        if (!isVisible()) { setVisible(true); toFront(false); }
        if (alpha < 1.0f) { alpha = juce::jmin(1.0f, alpha + 0.3f); repaint(); }
    }
};

// ----------------------------------------------------------------------------------------------
// FKnob - arc knob bound to a parameter (or to custom get/set), value readout under the ring.
// ----------------------------------------------------------------------------------------------
class FKnob : public juce::Component, public juce::SettableTooltipClient, private juce::TextEditor::Listener {
public:
    struct Cfg {
        juce::String label; PH param; juce::Colour colour; bool bipolar = false;
        std::function<juce::String(float)> fmt;
        std::function<bool(const juce::String&, double&)> parse;
        PH autoParam;                                  // optional "A" auto toggle
        bool centreAuto = false;                       // Auto = knob at 50 %: no AUTO pill, dragging away from the centre switches Auto off, returning to the centre switches it back on
        std::function<bool()> enabledFn;               // greyed out when false
        std::function<void(float oldV, float newV)> onChanged;  // used for multi-band propagation
        std::function<void()> onCommit;
        bool inspector = false;                        // inspector style: no value text under the ring (hover balloon instead), thin arcs, optional default-value tick above
        bool showDefault = false;                      // inspector style: the default value as a small tick label above the ring
        ValueBalloon* balloon = nullptr; juce::String balloonTitle;
    };
    explicit FKnob(Cfg c) : cfg(std::move(c)) {
        addChildComponent(editor);
        editor.setJustification(juce::Justification::centred); editor.setFont(mono(11.0f)); editor.addListener(this);
        editor.setIndents(0, 0); editor.setBorder(juce::BorderSize<int>(0));
    }
    ~FKnob() override { if (cfg.balloon) cfg.balloon->forget(this); editor.removeListener(this); editor.setVisible(false); if (dragging) { dragging = false; cfg.param.end(); } }   // never leave a host change-gesture open   // no listener callbacks while the knob is being destroyed
    float value() const { return cfg.param.get(); }
    void refresh() {
        const float v = cfg.param.get(); const bool a = cfg.autoParam.valid() && cfg.autoParam.getBool();
        const bool en = !cfg.enabledFn || cfg.enabledFn();
        if (v != lastV || a != lastAuto || en != lastEn) { lastV = v; lastAuto = a; lastEn = en; repaint(); }
    }
    Cfg cfg;
    void paint(juce::Graphics& g) override {
        const auto& p = pal();
        const bool en = !cfg.enabledFn || cfg.enabledFn();
        const bool aut = cfg.autoParam.valid() && cfg.autoParam.getBool();
        g.setOpacity(en ? 1.0f : 0.38f);
        auto b = getLocalBounds().toFloat();
        const float ring = 46.0f;
        const float topPad = cfg.inspector && cfg.showDefault ? 12.0f : 0.0f;
        auto kr = juce::Rectangle<float>(b.getCentreX() - ring / 2, b.getY() + topPad, ring, ring);
        const float cx = kr.getCentreX(), cy = kr.getCentreY(), rad = ring / 2 - 4.0f;
        // arcs in JUCE: angle 0 = 12 o'clock, clockwise. Knob sweep: -135deg .. +135deg
        const float start = juce::degreesToRadians(-135.0f), end = juce::degreesToRadians(135.0f);
        juce::Path tk; tk.addCentredArc(cx, cy, rad, rad, 0.0f, start, end, true);
        g.setColour(juce::Colours::white.withAlpha(p.light ? 0.0f : 0.10f)); if (p.light) g.setColour(juce::Colours::black.withAlpha(0.12f));
        g.strokePath(tk, juce::PathStrokeType(1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        const float n = cfg.centreAuto && aut ? 0.5f : (cfg.param.valid() ? cfg.param.norm() : 0.0f);
        const float ang = start + n * (end - start);
        const auto col = cfg.colour;
        juce::Path va;
        if (cfg.bipolar || cfg.centreAuto) { const float mid = 0.0f; va.addCentredArc(cx, cy, rad, rad, 0.0f, juce::jmin(mid, ang), juce::jmax(mid, ang), true); }
        else va.addCentredArc(cx, cy, rad, rad, 0.0f, start, juce::jmax(start + 0.001f, ang), true);
        g.setColour(aut && !cfg.centreAuto ? p.green : col);
        if (!(cfg.centreAuto && aut)) g.strokePath(va, juce::PathStrokeType(1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        // knob cap
        g.setColour(p.panel2.darker(p.light ? 0.0f : 0.15f)); g.fillEllipse(cx - rad + 5, cy - rad + 5, (rad - 5) * 2, (rad - 5) * 2);
        g.setColour(p.line2); g.drawEllipse(cx - rad + 5, cy - rad + 5, (rad - 5) * 2, (rad - 5) * 2, 1.0f);
        // no pointer line: the lit arc is the indicator. Knobs with a neutral point (bipolar, or Auto at the centre) get a small dot there, in the knob's colour
        // (full strength while Auto is on or the arc is away from the neutral point, dimmed when the value sits exactly on it).
        if (cfg.bipolar || cfg.centreAuto) {
            const bool atNeutral = !(cfg.centreAuto && aut) && std::abs(n - 0.5f) < 0.004f;
            g.setColour(col.withAlpha(atNeutral ? 0.5f : 1.0f));
            g.fillEllipse(cx - 2.3f, cy - rad - 2.3f, 4.6f, 4.6f);
        }
        // value + label
        auto tb = b.withTrimmedTop(topPad + ring + 1);
        if (cfg.inspector) {   // inspector style: the CURRENT value above the ring (with a small tick), no value text (the hover balloon shows it)
            if (cfg.showDefault && cfg.param.valid() && !cfg.centreAuto) {
                g.setColour(p.text3); g.setFont(mono(9.5f)); g.drawText(cfg.fmt ? cfg.fmt(cfg.param.get()) : juce::String(cfg.param.get(), 2), juce::Rectangle<float>(0.0f, b.getY(), b.getWidth(), 10.0f), juce::Justification::centred, false);
                g.fillRect(b.getCentreX() - 0.5f, b.getY() + 10.0f, 1.0f, 2.5f);
            }
            tb.removeFromTop(0);
        }
        auto vr = cfg.inspector ? juce::Rectangle<float>() : tb.removeFromTop(17);
        if (!cfg.inspector && !editor.isVisible()) {
            g.setColour(p.light ? p.text : juce::Colour(0xffF8FAFC)); g.setFont(mono(12.5f));   // crisp white values
            const float v = cfg.param.get();
            const auto txt = aut ? tr("Auto", "Auto") : (cfg.fmt ? cfg.fmt(v) : juce::String(v, 2));
            g.drawText(txt, vr, juce::Justification::centred, false);
        }
        g.setColour(p.light ? p.text2 : juce::Colour(0xffB9C3D1).withAlpha(0.92f)); g.setFont(uiBold(10.0f));   // brighter (alpha ~0.85-0.9 of the text colour) and a taller text row: no clipping
        g.drawText(cfg.label.toUpperCase(), tb.removeFromTop(16).expanded(2.0f, 0.0f), juce::Justification::centred, false);
        if (cfg.autoParam.valid() && !cfg.centreAuto) {
            auto ar = juce::Rectangle<float>(b.getCentreX() - 12, b.getBottom() - 13, 24, 12);
            g.setColour(aut ? p.green.withAlpha(0.2f) : juce::Colours::black.withAlpha(0.25f)); g.fillRoundedRectangle(ar, 5.0f);
            g.setColour(aut ? p.green : p.text3); g.setFont(uiBold(8.5f)); g.drawText("AUTO", ar, juce::Justification::centred);
        }
    }
    void resized() override { const int ew = juce::jmin(58, getWidth()); editor.setBounds(getWidth() / 2 - ew / 2, (cfg.inspector ? (cfg.showDefault ? 12 : 0) + 48 : 47), ew, 14); }
    juce::Rectangle<int> ringRect() const { return juce::Rectangle<int>(getWidth() / 2 - 23, cfg.inspector && cfg.showDefault ? 12 : 0, 46, 46); }
    void mouseEnter(const juce::MouseEvent&) override { armBalloon(); }
    void mouseExit(const juce::MouseEvent&) override { if (!dragging && cfg.balloon) cfg.balloon->release(this); }
    void mouseDown(const juce::MouseEvent& e) override {
        if (e.mods.isPopupMenu() && e.mods.isCtrlDown()) { resetToDefault(); return; }   // Ctrl + right-click = back to the default value
        if (e.mods.isPopupMenu()) { hostParamMenu(*this, cfg.param, e.getPosition(), [this] { startEdit(); }); return; }
        if (cfg.autoParam.valid() && !cfg.centreAuto && e.y > getHeight() - 14) { cfg.autoParam.toggle(); if (cfg.onCommit) cfg.onCommit(); repaint(); return; }
        if (e.mods.isAltDown() || e.mods.isCommandDown()) { if (cfg.centreAuto) { cfg.autoParam.commitBool(true); if (cfg.onCommit) cfg.onCommit(); repaint(); return; } const float o = cfg.param.get(); cfg.param.reset(); if (cfg.onChanged) cfg.onChanged(o, cfg.param.get()); if (cfg.onCommit) cfg.onCommit(); return; }
        dragging = true; startY = e.y; lastY = e.y; startN = cfg.centreAuto && cfg.autoParam.valid() && cfg.autoParam.getBool() ? 0.5f : cfg.param.norm(); startV = cfg.param.get(); accN = startN; accV = startV; cfg.param.begin();
        if (cfg.autoParam.valid() && !cfg.centreAuto && cfg.autoParam.getBool()) { cfg.autoParam.commitBool(false); }
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (!dragging) return;
        const float d = (float) (lastY - e.y) * (e.mods.isShiftDown() ? kDragFine : 1.0f); lastY = e.y;
        const float old = cfg.param.get();
        const bool logDrag = !cfg.centreAuto && cfg.param.valid() && cfg.param.lo() > 0.0f && cfg.param.hi() / cfg.param.lo() >= 100.0f;   // frequency, Q, attack, release ...
        if (logDrag) { accV = juce::jlimit(cfg.param.lo(), cfg.param.hi(), accV * std::pow(2.0f, d * kDragOctPerPx)); cfg.param.set(accV); }
        else { accN = juce::jlimit(0.0f, 1.0f, accN + d / kDragNormPx); applyNorm(accN); }
        if (cfg.onChanged) cfg.onChanged(old, cfg.param.get());
    }
    void mouseUp(const juce::MouseEvent&) override { if (dragging) { dragging = false; cfg.param.end(); if (cfg.onCommit) cfg.onCommit(); if (cfg.balloon && !isMouseOver(true)) cfg.balloon->release(this); } }
    // Called when another window takes the focus mid-drag (the mouse-up never reaches us): close the host gesture cleanly.
    void cancelInteraction() { if (dragging) { dragging = false; cfg.param.end(); } }
    void mouseDoubleClick(const juce::MouseEvent& e) override {
        if (cfg.autoParam.valid() && !cfg.centreAuto && e.y > getHeight() - 14) return;
        startEdit();   // double-click = type a value (reset to default is Ctrl + right-click, or Alt / Cmd + click)
    }
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override {
        const float old = cfg.param.get();
        const float step = (e.mods.isShiftDown() ? 0.002f : 0.012f) * (w.deltaY > 0 ? 1.0f : -1.0f);
        cfg.param.begin(); applyNorm((cfg.centreAuto && cfg.autoParam.valid() && cfg.autoParam.getBool() ? 0.5f : cfg.param.norm()) + step); cfg.param.end();
        if (cfg.onChanged) cfg.onChanged(old, cfg.param.get());
        if (cfg.onCommit) cfg.onCommit();
    }
private:
    void resetToDefault() {   // back to the default: Auto for the centre-Auto knobs, otherwise the default value
        if (cfg.centreAuto && cfg.autoParam.valid()) cfg.autoParam.commitBool(true);
        else { const float o = cfg.param.get(); cfg.param.reset(); if (cfg.onChanged) cfg.onChanged(o, cfg.param.get()); }
        if (cfg.onCommit) cfg.onCommit(); repaint();
    }
    // centreAuto knobs: within +-1 % of the centre = Auto (parameter untouched); anywhere else = manual
    void applyNorm(float n) {
        n = juce::jlimit(0.0f, 1.0f, n);
        if (cfg.centreAuto && cfg.autoParam.valid()) {
            const bool nearCentre = std::abs(n - 0.5f) < 0.012f;
            if (nearCentre) { if (!cfg.autoParam.getBool()) cfg.autoParam.commitBool(true); return; }
            if (cfg.autoParam.getBool()) cfg.autoParam.commitBool(false);
        }
        cfg.param.setNorm(n);
    }
    juce::TextEditor editor; bool dragging = false; int startY = 0, lastY = 0; float accN = 0, accV = 0, startN = 0, startV = 0, lastV = -1e9f; bool lastAuto = false, lastEn = true;
    void armBalloon() {
        if (!cfg.balloon || !cfg.inspector) return;
        cfg.balloon->arm(this, ringRect(), [this] {
            const bool aut = cfg.autoParam.valid() && cfg.autoParam.getBool(); const float v = cfg.param.get();
            auto t = cfg.balloonTitle.isNotEmpty() ? cfg.balloonTitle : cfg.label.substring(0, 1).toUpperCase() + cfg.label.substring(1).toLowerCase();
            return std::make_pair(t, aut ? tr("Auto", "Auto") : (cfg.fmt ? cfg.fmt(v) : juce::String(v, 2)));
        });
    }
    void startEdit() {
        const float v = cfg.param.get();
        auto cur = cfg.fmt ? cfg.fmt(v).upToFirstOccurrenceOf(" ", false, false).replace(juce::String::fromUTF8("\342\210\222"), "-") : juce::String(v, 2);
        if (cur.isEmpty() || !(cur.containsAnyOf("0123456789"))) cur = juce::String(v, 2);   // never show a label such as "Auto": the field always starts with the current number
        editor.setText(cur, false);
        editor.setVisible(true); editor.grabKeyboardFocus(); editor.selectAll(); repaint();
    }
    void finishEdit(bool apply) {
        if (!editor.isVisible()) return;
        const auto txt = editor.getText(); editor.setVisible(false);
        if (apply) {
            double v = 0.0; bool ok = false;
            if (cfg.parse) ok = cfg.parse(txt, v);
            else { auto t = txt.trim().replace(",", "."); if (t.containsOnly("0123456789.-+")) { v = t.getDoubleValue(); ok = t.isNotEmpty(); } }
            if (ok) { const float old = cfg.param.get(); if (cfg.centreAuto && cfg.autoParam.valid() && cfg.autoParam.getBool()) cfg.autoParam.commitBool(false); cfg.param.commit((float) v); if (cfg.onChanged) cfg.onChanged(old, cfg.param.get()); if (cfg.onCommit) cfg.onCommit(); }
        }
        repaint();
    }
    // The edit is finished from a deferred message, never from inside the TextEditor's own key / focus callback: finishing there ran
    // onCommit -> editor commit() -> panel refresh while the focus change (or a panel rebuild) was still in progress.
    void deferFinish(bool apply) { juce::Component::SafePointer<FKnob> sp(this); juce::MessageManager::callAsync([sp, apply] { if (sp != nullptr) sp->finishEdit(apply); }); }
    void textEditorReturnKeyPressed(juce::TextEditor&) override { deferFinish(true); }
    void textEditorEscapeKeyPressed(juce::TextEditor&) override { deferFinish(false); }
    void textEditorFocusLost(juce::TextEditor&) override { deferFinish(false); }   // a click outside the field cancels the entry (the value returns to the current one)
};

// ----------------------------------------------------------------------------------------------
// PopCard - rounded translucent card used for the floating band panel, popovers and overlays
// ----------------------------------------------------------------------------------------------
class PopCard : public juce::Component {
public:
    int radius = 14; int arrowX = -1; // arrow (pointing up) x position, -1 = none
    juce::uint8 bgAlpha = 0xE3;       // popovers / menus 89 %, the floating band panel uses 0xEB (92 %)
    PopCard() { setOpaque(false); }
    void paint(juce::Graphics& g) override {
        const auto& p = pal();
        auto r = getLocalBounds().toFloat().reduced(1.0f);
        if (arrowX >= 0) r = r.withTrimmedTop(0.0f);
        g.setColour(frostedBase(p.light, p.panel2).withAlpha((float) bgAlpha / 255.0f)); g.fillRoundedRectangle(r, (float) radius);   // dark frosted glass: #121317 at 89 %
        g.setColour(p.light ? juce::Colours::black.withAlpha(0.12f) : juce::Colours::white.withAlpha(0.12f)); g.drawRoundedRectangle(r, (float) radius, 1.0f);
    }
    // soft drop shadow drawn by the parent before children are painted
    // The blurred shadow (alpha 0.45, radius 16 px) is rendered ONCE per panel size into a cached image: a repaint is a plain image blit, no blur on the message thread.
    // The cache is owned by the caller (editor / panel instance), NOT a static: a DLL-level juce::Image is destroyed at DLL unload, after JUCE has shut down,
    // and overlaps between two consecutive instances in the host.
    struct ShadowCache { struct Entry { int w = 0, h = 0; juce::Image img; }; std::array<Entry, 2> e{}; unsigned next = 0; };
    static void paintShadow(juce::Graphics& g, juce::Rectangle<int> b, int radius, float alpha, ShadowCache& cache) {
        juce::ignoreUnused(radius);
        if (b.getWidth() < 4 || b.getHeight() < 4 || b.getWidth() > 4000 || b.getHeight() > 4000) return;
        constexpr int blur = 16, off = 4, pad = blur + off + 6;
        ShadowCache::Entry* hit = nullptr;
        for (auto& e : cache.e) if (e.img.isValid() && e.w == b.getWidth() && e.h == b.getHeight()) { hit = &e; break; }
        if (hit == nullptr) {
            hit = &cache.e[cache.next++ % cache.e.size()]; hit->w = b.getWidth(); hit->h = b.getHeight();
            hit->img = juce::Image(juce::Image::ARGB, b.getWidth() + 2 * pad, b.getHeight() + 2 * pad, true);
            juce::Graphics ig(hit->img);
            juce::DropShadow(juce::Colours::black.withAlpha(0.45f), blur, { 0, off }).drawForRectangle(ig, juce::Rectangle<int>(pad, pad, b.getWidth(), b.getHeight()));
        }
        juce::Graphics::ScopedSaveState ss(g);
        g.excludeClipRegion(b.reduced(5));   // keep the translucent card free of a dark under-layer
        g.setOpacity(std::clamp(alpha, 0.0f, 1.0f)); g.drawImageAt(hit->img, b.getX() - pad, b.getY() - pad);
    }
};

// ----------------------------------------------------------------------------------------------
// FadeSlide - fade + micro-slide for floating panels / popovers. Open ~125 ms (ease-out cubic, +5 px -> 0), close ~90 ms (-> +4 px down, then
// setVisible(false)); reversible from the current value without a jump; while shown, a changed target position is followed with a short
// smoothing (no new fade-in). 60 Hz timer that stops by itself as soon as the animation has settled.
// ----------------------------------------------------------------------------------------------
class FadeSlide : private juce::Timer {
public:
    struct State { float t = 0.0f, px = 0.0f, py = 0.0f, tx = 0.0f, ty = 0.0f; int w = 0, h = 0; bool closing = false, hasPos = false; };
    std::function<void()> onTick, onHidden;
    float closeMs = 90.0f, alphaMul = 1.0f;   // alphaMul: extra opacity (e.g. the panel is dimmed while a node is dragged)
    bool busy() const noexcept { return isTimerRunning(); }   // fade-out duration (Spectrum Grab uses a longer one)
    void attach(juce::Component* comp) { stopTimer(); c = comp; s = State(); }
    void detach() { stopTimer(); c = nullptr; s = State(); }
    bool isClosing() const noexcept { return s.closing; }
    State getState() const noexcept { return s; }
    void setState(const State& n) { s = n; }
    void setTarget(juce::Rectangle<int> b) {
        if (c == nullptr) return;
        const bool sizeChanged = b.getWidth() != s.w || b.getHeight() != s.h;
        s.w = b.getWidth(); s.h = b.getHeight(); s.tx = (float) b.getX(); s.ty = (float) b.getY();
        if (!s.hasPos || !c->isVisible()) { s.px = s.tx; s.py = s.ty; s.hasPos = true; }   // hidden / first time: no glide
        else if (sizeChanged) s.py = s.ty;                                                  // height change (e.g. dynamics row): keep the bottom edge steady
        if (!isTimerRunning() && c->isVisible() && (std::abs(s.tx - s.px) > 0.4f || std::abs(s.ty - s.py) > 0.4f)) start();
        else if (!isTimerRunning() && c->isVisible() && !s.closing) apply();
    }
    void show(int delayMs = 0) {
        if (c == nullptr) return;
        s.closing = false; delayUntil = juce::Time::getMillisecondCounterHiRes() + (double) std::max(0, delayMs);
        c->setVisible(true); apply(); start();
    }
    void hide() { if (c == nullptr) return; s.closing = true; delayUntil = 0.0; start(); }
private:
    void start() { last = juce::Time::getMillisecondCounterHiRes(); if (!isTimerRunning()) startTimerHz(60); }
    static float ease(float t) noexcept { const float u = 1.0f - std::clamp(t, 0.0f, 1.0f); return 1.0f - u * u * u; }
    void apply() {
        if (c == nullptr || !std::isfinite(s.px) || !std::isfinite(s.py)) return;
        const float v = ease(s.t), off = (1.0f - v) * (s.closing ? 4.0f : 5.0f);
        c->setBounds((int) std::lround(s.px), (int) std::lround(s.py + off), s.w, s.h);
        c->setAlpha(v * alphaMul);
    }
    void timerCallback() override {
        if (c == nullptr) { stopTimer(); return; }
        const double now = juce::Time::getMillisecondCounterHiRes(); const float dt = (float) std::clamp(now - last, 0.0, 50.0); last = now;
        if (!s.closing && now < delayUntil) { apply(); return; }                         // hover-triggered opening: short delay before the fade-in
        s.t = std::clamp(s.t + (s.closing ? -dt / std::max(30.0f, closeMs) : dt / 125.0f), 0.0f, 1.0f);
        const float k = 1.0f - std::exp(-dt / 60.0f);
        s.px += (s.tx - s.px) * k; s.py += (s.ty - s.py) * k;
        if (std::abs(s.tx - s.px) < 0.3f) s.px = s.tx;
        if (std::abs(s.ty - s.py) < 0.3f) s.py = s.ty;
        apply();
        if (onTick) onTick();
        if (s.closing && s.t <= 0.0f) {
            stopTimer(); c->setVisible(false); c->setAlpha(alphaMul);
            if (onHidden) onHidden();                                                    // may destroy the component: nothing is touched afterwards
            return;
        }
        if (!s.closing && s.t >= 1.0f && s.px == s.tx && s.py == s.ty) { stopTimer(); c->setAlpha(alphaMul); apply(); if (onTick) onTick(); }
    }
    juce::Component::SafePointer<juce::Component> c; State s; double last = 0.0, delayUntil = 0.0;
};

} // namespace fidiu::ui
