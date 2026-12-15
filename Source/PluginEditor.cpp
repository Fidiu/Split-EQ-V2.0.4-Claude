#include "PluginEditor.h"
#include "Diagnostics.h"

using namespace fidiu::ui;

// ------------------------------------------------------------------------------------------------ meters
void FidiuSplitEQAudioProcessorEditor::Meters::tick() {
    const float in[4] = { p.meterInL.load(std::memory_order_relaxed), p.meterInR.load(std::memory_order_relaxed), p.meterOutL.load(std::memory_order_relaxed), p.meterOutR.load(std::memory_order_relaxed) };
    const double now = juce::Time::getMillisecondCounterHiRes();
    for (int i = 0; i < 4; ++i) {
        const float db = juce::Decibels::gainToDecibels(in[i], -130.0f);
        const float dt = (float) juce::jlimit(0.0, 100.0, now - lastTick) * 0.001f;   // time-based ballistics, independent of the timer rate
        v[i] = db > v[i] ? db : juce::jmax(db, v[i] - 20.0f * dt);   // instant attack, linear 20 dB/s release (the reference)
        if (db >= hold[i]) { hold[i] = db; t[i] = now; }
        else if (now - t[i] > 1800.0) hold[i] = juce::jmax(v[i], hold[i] - 20.0f * dt);          // peak hold frozen 1.8 s, then 20 dB/s
    }
    lastTick = now;
    if (++div >= every) { div = 0; repaint(); }
}
void FidiuSplitEQAudioProcessorEditor::Meters::paint(juce::Graphics& g) {
    fidiu::ui::pp::Scope _pp(fidiu::ui::pp::Meters);
    // same dB axis as the analyzer (0 dB at 2% .. -120 dB at 93.6% of the plot area, like the reference)
    // Same mapping as PlotComponent::yS (0 dB at 2%, 0.916 of the height per 120 dB) but the bars run on to the very bottom of the plot area
    // (~ -128 dB, a hair below -120 and the -130 floor), i.e. just above the bottom bar with the resize button.
    const auto& pl = pal(); const float w = (float) getWidth();
    auto yOf = [&](float db) { return mapY + PlotComponent::specAxisOffset(mapH, db); };   // the SAME pixel axis as the grey analyzer scale (0 dB lower than the top: room for the value above)
    const float top = yOf(0.0f), bot = yOf(-200.0f);
    // 0 .. -120 dB: exactly the analyzer axis; -120 .. -130 dB: the last stretch down to the bottom of the column
    for (int i = 0; i < 4; ++i) {
        const bool outM = i >= 2; const float bw = 6.0f; const float x = 5.0f + (float) i * 7.0f + (outM ? 6.0f : 0.0f); /* 2+2 equal bars, full analyzer height */ auto tr = juce::Rectangle<float>(x, top, bw, bot - top);
        g.setColour(juce::Colours::black.withAlpha(pl.light ? 0.08f : 0.35f)); g.fillRoundedRectangle(tr, 2.0f);
        const float y = yOf(v[i]); juce::ColourGradient gr(pl.coral, 0, yOf(0.0f), pl.green, 0, yOf(-30.0f), false); gr.addColour(0.35, pl.amber);
        g.setGradientFill(gr); g.fillRoundedRectangle(juce::Rectangle<float>(x, y, bw, bot - y), 2.0f);
        g.setColour(pl.text); g.fillRect(x, yOf(hold[i]), bw, 1.5f);
    }
    // peak value: its own row ABOVE the bars (the hold marks sit on the 0 dB line and never touch it), a little larger
    const float pk = juce::jmax(hold[2], hold[3]); g.setFont(mono(11.5f)); g.setColour(pk > -0.1f ? pl.coral : pl.text);
    g.drawText(pk <= -100.0f ? "-INF" : juce::String(pk, 1), 0, (int) mapY + 3, (int) w, 15, juce::Justification::centred);
}

// ------------------------------------------------------------------------------------------------ ctor / dtor
FidiuSplitEQAudioProcessorEditor::FidiuSplitEQAudioProcessorEditor(FidiuSplitEQAudioProcessor& p)
    : juce::AudioProcessorEditor(&p), proc(p), ps(p.apvts), analyzer(p)
{
    setOpaque(false);
    setLookAndFeel(&laf);   // menus are children of the editor (not of root): they take their look from here
    getProperties().set("fidiuMenuHost", true);   // menus are parented to the editor (the GL-attached component), see fidiu::ui::menuParentFor()
    setCurrentTheme(fidiu::ui::sanitizeThemeIndex(proc.uiTheme.load()));
    (void) prefs();
    analyzer.start();
    gl = std::make_unique<SpectrumGL>(scene, glContext);

    root = std::make_unique<Root>(*this); addAndMakeVisible(*root); root->addMouseListener(this, true);
    build();
    tipWin = std::make_unique<juce::TooltipWindow>(this, 650); tipWin->setLookAndFeel(&laf);
    pushHistory();

    scale = computeScale();
    constrainer.setMinimumSize((int) std::ceil((float) kMinW * scale), (int) std::ceil((float) kMinH * scale)); constrainer.setMaximumSize(5120, 2880);   // free resize (no aspect lock): only the graph area grows, the chrome keeps its pixel size
    setConstrainer(&constrainer); setResizable(true, true);
    int w = proc.savedEditorWidth.load(), h = proc.savedEditorHeight.load();
    if (w < (int) std::ceil((float) kMinW * scale) || w > 5120 || h < (int) std::ceil((float) kMinH * scale) || h > 2880) { w = (int) std::lround((float) kW * scale); h = (int) std::lround((float) kH * scale); }
    {   const auto* pd = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();   // never open larger than the screen (monitor or Windows scaling changed)
        if (pd != nullptr) { w = juce::jmax((int) std::ceil((float) kMinW * scale), juce::jmin(w, pd->userArea.getWidth())); h = juce::jmax((int) std::ceil((float) kMinH * scale), juce::jmin(h, pd->userArea.getHeight())); } }
    setSize(w, h);

    updateGl();
    startTimerHz(60);
}

FidiuSplitEQAudioProcessorEditor::~FidiuSplitEQAudioProcessorEditor() {
    isShuttingDown.store(true, std::memory_order_release);             // 1st instruction: timers, GL callbacks and deferred lambdas bail out from now on
    if (gl) gl->shuttingDown.store(true, std::memory_order_release);   // renderOpenGL() returns before touching any shared state
    if (plot) plot->isShuttingDown.store(true, std::memory_order_release);
    stopTimer(); building = true;                   // no more timer ticks; every deferred callback checks `building` / a SafePointer
    if (tipWin) { tipWin->setLookAndFeel(nullptr); tipWin.reset(); }   // TooltipWindow gone before any component it could point at
    analyzer.requestStop();                         // non-blocking: signals the thread and wakes it from its wait()
    if (panel) panel->setVisible(false);            // floating windows go at once, no fade-out
    if (bubble) { bubble->setVisible(false); bubble->wantShown = false; }
    panelFx.detach(); popFx.detach(); popOutFx.detach();   // stop the fade timers (they only hold SafePointers anyway)
    juce::PopupMenu::dismissAllActiveMenus();      // menu item callbacks must not fire into a half-destroyed editor
    closePop(false); instOverlay.reset();           // popovers / menus close at once, without fade-out
    detachGl();                                     // stops the render thread before any component it could read is destroyed
    analyzer.setActive(false);
    panelPtr = nullptr; bubble.reset(); panel.reset(); plot.reset(); meters.reset();
    if (root) { root->setLookAndFeel(nullptr); root->removeAllChildren(); }
    setLookAndFeel(nullptr);
    root.reset();
}

// OpenGL lifecycle. The context is never attached from the constructor: the editor must be showing, own a native peer and have a size
// (hosts create the window first and show it later; attaching earlier is what crashes some hosts). It is detached whenever the window is
// hidden / loses its peer, health-checked, and protected by a crash sentinel (see GlGuard in UiPrefs.h).
void FidiuSplitEQAudioProcessorEditor::updateGl() {
    static bool sentinelChecked = false;
    if (!sentinelChecked) {
        sentinelChecked = true;
        if (prefs().gpu && GlGuard::crashedLastTime()) { prefs().gpu = false; prefs().save(); GlGuard::disarm(); toast(tr("GPU rendering was switched off after a previous crash - Analyzer > Render to retry", "Randarea GPU a fost oprit\304\203 dup\304\203 un crash anterior - Analizor > Randare ca s\304\203 re\303\256ncerci")); }
    }
    const bool wasWanted = glWanted;
    glWanted = prefs().gpu;
    if (glWanted) { glGaveUp = false; gl->failed.store(false); }
    if (glWanted && !wasWanted && glContext.isAttached()) { glFrameReady = false; glFirstFrameAt = 0.0; }   // CPU -> GPU from the button: the CPU keeps painting until the GL scene has really been drawn (~50 ms)
    // GPU <-> CPU from the buttons keeps an attached context alive and only switches what is drawn (sceneOn + the painting flags): attaching / detaching the context re-creates the native
    // window layer, which made the whole editor flicker and swallowed the next click (menus closed by detachGl()). It is still detached when the window hides, loses focus or is resized.
    gl->sceneOn.store(glWanted, std::memory_order_release);
    if (plot) plot->glActive.store(glScene());
    repaint();
    if (!glWanted && wasWanted) if (auto* pe = getPeer()) pe->performAnyPendingRepaintsNow();   // GPU -> CPU: the CPU frame is painted right now, no empty frame in between
}

namespace { std::atomic<int> sGlOwners { 0 }; }   // trivially destructible: safe at DLL unload

// JUCE 8 has no JUCE_DIRECT2D switch: Component::createNewPeer() builds every Windows peer with rendering engine 1 (Direct2D / DXGI swap chain). Next to another plug-in's
// GPU context in the same host process (the reference plugin in FL Studio) that DXGI path crashed inside dxgi.dll even in CPU mode, so the peer is switched to engine 0
// (the classic GDI software renderer, no DXGI) as soon as it exists, and again whenever the peer is re-created.
void FidiuSplitEQAudioProcessorEditor::forceSoftwareRenderer() {
    if (auto* pe = getPeer()) if (pe->getCurrentRenderingEngine() != 0) pe->setCurrentRenderingEngine(0);
}

void FidiuSplitEQAudioProcessorEditor::attachGl() {
    if (glContext.isAttached() || building || isShuttingDown.load(std::memory_order_acquire)) return;
    // Only ONE OpenGL context per plugin DLL at a time: a second editor (floating peer window) renders on the CPU, which keeps the
    // number of GL contexts living in the host process (next to the reference plugin's, the DAW's own...) to the strict minimum.
    if (sGlOwners.load() > 0) return;
    sGlOwners.fetch_add(1); glToken = true;
    GlGuard::arm();
    gl->lastFrameMs.store(0.0);
    glContext.setRenderer(this); glContext.setComponentPaintingEnabled(true); glContext.setContinuousRepainting(false);   // frames are requested by timerCallback (60 Hz, only while showing): no free-running render loop competing for the WGL driver with other plug-ins' contexts
    glContext.setMultisamplingEnabled(false); glContext.setSwapInterval(1);
    glContext.attachTo(*this);
    glAttachedAt = juce::Time::getMillisecondCounterHiRes(); glHealthySince = 0.0; glAttached = glContext.isAttached(); glFrameReady = false; glFirstFrameAt = 0.0;
}

void FidiuSplitEQAudioProcessorEditor::detachGl() {
    gl->visible.store(false, std::memory_order_release);
    if (glContext.isAttached()) {
        juce::PopupMenu::dismissAllActiveMenus();             // no menu is left painting into the GL frame
        glContext.setContinuousRepainting(false);
        glContext.setComponentPaintingEnabled(false);         // components go back to the normal (CPU) peer painting before the context disappears
        glContext.detach();
    }
    glContext.setRenderer(nullptr);                  // only legal (and safe) once the render thread has stopped, i.e. AFTER detach()
    glAttached = false; glHealthySince = 0.0; glFrameReady = false; glFirstFrameAt = 0.0;
    if (glToken) { glToken = false; sGlOwners.fetch_sub(1); }
    GlGuard::disarm();                               // a clean detach means the session did not crash
    if (plot) plot->glActive.store(false);
    if (! building) {
        repaint();
        // GPU -> CPU: the CPU frame is painted right now (not on the next message-loop turn), so the window is never left without content after the context is gone
        if (! isShuttingDown.load(std::memory_order_acquire)) if (auto* pe = getPeer()) pe->performAnyPendingRepaintsNow();
    }
}

void FidiuSplitEQAudioProcessorEditor::serviceGl(double now) {
    forceSoftwareRenderer();   // cheap (one virtual call): also covers a peer re-created by the host
    const bool ready = isShowing() && getPeer() != nullptr && getWidth() > 0 && getHeight() > 0;
    gl->visible.store(ready && !isShuttingDown.load(std::memory_order_acquire), std::memory_order_release);
    if (!ready) { showSince = 0.0; if (glContext.isAttached()) detachGl(); return; }
    if (showSince <= 0.0) showSince = now;
    if (glWanted && !glGaveUp && !glSuspended && !glContext.isAttached() && now - showSince > 450.0 && now > resizeUntilMs.load(std::memory_order_relaxed)) attachGl();
    if (glContext.isAttached() && glWanted) {
        const double last = gl->lastFrameMs.load();
        if (gl->failed.load() || (last <= 0.0 && now - glAttachedAt > 2500.0)) { glGaveUp = true; detachGl(); gl->failed.store(true); }
        else if (last > 0.0) { if (glFirstFrameAt <= 0.0) glFirstFrameAt = now; if (!glFrameReady && now - glFirstFrameAt >= 50.0) { glFrameReady = true; repaint(); } if (glHealthySince <= 0.0) glHealthySince = now; if (now - glHealthySince > 6000.0) GlGuard::disarm(); }
    }
    glAttached = glContext.isAttached();
}

// ------------------------------------------------------------------------------------------------ helpers
fidiu::ui::Ctx FidiuSplitEQAudioProcessorEditor::ctx() {
    return { proc, ps, [this] { commit(); }, [this] { return plot ? plot->sel : 0; }, [this](const juce::String& s) { toast(s); } };
}
void FidiuSplitEQAudioProcessorEditor::commit() {
    if (building || inCommit) return;
    const juce::ScopedValueSetter<bool> guard(inCommit, true);
    if (!restoring) pushHistory();
    if (panelPtr) panelPtr->refresh();
    repaint();
}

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
    juce::String s;
    if (auto* c = dynamic_cast<juce::AudioParameterChoice*>(ps.g.sourceType.p)) { const int i = ps.g.sourceType.getInt(); if (i >= 0 && i < c->choices.size()) s = c->choices[i]; }
    // after a Smart Analyze that is still applied (Undo available) the detected profile follows the source name
    if (proc.canUndoSmartAnalyze() && proc.getLastAnalyzeSolution().valid) s += juce::String::fromUTF8(" \302\267 ") + juce::String::fromUTF8(fidiu::getAnalyzeProfileName(proc.getLastAnalyzeSolution().appliedProfile, prefs().ro));
    return s;
}
juce::String FidiuSplitEQAudioProcessorEditor::analyzerLabel() const {
    auto& pr = prefs(); juce::String s;   // active sources joined like the reference: Pre+Post+SC
    if (pr.anPre) s << "Pre"; if (pr.anPost) s << (s.isEmpty() ? "" : "+") << "Post"; if (pr.anSC) s << (s.isEmpty() ? "" : "+") << "SC";
    return s.isEmpty() ? tr("Off", "Oprit") : s;
}
juce::String FidiuSplitEQAudioProcessorEditor::outLabel() const {   // "Listen" button: what you hear now (+ Delta when it is on)
    const int a = ps.g.audition.getInt();
    const juce::String mix = a == 1 ? juce::String::fromUTF8(FIDIU_GLYPH_T " Transient") : a == 2 ? juce::String::fromUTF8(FIDIU_GLYPH_N " Tonal") : juce::String("Split Mix");
    return tr("Listen", "Ascultare") + juce::String::fromUTF8(" \302\267 ") + mix + (ps.g.delta.getBool() ? juce::String::fromUTF8(" \302\267 Delta") : juce::String());
}

// ------------------------------------------------------------------------------------------------ build
void FidiuSplitEQAudioProcessorEditor::closeFloating() {
    juce::PopupMenu::dismissAllActiveMenus();
    if (popKind != 1) closePop();   // the Analyzer window stays open (it closes only with its own button)
    instOverlay.reset();
    if (plot) { plot->deselect(); plot->bubbleShown = false; plot->bubbleZone = {}; }
    if (panel && panel->isVisible() && !panelFx.isClosing()) panelFx.hide();
    if (bubble) { bubble->cancelInteraction(); bubble->band = -1; bubble->wantShown = false; bubble->setAlpha(0.0f); bubble->setVisible(false); }
    bubbleSeen = 0.0; bubbleBandShown = -1;
}

void FidiuSplitEQAudioProcessorEditor::rebuildLater() {
    juce::Component::SafePointer<FidiuSplitEQAudioProcessorEditor> sp(this);
    juce::MessageManager::callAsync([sp] {
        if (sp == nullptr || sp->building) return;
        // the band panel (language / theme change) is rebuilt in exactly the state it was in: selected band, Details / Settings, stream, and no fade-in again
        struct Keep { bool valid = false, dyn = false, sc = false; int sel = 0, dynCh = 1; uint32_t multi = 0; fidiu::ui::FadeSlide::State fx; } k;
        if (sp->plot && sp->panelPtr) { k.valid = true; k.sel = sp->plot->sel; k.multi = sp->plot->multi; k.dyn = sp->panelPtr->dynOpen; k.sc = sp->panelPtr->scOpen; k.dynCh = sp->panelPtr->dynCh; k.fx = sp->panelFx.getState(); }
        const bool keepAna = sp->popKind == 1;
        sp->closePop(false); sp->instOverlay.reset(); sp->build();
        if (k.valid && k.multi != 0 && sp->plot && sp->panelPtr) {
            sp->panelPtr->dynCh = k.dynCh; sp->panelPtr->setScOpen(k.sc); sp->panelPtr->setDynOpen(k.dyn);
            if (!k.fx.closing) { k.fx.hasPos = false; sp->panelFx.setState(k.fx); }
            sp->resized(); sp->plot->restoreSelection(k.sel, k.multi);
        } else sp->resized();
        if (keepAna) sp->showPop(1, sp->bbAn);   // language / theme change: the Analyzer window comes back
        sp->repaint();
    });
}

void FidiuSplitEQAudioProcessorEditor::build() {
    const juce::ScopedValueSetter<bool> buildGuard(building, true);   // timers / commits / deferred callbacks are inert while components are replaced
    closePop(false); panelFx.detach(); panelPtr = nullptr; instOverlay.reset(); bubble.reset(); panel.reset(); plot.reset(); meters.reset(); root->removeAllChildren();
    setCurrentTheme(fidiu::ui::sanitizeThemeIndex(proc.uiTheme.load()));
    laf.refreshColours(); root->setLookAndFeel(&laf);

    PlotHost host;
    host.selectionChanged = [this] { if (panelPtr) { panelPtr->rebind(); panelPtr->refresh(); } layoutPanel(); repaint(); };
    host.commit = [this] { commit(); };
    host.openDynamics = [this] { if (panelPtr) { panelPtr->setDynOpen(true); panelPtr->rebind(); } };
    host.panelNeedsLayout = [this] { layoutPanel(); };
    host.toast = [this](const juce::String& s) { toast(s); };
    host.hint = [this](const juce::String& s) { hintText = s; repaint(); };
    host.dynCh = [this] { return panelPtr ? panelPtr->dynCh : 1; };
    host.setDynCh = [this](int c) {
        if (panelPtr) panelPtr->setStream(c);
        if (panelPtr && plot && (c == 0 || c == 1) && plot->sel >= 0 && plot->sel < fidiu::kNumBands && !ps.b[(size_t) plot->sel].link.getBool()) panelPtr->stereoCh = c;   // Unlink: the Stereo window follows the clicked node's stream
    };
    plot = std::make_unique<PlotComponent>(proc, ps, analyzer, scene, host);
    plot->setThemeIndex(fidiu::ui::sanitizeThemeIndex(proc.uiTheme.load()));
    root->addAndMakeVisible(*plot);
    hintText = plot->hintText(0);

    BandPanel::Hooks hk; hk.commit = [this] { commit(); };
    hk.toggleStereoPop = [this](juce::Component& a) { showPop(6, a); };
    panel = std::make_unique<BandPanel>(proc, ps, *plot, hk); panelPtr = panel.get();
    panel->onLayoutChange = [this] { layoutPanel(); };
    host.panelScreenArea = [this] { return (panel && panel->isVisible() && !panelFx.isClosing()) ? panel->getScreenBounds().reduced(BandPanel::kPad, 0).withTrimmedTop(BandPanel::kShapeTop) : juce::Rectangle<int>(); };
    root->addAndMakeVisible(*panel);
    panel->setVisible(false); panelFx.attach(panel.get());   // layoutPanel() fades it in when a band is selected
    panelFx.onTick = [this] { if (panel) panel->setArrowX(juce::jlimit(24, panel->wantedWidth() - 24, (int) panelCx - panel->getX())); };
    popFx.onTick = [this] { if (root) root->repaint(); }; popOutFx.onTick = popFx.onTick;
    popOutFx.onHidden = [this] { popOutFx.detach(); popOut.reset(); popOutKind = -1; if (root) root->repaint(); };
    bubble = std::make_unique<NodeBubble>(ps, *plot); bubble->onCommit = [this] { commit(); }; root->addAndMakeVisible(*bubble); bubbleSeen = 0;
    meters = std::make_unique<Meters>(proc); root->addAndMakeVisible(*meters);

    // chips over the plot
    chT.setButtonText(tr("Transient", "Transient")); chT.accent(transColour(pal())); chT.dot([] { return transColour(pal()); }); chT.diamondDot();
    chN.setButtonText(tr("Tonal", "Tonal")); chN.accent(tonalColour(pal())); chN.dot([] { return tonalColour(pal()); });
    chMask.setButtonText(tr("Masking", "Mascare")); chMask.accent(pal().violet);
    chT.onClick = [this] { prefs().showT = !prefs().showT; prefs().save(); }; chN.onClick = [this] { prefs().showN = !prefs().showN; prefs().save(); };
    chMask.textFn([this] { auto id = proc.getSelectedMaskingPeerId(); auto n = id ? fidiu::InstanceRegistry::getInstance().getDisplayNameForId(id) : juce::String(); return (ps.g.maskingOn.getBool() && n.isNotEmpty()) ? tr("Masking", "Mascare") + "  vs " + n : tr("Masking", "Mascare"); }); chMask.onClick = [this] {
        if (ps.g.maskingOn.getBool()) { ps.g.maskingOn.commitBool(false); commit(); return; }
        if (proc.getSelectedMaskingPeerId() != 0) { ps.g.maskingOn.commitBool(true); prefs().anSC = true; prefs().save(); commit(); return; }
        if (! instOverlay) toggleInstOverlay();
        toast(tr("Pick the instance to compare against", "Alege instan\310\233a cu care compari")); };
    chMask.hostParam([this] { return ps.g.maskingOn; });
    chSolo.setVisible(false);
    chSolo.onClick = [this] {
        bool any = false; for (auto& x : ps.b) if (x.soloT.getBool() || x.soloN.getBool()) any = true;
        if (any) { for (auto& x : ps.b) { x.soloT.commitBool(false); x.soloN.commitBool(false); } }   // 1st click: the band solos go; the audition (if any) stays and goes on the 2nd click
        else ps.g.audition.commit(0.0f);
        commit(); updateSoloChip(); };
    chSolo.setTooltip(tr("Solo / audition override. Click = clear every band solo; click again = back to Split Mix. Ctrl+click on a band's solo adds it to the set.", "Override solo / audi\310\233ie. Click = opre\310\231te toate solo-urile de band\304\203; click din nou = revii la Split Mix. Ctrl+click pe solo-ul unei benzi \303\256l adaug\304\203 la set."));
    static const int rangeModes[5] = { 0, 1, 2, 3, 4 }; juce::ignoreUnused(rangeModes);
    bRange.fgColour([] { return pal().amber; }); bRange.textFn([this] { static const char* n[5] = { "Auto", "3 dB", "6 dB", "12 dB", "30 dB" }; static const float pr[5] = { 0, 3, 6, 12, 30 }; const int m = prefs().rangeMode;
        const int cur = plot ? (int) std::lround(plot->currentRange()) : 0;   // effective range: shows the real scale while it is auto-expanded (e.g. "30 dB" when a band went past +12)
        if (m == 0) return cur > 0 ? juce::String("Auto ") + juce::String(cur) : juce::String("Auto");
        return cur > (int) pr[m] ? juce::String(cur) + " dB" : juce::String(n[m]); });
    bRange.onClick = [this] { juce::PopupMenu m; static const char* n[5] = { "Auto", "3 dB", "6 dB", "12 dB", "30 dB" };
        for (int i = 0; i < 5; ++i) m.addItem(n[i], true, prefs().rangeMode == i, [i] { prefs().rangeMode = i; prefs().save(); });
        m.addSeparator(); m.addItem(tr("Auto-Adjust Display Range", "Ajustare automat\304\203 a scalei"), true, prefs().autoRange, [] { prefs().autoRange = ! prefs().autoRange; prefs().save(); });
        fidiu::ui::showMenuIn(m, juce::PopupMenu::Options().withTargetComponent(&bRange)); };
    bSketch.icon([](juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) { icons::pencil(g, r, c); }); bSketch.onClick = [this] { if (plot) plot->setSketch(!plot->sketchOn()); };
    bPiano.icon([](juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) { icons::piano(g, r, c); }); bPiano.onClick = [this] { if (plot) { plot->togglePiano(); layoutRoot(); } };
    for (auto* b : { &chT, &chN, &chMask, &chSolo, &bRange, &bSketch, &bPiano }) root->addAndMakeVisible(*b);

    // top bar
    bUndo.icon([](juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) { icons::undo(g, r, c, false); }); bRedo.icon([](juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) { icons::undo(g, r, c, true); });
    bUndo.onClick = [this] { undoRedo(-1); }; bRedo.onClick = [this] { undoRedo(1); };
    bA.accent(pal().amber); bB.accent(pal().amber); bA.onClick = [this] { proc.switchABSlot(0); if (panelPtr) panelPtr->rebind(); }; bB.onClick = [this] { proc.switchABSlot(1); if (panelPtr) panelPtr->rebind(); };
    bCopy.setButtonText(tr("Copy", "Copiaz\304\203")); bCopy.onClick = [this] { proc.copyActiveSlotToOther(); toast(tr("Copied to the other slot", "Copiat \303\256n cel\304\203lalt slot")); };
    pPrev.icon([](juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) { juce::Path p; const float cx = r.getCentreX(), cy = r.getCentreY(); p.startNewSubPath(cx + 2.6f, cy - 7.0f); p.lineTo(cx - 2.6f, cy); p.lineTo(cx + 2.6f, cy + 7.0f); g.setColour(c); g.strokePath(p, juce::PathStrokeType(2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); });   // bigger arrow, the button keeps its size pPrev.onClick = [this] { presetStep(-1); };
    pNext.icon([](juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) { juce::Path p; const float cx = r.getCentreX(), cy = r.getCentreY(); p.startNewSubPath(cx - 2.6f, cy - 7.0f); p.lineTo(cx + 2.6f, cy); p.lineTo(cx - 2.6f, cy + 7.0f); g.setColour(c); g.strokePath(p, juce::PathStrokeType(2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); }); pNext.onClick = [this] { presetStep(1); };
    pName.textFn([this] { return proc.getFormattedPresetDisplayName(); }); pName.chevron(); pName.fontSize(14.0f);
    pName.onClick = [this] {   // the floating node bubble disappears at once and stays away while the preset menu / browser is open
        bubbleHide = true; if (bubble) { bubble->wantShown = false; bubble->setAlpha(0.0f); bubble->setVisible(false); } if (plot) { plot->bubbleShown = false; plot->bubbleZone = {}; }
        showPresetMenu(); };   // categories as submenus; "Browse / Search..." opens the full browser
    bReset.setButtonText(tr("Reset", "Reset")); bReset.accent(pal().amber); bReset.onClick = [this] { proc.resetToDefault(); closeFloating(); if (panelPtr) panelPtr->rebind(); commit(); };
    bDelta.setButtonText("Delta"); bDelta.accent(pal().amber); bDelta.icon([](juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) { icons::delta(g, r, c); }); bDelta.onClick = [this] { ps.g.delta.toggle(); };
    bTheme.chevron(); bTheme.textFn([this] { return juce::String(themeName(proc.uiTheme.load())); }); bTheme.onClick = [this] { showPop(9, bTheme); };
    bRO.onClick = [this] { if (!prefs().ro) { prefs().ro = true; prefs().save(); rebuildLater(); } }; bEN.onClick = [this] { if (prefs().ro) { prefs().ro = false; prefs().save(); rebuildLater(); } };
    bRO.accent(pal().amber); bEN.accent(pal().amber);
    bHelp.setButtonText(tr("Help", "Ajutor")); bHelp.onClick = [this] { showPop(5, bHelp); };
    bGear.icon([](juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) { icons::gear(g, r, c); });
    bGear.onClick = [this] {   // settings: theme + language, a menu in the same style as the preset menu
        juce::PopupMenu m; const int cur = fidiu::ui::sanitizeThemeIndex(proc.uiTheme.load());
        juce::Component::SafePointer<FidiuSplitEQAudioProcessorEditor> sp(this);
        m.addSectionHeader(tr("Theme", "Tem\304\203"));
        for (int i = 0; i < fidiu::ui::kNumThemes; ++i) m.addItem(fidiu::ui::themeName(i), true, i == cur, [sp, i] { if (sp == nullptr) return; sp->proc.uiTheme.store(i); sp->proc.saveUserPreferences(); sp->rebuildLater(); });
        m.addSeparator(); m.addSectionHeader(tr("Language", "Limb\304\203"));
        m.addItem("English", true, !prefs().ro, [sp] { if (sp == nullptr || !prefs().ro) return; prefs().ro = false; prefs().save(); sp->rebuildLater(); });
        m.addItem(juce::String::fromUTF8("Rom\xc3\xa2n\xc4\x83"), true, prefs().ro, [sp] { if (sp == nullptr || prefs().ro) return; prefs().ro = true; prefs().save(); sp->rebuildLater(); });
        m.addSeparator(); m.addSectionHeader(tr("Performance", "Performan\310\233\304\203"));
        m.addItem(tr("Reduced animations", "Anima\310\233ii reduse"), true, prefs().reducedAnim, [sp] { if (sp == nullptr) return; prefs().reducedAnim = !prefs().reducedAnim; prefs().save(); if (sp->plot) sp->plot->repaint(); sp->repaint(); });
        fidiu::ui::showMenuIn(m, juce::PopupMenu::Options().withTargetComponent(&bGear).withMinimumWidth(170)); };
    bGear.setTooltip(tr("Settings: colour theme, interface language and performance (reduced animations).", "Set\304\203ri: tema de culori, limba interfe\310\233ei \310\231i performan\310\233\304\203 (anima\310\233ii reduse)."));
    for (auto* b : { &bUndo, &bRedo, &bA, &bB, &bCopy, &pPrev, &pName, &pNext, &bDelta, &bHelp, &bGear }) b->ghostStyle();
    pName.ghostStyle(false);
    for (auto* b : { &bUndo, &bRedo, &bA, &bB, &bCopy, &pPrev, &pName, &pNext, &bDelta, &bTheme, &bHelp, &bGear }) root->addAndMakeVisible(*b);
    bTheme.setVisible(false);   // kept only as the anchor of the theme popover (Alt + wheel); Theme / Language live in the gear menu now

    // bottom bar
    bbSrc.leading(tr("Source", "Surs\304\203")); bbSrc.iconAfter([](juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) { icons::analyze(g, r, c); }); bbSrc.textFn([this] { return sourceLabel(); }); bbSrc.chevron(); bbSrc.onClick = [this] { showPop(0, bbSrc); };
    bbHF.textFn([this] { static const char* n[3] = { "Zero Latency", "Natural Phase", "Linear Phase" }; const int m = ps.g.phase.getInt(); juce::String t = n[juce::jlimit(0, 2, m)]; if (m == 2) t += "  " + juce::String(proc.kLinearPhaseLatency * 1000.0 / proc.getSampleRateSafe(), 0) + " ms"; return t; });
    bbHF.chevron(); bbHF.accent(pal().green);
    bbHF.onClick = [this] { juce::PopupMenu m; const int cur = ps.g.phase.getInt(); static const char* n[3] = { "Zero Latency", "Natural Phase", "Linear Phase" };
        static const char* d[3] = { "classic IIR, 0 samples", "analog-matched IIR, 0 samples", "FIR, symmetric kernels, reports latency" };
        juce::Component::SafePointer<FidiuSplitEQAudioProcessorEditor> sp(this);
        for (int i = 0; i < 3; ++i) m.addItem(juce::String(n[i]) + "   -   " + d[i], true, i == cur, [sp, i] { if (sp == nullptr) return; sp->ps.g.phase.commit((float) i); sp->commit(); });
        fidiu::ui::showMenuIn(m, juce::PopupMenu::Options().withTargetComponent(&bbHF)); };
    bbBands.setButtonText(tr("All bands", "Toate benzile")); bbBands.onClick = [this] { showPop(4, bbBands); };
    bbInst.dot([this] { return ps.g.maskingOn.getBool() ? pal().violet : pal().green; });
    bbInst.textFn([this] { auto nm = [this](const juce::String& s) { return shortInst && s.startsWith("Split EQ - ") ? s.substring(11) : s; }; auto n = nm(proc.getInstanceDisplayName()); if (ps.g.maskingOn.getBool()) { auto id = proc.getSelectedMaskingPeerId(); auto pn = id ? nm(fidiu::InstanceRegistry::getInstance().getDisplayNameForId(id)) : juce::String(); if (pn.isNotEmpty()) n += juce::String::fromUTF8("  \xe2\x87\x84  vs ") + pn; } return n; }); bbInst.onClick = [this] { toggleInstOverlay(); };
    bbAn.leading(tr("Analyzer", "Analizor")); bbAn.textFn([this] { return analyzerLabel(); }); bbAn.onClick = [this] { showPop(1, bbAn); };
    bbGd.setButtonText(tr("Global Dynamics", "Dinamic\304\203 global\304\203")); bbGd.accentFn([this] { return (ps.g.gTransOn.getBool() || ps.g.gTonalOn.getBool()) ? pal().coral : pal().text2; }); bbGd.onClick = [this] { showPop(2, bbGd); };
    bbTrack.setButtonText("Tracking Bypass"); bbTrack.accent(pal().coral); bbTrack.onClick = [] { auto& s = fidiu::GlobalTrackingBypassBus::state(); s.store(!s.load()); };
    bbOut.textFn([this] { return outLabel(); }); bbOut.trailing([this] { return fmtDb(ps.g.outGain.get()); }); bbOut.onClick = [this] { showPop(3, bbOut); };
    bbSize.icon([](juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) { icons::expand(g, r, c); }); bbSize.onClick = [this] { showSizeMenu(); };
    for (auto* b : { &bbSrc, &bbHF, &bbBands, &bbInst, &bbAn, &bbGd, &bbTrack, &bbOut, &bbSize }) root->addAndMakeVisible(*b);

    // tooltips (RO / EN)
    bUndo.setTooltip(tr("Undo the last change (Ctrl+Z).", "Anuleaz\304\203 ultima modificare (Ctrl+Z)."));
    bRedo.setTooltip(tr("Redo the undone change (Ctrl+Y).", "Reface modificarea anulat\304\203 (Ctrl+Y)."));
    bA.setTooltip(tr("Slot A for instant A/B comparison.", "Slot A pentru compara\310\233ie instantanee A/B."));
    bB.setTooltip(tr("Slot B for instant A/B comparison.", "Slot B pentru compara\310\233ie instantanee A/B."));
    bCopy.setTooltip(tr("Copies the active settings to the other A/B slot.", "Copiaz\304\203 set\304\203rile active \303\256n cel\304\203lalt slot A/B."));
    pPrev.setTooltip(tr("Previous preset.", "Presetul anterior."));
    pNext.setTooltip(tr("Next preset.", "Presetul urm\304\203tor."));
    pName.setTooltip(tr("Browse the 304 presets by category, or save your own.", "R\304\203sfoie\310\231te cele 304 preseturi pe categorii sau salveaz\304\203 unul propriu."));
    bReset.setTooltip(tr("Loads Fidiu Default: every parameter reset for unity pass-through (Input = Output).", "\303\216ncarc\304\203 Fidiu Default: to\310\233i parametrii reseta\310\233i, semnalul de ie\310\231ire este identic cu cel de intrare."));
    bDelta.setTooltip(tr("Plays only the difference between the processed and the input signal, so you hear exactly what the plug-in changes.", "Red\304\203 doar diferen\310\233a dintre semnalul procesat \310\231i cel de intrare, ca s\304\203 auzi exact ce schimb\304\203 plug-in-ul."));
    bTheme.setTooltip(tr("Choose the colour theme (Alt + mouse wheel cycles themes anywhere on the plug-in).", "Alege tema de culori (Alt + roti\310\233a mouse-ului schimb\304\203 temele oriunde \303\256n plug-in)."));
    bRO.setTooltip(tr("Switch the interface to Romanian.", "Comut\304\203 interfa\310\233a \303\256n limba rom\303\242n\304\203."));
    bEN.setTooltip(tr("Switch the interface to English.", "Comut\304\203 interfa\310\233a \303\256n limba englez\304\203."));
    bHelp.setTooltip(tr("Guide to every control, shortcut and function.", "Ghid pentru toate controalele, scurt\304\203turile \310\231i func\310\233iile."));
    chT.setTooltip(tr("Show or hide the Transient curve and spectrum (attack / percussive part).", "Afi\310\231eaz\304\203 sau ascunde curba \310\231i spectrul Transient (atac / partea percutant\304\203)."));
    chN.setTooltip(tr("Show or hide the Tonal curve and spectrum (sustain / harmonic part).", "Afi\310\231eaz\304\203 sau ascunde curba \310\231i spectrul Tonal (sustain / partea armonic\304\203)."));
    chMask.setTooltip(tr("Psychoacoustic (ERB) masking detection against other Fidiu Split EQ instances in the project.", "Detec\310\233ie psihoacustic\304\203 (ERB) a masc\304\203rii fa\310\233\304\203 de alte instan\310\233e Fidiu Split EQ din proiect."));
    bRange.setTooltip(tr("Vertical range of the EQ display.", "Intervalul vertical al afi\310\231ajului EQ."));
    bSketch.setTooltip(tr("Sketch mode: draw a curve with the mouse and the bands are fitted to it.", "Mod schi\310\233\304\203: desenezi o curb\304\203 cu mouse-ul, iar benzile se potrivesc pe ea."));
    bPiano.setTooltip(tr("Shows a piano keyboard under the graph to read notes from frequencies.", "Afi\310\231eaz\304\203 o claviatur\304\203 de pian sub grafic pentru a citi notele din frecven\310\233e."));
    bbSrc.setTooltip(tr("Source Tuning + Smart Analyze: the source profile used by the transient / tonal separation (vocals, drums, guitar, synth...), and Smart Analyze, which listens to the signal and proposes the bands for the chosen profile.", "Source Tuning + Smart Analyze: profilul sursei folosit la separarea transient / tonal (voce, tobe, chitar\304\203, synth...) \310\231i Smart Analyze, care ascult\304\203 semnalul \310\231i propune benzile pentru profilul ales."));
    bbHF.setTooltip(tr("Processing mode: Zero Latency (IIR), Natural Phase (analog-matched IIR) or Linear Phase (FIR, reports latency).", "Mod de procesare: Zero Latency (IIR), Natural Phase (IIR potrivit analogic) sau Linear Phase (FIR, raporteaz\304\203 laten\310\233\304\203)."));
    bbBands.setTooltip(tr("Overview of all 24 bands: type, frequency, gains and on/off.", "Privire de ansamblu asupra celor 24 de benzi: tip, frecven\310\233\304\203, gain-uri \310\231i on/off."));
    bbInst.setTooltip(tr("Other Fidiu Split EQ instances in the project (names, masking peers).", "Alte instan\310\233e Fidiu Split EQ din proiect (nume, parteneri de mascare)."));
    bbAn.setTooltip(tr("Spectrum analyzer: speed, range, tilt, peak hold, Smart Analyze.", "Analizor de spectru: vitez\304\203, interval, tilt, peak hold, Smart Analyze."));
    bbGd.setTooltip(tr("Global dynamics on the Transient and Tonal streams, before or after the bands.", "Dinamic\304\203 global\304\203 pe fluxurile Transient \310\231i Tonal, \303\256nainte sau dup\304\203 benzi."));
    bbTrack.setTooltip(tr("Bypasses every instance at once for 0 ms latency while recording.", "Ocole\310\231te toate instan\310\233ele simultan pentru laten\310\233\304\203 0 ms la \303\256nregistrare."));
    bbOut.setTooltip(tr("Listen: what you hear (Transient, Tonal or Split Mix, optionally Delta), the output gain and master trims of the two streams, and the Level Match of Tracking Bypass.", "Ascultare: ce auzi (Transient, Tonal sau Split Mix, op\310\233ional Delta), gain-ul de ie\310\231ire \310\231i reglajele master ale celor dou\304\203 fluxuri, plus Level Match-ul de la Tracking Bypass."));
    bbSize.setTooltip(tr("Interface size (also drag the bottom-right corner).", "Dimensiunea interfe\310\233ei (po\310\233i trage \310\231i de col\310\233ul din dreapta-jos)."));

    layoutRoot(); panelPtr->rebind(); panelPtr->refresh();
}

// ------------------------------------------------------------------------------------------------ layout
void FidiuSplitEQAudioProcessorEditor::resized() {
    if (getWidth() <= 0 || getHeight() <= 0) return;   // never lay out / resize GL for an invalid size
    // isResizing: while the window is being dragged the GL context is NOT resized pixel by pixel (that re-creates the swap chain / cached images on every step and crashed FL on mouse release).
    // The context is detached on the first resized() call (the plot paints on the CPU meanwhile) and re-attached by serviceGl() 500 ms after the LAST resized().
    resizeUntilMs.store(juce::Time::getMillisecondCounterHiRes() + 500.0, std::memory_order_relaxed);
    if (glContext.isAttached() && !building) detachGl();
    if (!root) return;
    {   const float ns = computeScale();   // interface scale: the root is laid out in logical pixels (window / scale) and drawn through a scale transform
        if (std::abs(ns - scale) > 1e-4f) { scale = ns; constrainer.setMinimumSize((int) std::ceil((float) kMinW * scale), (int) std::ceil((float) kMinH * scale)); } }
    rootW = juce::jmax(1, (int) std::ceil((float) getWidth() / scale)); rootH = juce::jmax(1, (int) std::ceil((float) getHeight() / scale));
    lastResizeMs = juce::Time::getMillisecondCounterHiRes(); resizeMouse = juce::Desktop::getInstance().getMainMouseSource().getScreenPosition();
    if (pop && popKind != 1) closePop(false);   // (the Analyzer window is only re-placed) popups keep their pixel size and are re-opened by the user (the reference does the same)
    if (plot) { plot->suppressHover = true; plot->suppressPos = resizeMouse; plot->exitTempGrab(); }
    root->setBounds(0, 0, rootW, rootH); root->setTransform(scale == 1.0f ? juce::AffineTransform() : juce::AffineTransform::scale(scale));
    fidiu::ui::gUiScale.store(scale, std::memory_order_relaxed);   // menus + tooltips (unscaled editor children) follow the interface scale
    saveSize(); layoutRoot();
    {   const juce::SpinLock::ScopedLockType sl(scene.lock); scene.rootScale = scale; scene.editorW = getWidth(); scene.editorH = getHeight(); }
}
void FidiuSplitEQAudioProcessorEditor::saveSize() { proc.savedEditorWidth.store(getWidth()); proc.savedEditorHeight.store(getHeight()); proc.uiScale.store(scale); }

void FidiuSplitEQAudioProcessorEditor::layoutRoot() {
    if (!plot) return;
    plot->setBounds(0, kTop, rootW - kRail, rootH - kTop - kBottom);
    updateCompact();
    meters->setBounds(rootW - kRail, kTop, kRail, rootH - kTop - kBottom);
    layoutTopBottom(); layoutPanel();
    if (pop && popKind == 1 && popAnchor) { int ax = -1; const auto r = anaRect(*popAnchor, pop->getWidth(), pop->getHeight(), ax); if (auto* a = dynamic_cast<AnalyzerPop*>(pop.get())) { a->arrowX = ax; a->repaint(); } popFx.setTarget(r); }
    const auto pb = plot->getBounds();
    int x = pb.getX() + 14; const int y = pb.getY() + 6;
    {   // Transient / Tonal / Mask (+ Solo) sit in the top row between the preset plate and the right plate when they fit, otherwise on the plot as before
        int need = 0; for (auto* b : { &chT, &chN, &chMask }) need += juce::jmax(60, b->idealWidth() + 8) + 6;
        const int soloW = 96; chipsInBar = (chipRoomX1 - chipRoomX0) >= need + soloW;
        if (chipsInBar) { x = chipRoomX0; for (auto* b : { &chT, &chN, &chMask }) { const int w = juce::jmax(60, b->idealWidth() + 8); b->setBounds(x, 14, w, 24); x += w + 6; } }
        else for (auto* b : { &chT, &chN, &chMask }) { const int w = juce::jmax(60, b->idealWidth() + 8); b->setBounds(x, y, w, 24); x += w + 6; }
    }
    chipsRight = x; updateSoloChip();
    // the range selector takes the place of the top gain label (+R): same row as the analyzer "0 dB" label and the +R line, in the orange label column
    { const int zeroY = pb.getY() + (int) std::round(plot->specZeroY()); bRange.setBounds(pb.getRight() - 28 - 54, zeroY - 11, 54, 22); }
    // Sketch and Piano sit on the frequency-label row (bottom strip of the plot, label centre = bottom - 13), left of the "20" label: off the graph, reference style
    { const int iy = pb.getBottom() - 13 - 11; bSketch.setBounds(pb.getX() + 4, iy - 26, 24, 22); bPiano.setBounds(pb.getX() + 4, iy, 24, 22); }   // Sketch above, Piano on the old Sketch spot, both left-aligned
    if (instOverlay) instOverlay->setBounds(pb.getX() + 14, pb.getBottom() - InstanceOverlay::kH - 12, pb.getWidth() - 28, InstanceOverlay::kH);
}

// Mini mode: when the graph gets too short for the inspector (its top edge would reach the -R line) the inspector is never shown (not even on a node click), the
// gain scale stretches down to the frequency labels and the secondary buttons (Delta, Reset, RO/EN, All bands) are hidden. Narrow windows hide them too.
void FidiuSplitEQAudioProcessorEditor::updateCompact() {
    if (!plot) return;
    // the inspector disappears as soon as its top edge reaches the -R line of the gain scale (any range: 3 / 6 / 12 / 30 / Auto); it returns with 14 px of hysteresis
    const auto pb = plot->getBounds();
    // the -R line sits a fixed 190 px above the bottom now, so the test is on the height left for the gain scale (+R .. -R): under ~266 px the graph is too short for the inspector
    const float gainSpanPx = plot->rangeBottomYNormal() - plot->specZeroY();
    panelTooSmall = panelTooSmall ? (gainSpanPx < 280.0f) : (gainSpanPx <= 266.0f); miniUi = panelTooSmall; narrowUi = rootW < 1180; narrowTheme = rootW < 960;
    plot->setCompact(miniUi);
}

void FidiuSplitEQAudioProcessorEditor::layoutTopBottom() {
    int x = 196;   // logo plate occupies 8..178; everything else starts right after it
    auto put = [&](juce::Component& c, int w) { c.setBounds(x, 12, w, 28); x += w + 6; };
    put(bUndo, 30); put(bRedo, 30); x += 4; put(bA, 30); put(bB, 30); put(bCopy, bCopy.idealWidth() + 8);
    // Mini mode (or a narrow window): the "All bands" button gives way; the gear (theme / language) and Help always stay on the right
    const bool hideSec = miniUi || narrowUi;
    bbBands.setVisible(!hideSec); bTheme.setVisible(false); bDelta.setVisible(false);   // Delta now lives in the Listen window
    // right group, no plates: settings gear, then Help at the very end
    const int helpW = bHelp.idealWidth() + 10;
    bHelp.setBounds(rootW - 14 - helpW, 12, helpW, 28); bGear.setBounds(bHelp.getX() - 6 - 28, 12, 28, 28); bTheme.setBounds(bGear.getBounds());
    const int rightStart = bGear.getX() - 12;
    {   // preset field (fine border, no plate): starts after Copy, 250 px wide when there is room
        const int availW = juce::jmax(150, rightStart - 14 - (x + 20));
        const int pw = juce::jmin(250, availW); const int px = x + 20;
        pPrev.setBounds(px, 12, 28, 28); pName.setBounds(px + 32, 12, pw - 64, 28); pNext.setBounds(px + pw - 28, 12, 28, 28);
        chipRoomX0 = px + pw + 18; chipRoomX1 = rightStart - 6;
    }
    int bx = 12; const int by = rootH - kBottom + 6; auto put2 = [&](juce::Component& c, int w) { c.setBounds(bx, by, w, 30); bx += w + 4; };
    put2(bbSrc, bbSrc.idealWidth() + 8); put2(bbHF, bbHF.idealWidth() + 8); const int bxBase = bx; if (!hideSec) put2(bbBands, bbBands.idealWidth() + 8);
    int rx = rootW - 12; auto put3 = [&](juce::Component& c, int w) { rx -= w; c.setBounds(rx, by, w, 30); rx -= 4; };
    put3(bbSize, 34); put3(bbOut, bbOut.idealWidth() + 14); put3(bbTrack, bbTrack.idealWidth() + 8); put3(bbGd, bbGd.idealWidth() + 8); put3(bbAn, juce::jmax(bbAn.idealWidth() + 8, (int) (uiSemi(12.0f).getStringWidthFloat("Pre+Post+SC") + uiSemi(11.0f).getStringWidthFloat(tr("Analyzer", "Analizor")) + 20.0f + 6.0f) + 14));   // always wide enough for the longest label (Pre+Post+SC)
    // Instance / masking section: it keeps its place as long as possible. Order in which things give way: it leaves the centre for the free gap, then loses the "Split EQ - " prefix,
    // then "All bands" disappears, and last its text is cut short (ellipsis); it is only hidden when under ~130 px are left.
    const int gapR = rx - 4;
    auto tryPlace = [&](int left) {
        const int g0 = left + 8, iw = bbInst.idealWidth() + 14, cx = (rootW - iw) / 2;
        if (cx > g0 && cx + iw < gapR) { bbInst.setBounds(cx, by, iw, 30); return true; }
        if (iw <= gapR - g0) { bbInst.setBounds(g0 + ((gapR - g0) - iw) / 2, by, iw, 30); return true; }
        return false;
    };
    shortInst = false; bool placed = tryPlace(bx);
    if (! placed) { shortInst = true; placed = tryPlace(bx); }
    if (! placed && bbBands.isVisible()) { bbBands.setVisible(false); placed = tryPlace(bxBase); }
    if (! placed) { const int g0 = bxBase + 8, w = gapR - g0; if (w >= 130) { bbInst.setBounds(g0, by, w, 30); placed = true; } }
    bbInst.setVisible(placed); bbInst.repaint();
}

void FidiuSplitEQAudioProcessorEditor::updateBubble() {
    if (!bubble || !plot || !panel || building) return;
    const double now = juce::Time::getMillisecondCounterHiRes();
    {   // the inspector turns see-through (and click-through) while a node is dragged, so the curve and the spectrum stay visible
        const bool dragging = plot->dragBand() >= 0; const float want = 1.0f;   // the inspector stays fully opaque while a node is dragged
        panelDragMul += (want - panelDragMul) * (dragging ? 0.30f : 0.22f); if (std::abs(want - panelDragMul) < 0.01f) panelDragMul = want;
        panelFx.alphaMul = panelDragMul * panel->bandAlpha(); panel->setPassThrough(dragging || panelDragMul < 0.9f);
        if (panel->isVisible() && !panelFx.busy()) panel->setAlpha(panelFx.alphaMul);
    }
    int tgt = plot->dragBand();
    if (tgt < 0) tgt = plot->bubbleCandidate();
    if (tgt < 0 && plot->createdBand >= 0 && now - plot->createdAt < 2000.0) tgt = plot->createdBand;
    if (tgt >= 0 && !plot->isPlaced(tgt)) tgt = -1;
    if (bubble->band >= 0 && ! plot->isPlaced(bubble->band)) {   // band deleted: the bubble never lingers on an empty position (the reference closes it at once)
        bubble->cancelInteraction(); bubble->band = -1; bubble->wantShown = false; bubbleSeen = 0.0; bubbleBandShown = -1;
        bubble->setAlpha(0.0f); bubble->setVisible(false); plot->bubbleShown = false; plot->bubbleZone = {};
        if (tgt < 0) { bubble->tick(); return; }
    }
    if (bubbleHide) { if (!fidiu::ui::isMenuOpen() && popKind != 7 && !fidiu::ui::menuClosedWithin(300.0)) bubbleHide = false; else { tgt = -1; bubbleSeen = 0.0; } }
    if (tgt >= 0) { bubble->band = tgt; bubbleSeen = now; bubble->stream = plot->bubbleStream(tgt); }   // the Gain row follows the node under the cursor (Transient / Tonal / combined)
    else if (!bubbleHide && (bubble->isMouseOver(true) || plot->inBubbleZone() || bubble->busy() || juce::Component::getCurrentlyModalComponent() != nullptr)) bubbleSeen = now;
    // never next to the band panel for the same band (reference style: the panel replaces the bubble for the selected band)
    const bool panelCovers = false;   // the bubble shows on hover whether or not the inspector is open (the placement below keeps it off the inspector)
    const bool plotDrag = plot->dragBand() >= 0;   // the reference: the bubble stays and follows the node (live values) while it is dragged
    const bool grabNow = plot->grabOn();           // Spectrum Grab: the bubble fades out slowly
    bubble->wantShown = bubble->band >= 0 && !bubbleHide && (now - bubbleSeen) < 2000.0 && !pop && !panelCovers && !grabNow;
    bubble->slowFade = grabNow;
    bubble->dragFollow = plotDrag;   // click-through while following a dragged node
    // stays (power shown red) after the band is disabled so it can be re-enabled
    if (bubble->band >= 0 && bubble->isVisible()) {
        const auto pb = plot->getBounds(); const auto hp = plot->handlePosition(bubble->band, bubble->stream);
        const int W = NodeBubble::kW, H = bubble->heightNow();
        // dynamic placement: above / below / right / left of the node, whichever hides the least (other nodes, band panel, plot edges)
        const float hx = (float) pb.getX() + hp.x, hy = (float) pb.getY() + hp.y, gap = 13.0f, gapBelow = 14.0f, gapSide = 24.0f;   // the pointer tip sits ~13 px from the node centre
        const auto others = plot->otherHandlePoints(bubble->band, bubble->stream);
        const juce::Rectangle<float> area = pb.toFloat().reduced(4.0f);
        const juce::Rectangle<float> pnl = panel->isVisible() ? panel->getBounds().toFloat().reduced((float) BandPanel::kPad, 0.0f).withTrimmedTop((float) BandPanel::kShapeTop).expanded(4.0f) : juce::Rectangle<float>();
        // 0 above, 1 below, 2 right, 3 left; 4 / 5 above shifted left / right, 6 / 7 below shifted left / right (clear of a close Transient / Tonal neighbour)
        const float sh = (float) W * 0.5f - 16.0f;   // shifted candidates keep the pointer tip on the node (arrow clamps inside the capsule)
        juce::Rectangle<float> cand[8] = {
            { hx - W * 0.5f, hy - H - gap, (float) W, (float) H }, { hx - W * 0.5f, hy + gapBelow, (float) W, (float) H },
            { hx + gapSide, hy - H * 0.5f, (float) W, (float) H },    { hx - W - gapSide, hy - H * 0.5f, (float) W, (float) H },
            { hx - W * 0.5f - sh, hy - H - gap, (float) W, (float) H }, { hx - W * 0.5f + sh, hy - H - gap, (float) W, (float) H },
            { hx - W * 0.5f - sh, hy + gapBelow, (float) W, (float) H }, { hx - W * 0.5f + sh, hy + gapBelow, (float) W, (float) H } };
        float bestScore = 1e9f; int bestSide = 0; juce::Rectangle<float> best = cand[0];
        for (int k = 0; k < 8; ++k) {
            const bool vertK = k < 2 || k >= 4, belowK = k == 1 || k >= 6;
            auto r = cand[k]; const auto cl = r.constrainedWithin(area); float sc = 0.0f;
            sc += (std::abs(cl.getX() - r.getX()) + std::abs(cl.getY() - r.getY())) * 4.0f;   // pushed by edges = worse
            if (std::abs(cl.getY() - r.getY()) > 0.5f && vertK) sc += 400.0f;                   // would slide over the node
            r = cl;
            for (auto& o : others) { const float ox = std::max({ r.getX() - o.x, 0.0f, o.x - r.getRight() }), oy = std::max({ r.getY() - o.y, 0.0f, o.y - r.getBottom() }), od = std::hypot(ox, oy);
                if (od < 16.0f) sc += 1000.0f + (16.0f - od) * 120.0f; }                            // never over another node (graded: the least bad side wins when every side is crowded)
            { static const float prioV[8] = { 0.0f, 10.0f, 300.0f, 305.0f, 20.0f, 22.0f, 30.0f, 32.0f }, prioC[8] = { 100.0f, 110.0f, 0.0f, 5.0f, 120.0f, 122.0f, 130.0f, 132.0f }; sc += (plot->bandCombined(bubble->band) ? prioC : prioV)[k]; }   // above, below, above shifted, below shifted; beside the node only when no vertical position is free
            if (! pnl.isEmpty() && r.intersects(pnl)) { const auto ov = r.getIntersection(pnl); sc += 2000.0f + ov.getWidth() * ov.getHeight() * 0.05f; }   // never touch the band panel
            { const float ddx = std::max({ r.getX() - hx, 0.0f, hx - r.getRight() }), ddy = std::max({ r.getY() - hy, 0.0f, hy - r.getBottom() }); const float dist = std::hypot(ddx, ddy);
              if (dist < 11.0f) sc += 5000.0f + (11.0f - dist) * 60.0f; }                          // always >= 11 px of clear space between the node circle and the capsule
            if (k != bubbleSide) sc += 60.0f;                                                    // hysteresis: avoid flicker while dragging
            if (sc < bestScore) { bestScore = sc; bestSide = k; best = r; }
        }
        bubbleSide = bestSide;
        const bool bestAbove = bestSide == 0 || bestSide == 4 || bestSide == 5, bestBelow = bestSide == 1 || bestSide >= 6;
        bubble->arrowSide = bestAbove ? 0 : bestBelow ? 1 : 2;   // the pointer always aims at the node (above: pointer down, below: pointer up); only the beside-the-node fallback has none
        // last resort (every side is pinned by an edge): push the capsule vertically until it clears the node by 20 px, even if that leaves the plot area a little
        if (bestAbove || bestBelow) { const float ddx = std::max({ best.getX() - hx, 0.0f, hx - best.getRight() }), ddy = std::max({ best.getY() - hy, 0.0f, hy - best.getBottom() });
            if (std::hypot(ddx, ddy) < 11.0f) best.setY(bestAbove ? hy - 12.0f - (float) H : hy + 12.0f); }
        const int x = (int) std::round(best.getX()), y = (int) std::round(best.getY());
        bubble->arrowX = hx - (float) x;
        // while the cursor is on the bubble it stays perfectly still (no re-evaluation of the side, no flicker)
        const bool hold = bubble->isMouseOver(true) && bubble->getWidth() == W && bubble->getHeight() == H && bubbleBandShown == bubble->band;
        if (! hold && ! bubble->isEditing() && bubble->getBounds() != juce::Rectangle<int>(x, y, W, H)) bubble->setBounds(x, y, W, H);
        bubbleBandShown = bubble->band;
        // zone = bubble + node + the corridor between them (plot-local)
        plot->bubbleZone = bubble->getBounds().toFloat().expanded(6.0f).getUnion(juce::Rectangle<float>(hx - 16.0f, hy - 16.0f, 32.0f, 32.0f)).translated(-(float) pb.getX(), -(float) pb.getY());
    }
    else plot->bubbleZone = {};
    plot->bubbleShown = bubble->wantShown && bubble->band >= 0;
    bubble->tick(); bubble->toFront(false);
}

void FidiuSplitEQAudioProcessorEditor::layoutPanel() {
    if (!panel || !plot) return;
    if (plot->grabOn()) { if (panel->isVisible() && !panelFx.isClosing()) { panelFx.closeMs = 380.0f; panelFx.hide(); } return; }   // Spectrum Grab: the inspector fades out and comes back afterwards
    panelFx.closeMs = 90.0f;
    if (panelTooSmall) { panelFx.closeMs = 160.0f; if (panel->isVisible() && !panelFx.isClosing()) panelFx.hide(); return; }   // compact mode: the inspector never shows (even with a selected band); fades out over 160 ms
    if (!plot->hasSelection()) { if (panel->isVisible() && !panelFx.isClosing()) panelFx.hide(); return; }
    const int h = panel->wantedHeight(), w = panel->wantedWidth(); const auto pb = plot->getBounds();
    constexpr int kPad = BandPanel::kPad;   // the component carries a transparent margin around the silhouette (soft shadow)
    // Like the reference: when the plot gets too small the inspector simply disappears (and comes back when there is room again, with hysteresis)
    const float cx = (float) pb.getX() + plot->xCentre(plot->sel);
    // The inspector is anchored under the range: the -R dB line of the vertical scale sits above it, so a node never has to enter it and the panel never jumps. Only X follows the node.
    const int sw = w - 2 * kPad - 2;   // width of the silhouette
    int x = juce::jlimit(pb.getX() + 8, juce::jmax(pb.getX() + 8, pb.getRight() - 64 - sw), (int) cx - sw / 2) - kPad;
    const int y = pb.getBottom() - BandPanel::kShapeBottom - 34 - (prefs().piano ? (int) PlotComponent::kPianoH : 0);
    panelCx = cx; const juce::Rectangle<int> target(x, y, w, h);
    if (!panel->isVisible() || panelFx.isClosing()) { panelFx.setTarget(target); panelFx.show(0); }   // opening (a hover trigger would pass ~70 ms here)
    else panelFx.setTarget(target);                                                                       // already shown: only the position glides, no new fade-in
}

// ------------------------------------------------------------------------------------------------ painting
bool FidiuSplitEQAudioProcessorEditor::glScene() const { return glAttached && glWanted && glFrameReady && !gl->failed.load(); }
void FidiuSplitEQAudioProcessorEditor::paint(juce::Graphics& g) {
    if (!glScene()) g.fillAll(pal().page);
}

void FidiuSplitEQAudioProcessorEditor::paintRoot(juce::Graphics& g) {
    const auto& p = pal();
    if (!glScene()) g.fillAll(p.page);
    if (pop) PopCard::paintShadow(g, pop->getBounds(), 16, pop->getAlpha(), shadowPop);   // painted, not a native shadow window
    if (popOut) PopCard::paintShadow(g, popOut->getBounds(), 16, popOut->getAlpha(), shadowOut);
    // top bar
    // reference style floating header: no bar, controls sit directly on the page; the brand hangs from the top as a plate.
    juce::ColourGradient tg(p.page.withAlpha(0.0f), 0, (float) kTop - 10, p.page.withAlpha(0.0f), 0, (float) kTop, false); juce::ignoreUnused(tg);
    {   // reference style header and footer strips: slightly lifted, with a fine edge line towards the plot
        if (plot) plot->paintHeaderBackground(g, (float) kTop, (float) rootW, juce::Rectangle<float>((float) (rootW - kRail), (float) kTop, (float) kRail, (float) (rootH - kTop - kBottom)), juce::Rectangle<float>(0.0f, (float) (rootH - kBottom), (float) rootW, (float) kBottom));   // the plot's background continues up under the toolbar and to the right under the meter column (no seam)
        if (plot) plot->drawHeaderGrid(g, (float) kTop);   // graph divisions continue under the toolbar (drawn over the extended background)
        // bottom bar: the plot's background carries on underneath (painted above, no lifted strip and no edge line)
        // thin dividers between the footer groups
        g.setColour(p.line2.withAlpha(0.6f));
        for (auto* c : { (juce::Component*) &bbHF, (juce::Component*) &bbBands, (juce::Component*) &bbAn, (juce::Component*) &bbGd, (juce::Component*) &bbTrack, (juce::Component*) &bbOut })
            if (c->isVisible()) g.fillRect(c->getX() - 3, rootH - kBottom + 13, 1, 16);
    }
    {   // logo plate (170 px, floating 8 px from the edge): oblique, slightly concave right side, rounded corners, a faint gold -> blue sheen (the logo's colours)
        const float x0 = 8.0f, y0 = 4.0f, x1 = 178.0f, y1 = 48.0f, r = 10.0f, sl = 26.0f, cv = 7.0f;
        juce::Path plate; plate.startNewSubPath(x0 + r, y0); plate.lineTo(x1 - 7.0f, y0);
        const int n = 20;   // top-right corner: rounded straight into the oblique edge (the old corner ended BELOW the first edge point, which left a small tuft)
        { const float t0 = 0.15f; plate.quadraticTo(x1, y0, x1 - sl * t0 - cv * std::sin(juce::MathConstants<float>::pi * t0), y0 + (y1 - y0) * t0); }
        for (int k = 4; k <= (int) (n * 0.8f); ++k) { const float t = (float) k / (float) n; plate.lineTo(x1 - sl * t - cv * std::sin(juce::MathConstants<float>::pi * t), y0 + (y1 - y0) * t); }
        { const float t = 0.8f; const float px = x1 - sl * t - cv * std::sin(juce::MathConstants<float>::pi * t), py = y0 + (y1 - y0) * t; const float cx = x1 - sl - 0.0f; plate.quadraticTo(cx, y1, cx - 11.0f, y1); juce::ignoreUnused(px, py); }
        plate.lineTo(x0 + r, y1); plate.quadraticTo(x0, y1, x0, y1 - r); plate.lineTo(x0, y0 + r); plate.quadraticTo(x0, y0, x0 + r, y0); plate.closeSubPath();
        juce::DropShadow(juce::Colours::black.withAlpha(0.45f), 12, { 0, 3 }).drawForPath(g, plate);
        juce::ColourGradient pg(p.panel2.brighter(p.light ? 0.0f : 0.08f), 0, y0, p.panel, 0, y1, false); g.setGradientFill(pg); g.fillPath(plate);
        { juce::Graphics::ScopedSaveState ss(g); g.reduceClipRegion(plate);
          juce::ColourGradient sheen(p.amber.withAlpha(p.light ? 0.10f : 0.17f), x0, 0.0f, p.sky.withAlpha(0.0f), x1, 0.0f, false); sheen.addColour(0.55, p.sky.withAlpha(p.light ? 0.04f : 0.06f)); g.setGradientFill(sheen); g.fillPath(plate); }
        g.setColour(p.light ? juce::Colours::black.withAlpha(0.12f) : juce::Colours::white.withAlpha(0.10f)); g.strokePath(plate, juce::PathStrokeType(1.0f)); }
    drawSplitLogo(g, { 18.0f, 11.0f, 30.0f, 30.0f });
    g.setColour(p.text); g.setFont(uiBold(16.0f)); g.drawText("Split EQ", 56, 9, 110, 20, juce::Justification::centredLeft);
    g.setColour(p.text3); g.setFont(uiSemi(9.5f)); g.drawText("by Fidiu Audio", 56, 28, 110, 14, juce::Justification::centredLeft);
    // coral dot on the Analyzer button: the GPU is wanted but not running (details in Analyzer > Render)
    if (plot && prefs().gpu && ! plot->glActive.load() && (glGaveUp || gl->failed.load())) { g.setColour(p.coral); g.fillEllipse((float) bbAn.getRight() - 9.0f, (float) bbAn.getY() + 3.0f, 6.0f, 6.0f); }
    // bottom bar: frequency / dB under the mouse (reference style), between "All bands" and the instance name
    if (plot && ! hoverTxt.isEmpty()) { const int x0 = bbBands.getRight() + 12, x1 = bbInst.getX() - 12; if (x1 > x0 + 80) { g.setColour(p.text); g.setFont(mono(11.5f)); g.drawText(hoverTxt, x0, bbBands.getY(), x1 - x0, 30, juce::Justification::centredLeft); } }
    // A/B highlight handled by the buttons; hint line over the plot
    if (plot) {
        const auto pb = plot->getBounds(); g.setColour(p.text3); g.setFont(ui(11.0f));
        // the hint lives in the free part of the top row of the plot (never over the frequency labels), right-aligned before the range selector
        const int hx0 = chipsInBar ? pb.getX() + 14 : (chSolo.isVisible() ? chSolo.getRight() : chipsRight) + 14, hx1 = pb.getRight() - 26 - 62 - 14;
        if (hx1 > hx0 + 60 && !prefs().gpu) { g.setFont(ui(11.0f)); g.drawText(hintText, hx0, pb.getY() + 6, hx1 - hx0, 24, juce::Justification::centredRight, true); }
    }
    if (juce::Time::getMillisecondCounterHiRes() < toastUntil) {
        const float w = uiSemi(12.0f).getStringWidthFloat(toastText) + 28; auto r = juce::Rectangle<float>(((float) rootW - w) / 2, (float) kTop + 10, w, 28);
        g.setColour(p.panel2.withAlpha(0.96f)); g.fillRoundedRectangle(r, 14.0f); g.setColour(p.line2); g.drawRoundedRectangle(r, 14.0f, 1.0f); g.setColour(p.text); g.setFont(uiSemi(12.0f)); g.drawText(toastText, r, juce::Justification::centred);
    }
}

// ------------------------------------------------------------------------------------------------ timer
void FidiuSplitEQAudioProcessorEditor::timerCallback() {
    fidiu::ui::pp::Scope _ppT(fidiu::ui::pp::Timer);
    if (fidiu::ui::pp::on()) fidiu::ui::pp::noteTick(juce::Time::getMillisecondCounterHiRes());
    if (building || isShuttingDown.load(std::memory_order_acquire)) return;
    { const double nowMs = juce::Time::getMillisecondCounterHiRes(); serviceGl(nowMs); watchFocus(nowMs); }
    if (!plot || !panelPtr || !meters) return;
    {   // hidden editor (tab switched, window minimised or covered): no UI work at all, only a slow poll until it is shown again
        const bool visible = isShowing() && getPeer() != nullptr;
        if (!visible) { if (!slowTimer) { slowTimer = true; analyzer.setActive(false); startTimer(120); } return; }
        if (slowTimer) { slowTimer = false; startTimerHz(60); }
    }
    { const auto t = plot->hoverReadout(); if (t != hoverTxt) { hoverTxt = t; if (root) root->repaint(bbBands.getRight(), bbBands.getY(), juce::jmax(0, bbInst.getX() - bbBands.getRight()), 30); } }
    plot->glActive.store(glScene());
    analyzer.setActive(prefs().anPre || prefs().anPost || prefs().anSC); analyzer.setFrozen(prefs().freeze);

    if (pop && popKind == 6) {   // Spectrum Grab: the Stereo window does exactly what the inspector does: it fades out (380 ms) and comes back afterwards
        if (plot->grabOn()) { if (pop->isVisible() && !popFx.isClosing()) { popFx.closeMs = 380.0f; popFx.hide(); } }
        else if (popFx.isClosing() || !pop->isVisible()) { popFx.closeMs = 90.0f; popFx.show(0); }
    }
    proc.pushAnalyzeSpectrumFromUI();
    if (proc.smartAnalyze.consumeAutoReadyTrigger()) { proc.applySmartAnalyzeNow(true); commit(); panelPtr->rebind(); }
    meters->every = plot->glActive.load() ? 1 : (plot->windowFocused.load(std::memory_order_relaxed) ? 2 : 4);   // the bars move by time (ballistics); with CPU painting a 60 Hz repaint dirties the whole window: 30 Hz with focus, 15 Hz without (GPU: unchanged)
    plot->tick(); meters->tick(); updateBubble();
    { const bool any = plot->anyPlaced(); if (hadBands && !any) closeFloating(); hadBands = any; }   // last band deleted / Reset / Default preset: nothing stays open
    // the scene was just published by plot->tick(): ask for exactly one GL frame per timer tick (60 Hz), and only while the editor is really on screen
    if (glWanted && !fidiu::ui::isMenuOpen() && juce::Time::getMillisecondCounterHiRes() > resizeUntilMs.load(std::memory_order_relaxed) && glContext.isAttached() && isShowing() && getPeer() != nullptr && getWidth() > 0 && getHeight() > 0) glContext.triggerRepaint();   // no timer-driven GL frame while a menu is open
    updateSoloChip();
    if ((++uiTick & 3) == 0) {
        panelPtr->refresh(); chT.setOn(prefs().showT); chN.setOn(prefs().showN); chMask.setOn(ps.g.maskingOn.getBool());
        bSketch.setOn(plot->sketchOn()); bPiano.setOn(prefs().piano); bA.setOn(proc.getActiveABSlot() == 0); bB.setOn(proc.getActiveABSlot() == 1);
        bDelta.setOn(ps.g.delta.getBool()); bbOut.setWarn(ps.g.delta.getBool()); { const auto sl = sourceLabel(); if (sl != lastSrcLabel) { lastSrcLabel = sl; layoutRoot(); bbSrc.repaint(); } }
        { const bool tOn = fidiu::GlobalTrackingBypassBus::state().load(); if (tOn != trackTipOn || trackTipLang != prefs().ro) { trackTipOn = tOn; trackTipLang = prefs().ro; bbTrack.setTooltip(tOn ? tr("Tracking Bypass: ON. Every instance is bypassed at once (level matched when Level Match is on). Click to switch off.", "Tracking Bypass: ACTIV. Toate instan\310\233ele sunt ocolite simultan (cu volum egalizat dac\304\203 Level Match e pornit). Click ca s\304\203 opre\310\231ti.") : tr("Tracking Bypass: off. Click to bypass every instance at once for 0 ms latency (level matched when Level Match is on).", "Tracking Bypass: oprit. Click ca s\304\203 ocole\310\231ti toate instan\310\233ele simultan, laten\310\233\304\203 0 ms (cu volum egalizat dac\304\203 Level Match e pornit).")); } } bbHF.setOn(ps.g.hf.getBool()); bbTrack.setOn(fidiu::GlobalTrackingBypassBus::state().load()); bbTrack.setWarn(bbTrack.isOn());
        bRO.setOn(prefs().ro); bEN.setOn(!prefs().ro); bbSrc.repaint(); bbAn.repaint(); bbGd.repaint(); bbOut.repaint(); bbInst.repaint(); pName.repaint(); bRange.repaint();
        layoutPanel();
        if (pop && popKind == 6 && popAnchor && root && !popFx.isClosing()) {   // the Stereo window stays glued to its button when the inspector layout moves (Dynamics plate)
            const auto ab = root->getLocalArea(popAnchor, popAnchor->getLocalBounds()); const int w = pop->getWidth(), h = pop->getHeight();
            const int x = juce::jlimit(10, juce::jmax(10, rootW - w - 10), ab.getCentreX() - w / 2); int y = ab.getY() > rootH / 2 ? ab.getY() - h - 8 : ab.getBottom() + 8;
            y = juce::jlimit(kTop + 4, rootH - kBottom - h - 4, y); popFx.setTarget({ x, y, w, h });
        }
        if (instOverlay) instOverlay->refresh(); { const auto pr = plot->plotRect(); meters->mapY = pr.getY(); meters->mapH = pr.getHeight(); }
        if (auto* s = dynamic_cast<SourcePop*>(pop.get())) s->refresh(); else if (auto* a = dynamic_cast<AnalyzerPop*>(pop.get())) a->refresh(); else if (auto* gd = dynamic_cast<GlobalDynPop*>(pop.get())) gd->refresh();
        else if (auto* o = dynamic_cast<OutputPop*>(pop.get())) o->refresh(); else if (auto* ov = dynamic_cast<OverviewPop*>(pop.get())) ov->refresh(); else if (auto* st = dynamic_cast<StereoPop*>(pop.get())) st->refresh(); else if (auto* mk = dynamic_cast<MaskPop*>(pop.get())) mk->refresh();
    }
    if (toastUntil > 0 && juce::Time::getMillisecondCounterHiRes() > toastUntil) { toastUntil = 0; repaint(); }
    if (proc.uiTheme.load() != themeShown) { themeShown = proc.uiTheme.load(); }
}

// ------------------------------------------------------------------------------------------------ popovers
// Several plugins (ours, the reference plugin / Pro-C / Pro-L / Pro-MB...) share one host process but not one JUCE instance, so JUCE cannot tell us that
// a foreign window took the focus. We watch our own peers instead: if none of them owns the keyboard focus for >300 ms after one did,
// someone else has it and every transient UI (menus, popovers, drags, host change-gestures) is cancelled cleanly.
void FidiuSplitEQAudioProcessorEditor::watchFocus(double now) {
    if (building || !isShowing()) { hadFocus = false; focusLostSince = 0.0; return; }
    bool ours = false;
    for (int i = 0; i < juce::ComponentPeer::getNumPeers(); ++i)
        if (auto* p = juce::ComponentPeer::getPeer(i)) if (p->isFocused()) { ours = true; break; }
    if (plot) plot->windowFocused.store(ours, std::memory_order_relaxed);
    if (ours) { hadFocus = true; focusLostSince = 0.0; if (glSuspended) { glSuspended = false; showSince = now - 300.0; } return; }
    if (!hadFocus) return;
    if (focusLostSince <= 0.0) { focusLostSince = now; return; }
    if (now - focusLostSince > 300.0) { hadFocus = false; focusLostSince = 0.0; cancelTransientUi(); }
}

void FidiuSplitEQAudioProcessorEditor::cancelTransientUi() {
    if (building) return;
    const juce::ScopedValueSetter<bool> guard(building, true);     // nothing below may re-enter timers / commits
    juce::PopupMenu::dismissAllActiveMenus();
    if (popKind != 1 && !(popKind == 5 && proc.profOn.load())) closePop();   // the Analyzer window also survives a focus change (clicks in the DAW or in other windows); so does Help > About (diagnostics), to measure the unfocused state
    if (glContext.isAttached()) { glSuspended = true; detachGl(); }   // leave the GPU to the window that has the focus (e.g. the reference)
    if (plot) plot->cancelInteraction();
    if (bubble) bubble->cancelInteraction();
    if (panel) panel->cancelInteraction();
    if (root) root->repaint();
}

void FidiuSplitEQAudioProcessorEditor::closePop(bool animate) {
    if (pop && animate && root && !building && pop->isShowing()) {           // fade-out (~90 ms) instead of vanishing; the old popover is deleted when it is invisible
        popOutFx.detach(); popOut.reset();
        popOut = std::move(pop); popOutKind = popKind; popOut->setInterceptsMouseClicks(false, false);
        popOutFx.attach(popOut.get()); popOutFx.setState(popFx.getState()); popFx.detach(); popOutFx.hide();
    } else {
        popFx.detach(); pop.reset();
        if (!animate || building) { popOutFx.detach(); popOut.reset(); popOutKind = -1; }
    }
    popAnchor = nullptr; popKind = -1; if (root && ! building) root->repaint();
}

juce::Rectangle<int> FidiuSplitEQAudioProcessorEditor::anaRect(juce::Component& anchor, int w, int h, int& arrowX) const {
    const auto ab = root->getLocalArea(&anchor, anchor.getLocalBounds());
    const int x = juce::jlimit(10, juce::jmax(10, rootW - w - 10), ab.getCentreX() - w / 2);
    arrowX = ab.getCentreX() - x;
    const int y = juce::jmax(kTop + 4, ab.getY() - 26 - (h - AnalyzerPop::kArrowH));   // body bottom 26 px above the button: the axis labels stay visible
    return { x, y, w, h };
}

void FidiuSplitEQAudioProcessorEditor::showPop(int kind, juce::Component& anchor) {
    if (popKind == kind) { closePop(); return; }
    if (popOut && popOutKind == kind && popOut->isVisible()) {                 // re-opened while fading out: reverse smoothly from the current value
        auto keep = std::move(popOut); const auto st = popOutFx.getState(); popOutFx.detach(); popOutKind = -1;
        closePop();
        pop = std::move(keep); pop->setInterceptsMouseClicks(true, true); popFx.attach(pop.get()); popFx.setState(st); popAnchor = &anchor; popKind = kind;
        popFx.show(0); pop->toFront(false); if (root) root->repaint(); return;
    }
    closePop(); auto c = ctx(); int w = 0, h = 0; std::unique_ptr<juce::Component> p;
    switch (kind) {
        case 0: { auto s = std::make_unique<SourcePop>(c); w = SourcePop::kW; h = SourcePop::kH; s->refresh(); p = std::move(s); break; }
        case 1: { AnalyzerPop::Hooks hk;
            hk.setGpu = [this](bool on) { prefs().gpu = on; prefs().save(); updateGl(); toast(on ? tr("Rendering: GPU (OpenGL)", "Randare: GPU (OpenGL)") : tr("Rendering: CPU", "Randare: CPU")); };
            hk.renderState = [this]() -> int { if (plot && plot->glActive.load()) return 1; return (prefs().gpu && (glGaveUp || gl->failed.load())) ? 2 : 0; };
            hk.openInstances = [this] { if (! instOverlay) toggleInstOverlay(); };
            auto a = std::make_unique<AnalyzerPop>(c, [this] { repaint(); }, [this](bool f) { prefs().freeze = f; analyzer.setFrozen(f); }, std::move(hk)); w = AnalyzerPop::kW; h = AnalyzerPop::kH; a->refresh(); p = std::move(a); break; }
        case 2: { auto g = std::make_unique<GlobalDynPop>(c); w = GlobalDynPop::kW; h = GlobalDynPop::kH; g->refresh(); p = std::move(g); break; }
        case 3: { auto o = std::make_unique<OutputPop>(c); w = OutputPop::kW; h = OutputPop::kH; o->refresh(); p = std::move(o); break; }
        case 4: { auto o = std::make_unique<OverviewPop>(c, *plot); w = OverviewPop::kW; h = OverviewPop::kH; p = std::move(o); break; }
        case 5: { auto hp = std::make_unique<HelpPop>(&proc); w = HelpPop::kW; h = HelpPop::kH; p = std::move(hp); break; }
        case 6: { auto s = std::make_unique<StereoPop>(c, panelPtr->stereoCh); auto* sp = s.get(); w = StereoPop::kW; s->refresh(); h = s->wantedHeight(); sp->onSizeChange = [this, sp] { if (popKind == 6) { auto b = sp->getBounds(); sp->setBounds(b.withHeight(sp->wantedHeight()).withY(b.getBottom() - sp->wantedHeight())); } }; p = std::move(s); break; }
        case 9: { juce::Component::SafePointer<FidiuSplitEQAudioProcessorEditor> sp(this);
                  auto t = std::make_unique<ThemePop>(proc.uiTheme.load(), [sp](int i) { if (sp == nullptr) return; sp->proc.uiTheme.store(i); sp->proc.saveUserPreferences(); sp->rebuildLater(); });
                  w = ThemePop::kW; h = ThemePop::heightFor(); p = std::move(t); break; }
        case 8: { auto mp = std::make_unique<MaskPop>(c, [this] { commit(); }); w = MaskPop::kW; h = mp->wantedHeight(); p = std::move(mp); break; }
        case 7: { auto pb = std::make_unique<PresetBrowser>(proc); pb->onPicked = [sp = juce::Component::SafePointer<FidiuSplitEQAudioProcessorEditor>(this)] { if (! sp) return; auto* e = sp.getComponent(); if (e->panelPtr) e->panelPtr->rebind(); e->closePop(); e->commit(); }; w = PresetBrowser::kW; h = PresetBrowser::kH; p = std::move(pb); break; }
        default: return;
    }
    const auto ab = root->getLocalArea(&anchor, anchor.getLocalBounds());
    if (kind == 1) {   // Analyzer: above its button with an arrow, clear of the frequency labels
        int ax = -1; const auto r = anaRect(anchor, w, h, ax); if (auto* a = dynamic_cast<AnalyzerPop*>(p.get())) a->arrowX = ax;
        p->setBounds(r); root->addAndMakeVisible(*p); p->toFront(false); pop = std::move(p); popAnchor = &anchor; popKind = kind;
        popFx.attach(pop.get()); popFx.setTarget(r); popFx.show(0); root->repaint(); return;
    }
    int x = juce::jlimit(10, rootW - w - 10, ab.getCentreX() - w / 2), y;
    if (ab.getY() > rootH / 2) y = ab.getY() - h - 8; else y = ab.getBottom() + 8;
    if (kind == 5) x = rootW - w - 14;
    y = juce::jlimit(kTop + 4, rootH - kBottom - h - 4, y);
    p->setBounds(x, y, w, h); root->addAndMakeVisible(*p); p->toFront(false);
    pop = std::move(p); popAnchor = &anchor; popKind = kind;
    popFx.attach(pop.get()); popFx.setTarget({ x, y, w, h }); popFx.show(0);   // fade + micro-slide in (~125 ms)
    root->repaint();
}

void FidiuSplitEQAudioProcessorEditor::mouseDown(const juce::MouseEvent& e) {
    if (!pop || popKind == 1) return; auto* c = e.eventComponent;   // the Analyzer window ignores every outside click: only its own button closes it
    
    if (c == pop.get() || pop->isParentOf(c) || c == popAnchor || (popAnchor && popAnchor->isParentOf(c))) return;
    if (popKind == 6 && popFx.isClosing()) return;   // hidden by Spectrum Grab: clicks (a Grab press) do not close it, it comes back afterwards
    if (popKind == 6) {   // the Stereo window stays open on nodes, on their bubble and anywhere in the inspector; it closes on its own button and on a click on the graph outside the nodes
        if (panel && (c == panel.get() || panel->isParentOf(c))) return;
        if (bubble && (c == bubble.get() || bubble->isParentOf(c))) return;
        if (plot && (c == plot.get() || plot->isParentOf(c)) && plot->nodeAt(e.getEventRelativeTo(plot.get()).position)) return;
    }
    closePop();
}

void FidiuSplitEQAudioProcessorEditor::updateSoloChip() {
    if (! plot) return;
    int n = 0, first = -1; bool anyT = false, anyN = false; juce::String list;
    for (int i = 0; i < fidiu::kNumBands; ++i) { auto& h = ps.b[(size_t) i]; const bool t = h.soloT.getBool(), nn = h.soloN.getBool(); if (t || nn) { if (first < 0) first = i; ++n; anyT |= t; anyN |= nn; list << (list.isEmpty() ? "" : ", ") << (i + 1); } }
    const int aud = ps.g.audition.getInt(); const auto& p = pal();
    const juce::String glyphT = juce::String::fromUTF8(FIDIU_GLYPH_T), glyphN = juce::String::fromUTF8(FIDIU_GLYPH_N);
    juce::String txt; juce::Colour col = p.amber;
    if (n > 0) {
        col = anyT && anyN ? p.amber : (anyT ? transColour(p) : tonalColour(p));
        const juce::String dot = juce::String::fromUTF8("  \xc2\xb7  "), times = juce::String::fromUTF8("\xc3\x97");
        txt = juce::String("SOLO ") + (anyT ? glyphT : juce::String()) + (anyN ? glyphN : juce::String()) + dot + (n == 1 ? juce::String(tr("Band ", "Banda ")) + juce::String(first + 1) : times + juce::String(n)) + juce::String::fromUTF8("  \xe2\x9c\x95");
    } else if (aud != 0) { col = aud == 1 ? transColour(p) : tonalColour(p); txt = juce::String(tr("AUDITION ", "AUDI\310\232IE ")) + (aud == 1 ? glyphT : glyphN) + juce::String::fromUTF8("  \xe2\x9c\x95"); }
    const bool show = txt.isNotEmpty();
    if (show) { chSolo.setButtonText(txt); chSolo.accent(col); chSolo.setOn(true); if (n > 1) chSolo.setTooltip(tr("Soloed bands: ", "Benzi pe solo: ") + list + tr(". Click = clear all solos.", ". Click = opre\310\231te toate solo-urile.")); }
    const int x = chMask.getRight() + 6, w = juce::jmax(80, chSolo.idealWidth() + 8);
    if (chSolo.isVisible() != show) chSolo.setVisible(show);
    if (show && chSolo.getBounds() != juce::Rectangle<int>(x, chMask.getY(), w, 24)) chSolo.setBounds(x, chMask.getY(), w, 24);
}

void FidiuSplitEQAudioProcessorEditor::toggleInstOverlay() {
    if (instOverlay) { instOverlay.reset(); return; }
    instOverlay = std::make_unique<InstanceOverlay>(proc, ps, [this] { commit(); }); { juce::Component::SafePointer<FidiuSplitEQAudioProcessorEditor> sp(this); instOverlay->onClose = [sp] { juce::MessageManager::callAsync([sp] { if (sp != nullptr && ! sp->building) sp->instOverlay.reset(); }); }; }
    root->addAndMakeVisible(*instOverlay); instOverlay->refresh(); layoutRoot();
}

void FidiuSplitEQAudioProcessorEditor::presetStep(int d) {
    const int n = proc.getNumFactoryPresets(); if (n <= 0) return; proc.loadFactoryPreset((proc.getCurrentFactoryPreset() + d + n) % n); if (panelPtr) panelPtr->rebind(); commit();
}

// Preset menu: one submenu per category (Vocals, Drums, ... 20 presets each, shown without the category prefix), then User presets and "Browse / Search...".
void FidiuSplitEQAudioProcessorEditor::showPresetMenu() {
    const auto& fp = fidiu::getFactoryPresets(); const int cur = proc.getCurrentFactoryPreset();
    juce::StringArray cats; std::vector<std::vector<int>> members; std::vector<int> plain;   // plain: names without "Category - " (Default, ...)
    for (size_t i = 0; i < fp.size(); ++i) {
        const juce::String n(fp[i].name); const int k = n.indexOf(" - ");
        if (k > 0 && n.substring(0, k).trim().isNotEmpty()) { const auto c = n.substring(0, k).trim(); int ci = cats.indexOf(c); if (ci < 0) { cats.add(c); members.emplace_back(); ci = cats.size() - 1; } members[(size_t) ci].push_back((int) i); }
        else plain.push_back((int) i);
    }
    juce::Component::SafePointer<FidiuSplitEQAudioProcessorEditor> sp(this);
    auto applyFactory = [sp](int idx) { if (sp == nullptr) return; sp->proc.loadFactoryPreset(idx); if (sp->panelPtr) sp->panelPtr->rebind(); sp->commit(); };
    juce::PopupMenu m;
    for (int i : plain) m.addItem(juce::String(fp[(size_t) i].name), true, i == cur, [applyFactory, i] { applyFactory(i); });
    if (! plain.empty()) m.addSeparator();
    for (int c = 0; c < cats.size(); ++c) {
        juce::PopupMenu sub; bool has = false;
        for (int i : members[(size_t) c]) { const juce::String n(fp[(size_t) i].name); const int k = n.indexOf(" - "); const bool on = i == cur; has |= on;
            sub.addItem(k > 0 ? n.substring(k + 3).trim() : n, true, on, [applyFactory, i] { applyFactory(i); }); }
        m.addSubMenu(cats[c], sub, true, nullptr, has);
    }
    m.addSeparator();
    {   juce::PopupMenu um; const auto files = proc.getUserPresetFiles();
        for (auto& f : files) um.addItem(f.getFileNameWithoutExtension(), true, false, [sp, f] { if (sp == nullptr) return; sp->proc.loadUserPreset(f); if (sp->panelPtr) sp->panelPtr->rebind(); sp->commit(); });
        if (files.isEmpty()) um.addItem(tr("(no user presets yet)", "(\303\256nc\304\203 niciun preset al t\304\203u)"), false, false, nullptr);
        if (!files.isEmpty()) {   // delete a user preset (factory presets are never listed here)
            juce::PopupMenu dm;
            for (auto& f : files) dm.addItem(f.getFileNameWithoutExtension(), true, false, [sp, f] { if (sp == nullptr) return; fidiu::ui::confirmDeleteUserPreset(sp->proc, f, sp->getLookAndFeel(), [sp] { if (sp != nullptr) sp->repaint(); }); });
            um.addSeparator(); um.addSubMenu(tr("Delete...", "\310\230terge..."), dm, true); }
        m.addSubMenu(tr("User", "Utilizator"), um, true); }
    m.addItem(tr("Browse / Search...", "R\304\203sfoie\310\231te / Caut\304\203..."), true, false, [sp] { if (sp != nullptr) sp->showPop(7, sp->pName); });
    m.addSeparator();
    {   // Save overwrites the active USER preset (only offered when it is one); Save as... asks for a name (same window as the preset browser's Save button)
        const auto activeName = proc.getActivePresetDisplayName();
        const bool isUser = activeName.isNotEmpty() && proc.getUserPresetsDir().getChildFile(juce::File::createLegalFileName(activeName.trim()) + ".xml").existsAsFile();
        m.addItem(tr("Save", "Salveaz\304\203"), isUser, false, [sp, activeName] { if (sp == nullptr) return; sp->proc.saveUserPreset(activeName); sp->commit(); });
        m.addItem(tr("Save as...", "Salveaz\304\203 ca..."), true, false, [sp] {
            if (sp == nullptr) return;
            auto* aw = new juce::AlertWindow(tr("Save preset", "Salveaz\304\203 preset"), tr("Preset name", "Nume preset"), juce::MessageBoxIconType::NoIcon);
            aw->setLookAndFeel(&sp->getLookAndFeel());
            aw->addTextEditor("n", sp->proc.getActivePresetDisplayName()); aw->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey)); aw->addButton(tr("Cancel", "Renun\310\233\304\203"), 0, juce::KeyPress(juce::KeyPress::escapeKey));
            aw->enterModalState(true, juce::ModalCallbackFunction::create([sp, aw](int r) { if (r == 1 && sp != nullptr) { sp->proc.saveUserPreset(aw->getTextEditorContents("n")); sp->commit(); } delete aw; }), false); });
    }
    fidiu::ui::showMenuIn(m, juce::PopupMenu::Options().withTargetComponent(&pName).withMinimumWidth(juce::jmax(200, pName.getWidth())));
}

void FidiuSplitEQAudioProcessorEditor::showThemeMenu() {
    showPop(9, bTheme);   // custom glass popover (same style as the preset browser)
}

float FidiuSplitEQAudioProcessorEditor::computeScale() const {
    const int pct = prefs().uiScalePct;
    if (pct > 0) return (float) juce::jlimit(100, 200, pct) / 100.0f;
    // Auto: from the usable height of the display the window is on (logical pixels, so a Windows scaling of 125-150 % is not applied twice); never below 100 %
    const auto& ds = juce::Desktop::getInstance().getDisplays();
    const auto* d = isShowing() ? ds.getDisplayForRect(getScreenBounds()) : ds.getPrimaryDisplay();
    const int H = d != nullptr ? d->userArea.getHeight() : 1080;
    return H < 1600 ? 1.0f : (H < 2000 ? 1.25f : (H < 2600 ? 1.5f : 2.0f));
}

void FidiuSplitEQAudioProcessorEditor::setUiScalePct(int pct) {
    const float os = scale; prefs().uiScalePct = pct; prefs().save();
    const float ns = computeScale();
    if (std::abs(ns - os) < 1e-4f) return;
    const auto* disp = juce::Desktop::getInstance().getDisplays().getDisplayForRect(getScreenBounds());
    const auto area = disp != nullptr ? disp->userArea : juce::Rectangle<int>(0, 0, 1920, 1080);
    const int w = juce::jlimit((int) std::ceil((float) kMinW * ns), juce::jmax(kMinW, juce::jmin(5120, area.getWidth())), (int) std::lround((float) getWidth() * ns / os));   // the window grows / shrinks with the scale: the layout stays the same
    const int h = juce::jlimit((int) std::ceil((float) kMinH * ns), juce::jmax(kMinH, juce::jmin(2880, area.getHeight())), (int) std::lround((float) getHeight() * ns / os));
    if (w == getWidth() && h == getHeight()) resized(); else setSize(w, h);
}

void FidiuSplitEQAudioProcessorEditor::showSizeMenu() {   // window-size presets + interface scale (the window can also be dragged to any size)
    // presets are in logical pixels x the interface scale; Full screen is computed from the usable area of the display the window is on (never fixed values for one monitor)
    const auto* disp = juce::Desktop::getInstance().getDisplays().getDisplayForRect(getScreenBounds());
    const auto area = disp != nullptr ? disp->userArea : juce::Rectangle<int>(0, 0, 1920, 1080);
    auto px = [&](int lw, int lh) { return juce::Point<int>(juce::jlimit((int) std::ceil((float) kMinW * scale), juce::jmax(kMinW, area.getWidth()), (int) std::lround((float) lw * scale)),
                                                             juce::jlimit((int) std::ceil((float) kMinH * scale), juce::jmax(kMinH, area.getHeight()), (int) std::lround((float) lh * scale))); };
    struct Pr { juce::String name; juce::Point<int> sz; };
    const std::vector<Pr> prs = { { tr("Mini", "Mini"), px(kMinW + 40, 440) }, { tr("Medium", "Mediu"), px(1180, 724) }, { tr("Large", "Mare"), px(1381, 776) },
                                  { tr("Full screen", "Ecran complet"), { juce::jlimit((int) std::ceil((float) kMinW * scale), 5120, area.getWidth() - 16), juce::jlimit((int) std::ceil((float) kMinH * scale), 2880, area.getHeight() - 48) } } };
    juce::PopupMenu m; for (const auto& pr : prs) { const int w = pr.sz.x, h = pr.sz.y;
        m.addItem(pr.name + "  (" + juce::String(w) + " x " + juce::String(h) + ")", true, getWidth() == w && getHeight() == h, [sp = juce::Component::SafePointer<FidiuSplitEQAudioProcessorEditor>(this), w, h] { if (sp != nullptr) sp->setSize(w, h); }); }
    m.addSeparator();
    m.addSectionHeader(tr("Interface scale", "Scalare interfa\310\233\304\203"));
    const int cur = prefs().uiScalePct;
    m.addItem(tr("Auto", "Auto") + " (" + juce::String((int) std::lround(computeScale() * 100.0f)) + " %)", true, cur == 0, [sp = juce::Component::SafePointer<FidiuSplitEQAudioProcessorEditor>(this)] { if (sp != nullptr) sp->setUiScalePct(0); });
    for (int pct : { 100, 125, 150, 175, 200 })
        m.addItem(juce::String(pct) + " %", true, cur == pct, [sp = juce::Component::SafePointer<FidiuSplitEQAudioProcessorEditor>(this), pct] { if (sp != nullptr) sp->setUiScalePct(pct); });
    fidiu::ui::showMenuIn(m, juce::PopupMenu::Options().withTargetComponent(&bbSize));
}
