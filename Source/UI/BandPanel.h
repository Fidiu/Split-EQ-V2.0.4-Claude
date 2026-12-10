#pragma once
// Floating band inspector (Pro Studio style), compact by default: header (power, shape, stereo, solo, Dynamics button, nav, delete) + one row
// FREQ | Q (or SLOPE for cut bands) | LEVEL (gain + signed Dynamic Range ring). The Dynamics button (or switching dynamics on from anywhere)
// expands it to the right: THRESHOLD, ATTACK, RELEASE, RATIO, and the sidechain detector settings under the filter knobs.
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
        auto mk = [&](FKnob::Cfg c) { c.inspector = true; c.balloon = &balloon; auto k = std::make_unique<FKnob>(std::move(c)); addAndMakeVisible(*k); return k; };
        FKnob::Cfg cf; cf.label = "FREQ"; cf.balloonTitle = "Frequency"; cf.showDefault = true; cf.colour = pal().silver; cf.fmt = [](float v) { return fmtHz(v); }; cf.parse = [](const juce::String& s, double& o) { return parseFreq(s, o); };
        cf.onChanged = prop(&BandHandles::freq, true); cf.onCommit = commitFn; kFreq = mk(cf);
        FKnob::Cfg cq; cq.label = "Q"; cq.balloonTitle = "Q"; cq.showDefault = true; cq.colour = pal().silver; cq.fmt = [](float v) { return juce::String(v, 2); };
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
            c.onCommit = commitFn; c.balloon = &balloon;
            c.grFn = [this, trans] { return (float) (trans ? proc.bandTransGrDb[(size_t) plot.sel].load() : proc.bandTonalGrDb[(size_t) plot.sel].load()); };
            c.gainTitleFn = [this, trans] { return combinedNow() ? tr("Gain", "Gain") : (trans ? tr("Transient Gain", "Gain Transient") : tr("Tonal Gain", "Gain Tonal")); };
            auto k = std::make_unique<FGainKnob>(std::move(c)); addAndMakeVisible(*k); return k;
        };
        kT = mkG(true); kN = mkG(false);

        // dynamics: threshold slider, attack / release (centre = Auto), ratio slider
        { FThreshSlider::Cfg c; c.levelFn = [this] { return (float) (dynStream() == 0 ? proc.bandTransLvlDb[(size_t) plot.sel].load() : proc.bandTonalLvlDb[(size_t) plot.sel].load()); };
          c.grFn = [this] { return (float) (dynStream() == 0 ? proc.bandTransGrDb[(size_t) plot.sel].load() : proc.bandTonalGrDb[(size_t) plot.sel].load()); };
          c.enabledFn = [this] { return dynEnabled(); }; c.onChanged = [this] { mirror(); }; c.onCommit = commitFn; c.balloon = &balloon;
          kThr = std::make_unique<FThreshSlider>(std::move(c)); addAndMakeVisible(*kThr); }
        auto mkTime = [&](const char* lbl, bool atk) {
            FKnob::Cfg c; c.label = lbl; c.colour = pal().silver; c.centreAuto = true; c.fmt = [](float v) { return fmtMs(v); }; c.onCommit = commitFn;
            c.enabledFn = [this] { return dynEnabled(); }; c.onChanged = [this](float, float) { mirror(); }; (void) atk;
            return mk(c);
        };
        kAtk = mkTime("ATTACK", true); kRel = mkTime("RELEASE", false);
        { FRatioSlider::Cfg c; c.enabledFn = [this] { return dynEnabled(); }; c.onChanged = [this] { mirror(); }; c.onCommit = commitFn; c.balloon = &balloon;
          kRatio = std::make_unique<FRatioSlider>(std::move(c)); addAndMakeVisible(*kRatio); }

        addAndMakeVisible(power); power.onClick = [this] { const bool v = !ps.b[(size_t) plot.sel].on.getBool(); for (int i = 0; i < kNumBands; ++i) if (plot.isMulti(i)) setBandOn(ps.b[(size_t) i], v); if (hooks.commit) hooks.commit(); };
        shape.icon([this](juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) { icons::shape(g, r, c, typeNow()); });
        shape.chevron();   // the type shows as its symbol only (name in the tooltip and in the list)
        addAndMakeVisible(shape); shape.onClick = [this] { showTypeMenu(); };
        slopeBtn.chevron(); slopeBtn.textFn([this] { return juce::String(eq::kSlopeDb[std::clamp(ps.b[(size_t) plot.sel].slope.getInt(), 0, 8)]) + " dB/oct"; });
        addAndMakeVisible(slopeBtn); slopeBtn.onClick = [this] { showSlopeMenu(); };
        addChildComponent(balloon);
        prev.setButtonText(juce::String::fromUTF8("\342\200\271")); next.setButtonText(juce::String::fromUTF8("\342\200\272"));
        for (auto* b : { &prev, &next }) { addAndMakeVisible(*b); }
        prev.onClick = [this] { stepBand(-1); }; next.onClick = [this] { stepBand(1); };
        dynBtn.accent(pal().amber); dynBtn.textFn([this] { return juce::String::fromUTF8(dynOpen ? "\302\253" : "\302\273"); });
        addAndMakeVisible(dynBtn); dynBtn.onClick = [this] { setDynOpen(!dynOpen); };
        stereoBtn.textFn([this] { return stereoName(); }); stereoBtn.alignLeft();
        stereoBtn.icon([](juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) { g.setColour(c); g.drawEllipse(r.getX() + 1, r.getCentreY() - 4.5f, 9, 9, 1.6f); g.drawEllipse(r.getRight() - 10, r.getCentreY() - 4.5f, 9, 9, 1.6f); });
        addAndMakeVisible(stereoBtn); stereoBtn.onClick = [this] { if (hooks.toggleStereoPop) hooks.toggleStereoPop(stereoBtn); };
        addAndMakeVisible(soloSeg); soloSeg.setSmall(true); soloSeg.setItems({ juce::String::fromUTF8(FIDIU_GLYPH_T), juce::String::fromUTF8(FIDIU_GLYPH_N), juce::String::fromUTF8(FIDIU_GLYPH_T FIDIU_GLYPH_N) });
        soloSeg.setIcons({ seg_icons::splitT, seg_icons::splitN, seg_icons::splitBoth });   // icons only: the names are in the tooltips
        soloSeg.setItemTips({ [] { return tr("Solo Transient: hear only the Transient stream of this band", "Solo Transient: auzi doar fluxul Transient al acestei benzi"); },
                              [] { return tr("Solo Tonal: hear only the Tonal stream of this band", "Solo Tonal: auzi doar fluxul Tonal al acestei benzi"); },
                              [] { return tr("Solo the whole band (Transient + Tonal)", "Solo pe toat\304\203 banda (Transient + Tonal)"); } });
        soloSeg.setAccents({ transColour(pal()), tonalColour(pal()), pal().amber }); soloSeg.setSelected(-1); soloSeg.setReselect(true);
        soloSeg.onChange = [this](int i) { soloPick(i); };
        del.icon([](juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) { g.setColour(c); g.drawLine(r.getX() + 3, r.getY() + 3, r.getRight() - 3, r.getBottom() - 3, 1.6f); g.drawLine(r.getRight() - 3, r.getY() + 3, r.getX() + 3, r.getBottom() - 3, 1.6f); });
        addAndMakeVisible(del); del.onClick = [this] { plot.removeSelected(); };
        // Dynamics power per stream: Transient at the top-left of its gain knob, Tonal at the top-right of its knob (a combined node has the one at the left, for both streams)
        addAndMakeVisible(powT); addAndMakeVisible(powN);
        powT.accentFn([this] { return combinedNow() ? pal().amber : transColour(pal()); }); powN.accentFn([] { return tonalColour(pal()); });
        powT.onClick = [this] { if (!combinedNow()) setStream(0); ps.b[(size_t) plot.sel].dynT.on.toggle(); mirror(); if (hooks.commit) hooks.commit(); };
        powN.onClick = [this] { setStream(1); ps.b[(size_t) plot.sel].dynN.on.toggle(); if (hooks.commit) hooks.commit(); };
        // sidechain: detector scope Broadband | In-Band, detector source All | Split | External (same APVTS parameters scScope / scSource)
        addChildComponent(scopeSeg); scopeSeg.setItems({ "Broadband", "In-Band" }); scopeSeg.setSmall(true); scopeSeg.setAccents({ pal().amber, pal().amber });
        scopeSeg.onChange = [this](int i) { ps.b[(size_t) plot.sel].scScope.commit((float) i); if (hooks.commit) hooks.commit(); repaint(); };
        addChildComponent(sourceSeg); sourceSeg.setItems({ "All", "Split", "External" }); sourceSeg.setSmall(true); sourceSeg.setAccents({ tonalColour(pal()), tonalColour(pal()), tonalColour(pal()) });
        sourceSeg.onChange = [this](int i) { ps.b[(size_t) plot.sel].scSource.commit((float) i); if (hooks.commit) hooks.commit(); repaint(); };
        applyTips();
        rebind();
    }

    void applyTips() {
        power.hostParam([this] { return ps.b[(size_t) plot.sel].on; });
        powT.hostParam([this] { return ps.b[(size_t) plot.sel].dynT.on; }); powN.hostParam([this] { return ps.b[(size_t) plot.sel].dynN.on; });
        soloSeg.setHostParams([this](int i) { auto& h = ps.b[(size_t) plot.sel]; return i == 1 ? h.soloN : h.soloT; });   // ◆ -> Solo Transient, ● -> Solo Tonal, ◆● -> Solo Transient
        power.setTooltip(tr("Turns this band on or off.", "Porne\310\231te sau opre\310\231te aceast\304\203 band\304\203."));
        shape.setTooltip(tr("Filter type of the band (Bell, Shelf, Cut, Notch, Band-pass...).", "Tipul de filtru al benzii (Bell, Shelf, Cut, Notch, Band-pass...)."));
        slopeBtn.setTooltip(tr("Slope of the filter in dB/octave (6 to 96), independent of Q. Steeper = a narrower, more surgical skirt.", "Panta filtrului \303\256n dB/octav\304\203 (6 p\303\242n\304\203 la 96), independent\304\203 de Q. Mai abrupt = poal\304\203 mai \303\256ngust\304\203, mai chirurgical\304\203."));
        prev.setTooltip(tr("Previous band.", "Banda anterioar\304\203.")); next.setTooltip(tr("Next band.", "Banda urm\304\203toare."));
        dynBtn.setTooltip(tr("\302\273 / \302\253  Shows or hides the dynamics part (Threshold, Sidechain, Ratio, Attack, Release). Opens by itself when dynamics is switched on.", "\302\273 / \302\253  Arat\304\203 sau ascunde partea de dinamic\304\203 (Threshold, Sidechain, Ratio, Attack, Release). Se deschide singur c\303\242nd porne\310\231ti dinamica."));
        stereoBtn.setTooltip(tr("Stereo placement of this band: Stereo, L, R, Mid, Side, Pan / Width, separate or linked for T and N.", "Plasarea stereo a benzii: Stereo, L, R, Mid, Side, Pan / Width, separat sau legat pentru T \310\231i N."));
        soloSeg.setTooltip(tr("Solo: Transient only, Tonal only, or the whole band (both streams). Exclusive across all bands; click again to switch off.", "Solo: doar Transient, doar Tonal sau toat\304\203 banda (ambele fluxuri). Exclusiv pe toate benzile; click din nou pentru a opri."));
        del.setTooltip(tr("Delete this band.", "\310\230terge aceast\304\203 band\304\203."));
        powT.setTooltip(tr("Dynamics on / off for the Transient stream (both streams for a combined node).", "Porne\310\231te sau opre\310\231te dinamica pe fluxul Transient (pe ambele fluxuri la un nod combinat)."));
        powN.setTooltip(tr("Dynamics on / off for the Tonal stream.", "Porne\310\231te sau opre\310\231te dinamica pe fluxul Tonal."));
        // knobs / sliders: no tooltip, the hover balloon (name + value) replaces it
        scopeSeg.setIcons({ seg_icons::broadband, seg_icons::inBand });
        scopeSeg.setItemTips({ [] { return tr("Broadband: the detector listens to the whole spectrum", "Broadband: detectorul ascult\304\203 tot spectrul"); },
                               [] { return tr("In-Band: the detector listens only to this band's frequency range", "In-Band: detectorul ascult\304\203 doar domeniul de frecven\310\233\304\203 al acestei benzi"); } });
        sourceSeg.setIcons({ seg_icons::wave,
            [this](juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) { if (combinedNow()) seg_icons::splitBoth(g, r, c); else if (dynStream() == 0) seg_icons::splitT(g, r, c); else seg_icons::splitN(g, r, c); },
            seg_icons::external });
        sourceSeg.setItemTips({ [] { return tr("All: the detector listens to the full input signal", "All: detectorul ascult\304\203 semnalul complet de intrare"); },
            [this] { return combinedNow() ? tr("Split: the detector listens to the isolated Transient + Tonal streams", "Split: detectorul ascult\304\203 fluxurile izolate Transient + Tonal")
                                          : (dynStream() == 0 ? tr("Split: the detector listens only to the Transient stream", "Split: detectorul ascult\304\203 doar fluxul Transient") : tr("Split: the detector listens only to the Tonal stream", "Split: detectorul ascult\304\203 doar fluxul Tonal")); },
            [] { return tr("External: the detector listens to the DAW sidechain input", "External: detectorul ascult\304\203 intrarea sidechain din DAW"); } });
        scopeSeg.setTooltip(tr("Sidechain detector scope: Broadband listens to the whole spectrum, In-Band only to this band.", "Domeniul detectorului sidechain: Broadband ascult\304\203 tot spectrul, In-Band doar aceast\304\203 band\304\203.")); sourceSeg.setTooltip(tr("Sidechain detector source: All (full signal), Split (the isolated stream) or External (DAW sidechain input).", "Sursa detectorului sidechain: All (semnal complet), Split (fluxul izolat) sau External (intrarea sidechain din DAW)."));
    }

    int dynCh = 0;            // stream the dynamics controls edit (0 Transient, 1 Tonal); a combined node edits both through the Transient set
    bool dynOpen = false;     // Dynamics section (and sidechain detector) expanded
    void setDynOpen(bool o) { if (dynOpen == o) return; dynOpen = o; layoutNow(); repaint(); if (onLayoutChange) onLayoutChange(); }
    std::function<void()> onLayoutChange;
    void setStream(int c) { c = c == 1 ? 1 : 0; if (dynCh == c) return; dynCh = c; rebind(); layoutNow(); repaint(); }

    // Constant height. Closed: header + FREQ / Q / GAIN hugging the left edge. Open (» / «): the dynamics part on the right (Threshold, Sidechain, Ratio, Attack, Release).
    // The closed width follows the header: the Stereo button is as wide as its short name (Stereo, L, R, Mid, Side, P/W).
    static constexpr int kArrow = 8, kH = 200, kW = 660;
    int stereoBtnW() const { return (int) std::ceil(uiSemi(12.0f).getStringWidthFloat(stereoName())) + 46; }
    int hdrBtnX() const { return 92 + stereoBtnW() + 4; }                        // x of the » / « button
    int closedWidth() const { return juce::jmax(288, hdrBtnX() + 30 + 2 + 108); }   // » + the navigation block (108 px) + the margin
    int rightX() const { return kLevelX + (combinedNow() ? 1 : 2) * FGainKnob::kW + 4; }   // where the dynamics part starts (after the gain knob(s))
    int wantedWidth() const { return dynOpen ? juce::jmax(closedWidth(), rightX() + 228) : closedWidth(); }
    int wantedHeight() const { return kH; }
    bool scOpen = false;      // legacy flag (the Settings toggle was removed); kept so a rebuild snapshot stays valid
    void setScOpen(bool o) { scOpen = o; }
    void setArrowX(int x) { arrowX = x; repaint(); }
    float bandAlpha() const { return ps.b[(size_t) plot.sel].on.getBool() ? 1.0f : 0.8f; }
    void setPassThrough(bool b) { passThrough = b; }

    void cancelInteraction() { for (auto* k : { kFreq.get(), kQ.get(), kAtk.get(), kRel.get() }) k->cancelInteraction(); kT->cancelInteraction(); kN->cancelInteraction(); kThr->cancelInteraction(); kRatio->cancelInteraction(); }
    void refresh() {
        const bool comb = combinedNow();
        if (comb != lastComb) { lastComb = comb; layoutNow(); kT->repaint(); if (onLayoutChange) onLayoutChange(); }
        if (isCutNow() != lastCut) { lastCut = isCutNow(); layoutNow(); }
        { const bool a = anyDynOn(); if (a && !lastAnyDyn) setDynOpen(true); lastAnyDyn = a; }   // dynamics switched on (ring, menu, Alt-click...): the section opens by itself
        kT->cfg.colour = comb ? pal().amber : transColour(pal());
        kN->setVisible(!comb);
        for (auto* k : { kFreq.get(), kQ.get(), kAtk.get(), kRel.get() }) k->refresh();
        kT->refresh(); kN->refresh(); kThr->refresh(); kRatio->refresh();
        const auto& h = ps.b[(size_t) plot.sel];
        power.setOn(h.on.getBool()); power.setWarn(!h.on.getBool());
        soloSeg.setSelected(h.soloT.getBool() && h.soloN.getBool() ? 2 : (h.soloT.getBool() ? 0 : (h.soloN.getBool() ? 1 : -1)));
        scopeSeg.setSelected(h.scScope.getInt()); sourceSeg.setSelected(h.scSource.getInt()); if (lastCombSc != combinedNow() || lastDynChSc != dynStream()) { lastCombSc = combinedNow(); lastDynChSc = dynStream(); sourceSeg.repaint(); }
        { const auto& hh = ps.b[(size_t) plot.sel]; powT.setOn(hh.dynT.on.getBool()); powN.setOn(hh.dynN.on.getBool()); }
        { const int sw = stereoBtnW(); if (sw != lastStereoW) { lastStereoW = sw; layoutNow(); if (onLayoutChange) onLayoutChange(); } }   // the Stereo button follows the width of its (short) name
        const juce::Colour sc = comb ? pal().amber : (dynStream() == 0 ? transColour(pal()) : tonalColour(pal()));
        for (auto* k : { kAtk.get(), kRel.get() }) k->cfg.colour = sc;
        dynBtn.setOn(dynOpen); { const auto tn = PlotComponent::typeName(typeNow()); if (tn != lastTypeName) { lastTypeName = tn; shape.setTooltip(tn + tr("  (filter type)", "  (tipul filtrului)")); } }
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
        lastComb = !combinedNow();
        if (plot.sel != lastSelSeen) { lastSelSeen = plot.sel; lastAnyDyn = anyDynOn(); setDynOpen(lastAnyDyn); }   // another band: open only if it already has dynamics
        if (isShowing()) refresh();
    }
    juce::String stereoName() const {
        auto& h = ps.b[(size_t) plot.sel]; const bool link = h.link.getBool(); const int m = link ? h.stereo.getInt() : (stereoCh == 0 ? h.stereo.getInt() : h.nStereo.getInt());
        static const char* en[6] = { "Stereo", "L", "R", "Mid", "Side", "P/W" };   // short names on the button; the menu / popover keep the full names
        static const char* ro[6] = { "Stereo", "L", "R", "Mid", "Side", "P/W" };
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
        if (!dynOpen) return;
        const bool comb = combinedNow(); const int rx = rightX(), cx0 = rx + 56;
        g.setColour(p.line.withAlpha(0.7f)); g.fillRect((float) rx, (float) (kArrow + 40), 1.0f, (float) (kH - kArrow - 52));
        {   const auto& b = ps.b[(size_t) plot.sel]; const int so = juce::jlimit(0, 2, b.scSource.getInt());
            g.setColour(p.text3); g.setFont(uiSemi(9.5f)); g.drawText("SIDECHAIN", cx0, kYTitle, 70, 14, juce::Justification::centredLeft);
            if (so == 2 && !proc.externalSidechainBusEnabled.load()) { g.setColour(p.coral); g.setFont(mono(10.0f)); g.drawText("External: no input", cx0 + 60, kYTitle, 100, 14, juce::Justification::centredRight); }
            else {   // the current choice in words, right-aligned on the title row: "In-Band · Split ◆"
                juce::String v = juce::String(b.scScope.getInt() == 1 ? "In-Band" : "Broadband") + juce::String::fromUTF8(" \xc2\xb7 ") + (so == 0 ? "All" : (so == 1 ? "Split" : "External"));
                if (so == 1) v += " " + (comb ? juce::String::fromUTF8(FIDIU_GLYPH_T FIDIU_GLYPH_N) : juce::String::fromUTF8(dynStream() == 0 ? FIDIU_GLYPH_T : FIDIU_GLYPH_N));
                g.setColour(p.text2); g.setFont(uiSemi(10.0f)); g.drawText(v, cx0 + 60, kYTitle, 100, 14, juce::Justification::centredRight); } }
        g.setColour(p.text3); g.setFont(uiSemi(9.5f)); g.drawText("RATIO", cx0, kYRatio, 40, 22, juce::Justification::centredLeft);
        {   // which stream the dynamics controls edit: only its symbol, between the ATTACK and RELEASE labels
            const juce::Colour sc = comb ? p.amber : (dynStream() == 0 ? transColour(p) : tonalColour(p));
            const juce::String who = comb ? juce::String::fromUTF8(FIDIU_GLYPH_T FIDIU_GLYPH_N) : juce::String::fromUTF8(dynStream() == 0 ? FIDIU_GLYPH_T : FIDIU_GLYPH_N);
            g.setColour(sc); g.setFont(uiBold(11.0f)); g.drawText(who, cx0 + 80 - 16, kYKnobs + 47, 32, 16, juce::Justification::centred); }
    }

    void resized() override { layoutNow(); }
    void layoutNow() {
        const bool comb = combinedNow(); const int W = wantedWidth();
        const int ya = kArrow + 8;                    // header row
        power.setBounds(12, ya + 4, 20, 20);
        shape.setBounds(38, ya + 1, 50, 26);
        stereoBtn.setBounds(92, ya + 1, stereoBtnW(), 26);
        dynBtn.setBounds(hdrBtnX(), ya + 3, 30, 24);
        const int navX = W - 12 - 26 - 6 - 64; navAreaX = navX;   // band number, arrows and close sit ~4 px above the button row
        prev.setBounds(navX, ya, 18, 20); next.setBounds(navX + 46, ya, 18, 20);
        del.setBounds(W - 12 - 26, ya - 2, 26, 26);
        // second row: Slope (active on every filter type) and Solo (icons)
        slopeBtn.setBounds(12, kYSlope, 88, 20); slopeBtn.setEnabled(true); slopeBtn.setAlpha(1.0f);
        soloSeg.setBounds(106, kYSlope - 1, 84, 22);
        // knobs: FREQ, Q and GAIN share the same bottom line, and so do ATTACK / RELEASE; GAIN is the biggest
        kFreq->setBounds(4, kYk + 30, 52, 76); kQ->setBounds(56, kYk + 30, 52, 76);
        kT->setBounds(kLevelX, kYk, FGainKnob::kW, FGainKnob::kH); kN->setBounds(kLevelX + FGainKnob::kW, kYk, FGainKnob::kW, FGainKnob::kH);
        kN->setVisible(!comb);
        powT.setVisible(true);
        const int rx = rightX(), cx0 = rx + 56;
        for (auto* c : std::initializer_list<juce::Component*> { kThr.get(), kAtk.get(), kRel.get(), kRatio.get(), &scopeSeg, &sourceSeg }) c->setVisible(dynOpen);
        // Dynamics power per stream, in the corner of its gain knob (Transient top-left, Tonal top-right)
        powT.setBounds(kLevelX + 40 - 33 - 9 + 1, kYk + 3, 18, 18);
        powN.setVisible(!comb); powN.setBounds(kLevelX + FGainKnob::kW + 40 + 33 - 9, kYk + 3, 18, 18);
        kThr->setBounds(rx + 6, kYTitle - 2, 44, 140);
        scopeSeg.setBounds(cx0, kYTitle + 16, 60, 20); sourceSeg.setBounds(cx0 + 66, kYTitle + 16, 94, 20);
        kRatio->setBounds(cx0 + 40, kYRatio, 120, 22);
        kAtk->setBounds(cx0 + 1, kYKnobs, 70, 63); kRel->setBounds(cx0 + 89, kYKnobs, 70, 63);
        balloon.toFront(false);
        repaint();
    }
    // hit-testing: the transparent arrow margin must not eat clicks on the plot
    bool hitTest(int, int y) override { return !passThrough && y >= kArrow - 2; }

private:
    static constexpr int kYSlope = kArrow + 8 + 28 + 4, kYk = 76, kLevelX = 108, kYTitle = kArrow + 8 + 30, kYRatio = 89, kYKnobs = 118;
    ValueBalloon balloon;   // the hover balloon (name + value) of every knob / slider; declared first so it outlives them
    FidiuSplitEQAudioProcessor& proc; ParamSet& ps; PlotComponent& plot; Hooks hooks;
    std::unique_ptr<FKnob> kFreq, kQ, kAtk, kRel; std::unique_ptr<FGainKnob> kT, kN; std::unique_ptr<FThreshSlider> kThr; std::unique_ptr<FRatioSlider> kRatio;
    FButton power{ "", FButton::Power }, shape{ "", FButton::Flat }, slopeBtn{ "", FButton::Mini }, prev{ "", FButton::Icon }, next{ "", FButton::Icon },
            dynBtn{ "", FButton::Mini }, stereoBtn{ "", FButton::Flat }, del{ "", FButton::Icon }, powT{ "", FButton::Power }, powN{ "", FButton::Power };
    int lastStereoW = 0;
    bool lastCombSc = false; int lastDynChSc = -1; juce::String lastTypeName;
    FSeg soloSeg, scopeSeg, sourceSeg; int arrowX = -1; int navAreaX = 0; bool lastComb = false, lastCut = false, lastAnyDyn = false, passThrough = false; int lastSelSeen = -1;

    int typeNow() const { return ps.b[(size_t) plot.sel].type.getInt(); }
    bool isCutNow() const { const int t = typeNow(); return t == 3 || t == 4; }
    bool anyDynOn() const { const auto& h = ps.b[(size_t) plot.sel]; return h.dynT.on.getBool() || h.dynN.on.getBool(); }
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
    juce::Rectangle<float> navArea() const { return { (float) navAreaX + 2.0f, (float) (kArrow + 8), 60.0f, 20.0f }; }
    void soloPick(int i) {   // 0 = Transient, 1 = Tonal, 2 = both streams (whole band); exclusive across bands, a second click on the active one switches it off
        const int bi = plot.sel; auto& h = ps.b[(size_t) bi];
        const bool wantT = i == 0 || i == 2, wantN = i == 1 || i == 2;
        const bool already = h.soloT.getBool() == wantT && h.soloN.getBool() == wantN;
        const bool multi = juce::ModifierKeys::currentModifiers.isCtrlDown() || juce::ModifierKeys::currentModifiers.isCommandDown();   // Ctrl / Cmd + click adds this band to the solo set
        if (!multi) for (auto& x : ps.b) { x.soloT.commitBool(false); x.soloN.commitBool(false); }
        if (!already) { h.soloT.commitBool(wantT); h.soloN.commitBool(wantN); } else if (multi) { h.soloT.commitBool(false); h.soloN.commitBool(false); }
    }

    void stepBand(int d) { plot.stepFreq(d); }   // frequency order, the same as Tab / Shift+Tab
    static std::unique_ptr<juce::Drawable> shapeIcon(int t, juce::Colour c) {
        juce::Image img(juce::Image::ARGB, 52, 32, true); { juce::Graphics g(img); g.addTransform(juce::AffineTransform::scale(2.0f)); icons::shape(g, juce::Rectangle<float>(2.0f, 2.0f, 22.0f, 12.0f), c, t); }
        auto d = std::make_unique<juce::DrawableImage>(); d->setImage(img); d->setTransform(juce::AffineTransform::scale(0.5f)); return d;
    }
    void showTypeMenu() {
        juce::PopupMenu m; const int cur = typeNow(); const auto& p = pal();
        juce::Component::SafePointer<BandPanel> sp(this);
        for (int t = 0; t < 6; ++t) {
            juce::PopupMenu::Item it(PlotComponent::typeName(t)); it.setTicked(cur == t);
            it.setImage(shapeIcon(t, cur == t ? p.amber : p.text2));
            it.setAction([sp, t] { if (sp == nullptr) return; auto& s = *sp; for (int i = 0; i < kNumBands; ++i) if (s.plot.isMulti(i)) { setBandType(s.ps.b[(size_t) i], t); s.ps.b[(size_t) i].on.commitBool(true); } if (s.hooks.commit) s.hooks.commit(); });
            m.addItem(std::move(it));
        }
        fidiu::ui::showMenuIn(m, juce::PopupMenu::Options().withTargetComponent(&shape).withMinimumWidth(150));
    }
    void showSlopeMenu() {
        juce::PopupMenu m; const int cur = ps.b[(size_t) plot.sel].slope.getInt();
        juce::Component::SafePointer<BandPanel> sp(this);
        for (int r = 0; r < eq::kNumSlopes; ++r) { const int t = eq::kSlopeOrder[r]; m.addItem(juce::String(eq::kSlopeDb[t]) + " dB/oct", true, cur == t, [sp, t] { if (sp == nullptr) return; for (int i = 0; i < kNumBands; ++i) if (sp->plot.isMulti(i)) sp->ps.b[(size_t) i].slope.commit((float) t); if (sp->hooks.commit) sp->hooks.commit(); }); }
        fidiu::ui::showMenuIn(m, juce::PopupMenu::Options().withTargetComponent(&slopeBtn));
    }

};

} // namespace fidiu::ui
