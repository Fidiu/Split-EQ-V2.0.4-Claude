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
        FKnob::Cfg ct; ct.label = juce::String::fromUTF8(FIDIU_GLYPH_T " TRANS"); ct.colour = transColour(pal()); ct.bipolar = true; ct.fmt = [](float v) { return fmtDb(v); };
        ct.enabledFn = [this] { return hasGain(typeNow()); }; ct.onChanged = prop(&BandHandles::tGain, false); ct.onCommit = commitFn; kT = mk(ct);
        FKnob::Cfg cn; cn.label = juce::String::fromUTF8(FIDIU_GLYPH_N " TONAL"); cn.colour = pal().sky; cn.bipolar = true; cn.fmt = [](float v) { return fmtDb(v); };
        cn.enabledFn = [this] { return hasGain(typeNow()); }; cn.onChanged = prop(&BandHandles::nGain, false); cn.onCommit = commitFn; kN = mk(cn);
        FKnob::Cfg cq; cq.label = "Q"; cq.colour = pal().silver; cq.fmt = [](float v) { return juce::String(v, 2); };
        cq.enabledFn = [this] { const int t = typeNow(); return t < 3 || t == 5; }; cq.onChanged = prop(&BandHandles::q, true); cq.onCommit = commitFn; kQ = mk(cq);
        FKnob::Cfg cs; cs.label = "SLOPE"; cs.colour = pal().green; cs.fmt = [](float v) { return juce::String(eq::kSlopeDb[std::clamp((int) std::round(v), 0, 8)]) + " dB/oct"; }; cs.onCommit = commitFn; kS = mk(cs);

        // dynamics knobs (range, ceiling, threshold, ratio, attack, release)
        auto dk = [&](const char* lbl, juce::Colour col, std::function<juce::String(float)> f) { FKnob::Cfg c; c.label = lbl; c.colour = col; c.fmt = std::move(f); c.onCommit = commitFn; c.enabledFn = [this] { return dynEnabled(); }; return c; };
        auto db1 = [](float v) { return juce::String(v, 1) + " dB"; };
        dKnobs[0] = mk(dk("RANGE", pal().coral, db1)); dKnobs[1] = mk(dk("CEIL", pal().coral, db1)); dKnobs[2] = mk(dk("THRESH", pal().amber, db1));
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
        dynTog.accent(pal().coral); dynTog.textFn([this] { return tr("Dynamics", "Dinamic\304\203") + (dynOpen ? juce::String::fromUTF8(" \342\200\271") : juce::String::fromUTF8(" \342\200\272")); });
        addAndMakeVisible(dynTog); dynTog.onClick = [this] { setDynOpen(!dynOpen); };
        stereoBtn.textFn([this] { return stereoName(); }); stereoBtn.alignLeft();
        stereoBtn.icon([](juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) { g.setColour(c); g.drawEllipse(r.getX() + 1, r.getCentreY() - 4.5f, 9, 9, 1.6f); g.drawEllipse(r.getRight() - 10, r.getCentreY() - 4.5f, 9, 9, 1.6f); });
        addAndMakeVisible(stereoBtn); stereoBtn.onClick = [this] { if (hooks.toggleStereoPop) hooks.toggleStereoPop(stereoBtn); };
        soloT.setButtonText("T"); soloN.setButtonText("N"); soloT.accent(transColour(pal())); soloN.accent(pal().sky);
        soloT.onClick = [this] { soloExclusive(true); }; soloN.onClick = [this] { soloExclusive(false); };
        addAndMakeVisible(soloT); addAndMakeVisible(soloN);
        del.icon([](juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) { g.setColour(c); g.drawLine(r.getX() + 3, r.getY() + 3, r.getRight() - 3, r.getBottom() - 3, 1.6f); g.drawLine(r.getRight() - 3, r.getY() + 3, r.getX() + 3, r.getBottom() - 3, 1.6f); });
        addAndMakeVisible(del); del.onClick = [this] { plot.removeSelected(); };

        // dynamics row widgets
        addChildComponent(dynSeg); dynSeg.setItems({ juce::String::fromUTF8(FIDIU_GLYPH_T " Transient"), juce::String::fromUTF8(FIDIU_GLYPH_N " Tonal") }); dynSeg.setSmall(true); dynSeg.setAccents({ transColour(pal()), pal().sky });
        dynSeg.onChange = [this](int i) { dynCh = i; rebind(); repaint(); };
        addChildComponent(dynPower); dynPower.onClick = [this] { dynParams().on.toggle(); if (hooks.commit) hooks.commit(); };
        // DYNAMIC SIDECHAIN bar (V1 layout): detector scope Broadband | In-Band, detector source All | Split | External. Same APVTS parameters (scScope / scSource) as before.
        addChildComponent(scopeSeg); scopeSeg.setItems({ "Broadband", "In-Band" }); scopeSeg.setSmall(true); scopeSeg.setAccents({ pal().amber, pal().amber });
        scopeSeg.onChange = [this](int i) { ps.b[(size_t) plot.sel].scScope.commit((float) i); if (hooks.commit) hooks.commit(); repaint(); };
        addChildComponent(sourceSeg); sourceSeg.setItems({ "All", "Split", "External" }); sourceSeg.setSmall(true); sourceSeg.setAccents({ pal().sky, pal().sky, pal().sky });
        sourceSeg.onChange = [this](int i) { ps.b[(size_t) plot.sel].scSource.commit((float) i); if (hooks.commit) hooks.commit(); repaint(); };
        addChildComponent(dynMode); dynMode.setSmall(true); dynMode.setItems({ "Compress", "Expand" }); dynMode.setAccents({ pal().coral, pal().coral });
        dynMode.onChange = [this](int i) { dynParams().mode.commit((float) i); if (hooks.commit) hooks.commit(); };
        applyTips();
        rebind();
    }

    void applyTips() {
        power.setTooltip(tr("Turns this band on or off.", "Porne\310\231te sau opre\310\231te aceast\304\203 band\304\203."));
        shape.setTooltip(tr("Filter type of the band (Bell, Shelf, Cut, Notch, Band-pass...).", "Tipul de filtru al benzii (Bell, Shelf, Cut, Notch, Band-pass...)."));
        slopeBtn.setTooltip(tr("Slope of the filter in dB/octave (6 to 96), independent of Q. Steeper = a narrower, more surgical skirt.", "Panta filtrului \303\256n dB/octav\304\203 (6 p\303\242n\304\203 la 96), independent\304\203 de Q. Mai abrupt = poal\304\203 mai \303\256ngust\304\203, mai chirurgical\304\203."));
        prev.setTooltip(tr("Previous band.", "Banda anterioar\304\203.")); next.setTooltip(tr("Next band.", "Banda urm\304\203toare."));
        dynTog.setTooltip(tr("Opens band dynamics: independent compression or expansion on Transient and Tonal.", "Deschide dinamica benzii: compresie sau expansiune independent\304\203 pe Transient \310\231i Tonal."));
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

    static constexpr int kW = 654, kArrow = 8, kMainH = 90, kDynExtra = 131;   // +34 px: the DYNAMIC SIDECHAIN bar under the dynamics controls
    int wantedHeight() const { return kArrow + kMainH + (dynOpen ? kDynExtra : 0); }
    void setArrowX(int x) { arrowX = x; repaint(); }

    void cancelInteraction() { for (auto& k : dKnobs) if (k) k->cancelInteraction(); }
    void refresh() {
        for (auto* k : allKnobs()) k->refresh();
        const auto& h = ps.b[(size_t) plot.sel];
        power.setOn(h.on.getBool()); power.setWarn(!h.on.getBool());
        slopeBtn.setVisible(true);   // the slope (6 .. 96 dB/oct) belongs to EVERY filter shape now: Bell, shelves, notch and cuts
        kS->setVisible(false); kQ->setVisible(true);   // the slope menu replaces the old slope knob (its stored indices are not in dB order)
        soloT.setOn(h.soloT.getBool()); soloN.setOn(h.soloN.getBool());
        dynTog.setOn(h.dynT.on.getBool() || h.dynN.on.getBool());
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
        const int y0 = dynOpen ? kDynExtra : 0;
        // main row: band number dot + multi count
        const auto bc = bandColour(plot.sel);
        auto nav = navArea(y0); g.setColour(bc); g.fillEllipse(nav.getCentreX() - 10.0f, nav.getY() + 0.0f, 20.0f, 20.0f);
        g.setColour(juce::Colour(0xff0a0a10)); g.setFont(mono(10.5f)); g.drawText(juce::String(plot.sel + 1), juce::Rectangle<float>(nav.getCentreX() - 10.0f, nav.getY(), 20.0f, 20.0f), juce::Justification::centred);
        if (plot.multiCount() > 1) { g.setColour(p.text3); g.setFont(ui(10.5f)); g.drawText("(" + juce::String(plot.multiCount()) + " " + tr("bands", "benzi") + ")", juce::Rectangle<float>(nav.getX() - 10, nav.getBottom() + 30.0f, nav.getWidth() + 20, 14), juce::Justification::centred); }
        if (dynOpen) paintDynRow(g);
    }

    void resized() override { layoutNow(); }
    void layoutNow() {
        const int y0 = kArrow + 8 + (dynOpen ? kDynExtra : 0);   // top of main row content
        power.setBounds(12, y0 + 8, 28, 28);   // Bypass: top-left
        shape.setBounds(48, y0 + 8, 112, 26); slopeBtn.setBounds(48, y0 + 8 + 30, 112, 22);
        int x = 168;
        auto place = [&](FKnob& k) { k.setBounds(x, y0 + 1, 58, 74); };
        place(*kFreq); x += 58; place(*kT); x += 58; place(*kN); x += 58; place(*kQ); kS->setBounds(x, y0 + 1, 58, 74);
        x += 58 + 8;
        const int navX = x; navAreaX = navX;
        prev.setBounds(navX, y0 + 6, 18, 20); next.setBounds(navX + 66, y0 + 6, 18, 20);
        dynTog.setBounds(navX, y0 + 32, 84, 22);
        const int stX = navX + 84 + 8;
        stereoBtn.setBounds(stX, y0 + 6, 108, 26); soloT.setBounds(stX, y0 + 36, 52, 22); soloN.setBounds(stX + 56, y0 + 36, 52, 22);
        del.setBounds(kW - 12 - 26, y0 + 8, 26, 26);   // x: top-right
        // dynamics row
        const int dy = kArrow + 8;
        dynSeg.setVisible(dynOpen); dynPower.setVisible(dynOpen); dynMode.setVisible(dynOpen);
        dynSeg.setBounds(12, dy, 150, 24); dynPower.setBounds(12, dy + 28, 28, 28); dynMode.setBounds(46, dy + 30, 116, 24);
        // secondary controls in two groups of three (Range / Ceiling / Threshold | Ratio / Attack / Release) split by a thin vertical rule
        int kx = 12 + 150 + 6 + 92 + 6; dynGroupX = kx;
        for (size_t i = 0; i < dKnobs.size(); ++i) { auto& k = dKnobs[i]; if (i == 3) kx += 14; k->setVisible(dynOpen); k->setBounds(kx, dy, 60, 92); kx += 60; }
        scopeSeg.setVisible(dynOpen); sourceSeg.setVisible(dynOpen);
        { const int sy = dy + 102, srcW = 196, scW = 160; const int srcX = kW - 12 - srcW; sourceSeg.setBounds(srcX, sy, srcW, 24); scopeSeg.setBounds(srcX - 8 - scW, sy, scW, 24); }
        repaint();
    }
    // hit-testing: the transparent arrow margin must not eat clicks on the plot
    bool hitTest(int, int y) override { return y >= kArrow - 2; }

private:
    FidiuSplitEQAudioProcessor& proc; ParamSet& ps; PlotComponent& plot; Hooks hooks;
    std::unique_ptr<FKnob> kFreq, kT, kN, kQ, kS; std::array<std::unique_ptr<FKnob>, 6> dKnobs;
    FButton power{ "", FButton::Power }, shape{ "", FButton::Flat }, slopeBtn{ "", FButton::Mini }, prev{ "", FButton::Icon }, next{ "", FButton::Icon },
            dynTog{ "", FButton::Mini }, stereoBtn{ "", FButton::Flat }, soloT{ "T", FButton::Mini }, soloN{ "N", FButton::Mini }, del{ "", FButton::Icon }, dynPower{ "", FButton::Power };
    FSeg dynSeg, dynMode, scopeSeg, sourceSeg; int arrowX = -1; int dynGroupX = 0; float lastGr = 0; int navAreaX = 0;

    int typeNow() const { return ps.b[(size_t) plot.sel].type.getInt(); }
    BandHandles::Dyn& dynParams() { return dynCh == 0 ? ps.b[(size_t) plot.sel].dynT : ps.b[(size_t) plot.sel].dynN; }
    bool dynEnabled() { return dynParams().on.getBool() && ps.b[(size_t) plot.sel].on.getBool(); }
    std::vector<FKnob*> allKnobs() { std::vector<FKnob*> v { kFreq.get(), kT.get(), kN.get(), kQ.get(), kS.get() }; for (auto& k : dKnobs) v.push_back(k.get()); return v; }
    juce::Rectangle<float> navArea(int y0) const { return { (float) navAreaX + 12.0f, (float) (kArrow + 8 + y0 + 8), 60.0f, 20.0f }; }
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
    void paintDynRow(juce::Graphics& g) {
        const auto& p = pal(); const int dy = kArrow + 8; auto& D = dynParams(); const bool en = dynEnabled();
        {   // DYNAMIC SIDECHAIN bar: separator, label + current state (e.g. "In-Band - Split"); the two segmented groups are child components on the right
            g.setColour(p.line.withAlpha(0.8f)); g.fillRect(12.0f, (float) dy + 97.0f, (float) kW - 24.0f, 1.0f);
            const auto& b = ps.b[(size_t) plot.sel]; const int sc = juce::jlimit(0, 1, b.scScope.getInt()), so = juce::jlimit(0, 2, b.scSource.getInt());
            g.setColour(p.text); g.setFont(uiBold(10.5f)); g.drawText(tr("DYNAMIC SIDECHAIN", "SIDECHAIN DINAMIC"), 12, dy + 102, 150, 24, juce::Justification::centredLeft);
            static const char* scN[2] = { "Broadband", "In-Band" }; static const char* soN[3] = { "All", "Split", "External" };
            const bool noExt = so == 2 && !proc.externalSidechainBusEnabled.load();
            g.setFont(mono(10.5f)); g.setColour(noExt ? p.coral : p.amber);
            g.drawText(juce::String(scN[sc]) + juce::String::fromUTF8(" \342\200\242 ") + soN[so] + (noExt ? juce::String(" (no input)") : juce::String()), 150 + (prefs().ro ? 20 : 0), dy + 102, 124, 24, juce::Justification::centredLeft, true);
        }
        {   // thin vertical rule between the two knob groups (no headings)
            g.setColour(p.line.withAlpha(0.7f)); g.fillRect((float) (dynGroupX + 3 * 58 + 6), (float) dy + 6.0f, 1.0f, 66.0f);
        }
        // GR bar + readout
        const float gr = lastGr; const float mx = std::max(1.0f, std::min(D.range.get(), D.ceiling.get()));
        auto bar = juce::Rectangle<float>(12.0f, (float) dy + 60.0f, 150.0f, 6.0f);
        g.setColour(juce::Colours::black.withAlpha(0.3f)); g.fillRoundedRectangle(bar, 3.0f);
        g.setColour(p.coral); g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * std::clamp(std::abs(gr) / mx, 0.0f, 1.0f)), 3.0f);
        g.setColour(p.text2); g.setFont(mono(10.5f)); g.drawText(fmtDb(gr), juce::Rectangle<float>(12.0f, (float) dy + 67.0f, 150.0f, 14.0f), juce::Justification::centredLeft);
        // transfer curve 92x92
        const auto xr = juce::Rectangle<float>(168.0f, (float) dy, 92.0f, 80.0f); const float lo = -60, hi = 0; const float W = 92, H = 80;
        auto X = [&](float v) { return xr.getX() + (6 + (v - lo) / (hi - lo) * (W - 12)); }; auto Y = [&](float v) { return xr.getY() + (H - 6 - (v - lo) / (hi - lo) * (H - 12)); };
        g.setColour(juce::Colours::black.withAlpha(0.28f)); g.fillRoundedRectangle(xr, 8.0f);
        g.setColour(p.line2.withAlpha(0.7f)); for (float v = -60; v <= 0; v += 20) { g.drawLine(X(v), Y(lo), X(v), Y(hi), 1.0f); g.drawLine(X(lo), Y(v), X(hi), Y(v), 1.0f); }
        { juce::Path d; d.startNewSubPath(X(lo), Y(lo)); d.lineTo(X(hi), Y(hi)); juce::Path dd; const float dl[2] = { 3, 3 }; juce::PathStrokeType(1.0f).createDashedStroke(dd, d, dl, 2); g.setColour(p.text3); g.fillPath(dd); }
        const bool expand = D.mode.getInt() == 1; const float thr = D.thresh.get(), rat = D.ratio.get(), rng = D.range.get(), ceil = D.ceiling.get();
        juce::Path c; for (float v = lo; v <= hi; v += 1.0f) { const float o = v + (en ? calcGR(expand, rng, ceil, thr, rat, v) : 0.0f); v == lo ? c.startNewSubPath(X(v), Y(o)) : c.lineTo(X(v), Y(o)); }
        g.setColour(en ? (dynCh == 0 ? transColour(p) : p.sky) : p.text3); g.strokePath(c, juce::PathStrokeType(2.2f));
        g.setColour(p.coral.withAlpha(0.7f)); g.drawLine(X(thr), xr.getY() + 6, X(thr), xr.getBottom() - 6, 1.0f);
        if (en && std::abs(gr) > 0.05f) {   // live dot: find the input level whose GR matches the measured one
            float best = lo, bd = 1e9f; for (float v = lo; v <= hi; v += 0.5f) { const float d = std::abs(calcGR(expand, rng, ceil, thr, rat, v) - gr); if (d < bd) { bd = d; best = v; } }
            g.setColour(p.green); g.fillEllipse(X(best) - 4.5f, Y(best + gr) - 4.5f, 9, 9);
        }
    }
};

} // namespace fidiu::ui
