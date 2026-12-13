#pragma once
// Bottom-bar popovers: Stereo & sidechain (band), Source tuning + Smart Analyze, Analyzer, Global Dynamics, Output.
#include "Widgets.h"
#include "../PluginProcessor.h"

namespace fidiu::ui {

struct Ctx {
    FidiuSplitEQAudioProcessor& proc; ParamSet& ps;
    std::function<void()> commit;
    std::function<int()> sel;               // currently selected band
    std::function<void(const juce::String&)> toast;
};

// Small helper: a label drawn left of a control
inline void drawLabel(juce::Graphics& g, const juce::String& t, juce::Rectangle<int> r) { g.setColour(pal().text3); g.setFont(uiSemi(11.0f)); g.drawText(t, r, juce::Justification::centredLeft); }
inline void drawSection(juce::Graphics& g, const juce::String& t, juce::Rectangle<int> r) { g.setColour(pal().text3); g.setFont(uiBold(10.0f)); g.drawText(t.toUpperCase(), r, juce::Justification::centredLeft); }

// ------------------------------------------------------------------------------------------------
class StereoPop : public PopCard {
public:
    StereoPop(Ctx c, int& stereoChRef) : cx(c), stereoCh(stereoChRef) {
        link.accent(pal().amber); link.setButtonText(tr("Link", "Leag\304\203")); addAndMakeVisible(link);
        link.onClick = [this] { auto& h = band(); const bool v = !h.link.getBool(); h.link.commitBool(v); if (v) copyTtoN(); cx.commit(); };
        seg.setItems({ juce::String::fromUTF8(FIDIU_GLYPH_T " Transient"), juce::String::fromUTF8(FIDIU_GLYPH_N " Tonal") }); seg.setSmall(true); seg.setAccents({ transColour(pal()), tonalColour(pal()) }); addAndMakeVisible(seg);
        seg.onChange = [this](int i) { stereoCh = i; };
        static const char* en[6] = { "Stereo", "Left", "Right", "Mid", "Side", "Pan / Width" };
        for (int i = 0; i < 6; ++i) { modes[(size_t) i].setButtonText(en[i]); modes[(size_t) i].accent(pal().sky); addAndMakeVisible(modes[(size_t) i]); modes[(size_t) i].onClick = [this, i] { writeStereo(i); }; }
        for (auto* s : { &pan, &width }) { addChildComponent(*s); s->onBegin = [this] {}; }
        pan.setRange(-100, 100, 0, 1); width.setRange(0, 200, 100, 1);
        pan.onInput = [this](double v) { writePan((float) v); }; width.onInput = [this](double v) { writeWidth((float) v); };
    }
    static constexpr int kW = 276;
    int wantedHeight() const { return 12 + 22 + 8 + 24 + 8 + 3 * 30 + (panWidthShown() ? 56 : 0) + 12; }   // stereo placement only: the detector scope / source (Dynamic sidechain) live in the inspector
    void refresh() {
        auto& h = band(); const bool lk = h.link.getBool(); link.setOn(lk); if (lk) stereoCh = 0; seg.setSelected(stereoCh); seg.setAlpha(lk ? 0.4f : 1.0f);
        const int m = curMode(); for (int i = 0; i < 6; ++i) modes[(size_t) i].setOn(i == m);
        const bool pw = m == 5; if (pan.isVisible() != pw) { pan.setVisible(pw); width.setVisible(pw); resized(); if (onSizeChange) onSizeChange(); }
        pan.setValue(curPan()); width.setValue(curWidth());
        repaint();
    }
    std::function<void()> onSizeChange;
    void paint(juce::Graphics& g) override {
        PopCard::paint(g); drawSection(g, tr("Stereo placement", "Plasare stereo"), { 14, 14, 150, 18 });
        int y = 12 + 22 + 8 + 24 + 8 + 3 * 30; if (panWidthShown()) { drawLabel(g, tr("Pan", "Pan"), { 14, y + 2, 44, 22 }); drawLabel(g, tr("Width", "L\304\203time"), { 14, y + 30, 44, 22 });
            g.setColour(pal().text); g.setFont(mono(10.5f)); g.drawText(juce::String((int) curPan()), juce::Rectangle<int>(getWidth() - 56, y + 2, 44, 22), juce::Justification::centredRight); g.drawText(juce::String((int) curWidth()) + "%", juce::Rectangle<int>(getWidth() - 56, y + 30, 44, 22), juce::Justification::centredRight); y += 56; }
    }
    void resized() override {
        link.setBounds(getWidth() - 14 - 56, 12, 56, 22);
        seg.setBounds(14, 12 + 22 + 8, getWidth() - 28, 24);
        const int y0 = 12 + 22 + 8 + 24 + 8, w = (getWidth() - 28 - 6) / 2;
        for (int i = 0; i < 6; ++i) modes[(size_t) i].setBounds(14 + (i % 2) * (w + 6), y0 + (i / 2) * 30, w, 26);
        int y = y0 + 90; if (panWidthShown()) { pan.setBounds(60, y, getWidth() - 60 - 62, 24); width.setBounds(60, y + 28, getWidth() - 60 - 62, 24); y += 56; }
    }
private:
    Ctx cx; int& stereoCh; FButton link{ "", FButton::Mini }; FSeg seg; std::array<FButton, 6> modes; FSlider pan, width;
    BandHandles& band() { return cx.ps.b[(size_t) cx.sel()]; }
    bool panWidthShown() const { return curMode() == 5; }
    int curMode() const { auto& h = const_cast<StereoPop*>(this)->band(); return (h.link.getBool() || stereoCh == 0) ? h.stereo.getInt() : h.nStereo.getInt(); }
    float curPan() const { auto& h = const_cast<StereoPop*>(this)->band(); return (h.link.getBool() || stereoCh == 0) ? h.pan.get() : h.nPan.get(); }
    float curWidth() const { auto& h = const_cast<StereoPop*>(this)->band(); return (h.link.getBool() || stereoCh == 0) ? h.width.get() : h.nWidth.get(); }
    void copyTtoN() { auto& h = band(); h.nStereo.commit((float) h.stereo.getInt()); h.nPan.commit(h.pan.get()); h.nWidth.commit(h.width.get()); }
    void writeStereo(int m) { auto& h = band(); const bool lk = h.link.getBool(); if (lk || stereoCh == 0) h.stereo.commit((float) m); if (lk || stereoCh == 1) h.nStereo.commit((float) m); cx.commit(); }
    void writePan(float v) { auto& h = band(); const bool lk = h.link.getBool(); if (lk || stereoCh == 0) h.pan.commit(v); if (lk || stereoCh == 1) h.nPan.commit(v); }
    void writeWidth(float v) { auto& h = band(); const bool lk = h.link.getBool(); if (lk || stereoCh == 0) h.width.commit(v); if (lk || stereoCh == 1) h.nWidth.commit(v); }
};

// ------------------------------------------------------------------------------------------------
class SourcePop : public PopCard {
public:
    explicit SourcePop(Ctx c) : cx(c) {
        srcBtn.chevron(); srcBtn.alignLeft(); srcBtn.textFn([this] { return sourceName(); }); addAndMakeVisible(srcBtn);
        srcBtn.onClick = [this] { juce::PopupMenu m; const int cur = cx.ps.g.sourceType.getInt(); auto names = sourceNames();
            for (int i = 0; i < names.size(); ++i) m.addItem(names[i], true, i == cur, [this, i] { cx.ps.g.sourceType.commit((float) i); cx.commit(); });
            fidiu::ui::showMenuIn(m, juce::PopupMenu::Options().withTargetComponent(&srcBtn).withMinimumWidth(srcBtn.getWidth())); };
        auto mk = [&](const char* l, PH p, juce::Colour c, std::function<juce::String(float)> f) { FKnob::Cfg k; k.label = l; k.param = p; k.colour = c; k.fmt = std::move(f); k.onCommit = cx.commit; auto kn = std::make_unique<FKnob>(k); addAndMakeVisible(*kn); return kn; };
        kSep = mk("SEPARATION", cx.ps.g.separation, pal().amber, [](float v) { return juce::String((int) std::round(v)) + " %"; });
        kDec = mk("DECAY", cx.ps.g.decay, pal().silver, [](float v) { return juce::String((int) std::round(v)) + " ms"; });
        kSens = mk("SENSITIVITY", cx.ps.g.sensitivity, pal().sky, [](float v) { return fmtDb(v); });
        analyze.accent(pal().amber); addAndMakeVisible(analyze); analyze.onClick = [this] { onAnalyze(); };
        profile.chevron(); profile.alignLeft(); profile.textFn([this] { return juce::String::fromUTF8(fidiu::getAnalyzeProfileName((fidiu::AnalyzeProfile) profIdx, prefs().ro)); }); addAndMakeVisible(profile);
        profile.onClick = [this] { juce::PopupMenu m; for (int i = 0; i < fidiu::kNumAnalyzeProfiles; ++i) m.addItem(juce::String::fromUTF8(fidiu::getAnalyzeProfileName((fidiu::AnalyzeProfile) i, prefs().ro)), true, i == profIdx, [this, i] { profIdx = i; if (i == (int) fidiu::AnalyzeProfile::FullMixMaster && !touchedAll && !fidiu::InstanceRegistry::getInstance().getPeerInstances(cx.proc.getInstanceId()).empty()) allTracks = true; repaint(); });
            fidiu::ui::showMenuIn(m, juce::PopupMenu::Options().withTargetComponent(&profile).withMinimumWidth(profile.getWidth())); };
        allBtn.setButtonText(tr("All tracks", "Toate pistele")); allBtn.accent(pal().amber); addAndMakeVisible(allBtn); allBtn.onClick = [this] { allTracks = !allTracks; touchedAll = true; };
        learnBtn.setButtonText(juce::String::fromUTF8("\342\210\236 ") + tr("Learn", "\303\216nva\310\233\304\203")); learnBtn.accent(pal().green); addAndMakeVisible(learnBtn); learnBtn.onClick = [this] { learn = !learn; };
        strength.setRange(0, 150, 100, 1); strength.accent = pal().amber; addAndMakeVisible(strength);
        strength.onInput = [this](double v) { cx.proc.setSmartAnalyzeStrength((float) v); };
        undoBtn.setButtonText(tr("Undo", "Anuleaz\304\203")); addAndMakeVisible(undoBtn); undoBtn.onClick = [this] { cx.proc.undoSmartAnalyze(); if (cx.commit) cx.commit(); };
    }
    static constexpr int kW = 330, kH = 410;
    juce::StringArray sourceNames() const {
        juce::StringArray n; if (auto* c = dynamic_cast<juce::AudioParameterChoice*>(cx.ps.g.sourceType.p)) n = c->choices; return n;
    }
    juce::String sourceName() const { auto n = sourceNames(); const int i = cx.ps.g.sourceType.getInt(); return i >= 0 && i < n.size() ? n[i] : juce::String(); }
    void refresh() {
        for (auto* k : { kSep.get(), kDec.get(), kSens.get() }) k->refresh();
        const bool cap = cx.proc.smartAnalyze.isCapturing();
        analyze.setButtonText(cap ? tr("Apply now", "Aplic\304\203 acum") : tr("Analyze", "Analizeaz\304\203"));
        allBtn.setOn(allTracks); learnBtn.setOn(learn); undoBtn.setEnabled(cx.proc.canUndoSmartAnalyze());
        const int pct = (int) std::round(cx.proc.analyzeStrengthPct.load()); if ((int) strength.getValue() != pct) strength.setValue(pct);
        repaint();
    }
    void paint(juce::Graphics& g) override {
        PopCard::paint(g); const auto& p = pal();
        drawSection(g, tr("Source Tuning", "Reglare surs\304\203"), { 14, 12, 200, 16 });
        drawSection(g, tr("Smart Analyze", "Smart Analyze"), { 14, 202, 200, 16 });
        // progress
        const bool cap = cx.proc.smartAnalyze.isCapturing(); const float prog = cap ? cx.proc.smartAnalyze.getProgress01() : (cx.proc.getLastAnalyzeSolution().valid ? 1.0f : 0.0f);
        auto bar = juce::Rectangle<float>(14, 308, (float) getWidth() - 28, 5);
        g.setColour(juce::Colours::black.withAlpha(0.3f)); g.fillRoundedRectangle(bar, 2.5f); g.setColour(p.amber); g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * prog), 2.5f);
        drawLabel(g, tr("Strength", "Intensitate"), { 14, 322, 62, 24 });
        g.setColour(p.text); g.setFont(mono(10.5f)); g.drawText(juce::String((int) strength.getValue()) + "%", juce::Rectangle<int>(getWidth() - 124, 322, 40, 24), juce::Justification::centredRight);
        // status
        juce::String s; const auto& sm = cx.proc.smartAnalyze;
        if (cap) { if (sm.isWaitingForAudio()) s = tr("Waiting for audio...", "A\310\231tept semnal..."); else if (sm.hasPreliminaryResult()) s = tr("Detected: ", "Detectat: ") + juce::String::fromUTF8(fidiu::getAnalyzeProfileName(sm.getPreliminaryProfile(), prefs().ro)) + " (" + juce::String(sm.getPreliminaryConfidence()) + "%)"; else s = tr("Listening ", "Ascult\304\203 ") + juce::String(sm.getActiveSeconds(), 1) + "s / " + juce::String(sm.getTargetWindowSeconds(), 0) + "s"; }
        else if (cx.proc.getLastAnalyzeSolution().valid) { const auto& sol = cx.proc.getLastAnalyzeSolution(); s = juce::String::fromUTF8(fidiu::getAnalyzeProfileName(sol.appliedProfile, prefs().ro)) + " (" + juce::String(sol.confidencePct) + "%)"; }
        g.setColour(p.text2); g.setFont(ui(11.0f)); g.drawText(s, juce::Rectangle<int>(14, 356, getWidth() - 28, 20), juce::Justification::centredLeft);
    }
    void resized() override {
        srcBtn.setBounds(14, 34, getWidth() - 28, 28);
        const int kw = (getWidth() - 28) / 3; kSep->setBounds(14, 72, kw, 74); kDec->setBounds(14 + kw, 72, kw, 74); kSens->setBounds(14 + 2 * kw, 72, kw, 74);
        analyze.setBounds(14, 226, 120, 28); profile.setBounds(142, 226, getWidth() - 156, 28);
        allBtn.setBounds(14, 264, (getWidth() - 34) / 2, 28); learnBtn.setBounds(20 + (getWidth() - 34) / 2, 264, (getWidth() - 34) / 2, 28);
        strength.setBounds(76, 322, getWidth() - 76 - 124 + 6, 24); undoBtn.setBounds(getWidth() - 14 - 74, 322, 74, 24);
    }
    int profIdx = 0; bool allTracks = false, learn = false, touchedAll = false;
private:
    Ctx cx; FButton srcBtn{ "", FButton::Flat }, analyze{ "Analyze", FButton::Flat }, profile{ "", FButton::Flat }, allBtn{ "", FButton::Flat }, learnBtn{ "", FButton::Flat }, undoBtn{ "", FButton::Mini };
    std::unique_ptr<FKnob> kSep, kDec, kSens; FSlider strength;
    void onAnalyze() {
        if (cx.proc.smartAnalyze.isCapturing()) { cx.proc.applySmartAnalyzeNow(true); if (cx.commit) cx.commit(); }
        else cx.proc.startSmartAnalyze((fidiu::AnalyzeProfile) juce::jlimit(0, fidiu::kNumAnalyzeProfiles - 1, profIdx), allTracks, learn);
    }
};

// ------------------------------------------------------------------------------------------------
class AnalyzerPop : public PopCard {
public:
    struct Hooks { std::function<void(bool)> setGpu; std::function<int()> renderState; std::function<void()> openInstances; };   // renderState: 0 CPU, 1 GPU, 2 CPU while the GPU is wanted but unavailable
    AnalyzerPop(Ctx c, std::function<void()> prefsChanged, std::function<void(bool)> freeze, Hooks h) : cx(c), changed(std::move(prefsChanged)), onFreeze(std::move(freeze)), hooks(std::move(h)) {
        render.setItems({ "CPU", "GPU" }); render.setSmall(true); addAndMakeVisible(render);
        render.setAccents({ pal().amber, pal().green });
        render.onChange = [this](int i) { if (hooks.setGpu) hooks.setGpu(i == 1); refresh(); };
        render.setTooltip(tr("GPU: the analyzer is drawn with OpenGL (lowest CPU load; it switches off by itself if the driver or another plug-in has problems). CPU: safest next to other plug-ins such as Pro-Q 4.", "GPU: analizorul se deseneaz\304\203 cu OpenGL (consum minim de CPU; se opre\310\231te singur dac\304\203 driverul sau alt plug-in are probleme). CPU: cea mai sigur\304\203 al\304\203turi de alte plug-in-uri, de exemplu Pro-Q 4."));
        pre.setButtonText("Pre"); post.setButtonText("Post"); sc.setButtonText("SC / Ext");
        for (auto* b : { &pre, &post, &sc, &freezeBtn, &peakBtn, &grabBtn }) { b->accent(pal().amber); addAndMakeVisible(*b); }
        auto dotOf = [](FButton& b) { b.dot([&b] { return b.isOn() ? pal().amber : pal().text3.withAlpha(0.7f); }); };
        dotOf(freezeBtn); dotOf(peakBtn); dotOf(grabBtn);
        pre.onClick = [this] { prefs().anPre = !prefs().anPre; prefs().save(); changed(); }; post.onClick = [this] { prefs().anPost = !prefs().anPost; prefs().save(); changed(); };
        sc.onClick = [this] { prefs().anSC = !prefs().anSC; prefs().save(); changed(); };
        freezeBtn.setButtonText(tr("Freeze", "\303\216nghea\310\233\304\203")); freezeBtn.onClick = [this] { prefs().freeze = !prefs().freeze; onFreeze(prefs().freeze); };
        peakBtn.setButtonText(tr("Peak hold", "Peak hold")); peakBtn.onClick = [this] { prefs().anPeak = !prefs().anPeak; prefs().save(); changed(); };
        grabBtn.setButtonText("Grab"); grabBtn.onClick = [this] { prefs().grabOn = !prefs().grabOn; prefs().save(); changed(); };
        grabBtn.setTooltip(tr("Spectrum Grab: hold the mouse still over the spectrum, or press and hold, to freeze it and pick a peak.", "Spectrum Grab: \310\233ine mouse-ul nemi\310\231cat peste spectru sau ap\304\203sa\310\233i lung, ca s\304\203-l \303\256nghe\310\233i \310\231i s\304\203 alegi un v\303\242rf."));
        freezeBtn.setTooltip(tr("Freezes the analyzer display.", "\303\216nghea\310\233\304\203 afi\310\231ajul analizorului."));
        peakBtn.setTooltip(tr("Keeps the highest level of every frequency on screen.", "P\304\203streaz\304\203 pe ecran nivelul maxim al fiec\304\203rei frecven\310\233e."));
        speed.setItems({ "Slow", "Medium", "Fast" }); speed.setSmall(true); addAndMakeVisible(speed); speed.onChange = [this](int i) { cx.ps.g.analyzerSpeed.commit((float) i); };
        tilt.setRange(0, 9, 4.5, 0.5); tilt.accent = pal().amber; addAndMakeVisible(tilt); tilt.onInput = [this](double v) { prefs().tilt = (float) v; prefs().save(); changed(); };
        peerBtn.alignLeft(); peerBtn.textFn([this] { return peerName(); }); addAndMakeVisible(peerBtn);
        changeBtn.setButtonText(tr("Change...", "Schimb\304\203...")); changeBtn.accent(pal().violet); addAndMakeVisible(changeBtn);
        peerBtn.onClick = changeBtn.onClick = [this] { if (hooks.openInstances) hooks.openInstances(); };
        peerBtn.onClick = [this] { if (hooks.openInstances) hooks.openInstances(); };
        openBtn.icon([](juce::Graphics& g, juce::Rectangle<float> r, juce::Colour col) {   // two overlapping windows = open that instance
            g.setColour(col); const auto a = juce::Rectangle<float>(r.getX() + 1, r.getY() + 4, 9, 9), b = juce::Rectangle<float>(r.getX() + 5, r.getY() + 1, 9, 9);
            g.drawRoundedRectangle(a, 1.5f, 1.4f); g.drawRoundedRectangle(b, 1.5f, 1.4f); });
        addAndMakeVisible(openBtn); openBtn.setTooltip(tr("Open the editor of the selected instance.", "Deschide editorul instan\310\233ei selectate."));
        openBtn.onClick = [this] { const auto id = cx.proc.getSelectedMaskingPeerId(); if (id) fidiu::InstanceRegistry::getInstance().openInstanceEditor(id); };
    }
    static constexpr int kW = 300, kArrowH = 8, kBodyH = 290, kH = kBodyH + kArrowH;   // the arrow points down to the Analyzer button of the bottom bar
    juce::String peerName() const { const auto id = cx.proc.getSelectedMaskingPeerId(); if (!id) return tr("Choose track...", "Alege pista..."); auto n = fidiu::InstanceRegistry::getInstance().getDisplayNameForId(id); return n.isEmpty() ? tr("Choose track...", "Alege pista...") : n; }
    void refresh() { pre.setOn(prefs().anPre); post.setOn(prefs().anPost); sc.setOn(prefs().anSC); freezeBtn.setOn(prefs().freeze); peakBtn.setOn(prefs().anPeak); grabBtn.setOn(prefs().grabOn); speed.setSelected(cx.ps.g.analyzerSpeed.getInt()); tilt.setValue(prefs().tilt); { const int rs = hooks.renderState ? hooks.renderState() : 0; render.setSelected(rs == 1 ? 1 : 0); renderWarn = rs == 2; } repaint(); }
    void paint(juce::Graphics& g) override {
        const auto& p = pal();
        auto r = getLocalBounds().toFloat().reduced(1.0f).withTrimmedBottom((float) kArrowH);
        const auto base = frostedBase(p.light, p.panel2).withAlpha((float) bgAlpha / 255.0f);
        const auto edge = p.light ? juce::Colours::black.withAlpha(0.12f) : juce::Colours::white.withAlpha(0.12f);
        g.setColour(base); g.fillRoundedRectangle(r, (float) radius); g.setColour(edge); g.drawRoundedRectangle(r, (float) radius, 1.0f);
        if (arrowX >= 0) {   // small arrow under the card, pointing at the Analyzer button
            const float ax = (float) juce::jlimit(radius + 8, getWidth() - radius - 8, arrowX), y0 = r.getBottom();
            juce::Path a; a.startNewSubPath(ax - 7.0f, y0 - 0.5f); a.lineTo(ax, y0 + (float) kArrowH - 1.0f); a.lineTo(ax + 7.0f, y0 - 0.5f); a.closeSubPath();
            g.setColour(base); g.fillPath(a); g.setColour(edge); g.strokePath(a, juce::PathStrokeType(1.0f));
            g.setColour(base); g.fillRect(ax - 6.0f, y0 - 1.5f, 12.0f, 2.5f);
        }
        const auto line = [&](int y) { g.setColour(p.line.withAlpha(0.8f)); g.fillRect(12.0f, (float) y, (float) getWidth() - 24.0f, 1.0f); };
        drawSection(g, tr("Source", "Surs\303\242"), { 14, 10, 200, 16 }); line(62);
        drawSection(g, tr("Reference", "Referin\310\233\304\203"), { 14, 68, 200, 16 }); drawLabel(g, "vs", { 14, 90, 40, 26 }); line(124);
        drawSection(g, tr("Response", "R\304\203spuns"), { 14, 130, 200, 16 });
        drawLabel(g, tr("Speed", "Vitez\304\203"), { 14, 150, 54, 24 }); drawLabel(g, "Tilt", { 14, 180, 54, 22 }); drawLabel(g, tr("Render", "Randare"), { 14, 210, 54, 24 });
        if (renderWarn) { g.setColour(p.coral); g.setFont(ui(10.5f)); g.drawText(tr("GPU unavailable, CPU in use", "GPU indisponibil, se folose\310\231te CPU"), juce::Rectangle<int>(14, 236, getWidth() - 28, 14), juce::Justification::centredLeft); }
        g.setColour(p.amber); g.setFont(mono(11.0f)); g.drawText(juce::String(tilt.getValue(), 1) + " dB/oct", juce::Rectangle<int>(getWidth() - 12 - 76, 180, 76, 22), juce::Justification::centredRight);
        line(254);
    }
    void resized() override {
        const int W = getWidth(), g = 4, w3 = (W - 24 - 2 * g) / 3;
        pre.setBounds(12, 28, w3, 26); post.setBounds(12 + w3 + g, 28, w3, 26); sc.setBounds(12 + 2 * (w3 + g), 28, W - 24 - 2 * (w3 + g), 26);
        openBtn.setBounds(W - 12 - 30, 90, 30, 26); changeBtn.setBounds(W - 12 - 30 - 6 - 74, 90, 74, 26); peerBtn.setBounds(56, 90, W - 56 - 12 - 30 - 6 - 74 - 6, 26);
        speed.setBounds(68, 150, W - 68 - 12, 24); tilt.setBounds(62, 180, W - 62 - 12 - 76 - 4, 22); render.setBounds(68, 210, W - 68 - 12, 24);
        freezeBtn.setBounds(12, 262, w3, 26); peakBtn.setBounds(12 + w3 + g, 262, w3, 26); grabBtn.setBounds(12 + 2 * (w3 + g), 262, W - 24 - 2 * (w3 + g), 26);
    }
private:
    Ctx cx; std::function<void()> changed; std::function<void(bool)> onFreeze; Hooks hooks; bool renderWarn = false;
    FSeg render; FButton changeBtn{ "", FButton::Flat };
    FButton pre{ "", FButton::Flat }, post{ "", FButton::Flat }, sc{ "", FButton::Flat }, freezeBtn{ "", FButton::Flat }, peakBtn{ "", FButton::Flat }, grabBtn{ "", FButton::Flat }, peerBtn{ "", FButton::Flat }, openBtn{ "", FButton::Icon };
    FSeg speed; FSlider tilt;
};

// ------------------------------------------------------------------------------------------------
class GlobalDynPop : public PopCard {
public:
    explicit GlobalDynPop(Ctx c) : cx(c) {
        route.setItems({ "Pre EQ", "Post EQ" }); addAndMakeVisible(route); route.onChange = [this](int i) { cx.ps.g.gdPost.commitBool(i == 1); cx.commit(); };
        auto& g = cx.ps.g;
        auto mkK = [&](const char* l, PH p, juce::Colour col, std::function<juce::String(float)> f) { FKnob::Cfg k; k.label = l; k.param = p; k.colour = col; k.fmt = std::move(f); k.onCommit = cx.commit; auto kn = std::make_unique<FKnob>(k); addAndMakeVisible(*kn); return kn; };
        auto db = [](float v) { return juce::String(v, 1) + " dB"; }; auto rt = [](float v) { return juce::String(v, 1) + ":1"; };
        kT[0] = mkK("THRESH", g.gTransThresh, transColour(pal()), db); kT[1] = mkK("RATIO", g.gTransRatio, transColour(pal()), rt); kT[2] = mkK("RANGE", g.gTransRange, compColour(pal()), db);
        kN[0] = mkK("THRESH", g.gTonalThresh, tonalColour(pal()), db); kN[1] = mkK("RATIO", g.gTonalRatio, tonalColour(pal()), rt); kN[2] = mkK("RANGE", g.gTonalRange, compColour(pal()), db);
        onT.accent(transColour(pal())); onN.accent(tonalColour(pal()));
        onT.setButtonText("On"); onN.setButtonText("On");
        for (auto* b : { &onT, &onN }) addAndMakeVisible(*b);
        // Compress | Expand: two clearly different colours (lime / ultramarine) instead of one On-Off "Expand" button
        for (auto* sg : { &modeT, &modeN }) { sg->setItems({ tr("Compress", "Compress"), tr("Expand", "Expand") }); sg->setAccents({ compColour(pal()), expTextColour(pal()) }); sg->setSmall(true); addAndMakeVisible(*sg); }
        modeT.onChange = [this](int i) { cx.ps.g.gTransExp.commitBool(i == 1); cx.commit(); }; modeN.onChange = [this](int i) { cx.ps.g.gTonalExp.commitBool(i == 1); cx.commit(); };
        onT.onClick = [this] { cx.ps.g.gTransOn.toggle(); cx.commit(); }; onN.onClick = [this] { cx.ps.g.gTonalOn.toggle(); cx.commit(); };
    }
    static constexpr int kW = 372, kH = 290;
    void refresh() { auto& g = cx.ps.g; route.setSelected(g.gdPost.getBool() ? 1 : 0); onT.setOn(g.gTransOn.getBool()); onN.setOn(g.gTonalOn.getBool()); { const bool eT = g.gTransExp.getBool(), eN = g.gTonalExp.getBool(); modeT.setSelected(eT ? 1 : 0); modeN.setSelected(eN ? 1 : 0); kT[2]->cfg.colour = eT ? expTextColour(pal()) : compColour(pal()); kN[2]->cfg.colour = eN ? expTextColour(pal()) : compColour(pal()); }
        for (auto& k : kT) k->refresh(); for (auto& k : kN) k->refresh(); repaint(); }
    void paint(juce::Graphics& g) override {
        PopCard::paint(g); drawSection(g, tr("Global Dynamics", "Dinamic\304\203 global\304\203"), { 14, 12, 200, 16 });
        g.setColour(transColour(pal())); g.setFont(uiBold(11.0f)); g.drawText(juce::String::fromUTF8(FIDIU_GLYPH_T " TRANSIENT"), juce::Rectangle<int>(14, 74, 110, 20), juce::Justification::centredLeft);
        g.setColour(tonalColour(pal())); g.drawText(juce::String::fromUTF8(FIDIU_GLYPH_N " TONAL"), juce::Rectangle<int>(14, 182, 110, 20), juce::Justification::centredLeft);
        auto gr = [&](float v, int y) { const float a = std::abs(v); g.setColour(juce::Colours::black.withAlpha(0.3f)); g.fillRoundedRectangle(14, (float) y, (float) getWidth() - 28, 4, 2.0f); g.setColour(pal().coral); g.fillRoundedRectangle(14, (float) y, ((float) getWidth() - 28) * std::clamp(a / 18.0f, 0.0f, 1.0f), 4, 2.0f); };
        gr(cx.proc.globalTransGrDb.load(), 98); gr(cx.proc.globalTonalGrDb.load(), 206);
    }
    void resized() override {
        route.setBounds(14, 36, 160, 26);
        onT.setBounds(getWidth() - 14 - 156 - 4 - 50, 72, 50, 24); modeT.setBounds(getWidth() - 14 - 156, 72, 156, 24); onN.setBounds(getWidth() - 14 - 156 - 4 - 50, 180, 50, 24); modeN.setBounds(getWidth() - 14 - 156, 180, 156, 24);
        const int kw = (getWidth() - 28) / 3; for (int i = 0; i < 3; ++i) { kT[(size_t) i]->setBounds(14 + i * kw, 106, kw, 74); kN[(size_t) i]->setBounds(14 + i * kw, 212, kw, 74); }
    }
private:
    Ctx cx; FSeg route, modeT, modeN; std::array<std::unique_ptr<FKnob>, 3> kT, kN; FButton onT{ "", FButton::Mini }, onN{ "", FButton::Mini };
};

// ------------------------------------------------------------------------------------------------
class OutputPop : public PopCard {
public:
    explicit OutputPop(Ctx c) : cx(c) {
        // order = the order of the knobs below (Transient, Tonal, Output): display index 0 / 1 / 2 = audition 1 (Transient) / 2 (Tonal) / 0 (Split Mix)
        aud.setItems({ juce::String::fromUTF8(FIDIU_GLYPH_T " Transient"), juce::String::fromUTF8(FIDIU_GLYPH_N " Tonal"), "Split Mix" }); aud.setAccents({ transColour(pal()), tonalColour(pal()), pal().silver }); addAndMakeVisible(aud);
        aud.onChange = [this](int i) { cx.ps.g.audition.commit((float) (i == 2 ? 0 : i + 1)); };
        delta.icon([](juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) { icons::delta(g, r, c); }); delta.accent(deltaColour()); addAndMakeVisible(delta);
        delta.onClick = [this] { cx.ps.g.delta.toggle(); };
        delta.setTooltip(tr("Delta: plays only the difference between the processed and the input signal, so you hear exactly what the plug-in changes.", "Delta: red\304\203 doar diferen\310\233a dintre semnalul procesat \310\231i cel de intrare, ca s\304\203 auzi exact ce schimb\304\203 plug-in-ul."));
        auto mkK = [&](const juce::String& l, PH p, juce::Colour col) { FKnob::Cfg k; k.label = l; k.param = p; k.colour = col; k.bipolar = true; k.fmt = [](float v) { return fmtDb(v); }; k.onCommit = cx.commit; auto kn = std::make_unique<FKnob>(k); addAndMakeVisible(*kn); return kn; };
        kT = mkK(juce::String::fromUTF8(FIDIU_GLYPH_T " TRANSIENT"), cx.ps.g.transOut, transColour(pal())); kN = mkK(juce::String::fromUTF8(FIDIU_GLYPH_N " TONAL"), cx.ps.g.tonalOut, pal().sky); kO = mkK("OUTPUT", cx.ps.g.outGain, pal().silver);
        lm.accent(pal().green); lm.setButtonText(tr("Level Match", "Egalizare volum")); addAndMakeVisible(lm); lm.onClick = [this] { cx.ps.g.levelMatch.toggle(); };
        lm.trailing([this] { return fmtDb(cx.proc.levelMatchDb.load()); });
    }
    static constexpr int kW = 330, kH = 272;
    void refresh() { { const int a = cx.ps.g.audition.getInt(); aud.setSelected(a == 0 ? 2 : a - 1); } delta.setOn(cx.ps.g.delta.getBool()); lm.setOn(cx.ps.g.levelMatch.getBool()); kT->refresh(); kN->refresh(); kO->refresh(); repaint(); }
    void paint(juce::Graphics& g) override {
        PopCard::paint(g); drawSection(g, tr("Listen", "Ascultare"), { 14, 12, 200, 16 }); drawSection(g, tr("Output", "Ie\310\231ire"), { 14, 74, 200, 16 }); drawSection(g, tr("Tracking Bypass", "Tracking Bypass"), { 14, 174, 200, 16 });
        auto pill = [&](const juce::String& t, int x) { const float w = mono(10.0f).getStringWidthFloat(t) + 14; g.setColour(juce::Colours::black.withAlpha(0.28f)); g.fillRoundedRectangle((float) x, 240.0f, w, 20, 10.0f); g.setColour(pal().text2); g.setFont(mono(10.0f)); g.drawText(t, juce::Rectangle<float>((float) x, 240.0f, w, 20), juce::Justification::centred); return x + (int) w + 6; };
        int x = 14; x = pill("64-bit", x); x = pill("0.0 ms", x); pill(juce::String(cx.proc.getSampleRateSafe() / 1000.0, 1) + " kHz", x);
    }
    void resized() override {
        delta.setBounds(getWidth() - 14 - 30, 8, 30, 24); aud.setBounds(14, 34, getWidth() - 28, 28); const int kw = (getWidth() - 28) / 3; kT->setBounds(14, 92, kw, 74); kN->setBounds(14 + kw, 92, kw, 74); kO->setBounds(14 + 2 * kw, 92, kw, 74);
        lm.setBounds(14, 194, getWidth() - 28, 34);
    }
private:
    Ctx cx; FSeg aud; std::unique_ptr<FKnob> kT, kN, kO; FButton lm{ "", FButton::Flat }, delta{ "", FButton::Icon };
};

} // namespace fidiu::ui
