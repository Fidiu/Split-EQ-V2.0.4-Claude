#pragma once
// Floating band panel (Pro Studio style): sits under the selected band, expandable dynamics row.
#include "Widgets.h"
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
        FKnob::Cfg ct; ct.label = juce::String::fromUTF8(FIDIU_GLYPH_T " TRANSIENT"); ct.colour = transColour(pal()); ct.bipolar = true; ct.fmt = [](float v) { return fmtDb(v); };
        ct.enabledFn = [this] { return hasGain(typeNow()); }; ct.onChanged = [this, base = prop(&BandHandles::tGain, false)](float o, float n) { base(o, n); if (ps.b[(size_t) plot.sel].lock.getBool()) ps.b[(size_t) plot.sel].nGain.commit(n); }; ct.onCommit = commitFn; kT = mk(ct);
        FKnob::Cfg cn; cn.label = juce::String::fromUTF8(FIDIU_GLYPH_N " TONAL"); cn.colour = pal().sky; cn.bipolar = true; cn.fmt = [](float v) { return fmtDb(v); };
        cn.enabledFn = [this] { return hasGain(typeNow()); }; cn.onChanged = [this, base = prop(&BandHandles::nGain, false)](float o, float n) { base(o, n); if (ps.b[(size_t) plot.sel].lock.getBool()) ps.b[(size_t) plot.sel].tGain.commit(n); }; cn.onCommit = commitFn; kN = mk(cn);
        FKnob::Cfg cq; cq.label = "Q"; cq.colour = pal().silver; cq.fmt = [](float v) { return juce::String(v, 2); };
        cq.enabledFn = [this] { const int t = typeNow(); return t < 3 || t == 5; }; cq.onChanged = prop(&BandHandles::q, true); cq.onCommit = commitFn; kQ = mk(cq);
        FKnob::Cfg cs; cs.label = "SLOPE"; cs.colour = pal().green; cs.fmt = [](float v) { return juce::String(eq::kSlopeDb[std::clamp((int) std::round(v), 0, 8)]) + " dB/oct"; }; cs.onCommit = commitFn; kS = mk(cs);

        // dynamics knobs (range, ceiling, threshold, ratio, attack, release)
        auto dk = [&](const char* lbl, juce::Colour col, std::function<juce::String(float)> f) { FKnob::Cfg c; c.label = lbl; c.colour = col; c.fmt = std::move(f); c.onCommit = commitFn; c.enabledFn = [this] { return dynEnabled(); }; return c; };
        auto db1 = [](float v) { return juce::String(v, 1) + " dB"; };
        dKnobs[0] = mk(dk("RANGE", pal().green, db1)); dKnobs[1] = mk(dk("CEIL", pal().green, db1)); dKnobs[2] = mk(dk("THRESH", pal().amber, db1));
        dKnobs[3] = mk(dk("RATIO", pal().amber, [](float v) { return juce::String(v, 1) + ":1"; }));
        dKnobs[4] = mk(dk("ATK", pal().silver, [](float v) { return fmtMs(v); })); dKnobs[5] = mk(dk("REL", pal().silver, [](float v) { return fmtMs(v); }));

        addAndMakeVisible(power); power.onClick = [this] { const bool v = !ps.b[(size_t) plot.sel].on.getBool(); for (int i = 0; i < kNumBands; ++i) if (plot.isMulti(i)) setBandOn(ps.b[(size_t) i], v); if (hooks.commit) hooks.commit(); };
        shape.icon([this](juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) { icons::shape(g, r, c, typeNow()); });
        shape.chevron(); shape.alignLeft(); shape.textFn([this] { return PlotComponent::typeName(typeNow()); });
        addAndMakeVisible(shape); shape.onClick = [this] { showTypeMenu(); };
        slopeBtn.chevron(); slopeBtn.textFn([this] { return juce::String(eq::kSlopeDb[std::clamp(ps.b[(size_t) plot.sel].slope.getInt(), 0, 8)]) + " dB/oct"; });
        addAndMakeVisible(slopeBtn); slopeBtn.onClick = [this] { showSlopeMenu(); };
        prev.setButtonText(juce::String::fromUTF8("\342\200\271")); next.setButtonText(juce::String::fromUTF8("\342\200\272"));
        for (auto* b : { &prev, &next }) { addAndMakeVisible(*b); }
        prev.onClick = [this] { stepBand(-1); }; next.onClick = [this] { stepBand(1); };
        dynDetail.accent(pal().green); dynDetail.textFn([this] { return tr("Details", "Detalii") + (dynOpen ? juce::String::fromUTF8(" \342\200\271") : juce::String::fromUTF8(" \342\200\272")); });
        addAndMakeVisible(dynDetail); dynDetail.onClick = [this] { setDynOpen(!dynOpen); };
        scTog.accent(pal().amber); scTog.textFn([this] { return tr("Settings", "Set\304\203ri") + (scOpen ? juce::String::fromUTF8(" \342\200\271") : juce::String::fromUTF8(" \342\200\272")); });
        addAndMakeVisible(scTog); scTog.onClick = [this] { setScOpen(!scOpen); };
        lockBtn.accent(pal().amber); lockBtn.textFn([this] { return ps.b[(size_t) plot.sel].lock.getBool() ? tr("Locked", "Blocat") : tr("Lock", "Blocheaz\304\203"); });
        addAndMakeVisible(lockBtn); lockBtn.onClick = [this] { plot.toggleLock(plot.sel, -1); };
        addAndMakeVisible(legatSeg); legatSeg.setSmall(true); legatSeg.setItems({ "T+N", tr("Separate", "Separat") });
        legatSeg.onChange = [this](int i) { setLink(i == 0); };
        stereoBtn.textFn([this] { return stereoName(); }); stereoBtn.alignLeft();
        stereoBtn.icon([](juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) { g.setColour(c); g.drawEllipse(r.getX() + 1, r.getCentreY() - 4.5f, 9, 9, 1.6f); g.drawEllipse(r.getRight() - 10, r.getCentreY() - 4.5f, 9, 9, 1.6f); });
        addAndMakeVisible(stereoBtn); stereoBtn.onClick = [this] { if (hooks.toggleStereoPop) hooks.toggleStereoPop(stereoBtn); };
        soloT.setButtonText(juce::String::fromUTF8(FIDIU_GLYPH_T)); soloN.setButtonText(juce::String::fromUTF8(FIDIU_GLYPH_N)); soloT.accent(transColour(pal())); soloN.accent(pal().sky);
        soloT.onClick = [this] { soloExclusive(true); }; soloN.onClick = [this] { soloExclusive(false); };
        addAndMakeVisible(soloT); addAndMakeVisible(soloN);
        del.icon([](juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) { g.setColour(c); g.drawLine(r.getX() + 3, r.getY() + 3, r.getRight() - 3, r.getBottom() - 3, 1.6f); g.drawLine(r.getRight() - 3, r.getY() + 3, r.getX() + 3, r.getBottom() - 3, 1.6f); });
        addAndMakeVisible(del); del.onClick = [this] { plot.removeSelected(); };

        // dynamics row widgets
        addAndMakeVisible(dynSeg); dynSeg.setItems({ juce::String::fromUTF8(FIDIU_GLYPH_T " Transient"), juce::String::fromUTF8(FIDIU_GLYPH_N " Tonal") }); dynSeg.setSmall(true); dynSeg.setAccents({ transColour(pal()), pal().sky });
        dynSeg.onChange = [this](int i) { dynCh = i; rebind(); repaint(); };
        addAndMakeVisible(dynPower); dynPower.onClick = [this] { dynParams().on.toggle(); if (hooks.commit) hooks.commit(); };
        // DYNAMIC SIDECHAIN bar (V1 layout): detector scope Broadband | In-Band, detector source All | Split | External. Same APVTS parameters (scScope / scSource) as before.
        addChildComponent(scopeSeg); scopeSeg.setItems({ "Broadband", "In-Band" }); scopeSeg.setSmall(true); scopeSeg.setAccents({ pal().amber, pal().amber });
        scopeSeg.onChange = [this](int i) { ps.b[(size_t) plot.sel].scScope.commit((float) i); if (hooks.commit) hooks.commit(); repaint(); };
        addChildComponent(sourceSeg); sourceSeg.setItems({ "All", "Split", "External" }); sourceSeg.setSmall(true); sourceSeg.setAccents({ pal().sky, pal().sky, pal().sky });
        sourceSeg.onChange = [this](int i) { ps.b[(size_t) plot.sel].scSource.commit((float) i); if (hooks.commit) hooks.commit(); repaint(); };
        addAndMakeVisible(dynMode); dynMode.setSmall(true); dynMode.setItems({ "Compress", "Expand" }); dynMode.setAccents({ pal().green, pal().green });
        dynMode.onChange = [this](int i) { dynParams().mode.commit((float) i); if (hooks.commit) hooks.commit(); };
        applyTips();
        rebind();
    }

    void applyTips() {
        power.setTooltip(tr("Turns this band on or off.", "Porne\310\231te sau opre\310\231te aceast\304\203 band\304\203."));
        shape.setTooltip(tr("Filter type of the band (Bell, Shelf, Cut, Notch, Band-pass...).", "Tipul de filtru al benzii (Bell, Shelf, Cut, Notch, Band-pass...)."));
        slopeBtn.setTooltip(tr("Slope of the filter in dB/octave (6 to 96), independent of Q. Steeper = a narrower, more surgical skirt.", "Panta filtrului \303\256n dB/octav\304\203 (6 p\303\242n\304\203 la 96), independent\304\203 de Q. Mai abrupt = poal\304\203 mai \303\256ngust\304\203, mai chirurgical\304\203."));
        prev.setTooltip(tr("Previous band.", "Banda anterioar\304\203.")); next.setTooltip(tr("Next band.", "Banda urm\304\203toare."));
        dynDetail.setTooltip(tr("Shows or hides the detailed dynamics controls (range, ceiling, threshold, ratio, attack, release).", "Arat\304\203 sau ascunde controalele detaliate ale dinamicii (range, ceiling, threshold, ratio, attack, release)."));
        scTog.setTooltip(tr("Shows or hides the sidechain detector settings (scope and source).", "Arat\304\203 sau ascunde set\304\203rile detectorului sidechain (domeniu \310\231i surs\304\203)."));
        lockBtn.setTooltip(tr("Locks Transient and Tonal together: one node that moves both gains, like a normal EQ band. Also Ctrl + right-click on the node.", "Blocheaz\304\203 Transient \310\231i Tonal \303\256mpreun\304\203: un singur nod care mut\304\203 ambele gain-uri, ca la o band\304\203 EQ obi\310\231nuit\304\203. \310\230i Ctrl + click dreapta pe nod."));
        legatSeg.setTooltip(tr("T+N: Transient and Tonal share the same stereo placement. Separate: each stream has its own (set it from the Stereo menu).", "T+N: Transient \310\231i Tonal au aceea\310\231i plasare stereo. Separat: fiecare flux are plasarea lui (se seteaz\304\203 din meniul Stereo)."));
        stereoBtn.setTooltip(tr("Stereo placement of this band: Stereo, L, R, Mid, Side, Pan / Width, separate or linked for T and N.", "Plasarea stereo a benzii: Stereo, L, R, Mid, Side, Pan / Width, separat sau legat pentru T \310\231i N."));
        soloT.setTooltip(tr("Solo the Transient part of this band (exclusive across all bands).", "Solo doar pentru partea Transient a benzii (exclusiv pe toate benzile)."));
        soloN.setTooltip(tr("Solo the Tonal part of this band (exclusive across all bands).", "Solo doar pentru partea Tonal\304\203 a benzii (exclusiv pe toate benzile)."));
        del.setTooltip(tr("Delete this band.", "\310\230terge aceast\304\203 band\304\203."));
        dynPower.setTooltip(tr("Turns dynamics on or off for the selected stream.", "Porne\310\231te sau opre\310\231te dinamica pe fluxul selectat."));
        kFreq->setTooltip(tr("Centre frequency of the band (10 Hz - 20 kHz). Double-click to type a value.", "Frecven\310\233a central\304\203 a benzii (10 Hz - 20 kHz). Dublu-click pentru a scrie o valoare.")); kT->setTooltip(tr("Gain of the Transient part only (-32 .. +32 dB).", "Gain doar pentru partea Transient (-32 .. +32 dB).")); kN->setTooltip(tr("Gain of the Tonal part only (-32 .. +32 dB).", "Gain doar pentru partea Tonal\304\203 (-32 .. +32 dB)."));
        kQ->setTooltip(tr("Q: bandwidth / resonance of the filter (also mouse wheel over the graph).", "Q: l\304\203\310\233imea de band\304\203 / rezonan\310\233a filtrului (\310\231i din roti\310\233a mouse-ului pe grafic).")); kS->setTooltip(tr("Slope of the cut filter in dB/octave (6 - 48).", "Panta filtrului cut \303\256n dB/octav\304\203 (6 - 48)."));
        dKnobs[0]->setTooltip(tr("Maximum dynamic gain change (dB) for the selected stream.", "Varia\310\233ia dinamic\304\203 maxim\304\203 de gain (dB) pentru fluxul selectat.")); dKnobs[1]->setTooltip(tr("Ceiling that caps the maximum attenuation / gain reduction (0 - 18 dB).", "Plafonul care limiteaz\304\203 atenuarea / reducerea maxim\304\203 de gain (0 - 18 dB).")); dKnobs[2]->setTooltip(tr("Level above which the dynamics start working.", "Nivelul peste care \303\256ncepe s\304\203 lucreze dinamica."));
        dKnobs[3]->setTooltip(tr("Compression / expansion ratio.", "Raportul de compresie / expansiune.")); dKnobs[4]->setTooltip(tr("Attack time of the dynamics envelope.", "Timpul de atac al anvelopei dinamice.")); dKnobs[5]->setTooltip(tr("Release time of the dynamics envelope.", "Timpul de revenire al anvelopei dinamice."));
        dynSeg.setTooltip(tr("Selects which stream the dynamics controls edit: Transient or Tonal.", "Alege fluxul editat de controalele dinamice: Transient sau Tonal.")); dynMode.setTooltip(tr("Compress (reduce above threshold) or Expand (reduce below threshold).", "Compresie (reduce peste prag) sau Expansiune (reduce sub prag)."));
        scopeSeg.setTooltip(tr("Sidechain detector scope: Broadband listens to the whole spectrum, In-Band only to this band.", "Domeniul detectorului sidechain: Broadband ascult\304\203 tot spectrul, In-Band doar aceast\304\203 band\304\203.")); sourceSeg.setTooltip(tr("Sidechain detector source: All (full signal), Split (the isolated stream) or External (DAW sidechain input).", "Sursa detectorului sidechain: All (semnal complet), Split (fluxul izolat) sau External (intrarea sidechain din DAW)."));
    }

    int dynCh = 1;            // 0 transient, 1 tonal (preview default: Tonal)
    bool dynOpen = false;
    void setDynOpen(bool o) { dynOpen = o; if (onLayoutChange) onLayoutChange(); layoutNow(); repaint(); if (onLayoutChange) onLayoutChange(); }   // laid out again after the controls moved: an extended panel that would cover the node jumps above it
    std::function<void()> onLayoutChange;

    static constexpr int kW = 790, kArrow = 8, kMainH = 200, kDetailH = 104;   // always: band row, knob row, compact DYN row, SIDECHAIN summary row; "Details" adds kDetailH (the six dynamics knobs + transfer curve)
    int wantedHeight() const { return kArrow + kMainH + (dynOpen ? kDetailH : 0); }
    bool scOpen = false;
    void setScOpen(bool o) { scOpen = o; layoutNow(); repaint(); }
    void setArrowX(int x) { arrowX = x; repaint(); }

    void cancelInteraction() { for (auto& k : dKnobs) if (k) k->cancelInteraction(); }
    void refresh() {
        for (auto* k : allKnobs()) k->refresh();
        const auto& h = ps.b[(size_t) plot.sel];
        power.setOn(h.on.getBool()); power.setWarn(!h.on.getBool());
        slopeBtn.setVisible(true);   // the slope (6 .. 96 dB/oct) belongs to EVERY filter shape now: Bell, shelves, notch and cuts
        kS->setVisible(false); kQ->setVisible(true);   // the slope menu replaces the old slope knob (its stored indices are not in dB order)
        soloT.setOn(h.soloT.getBool()); soloN.setOn(h.soloN.getBool());
        legatSeg.setSelected(h.link.getBool() ? 0 : 1); lockBtn.setOn(h.lock.getBool());
        scopeSeg.setSelected(ps.b[(size_t) plot.sel].scScope.getInt()); sourceSeg.setSelected(ps.b[(size_t) plot.sel].scSource.getInt());
        dynSeg.setSelected(dynCh); dynMode.setSelected(dynParams().mode.getInt()); dynPower.setOn(dynParams().on.getBool());
        const float gr = (float) (dynCh == 0 ? proc.bandTransGrDb[(size_t) plot.sel].load() : proc.bandTonalGrDb[(size_t) plot.sel].load());
        if (std::abs(gr - lastGr) > 0.04f) { lastGr = gr; repaintDyn(); }
        setAlpha(h.on.getBool() ? 1.0f : 0.8f);
        repaint(); // cheap: number dot, multi label, transfer curve
    }
    void rebind() {
        auto& h = ps.b[(size_t) plot.sel]; auto& D = dynParams();
        kFreq->cfg.param = h.freq; kT->cfg.param = h.tGain; kN->cfg.param = h.nGain; kQ->cfg.param = h.q; kS->cfg.param = h.slope;
        PH* ps_[6] = { &D.range, &D.ceiling, &D.thresh, &D.ratio, &D.attack, &D.release };
        PH* au[6] = { &D.aRange, nullptr, &D.aThresh, &D.aRatio, &D.aAtt, &D.aRel };
        for (int i = 0; i < 6; ++i) { dKnobs[(size_t) i]->cfg.param = *ps_[i]; dKnobs[(size_t) i]->cfg.autoParam = au[i] ? *au[i] : PH(); dKnobs[(size_t) i]->repaint(); }
        for (auto* k : { kFreq.get(), kT.get(), kN.get(), kQ.get(), kS.get() }) k->repaint();
        if (isShowing()) refresh();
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
        // header row: labels next to the power buttons, band number dot + multi count
        const auto bc = bandColour(plot.sel);
        g.setColour(p.text3); g.setFont(uiSemi(9.5f)); g.drawText("BAND", 44, kArrow + 8, 36, 28, juce::Justification::centredLeft);
        auto nav = navArea(); g.setColour(bc); g.fillEllipse(nav.getCentreX() - 10.0f, nav.getY() + 0.0f, 20.0f, 20.0f);
        g.setColour(juce::Colour(0xff0a0a10)); g.setFont(mono(10.5f)); g.drawText(juce::String(plot.sel + 1), juce::Rectangle<float>(nav.getCentreX() - 10.0f, nav.getY(), 20.0f, 20.0f), juce::Justification::centred);
        if (plot.multiCount() > 1) { g.setColour(p.text3); g.setFont(ui(10.5f)); g.drawText("(" + juce::String(plot.multiCount()) + " " + tr("bands", "benzi") + ")", juce::Rectangle<float>(nav.getX() - 10, nav.getBottom() + 2.0f, nav.getWidth() + 20, 14), juce::Justification::centred); }
        // knob row: thin rule between the common knobs (FREQ, Q) and the per-stream gains (T, N); SOLO and LINK captions
        const float ry = (float) (kArrow + 8 + 32);
        g.setColour(p.line.withAlpha(0.7f)); g.fillRect(158.0f, ry + 6.0f, 1.0f, 62.0f);
        g.setColour(p.text3); g.setFont(uiSemi(9.5f));
        g.drawText("SOLO", 352, (int) ry, 100, 12, juce::Justification::centredLeft);
        g.drawText(tr("STEREO LINK", "STEREO LEGAT"), 352, (int) ry + 40, 110, 12, juce::Justification::centredLeft);
        g.drawText(tr("T+N GAINS", "GAIN T+N"), 480, (int) ry, 100, 12, juce::Justification::centredLeft);
        PlotComponent::padlock(g, { 484.0f + 90.0f - 16.0f, ry + 14.0f + 4.0f, 14.0f, 14.0f }, ps.b[(size_t) plot.sel].lock.getBool() ? p.amber : p.text3, ps.b[(size_t) plot.sel].lock.getBool());
        g.setColour(p.line.withAlpha(0.8f)); g.fillRect(12.0f, ry + 80.0f, (float) kW - 24.0f, 1.0f);
        paintDynRow(g);
    }

    void resized() override { layoutNow(); }
    void layoutNow() {
        const int ext = dynOpen ? kDetailH : 0;
        const int ya = kArrow + 8;                    // header row
        power.setBounds(12, ya, 28, 28);
        shape.setBounds(82, ya + 1, 112, 26); slopeBtn.setBounds(200, ya + 1, 112, 26); stereoBtn.setBounds(318, ya + 1, 108, 26);
        const int navX = kW - 12 - 26 - 8 - 84; navAreaX = navX;
        prev.setBounds(navX, ya + 4, 18, 20); next.setBounds(navX + 66, ya + 4, 18, 20);
        del.setBounds(kW - 12 - 26, ya + 1, 26, 26);
        const int yb = ya + 32;                       // knob row
        kFreq->setBounds(12, yb, 70, 74); kQ->setBounds(82, yb, 70, 74); kT->setBounds(168, yb, 80, 74); kN->setBounds(248, yb, 80, 74); kS->setBounds(0, 0, 0, 0);
        soloT.setBounds(352, yb + 14, 40, 24); soloN.setBounds(396, yb + 14, 40, 24); legatSeg.setBounds(352, yb + 52, 112, 22); lockBtn.setBounds(480, yb + 14, 90, 24);
        // compact DYN row (always visible)
        const int yc = yb + 74 + 12 + 14 - 12;        // = 134
        dynPower.setBounds(12, yc, 28, 28); dynSeg.setBounds(80, yc + 2, 150, 24); dynMode.setBounds(238, yc + 2, 116, 24);
        dynDetail.setBounds(kW - 12 - 78, yc + 2, 78, 24);
        // detail block (Details): six knobs in two groups + transfer curve
        const int dy = yc + 32;
        int kx = 12 + 150 + 6 + 92 + 6; dynGroupX = kx;
        for (size_t i = 0; i < dKnobs.size(); ++i) { auto& k = dKnobs[i]; if (i == 3) kx += 14; k->setVisible(dynOpen); k->setBounds(kx, dy, 60, 92); kx += 60; }
        // sidechain summary row (always visible); the two detector selectors only when "Settings" is open
        const int ys = dy + 4 + ext + 4;
        scTog.setBounds(232, ys, 80, 24);
        scopeSeg.setVisible(scOpen); sourceSeg.setVisible(scOpen);
        { const int srcW = 196, scW = 160; const int srcX = kW - 12 - srcW; sourceSeg.setBounds(srcX, ys, srcW, 24); scopeSeg.setBounds(srcX - 8 - scW, ys, scW, 24); }
        repaint();
    }
    // hit-testing: the transparent arrow margin must not eat clicks on the plot
    bool hitTest(int, int y) override { return y >= kArrow - 2; }

private:
    FidiuSplitEQAudioProcessor& proc; ParamSet& ps; PlotComponent& plot; Hooks hooks;
    std::unique_ptr<FKnob> kFreq, kT, kN, kQ, kS; std::array<std::unique_ptr<FKnob>, 6> dKnobs;
    FButton power{ "", FButton::Power }, shape{ "", FButton::Flat }, slopeBtn{ "", FButton::Mini }, prev{ "", FButton::Icon }, next{ "", FButton::Icon },
            dynDetail{ "", FButton::Mini }, scTog{ "", FButton::Mini }, stereoBtn{ "", FButton::Flat }, soloT{ "T", FButton::Mini }, soloN{ "N", FButton::Mini }, del{ "", FButton::Icon }, dynPower{ "", FButton::Power };
    FSeg dynSeg, dynMode, scopeSeg, sourceSeg, legatSeg; FButton lockBtn{ "", FButton::Mini }; int arrowX = -1; int dynGroupX = 0; float lastGr = 0; int navAreaX = 0;

    int typeNow() const { return ps.b[(size_t) plot.sel].type.getInt(); }
    BandHandles::Dyn& dynParams() { return dynCh == 0 ? ps.b[(size_t) plot.sel].dynT : ps.b[(size_t) plot.sel].dynN; }
    bool dynEnabled() { return dynParams().on.getBool() && ps.b[(size_t) plot.sel].on.getBool(); }
    std::vector<FKnob*> allKnobs() { std::vector<FKnob*> v { kFreq.get(), kT.get(), kN.get(), kQ.get(), kS.get() }; for (auto& k : dKnobs) v.push_back(k.get()); return v; }
    juce::Rectangle<float> navArea() const { return { (float) navAreaX + 12.0f, (float) (kArrow + 8 + 4), 60.0f, 20.0f }; }
    void setLink(bool on) {   // LINK T+N / Separate: same data moves as the Stereo menu items
        for (int i = 0; i < kNumBands; ++i) if (plot.isMulti(i)) {
            auto& x = ps.b[(size_t) i];
            if (on) { x.link.commitBool(true); x.nStereo.commit((float) x.stereo.getInt()); x.nPan.commit(x.pan.get()); x.nWidth.commit(x.width.get()); }
            else { if (x.link.getBool()) { x.nStereo.commit((float) x.stereo.getInt()); x.nPan.commit(x.pan.get()); x.nWidth.commit(x.width.get()); } x.link.commitBool(false); }
        }
        if (hooks.commit) hooks.commit(); repaint();
    }
    void repaintDyn() { repaint(); }

    void stepBand(int d) {
        std::vector<int> on; for (int i = 0; i < kNumBands; ++i) if (plot.isPlaced(i)) on.push_back(i);
        if (on.empty()) return; int k = 0; for (size_t j = 0; j < on.size(); ++j) if (on[j] == plot.sel) k = (int) j;
        k = (k + d + (int) on.size()) % (int) on.size(); plot.selectOnly(on[(size_t) k]);
    }
    void soloExclusive(bool transient) {
        const int bi = plot.sel; const bool cur = transient ? ps.b[(size_t) bi].soloT.getBool() : ps.b[(size_t) bi].soloN.getBool();
        for (auto& x : ps.b) { x.soloT.commitBool(false); x.soloN.commitBool(false); }
        (transient ? ps.b[(size_t) bi].soloT : ps.b[(size_t) bi].soloN).commitBool(!cur);
    }
    void showTypeMenu() {
        juce::PopupMenu m; const int cur = typeNow();
        juce::Component::SafePointer<BandPanel> sp(this);
        for (int t = 0; t < 6; ++t) m.addItem(PlotComponent::typeName(t), true, cur == t, [sp, t] { if (sp == nullptr) return; auto& s = *sp; for (int i = 0; i < kNumBands; ++i) if (s.plot.isMulti(i)) setBandType(s.ps.b[(size_t) i], t); if (s.hooks.commit) s.hooks.commit(); });
        fidiu::ui::showMenuIn(m, juce::PopupMenu::Options().withTargetComponent(&shape).withMinimumWidth(shape.getWidth()));
    }
    void showSlopeMenu() {
        juce::PopupMenu m; const int cur = ps.b[(size_t) plot.sel].slope.getInt();
        juce::Component::SafePointer<BandPanel> sp(this);
        for (int r = 0; r < eq::kNumSlopes; ++r) { const int t = eq::kSlopeOrder[r]; m.addItem(juce::String(eq::kSlopeDb[t]) + " dB/oct", true, cur == t, [sp, t] { if (sp == nullptr) return; sp->ps.b[(size_t) sp->plot.sel].slope.commit((float) t); if (sp->hooks.commit) sp->hooks.commit(); }); }
        fidiu::ui::showMenuIn(m, juce::PopupMenu::Options().withTargetComponent(&slopeBtn));
    }

    // ---- dynamics row painting: GR bar + readout + transfer curve ----
    static float calcGR(bool expand, float range, float ceiling, float thresh, float ratio, float lev) {
        const float maxGr = std::max(0.0f, std::min(range, ceiling)); float gr = 0;
        if (!expand) { const float o = lev - thresh; if (o > 0) gr = -o * (1.0f - 1.0f / ratio); }
        else { const float u = thresh - lev; if (u > 0) gr = -u * (ratio - 1.0f) * 0.5f; }
        return std::max(-maxGr, gr);
    }
    void paintCurve(juce::Graphics& g, juce::Rectangle<float> xr, float pad, bool grid) {
        const auto& p = pal(); auto& D = dynParams(); const bool en = dynEnabled(); const float gr = lastGr; const float lo = -60, hi = 0; const float W = xr.getWidth(), H = xr.getHeight();
        auto X = [&](float v) { return xr.getX() + (pad + (v - lo) / (hi - lo) * (W - 2 * pad)); }; auto Y = [&](float v) { return xr.getY() + (H - pad - (v - lo) / (hi - lo) * (H - 2 * pad)); };
        g.setColour(juce::Colours::black.withAlpha(0.28f)); g.fillRoundedRectangle(xr, grid ? 8.0f : 5.0f);
        if (grid) { g.setColour(p.line2.withAlpha(0.7f)); for (float v = -60; v <= 0; v += 20) { g.drawLine(X(v), Y(lo), X(v), Y(hi), 1.0f); g.drawLine(X(lo), Y(v), X(hi), Y(v), 1.0f); } }
        { juce::Path d; d.startNewSubPath(X(lo), Y(lo)); d.lineTo(X(hi), Y(hi)); juce::Path dd; const float dl[2] = { 3, 3 }; juce::PathStrokeType(1.0f).createDashedStroke(dd, d, dl, 2); g.setColour(p.text3); g.fillPath(dd); }
        const bool expand = D.mode.getInt() == 1; const float thr = D.thresh.get(), rat = D.ratio.get(), rng = D.range.get(), ceil = D.ceiling.get();
        juce::Path c; for (float v = lo; v <= hi; v += 1.0f) { const float o = v + (en ? calcGR(expand, rng, ceil, thr, rat, v) : 0.0f); v == lo ? c.startNewSubPath(X(v), Y(o)) : c.lineTo(X(v), Y(o)); }
        g.setColour(en ? p.green : p.text3); g.strokePath(c, juce::PathStrokeType(grid ? 2.2f : 1.8f));
        g.setColour(p.green.withAlpha(0.55f)); g.drawLine(X(thr), xr.getY() + pad, X(thr), xr.getBottom() - pad, 1.0f);
        if (en && std::abs(gr) > 0.05f) {   // live dot: find the input level whose GR matches the measured one
            float best = lo, bd = 1e9f; for (float v = lo; v <= hi; v += 0.5f) { const float d = std::abs(calcGR(expand, rng, ceil, thr, rat, v) - gr); if (d < bd) { bd = d; best = v; } }
            const float r = grid ? 4.5f : 3.0f; g.setColour(p.green.brighter(0.3f)); g.fillEllipse(X(best) - r, Y(best + gr) - r, 2 * r, 2 * r);
        }
    }
    void paintDynRow(juce::Graphics& g) {
        const auto& p = pal(); auto& D = dynParams(); const bool en = dynEnabled(); const float gr = lastGr;
        const int yc = kArrow + 8 + 32 + 74 + 12 + 14 - 12;      // compact DYN row (see layoutNow)
        const int dy = yc + 32; const int ext = dynOpen ? kDetailH : 0;
        // ---- compact DYN row: caption, GR readout, mini transfer curve, summary
        g.setColour(p.text3); g.setFont(uiSemi(9.5f)); g.drawText("DYN", 44, yc, 34, 28, juce::Justification::centredLeft);
        if (!dynOpen) {   // the GR read-out lives here only while "Details" is closed (the detail block has its own GR bar)
            const auto pill = juce::Rectangle<float>(362.0f, (float) yc + 2.0f, 84.0f, 24.0f);
            g.setColour(juce::Colours::black.withAlpha(0.22f)); g.fillRoundedRectangle(pill, 12.0f); g.setColour(p.line2); g.drawRoundedRectangle(pill.reduced(0.5f), 12.0f, 1.0f);
            g.setColour(en && std::abs(gr) > 0.05f ? p.green : p.text3); g.setFont(mono(10.5f)); g.drawText("GR " + fmtDb(gr), pill, juce::Justification::centred); }
        paintCurve(g, juce::Rectangle<float>(dynOpen ? 362.0f : 454.0f, (float) yc, 60.0f, 28.0f), 3.0f, false);
        {   g.setColour(en ? p.green : p.text3); g.setFont(mono(10.5f));
            g.drawText(juce::String(D.thresh.get(), 1) + " dB  " + juce::String::fromUTF8("\302\267") + "  " + juce::String(D.ratio.get(), 1) + ":1", 522, yc + 2, kW - 12 - 78 - 6 - 522, 24, juce::Justification::centredLeft, true); }
        // ---- detail block (Details): GR bar, large transfer curve, two knob groups
        if (dynOpen) {
            g.setColour(p.line.withAlpha(0.7f)); g.fillRect((float) (dynGroupX + 3 * 58 + 6), (float) dy + 6.0f, 1.0f, 66.0f);
            const float mx = std::max(1.0f, std::min(D.range.get(), D.ceiling.get()));
            g.setColour(p.text3); g.setFont(uiSemi(9.5f)); g.drawText(tr("GAIN REDUCTION", "REDUCERE GAIN"), 12, dy + 40, 150, 12, juce::Justification::centredLeft);
            auto bar = juce::Rectangle<float>(12.0f, (float) dy + 56.0f, 150.0f, 6.0f);
            g.setColour(juce::Colours::black.withAlpha(0.3f)); g.fillRoundedRectangle(bar, 3.0f);
            g.setColour(p.green); g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * std::clamp(std::abs(gr) / mx, 0.0f, 1.0f)), 3.0f);
            g.setColour(p.text2); g.setFont(mono(10.5f)); g.drawText(fmtDb(gr), juce::Rectangle<float>(12.0f, (float) dy + 64.0f, 150.0f, 14.0f), juce::Justification::centredLeft);
            paintCurve(g, juce::Rectangle<float>(168.0f, (float) dy, 92.0f, 80.0f), 6.0f, true);
        }
        // ---- sidechain summary row
        const int ys = dy + 4 + ext + 4;
        g.setColour(p.line.withAlpha(0.8f)); g.fillRect(12.0f, (float) ys - 5.0f, (float) kW - 24.0f, 1.0f);
        {   const auto& b = ps.b[(size_t) plot.sel]; const int sc = juce::jlimit(0, 1, b.scScope.getInt()), so = juce::jlimit(0, 2, b.scSource.getInt());
            g.setColour(p.text3); g.setFont(uiSemi(9.5f)); g.drawText("SIDECHAIN", 12, ys, 80, 24, juce::Justification::centredLeft);
            static const char* scN[2] = { "Broadband", "In-Band" }; static const char* soN[3] = { "All", "Split", "External" };
            const bool noExt = so == 2 && !proc.externalSidechainBusEnabled.load();
            g.setFont(mono(10.5f)); g.setColour(noExt ? p.coral : p.amber);
            g.drawText(juce::String(scN[sc]) + juce::String::fromUTF8(" \342\200\242 ") + soN[so] + (noExt ? juce::String(" (no input)") : juce::String()), 92, ys, 138, 24, juce::Justification::centredLeft, true); }
    }
};

} // namespace fidiu::ui
