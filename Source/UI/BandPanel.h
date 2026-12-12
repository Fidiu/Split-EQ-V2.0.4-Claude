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
        cq.enabledFn = [this] { return true; };
        // Q stays active on Low / High Cut: it shapes the knee (1.00 = flat Butterworth)
        cq.onChanged = prop(&BandHandles::q, true); cq.onCommit = commitFn; kQ = mk(cq);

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
            c.labelFn = [this, trans] { return combinedNow() ? juce::String("GAIN") : juce::String(trans ? "TRANS" : "TONAL"); };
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
        dynBtn.accent(pal().amber); dynBtn.chevronPair();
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

    // Compact "bell" inspector (136 px high silhouette). Closed: [power | type | Stereo / slope] FREQ GAIN(s) Q [nav / close / solo]. Open (» / «): the Dynamics plate is INSERTED
    // between the gain knob(s) and Q (Q and the right wing slide 262 px to the right), so the whole inspector stays in view. All x values are relative to the left edge of the shape.
    static constexpr int kPad = 12, kH = 152, kShapeBottom = 136, kShapeTop = 9, kPlate = 222, kShift = 262, kWing = 118, kDynDx = 24, kPlateL = 18, kRowUp = 12;   // kDynDx: Dynamics controls move right; kPlateL: the plate's left edge moves right (more room for GAIN / TONAL); kRowUp: top rows raised
    struct Geo { int F, G0, G1, Q, bx, x0p, rw, W; };
    Geo geo() const {
        Geo r; const bool comb = combinedNow(); r.F = 214; r.G0 = 287; r.G1 = comb ? 287 : 371; const int Qc = comb ? 360 : 444;
        r.bx = comb ? r.G0 + 38 : (r.G0 + r.G1) / 2 - 15; r.x0p = r.G1 + 56; r.Q = Qc + (dynOpen ? kShift : 0); r.rw = r.Q + 35; r.W = r.rw + kWing; return r;
    }
    int stereoBtnW() const { return (int) std::ceil(uiSemi(12.0f).getStringWidthFloat(stereoName())) + 46; }
    int wantedWidth() const { return geo().W + 2 * kPad + 2; }
    int wantedHeight() const { return kH; }
    int shapeWidth() const { return geo().W; }
    bool scOpen = false;      // legacy flag (the Settings toggle was removed); kept so a rebuild snapshot stays valid
    void setScOpen(bool o) { scOpen = o; }
    void setArrowX(int) {}   // the inspector no longer points at the node (it is anchored under the -30 dB line)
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
        scopeSeg.setAccents({ sc, sc }); sourceSeg.setAccents({ sc, sc, sc });   // the sidechain detector takes the colour of the stream it belongs to: Transient, Tonal or combined (amber)
        if (sc != lastDetCol) { lastDetCol = sc; scopeSeg.repaint(); sourceSeg.repaint(); }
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

    juce::Path shapePath; juce::Image shadowImg; int shadowW = -1;
    // silhouette: a convex arch (single power-law arc, tangent-continuous into the rounded corners); open: the arch has a plateau over the Dynamics plate
    static juce::Path makeShape(float W, float c, float xp) {
        const float X0 = 1.0f, X1 = W + 1.0f, yT = (float) kShapeTop, A = 22.0f, q = 2.2f, yBc = (float) kShapeBottom, B = 6.0f, rt = 40.0f, rb = 16.0f, k = 0.62f;
        auto u = [&](float x) { if (x < c) return (c - x) / juce::jmax(1.0f, c - X0); if (x <= xp) return 0.0f; return (x - xp) / juce::jmax(1.0f, X1 - xp); };
        auto top = [&](float x) { return yT + A * std::pow(u(x), q); };
        auto yb = [&](float x) { return yBc - B * std::pow(u(x), q); };
        auto sl = [&](auto f, float x) { return (f(x + 1.0f) - f(x - 1.0f)) * 0.5f; };
        const float xl = X0 + rt, xr = X1 - rt, bl = X0 + rb, br = X1 - rb;
        juce::Path d; d.startNewSubPath(xl, top(xl));
        for (float x = xl + 4.0f; x < xr; x += 4.0f) d.lineTo(x, top(x));
        d.lineTo(xr, top(xr)); float m = sl(top, xr);
        d.cubicTo(xr + k * rt, top(xr) + k * rt * m, X1, top(xr) + rt - k * rt, X1, top(xr) + rt);
        d.lineTo(X1, yb(br) - rb); m = sl(yb, br);
        d.cubicTo(X1, yb(br) - rb + k * rb, br + k * rb, yb(br) + k * rb * m, br, yb(br));
        for (float x = br - 4.0f; x > bl; x -= 4.0f) d.lineTo(x, yb(x));
        d.lineTo(bl, yb(bl)); m = sl(yb, bl);
        d.cubicTo(bl - k * rb, yb(bl) - k * rb * m, X0, yb(bl) - rb + k * rb, X0, yb(bl) - rb);
        d.lineTo(X0, top(xl) + rt); m = sl(top, xl);
        d.cubicTo(X0, top(xl) + rt - k * rt, xl - k * rt, top(xl) - k * rt * m, xl, top(xl));
        d.closeSubPath(); return d;
    }
    void buildShape() {
        const auto g = geo(); const float c = (float) (g.G0 + g.G1) * 0.5f, xp = dynOpen ? (float) (g.x0p + kPlate + 30) : c;
        shapePath = makeShape((float) g.W, c, xp); shapePath.applyTransform(juce::AffineTransform::translation((float) kPad, 0.0f));
        const int w = getWidth(), h = getHeight();
        if (w > 4 && h > 4 && (w != shadowW || dynOpen != shadowOpen || lastShadowComb != combinedNow())) {   // the soft drop shadow is rendered once per shape, not on every repaint
            shadowW = w; shadowOpen = dynOpen; lastShadowComb = combinedNow();
            shadowImg = juce::Image(juce::Image::ARGB, w, h, true); juce::Graphics sg(shadowImg);
            juce::DropShadow(juce::Colours::black.withAlpha(0.50f), 11, { 0, 8 }).drawForPath(sg, shapePath);
        }
    }
    bool shadowOpen = false, lastShadowComb = false;
    void paint(juce::Graphics& g) override {
        const auto& p = pal();
        if (shapePath.isEmpty()) buildShape();
        if (shadowImg.isValid()) g.drawImageAt(shadowImg, 0, 0);
        const auto base = frostedBase(p.light, p.panel2).withAlpha(0.74f);   // frosted glass without real blur: translucent, the spectrum shows through
        g.setGradientFill(juce::ColourGradient(base.brighter(p.light ? 0.0f : 0.07f), 0.0f, (float) kShapeTop, base.darker(p.light ? 0.0f : 0.10f), 0.0f, (float) kShapeBottom, false));
        g.fillPath(shapePath);
        const auto bc = bandColour(plot.sel); const auto hi = p.light ? juce::Colours::black : juce::Colours::white;
        {   juce::Graphics::ScopedSaveState ss(g); g.reduceClipRegion(shapePath);
            g.setGradientFill(juce::ColourGradient(hi.withAlpha(0.07f), 0.0f, (float) kShapeTop, hi.withAlpha(0.0f), 0.0f, (float) kShapeTop + 26.0f, false));   // top highlight
            g.fillRect(0.0f, (float) kShapeTop, (float) getWidth(), 26.0f);
            if (dynOpen) {   // the Dynamics plate: a slightly different tint (band colour at 10 %), chevron edge towards GAIN, wavy S-curve edge towards Q
                const auto gg = geo(); const float xl = (float) (kPad + gg.x0p - 12 + kPlateL), xr = (float) (kPad + gg.x0p + kPlate);
                juce::Path pl; pl.startNewSubPath(xl + 14, -10); pl.lineTo(xl, 66); pl.lineTo(xl + 14, 80); pl.lineTo(xl + 14, 150); pl.lineTo(xr + 30, 150);
                pl.cubicTo(xr + 42, 110, xr + 16, 90, xr + 28, 70); pl.cubicTo(xr + 40, 50, xr + 18, 20, xr + 32, -10); pl.closeSubPath();
                g.setColour(bc.withAlpha(0.10f)); g.fillPath(pl);
                juce::Path e1; e1.startNewSubPath(xl + 14, -10); e1.lineTo(xl, 66); e1.lineTo(xl + 14, 80); e1.lineTo(xl + 14, 150);
                juce::Path e2; e2.startNewSubPath(xr + 30, 150); e2.cubicTo(xr + 42, 110, xr + 16, 90, xr + 28, 70); e2.cubicTo(xr + 40, 50, xr + 18, 20, xr + 32, -10);
                g.setColour(hi.withAlpha(0.12f)); g.strokePath(e1, juce::PathStrokeType(1.0f)); g.strokePath(e2, juce::PathStrokeType(1.0f));
            }
        }
        {   // rim light: white with 35 % of the band colour, bright on top, quiet in the middle, a faint return at the bottom
            auto rc = [&](float a) { return hi.interpolatedWith(bc, 0.35f).withAlpha(a); };
            juce::ColourGradient rim(rc(0.42f), 0.0f, (float) kShapeTop, rc(0.12f), 0.0f, (float) kShapeBottom, false); rim.addColour(0.5, rc(0.06f));
            g.setGradientFill(rim); g.strokePath(shapePath, juce::PathStrokeType(1.0f));
        }
        // band number + multi count
        auto nav = navArea(); g.setColour(bc); g.fillEllipse(nav.getCentreX() - 10.0f, nav.getY(), 20.0f, 20.0f);
        g.setColour(juce::Colour(0xff0a0a10)); g.setFont(mono(10.5f)); g.drawText(juce::String(plot.sel + 1), juce::Rectangle<float>(nav.getCentreX() - 10.0f, nav.getY(), 20.0f, 20.0f), juce::Justification::centred);
        if (plot.multiCount() > 1) { g.setColour(p.text3); g.setFont(ui(10.5f)); g.drawText("(" + juce::String(plot.multiCount()) + " " + tr("bands", "benzi") + ")", juce::Rectangle<float>(nav.getX() - 10, nav.getY() - 16.0f, nav.getWidth() + 20, 14), juce::Justification::centred); }
        if (!dynOpen) return;
        const bool comb = combinedNow(); const auto gg = geo(); const int cx0 = kPad + gg.x0p + 40 + kDynDx;
        {   const auto& b = ps.b[(size_t) plot.sel];
            if (b.scSource.getInt() == 2 && !proc.externalSidechainBusEnabled.load()) { g.setColour(p.coral); g.setFont(mono(10.0f)); g.drawText("External: no input", cx0, 43, 160, 11, juce::Justification::centredRight); } }
        g.setColour(p.text3); g.setFont(uiSemi(9.5f)); g.drawText("RATIO", cx0, 54, 40, 16, juce::Justification::centredLeft);
        {   // which stream the dynamics controls edit: only its symbol, between the ATTACK and RELEASE labels
            const juce::Colour sc = comb ? p.amber : (dynStream() == 0 ? transColour(p) : tonalColour(p));
            const juce::String who = comb ? juce::String::fromUTF8(FIDIU_GLYPH_T FIDIU_GLYPH_N) : juce::String::fromUTF8(dynStream() == 0 ? FIDIU_GLYPH_T : FIDIU_GLYPH_N);
            g.setColour(sc); g.setFont(uiBold(11.0f)); g.drawText(who, cx0 + 76 - 16, 117, 32, 16, juce::Justification::centred); }
    }

    void resized() override { layoutNow(); }
    void layoutNow() {
        const bool comb = combinedNow(); const auto gg = geo(); const int X = kPad;
        buildShape();
        power.setBounds(X + 14, 65 - kRowUp, 20, 20);
        shape.setBounds(X + 38, 62 - kRowUp, 50, 26);
        stereoBtn.setBounds(X + 92, 62 - kRowUp, stereoBtnW(), 26);
        slopeBtn.setBounds(X + 38, 96 - kRowUp, 88, 22);   // left edge aligned with the filter-type button slopeBtn.setEnabled(true); slopeBtn.setAlpha(1.0f);
        // knobs: FREQ, GAIN(s), Q share one centre line (the GAIN knob is the biggest)
        kFreq->setBounds(X + gg.F - 26, 48, 52, 76); kQ->setBounds(X + gg.Q - 26, 48, 52, 76);
        kT->setBounds(X + gg.G0 - 40, 18, FGainKnob::kW, FGainKnob::kH); kN->setBounds(X + gg.G1 - 40, 18, FGainKnob::kW, FGainKnob::kH);
        kN->setVisible(!comb);
        powT.setVisible(true); powT.setBounds(X + gg.G0 - 45, 17, 20, 20);   // Dynamics power per stream, in the top corner of its gain knob
        powN.setVisible(!comb); powN.setBounds(X + gg.G1 + 25, 17, 20, 20);
        dynBtn.setBounds(X + gg.bx, 20, 26, 24);
        // right wing: ‹ n › / close on row 1, Solo on row 2
        navCx = X + gg.rw + 22;
        prev.setBounds(navCx - 29, 65 - kRowUp, 18, 20); next.setBounds(navCx + 11, 65 - kRowUp, 18, 20);
        del.setBounds(X + gg.W - 38, 62 - kRowUp, 26, 26);
        soloSeg.setBounds(X + gg.rw + 2, 94, 84, 22);
        // Dynamics plate (between GAIN and Q)
        const int cx0 = X + gg.x0p + 40 + kDynDx;
        for (auto* c : std::initializer_list<juce::Component*> { kThr.get(), kAtk.get(), kRel.get(), kRatio.get(), &scopeSeg, &sourceSeg }) c->setVisible(dynOpen);
        kThr->kTubeH = 100; kThr->setBounds(X + gg.x0p + 18 + kDynDx - 22, 12, 44, 112);   // tube centre x0p+18: the handle clears the chevron edge of the plate
        scopeSeg.setBounds(cx0, 22, 60, 20); sourceSeg.setBounds(cx0 + 66, 22, 94, 20);
        kRatio->setBounds(cx0 + 37, 51, 130, 22);
        kAtk->setBounds(cx0 + 34 - 35, 71, 70, 63); kRel->setBounds(cx0 + 118 - 35, 71, 70, 63);
        for (auto* c : std::initializer_list<juce::Component*> { &powT, &powN, &dynBtn }) c->toFront(false);
        balloon.toFront(false);
        repaint();
    }
    // hit-testing: the transparent arrow margin must not eat clicks on the plot
    bool hitTest(int x, int y) override { return !passThrough && shapePath.contains((float) x, (float) y); }

private:
    int navCx = 0;
    ValueBalloon balloon;   // the hover balloon (name + value) of every knob / slider; declared first so it outlives them
    FidiuSplitEQAudioProcessor& proc; ParamSet& ps; PlotComponent& plot; Hooks hooks;
    std::unique_ptr<FKnob> kFreq, kQ, kAtk, kRel; std::unique_ptr<FGainKnob> kT, kN; std::unique_ptr<FThreshSlider> kThr; std::unique_ptr<FRatioSlider> kRatio;
    FButton power{ "", FButton::Power }, shape{ "", FButton::Flat }, slopeBtn{ "", FButton::Mini }, prev{ "", FButton::Icon }, next{ "", FButton::Icon },
            dynBtn{ "", FButton::Mini }, stereoBtn{ "", FButton::Flat }, del{ "", FButton::Icon }, powT{ "", FButton::Power }, powN{ "", FButton::Power };
    int lastStereoW = 0;
    juce::Colour lastDetCol;
    bool lastCombSc = false; int lastDynChSc = -1; juce::String lastTypeName;
    FSeg soloSeg, scopeSeg, sourceSeg; int arrowX = -1; bool lastComb = false, lastCut = false, lastAnyDyn = false, passThrough = false; int lastSelSeen = -1;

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
    juce::Rectangle<float> navArea() const { return { (float) navCx - 30.0f, (float) (65 - kRowUp), 60.0f, 20.0f }; }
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
        juce::Image img(juce::Image::ARGB, 104, 64, true); { juce::Graphics g(img); g.addTransform(juce::AffineTransform::scale(2.0f)); icons::shape(g, juce::Rectangle<float>(4.0f, 4.0f, 44.0f, 24.0f), c, t); }   // 52 x 32 px in the menu (was 26 x 16: too small to read)
        auto d = std::make_unique<juce::DrawableImage>(); d->setImage(img); d->setTransform(juce::AffineTransform::scale(0.5f)); return d;
    }
    void showTypeMenu() {
        juce::PopupMenu m; const int cur = typeNow(); const auto& p = pal();
        juce::Component::SafePointer<BandPanel> sp(this);
        for (const int t : { 0, 1, 3, 2, 4, 5 }) {   // Bell, Low Shelf, Low Cut, High Shelf, High Cut, Notch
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
        for (int r = 0; r < eq::kNumSlopes; ++r) { const int t = eq::kSlopeOrder[r]; m.addItem(juce::String(eq::kSlopeDb[t]) + " dB/oct", true, cur == t, [sp, t] { if (sp == nullptr) return; for (int i = 0; i < kNumBands; ++i) if (sp->plot.isMulti(i) && (sp->ps.b[(size_t) i].type.getInt() == 3 || sp->ps.b[(size_t) i].type.getInt() == 4)) sp->ps.b[(size_t) i].slope.commit((float) t); if (sp->hooks.commit) sp->hooks.commit(); }); }
        fidiu::ui::showMenuIn(m, juce::PopupMenu::Options().withTargetComponent(&slopeBtn));
    }

};

} // namespace fidiu::ui
