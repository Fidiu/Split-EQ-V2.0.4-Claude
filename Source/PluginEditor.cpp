#include "PluginEditor.h"

using namespace fidiu::ui;

// ------------------------------------------------------------------------------------------------ meters
void FidiuSplitEQAudioProcessorEditor::Meters::tick() {
    const float in[4] = { p.meterInL.load(std::memory_order_relaxed), p.meterInR.load(std::memory_order_relaxed), p.meterOutL.load(std::memory_order_relaxed), p.meterOutR.load(std::memory_order_relaxed) };
    const double now = juce::Time::getMillisecondCounterHiRes();
    for (int i = 0; i < 4; ++i) {
        const float db = juce::Decibels::gainToDecibels(in[i], -72.0f);
        v[i] = db > v[i] ? db : v[i] - 1.1f;                 // fast attack, ~66 dB/s release
        if (db >= hold[i] || now - t[i] > 1200.0) { hold[i] = db; t[i] = now; }
    }
    repaint();
}
void FidiuSplitEQAudioProcessorEditor::Meters::paint(juce::Graphics& g) {
    const auto& pl = pal(); const float w = (float) getWidth(), top = 38.0f, bot = (float) getHeight() - 28.0f;
    auto yOf = [&](float db) { return juce::jmap(juce::jlimit(-60.0f, 6.0f, db), 6.0f, -60.0f, top, bot); };
    g.setFont(uiBold(9.5f)); g.setColour(pl.text3); g.drawText("IN", 4, 14, (int) w / 2 - 4, 14, juce::Justification::centred); g.drawText("OUT", (int) w / 2, 14, (int) w / 2 - 4, 14, juce::Justification::centred);
    for (int i = 0; i < 4; ++i) {
        const float x = 7.0f + (float) i * 12.0f + (i >= 2 ? 6.0f : 0.0f), bw = 8.0f; auto tr = juce::Rectangle<float>(x, top, bw, bot - top);
        g.setColour(juce::Colours::black.withAlpha(pl.light ? 0.08f : 0.35f)); g.fillRoundedRectangle(tr, 2.0f);
        const float y = yOf(v[i]); juce::ColourGradient gr(pl.coral, 0, top, pl.green, 0, yOf(-18.0f), false); gr.addColour(0.22, pl.amber);
        g.setGradientFill(gr); g.fillRoundedRectangle(juce::Rectangle<float>(x, y, bw, bot - y), 2.0f);
        g.setColour(pl.text); g.fillRect(x, yOf(hold[i]), bw, 1.5f);
    }
    g.setColour(pl.text3); g.setFont(mono(8.5f));
    for (int d : { 0, -6, -12, -24, -48 }) g.drawText(juce::String(d), 0, (int) yOf((float) d) - 5, 6, 10, juce::Justification::centredRight, false);
    const float pk = juce::jmax(hold[2], hold[3]); g.setFont(mono(9.5f)); g.setColour(pk > -0.1f ? pl.coral : pl.text2); g.drawText(pk <= -70.0f ? "-inf" : juce::String(pk, 1), 0, getHeight() - 22, (int) w, 14, juce::Justification::centred);
}

// ------------------------------------------------------------------------------------------------ ctor / dtor
FidiuSplitEQAudioProcessorEditor::FidiuSplitEQAudioProcessorEditor(FidiuSplitEQAudioProcessor& p)
    : juce::AudioProcessorEditor(&p), proc(p), ps(p.apvts), analyzer(p)
{
    setOpaque(false);
    setCurrentTheme(fidiu::ui::sanitizeThemeIndex(proc.uiTheme.load()));
    (void) prefs();
    analyzer.start();
    gl = std::make_unique<SpectrumGL>(scene, glContext);

    root = std::make_unique<Root>(*this); addAndMakeVisible(*root); root->addMouseListener(this, true);
    build();
    pushHistory();

    constrainer.setFixedAspectRatio((double) kW / (double) kH);
    constrainer.setMinimumSize(kW * 55 / 100, kH * 55 / 100); constrainer.setMaximumSize(kW * 2, kH * 2);
    setConstrainer(&constrainer); setResizable(true, true);
    int w = proc.savedEditorWidth.load(), h = proc.savedEditorHeight.load();
    if (w < constrainer.getMinimumWidth() || w > constrainer.getMaximumWidth()) { w = (int) std::round(kW * juce::jlimit(0.55f, 1.3f, proc.uiScale.load())); }
    setSize(w, (int) std::round((double) w * kH / kW)); juce::ignoreUnused(h);

    updateGl();
    startTimerHz(60);
}

FidiuSplitEQAudioProcessorEditor::~FidiuSplitEQAudioProcessorEditor() {
    stopTimer(); closePop(); instOverlay.reset();
    if (glContext.isAttached()) glContext.detach();
    analyzer.setActive(false);
}

void FidiuSplitEQAudioProcessorEditor::updateGl() {
    const bool want = prefs().gpu;
    if (want && !glContext.isAttached()) {
        glContext.setRenderer(this); glContext.setComponentPaintingEnabled(true); glContext.setContinuousRepainting(true); glContext.setSwapInterval(1);
        glContext.attachTo(*this); glAttachedAt = juce::Time::getMillisecondCounterHiRes();
    } else if (!want && glContext.isAttached()) { glContext.detach(); }
    glAttached = glContext.isAttached();
    if (plot) plot->glActive.store(glAttached && !gl->failed.load());
    repaint();
}

// ------------------------------------------------------------------------------------------------ helpers
fidiu::ui::Ctx FidiuSplitEQAudioProcessorEditor::ctx() {
    return { proc, ps, [this] { commit(); }, [this] { return plot->sel; }, [this](const juce::String& s) { toast(s); } };
}
void FidiuSplitEQAudioProcessorEditor::commit() { if (!restoring) pushHistory(); if (panelPtr) panelPtr->refresh(); repaint(); }

void FidiuSplitEQAudioProcessorEditor::pushHistory() {
    auto st = proc.apvts.copyState();
    if (histIdx >= 0 && histIdx < (int) history.size() && history[(size_t) histIdx].isEquivalentTo(st)) return;
    history.resize((size_t) histIdx + 1); history.push_back(st); if (history.size() > 60) history.erase(history.begin()); histIdx = (int) history.size() - 1;
}
void FidiuSplitEQAudioProcessorEditor::undoRedo(int d) {
    pushHistory(); const int n = histIdx + d; if (n < 0 || n >= (int) history.size()) return;
    restoring = true; histIdx = n; proc.apvts.replaceState(history[(size_t) n].createCopy()); restoring = false;
    if (panelPtr) { panelPtr->rebind(); panelPtr->refresh(); } repaint();
}

juce::String FidiuSplitEQAudioProcessorEditor::sourceLabel() const {
    if (auto* c = dynamic_cast<juce::AudioParameterChoice*>(ps.g.sourceType.p)) { const int i = ps.g.sourceType.getInt(); if (i >= 0 && i < c->choices.size()) return c->choices[i]; }
    return {};
}
juce::String FidiuSplitEQAudioProcessorEditor::analyzerLabel() const { auto& pr = prefs(); return pr.anPre && pr.anPost ? "Pre+Post" : pr.anPre ? "Pre" : pr.anPost ? "Post" : tr("Off", "Oprit"); }
juce::String FidiuSplitEQAudioProcessorEditor::outLabel() const { const int a = ps.g.audition.getInt(); return a == 1 ? tr("Transient", "Transient") : a == 2 ? tr("Tonal", "Tonal") : tr("Split Mix", "Split Mix"); }

// ------------------------------------------------------------------------------------------------ build
void FidiuSplitEQAudioProcessorEditor::rebuildLater() {
    juce::Component::SafePointer<FidiuSplitEQAudioProcessorEditor> sp(this);
    juce::MessageManager::callAsync([sp] { if (sp) { sp->closePop(); sp->instOverlay.reset(); sp->build(); sp->resized(); sp->repaint(); } });
}

void FidiuSplitEQAudioProcessorEditor::build() {
    closePop(); panelPtr = nullptr; instOverlay.reset(); panel.reset(); plot.reset(); meters.reset(); root->removeAllChildren();
    setCurrentTheme(fidiu::ui::sanitizeThemeIndex(proc.uiTheme.load()));
    static FidiuLookAndFeel laf; juce::Desktop::getInstance().getDefaultLookAndFeel(); root->setLookAndFeel(&laf);

    PlotHost host;
    host.selectionChanged = [this] { if (panelPtr) { panelPtr->rebind(); panelPtr->refresh(); } layoutPanel(); repaint(); };
    host.commit = [this] { commit(); };
    host.openDynamics = [this] { if (panelPtr) { panelPtr->setDynOpen(true); panelPtr->rebind(); } };
    host.panelNeedsLayout = [this] { layoutPanel(); };
    host.toast = [this](const juce::String& s) { toast(s); };
    host.hint = [this](const juce::String& s) { hintText = s; repaint(); };
    host.dynCh = [this] { return panelPtr ? panelPtr->dynCh : 1; };
    plot = std::make_unique<PlotComponent>(proc, ps, analyzer, scene, host);
    plot->setThemeIndex(fidiu::ui::sanitizeThemeIndex(proc.uiTheme.load()));
    root->addAndMakeVisible(*plot);
    hintText = plot->hintText(0);

    BandPanel::Hooks hk; hk.commit = [this] { commit(); };
    hk.toggleStereoPop = [this](juce::Component& a) { showPop(6, a); };
    panel = std::make_unique<BandPanel>(proc, ps, *plot, hk); panelPtr = panel.get();
    panel->onLayoutChange = [this] { layoutPanel(); };
    root->addAndMakeVisible(*panel);
    meters = std::make_unique<Meters>(proc); root->addAndMakeVisible(*meters);

    // chips over the plot
    chT.setButtonText(tr("Transient", "Transient")); chT.accent(pal().amber); chT.dot([] { return pal().amber; });
    chN.setButtonText(tr("Tonal", "Tonal")); chN.accent(pal().sky); chN.dot([] { return pal().sky; });
    chMask.setButtonText(tr("Masking", "Mascare")); chMask.accent(pal().violet);
    chGpu.accent(pal().green); chGpu.setTooltip(tr("GPU rendering (OpenGL)", "Randare GPU (OpenGL)"));
    chT.onClick = [this] { prefs().showT = !prefs().showT; prefs().save(); }; chN.onClick = [this] { prefs().showN = !prefs().showN; prefs().save(); };
    chMask.onClick = [this] { ps.g.maskingOn.toggle(); commit(); };
    chGpu.onClick = [this] { prefs().gpu = !prefs().gpu; prefs().save(); updateGl(); };
    static const int rangeModes[5] = { 0, 1, 2, 3, 4 }; juce::ignoreUnused(rangeModes);
    bRange.chevron(); bRange.textFn([] { static const char* n[5] = { "Auto", "3 dB", "6 dB", "12 dB", "30 dB" }; return juce::String(n[prefs().rangeMode]); });
    bRange.onClick = [this] { juce::PopupMenu m; static const char* n[5] = { "Auto", "3 dB", "6 dB", "12 dB", "30 dB" };
        for (int i = 0; i < 5; ++i) m.addItem(n[i], true, prefs().rangeMode == i, [i] { prefs().rangeMode = i; prefs().save(); });
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&bRange)); };
    bSketch.icon([](juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) { icons::pencil(g, r, c); }); bSketch.onClick = [this] { plot->setSketch(!plot->sketchOn()); };
    bPiano.icon([](juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) { icons::piano(g, r, c); }); bPiano.onClick = [this] { plot->togglePiano(); layoutRoot(); };
    for (auto* b : { &chT, &chN, &chGpu, &chMask, &bRange, &bSketch, &bPiano }) root->addAndMakeVisible(*b);

    // top bar
    bUndo.icon([](juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) { icons::undo(g, r, c, false); }); bRedo.icon([](juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) { icons::undo(g, r, c, true); });
    bUndo.onClick = [this] { undoRedo(-1); }; bRedo.onClick = [this] { undoRedo(1); };
    bA.accent(pal().amber); bB.accent(pal().amber); bA.onClick = [this] { proc.switchABSlot(0); if (panelPtr) panelPtr->rebind(); }; bB.onClick = [this] { proc.switchABSlot(1); if (panelPtr) panelPtr->rebind(); };
    bCopy.setButtonText(tr("Copy", "Copiaz\304\203")); bCopy.onClick = [this] { proc.copyActiveSlotToOther(); toast(tr("Copied to the other slot", "Copiat \303\256n cel\304\203lalt slot")); };
    pPrev.icon([](juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) { g.setColour(c); g.setFont(uiBold(16)); g.drawText(juce::String::fromUTF8("\342\200\271"), r, juce::Justification::centred); }); pPrev.onClick = [this] { presetStep(-1); };
    pNext.icon([](juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) { g.setColour(c); g.setFont(uiBold(16)); g.drawText(juce::String::fromUTF8("\342\200\272"), r, juce::Justification::centred); }); pNext.onClick = [this] { presetStep(1); };
    pName.textFn([this] { return proc.getFormattedPresetDisplayName(); }); pName.chevron(); pName.trailing([this] { return juce::String(proc.getNumPrograms() - 1 + proc.getUserPresetCount()); });
    pName.onClick = [this] { showPop(7, pName); };
    bReset.setButtonText(tr("Reset", "Reset")); bReset.accent(pal().amber); bReset.onClick = [this] { proc.resetToDefault(); if (panelPtr) panelPtr->rebind(); commit(); };
    bDelta.setButtonText("Delta"); bDelta.accent(pal().amber); bDelta.icon([](juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) { icons::delta(g, r, c); }); bDelta.onClick = [this] { ps.g.delta.toggle(); };
    bTheme.chevron(); bTheme.textFn([this] { return juce::String(themeName(proc.uiTheme.load())); }); bTheme.onClick = [this] { showThemeMenu(); };
    bRO.onClick = [this] { if (!prefs().ro) { prefs().ro = true; prefs().save(); rebuildLater(); } }; bEN.onClick = [this] { if (prefs().ro) { prefs().ro = false; prefs().save(); rebuildLater(); } };
    bRO.accent(pal().amber); bEN.accent(pal().amber);
    bHelp.setButtonText(tr("Help", "Ajutor")); bHelp.onClick = [this] { showPop(5, bHelp); };
    for (auto* b : { &bUndo, &bRedo, &bA, &bB, &bCopy, &pPrev, &pName, &pNext, &bReset, &bDelta, &bTheme, &bRO, &bEN, &bHelp }) root->addAndMakeVisible(*b);

    // bottom bar
    bbSrc.leading(tr("Source", "Surs\304\203")); bbSrc.textFn([this] { return sourceLabel(); }); bbSrc.chevron(); bbSrc.onClick = [this] { showPop(0, bbSrc); };
    bbHF.textFn([] { return tr("HF: Cramping-free", "HF: f\304\203r\304\203 cramping"); }); bbHF.accent(pal().green); bbHF.onClick = [this] { ps.g.hf.toggle(); commit(); };
    bbBands.setButtonText(tr("All bands", "Toate benzile")); bbBands.onClick = [this] { showPop(4, bbBands); };
    bbInst.dot([] { return pal().green; }); bbInst.textFn([this] { return proc.getInstanceDisplayName(); }); bbInst.onClick = [this] { toggleInstOverlay(); };
    bbAn.leading(tr("Analyzer", "Analizor")); bbAn.textFn([this] { return analyzerLabel(); }); bbAn.onClick = [this] { showPop(1, bbAn); };
    bbGd.setButtonText(tr("Global Dynamics", "Dinamic\304\203 global\304\203")); bbGd.accentFn([this] { return (ps.g.gTransOn.getBool() || ps.g.gTonalOn.getBool()) ? pal().coral : pal().text2; }); bbGd.onClick = [this] { showPop(2, bbGd); };
    bbTrack.setButtonText("Tracking Bypass"); bbTrack.accent(pal().coral); bbTrack.onClick = [] { auto& s = fidiu::GlobalTrackingBypassBus::state(); s.store(!s.load()); };
    bbOut.textFn([this] { return outLabel(); }); bbOut.trailing([this] { return fmtDb(ps.g.outGain.get()); }); bbOut.onClick = [this] { showPop(3, bbOut); };
    bbSize.icon([](juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) { icons::expand(g, r, c); }); bbSize.onClick = [this] { showSizeMenu(); };
    for (auto* b : { &bbSrc, &bbHF, &bbBands, &bbInst, &bbAn, &bbGd, &bbTrack, &bbOut, &bbSize }) root->addAndMakeVisible(*b);

    layoutRoot(); panelPtr->rebind(); panelPtr->refresh();
}

// ------------------------------------------------------------------------------------------------ layout
void FidiuSplitEQAudioProcessorEditor::resized() {
    scale = (float) getWidth() / (float) kW;
    root->setBounds(0, 0, kW, kH); root->setTransform(juce::AffineTransform::scale(scale));
    saveSize(); layoutRoot();
    {   const juce::SpinLock::ScopedLockType sl(scene.lock); scene.rootScale = scale; scene.editorW = getWidth(); scene.editorH = getHeight(); }
}
void FidiuSplitEQAudioProcessorEditor::saveSize() { proc.savedEditorWidth.store(getWidth()); proc.savedEditorHeight.store(getHeight()); proc.uiScale.store(scale); }

void FidiuSplitEQAudioProcessorEditor::layoutRoot() {
    if (!plot) return;
    plot->setBounds(0, kTop, kW - kRail, kH - kTop - kBottom);
    meters->setBounds(kW - kRail, kTop, kRail, kH - kTop - kBottom);
    layoutTopBottom(); layoutPanel();
    const auto pb = plot->getBounds();
    int x = pb.getX() + 14; const int y = pb.getY() + 6;
    for (auto* b : { &chT, &chN, &chGpu, &chMask }) { const int w = juce::jmax(60, b->idealWidth() + 6); b->setBounds(x, y, w, 24); x += w + 6; }
    const juce::String gt = glAttached && !gl->failed.load() ? "GPU" : "CPU"; chGpu.setButtonText(gt);
    bRange.setBounds(pb.getRight() - 64 - 80, y, 76, 24);
    bSketch.setBounds(pb.getRight() - 64 - 80 - 34, y, 28, 24); bPiano.setBounds(pb.getRight() - 64 - 80 - 66, y, 28, 24);
    if (instOverlay) instOverlay->setBounds(pb.getX() + 14, pb.getBottom() - InstanceOverlay::kH - 12, pb.getWidth() - 28, InstanceOverlay::kH);
}

void FidiuSplitEQAudioProcessorEditor::layoutTopBottom() {
    int x = 190;   // brand occupies 0..190
    auto put = [&](juce::Component& c, int w) { c.setBounds(x, 12, w, 28); x += w + 6; };
    put(bUndo, 30); put(bRedo, 30); x += 4; put(bA, 30); put(bB, 30); put(bCopy, bCopy.idealWidth() + 8);
    const int pw = 460; int px = (kW - pw) / 2; pPrev.setBounds(px, 12, 28, 28); pName.setBounds(px + 32, 12, pw - 64, 28); pNext.setBounds(px + pw - 28, 12, 28, 28);
    int r = kW - 14; auto putR = [&](juce::Component& c, int w) { r -= w; c.setBounds(r, 12, w, 28); r -= 6; };
    putR(bHelp, bHelp.idealWidth() + 10); putR(bEN, 34); putR(bRO, 34); r -= 4; putR(bTheme, bTheme.idealWidth() + 8); putR(bDelta, bDelta.idealWidth() + 10); putR(bReset, bReset.idealWidth() + 10);
    int bx = 12; const int by = kH - kBottom + 6; auto put2 = [&](juce::Component& c, int w) { c.setBounds(bx, by, w, 30); bx += w + 4; };
    put2(bbSrc, bbSrc.idealWidth() + 8); put2(bbHF, bbHF.idealWidth() + 8); put2(bbBands, bbBands.idealWidth() + 8);
    int rx = kW - 12; auto put3 = [&](juce::Component& c, int w) { rx -= w; c.setBounds(rx, by, w, 30); rx -= 4; };
    put3(bbSize, 34); put3(bbOut, bbOut.idealWidth() + 14); put3(bbTrack, bbTrack.idealWidth() + 8); put3(bbGd, bbGd.idealWidth() + 8); put3(bbAn, bbAn.idealWidth() + 8);
    const int iw = bbInst.idealWidth() + 14; bbInst.setBounds((kW - iw) / 2, by, iw, 30);
}

void FidiuSplitEQAudioProcessorEditor::layoutPanel() {
    if (!panel || !plot) return;
    const int h = panel->wantedHeight(), w = BandPanel::kW; const auto pb = plot->getBounds();
    const float cx = (float) pb.getX() + plot->xCentre(plot->sel);
    int x = juce::jlimit(pb.getX() + 8, pb.getRight() - 64 - w, (int) cx - w / 2);
    const int y = pb.getBottom() - h - 34 - (prefs().piano ? (int) PlotComponent::kPianoH : 0);
    panel->setBounds(x, y, w, h); panel->setArrowX(juce::jlimit(24, w - 24, (int) cx - x));
}

// ------------------------------------------------------------------------------------------------ painting
void FidiuSplitEQAudioProcessorEditor::paint(juce::Graphics& g) { if (!glAttached || gl->failed.load()) g.fillAll(pal().page); }

void FidiuSplitEQAudioProcessorEditor::paintRoot(juce::Graphics& g) {
    const auto& p = pal();
    if (!glAttached || gl->failed.load()) g.fillAll(p.page);
    // top bar
    juce::ColourGradient tg(p.panel2, 0, 0, p.panel, 0, (float) kTop, false); g.setGradientFill(tg); g.fillRect(0, 0, kW, kTop);
    g.setColour(p.line); g.fillRect(0, kTop - 1, kW, 1);
    g.setColour(p.panel); g.fillRect(0, kH - kBottom, kW, kBottom); g.setColour(p.line); g.fillRect(0, kH - kBottom, kW, 1);
    // brand: split logo + "Split EQ" + "by Fidiu Audio" + version
    drawSplitLogo(g, { 14.0f, 9.0f, 34.0f, 34.0f });
    g.setColour(p.text); g.setFont(uiBold(15.5f)); g.drawText("Split EQ", 56, 8, 92, 20, juce::Justification::centredLeft);
    g.setColour(p.text3); g.setFont(uiSemi(9.5f)); g.drawText("by Fidiu Audio", 56, 27, 100, 14, juce::Justification::centredLeft);
    { const auto vb = juce::Rectangle<float>(142.0f, 11.0f, 44.0f, 17.0f); g.setColour(p.amber.withAlpha(0.14f)); g.fillRoundedRectangle(vb, 8.5f); g.setColour(p.amber); g.setFont(mono(9.5f)); g.drawText("V2.0.4", vb, juce::Justification::centred); }
    // A/B highlight handled by the buttons; hint line over the plot
    if (plot) {
        const auto pb = plot->getBounds(); g.setColour(p.text3); g.setFont(ui(11.0f));
        g.drawText(hintText, pb.getX() + 14, pb.getBottom() - 22, pb.getWidth() - 100, 16, juce::Justification::centredLeft, true);
    }
    if (juce::Time::getMillisecondCounterHiRes() < toastUntil) {
        const float w = uiSemi(12.0f).getStringWidthFloat(toastText) + 28; auto r = juce::Rectangle<float>(((float) kW - w) / 2, (float) kTop + 10, w, 28);
        g.setColour(p.panel2.withAlpha(0.96f)); g.fillRoundedRectangle(r, 14.0f); g.setColour(p.line2); g.drawRoundedRectangle(r, 14.0f, 1.0f); g.setColour(p.text); g.setFont(uiSemi(12.0f)); g.drawText(toastText, r, juce::Justification::centred);
    }
}

// ------------------------------------------------------------------------------------------------ timer
void FidiuSplitEQAudioProcessorEditor::timerCallback() {
    if (!plot) return;
    // GPU health: if the renderer never produced a frame, fall back to CPU painting.
    if (glContext.isAttached()) {
        const double now = juce::Time::getMillisecondCounterHiRes(); const double last = gl->lastFrameMs.load();
        if (gl->failed.load() || (last <= 0.0 && now - glAttachedAt > 2500.0)) { glContext.detach(); glAttached = false; gl->failed.store(true); }
    }
    plot->glActive.store(glAttached && !gl->failed.load());
    analyzer.setActive(prefs().anPre || prefs().anPost || prefs().anSC); analyzer.setFrozen(prefs().freeze);

    proc.pushAnalyzeSpectrumFromUI();
    if (proc.smartAnalyze.consumeAutoReadyTrigger()) { proc.applySmartAnalyzeNow(true); commit(); panelPtr->rebind(); }
    plot->tick(); meters->tick();
    static int n = 0; if ((++n & 3) == 0) {
        panelPtr->refresh(); chT.setOn(prefs().showT); chN.setOn(prefs().showN); chMask.setOn(ps.g.maskingOn.getBool()); chGpu.setOn(plot->glActive.load()); chGpu.setButtonText(plot->glActive.load() ? "GPU" : "CPU");
        bSketch.setOn(plot->sketchOn()); bPiano.setOn(prefs().piano); bA.setOn(proc.getActiveABSlot() == 0); bB.setOn(proc.getActiveABSlot() == 1);
        bDelta.setOn(ps.g.delta.getBool()); bbHF.setOn(ps.g.hf.getBool()); bbTrack.setOn(fidiu::GlobalTrackingBypassBus::state().load()); bbTrack.setWarn(bbTrack.isOn());
        bRO.setOn(prefs().ro); bEN.setOn(!prefs().ro); bbSrc.repaint(); bbAn.repaint(); bbGd.repaint(); bbOut.repaint(); bbInst.repaint(); pName.repaint(); bRange.repaint();
        layoutPanel(); if (instOverlay) instOverlay->refresh();
        if (auto* s = dynamic_cast<SourcePop*>(pop.get())) s->refresh(); else if (auto* a = dynamic_cast<AnalyzerPop*>(pop.get())) a->refresh(); else if (auto* gd = dynamic_cast<GlobalDynPop*>(pop.get())) gd->refresh();
        else if (auto* o = dynamic_cast<OutputPop*>(pop.get())) o->refresh(); else if (auto* ov = dynamic_cast<OverviewPop*>(pop.get())) ov->refresh(); else if (auto* st = dynamic_cast<StereoPop*>(pop.get())) st->refresh();
    }
    if (toastUntil > 0 && juce::Time::getMillisecondCounterHiRes() > toastUntil) { toastUntil = 0; repaint(); }
    if (proc.uiTheme.load() != themeShown) { themeShown = proc.uiTheme.load(); }
}

// ------------------------------------------------------------------------------------------------ popovers
void FidiuSplitEQAudioProcessorEditor::closePop() { popShadow.reset(); pop.reset(); popAnchor = nullptr; popKind = -1; }

void FidiuSplitEQAudioProcessorEditor::showPop(int kind, juce::Component& anchor) {
    if (popKind == kind) { closePop(); return; }
    closePop(); auto c = ctx(); int w = 0, h = 0; std::unique_ptr<juce::Component> p;
    switch (kind) {
        case 0: { auto s = std::make_unique<SourcePop>(c); w = SourcePop::kW; h = SourcePop::kH; s->refresh(); p = std::move(s); break; }
        case 1: { auto a = std::make_unique<AnalyzerPop>(c, [this] { repaint(); }, [this](bool f) { prefs().freeze = f; analyzer.setFrozen(f); }); w = AnalyzerPop::kW; h = AnalyzerPop::kH; a->refresh(); p = std::move(a); break; }
        case 2: { auto g = std::make_unique<GlobalDynPop>(c); w = GlobalDynPop::kW; h = GlobalDynPop::kH; g->refresh(); p = std::move(g); break; }
        case 3: { auto o = std::make_unique<OutputPop>(c); w = OutputPop::kW; h = OutputPop::kH; o->refresh(); p = std::move(o); break; }
        case 4: { auto o = std::make_unique<OverviewPop>(c, *plot); w = OverviewPop::kW; h = OverviewPop::kH; p = std::move(o); break; }
        case 5: { auto hp = std::make_unique<HelpPop>(); w = HelpPop::kW; h = HelpPop::kH; p = std::move(hp); break; }
        case 6: { auto s = std::make_unique<StereoPop>(c, panelPtr->stereoCh); auto* sp = s.get(); w = StereoPop::kW; s->refresh(); h = s->wantedHeight(); sp->onSizeChange = [this, sp] { if (popKind == 6) { auto b = sp->getBounds(); sp->setBounds(b.withHeight(sp->wantedHeight()).withY(b.getBottom() - sp->wantedHeight())); } }; p = std::move(s); break; }
        case 7: { auto pb = std::make_unique<PresetBrowser>(proc); pb->onPicked = [this] { if (panelPtr) panelPtr->rebind(); closePop(); commit(); }; w = PresetBrowser::kW; h = PresetBrowser::kH; p = std::move(pb); break; }
        default: return;
    }
    const auto ab = root->getLocalArea(&anchor, anchor.getLocalBounds());
    int x = juce::jlimit(10, kW - w - 10, ab.getCentreX() - w / 2), y;
    if (ab.getY() > kH / 2) y = ab.getY() - h - 8; else y = ab.getBottom() + 8;
    if (kind == 5) x = kW - w - 14;
    y = juce::jlimit(kTop + 4, kH - kBottom - h - 4, y);
    p->setBounds(x, y, w, h); root->addAndMakeVisible(*p); p->toFront(false);
    popShadow = std::make_unique<juce::DropShadower>(juce::DropShadow(juce::Colours::black.withAlpha(0.5f), 20, { 0, 6 })); popShadow->setOwner(p.get());
    pop = std::move(p); popAnchor = &anchor; popKind = kind;
}

void FidiuSplitEQAudioProcessorEditor::mouseDown(const juce::MouseEvent& e) {
    if (!pop) return; auto* c = e.eventComponent;
    if (c == pop.get() || pop->isParentOf(c) || c == popAnchor || (popAnchor && popAnchor->isParentOf(c))) return;
    closePop();
}

void FidiuSplitEQAudioProcessorEditor::toggleInstOverlay() {
    if (instOverlay) { instOverlay.reset(); return; }
    instOverlay = std::make_unique<InstanceOverlay>(proc); instOverlay->onClose = [this] { juce::MessageManager::callAsync([this] { instOverlay.reset(); }); };
    root->addAndMakeVisible(*instOverlay); instOverlay->refresh(); layoutRoot();
}

void FidiuSplitEQAudioProcessorEditor::presetStep(int d) {
    const int n = proc.getNumPrograms(); if (n <= 0) return; proc.setCurrentProgram((proc.getCurrentProgram() + d + n) % n); if (panelPtr) panelPtr->rebind(); commit();
}

void FidiuSplitEQAudioProcessorEditor::showThemeMenu() {
    juce::PopupMenu m; const int cur = proc.uiTheme.load();
    for (int i = 0; i < kNumThemes; ++i) m.addItem(themeName(i), true, i == cur, [this, i] { proc.uiTheme.store(i); proc.saveUserPreferences(); rebuildLater(); });
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&bTheme));
}

void FidiuSplitEQAudioProcessorEditor::showSizeMenu() {
    juce::PopupMenu m; for (int pct : { 60, 75, 90, 100, 125, 150, 175 }) m.addItem(juce::String(pct) + " %", true, std::abs(scale * 100.0f - (float) pct) < 2.0f, [this, pct] { setSize(kW * pct / 100, kH * pct / 100); });
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&bbSize));
}
