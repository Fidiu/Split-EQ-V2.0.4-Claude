#pragma once
// Floating band inspector (Pro Studio style): sits under the selected node. Left to right = the order of decisions:
// FILTER (Freq, Q) -> LEVEL (gain + signed Dynamic Range ring) -> DYNAMICS (Threshold, Attack, Release, Ratio); sidechain summary at the bottom.
// A combined (yellow) node shows ONE gain knob and one set of dynamics controls that write to both streams; a split band shows the Transient and Tonal
// gain knobs and the dynamics controls follow the stream of the selected node / knob.
#include "Widgets.h"
#include "DynWidgets.h"
#include "EqMath.h"
#include "PlotComponent.h"

namespace fidiu::ui {

class BandPanel : public juce::Component {
public:
    struct Hooks { std::function<void()> commit; std::function<void(juce::Component&)> toggleStereoPop; };

    BandPanel(FidiuSplitEQAudioProcessor& p, ParamSet& s, PlotComponent& pl, Hooks h)
        : proc(p), ps(s), plot(pl), hooks(std::move(h))
    {
        setOpaque(false);
        auto commitFn = [this] { if (hooks.commit) hooks.commit(); };
        auto prop = [this](PH BandHandles::* f, bool ratio) {
            return [this, f, ratio](float o, float n) {
                if (std::abs(o) < 1e-6f && ratio) return; if (o == n) return;
                for (int i = 0; i < kNumBands; ++i) if (i != plot.sel && plot.isMulti(i)) { PH q = ps.b[(size_t) i].*f; const float v = q.get(); q.commit(ratio ? v * (n / o) : v + (n - o)); }
            };
        };
        auto mk = [&](FKnob::Cfg c) { auto k = std::make_unique<FKnob>(std::move(c)); addAndMakeVisible(*k); return k; };
        FKnob::Cfg cf; cf.label = "FREQ"; cf.colour = pal().silver; cf.fmt = [](float v) { return fmtHz(v); }; cf.parse = [](const juce::String& s, double& o) { return parseFreq(s, o); };
        cf.onChanged = prop(&BandHandles::freq, true); cf.onCommit = commitFn; kFreq = mk(cf);
        FKnob::Cfg cq; cq.label = "Q"; cq.colour = pal().silver; cq.fmt = [](float v) { return juce::String(v, 2); };
        cq.enabledFn = [this] { const int t = typeNow(); return t < 3 || t == 5; }; cq.onChanged = prop(&BandHandles::q, true); cq.onCommit = commitFn; kQ = mk(cq);

        // gain knobs with the Dynamic Range ring. One knob for a combined node (both gains move together), two for a split band.
        auto mkG = [&](bool trans) {
            FGainKnob::Cfg c; c.colour = trans ? transColour(pal()) : tonalColour(pal());
            c.glyphFn = [this, trans] { return trans && combinedNow() ? juce::String() : juce::String::fromUTF8(trans ? FIDIU_GLYPH_T : FIDIU_GLYPH_N); };
            c.enabledFn = [this] { return hasGain(typeNow()); };
            c.dynOnFn = [this, trans] { auto& h = ps.b[(size_t) plot.sel]; return (trans ? h.dynT : h.dynN).on.getBool(); };
            c.selectedFn = [this, trans] { return combinedNow() ? trans : (dynCh == (trans ? 0 : 1)); };
            c.onSelect = [this, trans] { if (!combinedNow()) setStream(trans ? 0 : 1); };
            c.onGainChanged = [this, trans, base = prop(trans ? &BandHandles::tGain : &BandHandles::nGain, false), baseN = prop(&BandHandles::nGain, false)](float o, float n) {
                base(o, n);
                if (trans && combinedNow()) { ps.b[(size_t) plot.sel].nGain.commit(n); baseN(o, n); }   // combined node: both streams carry the same gain (also on the other selected bands)
            };
            c.onRangeChanged = [this, trans](float) { auto& h = ps.b[(size_t) plot.sel]; auto& D = trans ? h.dynT : h.dynN; if (!D.on.getBool()) D.on.commitBool(true); mirror(); };
            c.onCommit = commitFn;
            auto k = std::make_unique<FGainKnob>(std::move(c)); addAndMakeVisible(*k); return k;
        };
        kT = mkG(true); kN = mkG(false);

        // dynamics: threshold slider, attack / release (centre = Auto), ratio slider
        { FThreshSlider::Cfg c; c.levelFn = [this] { return (float) (dynStream() == 0 ? proc.bandTransLvlDb[(size_t) plot.sel].load() : proc.bandTonalLvlDb[(size_t) plot.sel].load()); };
          c.grFn = [this] { return (float) (dynStream() == 0 ? proc.bandTransGrDb[(size_t) plot.sel].load() : proc.bandTonalGrDb[(size_t) plot.sel].load()); };
          c.enabledFn = [this] { return dynEnabled(); }; c.onChanged = [this] { mirror(); }; c.onCommit = commitFn;
          kThr = std::make_unique<FThreshSlider>(std::move(c)); addAndMakeVisible(*kThr); }
        auto mkTime = [&](const char* lbl, bool atk) {
            FKnob::Cfg c; c.label = lbl; c.colour = pal().silver; c.centreAuto = true; c.fmt = [](float v) { return fmtMs(v); }; c.onCommit = commitFn;
            c.enabledFn = [this] { return dynEnabled(); }; c.onChanged = [this](float, float) { mirror(); }; (void) atk;
            return mk(c);
        };
        kAtk = mkTime("ATTACK", true); kRel = mkTime("RELEASE", false);
        { FRatioSlider::Cfg c; c.enabledFn = [this] { return dynEnabled(); }; c.onChanged = [this] { mirror(); }; c.onCommit = commitFn;
          kRatio = std::make_unique<FRatioSlider>(std::move(c)); addAndMakeVisible(*kRatio); }

        addAndMakeVisible(power); power.onClick = [this] { const bool v = !ps.b[(size_t) plot.sel].on.getBool(); for (int i = 0; i < kNumBands; ++i) if (plot.isMulti(i)) setBandOn(ps.b[(size_t) i], v); if (hooks.commit) hooks.commit(); };
        shape.icon([this](juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) { icons::shape(g, r, c, typeNow()); });
        shape.chevron(); shape.alignLeft(); shape.textFn([this] { return PlotComponent::typeName(typeNow()); });
        addAndMakeVisible(shape); shape.onClick = [this] { showTypeMenu(); };
        slopeBtn.chevron(); slopeBtn.textFn([this] { return juce::String(eq::kSlopeDb[std::clamp(ps.b[(size_t) plot.sel].slope.getInt(), 0, 8)]) + " dB/oct"; });
        addAndMakeVisible(slopeBtn); slopeBtn.onClick = [this] { showSlopeMenu(); };
        prev.setButtonText(juce::String::fromUTF8("\342\200\271")); next.setButtonText(juce::String::fromUTF8("\342\200\272"));
        for (auto* b : { &prev, &next }) { addAndMakeVisible(*b); }
        prev.onClick = [this] { stepBand(-1); }; next.onClick = [this] { stepBand(1); };
        scTog.accent(pal().amber); scTog.textFn([this] { return tr("Settings", "Set\304\203ri") + (scOpen ? juce::String::fromUTF8(" \342\200\271") : juce::String::fromUTF8(" \342\200\272")); });
        addAndMakeVisible(scTog); scTog.onClick = [this] { setScOpen(!scOpen); };
        stereoBtn.textFn([this] { return stereoName(); }); stereoBtn.alignLeft();
        stereoBtn.icon([](juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) { g.setColour(c); g.drawEllipse(r.getX() + 1, r.getCentreY() - 4.5f, 9, 9, 1.6f); g.drawEllipse(r.getRight() - 10, r.getCentreY() - 4.5f, 9, 9, 1.6f); });
        addAndMakeVisible(stereoBtn); stereoBtn.onClick = [this] { if (hooks.toggleStereoPop) hooks.toggleStereoPop(stereoBtn); };
        addAndMakeVisible(soloSeg); soloSeg.setSmall(true); soloSeg.setItems({ juce::String::fromUTF8(FIDIU_GLYPH_T), juce::String::fromUTF8(FIDIU_GLYPH_N), juce::String::fromUTF8(FIDIU_GLYPH_T FIDIU_GLYPH_N) });
        soloSeg.setAccents({ transColour(pal()), tonalColour(pal()), pal().amber }); soloSeg.setSelected(-1); soloSeg.setReselect(true);
        soloSeg.onChange = [this](int i) { soloPick(i); };
        del.icon([](juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) { g.setColour(c); g.drawLine(r.getX() + 3, r.getY() + 3, r.getRight() - 3, r.getBottom() - 3, 1.6f); g.drawLine(r.getRight() - 3, r.getY() + 3, r.getX() + 3, r.getBottom() - 3, 1.6f); });
        addAndMakeVisible(del); del.onClick = [this] { plot.removeSelected(); };
        addAndMakeVisible(dynPower); dynPower.onClick = [this] { dynParams().on.toggle(); mirror(); if (hooks.commit) hooks.commit(); };
        // sidechain: detector scope Broadband | In-Band, detector source All | Split | External (same APVTS parameters scScope / scSource)
        addChildComponent(scopeSeg); scopeSeg.setItems({ "Broadband", "In-Band" }); scopeSeg.setSmall(true); scopeSeg.setAccents({ pal().amber, pal().amber });
        scopeSeg.onChange = [this](int i) { ps.b[(size_t) plot.sel].scScope.commit((float) i); if (hooks.commit) hooks.commit(); repaint(); };
        addChildComponent(sourceSeg); sourceSeg.setItems({ "All", "Split", "External" }); sourceSeg.setSmall(true); sourceSeg.setAccents({ tonalColour(pal()), tonalColour(pal()), tonalColour(pal()) });
        sourceSeg.onChange = [this](int i) { ps.b[(size_t) plot.sel].scSource.commit((float) i); if (hooks.commit) hooks.commit(); repaint(); };
        applyTips();
        rebind();
    }

    void applyTips() {
        power.setTooltip(tr("Turns this band on or off.", "Porne\310\231te sau opre\310\231te aceast\304\203 band\304\203."));
        shape.setTooltip(tr("Filter type of the band (Bell, Shelf, Cut, Notch, Band-pass...).", "Tipul de filtru al benzii (Bell, Shelf, Cut, Notch, Band-pass...)."));
        slopeBtn.setTooltip(tr("Slope of the filter in dB/octave (6 to 96), independent of Q. Steeper = a narrower, more surgical skirt.", "Panta filtrului \303\256n dB/octav\304\203 (6 p\303\242n\304\203 la 96), independent\304\203 de Q. Mai abrupt = poal\304\203 mai \303\256ngust\304\203, mai chirurgical\304\203."));
        prev.setTooltip(tr("Previous band.", "Banda anterioar\304\203.")); next.setTooltip(tr("Next band.", "Banda urm\304\203toare."));
        scTog.setTooltip(tr("Shows or hides the sidechain detector settings (scope and source).", "Arat\304\203 sau ascunde set\304\203rile detectorului sidechain (domeniu \310\231i surs\304\203)."));
        stereoBtn.setTooltip(tr("Stereo placement of this band: Stereo, L, R, Mid, Side, Pan / Width, separate or linked for T and N.", "Plasarea stereo a benzii: Stereo, L, R, Mid, Side, Pan / Width, separat sau legat pentru T \310\231i N."));
        soloSeg.setTooltip(tr("Solo: Transient only, Tonal only, or the whole band (both streams). Exclusive across all bands; click again to switch off.", "Solo: doar Transient, doar Tonal sau toat\304\203 banda (ambele fluxuri). Exclusiv pe toate benzile; click din nou pentru a opri."));
        del.setTooltip(tr("Delete this band.", "\310\230terge aceast\304\203 band\304\203."));
        dynPower.setTooltip(tr("Turns dynamics on or off for the selected stream (both streams for a combined node).", "Porne\310\231te sau opre\310\231te dinamica pe fluxul selectat (pe ambele fluxuri la un nod combinat)."));
        kFreq->setTooltip(tr("Centre frequency of the band (10 Hz - 20 kHz). Double-click to type a value.", "Frecven\310\233a central\304\203 a benzii (10 Hz - 20 kHz). Dublu-click pentru a scrie o valoare."));
        kQ->setTooltip(tr("Q: bandwidth / resonance of the filter (also mouse wheel over the graph).", "Q: l\304\203\310\233imea de band\304\203 / rezonan\310\233a filtrului (\310\231i din roti\310\233a mouse-ului pe grafic)."));
        const auto g1 = tr("Inner arc: gain (-32 .. +32 dB). Outer green ring: Dynamic Range (-30 .. +30 dB): drag it left for compression, right for expansion. Double-click to type, Alt-click to reset.", "Arcul interior: gain (-32 .. +32 dB). Inelul verde exterior: Dynamic Range (-30 .. +30 dB): trage-l spre st\303\242nga pentru compresie, spre dreapta pentru expansiune. Dublu-click pentru a scrie, Alt-click pentru reset.");
        kT->setTooltip(g1); kN->setTooltip(g1);
        kThr->setTooltip(tr("Threshold (0 to -90 dB). Top = Auto (follows the slow average level). The green light is the detector level, the slim bar the gain change. Double-click = Auto.", "Threshold (0 p\303\242n\304\203 la -90 dB). Sus = Auto (urm\304\203re\310\231te nivelul mediu lent). Lumina verde este nivelul detectorului, bara sub\310\233ire schimbarea de gain. Dublu-click = Auto."));
        kAtk->setTooltip(tr("Attack of the dynamics envelope. Centre (50 %) = Auto; move it away from the centre to set it by hand. Alt-click = Auto.", "Atacul anvelopei dinamice. Centru (50 %) = Auto; mut\304\203-l din centru pentru a-l seta manual. Alt-click = Auto."));
        kRel->setTooltip(tr("Release of the dynamics envelope. Centre (50 %) = Auto; move it away from the centre to set it by hand. Alt-click = Auto.", "Revenirea anvelopei dinamice. Centru (50 %) = Auto; mut\304\203-l din centru pentru a-l seta manual. Alt-click = Auto."));
        kRatio->setTooltip(tr("Compression / expansion ratio (1:1 .. 12:1).", "Raportul de compresie / expansiune (1:1 .. 12:1)."));
        scopeSeg.setTooltip(tr("Sidechain detector scope: Broadband listens to the whole spectrum, In-Band only to this band.", "Domeniul detectorului sidechain: Broadband ascult\304\203 tot spectrul, In-Band doar aceast\304\203 band\304\203.")); sourceSeg.setTooltip(tr("Sidechain detector source: All (full signal), Split (the isolated stream) or External (DAW sidechain input).", "Sursa detectorului sidechain: All (semnal complet), Split (fluxul izolat) sau External (intrarea sidechain din DAW)."));
    }

    int dynCh = 0;            // stream the dynamics controls edit (0 Transient, 1 Tonal); a combined node edits both through the Transient set
    bool dynOpen = false;     // legacy flag (the Details block was removed); kept so a rebuild snapshot stays valid
    void setDynOpen(bool) {}
    std::function<void()> onLayoutChange;
    void setStream(int c) { c = c == 1 ? 1 : 0; if (dynCh == c) return; dynCh = c; rebind(); repaint(); }

    static constexpr int kW = 648, kArrow = 8, kMainH = 266;   // header, section titles, FILTER | LEVEL | DYNAMICS row, ratio row, sidechain summary row
    int wantedHeight() const { return kArrow + kMainH; }
    bool scOpen = false;
    void setScOpen(bool o) { scOpen = o; layoutNow(); repaint(); }
    void setArrowX(int x) { arrowX = x; repaint(); }

    void cancelInteraction() { for (auto* k : { kFreq.get(), kQ.get(), kAtk.get(), kRel.get() }) k->cancelInteraction(); kT->cancelInteraction(); kN->cancelInteraction(); kThr->cancelInteraction(); kRatio->cancelInteraction(); }
    void refresh() {
        const bool comb = combinedNow();
        if (comb != lastComb) { lastComb = comb; layoutNow(); kT->repaint(); if (onLayoutChange) onLayoutChange(); }
        kT->cfg.colour = comb ? pal().amber : transColour(pal());
        kN->setVisible(!comb);
        for (auto* k : { kFreq.get(), kQ.get(), kAtk.get(), kRel.get() }) k->refresh();
        kT->refresh(); kN->refresh(); kThr->refresh(); kRatio->refresh();
        const auto& h = ps.b[(size_t) plot.sel];
        power.setOn(h.on.getBool()); power.setWarn(!h.on.getBool());
        soloSeg.setSelected(h.soloT.getBool() && h.soloN.getBool() ? 2 : (h.soloT.getBool() ? 0 : (h.soloN.getBool() ? 1 : -1)));
        scopeSeg.setSelected(h.scScope.getInt()); sourceSeg.setSelected(h.scSource.getInt());
        dynPower.setOn(dynParams().on.getBool());
        const juce::Colour sc = comb ? pal().amber : (dynStream() == 0 ? transColour(pal()) : tonalColour(pal()));
        for (auto* k : { kAtk.get(), kRel.get() }) k->cfg.colour = sc;
        setAlpha(h.on.getBool() ? 1.0f : 0.8f);
        repaint();
    }
    void rebind() {
        auto& h = ps.b[(size_t) plot.sel]; auto& D = dynParams();
        kFreq->cfg.param = h.freq; kQ->cfg.param = h.q;
        kT->cfg.gain = h.tGain; kN->cfg.gain = h.nGain; kT->cfg.range = h.dynT.range; kN->cfg.range = h.dynN.range;
        kThr->cfg.thresh = D.thresh; kThr->cfg.autoP = D.aThresh;
        kAtk->cfg.param = D.attack; kAtk->cfg.autoParam = D.aAtt; kRel->cfg.param = D.release; kRel->cfg.autoParam = D.aRel;
        kRatio->cfg.ratio = D.ratio;
        for (auto* k : { kFreq.get(), kQ.get(), kAtk.get(), kRel.get() }) k->repaint();
        kT->repaint(); kN->repaint(); kThr->repaint(); kRatio->repaint();
        lastComb = !combinedNow(); if (isShowing()) refresh();
    }
    juce::String stereoName() const {
        auto& h = ps.b[(size_t) plot.sel]; const bool link = h.link.getBool(); const int m = link ? h.stereo.getInt() : (stereoCh == 0 ? h.stereo.getInt() : h.nStereo.getInt());
        static const char* en[6] = { "Stereo", "Left", "Right", "Mid", "Side", "Pan/Width" };
        static const char* ro[6] = { "Stereo", "St\303\242nga", "Dreapta", "Mid", "Side", "Pan/L\304\203time" };
        return juce::String::fromUTF8(prefs().ro ? ro[m] : en[m]);
    }
    int stereoCh = 0;         // 0 = Transient stream, 1 = Tonal stream (shared with the stereo popover)
    PH& dynOnParam() { return dynParams().on; }

    PopCard::ShadowCache shadowCache;   // per instance (no DLL-level static images)
    static bool gradOkLocal(float y1, float y2) noexcept { return std::isfinite(y1) && std::isfinite(y2) && std::abs(y2 - y1) >= 1.0f; }
    void paint(juce::Graphics& g) override {
        const auto& p = pal();
        auto card = getLocalBounds().toFloat().withTrimmedTop((float) kArrow).reduced(1.0f);
        PopCard::paintShadow(g, card.toNearestInt().reduced(2), 14, 1.0f, shadowCache);
        {   // floating console: #121317 at 92 %, with a subtle vertical glass gradient (a touch lighter on top)
            const auto base = frostedBase(p.light, p.panel2).withAlpha(0xEB / 255.0f);
            if (gradOkLocal(card.getY(), card.getBottom())) g.setGradientFill(juce::ColourGradient(base.brighter(p.light ? 0.0f : 0.07f), 0.0f, card.getY(), base.darker(p.light ? 0.0f : 0.10f), 0.0f, card.getBottom(), false));
            else g.setColour(base);
            g.fillRoundedRectangle(card, 14.0f);
        }
        const auto edge = p.light ? juce::Colours::black.withAlpha(0.12f) : juce::Colours::white.withAlpha(0.12f);
        g.setColour(edge); g.drawRoundedRectangle(card, 14.0f, 1.0f);
        // Top ambient glow + rim light taken from the selected band's colour (soft reflection on the upper edge)
        if (card.getWidth() > 2.0f && card.getHeight() > 2.0f && plot.sel >= 0 && plot.sel < kNumBands) {
            const auto glowC = bandColour(plot.sel); const float cy0 = card.getY(), cx0 = card.getX(), cx1 = card.getRight();
            if (std::isfinite(cy0) && std::isfinite(cx0) && std::isfinite(cx1)) {
                juce::Graphics::ScopedSaveState ss(g);
                juce::Path rr; rr.addRoundedRectangle(card, 14.0f); g.reduceClipRegion(rr);
                if (cy0 + 22.0f - cy0 >= 1.0f) {
                    g.setGradientFill(juce::ColourGradient(glowC.withAlpha(0.16f), 0.0f, cy0, glowC.withAlpha(0.0f), 0.0f, cy0 + 22.0f, false));
                    g.fillRect(cx0, cy0, card.getWidth(), 22.0f);
                }
                const float rx0 = cx0 + 14.0f, rx1 = cx1 - 14.0f;
                if (rx1 - rx0 >= 2.0f) {
                    juce::ColourGradient rim(glowC.withAlpha(0.0f), rx0, 0.0f, glowC.withAlpha(0.0f), rx1, 0.0f, false);
                    rim.addColour(0.5, glowC.withAlpha(0.60f));
                    g.setGradientFill(rim); g.fillRect(rx0, cy0, rx1 - rx0, 1.0f);
                }
            }
        }
        // arrow
        if (arrowX >= 0) {
            juce::Path a; const float ax = (float) juce::jlimit(30, getWidth() - 30, arrowX);
            a.startNewSubPath(ax - 7, (float) kArrow + 1.0f); a.lineTo(ax, 1.5f); a.lineTo(ax + 7, (float) kArrow + 1.0f); a.closeSubPath();
            g.setColour(frostedBase(p.light, p.panel2).withAlpha(0xEB / 255.0f)); g.fillPath(a); g.setColour(edge); g.strokePath(a, juce::PathStrokeType(1.0f));
            g.setColour(p.panel2.brighter(p.light ? 0.0f : 0.14f)); g.fillRect(ax - 6.0f, (float) kArrow + 0.5f, 12.0f, 2.0f);
        }
        // header row: band number dot + multi count
        const auto bc = bandColour(plot.sel);
        auto nav = navArea(); g.setColour(bc); g.fillEllipse(nav.getCentreX() - 10.0f, nav.getY() + 0.0f, 20.0f, 20.0f);
        g.setColour(juce::Colour(0xff0a0a10)); g.setFont(mono(10.5f)); g.drawText(juce::String(plot.sel + 1), juce::Rectangle<float>(nav.getCentreX() - 10.0f, nav.getY(), 20.0f, 20.0f), juce::Justification::centred);
        if (plot.multiCount() > 1) { g.setColour(p.text3); g.setFont(ui(10.5f)); g.drawText("(" + juce::String(plot.multiCount()) + " " + tr("bands", "benzi") + ")", juce::Rectangle<float>(nav.getX() - 10, nav.getBottom() + 2.0f, nav.getWidth() + 20, 14), juce::Justification::centred); }
        g.setColour(p.text3); g.setFont(uiSemi(9.5f)); g.drawText("SOLO", kSoloX - 36, kArrow + 8, 32, 28, juce::Justification::centredRight);
        // section titles and dividers
        const bool comb = combinedNow(); const int yt = kYTitle, yb = kYMain;
        g.setColour(p.text3); g.setFont(uiSemi(9.5f));
        g.drawText("FILTER", 12, yt, 120, 14, juce::Justification::centredLeft);
        { const int lx = kLevelX; g.drawText("LEVEL", lx, yt, 44, 14, juce::Justification::centredLeft);
          g.setFont(uiSemi(10.0f));
          if (comb) { g.setColour(pal().amber); g.drawText(juce::String::fromUTF8(FIDIU_GLYPH_T FIDIU_GLYPH_N " ") + tr("COMBINED", "COMBINAT"), lx + 44, yt, 150, 14, juce::Justification::centredLeft); }
          else { g.setColour(transColour(p)); g.drawText(juce::String::fromUTF8(FIDIU_GLYPH_T), lx + 44, yt, 14, 14, juce::Justification::centred); g.setColour(tonalColour(p)); g.drawText(juce::String::fromUTF8(FIDIU_GLYPH_N), lx + 58, yt, 14, 14, juce::Justification::centred); g.setColour(p.text3); g.drawText(tr("SEPARATE", "SEPARAT"), lx + 76, yt, 110, 14, juce::Justification::centredLeft); } }
        {   const juce::Colour sc = comb ? p.amber : (dynStream() == 0 ? transColour(p) : tonalColour(p));
            const juce::String who = comb ? juce::String::fromUTF8(FIDIU_GLYPH_T FIDIU_GLYPH_N " T+N") : (dynStream() == 0 ? juce::String::fromUTF8(FIDIU_GLYPH_T " TRANSIENT") : juce::String::fromUTF8(FIDIU_GLYPH_N " TONAL"));
            g.setColour(p.text3); g.setFont(uiSemi(9.5f)); g.drawText("DYNAMICS", kDynX + 24, yt, 70, 14, juce::Justification::centredLeft);
            g.setColour(sc); g.setFont(uiSemi(10.0f)); g.drawText(who, kDynX + 24 + 66, yt, 140, 14, juce::Justification::centredLeft); }
        g.setColour(p.line.withAlpha(0.7f)); g.fillRect((float) kLevelX - 10.0f, (float) yb + 4.0f, 1.0f, 128.0f); g.fillRect((float) kDynX - 10.0f, (float) yb + 4.0f, 1.0f, 128.0f);
        // ratio row label
        g.setColour(p.text3); g.setFont(uiSemi(9.5f)); g.drawText("RATIO", kDynX, yb + 142, 44, 22, juce::Justification::centredLeft);
        // sidechain summary row
        const int ys = kYSc;
        g.setColour(p.line.withAlpha(0.8f)); g.fillRect(12.0f, (float) ys - 5.0f, (float) kW - 24.0f, 1.0f);
        {   const auto& b = ps.b[(size_t) plot.sel]; const int sc = juce::jlimit(0, 1, b.scScope.getInt()), so = juce::jlimit(0, 2, b.scSource.getInt());
            g.setColour(p.text3); g.setFont(uiSemi(9.5f)); g.drawText("SIDECHAIN", 12, ys, 80, 24, juce::Justification::centredLeft);
            static const char* scN[2] = { "Broadband", "In-Band" }; static const char* soN[3] = { "All", "Split", "External" };
            const bool noExt = so == 2 && !proc.externalSidechainBusEnabled.load();
            g.setFont(mono(10.5f)); g.setColour(noExt ? p.coral : p.amber);
            g.drawText(juce::String(scN[sc]) + juce::String::fromUTF8(" \342\200\242 ") + soN[so] + (noExt ? juce::String(" (no input)") : juce::String()), 92, ys, 138, 24, juce::Justification::centredLeft, true); }
    }

    void resized() override { layoutNow(); }
    void layoutNow() {
        const bool comb = combinedNow();
        const int ya = kArrow + 8;                    // header row
        power.setBounds(14, ya + 4, 20, 20);
        shape.setBounds(46, ya + 1, 96, 26); slopeBtn.setBounds(148, ya + 1, 96, 26); stereoBtn.setBounds(250, ya + 1, 104, 26);
        soloSeg.setBounds(kSoloX, ya + 2, 112, 24);
        const int navX = kW - 12 - 26 - 8 - 84; navAreaX = navX;
        prev.setBounds(navX, ya + 4, 18, 20); next.setBounds(navX + 66, ya + 4, 18, 20);
        del.setBounds(kW - 12 - 26, ya + 1, 26, 26);
        const int yb = kYMain;
        kFreq->setBounds(12, yb + 29, 70, 80); kQ->setBounds(82, yb + 29, 70, 80);
        kT->setBounds(comb ? kLevelX + FGainKnob::kW / 2 : kLevelX, yb, FGainKnob::kW, FGainKnob::kH); kN->setBounds(kLevelX + FGainKnob::kW, yb, FGainKnob::kW, FGainKnob::kH);
        dynPower.setBounds(kDynX + 1, kYTitle - 2, 16, 16);
        kThr->setBounds(kDynX - 4, yb, 70, 136); kAtk->setBounds(kDynX + 70, yb + 27, 70, 80); kRel->setBounds(kDynX + 140, yb + 27, 70, 80);
        kRatio->setBounds(kDynX + 44, yb + 142, 166, 22);
        const int ys = kYSc;
        scTog.setBounds(206, ys, 72, 24);
        scopeSeg.setVisible(scOpen); sourceSeg.setVisible(scOpen);
        { const int srcW = 176, scW = 136; const int srcX = kW - 12 - srcW; sourceSeg.setBounds(srcX, ys, srcW, 24); scopeSeg.setBounds(srcX - 8 - scW, ys, scW, 24); }
        repaint();
    }
    // hit-testing: the transparent arrow margin must not eat clicks on the plot
    bool hitTest(int, int y) override { return y >= kArrow - 2; }

private:
    static constexpr int kYTitle = kArrow + 8 + 28 + 8, kYMain = kYTitle + 16, kYSc = kYMain + 142 + 22 + 12, kSoloX = 396, kLevelX = 168, kDynX = 424;
    FidiuSplitEQAudioProcessor& proc; ParamSet& ps; PlotComponent& plot; Hooks hooks;
    std::unique_ptr<FKnob> kFreq, kQ, kAtk, kRel; std::unique_ptr<FGainKnob> kT, kN; std::unique_ptr<FThreshSlider> kThr; std::unique_ptr<FRatioSlider> kRatio;
    FButton power{ "", FButton::Power }, shape{ "", FButton::Flat }, slopeBtn{ "", FButton::Mini }, prev{ "", FButton::Icon }, next{ "", FButton::Icon },
            scTog{ "", FButton::Mini }, stereoBtn{ "", FButton::Flat }, del{ "", FButton::Icon }, dynPower{ "", FButton::Power };
    FSeg soloSeg, scopeSeg, sourceSeg; int arrowX = -1; int navAreaX = 0; bool lastComb = false;

    int typeNow() const { return ps.b[(size_t) plot.sel].type.getInt(); }
    bool combinedNow() const { return plot.isCombined(plot.sel); }
    int dynStream() const { return combinedNow() ? 0 : dynCh; }
    BandHandles::Dyn& dynParams() { return dynStream() == 0 ? ps.b[(size_t) plot.sel].dynT : ps.b[(size_t) plot.sel].dynN; }
    bool dynEnabled() { return dynParams().on.getBool() && ps.b[(size_t) plot.sel].on.getBool(); }
    // A combined node has one set of dynamics controls: whatever is shown (the Transient set) is copied to the Tonal stream.
    void mirror() {
        if (!combinedNow()) return;
        auto& h = ps.b[(size_t) plot.sel]; auto& A = h.dynT; auto& B = h.dynN;
        auto cp = [](const PH& a, const PH& b) { if (a.valid() && b.valid() && a.get() != b.get()) b.commit(a.get()); };
        cp(A.on, B.on); cp(A.range, B.range); cp(A.thresh, B.thresh); cp(A.aThresh, B.aThresh); cp(A.ratio, B.ratio);
        cp(A.attack, B.attack); cp(A.aAtt, B.aAtt); cp(A.release, B.release); cp(A.aRel, B.aRel);
    }
    juce::Rectangle<float> navArea() const { return { (float) navAreaX + 12.0f, (float) (kArrow + 8 + 4), 60.0f, 20.0f }; }
    void soloPick(int i) {   // 0 = Transient, 1 = Tonal, 2 = both streams (whole band); exclusive across bands, a second click on the active one switches it off
        const int bi = plot.sel; auto& h = ps.b[(size_t) bi];
        const bool wantT = i == 0 || i == 2, wantN = i == 1 || i == 2;
        const bool already = h.soloT.getBool() == wantT && h.soloN.getBool() == wantN;
        for (auto& x : ps.b) { x.soloT.commitBool(false); x.soloN.commitBool(false); }
        if (!already) { h.soloT.commitBool(wantT); h.soloN.commitBool(wantN); }
    }

    void stepBand(int d) {
        std::vector<int> on; for (int i = 0; i < kNumBands; ++i) if (plot.isPlaced(i)) on.push_back(i);
        if (on.empty()) return; int k = 0; for (size_t j = 0; j < on.size(); ++j) if (on[j] == plot.sel) k = (int) j;
        k = (k + d + (int) on.size()) % (int) on.size(); plot.selectOnly(on[(size_t) k]);
    }
    void showTypeMenu() {
        juce::PopupMenu m; const int cur = typeNow();
        juce::Component::SafePointer<BandPanel> sp(this);
        for (int t = 0; t < 6; ++t) m.addItem(PlotComponent::typeName(t), true, cur == t, [sp, t] { if (sp == nullptr) return; auto& s = *sp; for (int i = 0; i < kNumBands; ++i) if (s.plot.isMulti(i)) { setBandType(s.ps.b[(size_t) i], t); s.ps.b[(size_t) i].on.commitBool(true); } if (s.hooks.commit) s.hooks.commit(); });
        fidiu::ui::showMenuIn(m, juce::PopupMenu::Options().withTargetComponent(&shape).withMinimumWidth(shape.getWidth()));
    }
    void showSlopeMenu() {
        juce::PopupMenu m; const int cur = ps.b[(size_t) plot.sel].slope.getInt();
        juce::Component::SafePointer<BandPanel> sp(this);
        for (int r = 0; r < eq::kNumSlopes; ++r) { const int t = eq::kSlopeOrder[r]; m.addItem(juce::String(eq::kSlopeDb[t]) + " dB/oct", true, cur == t, [sp, t] { if (sp == nullptr) return; for (int i = 0; i < kNumBands; ++i) if (sp->plot.isMulti(i)) sp->ps.b[(size_t) i].slope.commit((float) t); if (sp->hooks.commit) sp->hooks.commit(); }); }
        fidiu::ui::showMenuIn(m, juce::PopupMenu::Options().withTargetComponent(&slopeBtn));
    }

};

} // namespace fidiu::ui
