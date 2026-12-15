#pragma once
// The EQ display: grid, analyzer (GPU layer when OpenGL is active), band curves, handles, Spectrum Grab,
// EQ Sketch, curve preview, multi-select, frequency-axis zoom, piano display.  Behaviour mirrors the browser preview.
#include "Widgets.h"
#include "EqMath.h"
#include "SpectrumAnalyzer.h"
#include "SpectrumGL.h"
#include <set>
#include <random>

namespace fidiu::ui {

struct PlotHost {
    std::function<void()> selectionChanged, commit, openDynamics, panelNeedsLayout;
    std::function<juce::Rectangle<int>()> panelScreenArea;   // screen bounds of the band panel when it is open (empty otherwise)
    std::function<void(const juce::String&)> toast, hint;
    std::function<void(int)> setDynCh;                // show Transient (0) / Tonal (1) in the Dynamics window
    std::function<int()> dynCh;                       // 0 = Transient, 1 = Tonal
};

class PlotComponent : public juce::Component {
public:
    static constexpr float kPianoH = 22.0f;
    static constexpr float kRightPad = 16.0f;   // like the 14 px on the left: the plot runs on up to the meters; the dB labels are drawn over its right end (the reference)
    struct BV {
        bool on = false, placed = false, split = false; int type = 0; double freq = 1000, q = 1, tG = 0, nG = 0; int slope = 1;
        bool dTon = false, dNon = false; double grT = 0, grN = 0, rngT = 0, rngN = 0, ceilT = 0, ceilN = 0;
    };

    PlotComponent(FidiuSplitEQAudioProcessor& p, ParamSet& s, SpectrumAnalyzer& a, GLScene& sc, PlotHost h)
        : proc(p), ps(s), analyzer(a), scene(sc), host(std::move(h))
    {
        setWantsKeyboardFocus(true); setOpaque(false);
        setMouseClickGrabsKeyboardFocus(true);
        allocCols();
    }

    // ----- public state used by the editor / panel -----
    int sel = 2;                       // selected band
    uint32_t multi = 0;                // bitmask of selected bands (0 = nothing selected -> band panel hidden)
    bool hasSelection() const noexcept { return multi != 0; }
    void restoreSelection(int s, uint32_t m) { sel = juce::jlimit(0, kNumBands - 1, s); multi = m; if (host.selectionChanged) host.selectionChanged(); }
    void deselect() { if (multi) { multi = 0; if (host.selectionChanged) host.selectionChanged(); } }
    juce::Rectangle<float> plotRect() const { return P(); }
    void setCompact(bool on) { compactWant = on; }
    float rangeBottomYNormal() const { return P().getY() + gainBotNormalPx(); }   // plot-local y of the -R line on the normal (non-compact) scale
    // ---- quick-edit bubble support ----
    bool bubbleShown = false;
    bool suppressHover = false; juce::Point<float> suppressPos;   // set by the editor while / right after a window resize: synthetic mouse moves must not arm hover, Spectrum Grab or the bubble until the mouse really moves
    juce::Rectangle<float> bubbleZone;      // plot-local: bubble + the link between node and bubble (set by the editor); no band preview while the cursor is in it
    bool inBubbleZone() const noexcept { return bubbleShown && hover.inside && bubbleZone.contains(hover.x, hover.y); }
    int createdBand = -1; double createdAt = 0;                       // set when a band is created (double-click / drag / grab / sketch)
    int dragBand() const noexcept { return drag.kind == Drag::Band ? drag.i : -1; }
    bool isPlaced(int i) const noexcept { return i >= 0 && i < kNumBands && bv[(size_t) i].placed; }
    bool grabOrSketch() const noexcept { return grab.on || sketch.on; }
    // frequency / dB under the cursor for the bottom bar ("1.25 kHz   -3.2 dB"); empty when the mouse is not over the graph
    juce::String hoverReadout() const {
        const auto p = P(); if (!hover.inside || drag.active() || hover.x < p.getX() || hover.x > p.getRight() || hover.y < p.getY() || hover.y > p.getBottom()) return {};
        const double f = fOf(hover.x); const float db = std::clamp(dbOf(hover.y), -(float) curRange, (float) curRange);
        return (prefs().piano ? noteName(f) + "  " : fmtHz(f) + "   ") + (db >= 0 ? "+" : "") + juce::String(db, 1) + " dB";
    }
    // every visible node except the bubble's own node: other bands AND the paired Transient / Tonal node of the same band
    std::vector<juce::Point<float>> otherHandlePoints(int band, int stream = -1) const {
        std::vector<juce::Point<float>> v; const auto own = handlePosition(juce::jlimit(0, kNumBands - 1, band), stream);
        for (auto& h : handles()) { if (h.i != band) v.push_back({ h.x, h.y }); else if (std::hypot(h.x - own.x, h.y - own.y) > 3.0f) v.push_back({ h.x, h.y }); }
        return v;
    }
    bool nodeAt(juce::Point<float> pt) const { return hit(pt).valid(); }   // a node (any stream) under the point: the Stereo window stays open on such a click
    bool bandCombined(int band) const { const auto& b = bv[(size_t) juce::jlimit(0, kNumBands - 1, band)]; return hasGain(b.type) && combinedBV(b); }   // the single (yellow) node that moves Transient and Tonal together
    int bubbleCandidate() const {                                    // band whose node is within ~44 px of the cursor
        if (!hover.inside || (grab.on && grab.hov >= 0) || sketch.on) return -1; int best = -1; float bd = 44.0f;
        for (auto& h : handles()) { const float d = std::hypot(h.x - hover.x, h.y - hover.y); if (d < bd) { bd = d; best = h.i; } }
        return best;
    }
    std::atomic<bool> glActive{ false };
    bool grabActive() const noexcept { return grab.on; }
    bool grabPermanent() const noexcept { return grab.perm; }
    bool sketchOn() const noexcept { return sketch.on; }
    const std::array<BV, kNumBands>& bands() const noexcept { return bv; }
    bool isMulti(int i) const noexcept { return (multi >> i) & 1u; }
    // y (plot-local) of the analyzer 0 dB line, used to align the range selector with the "0" label
    float specZeroY() const { return P().getY() + kSpecTopPx; }
    static float specAxisOffset(float H, double db) { return specOffset(H, db); }   // for the level meters (same pixel axis)
    int multiCount() const noexcept { int n = 0; for (int i = 0; i < kNumBands; ++i) n += (int) isMulti(i); return n; }
    // position of the node of one stream (0 Transient, 1 Tonal, -1 combined / no gain)
    juce::Point<float> handlePosition(int band, int stream = -1) const {
        const auto& b = bv[(size_t) band]; const double g = b.type <= 2 ? (stream == 1 ? b.nG : b.tG) * nodeK(b.type) : 0.0;
        return { xOf(b.freq), yOf(g) };
    }
    // stream (0 Transient, 1 Tonal, -1 combined) the quick-edit bubble of this band refers to: the node being dragged, else the node nearest to the cursor
    int bubbleStream(int band) const {
        if (drag.kind == Drag::Band && drag.i == band) return (drag.s == 0 || drag.s == 1) ? drag.s : -1;
        int best = -1; float bd = 1e9f;
        for (auto& h : handles()) if (h.i == band) { const float d = std::hypot(h.x - hover.x, h.y - hover.y); if (d < bd) { bd = d; best = (h.s == 0 || h.s == 1) ? h.s : -1; } }
        return best;
    }
    float xCentre(int band) const { return xOf(bv[(size_t) band].freq); }
    float currentRange() const noexcept { return curRange; }
    bool grabOn() const noexcept { return grab.on; }   // Spectrum Grab is active: the small floating node bubble stays hidden

    void selectOnly(int i) { sel = i; multi = 1u << i; if (host.selectionChanged) host.selectionChanged(); }
    void selectToggle(int i) { if (isMulti(i) && multiCount() > 1) { multi &= ~(1u << i); if (sel == i) { for (int k = 0; k < kNumBands; ++k) if (isMulti(k)) { sel = k; break; } } } else { multi |= (1u << i); sel = i; } if (host.selectionChanged) host.selectionChanged(); }

    void setSketch(bool on) {
        sketch.on = on; sketch.pts.clear(); sketch.drawing = false;
        if (on) exitGrab();
        setMouseCursor(juce::MouseCursor::NormalCursor);   // only the pointing hand differs from the OS cursor
        if (host.hint) host.hint(on ? hintText(3) : hintText(0));
        repaint();
    }
    void togglePiano() { prefs().piano = !prefs().piano; prefs().save(); allocCols(); repaint(); }
    void removeSelected() {
        for (int i = 0; i < kNumBands; ++i) if (isMulti(i)) deleteBand(ps.b[(size_t) i]);
        int first = -1; for (int i = 0; i < kNumBands; ++i) if (ps.b[(size_t) i].on.getBool()) { first = i; break; }
        (void) first; multi = 0; if (host.selectionChanged) host.selectionChanged();
        if (host.commit) host.commit();
    }
    bool enterGrab(bool perm) {
        updateGrabHeld(0.0f, true); const auto pk = findPeaks(); if (pk.empty()) { grabHeld.clear(); return false; }
        captureGrabLayer(); grabCand.clear(); grab.on = true; grab.leaveAt = 0; grab.perm = perm; grab.peaks = pk; grab.x0 = hover.x; grab.y0 = hover.y; grab.hov = -1;
        if (host.hint) host.hint(hintText(2)); repaint(); return true;
    }
    // Live Spectrum Grab (the reference): the spectrum layer follows the analyzer and the peak labels are re-evaluated ~12 x / s. A persistent peak keeps its label (it follows the peak),
    // a new peak fades its label in, a peak that stays gone for ~0.25 s fades out; at most 6 live labels, never closer than ~30 px.
    double grabLastTick = 0, grabLastScan = 0;
    void updateGrabLive(double now) {
        const float dt = grabLastTick > 0 ? (float) std::clamp(now - grabLastTick, 0.0, 100.0) : 16.0f; grabLastTick = now;
        if (!grab.on) { grabLastScan = 0; grabCand.clear(); return; }
        if (drag.active()) return;   // a band dragged out of a peak: the layer stays frozen and is deformed by the band (see grabBump)
        updateGrabHeld(dt, false); captureGrabLayer();
        for (auto& pk : grab.peaks) pk.a = pk.dying ? std::max(0.0f, pk.a - dt / 300.0f) : std::min(1.0f, pk.a + dt / 220.0f);
        grab.peaks.erase(std::remove_if(grab.peaks.begin(), grab.peaks.end(), [](const Peak& q) { return q.dying && q.a <= 0.0f; }), grab.peaks.end());
        if (now - grabLastScan < 80.0) return; grabLastScan = now;
        // labels: up at once, down slowly (~1 s) so they do not bob; a label dies only when its peak is gone ~1.5 s
        const int hovI = (grab.hov >= 0 && grab.hov < (int) grab.peaks.size()) ? grab.peaks[(size_t) grab.hov].i : -1;
        // labels near the cursor (and further ahead in its direction of travel) are protected: they are neither dropped nor replaced while the cursor is on its way to them
        const float curDx = hover.inside ? hover.x - grabPrevCurX : 0.0f; if (hover.inside) { if (std::abs(curDx) > 3.0f) grabCurDir = curDx > 0.0f ? 1 : -1; grabPrevCurX = hover.x; } else grabCurDir = 0;
        auto nearCursor = [&](float x) { if (!hover.inside) return false; const float d = x - hover.x; const float ahead = grabCurDir == 0 ? 150.0f : (d * (float) grabCurDir > 0.0f ? 260.0f : 150.0f); return std::abs(d) <= ahead; };
        auto np = findPeaks(16); std::vector<char> used(np.size(), 0); const int tol = 7;   // all peaks (not only the 6 strongest): a labelled peak keeps its label when the ranking changes
        // the reference calm: a label follows its peak slowly (1 column per scan), its text only changes on > 1.5 % drift, it survives >= ~1.5 s, and a new peak needs ~0.4 s before it gets a label
        for (auto& e : grab.peaks) {
            if (e.dying) continue; int bj = -1, bd = 1 << 30;
            for (size_t j = 0; j < np.size(); ++j) { const int d = std::abs(np[j].i - e.i); if (!used[j] && d <= tol && d < bd) { bd = d; bj = (int) j; } }
            ++e.life;
            if (bj >= 0) {
                used[(size_t) bj] = 1; const int d = np[(size_t) bj].i - e.i; if (std::abs(d) >= 2) e.i += d > 0 ? 1 : -1;
                { const float df = np[(size_t) bj].v - e.v; if (std::abs(df) > 1.5f) e.v += (df > 0.0f ? 0.27f : 0.077f) * df; } e.q = np[(size_t) bj].q; e.miss = 0;
                const float nf = (float) colF[(size_t) std::clamp(e.i, 0, cols - 1)]; e.f = nf; if (e.tf <= 0.0f || std::abs(nf / e.tf - 1.0f) > 0.015f) e.tf = nf;
            } else { { const auto& hv_ = ((int) grabHeld.size() >= cols) ? grabHeld : dO; const float hv = hv_[(size_t) std::clamp(e.i, 0, cols - 1)]; e.v = std::isfinite(hv) ? hv : e.v; } if (nearCursor(peakXY(e).x)) e.miss = 0; else if (++e.miss >= 19) e.dying = true; }
        }
        auto farFromLabels = [&](int ci) { for (auto& e : grab.peaks) if (!e.dying && std::abs(e.i - ci) < 30) return false; return true; };
        for (auto& c : grabCand) c.dying = true;   // dying = "not seen in this scan" for candidates
        std::vector<float> proms; for (auto& n : np) proms.push_back(n.prom); std::sort(proms.begin(), proms.end(), std::greater<float>()); const float promMin = proms.size() > 5 ? proms[4] : 0.0f;   // new labels only for the 6 most prominent
        for (size_t j = 0; j < np.size(); ++j) {
            if (used[j] || np[j].prom < promMin || !farFromLabels(np[j].i)) continue; Peak* m = nullptr; int bd = 1 << 30;
            for (auto& c : grabCand) { const int d = std::abs(c.i - np[j].i); if (d <= tol && d < bd) { bd = d; m = &c; } }
            if (m) { const int l = m->life; *m = np[j]; m->life = l + 1; m->miss = 0; m->dying = false; }
            else { auto n = np[j]; n.life = 1; n.miss = 0; n.dying = false; grabCand.push_back(n); }
        }
        for (auto& c : grabCand) if (c.dying) ++c.miss;
        grabCand.erase(std::remove_if(grabCand.begin(), grabCand.end(), [](const Peak& c) { return c.dying && c.miss >= 3; }), grabCand.end());
        std::sort(grabCand.begin(), grabCand.end(), [](const Peak& a, const Peak& b) { return a.v > b.v; });
        int alive = 0; for (auto& e : grab.peaks) if (!e.dying) ++alive;
        for (size_t ci = 0; ci < grabCand.size();) {
            auto& c = grabCand[ci]; bool promoted = false;
            if (c.life >= 3 && !c.dying && farFromLabels(c.i)) {
                if (alive >= 5) { Peak* w = nullptr; for (auto& e : grab.peaks) if (!e.dying && !nearCursor(peakXY(e).x) && e.life >= 8 && (!w || e.v < w->v)) w = &e; if (w && c.life >= 8 && c.v >= w->v + 6.0f) { w->dying = true; --alive; } }   // a challenger needs ~0.6 s and +6 dB
                if (alive < 5) { auto n = c; n.a = 0.0f; n.miss = 0; n.dying = false; n.life = 0; n.tf = n.f; grab.peaks.push_back(n); ++alive; promoted = true; }
            }
            if (promoted) grabCand.erase(grabCand.begin() + (long) ci); else ++ci;
        }
        std::sort(grab.peaks.begin(), grab.peaks.end(), [](const Peak& a, const Peak& b) { return a.i < b.i; });
        grab.hov = hover.inside ? peakAt({ hover.x, hover.y }, hovI) : -1;
    }
    void exitTempGrab() { if (grab.on && !grab.perm) exitGrab(); }
    void exitGrab() { grabGhost.on = false; if (!grab.on) return; grabHeld.clear(); grab.on = false; grab.perm = false; grab.peaks.clear(); if (host.hint) host.hint(hintText(0)); repaint(); }
    void resetView() { setView(10.0, kViewMaxHz); calcColF(); }

    juce::String hintText(int k) const {
        switch (k) {
            case 1: return tr("Drag: frequency + gain  -  Scroll: Q  -  Right-click: menu", "Trage: frecven\310\233\304\203 + c\303\242\310\231tig  -  Rotiț\304\203: Q  -  Click-dreapta: meniu");
            case 2: return tr("SPECTRUM GRAB: drag a labelled peak to create a Bell", "SPECTRUM GRAB: trage un v\303\242rf etichetat ca s\304\203 creezi un Bell");
            case 3: return tr("EQ SKETCH: draw the curve you want, left to right", "EQ SKETCH: deseneaz\304\203 curba dorit\304\203, de la st\303\242nga la dreapta");
            default: return tr("Double-click: add band  -  Hold still on the spectrum: Grab  -  Scroll: Q  -  Right-click: menu",
                               "Dublu-click: adaug\304\203 band\304\203  -  Treci nemi\310\231cat peste spectru: Grab  -  Rotiț\304\203: Q  -  Click-dreapta: meniu");
        }
    }

    // ================================ timer tick (message thread, ~60 Hz) ================================
    // below -72 dB the display value falls 3x faster (the analyzer floor sits near -78 and would otherwise rest as a flat line), so a cut / empty region leaves through the bottom edge instead of resting on a flat floor line
    static float softFloor(float v) noexcept { return v; }   // identity: the old x3 knee below -72 dB (tuned for the shallow Hann spectrum) is no longer needed and hid the HF noise floor
    std::atomic<bool> isShuttingDown{ false };   // set by the editor destructor: tick() stops at once
    void tick() {
        if (isShuttingDown.load(std::memory_order_acquire)) return;
        fidiu::ui::pp::Scope _pp(fidiu::ui::pp::Tick);
        if (suppressHover) { hover.inside = false; hover.h = Handle{}; hover.curve = false; hover.overHandle = false; tip = {}; }
        readBands();
        analyzer.read(snapData);
        updateSpectra();
        computeCurves();
        const float tgtR = targetRange(); gridTgt = tgtR;
        { const float tm = compactWant ? 1.0f : 0.0f; compactMix += (tm - compactMix) * 0.2f; if (std::abs(tm - compactMix) < 0.004f) compactMix = tm; }
        curRange += (tgtR - curRange) * (prefs().rangeMode == 0 ? 0.12f : 0.5f);
        gDisplayRange.store(tgtR, std::memory_order_relaxed);
        if (std::abs(tgtR - curRange) < 0.01f) curRange = tgtR;
        const double now = juce::Time::getMillisecondCounterHiRes();
        if (hover.inside && !drag.active() && !bgPress.active && !grab.on && !sketch.on && prefs().grabOn && prefs().anPost
            && now - hover.lastMove > 420.0 && now - lastGrabExit > 700.0 && !fidiu::ui::isMenuOpen() && !fidiu::ui::menuClosedWithin(900.0) && !hover.overHandle && hover.y > P().getY() + P().getHeight() * 0.50f) {   // ~400 ms still, lower half of the plot only
            enterGrab(false);
        }
        if (bgPress.active && !bgPress.moved && now - bgPress.t0 > 650.0 && prefs().grabOn && !fidiu::ui::isMenuOpen()) {
            if (enterGrab(true)) { bgPress.active = false; }
        }
        hasSignal = snapData.hasAudio;
        updateAnim(now);
        if (grab.on && !grab.perm && grab.leaveAt > 0 && now > grab.leaveAt && grab.hov < 0) { exitGrab(); lastGrabExit = now; }
        updateGrabLive(now);
        pushScene();
        {   // repaint budget: full rate while anything moves (pointer over the graph, drag, animations, live dynamics); otherwise 30 Hz (CPU painting with audio) or 15 Hz (idle / GPU spectrum). Param changes still show within ~70 ms
            bool anyDyn = false; for (int i = 0; i < kNumBands && !anyDyn; ++i) anyDyn = bv[(size_t) i].on && (bv[(size_t) i].dTon || bv[(size_t) i].dNon);
            const bool interact = drag.active() || bgPress.active || grab.on || sketch.on || hover.inside || grabA > 0.003f || prev.alpha > 0.001f
                                  || std::abs(tgtR - curRange) > 0.0f || compactMix != (compactWant ? 1.0f : 0.0f);
            const bool dynLive = anyDyn && snapData.hasAudio && !prefs().reducedAnim;   // live gain-reduction animation (node arcs, ribbons)
            const bool onGpu = glActive.load();
            // CPU painting: the plot is rendered into a cached image. Sibling components that overlap it (the band panel's live gain-reduction ring, the meters) repaint 15-60x/s and used to re-run
            // the whole plot paint for their small dirty rectangles; now those only blit the cached image, and the real paint runs at the rate chosen below. GPU mode is untouched.
            { const bool wantBuf = !onGpu; if (wantBuf != bufferedNow) { bufferedNow = wantBuf; setBufferedToImage(wantBuf); repaint(); } }
            const bool focused = windowFocused.load(std::memory_order_relaxed);
            int every;
            // CPU painting runs on the host's UI thread (in FL it is FL's own): 60 fps only while something is dragged, 30 fps with focus, ~10-12 fps without focus
            if (onGpu) every = (interact || dynLive) ? 1 : 4;                          // GPU spectrum: unchanged
            else if (drag.active() || sketch.on) every = 1;
            else if (interact) every = focused ? 2 : 5;
            else if (dynLive) every = focused ? 3 : 5;                                  // only the live gain-reduction moves: ~16-20 fps
            else every = snapData.hasAudio ? (focused ? 3 : 5) : 6;
            if (fidiu::ui::pp::on()) { fidiu::ui::pp::stGpu() = onGpu ? 1 : 0; fidiu::ui::pp::stFocus() = focused ? 1 : 0; fidiu::ui::pp::stEvery() = every; }
            if (++repaintDiv >= every) { repaintDiv = 0; repaint(); }
        }
    }
    int repaintDiv = 0;
    bool bufferedNow = false;   // CPU mode: the plot paints into a cached image (see tick)
    std::atomic<bool> windowFocused{ true };   // set by the editor (watchFocus): false while another window (the DAW, another plug-in) has the keyboard focus

    // =================================== layout ===================================
    void resized() override { allocCols(); }
    juce::Rectangle<float> P() const {
        const float b = 26.0f + (prefs().piano ? kPianoH : 0.0f);
        return { 14.0f, 34.0f, (float) getWidth() - 14.0f - kRightPad, (float) getHeight() - 34.0f - b };
    }

    // =================================== painting ===================================
    void paint(juce::Graphics& g) override {
        fidiu::ui::pp::Scope _pp(fidiu::ui::pp::Plot);
        const auto& pl = pal();
        const auto p = P();
        const bool gl = glActive.load();
        { fidiu::ui::pp::Scope _s(fidiu::ui::pp::SecBg); drawStaticLayers(g, gl); }
        { fidiu::ui::pp::Scope _s(fidiu::ui::pp::SecGrid); drawGridHover(g); if (!prefs().reducedAnim) drawGridGlow(g); }
        g.saveState(); g.reduceClipRegion(p.toNearestInt());
        const auto aud = ps.g.audition.getInt();
        const bool dimN = aud == 1, dimT = aud == 2;
        const auto& pr = prefs();
        {
        fidiu::ui::pp::Scope _s(fidiu::ui::pp::SecPre);
        if (!gl && pr.anPre && specAlive && cleanMain()) fillSpectrum(g, dPre, juce::Colours::white, 0.0f, 0.30f, 1.1f, 0.0f);
        else if (!gl && pr.anPre && specAlive) {
            if (pr.showN) fillSpectrum(g, dN, tonalColour(pl), dimN ? 0.02f : 0.045f, dimN ? 0.08f : 0.22f, 1.1f, 0.0f);
            if (pr.showT) fillSpectrum(g, dT, transColour(pl), dimT ? 0.02f : 0.045f, dimT ? 0.08f : 0.22f, 1.1f, 0.0f);
        }
        }
        if (grabA > 0.003f) { juce::Graphics::ScopedSaveState ss(g); g.setColour(juce::Colours::black.withAlpha(0.16f * grabA)); g.fillRect(p); }   // Grab: discreetly darken the area behind the spectrum
        if (ps.g.maskingOn.getBool() && pr.anSC) drawMasking(g);
        {
        fidiu::ui::pp::Scope _s(fidiu::ui::pp::SecSpec);
        if (!gl && pr.anPost && pr.anPeak && specAlive && cleanMain()) fillSpectrum(g, dPeak, juce::Colours::white, 0.0f, 0.42f, 1.0f, 0.0f);
        if (!gl && pr.anPost && specAlive) fillSpectrum(g, dO, specOutColour(pl), 0.06f * (1.0f - 0.45f * grabA), 0.42f * (1.0f - 0.45f * grabA), 1.1f, 0.5f);
        if (grabA > 0.003f && grabLayerOk && pr.anPost) drawGrabLayer(g);   // frozen layer grows over the (still running) live spectrum, CPU and GPU path alike
        }
        const float dimAll = 1.0f - 0.72f * grabA;
        g.setOpacity(dimAll);
        const bool bypass = fidiu::GlobalTrackingBypassBus::state().load(std::memory_order_relaxed);
        {
        fidiu::ui::pp::Scope _s(fidiu::ui::pp::SecCurves);
        { fidiu::ui::pp::Scope _sb(fidiu::ui::pp::SecBand); for (int i = 0; i < kNumBands; ++i) if (isMulti(i) && bv[(size_t) i].on) fillBand(g, i); }
        const float bp = bypass ? 0.25f : 1.0f;
        {
        fidiu::ui::pp::Scope _sm(fidiu::ui::pp::SecMain);
        // With dynamics active the THICK curve is the live response (it oscillates between the nodes and the Range markers); the static curve becomes a thin line under it and the nodes sit on that thin line
        bool dynActive = false; for (auto& b : bv) if (b.on && (b.dTon || b.dNon)) { dynActive = true; break; }
        const auto& mT = dynActive ? liveFullT : curT; const auto& mN = dynActive ? liveFullN : curN;
        if (dynActive && !bypass && !pr.reducedAnim) {
            if (pr.showN && pr.showT) strokeSplit(g, pl, bp * dimAll * 0.6f, false, curT, curN, 0.7f, false);
            else if (pr.showN) strokeCurve(g, curN, tonalColour(pl), 0.7f, bp * dimAll * 0.6f, false, false);
            else if (pr.showT) strokeCurve(g, curT, transColour(pl), 0.7f, bp * dimAll * 0.6f, false, false);
        }
        if (pr.showN && pr.showT) strokeSplit(g, pl, bp * dimAll, bypass, mT, mN);   // one main curve that splits into Transient / Tonal only where the shape lives
        else if (pr.showN) strokeCurve(g, mN, tonalColour(pl), 1.7f, bp * dimAll, bypass, !bypass, 0.06f);
        else if (pr.showT) strokeCurve(g, mT, transColour(pl), 1.7f, bp * dimAll, bypass, !bypass, 0.07f);
        }
        // Dynamic Range of the selected band: a thin dotted line in the band colour through the Range markers (Transient / combined = dashes, Tonal = dots); only the thick curve moves
        if (!bypass && !pr.reducedAnim && sel >= 0 && sel < kNumBands && isMulti(sel) && bv[(size_t) sel].on) { fidiu::ui::pp::Scope _sr(fidiu::ui::pp::SecRib); drawRangeDots(g, sel, pl, dimAll); }
        }
        g.setOpacity(1.0f);
        drawPreview(g);
        g.restoreState();
        drawPiano(g);
        g.setOpacity((bypass ? 0.35f : 1.0f) * (1.0f - 0.70f * grabA));
        { fidiu::ui::pp::Scope _s(fidiu::ui::pp::SecNodes); drawHandles(g); }
        g.setOpacity(1.0f);
        drawGrab(g);
        if (rectSel.active) { g.setColour(juce::Colours::white.withAlpha(0.08f)); g.fillRect(rectSel.r()); g.setColour(juce::Colours::white.withAlpha(0.5f)); g.drawRect(rectSel.r(), 1.0f); }
        if (sketch.on && sketch.pts.size() > 1) {
            SPath sp; for (size_t k = 0; k < sketch.pts.size(); ++k) pLine(sp, sketch.pts[k].x, sketch.pts[k].y);
            g.setColour(pl.amber.withAlpha(0.25f)); g.strokePath(sp, juce::PathStrokeType(8.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour(pl.amber); g.strokePath(sp, juce::PathStrokeType(3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        if (tip.isNotEmpty()) drawTip(g);
    }

    // =================================== interaction ===================================
    void mouseMove(const juce::MouseEvent& e) override { onMove(e); }
    void mouseEnter(const juce::MouseEvent& e) override { onMove(e); }
    void mouseExit(const juce::MouseEvent&) override {
        hover.inside = false;
        if (!drag.active()) { tip = {}; piano.hover = -1; hover.h = Handle{}; hover.curve = false; if (grab.on && !grab.perm && grab.leaveAt == 0) grab.leaveAt = juce::Time::getMillisecondCounterHiRes() + 1600.0; }
    }
    void mouseDown(const juce::MouseEvent& e) override {
        suppressHover = false;
        // a click that closes a menu ONLY closes it: no Spectrum Grab, no new band, no drag (also covers the click that arrives a few ms after the menu closed itself)
        const bool closesMenu = fidiu::ui::isMenuOpen() || fidiu::ui::menuClosedWithin(300.0);
        juce::PopupMenu::dismissAllActiveMenus();
        ctxPending = false;
        if (closesMenu) { swallowClick = true; bgPress.active = false; return; }
        swallowClick = false;
        grabKeyboardFocus();
        const auto pt = e.position; const auto p = P();
        // right-click: the menu opens on the button RELEASE (mouseUp), so the release of the click can never reach / dismiss the freshly opened menu
        if (e.mods.isPopupMenu()) {
            ctxPending = true; ctxPos = pt; ctxScreen = { e.getScreenX(), e.getScreenY() }; return;
        }
        const float axisTop = p.getBottom() + (prefs().piano ? kPianoH : 0.0f);
        if (pt.y > axisTop && pt.x >= p.getX() && pt.x <= p.getRight()) { drag.kind = Drag::Zoom; drag.x0 = pt.x; drag.y0 = pt.y; drag.v0 = VF0; drag.v1 = VF1; drag.fc = fOf(pt.x); return; }
        if (prefs().piano && pt.y >= p.getBottom() && pt.x >= p.getX() && pt.x <= p.getRight()) {
            const double m = std::round(hz2midi(fOf(pt.x))); ps.b[(size_t) sel].freq.commit((float) std::clamp(midi2hz(m), 10.0, 30000.0)); if (host.commit) host.commit(); return;
        }
        if (grab.on) { const int k = peakAt(pt); if (k >= 0) startGrabDrag(k, pt); else exitGrab(); return; }
        if (sketch.on) { sketch.pts.clear(); sketch.pts.push_back(pt); sketch.drawing = true; return; }
        { const auto rm = rangeMarkAt(pt); if (rm.valid() && !e.mods.isAltDown()) { startRangeDrag(rm, pt); return; } }   // Dynamic Range marker: vertical drag
        // Alt+click on a (non stacked) handle = bypass band
        { const auto sm = stackMarkerAt(pt);   // diamond / dot beside two stacked nodes of one split band: ONLY that stream follows the drag
          if (sm.i >= 0 && !e.mods.isAltDown()) {
            selectOnly(sm.i); touchStamp[(size_t) sm.i] = ++touchCounter; if (host.setDynCh) host.setDynCh(sm.s);
            Handle hh; hh.i = sm.i; hh.s = sm.s; hh.x = sm.nodeY >= 0 ? pt.x - (pt.x - sm.x) : sm.x; hh.x = sm.x + (sm.s == 0 ? 15.0f : -15.0f); hh.y = sm.y; hh.stacked = false;
            beginBandDrag(hh, pt, e); drag.mode = sm.s == 0 ? 'T' : 'N'; drag.s = sm.s; rotateTo = -1; return; } }
        const auto h = hit(pt); rotateTo = -1;
        if (h.valid()) {
            if (h.i == sel && isMulti(h.i) && multiCount() == 1 && !e.mods.isAnyModifierKeyDown()) {   // clicking the node that is already on top: a plain click (no drag) rotates to the band underneath
                const auto ov = overlapped(h); if (!ov.empty()) { int nx = -1; for (int o : ov) if (bv[(size_t) o].freq >= bv[(size_t) h.i].freq && o != h.i) { nx = o; break; } rotateTo = nx >= 0 ? nx : ov.front(); }
            }
            touchStamp[(size_t) h.i] = ++touchCounter;
            if (e.mods.isAltDown() && e.mods.isCtrlDown()) { auto& b = ps.b[(size_t) h.i]; setBandType(b, (b.type.getInt() + 1) % 6); selectOnly(h.i); if (host.commit) host.commit(); return; }
            if (e.mods.isAltDown() && !e.mods.isCtrlDown() && !h.stacked) { auto& b = ps.b[(size_t) h.i]; toggleBandOn(b); selectOnly(h.i); if (host.commit) host.commit(); return; }
            if (e.mods.isCtrlDown() || e.mods.isCommandDown()) selectToggle(h.i);
            else if (!isMulti(h.i)) selectOnly(h.i); else { sel = h.i; if (host.selectionChanged) host.selectionChanged(); }
            if ((h.s == 0 || h.s == 1) && host.setDynCh) host.setDynCh(h.s);   // the inspector follows the clicked stream (a combined node edits both)
            beginBandDrag(h, pt, e);
            return;
        }
        {   // diamond / dot of a combined node: the band switches to split mode and ONLY that stream follows the drag
            const auto cm = combMarkerAt(pt);
            if (cm.i >= 0) {
                ps.b[(size_t) cm.i].split.commitBool(true); selectOnly(cm.i); if (host.setDynCh) host.setDynCh(cm.s);
                Handle hh; hh.i = cm.i; hh.s = cm.s; hh.x = cm.x; hh.y = cm.nodeY; hh.stacked = false;
                beginBandDrag(hh, pt, e); drag.mode = cm.s == 0 ? 'T' : 'N'; drag.s = cm.s; return;
            }
        }
        {   // grab a split marker: the band is created at the ring and ONLY its Transient (diamond) or Tonal (dot) gain follows the drag
            const int mk = markerAt(pt);
            if (mk >= 0) {
                const int i = spawn({ prev.lx, prev.ly }, false, e.mods.isAltDown()); if (i < 0) return;
                selectOnly(i); ps.b[(size_t) i].split.commitBool(true); prev.lock = false; prev.lockA = 0.0f;   // a band created from a marker is split from the start
                Drag d; d.kind = Drag::Band; d.i = i; d.created = true; d.moved = false; d.mode = mk == 0 ? 'T' : 'N'; d.s = mk; d.dx = 0; d.dy = pt.y - yOf(0.0f);
                d.f0 = bv[(size_t) i].freq; drag = d; openGestures(i, {}); return;
            }
        }
        if (p.contains(pt) && curveHit(pt)) {
            const int i = spawn(pt, false, e.mods.isAltDown()); if (i < 0) return;
            selectOnly(i);
            Drag d; d.kind = Drag::Band; d.i = i; d.created = true; d.moved = false;
            d.mode = prefs().showT && prefs().showN ? 'B' : (prefs().showT ? 'T' : 'N'); d.s = d.mode == 'N' ? 1 : 0; d.dx = 0; d.dy = pt.y - yOf(0.0f);
            d.f0 = bv[(size_t) i].freq; drag = d; openGestures(i, {}); return;
        }
        if (p.contains(pt)) { bgPress = { true, false, pt, juce::Time::getMillisecondCounterHiRes(), e.mods.isCtrlDown() || e.mods.isCommandDown() }; }
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (suppressHover) {
            if (e.getScreenPosition().toFloat().getDistanceFrom(suppressPos) < 4.0f) { hover.inside = false; return; }
            suppressHover = false;
        }
        const auto pt = e.position; const auto p = P(); setHoverPos(pt);
        if (drag.kind == Drag::Zoom) {
            const float dy = pt.y - drag.y0, dx = pt.x - drag.x0;
            const double span0 = std::log(drag.v1 / drag.v0), span = std::clamp(span0 * std::pow(2.0, dy / 130.0), std::log(2.0), std::log(kViewMaxHz / 10.0));
            const double frac = std::log(drag.fc / drag.v0) / span0;
            double l0 = std::log(drag.fc) - frac * span - dx / p.getWidth() * span;
            l0 = std::clamp(l0, std::log(10.0), std::log(kViewMaxHz) - span);
            setView(std::exp(l0), std::exp(l0 + span)); calcColF(); return;
        }
        if (drag.kind == Drag::Range) { drag.moved = true; dragRange(pt); return; }
        if (drag.kind == Drag::Band) {
            drag.moved = true; dragBand(pt); return;
        }
        if (bgPress.active) {
            if (!bgPress.moved && pt.getDistanceFrom(bgPress.p0) > 5.0f) bgPress.moved = true;
            if (bgPress.moved) rectSel = { true, bgPress.p0, pt };
            return;
        }
        if (sketch.drawing) { if (pt.getDistanceFrom(sketch.pts.back()) > 3.0f) sketch.pts.push_back(pt); return; }
    }
    // Focus moved to another window mid-gesture: drop the drag state and close any host change-gestures (no mouse-up will arrive).
    void cancelInteraction() { grabGhost.on = false; drag = {}; bgPress.active = false; rectSel.active = false; sketch.drawing = false; tip = {}; closeGestures(); }
    ~PlotComponent() override { closeGestures(); }
    void mouseUp(const juce::MouseEvent&) override {
        if (swallowClick) { swallowClick = false; ctxPending = false; return; }
        if (ctxPending) { ctxPending = false; showContext(ctxPos, ctxScreen); return; }
        if (drag.kind == Drag::Zoom) { drag = {}; return; }
        if (drag.kind == Drag::Range) { const auto d = drag; drag = {}; closeGestures(); tip = {}; if (d.moved && host.commit) host.commit(); return; }
        if (drag.kind == Drag::Band) {
            const auto d = drag; drag = {}; closeGestures(); tip = {};
            if (!d.moved && !d.created && rotateTo >= 0 && bv[(size_t) rotateTo].placed) { const int r = rotateTo; rotateTo = -1; touchStamp[(size_t) r] = ++touchCounter; selectOnly(r); return; }
            rotateTo = -1;
            if (d.moved || d.created) if (host.commit) host.commit();
            if (d.fromGrab) { grabGhost.on = false; if (!grab.perm) { exitGrab(); } else { grab.peaks = findPeaks(); captureGrabLayer(); grab.on = true; } }
            return;
        }
        if (sketch.drawing) { sketch.drawing = false; const int n = fitSketch(sketch.pts); sketch.pts.clear(); if (n) setSketch(false); return; }
        if (bgPress.active) {
            const auto b = bgPress; bgPress.active = false;
            if (b.moved && rectSel.active) {
                const auto r = rectSel.r(); rectSel = {};
                if (!b.add) multi = 0;
                for (auto& h : handles()) if (r.contains(h.x, h.y)) multi |= (1u << h.i);
                if (multi && !isMulti(sel)) for (int i = 0; i < kNumBands; ++i) if (isMulti(i)) { sel = i; break; }
                if (host.selectionChanged) host.selectionChanged();
            } else if (!b.add) { multi = 0; if (host.selectionChanged) host.selectionChanged(); }
            rectSel = {};
        }
    }
    void mouseDoubleClick(const juce::MouseEvent& e) override {
        const auto pt = e.position; const auto p = P();
        if (pt.y > p.getBottom() + (prefs().piano ? kPianoH : 0.0f)) { resetView(); return; }
        if (rangeMarkAt(pt).valid()) return;   // double-click on the Dynamic Range marker: nothing (no new band under it)
        const auto h = hit(pt);
        if (h.valid()) { auto& b = ps.b[(size_t) h.i]; if (h.s == 0 || h.s == 3 || h.stacked) b.tGain.commit(0.0f); if (h.s == 1 || h.s == 3 || h.stacked) b.nGain.commit(0.0f); if (host.commit) host.commit(); return; }
        if (!p.contains(pt)) return;
        const int i = spawn(pt, !previewShelfZone(pt.x, pt.y), e.mods.isAltDown()); if (i < 0) return;
        const float db = std::clamp(std::round(dbOf(pt.y) * 10.0f) / 10.0f, -30.0f, 30.0f);
        auto& b = ps.b[(size_t) i];
        if (b.type.getInt() <= 2) { b.tGain.commit(prefs().showT ? db : 0.0f); b.nGain.commit(prefs().showN ? db : 0.0f); }
        selectOnly(i); if (host.commit) host.commit();
    }
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override {
        const auto h = hit(e.position); int target = h.valid() ? h.i : -1;
        if (target < 0 && hover.inside) target = bandNear(e.position.x);
        if (target < 0) return;
        if (!isMulti(target)) selectOnly(target);
        sel = target; auto& b = ps.b[(size_t) target]; const int dir = w.deltaY > 0 ? 1 : -1; const int type = b.type.getInt();
        if (e.mods.isAltDown()) {
            auto& D = host.dynCh && host.dynCh() == 1 ? b.dynN : b.dynT; D.on.begin(); D.on.set(1.0f); D.on.end();
            D.range.commit(std::clamp(D.range.get() + dir * 0.5f, -30.0f, 30.0f));   // signed Range: wheel up = towards expansion
            if (isCombined(target)) { auto& O = &D == &b.dynT ? b.dynN : b.dynT; O.on.commitBool(true); O.range.commit(D.range.get()); }
            if (host.openDynamics) host.openDynamics();
        } else if (e.mods.isCtrlDown() || e.mods.isCommandDown()) {
            if (hasGain(type)) { if (prefs().showT) b.tGain.commit(std::clamp(b.tGain.get() + dir * 0.5f, -30.0f, 30.0f)); if (prefs().showN) b.nGain.commit(std::clamp(b.nGain.get() + dir * 0.5f, -30.0f, 30.0f)); }
        } else if (type == 3 || type == 4) b.slope.commit((float) eq::slopeStep(b.slope.getInt(), dir));
        else {
            const float o = b.q.get(), nq = std::clamp(o * std::pow(1.18f, (float) dir), 0.0316f, 31.6f); b.q.commit(nq);
            for (int i = 0; i < kNumBands; ++i) if (isMulti(i) && i != target) ps.b[(size_t) i].q.commit(std::clamp(ps.b[(size_t) i].q.get() * (nq / o), 0.0316f, 31.6f));
        }
        if (host.commit) host.commit();
    }
    void stepFreq(int d) {   // previous / next placed band in FREQUENCY order (Tab / Shift+Tab and the inspector arrows share it)
        std::vector<int> on; for (int i = 0; i < kNumBands; ++i) if (bv[(size_t) i].placed) on.push_back(i);
        if (on.empty()) return; std::sort(on.begin(), on.end(), [this](int a, int b) { return bv[(size_t) a].freq < bv[(size_t) b].freq; });
        int k = 0; for (size_t j = 0; j < on.size(); ++j) if (on[j] == sel) k = (int) j;
        k = (k + d + (int) on.size()) % (int) on.size(); selectOnly(on[(size_t) k]); touchStamp[(size_t) on[(size_t) k]] = ++touchCounter;
    }
    bool keyPressed(const juce::KeyPress& k) override {
        if (k.getKeyCode() == juce::KeyPress::tabKey && !k.getModifiers().isCtrlDown() && !k.getModifiers().isAltDown()) { stepFreq(k.getModifiers().isShiftDown() ? -1 : 1); return true; }
        if (k.getKeyCode() >= '1' && k.getKeyCode() <= '8' && !k.getModifiers().isAnyModifierKeyDown()) { const int i = k.getKeyCode() - '1'; if (bv[(size_t) i].placed) selectOnly(i); return true; }
        if (k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey) { removeSelected(); return true; }
        if (k == juce::KeyPress::escapeKey) { if (grab.on) exitGrab(); if (sketch.on) setSketch(false); return true; }
        return false;
    }

    // clipboard shared by band menus
    std::function<void(const juce::MouseEvent&)> extraBgMenu;

private:
    FidiuSplitEQAudioProcessor& proc; ParamSet& ps; SpectrumAnalyzer& analyzer; GLScene& scene; PlotHost host;
    std::array<BV, kNumBands> bv;
    SpectrumAnalyzer::Snapshot snapData;
    std::array<double, kNumBands> smGrT{}, smGrN{}; double smGrMs = 0.0;   // gain reduction smoothed for display: ~15 ms attack, ~70 ms release
    int cols = 2; std::vector<double> colF; std::vector<float> tiltA, specT, specN, specP, specPre, specPost, specPeak, dPeak, dPre, dT, dN, dO, dP, curT, curN, liveT, liveN, liveC, liveFullT, liveFullN;
    static constexpr double kViewMaxHz = 30000.0;   // the plot reaches 30 kHz like the reference (no labels / grid / spectrum above 20 kHz); parameters and nodes stay within 10 Hz - 20 kHz
    double VF0 = 10.0, VF1 = kViewMaxHz, LR = std::log(kViewMaxHz / 10.0);
    float curRange = 6.0f;
    float compactMix = 0.0f; bool compactWant = false;
    float gridTgt = 6.0f;   // the range the display is heading for: the gain labels follow it (not the animated value), so they never flip mid-glide
    // Gain labels: 3 dB -> every 1 (-3..+3); 6 dB -> every 1 (-6..+6); 12 dB -> every 3 (-12..+12); 30 dB and the 36 dB tier (a band past +-30) -> every 10 (-30..+30)
    int gridStep() const noexcept { return gridTgt <= 6.5f ? 1 : (gridTgt <= 12.5f ? 3 : 10); }
    double sr() const { return proc.getSampleRateSafe(); }

    struct Handle { int i = -1, s = 0; float x = 0, y = 0; bool stacked = false; bool valid() const { return i >= 0; } };
    struct Peak { int i; float f, v, q; float a = 1.0f; int miss = 0; bool dying = false; float tf = 0.0f; int life = 100; float prom = 0.0f; };   // a = label opacity (live Grab: fades in / out), miss = consecutive updates without a matching peak
    std::vector<float> grabHeld, grabAge;   // Spectrum Grab spectrum = max-hold of the live curve (2 s hold, then 6 dB/s): outline and peaks come from it, like the reference
    float grabPrevCurX = 0.0f; int grabCurDir = 0;
    std::vector<Peak> grabCand;   // new peaks waiting (>= ~0.4 s) before they get a label
    struct Drag {
        enum Kind { None, Band, Zoom, Range } kind = None; int i = 0, s = 0; char mode = 'S'; float dx = 0, dy = 0, g0 = 0, t0 = 0, n0 = 0, x0 = 0, y0 = 0; double f0 = 1000, v0 = 10, v1 = 20000, fc = 1000;
        bool moved = false, created = false, fromGrab = false; struct Other { int i; float f, t, n; }; std::vector<Other> others;
        bool active() const { return kind != None; }
    } drag;
    struct BgPress { bool active = false, moved = false; juce::Point<float> p0; double t0 = 0; bool add = false; } bgPress;
    struct RectSel { bool active = false; juce::Point<float> a, b; juce::Rectangle<float> r() const { return juce::Rectangle<float>(a, b); } } rectSel;
    struct Hover { float x = -1, y = -1; bool inside = false, curve = false, overHandle = false; double lastMove = 0; Handle h; } hover;
    struct GrabGhost { bool on = false; float x = 0.0f, y = 0.0f; } grabGhost;   // Spectrum Grab press: the node stays on the peak (grey ghost) while the band is dragged
    struct Grab { double leaveAt = 0; bool on = false, perm = false; std::vector<Peak> peaks; int hov = -1; float x0 = 0, y0 = 0; } grab;
    // Band Preview + Spectrum Grab animation state (advanced from tick(), time based)
    struct PrevAnim { bool prevWant = false, ready = false; double enterAt = 0, last = 0; float alpha = 0.0f, sx = 0.0f, sy = 0.0f;
        // Transient / Tonal split markers (ring with a small diamond above = Transient and a small dot below = Tonal), shown when the cursor rests
        bool lock = false; float lx = 0.0f, ly = 0.0f, lockA = 0.0f, lastHx = -1e9f, lastHy = -1e9f; double stillSince = 0; int markHover = -1; } prev;
    static constexpr float kMarkOff = 19.0f;
    int markerAt(juce::Point<float> pt) const noexcept {
        if (!prev.lock || prev.lockA < 0.5f) return -1;
        if (std::hypot(pt.x - prev.lx, pt.y - (prev.ly - kMarkOff)) <= 9.5f) return 0;
        if (std::hypot(pt.x - prev.lx, pt.y - (prev.ly + kMarkOff)) <= 9.5f) return 1;
        return -1;
    }
    float grabA = 0.0f;
    std::array<float, 1024> grabLayer{}; bool grabLayerOk = false; std::vector<float> grabBump;   // frozen peak curve + elastic deformation (dB) while a Grab band is dragged       // 0..1: Spectrum Grab activation (dimming, glow, indicators)
    struct Sketch { bool on = false, drawing = false; std::vector<juce::Point<float>> pts; } sketch;
    struct Piano { int hover = -1; } piano;
    juce::String tip; juce::Point<float> tipPos; double lastGrabExit = 0;
    std::vector<std::pair<PH, float>> openG;

    // -------------------- coordinate helpers --------------------
    float xOf(double f) const { const auto p = P(); return p.getX() + (float) (std::log(f / VF0) / LR) * p.getWidth(); }
    double fOf(float x) const { const auto p = P(); return VF0 * std::exp(std::clamp((double) ((x - p.getX()) / p.getWidth()), 0.0, 1.0) * LR); }
    // the reference vertical layout: the +-R gain scale spans 3%..71% of the plot height (0 dB sits at 37%), the analyzer scale
    // runs 0 dB (2%) .. -120 dB (93.6%) and is shared with the level meters.
    static constexpr float kStep = 1.0f;           // analyzer / curve column spacing in px (fine peaks)
    static constexpr float kGainTop = 0.03f, kGainSpan = 0.68f, kSpecTop = 0.02f, kSpecSpan = 0.916f;
    // Analyzer / level-meter axis in PIXELS (shared with the meters): 0 dB sits kSpecTopPx below the top (room above it for the peak value), -120 dB near the bottom, uniform in between;
    // the bars run on to a hair above the bottom edge (a few dB below -120).
    static constexpr float kSpecTopPx = 22.0f, kSpecBotPx = 88.0f, kSpecEndPx = 2.0f;   // -120 dB sits 88 px above the bottom edge and the bars run on to the bottom (~ -129 dB), like the reference
    static float specFrac(float H, double db) { const float span = juce::jmax(1.0f, H - kSpecTopPx - kSpecBotPx); const float fmax = (H - kSpecEndPx - kSpecTopPx) / span; return (float) std::clamp(-db / 120.0, 0.0, (double) fmax); }
    static float specOffset(float H, double db) { return kSpecTopPx + specFrac(H, db) * juce::jmax(1.0f, H - kSpecTopPx - kSpecBotPx); }
    // Compact mode (short window, no inspector): the -R line slides down to ~12 px above the bottom edge of the plot (just above the frequency labels); compactMix eases 0..1
    // EQ gain axis in PIXELS (the reference): the +R line sits on the same row as the analyzer's "0 dB" label (kSpecTopPx), the -R line a fixed distance above the bottom
    // (kBelowPx: room for the inspector, plus the piano strip when shown). A bigger window only grows the graph, never the empty strip under -R.
    static constexpr float kBelowPx = 190.0f;
    float gainTopPx() const { return kSpecTopPx; }
    float gainBotNormalPx() const { const float H = juce::jmax(120.0f, P().getHeight()); return juce::jmax(kSpecTopPx + 80.0f, H - kBelowPx - (prefs().piano ? kPianoH : 0.0f)); }
    float gainBotPx() const { const float H = juce::jmax(120.0f, P().getHeight()); const float n = gainBotNormalPx(); return n + compactMix * ((H - 12.0f) - n); }
    float yOf(double db, double R = -1) const { if (R < 0) R = curRange; const auto p = P(); const float t = gainTopPx(); return p.getY() + t + (float) ((R - db) / (2 * R)) * (gainBotPx() - t); }
    float dbOf(float y) const { const auto p = P(); const float t = gainTopPx(); return (float) (curRange - ((y - p.getY() - t) / (gainBotPx() - t)) * 2.0 * curRange); }
    float yS(double db) const { const auto p = P(); return p.getY() + specOffset(p.getHeight(), db); }
    void setView(double a, double b) { VF0 = a; VF1 = b; LR = std::log(VF1 / VF0); }
    int edgeZone(float x) const { const auto p = P(); const float w = p.getWidth(); return x < p.getX() + 0.06f * w ? -1 : (x > p.getRight() - 0.06f * w ? 1 : 0); }

    void allocCols() {
        const auto p = P(); cols = std::max(2, (int) std::floor(p.getWidth() / kStep) + 1);
        for (auto* v : { &specT, &specN, &specP, &specPre, &specPost, &specPeak, &dPeak, &dPre, &dT, &dN, &dO, &dP }) v->assign((size_t) cols, -100.0f);
        for (auto* v : { &curT, &curN, &liveT, &liveN, &liveC, &liveFullT, &liveFullN }) v->assign((size_t) cols, 0.0f);
        calcColF();
    }
    void calcColF() {
        for (auto& a : curveKey) for (auto& k : a) k.valid = false;   // the column grid changed: every cached band curve is stale
        const auto p = P(); colF.resize((size_t) cols); tiltA.resize((size_t) cols);
        for (int i = 0; i < cols; ++i) {
            colF[(size_t) i] = fOf(p.getX() + (float) i * kStep);
            tiltA[(size_t) i] = (prefs().tilt - 4.5f) * (float) std::log2(colF[(size_t) i] / 1000.0) - 6.0f;   // display level: highs sit just under the EQ 0 dB line, like the reference
        }
    }
    mutable int rangeTier = 0;   // current tier (index into 3 / 6 / 12 / 30 dB) with hysteresis
    float targetRange() const {
        // Tiers 3 -> 6 -> 12 -> 30 -> 36 dB. The needed tier follows the largest band gain / EQ-curve peak at once (while dragging too) and falls back when the gains come back
        // towards 0 dB. Auto picks the needed tier; a fixed preset (3 / 6 / 12 / 30) is a MINIMUM: it never clips a peak, it opens up to the needed tier and returns to the preset.
        static const float R[4] = { 3, 6, 12, 30 };   // 30 dB is the maximum (no 36 dB tier)
        float mx = 0;
        for (int i = 0; i < cols; ++i) { const float a = curT[(size_t) i], b2 = curN[(size_t) i]; if (std::isfinite(a)) mx = std::max(mx, a); if (std::isfinite(b2)) mx = std::max(mx, b2); }
        // boosts only: the deep roll-off of a cut must not force the maximum range (negative gains are covered by the band nodes below) }
        for (auto& b : bv) if (b.on && hasGain(b.type)) mx = std::max({ mx, (float) std::abs(b.tG), (float) std::abs(b.nG) });
        for (auto& b : bv) if (b.on && isCut(b.type)) mx = std::max(mx, (float) std::abs(cutNodeDb(b.q)));
        // Dynamic Range marker of a selected dynamic node (gain + signed range, limited to +-30 dB): the display range follows it like it follows a node, so the marker never leaves the plot
        for (int i = 0; i < kNumBands; ++i) {
            const auto& b = bv[(size_t) i]; if (!b.on || !isMulti(i)) continue;
            for (int st = 0; st < 2; ++st) {
                if (!(st == 0 ? b.dTon : b.dNon)) continue;
                const double gS = hasGain(b.type) ? (st == 0 ? b.tG : b.nG) : 0.0, rg = st == 0 ? b.rngT : b.rngN;
                const double m = std::abs(std::clamp(gS + rg, -30.0, 30.0)); if (std::isfinite(m)) mx = std::max(mx, (float) m);
            }
        }
        // the reference behaviour (measured): the scale grows to the next tier when the value passes the current tier by ~8 % (3 dB -> at +3.24), and falls back
        // to the lower tier exactly when the value comes back to that tier (+3.0). Between the two the current tier stays: a small hysteresis, no flicker.
        while (rangeTier < 3 && mx > R[rangeTier] * 1.08f) ++rangeTier;
        while (rangeTier > 0 && mx <= R[rangeTier - 1]) --rangeTier;
        const float need = R[rangeTier];
        const int m = prefs().rangeMode;
        if (m > 0 && ! prefs().autoRange) return R[m - 1];   // "Auto-Adjust Display Range" off: a fixed range stays fixed
        return m > 0 ? std::max(R[m - 1], need) : need;
    }

    // -------------------- data --------------------
    void readBands() {
        const double nowGr = juce::Time::getMillisecondCounterHiRes(); const double dtGr = smGrMs > 0.0 ? juce::jlimit(1.0, 100.0, nowGr - smGrMs) : 16.0; smGrMs = nowGr;
        const double atk = 1.0 - std::exp(-dtGr / 15.0), rel = 1.0 - std::exp(-dtGr / 70.0);
        for (int i = 0; i < kNumBands; ++i) {
            auto& h = ps.b[(size_t) i]; auto& b = bv[(size_t) i];
            b.on = h.on.getBool(); b.placed = b.on || h.placed.getBool(); b.split = h.split.getBool(); b.type = h.type.getInt(); b.freq = h.freq.get(); b.q = h.q.get(); b.tG = h.tGain.get(); b.nG = h.nGain.get(); b.slope = h.slope.getInt();
            b.dTon = h.dynT.on.getBool(); b.dNon = h.dynN.on.getBool();
            b.rngT = h.dynT.range.get(); b.rngN = h.dynN.range.get(); b.ceilT = h.dynT.ceiling.get(); b.ceilN = h.dynN.ceiling.get();
            b.grT = proc.bandTransGrDb[(size_t) i].load(std::memory_order_relaxed); b.grN = proc.bandTonalGrDb[(size_t) i].load(std::memory_order_relaxed);
            if (!std::isfinite(b.grT)) b.grT = 0.0; if (!std::isfinite(b.grN)) b.grN = 0.0;
            auto sm = [&](double& cur, double tgt) { const double k = std::abs(tgt) > std::abs(cur) ? atk : rel; cur += (tgt - cur) * k; if (std::abs(cur) < 0.01 && std::abs(tgt) < 0.01) cur = 0.0; return cur; };
            b.grT = sm(smGrT[(size_t) i], b.grT); b.grN = sm(smGrN[(size_t) i], b.grN);
        }
    }
    // Column aggregation: when a pixel column covers more than one fine bin (view zoomed out / narrow plot) their mean POWER is taken (broadband noise keeps its true level,
    // no +8...12 dB "max of noise" bias); when it covers less, the curve is interpolated. [f0, f1] = the column's frequency span (geometric half-way to the neighbours).
    static float sampleFineMax(const SpectrumAnalyzer::FineArr& a, double f0, double f1) {
        const double k = 1.0 / SpectrumAnalyzer::kFineStepLn;   // columns per natural-log unit (10 Hz at column 0; the grid runs on past 20 kHz)
        const double t0 = std::clamp(std::log(std::max(f0, 10.0) / 10.0) * k, 0.0, (double) (a.size() - 1)), t1 = std::clamp(std::log(std::max(f1, 10.0) / 10.0) * k, 0.0, (double) (a.size() - 1));
        if (t1 - t0 <= 1.0) return sampleFine(a, std::sqrt(std::max(f0, 10.0) * std::max(f1, 10.0)));
        double s = 0.0; int n = 0; for (int i = (int) std::floor(t0); i <= (int) std::ceil(t1) && i < (int) a.size(); ++i) { s += std::pow(10.0, (double) std::clamp(a[(size_t) i], -160.0f, 40.0f) * 0.1); ++n; }
        return n > 0 ? (float) (10.0 * std::log10(s / n + 1e-16)) : -160.0f;
    }
    static float sampleFine(const SpectrumAnalyzer::FineArr& a, double f) {
        const double t = std::clamp(std::log(std::max(f, 10.0) / 10.0) / SpectrumAnalyzer::kFineStepLn, 0.0, (double) (a.size() - 1));
        const int i0 = (int) std::floor(t), i1 = std::min((int) a.size() - 1, i0 + 1); const float fr = (float) (t - i0);
        return a[(size_t) i0] + (a[(size_t) i1] - a[(size_t) i0]) * fr;
    }
    static float sampleBins(const SpectrumAnalyzer::Arr& a, double f) {
        const double t = std::clamp(std::log(f / 10.0) / std::log(2000.0), 0.0, 1.0) * (double) (a.size() - 1);
        const int i0 = (int) std::floor(t), i1 = std::min((int) a.size() - 1, i0 + 1); const float fr = (float) (t - i0);
        return a[(size_t) i0] + (a[(size_t) i1] - a[(size_t) i0]) * fr;
    }
    void updateSpectra() {
        // When the sound stops the spectrum does not vanish: it decays smoothly (~22 dB/s) until it sinks below the visible floor.
        const double nowMs = juce::Time::getMillisecondCounterHiRes(); const float dt = (float) juce::jlimit(0.0, 100.0, nowMs - lastSpecMs) * 0.001f; lastSpecMs = nowMs;
        float mx = -200.0f, mainMax = -200.0f;
        for (int i = 0; i < cols; ++i) {
            const size_t k = (size_t) i;
            if (snapData.hasAudio) { const double f = colF[k], f0 = i > 0 ? std::sqrt(colF[k - 1] * f) : f, f1 = i + 1 < cols ? std::sqrt(f * colF[k + 1]) : f;
                specT[k] = sampleFineMax(snapData.fTrans, f0, f1); specN[k] = sampleFineMax(snapData.fTonal, f0, f1); specPre[k] = sampleFineMax(snapData.fPre, f0, f1); specPost[k] = sampleFineMax(snapData.fPost, f0, f1); specPeak[k] = sampleFineMax(snapData.fPeak, f0, f1); }
            else { const int spd = juce::jlimit(0, 2, ps.g.analyzerSpeed.getInt()); static constexpr float kLo[3] = { 24.0f, 46.0f, 90.0f }, kHi[3] = { 60.0f, 100.0f, 170.0f };   // dB/s near the floor / at the top: the reference measured (Slow: 60 dB/s at the top easing to ~24; Fast: ~170 dB/s); Medium = geometric middle (not measured)
                   auto fl = [&](float& v) { const float u = juce::jlimit(0.0f, 1.0f, (v + 100.0f) / 70.0f); v -= (kLo[spd] + (kHi[spd] - kLo[spd]) * u) * dt; };
                   fl(specT[k]); fl(specN[k]); if (!snapData.hasPeer) fl(specP[k]); fl(specPre[k]); fl(specPost[k]); fl(specPeak[k]); }
            if (snapData.hasPeer) { const double f = colF[k], f0 = i > 0 ? std::sqrt(colF[k - 1] * f) : f, f1 = i + 1 < cols ? std::sqrt(f * colF[k + 1]) : f; specP[k] = sampleFineMax(snapData.fPeer, f0, f1); }   // the partner's own spectrum (fine columns, same tilt / gate / ballistics as ours)
            else if (snapData.hasAudio) specP[k] = sampleBins(snapData.comp, colF[k]);   // the partner's curve follows the PARTNER's signal, not this track's (a kick is silent between hits; the sustained partner must not pump with it)
            for (auto* v : { &specT, &specN, &specP, &specPre, &specPost, &specPeak }) if (!std::isfinite((*v)[k])) (*v)[k] = -130.0f;
            if (colF[k] > 20000.0) specP[k] = -130.0f;   // the coarse compensated curve ends at 20 kHz; the fine curves run on to Nyquist (no labels / grid there)
            mx = std::max({ mx, specT[k], specN[k], specP[k] }); mainMax = std::max({ mainMax, specPre[k], specPost[k], specT[k], specN[k] });
        }
        specAlive = snapData.hasAudio || (mx > -121.0f);
        // Alpha fade over the last 28 dB (-88 .. -116 dB; the reference): the spectrum melts away instead of touching the bottom edge. Peak hold follows the same factor.
        { const float u = juce::jlimit(0.0f, 1.0f, (mainMax + 116.0f) / 28.0f); specFade = u * u * (3.0f - 2.0f * u); }
    }
    bool hfAnalog() const { return ps.g.hf.getBool(); }   // Cramping-Free HF parameter (default on), same flag the DSP uses in every latency mode
    double bandDbAt(const BV& b, double f, int s) const {
        if (!b.on) return 0.0;
        const double g = s == 0 ? b.tG : b.nG;
        if (!hasGain(b.type)) return eq::magDb(b.type, b.freq, b.q, 0.0, b.slope, f, hfAnalog(), sr());
        return eq::magDb(b.type, b.freq, b.q, g, b.slope, f, hfAnalog(), sr());
    }
    bool cleanMain() const { return prefs().showT && prefs().showN && ps.g.audition.getInt() == 0; }
    // Per-band static response cache: the response of a band only changes when its own parameters (or the column grid, sample rate, HF mode) change,
    // so it is computed once and re-used on every 60 Hz tick (before, every tick re-evaluated bands x 2 streams x columns, ~8 ms with 24 bands).
    struct CurveKey { bool valid = false; int type = 0, slope = 0, cols = 0; double freq = 0, q = 0, g = 0, sr = 0; bool hf = false; };
    std::array<std::array<CurveKey, 2>, kNumBands> curveKey{}; std::array<std::array<std::vector<float>, 2>, kNumBands> curveBuf;
    const std::vector<float>& bandCurve(int bi, int st, const BV& b, bool hf, double sr) {
        const double g = st == 0 ? b.tG : b.nG; auto& k = curveKey[(size_t) bi][(size_t) st]; auto& buf = curveBuf[(size_t) bi][(size_t) st];
        const bool same = k.valid && k.type == b.type && k.slope == b.slope && k.cols == cols && k.freq == b.freq && k.q == b.q && k.g == g && k.sr == sr && k.hf == hf && (int) buf.size() == cols;
        if (!same) {
            buf.resize((size_t) cols); for (int i = 0; i < cols; ++i) buf[(size_t) i] = (float) bandDbAt(b, colF[(size_t) i], st);
            k = { true, b.type, b.slope, cols, b.freq, b.q, g, sr, hf };
        }
        return buf;
    }
    void computeCurves() {
        std::fill(curT.begin(), curT.end(), 0.0f); std::fill(curN.begin(), curN.end(), 0.0f); std::fill(liveT.begin(), liveT.end(), 0.0f); std::fill(liveN.begin(), liveN.end(), 0.0f); std::fill(liveC.begin(), liveC.end(), 0.0f);
        const bool hf = hfAnalog(); const double s = sr();
        for (int bi = 0; bi < kNumBands; ++bi) {
            const auto& b = bv[(size_t) bi]; if (!b.on) continue;
            const bool combB = combinedBV(b) && prefs().showT && prefs().showN;   // combined node: ONE dynamic line (yellow), carried by the Transient set (both streams hold the same values)
            for (int st = 0; st < 2; ++st) {
                auto& arr = st == 0 ? curT : curN; auto& lv = (combB && st == 0) ? liveC : (st == 0 ? liveT : liveN);
                const double gr = st == 0 ? b.grT : b.grN; const bool dyn = (st == 0 ? b.dTon : b.dNon) && std::abs(gr) > 0.05 && !(combB && st == 1);
                const double g = st == 0 ? b.tG : b.nG;
                const auto& st_ = bandCurve(bi, st, b, hf, s);
                for (int i = 0; i < cols; ++i) {
                    const float m = st_[(size_t) i];
                    arr[(size_t) i] += m;
                    if (dyn) {
                        const double f = colF[(size_t) i];
                        const double m2 = hasGain(b.type) ? eq::magDb(b.type, b.freq, b.q, std::clamp(g + gr, -30.0, 30.0), b.slope, f, hf, s) : eq::magDb(0, b.freq, b.q, std::clamp(gr, -30.0, 30.0), b.slope, f, hf, s);   // the live total never leaves +-30 dB (same limit as the DSP and the range triangles)
                        lv[(size_t) i] += (float) (m2 - (hasGain(b.type) ? (double) m : 0.0));
                    }
                }
            }
        }
        const bool sT = prefs().showT, sN = prefs().showN;
        for (int i = 0; i < cols; ++i) {
            const size_t k = (size_t) i;
            liveT[k] += curT[k]; liveN[k] += curN[k]; liveC[k] += curT[k];
            liveFullT[k] = liveT[k] + (liveC[k] - curT[k]); liveFullN[k] = liveN[k] + (liveC[k] - curT[k]);   // full live response per stream: every band's own dynamics + the combined bands' (carried by the Transient set)
            const float t = specT[k] + tiltA[k], n = specN[k] + tiltA[k];     // raw (un-expanded) levels: the Post sum must be formed before the floor expansion
            dT[k] = softFloor(t); dN[k] = softFloor(n);
            const double pT = sT ? std::pow(10.0, (t + curT[k]) / 10.0) : 0.0, pN = sN ? std::pow(10.0, (n + curN[k]) / 10.0) : 0.0;
            dO[k] = softFloor((float) (10.0 * std::log10(pT + pN + 1e-12)));
            dP[k] = softFloor(specP[k] + tiltA[k]);
            // Mixed (non-isolated) view: the main curve is the measured clean mono Post spectrum, the thin curve the clean Pre spectrum
            dPre[k] = softFloor(specPre[k] + tiltA[k]); dPeak[k] = softFloor(specPeak[k] + tiltA[k]);
            if (cleanMain()) dO[k] = softFloor(specPost[k] + tiltA[k]);
            for (auto* v : { &dT, &dN, &dO, &dP, &dPre, &dPeak }) if (!std::isfinite((*v)[k])) (*v)[k] = -100.0f;
        }
    }

    // -------------------- scene for the GPU layer --------------------
    void pushScene() {
        const auto& pl = pal(); const auto p = P(); const auto& pr = prefs();
        const juce::SpinLock::ScopedLockType sl(scene.lock);
        scene.layers.clear();
        scene.valid = true;
        scene.plot = juce::Rectangle<float>((float) getX(), (float) getY(), (float) getWidth(), (float) getHeight());
        scene.page = pl.page;
        if (auto* par = getParentComponent()) scene.bg = juce::Rectangle<float>(0.0f, 0.0f, (float) par->getWidth(), (float) par->getHeight()); else scene.bg = {};
        if (lastTheme == 0) { scene.radial = true; scene.bg0 = juce::Colour(0xff2b2535); scene.bg1 = juce::Colour(0xff1c1a25); scene.bg2 = juce::Colour(0xff15131b); }
        else { scene.radial = false; scene.bg0 = pl.plot; scene.bg1 = pl.plot; scene.bg2 = pl.plot; }
        const int aud = ps.g.audition.getInt(); const bool dimN = aud == 1, dimT = aud == 2;
        auto add = [&](const std::vector<float>& arrIn, juce::Colour c, float fa, float la, float lw, float bottomMul = 0.25f) {
            if (specFade <= 0.003f) return; fa *= specFade; la *= specFade;
            smoothCurve(arrIn, smBuf); const std::vector<float>& arr = smBuf.size() >= (size_t) cols ? smBuf : arrIn;   // same smoothed points as the CPU path
            { bool vis = false; for (int i = 0; i < cols && !vis; ++i) vis = std::isfinite(arr[(size_t) i]) && arr[(size_t) i] > -120.0f; if (!vis) return; }   // nothing above the visible floor: no layer (no contour / fill at the bottom)
            GLLayer L; L.colour = c; L.fillAlpha = fa; L.lineAlpha = la; L.lineWidth = lw; L.baseline = (float) getY() + p.getBottom(); L.fillBottomMul = bottomMul; L.gradTop = (float) getY() + p.getY();
            L.pts.reserve((size_t) cols);
            for (int i = 0; i < cols; ++i) { const float px = (float) getX() + p.getX() + (float) i * kStep; float py = (float) getY() + yS(arr[(size_t) i]); if (!finXY(px, py)) py = L.baseline; L.pts.push_back({ px, std::min(py, L.baseline) }); }
            // The CPU path cuts the contour wherever the curve sits at the floor (fillSpectrum). The GL strip is continuous, so a curve that is mostly at the floor (a lone sine needle)
            // would draw a line along the bottom edge. When any point is at the floor: one fill-only layer (all points, unchanged area) + line-only layers, one per run above the floor.
            const float floorY = (float) getY() + p.getBottom() - kSpecEndPx - 0.05f;   // see fillSpectrum: the axis clamps floor values to bottom - kSpecEndPx
            bool anyFloor = false; for (const auto& q : L.pts) if (q.y >= floorY) { anyFloor = true; break; }
            if (!anyFloor) { scene.layers.push_back(std::move(L)); return; }
            { GLLayer F = L; F.lineAlpha = 0.0f; scene.layers.push_back(std::move(F)); }
            const size_t np = L.pts.size(); size_t i0 = 0; int madeRuns = 0;
            while (i0 < np && madeRuns < 48) {
                if (L.pts[i0].y >= floorY) { ++i0; continue; }
                size_t j0 = i0; while (j0 < np && L.pts[j0].y < floorY) ++j0;
                if (j0 - i0 >= 1) {
                    const size_t a0 = i0 > 0 ? i0 - 1 : i0, b0 = j0 < np ? j0 + 1 : j0;   // one floor point at each end: the cliff / needle still reaches the bottom
                    GLLayer R; R.colour = L.colour; R.fillAlpha = 0.0f; R.lineAlpha = L.lineAlpha; R.lineWidth = L.lineWidth; R.baseline = L.baseline; R.fillBottomMul = L.fillBottomMul; R.gradTop = L.gradTop;
                    R.pts.assign(L.pts.begin() + (std::ptrdiff_t) a0, L.pts.begin() + (std::ptrdiff_t) b0); scene.layers.push_back(std::move(R)); ++madeRuns;
                }
                i0 = j0;
            }
        };
        if (pr.anPre && specAlive && cleanMain()) add(dPre, juce::Colours::white, 0.0f, 0.30f, 1.1f, 0.0f);
        else if (pr.anPre && specAlive) {
            if (pr.showN) add(dN, tonalColour(pl), dimN ? 0.02f : 0.045f, dimN ? 0.08f : 0.22f, 1.1f, 0.0f);
            if (pr.showT) add(dT, transColour(pl), dimT ? 0.02f : 0.045f, dimT ? 0.08f : 0.22f, 1.1f, 0.0f);
        }
        if (pr.anPost && pr.anPeak && specAlive && cleanMain()) add(dPeak, juce::Colours::white, 0.0f, 0.42f, 1.0f, 0.0f);
        if (pr.anPost && specAlive) add(dO, specOutColour(pl), 0.06f * (1.0f - 0.45f * grabA), 0.42f * (1.0f - 0.45f * grabA), 1.1f, 0.5f);
    }
public:
    int lastTheme = 0;              // set by the editor when the theme changes
    double lastSpecMs = 0.0; bool specAlive = false; float specFade = 1.0f;
    bool hasSignal = false;         // analyzer shows nothing while no audio is present
    void setThemeIndex(int t) { lastTheme = t; }
private:

    // -------------------- drawing helpers --------------------
    void paintBackgroundCpu(juce::Graphics& g) {
        const auto& pl = pal(); const auto p = getLocalBounds().toFloat();
        if (lastTheme == 0) {
            juce::ColourGradient cg(juce::Colour(0xff2b2535), p.getCentreX(), p.getHeight() * 1.05f, juce::Colour(0xff15131b), p.getCentreX() + p.getWidth() * 1.3f, p.getHeight() * 1.05f, true);
            cg.addColour(0.52, juce::Colour(0xff1c1a25));
            juce::FillType ft(cg); ft.transform = juce::AffineTransform::scale(1.0f, p.getHeight() / (p.getWidth() * 1.3f), p.getCentreX(), p.getHeight() * 1.05f);
            g.setFillType(ft); g.fillAll();
        } else { g.fillAll(pl.plot); }
    }
    // JUCE's software renderer can fault on a NaN / Inf coordinate inside a Path: every point goes through these guards
    static bool finXY(float x, float y) noexcept { return std::isfinite(x) && std::isfinite(y); }
    // NOTE: juce::Path::isEmpty() is true for a path that holds only a moveTo, so it can NOT tell "first point" from "next point" (every point would
    // just overwrite the start and the path stayed empty -> no spectrum / curves / ribbon). SPath therefore remembers whether it has been started.
    struct SPath {   // juce::Path is final, so it is wrapped (not derived)
        juce::Path path; bool started = false;
        operator const juce::Path&() const noexcept { return path; }
        void closeSubPath() { path.closeSubPath(); }
    };
    static void pLine(SPath& pa, float x, float y) { if (!finXY(x, y)) return; if (!pa.started) { pa.path.startNewSubPath(x, y); pa.started = true; } else pa.path.lineTo(x, y); }
    // gradients with NaN / Inf or (nearly) coincident end points can break the software renderer: such a gradient is never created
    static bool gradOk(float x1, float y1, float x2, float y2) noexcept { return finXY(x1, y1) && finXY(x2, y2) && std::hypot(x2 - x1, y2 - y1) >= 1.0f; }
    // Light per-pixel smoothing of a display curve (0.25 / 0.5 / 0.25, one pass) on the values already mapped to the pixel columns: removes 1 px spikes and stair-steps.
    // Display only: the analyzer values, the 10.5 dB calibration and the decay are untouched. Values at / near the floor are left alone (the floor must not be lifted).
    void smoothCurve(const std::vector<float>& in, std::vector<float>& out) const {
        const size_t n = (size_t) std::max(cols, 0); out.assign(in.begin(), in.begin() + (std::ptrdiff_t) std::min(n, in.size()));
        if (out.size() < 3) return;
        float prev = in[0];
        for (size_t i = 1; i + 1 < out.size(); ++i) {
            const float cur = in[i], nxt = in[i + 1];
            // no smoothing at all below 2.5 kHz (a pure tone keeps its needle: ~3-4 px at 1 kHz on the 8192-pt Hann); 0.25 / 0.5 / 0.25 above, where the bins are dense
            const float s = 0.25f;
            if (i < colF.size() && colF[i] >= 2500.0 && std::isfinite(prev) && std::isfinite(cur) && std::isfinite(nxt) && cur > -118.0f) out[i] = s * prev + (1.0f - 2.0f * s) * cur + s * nxt;
            prev = cur;
        }
    }
    // Curved outline through the points: quadratic segments between the mid-points (the points themselves are the control points) = no corners, no stair-steps
    static void addCurve(juce::Path& path, const std::vector<juce::Point<float>>& v, bool newSub) {
        if (v.empty()) return;
        if (newSub) path.startNewSubPath(v[0]); else path.lineTo(v[0]);
        if (v.size() == 1) return;
        for (size_t i = 1; i + 1 < v.size(); ++i) { const auto m = (v[i] + v[i + 1]) * 0.5f; path.quadraticTo(v[i], m); }
        path.lineTo(v.back());
    }
    std::vector<float> smBuf;
    // output spectrum: a very muted rose-grey (the old coral was too loud and hid the nodes)
    static juce::Colour specOutColour(const Palette& pl) { return pl.coral.interpolatedWith(pl.text2, 0.75f); }
    void fillSpectrum(juce::Graphics& g, const std::vector<float>& arrIn, juce::Colour c, float fillA, float strokeA, float lw = 1.2f, float bottomMul = 0.25f) {
        if (specFade <= 0.003f) return;
        fillA *= specFade; strokeA *= specFade;
        smoothCurve(arrIn, smBuf); const std::vector<float>& arr = smBuf.size() >= (size_t) cols ? smBuf : arrIn;
        const auto p = P(); SPath line; SPath area;
        { bool vis = false; for (int i = 0; i < cols && !vis; ++i) vis = std::isfinite(arr[(size_t) i]) && arr[(size_t) i] > -120.0f; if (!vis) return; }   // everything under the visible floor: draw nothing
        const float floorY = p.getBottom() - kSpecEndPx - 0.05f;   // floor values are clamped to bottom - kSpecEndPx: that is where "at the floor" starts
        std::vector<juce::Point<float>> all, run; all.reserve((size_t) cols); run.reserve((size_t) cols);
        bool prevFloor = false; juce::Point<float> pf;
        auto flush = [&] { if (run.size() >= 2) { addCurve(line.path, run, true); line.started = true; } run.clear(); };
        const int G = prefs().reducedAnim ? 4 : (cols > 700 ? 3 : 1);   // columns per drawn point: the highest value of the group is kept (peaks stay), the path gets 3-4x fewer points (the CPU rasteriser cost follows the number of edges)
        for (int i = 0; i < cols; i += G) {
            float yb = yS(arr[(size_t) i]); int nb = 1;
            for (int j = 1; j < G && i + j < cols; ++j) { const float yj = yS(arr[(size_t) (i + j)]); if (std::isfinite(yj) && (!std::isfinite(yb) || yj < yb)) yb = yj; ++nb; }
            const float x = p.getX() + ((float) i + 0.5f * (float) (nb - 1)) * kStep, y = yb; if (!finXY(x, y)) continue;
            all.push_back({ x, y });
            // at / below the floor: no contour along the bottom edge; the run keeps ONE floor point at each end so a cliff / needle still drops to the bottom (the reference)
            if (y >= floorY) { if (!run.empty()) run.push_back({ x, y }); flush(); prevFloor = true; pf = { x, y }; }
            else { if (run.empty() && prevFloor) run.push_back(pf); run.push_back({ x, y }); prevFloor = false; }
        }
        flush();
        if (all.size() >= 2) {                                                            // area: bottom-left corner, curved top, bottom-right corner
            area.path.startNewSubPath(p.getX(), p.getBottom()); area.started = true; addCurve(area.path, all, false);
            area.path.lineTo(all.back().x, p.getBottom()); area.closeSubPath();
        }
        if (area.started && fillA > 0.003f && bottomMul >= 0.4f) { g.setColour(c.withAlpha(fillA * 0.5f * (1.0f + bottomMul))); g.fillPath(area); }   // the gradient only goes from fillA to ~half of it: a plain translucent fill looks the same and rasterises about twice as fast
        else if (area.started && fillA > 0.003f) { const float yt = yS(0.0); if (gradOk(0.0f, yt, 0.0f, p.getBottom())) { juce::Graphics::ScopedSaveState ss(g); g.setGradientFill(juce::ColourGradient(c.withAlpha(fillA), 0.0f, yt, c.withAlpha(fillA * bottomMul), 0.0f, p.getBottom(), false)); g.fillPath(area); } else { g.setColour(c.withAlpha(fillA)); g.fillPath(area); } }
        if (line.started) { g.setColour(c.withAlpha(strokeA)); g.strokePath(line, juce::PathStrokeType(lw * 1.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); }   // 1.1 -> ~1.35 px
    }
    void drawMasking(juce::Graphics& g) {
        const auto p = P(); const auto& pl = pal();
        // heat above 20 kHz (the analyzer bins end there): the strongest of the last ~5 % of bins, so the map runs on to the right edge when there is masking in the top octave
        auto heatAt = [&](double f) -> float {
            const auto& h = snapData.heat;
            if (f <= 20000.0) return sampleBins(h, f);
            const size_t n = h.size(), k = std::max<size_t>(1, n / 20); float m = 0.0f;
            for (size_t j = n - k; j < n; ++j) m = std::max(m, h[j]);
            return m;
        };
        // one-row heat image (coral, alpha = heat * 0.6), drawn in horizontal slices: full strength from the bottom up to the 0 dB line, then a linear fade to nothing at the top edge of the plot
        const int w = std::max(2, (int) std::lround((double) (cols - 1) * (double) kStep) + 1);
        juce::Image row(juce::Image::ARGB, w, 1, true); bool any = false;
        for (int x = 0; x < w; ++x) {
            const int i = std::clamp((int) std::lround((double) x / (double) kStep), 0, cols - 1);
            const float al = std::clamp(heatAt(colF[(size_t) i]), 0.0f, 1.0f) * 0.6f; if (al < 0.01f) continue;
            row.setPixelAt(x, 0, pl.coral.withAlpha(al)); any = true;
        }
        if (any) {
            const int dx = (int) std::lround(p.getX()), top = (int) std::lround(p.getY()), bot = (int) std::lround(p.getBottom());
            const int y0 = std::clamp((int) std::lround(yOf(0.0)), top, bot);
            juce::Graphics::ScopedSaveState ss(g); g.reduceClipRegion(dx, top, w, bot - top);
            g.setOpacity(1.0f); g.drawImage(row, dx, y0, w, bot - y0, 0, 0, w, 1);
            constexpr int N = 24;
            for (int sl = 0; sl < N && y0 > top; ++sl) {
                const int ya = top + (int) std::lround((double) (y0 - top) * sl / N), yb = top + (int) std::lround((double) (y0 - top) * (sl + 1) / N);
                if (yb <= ya) continue;
                g.setOpacity(((float) sl + 0.5f) / (float) N); g.drawImage(row, dx, ya, w, yb - ya, 0, 0, w, 1);
            }
        }
        // the partner's curve: continues flat past 20 kHz (its last value) instead of dropping off
        int iLast = cols - 1; while (iLast > 0 && colF[(size_t) iLast] > 20000.0) --iLast;
        SPath pp; for (int i = 0; i < cols; ++i) { const float x = p.getX() + (float) i * kStep, y = yS(dP[(size_t) std::min(i, iLast)]); pLine(pp, x, y); }
        if (!pp.started) return;
        juce::Path dashed; const float dl[2] = { 5.0f, 4.0f }; juce::PathStrokeType(1.4f).createDashedStroke(dashed, pp, dl, 2);
        g.setColour(pl.coral); g.fillPath(dashed);
        drawMaskingLabels(g, heatAt);
    }
    // the strongest masked zones (up to 3): a bracket under the graph with the frequency range above it
    static juce::String maskHzText(double a, double b) {
        auto lo = [](double v) { const double st = v < 200.0 ? 5.0 : 10.0; return (int) std::lround(std::round(v / st) * st); };
        auto kk = [](double v) { const double k = std::round(v / 100.0) / 10.0; return std::abs(k - std::round(k)) < 1e-9 ? juce::String((int) std::lround(k)) : juce::String(k, 1); };
        if (a >= 1000.0) return kk(a) + juce::String::fromUTF8("\xe2\x80\x93") + kk(b) + " kHz";
        if (b >= 1000.0) return juce::String(lo(a)) + " Hz" + juce::String::fromUTF8("\xe2\x80\x93") + kk(b) + " kHz";
        return juce::String(lo(a)) + juce::String::fromUTF8("\xe2\x80\x93") + juce::String(lo(b)) + " Hz";
    }
    template <typename HeatFn> void drawMaskingLabels(juce::Graphics& g, HeatFn&& heatAt) {
        const auto p = P(); const auto& pl = pal();
        struct Z { int a, b; float peak; };
        std::vector<Z> zs; int start = -1; float pk = 0.0f;
        for (int i = 0; i <= cols; ++i) {
            const float h = i < cols && colF[(size_t) i] <= 20000.0 ? heatAt(colF[(size_t) i]) : 0.0f;
            if (h > 0.33f) { if (start < 0) { start = i; pk = 0.0f; } pk = std::max(pk, h); }
            else if (start >= 0) { if (i - start >= 6) zs.push_back({ start, i - 1, pk }); start = -1; }
        }
        std::sort(zs.begin(), zs.end(), [](const Z& x, const Z& y) { return x.peak > y.peak; });
        std::vector<juce::Rectangle<float>> used; int shown = 0;
        const float yb = p.getBottom() - 10.0f; const auto font = uiSemi(10.0f); const auto txtCol = pl.coral.brighter(0.5f);
        for (const auto& z : zs) {
            if (shown >= 3) break;
            const float x0 = p.getX() + (float) z.a * kStep, x1 = p.getX() + (float) z.b * kStep, xm = 0.5f * (x0 + x1);
            const auto txt = maskHzText(colF[(size_t) z.a], colF[(size_t) z.b]);
            const float tw = juce::GlyphArrangement::getStringWidth(font, txt) + 10.0f;
            const auto box = juce::Rectangle<float>(xm - tw * 0.5f, yb - 22.0f, tw, 16.0f).withX(juce::jlimit(p.getX() + 2.0f, p.getRight() - tw - 2.0f, xm - tw * 0.5f));
            bool clash = false; for (const auto& u : used) if (u.expanded(4.0f, 0.0f).intersects(box)) { clash = true; break; }
            if (clash) continue;
            used.push_back(box); ++shown;
            g.setColour(juce::Colours::black.withAlpha(0.45f)); g.fillRoundedRectangle(box, 5.0f);
            g.setColour(txtCol); g.setFont(font); g.drawText(txt, box, juce::Justification::centred, false);
            g.setColour(pl.coral); juce::Path br; br.startNewSubPath(x0, yb - 4.0f); br.lineTo(x0, yb); br.lineTo(x1, yb); br.lineTo(x1, yb - 4.0f);
            g.strokePath(br, juce::PathStrokeType(1.5f));
        }
    }
    // wide plots: curves are smooth, every 2nd column is enough for strokes / ribbons (the last column is always included); this halves the cost of the CPU stroker
    template <typename F> static void forCols(int cols, F&& fn) { const int st = cols > 700 ? 2 : 1; for (int k = 0; k < cols; k += st) fn(k); if (st > 1 && ((cols - 1) % st) != 0) fn(cols - 1); }
    template <typename F> static void forColsRev(int cols, F&& fn) { const int st = cols > 700 ? 2 : 1; if (st > 1 && ((cols - 1) % st) != 0) fn(cols - 1); int k = cols - 1 - ((cols - 1) % st); for (; k >= 0; k -= st) fn(k); }
    // the live (dynamically modulated) curve: one line; the selected band's is brighter and wider, with a soft halo
    void drawLiveLine(juce::Graphics& g, const std::vector<float>& live, juce::Colour c, float alpha, float w = 1.7f, bool halo = true) {
        const auto p = P(); SPath line;
        forCols(cols, [&](int i) { pLine(line, p.getX() + (float) i * kStep, yOf(std::clamp((double) live[(size_t) i], -curRange * 8.0, curRange * 8.0))); });
        if (!line.started) return;
        if (halo) { g.setColour(c.withAlpha(0.22f * alpha)); g.strokePath(line, juce::PathStrokeType(w + 2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); }
        g.setColour(c.withAlpha(0.95f * alpha)); g.strokePath(line, juce::PathStrokeType(w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    void drawRangeDots(juce::Graphics& g, int i, const Palette&, float alpha) {
        const auto& b = bv[(size_t) i]; if (!hasGain(b.type) || isCut(b.type)) return;
        const bool hf = hfAnalog(); const double srate = sr(); const auto p = P();
        const bool comb = combinedBV(b) && prefs().showT && prefs().showN;
        const auto col = bandColour(i);
        for (int s = 0; s < 2; ++s) {
            if (comb && s == 1) break;
            if ((s == 0 && !prefs().showT) || (s == 1 && !prefs().showN)) continue;
            const bool on = s == 0 ? b.dTon : b.dNon; const double rng = s == 0 ? b.rngT : b.rngN, g0 = s == 0 ? b.tG : b.nG;
            if (std::abs(rng) < 0.05) continue;
            const auto& cur = s == 0 ? curT : curN; const auto& st = bandCurve(i, s, b, hf, srate);
            const double gt = std::clamp(g0 + rng, -30.0, 30.0);
            SPath path;
            forCols(cols, [&](int k) {
                const double rc = eq::magDb(b.type, b.freq, b.q, gt, b.slope, colF[(size_t) k], hf, srate);
                pLine(path, p.getX() + (float) k * kStep, yOf(std::clamp((double) cur[(size_t) k] + (rc - (double) st[(size_t) k]), -curRange * 8.0, curRange * 8.0)));
            });
            if (!path.started) continue;
            juce::Path dash; const float dl[2] = { s == 1 && !comb ? 1.4f : 5.0f, s == 1 && !comb ? 3.6f : 4.0f };
            juce::PathStrokeType(0.8f).createDashedStroke(dash, path.path, dl, 2);
            g.setColour(col.withAlpha(0.9f * (on ? 1.0f : 0.45f) * alpha)); g.fillPath(dash);
        }
    }
    // the selected band's own live curve: light, 2.2 px with a soft halo; it fades out where it does not differ from the static curve (no flat line across the plot)
    void drawBandLive(juce::Graphics& g, int i, const Palette& pl, float alpha) {
        const auto& b = bv[(size_t) i]; const bool hf = hfAnalog(); const double srate = sr(); const auto p = P();
        const bool comb = combinedBV(b) && prefs().showT && prefs().showN;
        const bool gainT = hasGain(b.type);
        for (int s = 0; s < 2; ++s) {
            if (comb && s == 1) break;
            if ((s == 0 && !prefs().showT) || (s == 1 && !prefs().showN)) continue;
            const bool on = s == 0 ? b.dTon : b.dNon; const double gr = s == 0 ? b.grT : b.grN, g0 = s == 0 ? b.tG : b.nG;
            if (!on || std::abs(gr) < 0.05) continue;
            const juce::Colour col = (comb ? bandColour(i) : (s == 0 ? transColour(pl) : tonalColour(pl))).interpolatedWith(juce::Colours::white, 0.7f);
            const auto& st = bandCurve(i, s, b, hf, srate);
            std::vector<float> lv((size_t) cols);
            for (int k = 0; k < cols; ++k) { const double f = colF[(size_t) k]; lv[(size_t) k] = (float) (gainT ? eq::magDb(b.type, b.freq, b.q, std::clamp(g0 + gr, -30.0, 30.0), b.slope, f, hf, srate) : eq::magDb(0, b.freq, b.q, std::clamp(gr, -30.0, 30.0), b.slope, f, hf, srate)); }
            auto Y = [&](double db) { return yOf(std::clamp(db, -curRange * 8.0, curRange * 8.0)); };
            const int stp = cols > 700 ? 2 : 1;
            for (int pass = 0; pass < 2; ++pass)
                for (int k = 0; k + stp < cols; k += stp) {
                    const int k2 = k + stp;
                    const float d1 = std::abs(lv[(size_t) k] - (gainT ? st[(size_t) k] : 0.0f)), d2 = std::abs(lv[(size_t) k2] - (gainT ? st[(size_t) k2] : 0.0f));
                    const float al = juce::jlimit(0.0f, 1.0f, std::max(d1, d2) / 0.8f); if (al < 0.04f) continue;
                    const float x1 = p.getX() + (float) k * kStep, x2 = p.getX() + (float) k2 * kStep, y1 = Y(lv[(size_t) k]), y2 = Y(lv[(size_t) k2]);
                    if (!finXY(y1, y2)) continue;
                    if (pass == 0) { g.setColour(col.withAlpha(0.22f * al * alpha)); g.drawLine(x1, y1, x2, y2, 4.6f); }
                    else { g.setColour(col.withAlpha(0.95f * al * alpha)); g.drawLine(x1, y1, x2, y2, 2.2f); }
                }
        }
    }
    void drawRangeBand(juce::Graphics& g, int i, const Palette& pl, float alpha) {
        const auto& b = bv[(size_t) i]; if (!hasGain(b.type) || isCut(b.type)) return;
        const bool hf = hfAnalog(); const double srate = sr(); const auto p = P();
        const bool comb = combinedBV(b) && prefs().showT && prefs().showN;
        auto Y = [&](double db) { return yOf(std::clamp(db, -curRange * 8.0, curRange * 8.0)); };
        for (int s = 0; s < 2; ++s) {
            if (comb && s == 1) break;
            if ((s == 0 && !prefs().showT) || (s == 1 && !prefs().showN)) continue;
            const bool on = s == 0 ? b.dTon : b.dNon; const double rng = s == 0 ? b.rngT : b.rngN, g0 = s == 0 ? b.tG : b.nG;
            if (std::abs(rng) < 0.05) continue;
            const float dimA = (on ? 1.0f : 0.45f) * alpha;
            const juce::Colour col = comb ? bandColour(i) : (s == 0 ? transColour(pl) : tonalColour(pl));
            const auto& st = bandCurve(i, s, b, hf, srate);
            const double gt = std::clamp(g0 + rng, -30.0, 30.0);
            std::vector<float> rc((size_t) cols);
            for (int k = 0; k < cols; ++k) rc[(size_t) k] = (float) eq::magDb(b.type, b.freq, b.q, gt, b.slope, colF[(size_t) k], hf, srate);
            SPath rib, edge, base; float bestD = 0.0f, yS = 0.0f, yR = 0.0f;
            forCols(cols, [&](int k) {
                const float x = p.getX() + (float) k * kStep, ys = Y(st[(size_t) k]), yr = Y(rc[(size_t) k]);
                pLine(rib, x, ys); pLine(base, x, ys); pLine(edge, x, yr);
                const float d = std::abs(rc[(size_t) k] - st[(size_t) k]); if (std::isfinite(d) && d > bestD) { bestD = d; yS = ys; yR = yr; }
            });
            forColsRev(cols, [&](int k) { pLine(rib, p.getX() + (float) k * kStep, Y(rc[(size_t) k])); });
            if (!rib.started || !edge.started || bestD < 0.05f || !finXY(yS, yR)) continue;
            rib.closeSubPath();
            if (std::abs(yS - yR) < 1.0f) yR = yS + 1.0f;
            juce::Graphics::ScopedSaveState ss(g);
            if (gradOk(0.0f, yS, 0.0f, yR)) g.setGradientFill(juce::ColourGradient(col.withAlpha(0.46f * dimA), 0.0f, yS, col.withAlpha(0.05f * dimA), 0.0f, yR, false));
            else g.setColour(col.withAlpha(0.2f * dimA));
            g.fillPath(rib);
            g.setColour(col.withAlpha(0.55f * dimA)); g.strokePath(base, juce::PathStrokeType(1.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour(col.withAlpha(0.85f * dimA)); g.strokePath(edge, juce::PathStrokeType(1.1f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }
    void drawRibbon(juce::Graphics& g, const std::vector<float>& stat, const std::vector<float>& live, juce::Colour c, float alpha) {
        const auto p = P(); SPath rib, line; float bestD = 0.0f, yDyn = 0.0f, yStat = 0.0f;
        auto Y = [&](float db) { return yOf(std::clamp((double) db, -curRange * 8.0, curRange * 8.0)); };
        forCols(cols, [&](int i) {
            const float x = p.getX() + (float) i * kStep, yl = Y(live[(size_t) i]);
            pLine(rib, x, yl); pLine(line, x, yl);
            const float d = std::abs(live[(size_t) i] - stat[(size_t) i]); if (std::isfinite(d) && d > bestD) { bestD = d; yDyn = yl; yStat = Y(stat[(size_t) i]); }
        });
        forColsRev(cols, [&](int i) { pLine(rib, p.getX() + (float) i * kStep, Y(stat[(size_t) i])); });
        if (!rib.started || !line.started || bestD < 0.05f || !finXY(yDyn, yStat)) return;
        rib.closeSubPath();
        if (std::abs(yDyn - yStat) < 1.0f) yStat = yDyn + 1.0f;
        juce::Graphics::ScopedSaveState ss(g);
        if (gradOk(0.0f, yDyn, 0.0f, yStat)) g.setGradientFill(juce::ColourGradient(c.withAlpha(0.32f * alpha), 0.0f, yDyn, c.withAlpha(0.04f * alpha), 0.0f, yStat, false));
        else g.setColour(c.withAlpha(0.18f * alpha));
        g.fillPath(rib);
        g.setColour(c.withAlpha(0.85f * alpha)); g.strokePath(line, juce::PathStrokeType(1.25f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    // Eventide-style split: the merged parts (T == N) are ONE main curve (theme amber, fine, little glow); where Transient and Tonal differ, the curve forks into two thinner lines.
    void strokeSplit(juce::Graphics& g, const Palette& pl, float alpha, bool dashed, const std::vector<float>& aT, const std::vector<float>& aN, float lwOverride = -1.0f, bool glowOn = true) {
        const bool grabDrag = drag.active() && drag.fromGrab; if (grabDrag) alpha *= 0.6f;   // the reference: while a band is dragged out of the spectrum the EQ curve is thin and dim, so the exact gain can be read
        const auto p = P(); const int n = std::min({ cols, (int) aT.size(), (int) aN.size() }); if (n < 2) return;
        std::vector<float> yT((size_t) n), yN((size_t) n); std::vector<char> fork((size_t) n, 0);
        for (int i = 0; i < n; ++i) {
            yT[(size_t) i] = yOf(std::clamp((double) aT[(size_t) i], -curRange * 8.0, curRange * 8.0)); yN[(size_t) i] = yOf(std::clamp((double) aN[(size_t) i], -curRange * 8.0, curRange * 8.0));
            fork[(size_t) i] = std::abs(yT[(size_t) i] - yN[(size_t) i]) > 0.3f ? 1 : 0;
        }
        std::vector<char> mark(fork);   // each fork run is extended by one column on both sides so the lines join without a gap
        for (int i = 0; i < n; ++i) if (fork[(size_t) i]) { if (i > 0) mark[(size_t) i - 1] = 1; if (i + 1 < n) mark[(size_t) i + 1] = 1; }
        const float lwMain = lwOverride > 0.0f ? lwOverride : (grabDrag ? 1.0f : 2.0f);   // the forks have exactly the thickness of the main curve (a clean, invisible join)
        auto xAt = [&](int i) { return p.getX() + (float) i * kStep; };
        const int stp = n > 700 ? 2 : 1;   // every 2nd column on wide plots; the first and the last column of a run are always kept (the joins stay exact)
        auto forIdx = [&](int a, int b, auto&& fn) { for (int k = a; k <= b; k += stp) fn(k); if (((b - a) % stp) != 0) fn(b); };
        auto strokeGlow = [&](const juce::Path& pa, juce::Colour c0, juce::Colour c1, float xa, float xb, float lw, float glowA) {
            const float span = xb - xa; const bool grad = span >= 1.0f;
            auto setFill = [&](float a, bool glow) {
                if (!grad) { g.setColour(c1.withAlpha(a)); return; }
                const float f = std::min(0.5f, 70.0f / span);   // the branch colour (and the glow) eases in over the first / last ~70 px of the fork
                const float ea = glow ? 0.0f : a;
                juce::ColourGradient gr(c0.withAlpha(ea), xa, 0.0f, c0.withAlpha(ea), xb, 0.0f, false);
                gr.addColour((double) (f * 0.35f), c0.interpolatedWith(c1, 0.10f).withAlpha(ea + (a - ea) * 0.10f));
                gr.addColour((double) (f * 0.70f), c0.interpolatedWith(c1, 0.45f).withAlpha(ea + (a - ea) * 0.50f));
                gr.addColour((double) f, c1.withAlpha(a));
                gr.addColour((double) (1.0f - f), c1.withAlpha(a));
                gr.addColour((double) (1.0f - f * 0.70f), c0.interpolatedWith(c1, 0.45f).withAlpha(ea + (a - ea) * 0.50f));
                gr.addColour((double) (1.0f - f * 0.35f), c0.interpolatedWith(c1, 0.10f).withAlpha(ea + (a - ea) * 0.10f));
                g.setGradientFill(gr);
            };
            if (glowOn && glowA > 0.0f && !dashed) { setFill(glowA * alpha, true); g.strokePath(pa, juce::PathStrokeType(lw + 2.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); }
            if (dashed) { g.setColour(c1.withAlpha(alpha)); juce::Path d; const float dl[2] = { 6.0f, 5.0f }; juce::PathStrokeType(lw).createDashedStroke(d, pa, dl, 2); g.fillPath(d); }
            else { setFill(alpha, false); g.strokePath(pa, juce::PathStrokeType(lw, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); }
        };
        // forks: one pair of lines per run of marked columns
        for (int i = 0; i < n;) {
            if (!mark[(size_t) i]) { ++i; continue; }
            int i1 = i; while (i1 + 1 < n && mark[(size_t) i1 + 1]) ++i1;
            juce::Path tp, np; bool ok = false;
            forIdx(i, i1, [&](int k) {
                const float x = xAt(k); if (!finXY(x, yT[(size_t) k]) || !finXY(x, yN[(size_t) k])) return;
                if (!ok) { tp.startNewSubPath(x, yT[(size_t) k]); np.startNewSubPath(x, yN[(size_t) k]); ok = true; } else { tp.lineTo(x, yT[(size_t) k]); np.lineTo(x, yN[(size_t) k]); }
            });
            if (ok) { strokeGlow(np, pl.amber, tonalColour(pl), xAt(i), xAt(i1), lwMain, 0.15f); strokeGlow(tp, pl.amber, transColour(pl), xAt(i), xAt(i1), lwMain, 0.15f); }
            i = i1 + 1;
        }
        // merged parts: ONE main curve
        SPath mp;
        for (int i = 0; i < n;) {
            if (fork[(size_t) i]) { ++i; continue; }
            int i1 = i; while (i1 + 1 < n && !fork[(size_t) i1 + 1]) ++i1;
            bool inM = false;
            forIdx(i, i1, [&](int k) {
                const float x = xAt(k);
                if (finXY(x, yT[(size_t) k])) { if (!inM) { mp.path.startNewSubPath(x, yT[(size_t) k]); inM = true; mp.started = true; } else mp.path.lineTo(x, yT[(size_t) k]); }
                else inM = false;
            });
            i = i1 + 1;
        }
        if (mp.started) strokeGlow(mp.path, pl.amber, pl.amber, 0.0f, 0.0f, lwMain, 0.09f);
    }
    void strokeCurve(juce::Graphics& g, const std::vector<float>& arr, juce::Colour c, float lw, float alpha, bool dashed, bool glow, float glowA = 0.16f) {
        const auto p = P(); SPath path;
        forCols(cols, [&](int i) { const float x = p.getX() + (float) i * kStep, y = yOf(std::clamp((double) arr[(size_t) i], -curRange * 8.0, curRange * 8.0)); pLine(path, x, y); });
        if (!path.started) return;
        if (glow) { g.setColour(c.withAlpha(glowA * alpha)); g.strokePath(path, juce::PathStrokeType(lw + 3.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); }
        g.setColour(c.withAlpha(alpha));
        if (dashed) { juce::Path d; const float dl[2] = { 6.0f, 5.0f }; juce::PathStrokeType(lw).createDashedStroke(d, path, dl, 2); g.fillPath(d); }
        else g.strokePath(path, juce::PathStrokeType(lw, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    // band fills read the per-band response cache (bandCurve) instead of re-evaluating the filter three times per column; on wide plots every 2nd column is enough for a soft fill
    template <typename F> void forBandCols(F&& fn) const {
        const int st = cols > 700 ? 2 : 1;
        for (int k = 0; k < cols; k += st) fn(k);
        if (st > 1 && ((cols - 1) % st) != 0) fn(cols - 1);
    }
    void fillBand(juce::Graphics& g, int i) {
        const auto& b = bv[(size_t) i]; const auto p = P(); const float z = yOf(0.0); const auto col = bandColour(i);
        const bool hf = hfAnalog(); const double srate = sr(); const double lim = (double) curRange * 8.0;
        if (isCut(b.type)) {   // the reference: a cut fills everything under its curve down to the bottom of the plot, fading downwards
            const auto& cv = bandCurve(i, 0, b, hf, srate);
            SPath pa; pLine(pa, p.getX(), p.getBottom());
            forBandCols([&](int k) { pLine(pa, p.getX() + (float) k * kStep, std::min(p.getBottom(), yOf(std::clamp((double) cv[(size_t) k], -lim, lim)))); });
            pLine(pa, p.getX() + (float) (cols - 1) * kStep, p.getBottom()); pa.closeSubPath();
            // "curtain" glass: translucent, ~20 % at the curve fading to ~2 % at the bottom, plus a luminous edge along the curve where it leaves the flat line
            const bool sel = isMulti(i); const float aTop = sel ? 0.24f : 0.20f;
            g.setGradientFill(juce::ColourGradient(col.withAlpha(aTop), 0.0f, std::min(z, p.getBottom() - 6.0f), col.withAlpha(0.02f), 0.0f, p.getBottom(), false)); g.fillPath(pa);
            curtainEdge(g, cv, col, 0); return;
        }
        for (int s = 0; s < 2; ++s) {
            if ((s == 0 && !prefs().showT) || (s == 1 && !prefs().showN) || (!hasGain(b.type) && s == 1)) continue;
            const auto& cv = bandCurve(i, s, b, hf, srate);
            SPath pa; pLine(pa, p.getX(), z);
            float yFar = z; const float yNear = z;   // the curve's furthest point from the 0 dB line decides where the gradient is at full strength
            forBandCols([&](int k) { const float yy = yOf(std::clamp((double) cv[(size_t) k], -lim, lim)); pLine(pa, p.getX() + (float) k * kStep, yy); if (std::abs(yy - z) > std::abs(yFar - z)) yFar = yy; });
            pLine(pa, p.getX() + (float) (cols - 1) * kStep, z); pa.closeSubPath();
            // "curtain" glass: ~20 % (selected ~24 %) next to the curve, fading to ~2 % towards the 0 dB line; Transient a little stronger than Tonal
            const float k = s == 0 ? 1.0f : 0.85f, aTop = (isMulti(i) ? 0.24f : 0.20f) * k;
            if (std::abs(yFar - yNear) < 2.0f) yFar = z - 2.0f;
            g.setGradientFill(juce::ColourGradient(col.withAlpha(aTop), 0.0f, yFar, col.withAlpha(0.02f), 0.0f, z, false)); g.fillPath(pa);
            curtainEdge(g, cv, col, s);
        }
    }
    // luminous 1.6 px edge in the band colour, only where the curve differs from the 0 dB line
    void curtainEdge(juce::Graphics& g, const std::vector<float>& cv, juce::Colour col, int s) {
        const auto p = P(); const float z = yOf(0.0); bool open = false; juce::Path out; const double lim = (double) curRange * 8.0;
        forBandCols([&](int k) {
            const float y = std::min(p.getBottom(), yOf(std::clamp((double) cv[(size_t) k], -lim, lim))), x = p.getX() + (float) k * kStep;
            if (!finXY(x, y)) { open = false; return; }
            if (std::abs(y - z) > 0.8f) { if (!open) { out.startNewSubPath(x, y); open = true; } else out.lineTo(x, y); } else open = false;
        });
        if (out.isEmpty()) return;
        g.setColour(col.withAlpha(s == 0 ? 0.5f : 0.4f)); g.strokePath(out, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    void drawGridStatic(juce::Graphics& g) {
        const auto& pl = pal(); const auto p = P(); const float R = curRange; const int step = gridStep();
        g.setFont(mono(11.5f));
        const auto axisCol = pl.light ? pl.text2 : juce::Colour(0xffAEB7C6);   // #AEB7C6 on dark themes
        for (int v = -((int) std::floor(R / step)) * step; v <= R + 1e-6; v += step) {
            const float y = std::round(yOf(v)) + 0.5f; g.setColour(pl.grid); g.drawLine(p.getX(), y, p.getRight(), y, 1.0f);
            if (std::abs(y - specZeroY()) < 15.0f && v != 0) continue;   // the reference: the range selector sits where the top gain label would be, so that label is not drawn
            g.setColour(v == 0 ? pl.amber : pl.amber.withAlpha(0.78f));
            g.drawText(v > 0 ? "+" + juce::String(v) : (v < 0 ? juce::String::fromUTF8("\342\210\222") + juce::String(-v) : "0"), juce::Rectangle<float>((float) getWidth() - 56.0f, y - 7, 34, 14), juce::Justification::centredLeft);
        }
        g.setColour(axisCol);
        for (int d = 0; d >= -120; d -= 10) g.drawText(juce::String(d), juce::Rectangle<float>((float) getWidth() - 40, yS(d) - 7, 34, 14), juce::Justification::centredRight);
        const double span = std::log2(VF1 / VF0); const float axisY = p.getBottom() + (prefs().piano ? kPianoH : 0.0f) + 13.0f;
        for (int dec = (int) std::floor(std::log10(VF0)); dec <= (int) std::ceil(std::log10(VF1)); ++dec)
            for (int m = 1; m < 10; ++m) {
                const double f = m * std::pow(10.0, dec); if (f < VF0 || f > VF1 || f > 20000.5) continue;   // no divisions above 20 kHz
                const float x = std::round(xOf(f)) + 0.5f; g.setColour(m == 1 ? pl.grid2 : pl.grid); g.drawLine(x, 0.0f, x, p.getBottom(), 1.0f);   // the vertical divisions run up under the header, like the reference
                if (f >= 20.0 && (m == 1 || m == 2 || m == 5 || span < 4)) { g.setColour(axisCol); g.drawText(f >= 1000 ? juce::String(f / 1000.0, 0) + "k" : juce::String((int) f), juce::Rectangle<float>(x - 20, axisY - 7, 40, 14), juce::Justification::centred); }
            }
        if (15.0 >= VF0 && 15.0 <= VF1) { const float x = std::round(xOf(15.0)) + 0.5f; g.setColour(pl.grid); g.drawLine(x, 0.0f, x, p.getBottom(), 1.0f); }   // extra division at 15 Hz (no label, like the reference)
        const float zy = std::round(yOf(0.0)) + 0.5f; g.setColour(juce::Colour(0x598ca0ff)); g.drawLine(p.getX(), zy, p.getRight(), zy, 1.0f);
    }
    // the frequency read-out that follows the cursor on the axis (the only dynamic part of the grid)
    void drawGridHover(juce::Graphics& g) {
        if (!(hover.inside && !drag.active())) return;
        const auto& pl = pal(); const auto p = P(); const float axisY = p.getBottom() + (prefs().piano ? kPianoH : 0.0f) + 13.0f;
        const double f = fOf(hover.x); const auto t = prefs().piano ? noteName(f) : fmtHz(f);
        g.setFont(mono(10.5f)); const float w = mono(10.5f).getStringWidthFloat(t) + 12.0f;
        g.setColour(juce::Colour(0xf214121a)); g.fillRect(std::round(hover.x) - w / 2, axisY - 8, w, 16.0f);
        g.setColour(pl.text); g.drawText(t, juce::Rectangle<float>(std::round(hover.x) - w / 2, axisY - 8, w, 16.0f), juce::Justification::centred);
    }
    // Static layers (CPU background + grid + labels) are drawn into an image and reused; rebuilt only when something they depend on changes (size, scale, theme, range, view, piano)
    struct LayerKey {
        int w = -1, h = -1, theme = -1; float sc = 0.0f, R = 0.0f, tgt = 0.0f, comp = 0.0f; double v0 = 0.0, v1 = 0.0; bool piano = false, gl = false; juce::uint32 c1 = 0, c2 = 0, c3 = 0;
        bool operator==(const LayerKey& o) const noexcept { return w == o.w && h == o.h && theme == o.theme && sc == o.sc && R == o.R && tgt == o.tgt && comp == o.comp && v0 == o.v0 && v1 == o.v1 && piano == o.piano && gl == o.gl && c1 == o.c1 && c2 == o.c2 && c3 == o.c3; }
    };
    juce::Image layerImg; LayerKey layerKey;
    void drawStaticLayers(juce::Graphics& g, bool gl) {
        const auto& pl = pal();
        float sc = g.getInternalContext().getPhysicalPixelScaleFactor(); if (!(sc > 0.0f) || !std::isfinite(sc)) sc = 1.0f;
        LayerKey k; k.w = getWidth(); k.h = getHeight(); k.theme = lastTheme; k.sc = sc; k.R = curRange; k.tgt = gridTgt; k.comp = compactMix; k.v0 = VF0; k.v1 = VF1; k.piano = prefs().piano; k.gl = gl;
        k.c1 = pl.plot.getARGB(); k.c2 = pl.grid.getARGB(); k.c3 = pl.amber.getARGB();
        const int iw = juce::roundToInt((float) k.w * sc), ih = juce::roundToInt((float) k.h * sc);
        if (iw <= 0 || ih <= 0 || iw > 8192 || ih > 8192) { if (!gl) paintBackgroundCpu(g); drawGridStatic(g); return; }
        if (!layerImg.isValid() || layerImg.getWidth() != iw || layerImg.getHeight() != ih || !(k == layerKey)) {
            const bool opaqueBg = !gl && (lastTheme == 0 || pl.plot.isOpaque());   // a fully opaque background: RGB image = plain copy when it is drawn (no alpha blend of a 3400 x 1000 image)
            const auto wantFmt = opaqueBg ? juce::Image::RGB : juce::Image::ARGB;
            if (!layerImg.isValid() || layerImg.getWidth() != iw || layerImg.getHeight() != ih || layerImg.getFormat() != wantFmt) layerImg = juce::Image(wantFmt, iw, ih, true);
            else layerImg.clear(layerImg.getBounds());
            juce::Graphics gi(layerImg); gi.addTransform(juce::AffineTransform::scale(sc));
            if (!gl) paintBackgroundCpu(gi);
            drawGridStatic(gi);
            layerKey = k;
        }
        g.drawImage(layerImg, 0, 0, getWidth(), getHeight(), 0, 0, iw, ih);
    }
public:
    // The same vertical divisions drawn in the header band above the plot (the editor calls this with the origin at the top of the window), so the graph reads as running under the toolbar
    // Background of the strip ABOVE the plot (the toolbar band, root coordinates 0..h): the plot's own background carried on upwards, so there is no seam where the graph starts
    // The same background is also carried under the meter column (rail: root-coordinate rectangle, may be empty)
    void paintHeaderBackground(juce::Graphics& g, float h, float width, juce::Rectangle<float> rail = {}, juce::Rectangle<float> bottom = {}) const {
        const auto& pl = pal(); const auto p = getLocalBounds().toFloat(); if (h <= 0.0f || width <= 0.0f) return;
        if (lastTheme == 0) {
            const float cy = h + p.getHeight() * 1.05f;   // same gradient as paintBackgroundCpu, with the plot origin h px lower
            juce::ColourGradient cg(juce::Colour(0xff2b2535), p.getCentreX(), cy, juce::Colour(0xff15131b), p.getCentreX() + p.getWidth() * 1.3f, cy, true);
            cg.addColour(0.52, juce::Colour(0xff1c1a25));
            juce::FillType ft(cg); ft.transform = juce::AffineTransform::scale(1.0f, p.getHeight() / (p.getWidth() * 1.3f), p.getCentreX(), cy);
            g.setFillType(ft); g.fillRect(0.0f, 0.0f, width, h); if (!rail.isEmpty()) g.fillRect(rail); if (!bottom.isEmpty()) g.fillRect(bottom);
        } else { g.setColour(pl.plot); g.fillRect(0.0f, 0.0f, width, h); if (!rail.isEmpty()) g.fillRect(rail); if (!bottom.isEmpty()) g.fillRect(bottom); }
    }
    void drawHeaderGrid(juce::Graphics& g, float h) const {
        const auto& pl = pal();
        for (int dec = (int) std::floor(std::log10(VF0)); dec <= (int) std::ceil(std::log10(VF1)); ++dec)
            for (int m = 1; m < 10; ++m) {
                const double f = m * std::pow(10.0, dec); if (f < VF0 || f > VF1 || f > 20000.5) continue;
                const float x = std::round(xOf(f)) + 0.5f; g.setColour(m == 1 ? pl.grid2 : pl.grid); g.drawLine(x, 0.0f, x, h, 1.0f);
            }
        if (15.0 >= VF0 && 15.0 <= VF1) { const float x = std::round(xOf(15.0)) + 0.5f; g.setColour(pl.grid); g.drawLine(x, 0.0f, x, h, 1.0f); }
    }
    // Combined node (default): one yellow node, Transient and Tonal move together. Dragging its small diamond / dot, or "Split" in the menu, separates the two.
    // Shelf nodes sit ON their own curve (the reference): at the corner frequency a shelf is at half its gain (in dB), so the node is drawn at gain / 2
    static double nodeK(int type) noexcept { return (type == 1 || type == 2) ? 0.5 : 1.0; }
    bool combinedBV(const BV& b) const noexcept { return hasGain(b.type) && prefs().showT && prefs().showN && !b.split && std::abs(b.tG - b.nG) < 0.05; }
    bool isCombined(int bi) const noexcept { return bi >= 0 && bi < kNumBands && bv[(size_t) bi].placed && combinedBV(bv[(size_t) bi]); }
    bool anyPlaced() const noexcept { for (int i = 0; i < kNumBands; ++i) if (bv[(size_t) i].placed) return true; return false; }
    void setSplitMode(int bi, bool split, int stream) {   // split = true: separate nodes; false: combine (both gains take the clicked stream's value, T when unknown)
        if (bi < 0 || bi >= kNumBands) return; auto& b = ps.b[(size_t) bi];
        if (!split && hasGain(b.type.getInt())) { const float gv = stream == 1 ? b.nGain.get() : b.tGain.get(); b.tGain.commit(gv); b.nGain.commit(gv); }
        b.split.commitBool(split); selectOnly(bi); if (host.commit) host.commit();
    }
private:
    // Transient (diamond) / Tonal (dot) markers above / below a combined node: the same layout as the split markers of the hover preview
    std::array<unsigned, kNumBands> touchStamp{}; unsigned touchCounter = 0; int rotateTo = -1;
    double pickPriority(int i) const { return i == sel ? 1e12 : (isMulti(i) ? 1e11 : (double) touchStamp[(size_t) i]); }   // overlapped nodes: the selected band wins, then the most recently touched one
    std::vector<int> overlapped(const Handle& h) const {   // OTHER bands whose nodes sit under this one (<= 8 px), in frequency order
        std::vector<int> v; for (auto& o : handles()) if (o.i != h.i && std::hypot(o.x - h.x, o.y - h.y) <= 8.0f && std::find(v.begin(), v.end(), o.i) == v.end()) v.push_back(o.i);
        std::sort(v.begin(), v.end(), [this](int a, int b) { return bv[(size_t) a].freq < bv[(size_t) b].freq; }); return v;
    }
    bool stacked2(const Handle& h) const { return h.stacked; }
    struct StackMarker { int i = -1, s = 0; float x = 0, y = 0, nodeY = 0; };   // split band whose Transient and Tonal nodes sit on top of each other: diamond to the left, dot to the right
    StackMarker stackMarkerAt(juce::Point<float> pt) const {
        auto hs = handles();
        for (auto& a : hs) { if (a.s != 0) continue;
            for (auto& b : hs) if (b.i == a.i && b.s == 1 && std::abs(b.y - a.y) < 10.0f && std::abs(b.x - a.x) < 2.0f) {
                if (std::hypot(pt.x - (a.x - 15.0f), pt.y - a.y) <= 8.0f) return { a.i, 0, a.x - 15.0f, a.y, a.y };
                if (std::hypot(pt.x - (a.x + 15.0f), pt.y - a.y) <= 8.0f) return { a.i, 1, a.x + 15.0f, a.y, a.y };
            } }
        return {};
    }
    struct CombMarker { int i = -1, s = 0; float x = 0, y = 0, nodeY = 0; };
    // Dynamic Range marker (the small up / down triangles of a selected dynamic node): sits at gain + signed range (limited to +-30 dB) and can be dragged vertically
    struct RangeMark { int i = -1, s = 0; float x = 0, y = 0, nodeY = 0; double gStat = 0.0, rng = 0.0; bool valid() const noexcept { return i >= 0; } };
    RangeMark rangeMarkAt(juce::Point<float> pt) const {
        for (const auto& h : handles()) {
            if (h.s > 3 || h.s == 2) continue;
            const auto& b = bv[(size_t) h.i]; if (!b.on || !isMulti(h.i)) continue;
            const bool comb = h.s == 3; const int st = comb ? (b.dTon ? 0 : 1) : h.s;
            if (!(st == 0 ? b.dTon : b.dNon)) continue;
            const double gStat = hasGain(b.type) ? (st == 0 ? b.tG : b.nG) : 0.0, rng = st == 0 ? b.rngT : b.rngN;
            const float yCap = yOf(nodeK(b.type) * std::clamp(gStat + rng, -30.0, 30.0)); if (!finXY(h.x, yCap)) continue;
            const float dm = std::hypot(pt.x - h.x, (pt.y - yCap) * 0.8f), dn = std::hypot(pt.x - h.x, pt.y - h.y);
            if (std::abs(pt.x - h.x) <= 8.0f && std::abs(pt.y - yCap) <= 9.0f && dm < dn - 1.0f) return { h.i, st, h.x, yCap, h.y, gStat, rng };
        }
        return {};
    }
    void startRangeDrag(const RangeMark& rm, juce::Point<float> pt) {
        const bool comb = combinedBV(bv[(size_t) rm.i]);
        if (sel != rm.i) { sel = rm.i; if (host.selectionChanged) host.selectionChanged(); }
        Drag d; d.kind = Drag::Range; d.i = rm.i; d.s = rm.s; d.mode = comb ? 'L' : (rm.s == 0 ? 'T' : 'N'); d.dy = pt.y - rm.y; d.g0 = (float) rm.gStat; d.moved = false;
        closeGestures(); drag = d; auto& b = ps.b[(size_t) rm.i];
        if (comb) { for (PH* q : { &b.dynT.range, &b.dynN.range }) { q->begin(); openG.push_back({ *q, 0.0f }); } }
        else { PH* q = rm.s == 0 ? &b.dynT.range : &b.dynN.range; q->begin(); openG.push_back({ *q, 0.0f }); }
    }
    void dragRange(juce::Point<float> pt) {
        const double g0 = (double) drag.g0, marker = std::clamp((double) dbOf(pt.y - drag.dy) / nodeK(ps.b[(size_t) drag.i].type.getInt()), -30.0, 30.0);   // the marker never leaves +-30 dB
        const float r = (float) std::clamp(std::round((marker - g0) * 10.0) / 10.0, -30.0, 30.0);
        auto& b = ps.b[(size_t) drag.i];
        if (drag.mode == 'L') { b.dynT.range.set(r); b.dynN.range.set(r); } else if (drag.s == 0) b.dynT.range.set(r); else b.dynN.range.set(r);
        tip = tr("Dynamic Range  ", "Plaja dinamic\304\203  ") + (r > 0.0f ? "+" : "") + juce::String(r, 1) + " dB"; tipPos = { pt.x, pt.y - 22.0f };
        readBands(); computeCurves();
    }
    CombMarker combMarkerAt(juce::Point<float> pt) const {
        for (int i = 0; i < kNumBands; ++i) {
            const auto& b = bv[(size_t) i]; if (!b.placed || !combinedBV(b) || b.freq < VF0 * 0.98 || b.freq > VF1 * 1.02) continue;
            const float x = xOf(b.freq), y = yOf(b.tG * nodeK(b.type));
            if (std::hypot(pt.x - x, pt.y - (y - kMarkOff)) <= 9.5f) return { i, 0, x, y - kMarkOff, y };
            if (std::hypot(pt.x - x, pt.y - (y + kMarkOff)) <= 9.5f) return { i, 1, x, y + kMarkOff, y };
        }
        return {};
    }
    void drawHandle(juce::Graphics& g, const Handle& h) {
        const auto& pl = pal(); const auto& b = bv[(size_t) h.i]; const bool selected = isMulti(h.i); const auto c = bandColour(h.i);
        const bool off = !b.on;   // disabled band: the node stays, greyed out
        const auto grey = pl.text3.interpolatedWith(pl.text2, 0.3f);
        const bool comb = h.s == 3;   // combined Transient + Tonal node
        const auto ring = off ? pl.text2.withAlpha(0.85f) : (h.s == 0 ? transColour(pl) : (h.s == 1 ? tonalColour(pl) : juce::Colours::white));
        if (selected && !comb) { g.setColour((off ? grey : c).withAlpha(0.25f)); g.fillEllipse(h.x - 16, h.y - 16, 32, 32); }   // (the combined node has its own single radial glow below)
        auto dynInd = [&](int st) {
            const bool dynOn = b.on && (st == 0 ? b.dTon : b.dNon);
            if (!dynOn) return;
            const auto sc = pl.green;   // compression / expansion indicators: the same green as the GPU switch (much better contrast against the orange / blue nodes)
            const double grS = st == 0 ? b.grT : b.grN, rngS = st == 0 ? b.rngT : b.rngN, rng = std::abs(rngS), gStat = hasGain(b.type) ? (st == 0 ? b.tG : b.nG) : 0.0;
            const float amt = prefs().reducedAnim ? 0.0f : (float) std::clamp(std::abs(grS) / std::max(0.5, rng), 0.0, 1.0);
            // gain-reduction arc (2.5 px) around the node, filled proportionally to |reduction| / range
            juce::Path a0; a0.addCentredArc(h.x, h.y, 12, 12, 0, 0, juce::MathConstants<float>::twoPi, true);
            g.setColour(pl.green.withAlpha(0.25f)); g.strokePath(a0, juce::PathStrokeType(2.5f));
            if (amt > 0.002f) {   // direction tells the mode: the arc grows to the LEFT from the top = compression, to the RIGHT = expansion
                const float sw = amt * juce::MathConstants<float>::twoPi; juce::Path a1;
                if (rngS < 0.0) a1.addCentredArc(h.x, h.y, 12, 12, 0, -sw, 0, true); else a1.addCentredArc(h.x, h.y, 12, 12, 0, 0, sw, true);
                g.setColour(pl.green); g.strokePath(a1, juce::PathStrokeType(2.5f));
            }
            // selected band: the reference-style range marker (small up / down triangles) at the dynamic limit (gain +- range)
            if (selected) {
                const double dir = rngS < 0.0 ? -1.0 : 1.0;   // compression pulls the gain down, expansion pushes it up
                const float yCap = yOf(nodeK(b.type) * std::clamp(gStat + dir * rng, -30.0, 30.0));
                if (finXY(h.x, yCap)) { g.setColour(juce::Colour(0xffF0F0F5).withAlpha(0.9f)); juce::Path up, dn; up.addTriangle(h.x - 3.5f, yCap - 0.8f, h.x + 3.5f, yCap - 0.8f, h.x, yCap - 6.0f); dn.addTriangle(h.x - 3.5f, yCap + 0.8f, h.x + 3.5f, yCap + 0.8f, h.x, yCap + 6.0f); g.fillPath(up); g.fillPath(dn); }
            }
        };
        if (comb) dynInd(b.dTon ? 0 : 1); else if (h.s < 2) dynInd(h.s);
        if (comb) {
            // yellow, luminous node (the colour of the main curve) with the Transient diamond above and the Tonal dot below
            const auto yel = off ? grey : pl.amber;
            const bool hovN = hover.inside && hover.h.i == h.i;
            if (!off && std::isfinite(h.x) && std::isfinite(h.y)) {   // ONE soft radial glow (no hard-edged discs): grows with hover / selection
                const float gR = selected ? 26.0f : (hovN ? 22.0f : 20.0f), gA = selected ? 0.55f : (hovN ? 0.42f : 0.30f);
                juce::ColourGradient cg(yel.withAlpha(gA), h.x, h.y, yel.withAlpha(0.0f), h.x + gR, h.y, true); cg.addColour(0.45, yel.withAlpha(gA * 0.55f));
                g.setGradientFill(cg); g.fillEllipse(h.x - gR, h.y - gR, gR * 2.0f, gR * 2.0f);
            }
            const float cr = selected ? 7.4f : 6.8f, cw = selected ? 2.4f : 1.8f;
            g.setColour(yel.brighter(0.15f)); g.fillEllipse(h.x - cr, h.y - cr, cr * 2.0f, cr * 2.0f);
            g.setColour(off ? pl.text2.withAlpha(0.85f) : juce::Colours::white.withAlpha(0.95f)); g.drawEllipse(h.x - cr, h.y - cr, cr * 2.0f, cr * 2.0f, cw);
            g.setColour(juce::Colour(0xff0b0a10)); g.setFont(mono(9.0f)); g.drawText(juce::String(h.i + 1), juce::Rectangle<float>(h.x - 8, h.y - 6.5f, 16, 14), juce::Justification::centred);
            const auto hm = combMarkerAt({ hover.x, hover.y }); const float a = (selected || hovN || hm.i == h.i) ? 1.0f : 0.55f, mw = selected ? 2.4f : 1.8f;
            for (int k = 0; k < 2; ++k) {
                const float my = h.y + (k == 0 ? -kMarkOff : kMarkOff); const bool hot = hm.i == h.i && hm.s == k; const auto mc = off ? grey : (k == 0 ? transColour(pl) : tonalColour(pl));
                if (hot) { g.setColour(mc.withAlpha(0.28f)); g.fillEllipse(h.x - 10.0f, my - 10.0f, 20.0f, 20.0f); }
                if (k == 0) drawTransShape(g, h.x, my, 6.2f, mc.withAlpha(a), mw); else drawTonalShape(g, h.x, my, 6.2f, mc.withAlpha(a), mw);
            }
            return;
        }
        {   // Transient = diamond (angular, percussive), Tonal = ring (sustain): outline only, dark centre, the band number in the band colour
            const float rw = selected ? 2.4f : 2.0f, rc = 6.8f; const auto dark = juce::Colour(0xff0b0a10).withAlpha(0.92f);
            if (h.s == 0) { g.setColour(dark); g.fillPath(transShapePath(h.x, h.y, rc)); drawTransShape(g, h.x, h.y, rc, ring, rw); }
            else { g.setColour(dark); g.fillEllipse(h.x - rc, h.y - rc, rc * 2.0f, rc * 2.0f); drawTonalShape(g, h.x, h.y, rc, ring, rw); }
            g.setColour(off ? grey : c); g.setFont(mono(9.0f)); g.drawText(juce::String(h.i + 1), juce::Rectangle<float>(h.x - 8, h.y - 6.5f, 16, 14), juce::Justification::centred);
        }
    }
    int soloMode(int i) const { const auto& h = ps.b[(size_t) i]; const bool t = h.soloT.getBool(), n = h.soloN.getBool(); return t && n ? 3 : (t ? 1 : (n ? 2 : 0)); }   // 0 none, 1 Transient, 2 Tonal, 3 both
    void drawHandles(juce::Graphics& g) {
        auto hs = handles();
        // Solo feedback: bands that are soloed pulse a ring + "S" badge in the mode colour, every other node fades to ~35 %
        bool anySolo = false; for (int i = 0; i < kNumBands; ++i) if (soloMode(i) != 0) { anySolo = true; break; }
        auto drawOne = [&](const Handle& h) {
            const int sm = soloMode(h.i);
            if (anySolo && sm == 0) { g.beginTransparencyLayer(0.35f); drawHandle(g, h); g.endTransparencyLayer(); return; }
            drawHandle(g, h);
            if (sm != 0) {
                const auto& pl = pal(); const auto mc = sm == 1 ? transColour(pl) : (sm == 2 ? tonalColour(pl) : pl.amber);
                const float ph = (float) (0.5 + 0.5 * std::sin(juce::Time::getMillisecondCounterHiRes() * 0.006));
                g.setColour(mc.withAlpha(0.35f + 0.5f * ph)); g.drawEllipse(h.x - 15.0f - 2.0f * ph, h.y - 15.0f - 2.0f * ph, 30.0f + 4.0f * ph, 30.0f + 4.0f * ph, 2.0f);
                const auto bd = juce::Rectangle<float>(h.x + 8.0f, h.y - 20.0f, 13.0f, 13.0f);
                g.setColour(mc); g.fillEllipse(bd); g.setColour(juce::Colour(0xff0b0a10)); g.setFont(uiSemi(9.0f)); g.drawText("S", bd, juce::Justification::centred);
            }
        };
        // (no line between the Transient and Tonal nodes any more: the split of the curve already shows it)
        for (auto& h : hs) if (!isMulti(h.i) && !(grabGhost.on && drag.active() && drag.fromGrab && h.i == drag.i)) drawOne(h);
        for (auto& h : hs) if (isMulti(h.i) && h.i != sel && !(grabGhost.on && drag.active() && drag.fromGrab && h.i == drag.i)) drawOne(h);
        std::vector<Handle> top; for (auto& h : hs) if (h.i == sel) top.push_back(h);
        std::sort(top.begin(), top.end(), [](const Handle& a, const Handle& b) { return a.s > b.s; });
        for (auto& h : top) if (!(grabGhost.on && drag.active() && drag.fromGrab && h.i == drag.i)) drawOne(h);
        for (auto& h : hs) {   // overlapped bands: the pickable node carries a count badge; stacked T/N nodes show their grab markers when the mouse is near
            const auto& pl = pal();
            if (h.s != 1 || true) {
                const auto ov = overlapped(h);
                if (!ov.empty() && h.s != 1) { bool top1 = true; for (int o : ov) if (pickPriority(o) > pickPriority(h.i)) top1 = false;
                    if (top1) { const auto bd = juce::Rectangle<float>(h.x - 21.0f, h.y - 20.0f, 13.0f, 13.0f); g.setColour(pl.text); g.fillEllipse(bd); g.setColour(juce::Colour(0xff0b0a10)); g.setFont(uiSemi(9.0f)); g.drawText(juce::String(1 + (int) ov.size()), bd, juce::Justification::centred); } }
            }
            if (h.s == 0 && hover.inside) for (auto& o : hs) if (o.i == h.i && o.s == 1 && std::abs(o.y - h.y) < 10.0f && std::abs(o.x - h.x) < 2.0f && std::hypot(hover.x - h.x, hover.y - h.y) < 30.0f) {
                const auto hm = stackMarkerAt({ hover.x, hover.y });
                for (int k = 0; k < 2; ++k) {
                    const float mx = h.x + (k == 0 ? -15.0f : 15.0f), my = h.y; const bool hot = hm.i == h.i && hm.s == k; const auto mc = k == 0 ? transColour(pl) : tonalColour(pl);
                    if (hot) { g.setColour(mc.withAlpha(0.28f)); g.fillEllipse(mx - 10.0f, my - 10.0f, 20.0f, 20.0f); }
                    g.setColour(juce::Colours::black.withAlpha(0.45f)); g.fillEllipse(mx - 7.5f, my - 7.5f, 15.0f, 15.0f);
                    if (k == 0) drawTransShape(g, mx, my, 5.0f, mc, 1.8f); else drawTonalShape(g, mx, my, 5.0f, mc, 1.8f);
                }
            }
        }
    }
    void drawPiano(juce::Graphics& g) {
        if (!prefs().piano) return; const auto& pl = pal(); const auto p = P(); const float y0 = p.getBottom(), h = kPianoH;
        g.setColour(juce::Colour(0xe608070c)); g.fillRect(p.getX(), y0, p.getWidth(), h);
        const int m0 = (int) std::floor(hz2midi(VF0)), m1 = (int) std::ceil(hz2midi(VF1));
        for (int m = m0; m <= m1; ++m) {
            const int n = ((m % 12) + 12) % 12; const bool black = n == 1 || n == 3 || n == 6 || n == 8 || n == 10;
            const float a = xOf(midi2hz(m - 0.5)), b = xOf(midi2hz(m + 0.5)); const bool hov = piano.hover == m;
            g.setColour((hov ? pl.amber : (black ? pl.raise : pl.text3)).withAlpha(hov ? 0.9f : (black ? 1.0f : 0.3f)));
            g.fillRect(std::max(p.getX(), a) + 0.5f, y0 + 1, std::max(1.0f, std::min(p.getRight(), b) - std::max(p.getX(), a) - 1), black ? h * 0.6f : h - 2);
            if (m % 12 == 0 && b - a > 4) { g.setColour(pl.text3); g.setFont(mono(9.0f)); g.drawText("C" + juce::String(m / 12 - 1), juce::Rectangle<float>((a + b) / 2 - 12, y0 + h - 12, 24, 11), juce::Justification::centred); }
        }
        for (int i = 0; i < kNumBands; ++i) { if (!bv[(size_t) i].on) continue; const float x = xOf(bv[(size_t) i].freq); if (x < p.getX() || x > p.getRight()) continue; g.setColour(bandColour(i)); g.fillEllipse(x - 3.6f, y0 + h - 8.6f, 7.2f, 7.2f); }
    }
    // Subtle grid glow around the cursor: the same grid lines re-stroked with a radial white gradient (alpha 0.12 in the centre -> 0 at 120 px)
    void drawGridGlow(juce::Graphics& g) {
        if (!hover.inside || drag.active() || bgPress.active || grab.on || !std::isfinite(hover.x) || !std::isfinite(hover.y)) return;
        const auto p = P(); if (hover.x < p.getX() || hover.x > p.getRight() || hover.y < p.getY() || hover.y > p.getBottom()) return;
        constexpr float kR = 120.0f;
        if (!gradOk(hover.x, hover.y, hover.x + kR, hover.y)) return;
        juce::Graphics::ScopedSaveState ss(g); g.reduceClipRegion(p.toNearestInt());
        g.setGradientFill(juce::ColourGradient(juce::Colours::white.withAlpha(0.12f), hover.x, hover.y, juce::Colours::white.withAlpha(0.0f), hover.x + kR, hover.y, true));
        const float R = curRange; const int step = gridStep();
        for (int v = -((int) std::floor(R / step)) * step; v <= R + 1e-6; v += step) {
            const float y = std::round(yOf(v)) + 0.5f; if (std::abs(y - hover.y) < kR) g.drawLine(p.getX(), y, p.getRight(), y, 1.0f);
        }
        for (int dec = (int) std::floor(std::log10(VF0)); dec <= (int) std::ceil(std::log10(VF1)); ++dec)
            for (int m = 1; m < 10; ++m) {
                const double f = m * std::pow(10.0, dec); if (f < VF0 || f > VF1 || f > 20000.5) continue;
                const float x = std::round(xOf(f)) + 0.5f; if (std::abs(x - hover.x) < kR) g.drawLine(x, p.getY(), x, p.getBottom(), 1.0f);
            }
    }
    // Band preview kind under the cursor: Low Cut / High Cut at the side edges, Low / High Shelf at the extreme top / bottom of the side edges, Bell elsewhere
    // The 6 automatic shapes (identical to the reference), used by BOTH the hover preview and band creation:
    //   f < 35 Hz: gain >= -3 dB -> Low Shelf, else Low Cut 12 dB/oct;   f > 13 kHz: gain >= -3 dB -> High Shelf, else High Cut 12 dB/oct;
    //   35 Hz .. 13 kHz: gain <= -10 dB -> Notch (Q 16), otherwise Bell (Q 1).
    struct AutoShape { int type = 0, slope = 1; float q = 1.0f; double freq = 1000.0; float gain = 0.0f; };
    AutoShape autoShape(float x, float y) const {
        AutoShape a; const double f = std::min(20000.0, fOf(x)); const float g = std::clamp(dbOf(y), -30.0f, 30.0f); a.freq = f; a.gain = g;
        if (f < 35.0 || f > 13000.0) {
            const bool low = f < 35.0;
            if (g >= -3.0f) { a.type = low ? 1 : 2; a.q = 1.0f; }
            else { a.type = low ? 3 : 4; a.slope = 1; a.q = 1.0f; a.gain = 0.0f; a.freq = fOf(low ? x + 10 : x - 10); }   // cut: same inset as before, so the knee sits at the cursor
        }
        else if (y >= P().getY() + 0.90f * P().getHeight()) { a.type = 5; a.q = 16.0f; a.gain = 0.0f; }   // Notch zone = last 10 % of the plot height, whatever the Y scale (3 / 6 / 12 / 30 dB)
        else { a.type = 0; a.q = 1.0f; }
        return a;
    }
    bool previewShelfZone(float x, float y) const { return edgeZone(x) != 0 && std::abs(dbOf(y)) > 0.75f * curRange; }
    // Band Preview: ~120 ms delay only after entering the plot / leaving a node, ~100 ms fade-in, then it follows the cursor continuously (~25 ms smoothing);
    // ~120 ms fade-out when the cursor leaves, hovers a node or Spectrum Grab starts. Spectrum Grab: grabA 0 -> 1 in ~520 ms.
    void updateAnim(double now) {
        const float dt = (float) std::clamp(now - prev.last, 0.0, 50.0); prev.last = now;
        const auto p = P();
        const bool want = hover.inside && std::isfinite(hover.x) && std::isfinite(hover.y) && hover.y <= p.getBottom() && !drag.active() && !bgPress.active
                          && !grab.on && !sketch.on && !hover.h.valid() && combMarkerAt({ hover.x, hover.y }).i < 0 && piano.hover < 0 && !inBubbleZone();
        if (!want) prev.ready = false; else if (!prev.prevWant) { prev.enterAt = now; prev.ready = false; }
        prev.prevWant = want;
        {   // split markers: lock the anchor when the cursor rests, release it when the cursor leaves (> 34 px) or something else takes over
            const bool both = prefs().showT && prefs().showN;
            if (std::hypot(hover.x - prev.lastHx, hover.y - prev.lastHy) > 2.5f) { prev.stillSince = now; prev.lastHx = hover.x; prev.lastHy = hover.y; }
            if (!want || !both) prev.lock = false;
            else if (!prev.lock && prev.ready && prev.alpha > 0.9f && now - prev.stillSince > 650.0 && autoShape(prev.sx, prev.sy).type <= 2) { prev.lock = true; prev.lx = prev.sx; prev.ly = prev.sy; }
            else if (prev.lock && std::hypot(hover.x - prev.lx, hover.y - prev.ly) > 34.0f) prev.lock = false;
            prev.markHover = prev.lock ? markerAt({ hover.x, hover.y }) : -1;
            prev.lockA = std::clamp(prev.lockA + (prev.lock ? dt / 200.0f : -dt / 90.0f), 0.0f, 1.0f);
        }
        if (want && !prev.ready && now - prev.enterAt >= 120.0) prev.ready = true;
        if (want) {
            if (prev.alpha <= 0.001f && !prev.ready) { prev.sx = hover.x; prev.sy = hover.y; }
            else if (prev.markHover < 0) { const float k = 1.0f - std::exp(-dt / 25.0f); prev.sx += (hover.x - prev.sx) * k; prev.sy += (hover.y - prev.sy) * k; }   // frozen while the cursor is on a split marker
        }
        if (!std::isfinite(prev.sx) || !std::isfinite(prev.sy)) { prev.sx = hover.x; prev.sy = hover.y; }
        prev.alpha = std::clamp(prev.alpha + (prev.ready ? dt / 100.0f : -dt / 120.0f), 0.0f, 1.0f);
        grabA = std::clamp(grabA + (grab.on ? dt / 520.0f : -dt / 140.0f), 0.0f, 1.0f);   // slower fade-in (~520 ms), quick fade-out
        // elastic deformation of the frozen layer while a band created from Spectrum Grab is dragged (follows the band's bell with a soft lag)
        const bool dragging = drag.active() && drag.fromGrab && drag.kind == Drag::Band && drag.i >= 0 && drag.i < kNumBands && bv[(size_t) drag.i].on;
        if (dragging || !grabBump.empty()) {
            if ((int) grabBump.size() != cols) grabBump.assign((size_t) std::max(cols, 0), 0.0f);
            const float k = 1.0f - std::exp(-dt / 22.0f); float mx = 0.0f; const int sIdx = prefs().showT ? 0 : 1;
            for (int i = 0; i < cols; ++i) {
                float tgt = 0.0f;
                if (dragging) { const double m = bandDbAt(bv[(size_t) drag.i], colF[(size_t) i], sIdx); tgt = std::isfinite(m) ? yOf(std::clamp(m, -(double) curRange * 3.0, (double) curRange * 3.0)) - yOf(0.0) : 0.0f; }   // PIXELS, 1:1 with the node: the frozen peak moves exactly with the cursor
                auto& b = grabBump[(size_t) i]; b += (tgt - b) * k; if (!std::isfinite(b)) b = 0.0f; mx = std::max(mx, std::abs(b));
            }
            if (!dragging && mx < 0.3f) grabBump.clear();
        }
    }
    void drawPreview(juce::Graphics& g) {
        if (drag.active() || bgPress.active || grab.on || sketch.on) return;
        const auto p = P();
        const float a = prev.alpha; if (a <= 0.003f || !finXY(prev.sx, prev.sy)) return;
        const float x = std::clamp(prev.sx, p.getX(), p.getRight()), y = std::clamp(prev.sy, p.getY(), p.getBottom());
        const auto as = autoShape(x, y);
        SPath path;
        for (int k = 0; k < cols; ++k) {
            const double f = colF[(size_t) k];
            const double m = eq::magDb(as.type, as.freq, as.q, as.gain, as.slope, f, hfAnalog(), sr());
            if (!std::isfinite(m)) continue;
            const float xx = p.getX() + (float) k * kStep, yy = yOf(std::clamp(m, -curRange * 2.6, curRange * 2.6));   // the cursor can reach ~-1.9 R at the bottom edge: the Bell tip is never clipped
            if (finXY(xx, yy)) pLine(path, xx, yy);
        }
        if (!path.started) return;
        const int ci = std::clamp((int) std::round((x - p.getX()) / kStep), 0, cols - 1);
        const double eqDb = std::clamp((double) curT[(size_t) ci], -(double) curRange, (double) curRange);
        const float cy = yOf(eqDb);
        // opacity follows how far the cursor is from the EQ curve: 0.08 on the curve, rising linearly to 0.52 at >= 10 dB away
        const float dev = std::min(1.0f, (float) std::abs((double) dbOf(y) - eqDb) / 10.0f);
        const float lineA = (0.08f + 0.44f * dev) * a;
        juce::Graphics::ScopedSaveState ss(g);
        const float reach = 220.0f;   // the outline melts away horizontally, +-220 px around the cursor
        juce::ColourGradient fade(juce::Colours::white.withAlpha(0.0f), x - reach, 0.0f, juce::Colours::white.withAlpha(0.0f), x + reach, 0.0f, false);
        fade.addColour(0.5, juce::Colours::white.withAlpha(lineA));
        g.setGradientFill(fade);
        if (hasSelection()) {   // a band is already selected: dashed outline (a plain click on the background will deselect it), like the reference
            juce::Path dashed; const float dl[2] = { 5.0f, 4.0f }; juce::PathStrokeType(1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createDashedStroke(dashed, path, dl, 2);
            g.fillPath(dashed);
        } else g.strokePath(path, juce::PathStrokeType(1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        // bright dot with a soft halo on the EQ curve when the cursor is within 18 px of it
        if (finXY(x, cy) && std::abs(y - cy) < 18.0f) {
            const float k = 1.0f - std::abs(y - cy) / 18.0f;
            g.setColour(juce::Colours::white.withAlpha(0.14f * a * k)); g.fillEllipse(x - 8.0f, cy - 8.0f, 16.0f, 16.0f);
            g.setColour(juce::Colours::white.withAlpha(0.95f * a)); g.fillEllipse(x - 2.5f, cy - 2.5f, 5.0f, 5.0f);
        }
        drawSplitMarkers(g);
    }
    void drawSplitMarkers(juce::Graphics& g) {
        const float la = prev.lockA * prev.alpha; if (la <= 0.01f) return; const auto& pl = pal();
        const float x = prev.lx, y = prev.ly;
        g.setColour(juce::Colours::white.withAlpha(0.55f * la)); g.drawEllipse(x - 7.0f, y - 7.0f, 14.0f, 14.0f, 1.3f);
        g.setColour(juce::Colours::black.withAlpha(0.25f * la)); g.fillEllipse(x - 6.0f, y - 6.0f, 12.0f, 12.0f);
        for (int s = 0; s < 2; ++s) {
            const float cy = y + (s == 0 ? -kMarkOff : kMarkOff); const bool hot = prev.markHover == s; const float r = hot ? 6.2f : 4.6f;
            const auto col = s == 0 ? transColour(pl) : tonalColour(pl);
            g.setColour(juce::Colour(0xff14121a).withAlpha(0.85f * la)); g.fillEllipse(x - 9.0f, cy - 9.0f, 18.0f, 18.0f);
            if (s == 0) drawTransShape(g, x, cy, r + 0.6f, col.withAlpha((hot ? 1.0f : 0.8f) * la), 1.8f); else drawTonalShape(g, x, cy, r + 0.6f, col.withAlpha((hot ? 1.0f : 0.8f) * la), 1.8f);
            if (hot) { g.setColour(col.withAlpha(0.55f * la)); g.drawEllipse(x - 9.0f, cy - 9.0f, 18.0f, 18.0f, 1.2f); }
        }
    }
    // ---- Spectrum Grab layer: frozen copy of the peak curve (1024 points), drawn over the live spectrum ----
    static juce::Colour grabColour() noexcept { return pal().light ? juce::Colour(0xffd99600) : juce::Colour(0xffffc428); }   // label / marker colour: amber like the reference, apart from the Transient (pink) and Tonal (blue) colours
    static juce::Colour grabLineColour() noexcept { return pal().light ? juce::Colour(0xff3c2800) : juce::Colours::white; }   // spectrum outline
    static juce::Colour grabFillColour() noexcept { return pal().light ? juce::Colour(0xff785000) : juce::Colour(0xfffff3d6); }   // warm, neutral fill
    void updateGrabHeld(float dtMs, bool reset) {
        if (cols < 2 || (int) dO.size() < cols) return;
        if (reset || (int) grabHeld.size() != cols) { grabHeld.assign((size_t) cols, -120.0f); grabAge.assign((size_t) cols, 0.0f); for (int i = 0; i < cols; ++i) grabHeld[(size_t) i] = std::isfinite(dO[(size_t) i]) ? dO[(size_t) i] : -120.0f; return; }
        for (int i = 0; i < cols; ++i) {
            const float v = std::isfinite(dO[(size_t) i]) ? dO[(size_t) i] : -120.0f; auto& h = grabHeld[(size_t) i]; auto& a = grabAge[(size_t) i];
            if (v >= h) { h = v; a = 0.0f; } else { a += dtMs; if (a > 2000.0f) h = std::max(v, h - 6.0f * dtMs / 1000.0f); }
        }
    }
    void captureGrabLayer() {
        if (cols < 2 || (int) dO.size() < cols) return;
        const auto& src = ((int) grabHeld.size() >= cols) ? grabHeld : dO;
        for (int k = 0; k < (int) grabLayer.size(); ++k) {
            const float pos = (float) k / (float) (grabLayer.size() - 1) * (float) (cols - 1); const int i0 = std::clamp((int) pos, 0, cols - 2); const float fr = pos - (float) i0;
            const float v = src[(size_t) i0] + (src[(size_t) i0 + 1] - src[(size_t) i0]) * fr; grabLayer[(size_t) k] = std::isfinite(v) ? v : -120.0f;
        }
        grabLayerOk = true;
    }
    float grabLayerAt(int i) const {
        const float pos = (float) i / (float) std::max(1, cols - 1) * (float) (grabLayer.size() - 1); const int k0 = std::clamp((int) pos, 0, (int) grabLayer.size() - 2); const float fr = pos - (float) k0;
        return grabLayer[(size_t) k0] + (grabLayer[(size_t) k0 + 1] - grabLayer[(size_t) k0]) * fr;
    }
    void drawGrabLayer(juce::Graphics& g) {
        if (cols < 2 || (int) dO.size() < cols) return;
        const auto p = P(); const float e = 1.0f - std::pow(1.0f - std::clamp(grabA, 0.0f, 1.0f), 3.0f);   // ease-out: the layer rises from the live curve to the frozen one
        const bool bump = (int) grabBump.size() >= cols; SPath line, area; float yMin = p.getBottom(); const float yBot = p.getBottom();
        pLine(area, p.getX(), yBot);
        for (int i = 0; i < cols; ++i) {
            const float live = std::isfinite(dO[(size_t) i]) ? dO[(size_t) i] : -120.0f;
            const float frozen = grabLayerAt(i);
            const float x = p.getX() + (float) i * kStep, y = yS(live + (frozen - live) * e) + (bump ? grabBump[(size_t) i] * e : 0.0f);   // band gain applied to the frozen curve as a pixel shift (the reference)
            if (!finXY(x, y)) continue; yMin = std::min(yMin, y); pLine(line, x, y); pLine(area, x, y);
        }
        if (!line.started) return;
        pLine(area, p.getX() + (float) (cols - 1) * kStep, yBot); area.closeSubPath();
        juce::Graphics::ScopedSaveState ss(g); const auto c = grabFillColour(), lc = grabLineColour();
        if (gradOk(0.0f, yMin, 0.0f, yBot)) g.setGradientFill(juce::ColourGradient(c.withAlpha(0.30f * grabA), 0.0f, yMin, c.withAlpha(0.05f * grabA), 0.0f, yBot, false));
        else g.setColour(c.withAlpha(0.14f * grabA));
        g.fillPath(area);
        g.setColour(lc.withAlpha(0.10f * grabA)); g.strokePath(line, juce::PathStrokeType(4.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(lc.withAlpha(grabA)); g.strokePath(line, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    void setC(juce::Graphics& g, juce::Colour c) const { g.setColour(c.withMultipliedAlpha(grabA)); }   // setColour would drop a setOpacity, so the Grab fade multiplies the alpha instead
    void drawGhostNode(juce::Graphics& g, float x, float y, float a) {   // the reference: small grey node on the peak
        const float NR = 6.0f; g.setColour(juce::Colour(0xffC9C9D2).withAlpha(0.22f * a)); g.fillEllipse(x - NR - 3.0f, y - NR - 3.0f, (NR + 3.0f) * 2.0f, (NR + 3.0f) * 2.0f);
        g.setColour(juce::Colour(0xffB4B4BE).withAlpha(a)); g.fillEllipse(x - NR, y - NR, NR * 2.0f, NR * 2.0f); g.setColour(juce::Colour(0xffEDEDF2).withAlpha(0.9f * a)); g.drawEllipse(x - NR, y - NR, NR * 2.0f, NR * 2.0f, 1.2f);
    }
    void drawGrab(juce::Graphics& g) {
        if (!grab.on || grabA <= 0.003f) return; const auto& pl = pal(); const auto col = grabColour(); const auto ink = juce::Colour(0xff1e1600); juce::ignoreUnused(pl);
        const auto pr = P(); juce::Graphics::ScopedSaveState gs(g); 
        for (size_t k = 0; k < grab.peaks.size(); ++k) {
            const auto& pk = grab.peaks[k]; if (pk.a <= 0.003f) continue; const auto q = peakXY(pk); auto setC = [&](juce::Graphics& gg, juce::Colour c) { gg.setColour(c.withMultipliedAlpha(grabA * pk.a)); }; const bool hv = (int) k == grab.hov;
            // guide line down to the axis
            { const float dash[2] = { 3.0f, 4.0f }; setC(g, col.withAlpha(hv ? 0.75f : 0.38f)); g.drawDashedLine(juce::Line<float>(q.x, q.y + 8.0f, q.x, pr.getBottom()), dash, 2, 1.0f); }
            // indicator: 3 px luminous dot that grows smoothly to 5.5 px with a halo as the cursor approaches
            const float dist = (hover.inside && finXY(hover.x, hover.y)) ? q.getDistanceFrom({ hover.x, hover.y }) : 1000.0f;
            const float near_ = hv ? 1.0f : std::clamp(1.0f - (dist - 12.0f) / 60.0f, 0.0f, 1.0f); const float sm = near_ * near_ * (3.0f - 2.0f * near_);
            const float R = 3.0f + 2.5f * sm;
            if (!finXY(q.x, q.y)) continue;
            setC(g, col.withAlpha(0.14f + 0.30f * sm)); g.fillEllipse(q.x - R - 4.0f, q.y - R - 4.0f, (R + 4.0f) * 2.0f, (R + 4.0f) * 2.0f);
            setC(g, col.withAlpha(0.28f + 0.30f * sm)); g.fillEllipse(q.x - R - 1.5f, q.y - R - 1.5f, (R + 1.5f) * 2.0f, (R + 1.5f) * 2.0f);
            setC(g, ink); g.fillEllipse(q.x - R, q.y - R, R * 2.0f, R * 2.0f);
            setC(g, col.brighter(0.2f)); g.fillEllipse(q.x - R + 1.2f, q.y - R + 1.2f, (R - 1.2f) * 2.0f, (R - 1.2f) * 2.0f);
            if (hv && !grabGhost.on) drawGhostNode(g, q.x, q.y, grabA * pk.a);   // ghost node while the cursor is over the label
            // label chip (note + frequency) with a pointer towards the marker
            const auto t = grabHz(pk.tf > 0.0f ? pk.tf : pk.f); const auto fnt = uiBold(hv ? 12.5f : 11.5f); g.setFont(fnt);
            const float w = fnt.getStringWidthFloat(t) + 16.0f, hgt = hv ? 22.0f : 20.0f, x = std::clamp(q.x - w / 2, 6.0f, (float) getWidth() - w - 6.0f), y = q.y - R - 8.0f - hgt;
            juce::Path tri; tri.addTriangle(q.x - 5.0f, y + hgt - 0.5f, q.x + 5.0f, y + hgt - 0.5f, q.x, y + hgt + 5.5f);
            setC(g, hv ? col.brighter(0.25f) : col); g.fillRoundedRectangle(x, y, w, hgt, 6.0f); g.fillPath(tri);
            setC(g, ink); g.drawText(t, juce::Rectangle<float>(x, y, w, hgt), juce::Justification::centred);
        }
        if (grabGhost.on) drawGhostNode(g, grabGhost.x, grabGhost.y, grabA);   // pressed: the node stays on the peak
        // tag
        const auto txt = grab.perm ? juce::String("SPECTRUM GRAB - PERMANENT") : juce::String("SPECTRUM GRAB"); g.setFont(uiBold(10.0f));
        const float tw = uiBold(10.0f).getStringWidthFloat(txt) + 22.0f; const auto tb = juce::Rectangle<float>(P().getCentreX() - tw / 2, 40.0f, tw, 22.0f);
        setC(g, col.withAlpha(0.18f)); g.fillRoundedRectangle(tb, 11.0f); setC(g, col); g.drawRoundedRectangle(tb, 11.0f, 1.0f); g.drawText(txt, tb, juce::Justification::centred);
    }
    void drawTip(juce::Graphics& g) {
        if (bubbleShown && piano.hover < 0 && !tip.startsWith("Dynamic Range") && !tip.startsWith("Plaja dinamic")) return;   // the quick-edit bubble already shows the node values
        const auto& pl = pal(); g.setFont(mono(10.5f)); const float w = mono(10.5f).getStringWidthFloat(tip) + 16.0f;
        const float x = std::clamp(tipPos.x + 14.0f, 4.0f, (float) getWidth() - w - 4.0f), y = std::clamp(tipPos.y - 30.0f, 4.0f, (float) getHeight() - 30.0f);
        g.setColour(juce::Colour(0xf214121a)); g.fillRoundedRectangle(x, y, w, 20, 5.0f); g.setColour(pl.line2); g.drawRoundedRectangle(x, y, w, 20, 5.0f, 1.0f);
        g.setColour(pl.text); g.drawText(tip, juce::Rectangle<float>(x, y, w, 20), juce::Justification::centred);
    }

    // -------------------- hit tests --------------------
    static bool isCut(int t) noexcept { return t == 3 || t == 4; }
    static double cutNodeDb(double q) noexcept { return 20.0 * std::log10(std::clamp(q, 0.0316, 31.6)); }   // the reference: a cut node's height is its Q (Q 1.00 = 0 dB line)
    std::vector<Handle> handles() const {
        std::vector<Handle> out; const auto& pr = prefs();
        for (int i = 0; i < kNumBands; ++i) {
            const auto& b = bv[(size_t) i]; if (!b.placed || b.freq < VF0 * 0.98 || b.freq > VF1 * 1.02) continue; const float x = xOf(b.freq);
            if (hasGain(b.type)) { if (combinedBV(b)) out.push_back({ i, 3, x, yOf(b.tG * nodeK(b.type)) }); else { if (pr.showT) out.push_back({ i, 0, x, yOf(b.tG * nodeK(b.type)) }); if (pr.showN) out.push_back({ i, 1, x, yOf(b.nG * nodeK(b.type)) }); } }
            else out.push_back({ i, 2, x, yOf(isCut(b.type) ? cutNodeDb(b.q) : 0.0) });
        }
        return out;
    }
    Handle hit(juce::Point<float> pt) const {
        Handle best; float bd = 12.0f; auto hs = handles();
        for (auto& h : hs) { const float d = std::hypot(h.x - pt.x, h.y - pt.y); if (d < bd) { bd = d; best = h; } }
        if (best.valid()) { const float lim = bd + 3.0f; for (auto& h : hs) { if (h.i == best.i) continue; if (std::hypot(h.x - pt.x, h.y - pt.y) <= lim && pickPriority(h.i) > pickPriority(best.i)) best = h; } }
        if (best.valid() && best.s < 2) { for (auto& o : hs) if (o.i == best.i && o.s != best.s && std::abs(o.y - best.y) < 10.0f) best.stacked = true; }
        return best;
    }
    bool curveHit(juce::Point<float> pt) const {
        const auto p = P(); if (!p.contains(pt)) return false; const int i = std::clamp((int) std::round((pt.x - p.getX()) / kStep), 0, cols - 1);
        return (prefs().showT && std::abs(yOf(std::clamp((double) curT[(size_t) i], -curRange * 1.5, curRange * 1.5)) - pt.y) < 9.0f)
            || (prefs().showN && std::abs(yOf(std::clamp((double) curN[(size_t) i], -curRange * 1.5, curRange * 1.5)) - pt.y) < 9.0f);
    }
    int bandNear(float x) const { int bi = -1; float bd = 18.0f; for (int i = 0; i < kNumBands; ++i) if (bv[(size_t) i].placed) { const float d = std::abs(xOf(bv[(size_t) i].freq) - x); if (d < bd) { bd = d; bi = i; } } return bi; }
    int freeSlot() const { for (int i = 0; i < kNumBands; ++i) if (!bv[(size_t) i].placed) return i; return -1; }

    void setHoverPos(juce::Point<float> pt) { const auto p = P(); hover.x = pt.x; hover.y = pt.y; hover.inside = pt.x >= p.getX() && pt.x <= p.getRight() && pt.y >= p.getY() && pt.y <= p.getBottom() + (prefs().piano ? kPianoH : 0.0f); }
    void onMove(const juce::MouseEvent& e) {
        const auto pt = e.position; const auto p = P(); setHoverPos(pt); hover.lastMove = juce::Time::getMillisecondCounterHiRes();
        if (grab.on && !grab.perm && !drag.active()) {   // the reference: hovering a node retracts the Grab (the node and its mini window take over); it may come back after a still pause
            for (const auto& h : handles()) if (std::hypot(h.x - pt.x, h.y - pt.y) < 16.0f) { exitGrab(); lastGrabExit = hover.lastMove; break; }
        }
        if (grab.on) {
            grab.hov = peakAt(pt, (grab.hov >= 0 && grab.hov < (int) grab.peaks.size()) ? grab.peaks[(size_t) grab.hov].i : -1); setMouseCursor(grab.hov >= 0 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
            // grace period: the peaks stay for ~2 s after the cursor leaves the grab zone, so there is time to reach a target
            if (grab.perm || grab.hov >= 0 || pt.getDistanceFrom({ grab.x0, grab.y0 }) <= 190.0f) grab.leaveAt = 0;
            else if (grab.leaveAt == 0) grab.leaveAt = juce::Time::getMillisecondCounterHiRes() + 2000.0;
            return;
        }
        if (pt.y > p.getBottom() + (prefs().piano ? kPianoH : 0.0f)) { setMouseCursor(juce::MouseCursor::NormalCursor); tip = {}; return; }
        if (prefs().piano && pt.y >= p.getBottom()) { piano.hover = (int) std::round(hz2midi(fOf(pt.x))); tip = noteName(midi2hz(piano.hover)) + "  " + fmtHz(midi2hz(piano.hover)); tipPos = { pt.x, pt.y - 26.0f }; hover.overHandle = false; return; }
        piano.hover = -1;
        if (!drag.active()) { const auto rm = rangeMarkAt(pt); if (rm.valid()) { setMouseCursor(juce::MouseCursor::UpDownResizeCursor); hover.h = Handle{}; hover.overHandle = false; hover.curve = false;
            tip = tr("Dynamic Range  ", "Plaja dinamic\304\203  ") + (rm.rng > 0.0 ? "+" : "") + juce::String(rm.rng, 1) + " dB" + tr("  -  drag up / down", "  -  trage sus / jos"); tipPos = { rm.x, rm.y - 22.0f }; return; } }
        const auto h = hit(pt); hover.h = h; hover.overHandle = h.valid(); hover.curve = !h.valid() && curveHit(pt);
        setMouseCursor((sketch.on ? false : (h.valid() || markerAt(pt) >= 0 || combMarkerAt(pt).i >= 0 || stackMarkerAt(pt).i >= 0)) ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);   // OS cursor everywhere; the hand only over band nodes
        if (h.valid()) {
            const auto& b = bv[(size_t) h.i]; tip = fmtHz(b.freq) + "  " + noteName(b.freq) + "  " + typeName(b.type) + (hasGain(b.type) ? "  T " + sgn1(b.tG) + "  N " + sgn1(b.nG) : "  Q " + juce::String(b.q, 2));
            { const auto ov = overlapped(h); if (!ov.empty()) { tip += "   |   " + juce::String(tr("Band ", "Banda ")) + juce::String(h.i + 1) + tr(" - click again = Band ", " - click din nou = Banda ") + juce::String(ov.front() + 1); } if (stacked2(h)) tip += "   |   " + tr("grab the diamond / dot beside it = only that stream", "prinde romb / bulin\304\203 din lateral = doar acel flux"); }
            tipPos = { h.x, h.y - 22.0f }; if (host.hint) host.hint(h.s >= 2 ? hintText(1) : hintText(1));
        } else { tip = {}; }
    }
public:
    static juce::String typeName(int t) {
        static const char* en[6] = { "Bell", "Low Shelf", "High Shelf", "Low Cut", "High Cut", "Notch" };
        static const char* ro[6] = { "Clopot", "Shelf jos", "Shelf sus", "T\304\203iere jos", "T\304\203iere sus", "Notch" };
        return juce::String::fromUTF8(prefs().ro ? ro[t] : en[t]);
    }
private:

    // -------------------- band creation / drag --------------------
    void resetBandParams(int i) {
        auto& h = ps.b[(size_t) i];
        for (PH* q : { &h.solo, &h.soloT, &h.soloN, &h.slope, &h.tGain, &h.nGain, &h.stereo, &h.pan, &h.width, &h.link, &h.nStereo, &h.nPan, &h.nWidth, &h.scScope, &h.scSource })
            q->reset();
        h.stereo.commit(0.0f); h.nStereo.commit(0.0f); h.link.commitBool(true); h.pan.commit(0.0f); h.nPan.commit(0.0f); h.width.commit(100.0f); h.nWidth.commit(100.0f);   // a new band always starts as plain Stereo (some factory slots default to Mid)
        for (auto* d : { &h.dynT, &h.dynN })
            for (PH* q : { &d->on, &d->mode, &d->range, &d->ceiling, &d->thresh, &d->ratio, &d->attack, &d->release, &d->aRange, &d->aThresh, &d->aRatio, &d->aAtt, &d->aRel }) q->reset();
    }
    int spawn(juce::Point<float> pt, bool cut, bool dynamic) {
        juce::ignoreUnused(cut);
        const int i = freeSlot(); if (i < 0) { if (host.toast) host.toast("24 / 24"); return -1; }
        auto& h = ps.b[(size_t) i]; resetBandParams(i);
        const auto as = autoShape(pt.x, pt.y);   // same shape as the hover preview showed
        const int type = as.type; float q = as.q; const int slope = as.slope; const double freq = std::round(as.freq * 10.0) / 10.0;
        h.type.commit((float) type); h.freq.commit((float) freq); h.q.commit(q); h.slope.commit((float) slope);
        if (dynamic) { for (auto* D : { &h.dynT, &h.dynN }) { D->on.commitBool(true); D->range.commit(-1.5f); } }   // a new node is combined: both streams carry the same dynamics (-1.5 dB = compression, like the reference)
        createdBand = i; createdAt = juce::Time::getMillisecondCounterHiRes(); h.on.commitBool(true); bv[(size_t) i].on = true; bv[(size_t) i].type = type; bv[(size_t) i].freq = freq; bv[(size_t) i].q = q; bv[(size_t) i].tG = bv[(size_t) i].nG = 0;
        return i;
    }
    void openGestures(int i, const std::vector<int>& others) {
        closeGestures(); auto& b = ps.b[(size_t) i];
        for (PH* q : { &b.freq, &b.tGain, &b.nGain, &b.q }) { q->begin(); openG.push_back({ *q, 0.0f }); }
        for (int o : others) { auto& c = ps.b[(size_t) o]; for (PH* q : { &c.freq, &c.tGain, &c.nGain }) { q->begin(); openG.push_back({ *q, 0.0f }); } }
    }
    void closeGestures() { for (auto& g : openG) g.first.end(); openG.clear(); }
    void beginBandDrag(const Handle& h, juce::Point<float> pt, const juce::MouseEvent& e) {
        const auto& b = bv[(size_t) h.i]; Drag d; d.kind = Drag::Band; d.i = h.i; d.s = h.s; d.moved = false; d.dx = pt.x - h.x; d.dy = pt.y - h.y;
        d.mode = 'S';
        if (h.s < 2) d.mode = h.stacked ? (e.mods.isShiftDown() ? 'T' : (e.mods.isAltDown() ? 'N' : 'B')) : (e.mods.isShiftDown() ? 'B' : (h.s == 0 ? 'T' : 'N'));
        d.g0 = h.s == 0 ? (float) b.tG : (h.s == 1 ? (float) b.nG : 0.0f); d.t0 = (float) b.tG; d.n0 = (float) b.nG; d.f0 = b.freq;
        std::vector<int> oth;
        for (int i = 0; i < kNumBands; ++i) if (isMulti(i) && i != h.i && bv[(size_t) i].on) { oth.push_back(i); d.others.push_back({ i, (float) bv[(size_t) i].freq, (float) bv[(size_t) i].tG, (float) bv[(size_t) i].nG }); }
        if (h.s == 3) d.mode = 'L';   // combined node: Transient and Tonal always move together (a normal EQ node)
        if (d.mode == 'T') d.s = 0; if (d.mode == 'N') d.s = 1;
        drag = d; openGestures(h.i, oth);
    }
    void dragBand(juce::Point<float> pt) {
        auto& b = ps.b[(size_t) drag.i]; const int type = b.type.getInt();
        const double f = std::clamp(fOf(pt.x - drag.dx), 10.0, 30000.0); const float fr = (float) f;   // no rounding while dragging: smooth on the log axis (the parameter itself snaps to 0.1 Hz)
        if (!drag.fromGrab) b.freq.set(fr);   // a band dragged out of a Grab peak keeps the peak's frequency: only the gain follows the cursor
        if (hasGain(type)) {
            const float db = std::clamp(std::round(dbOf(pt.y - drag.dy) / (float) nodeK(type) * 10.0f) / 10.0f, -30.0f, 30.0f), d = db - drag.g0;
            if (drag.mode == 'L') { b.tGain.set(db); b.nGain.set(db); }
            else if (drag.mode == 'T') b.tGain.set(db); else if (drag.mode == 'N') b.nGain.set(db);
            else { b.tGain.set(std::clamp(drag.t0 + d, -30.0f, 30.0f)); b.nGain.set(std::clamp(drag.n0 + d, -30.0f, 30.0f)); }
        }
        else if (isCut(type)) b.q.set((float) std::clamp(std::pow(10.0, (double) dbOf(pt.y - drag.dy) / 20.0), 0.0316, 31.6));   // vertical drag = Q (the reference)
        for (auto& o : drag.others) {
            auto& c = ps.b[(size_t) o.i]; c.freq.set(std::clamp(o.f * (fr / (float) drag.f0), 10.0f, 30000.0f));
            if (hasGain(c.type.getInt())) { c.tGain.set(std::clamp(o.t + (b.tGain.get() - drag.t0), -30.0f, 30.0f)); c.nGain.set(std::clamp(o.n + (b.nGain.get() - drag.n0), -30.0f, 30.0f)); }
        }
        tip = fmtHz(b.freq.get()) + "  " + noteName(b.freq.get()) + "  " + typeName(type) + (hasGain(type) ? "  T " + sgn1(b.tGain.get()) + "  N " + sgn1(b.nGain.get()) : "  Q " + juce::String(b.q.get(), 2));
        tipPos = { pt.x, pt.y - 22.0f };
        // keep local copy fresh so the next paint reflects the change before the timer fires
        readBands(); computeCurves();
    }

    // -------------------- Spectrum Grab --------------------
    // Grab label text, reference style: whole Hz below 1 kHz, kHz with one decimal (two significant digits) up to 10 kHz, whole kHz above
    static juce::String grabHz(double v) {
        if (v < 1000.0) return juce::String(juce::roundToInt(v)) + " Hz";
        if (v >= 9950.0) return juce::String(juce::roundToInt(v / 1000.0)) + " kHz";   // note: String(double, 0) would print all digits
        auto s = juce::String(v / 1000.0, 1); if (s.endsWith(".0")) s = s.dropLastCharacters(2);
        return s + " kHz";
    }
    juce::Point<float> peakXY(const Peak& pk) const { return { P().getX() + (float) pk.i * kStep, yS(pk.v) }; }
    // label chip (same geometry as drawGrab): hover / drag also work on the chip, not only on the dot
    juce::Rectangle<float> chipRect(const Peak& pk) const {
        const auto q = peakXY(pk); const auto fnt = uiBold(11.5f); const float w = fnt.getStringWidthFloat(grabHz(pk.tf > 0.0f ? pk.tf : pk.f)) + 16.0f, hgt = 20.0f;
        return { std::clamp(q.x - w / 2, 6.0f, (float) getWidth() - w - 6.0f), q.y - 3.0f - 8.0f - hgt, w, hgt };
    }
    // magnetic: nearest label within 28 px of its dot, or within 6 px of its chip; the label under the cursor (prefI = its column) is favoured by 8 px so it does not flip to a neighbour
    int peakAt(juce::Point<float> pt, int prefI = -1) const { int best = -1; float bd = 28.0f;
         for (size_t k = 0; k < grab.peaks.size(); ++k) {
             const auto& pk = grab.peaks[k]; if (pk.dying || pk.a < 0.4f) continue;
             const auto r = chipRect(pk); const float dx = std::max({ r.getX() - pt.x, 0.0f, pt.x - r.getRight() }), dy = std::max({ r.getY() - pt.y, 0.0f, pt.y - r.getBottom() });
             float d = std::min(peakXY(pk).getDistanceFrom(pt), std::hypot(dx, dy) + 22.0f); if (pk.i == prefI) d -= 8.0f;
             if (d < bd) { bd = d; best = (int) k; } }
         return best; }
    std::vector<Peak> findPeaks(size_t maxOut = 5) const {
        const auto& v = ((int) grabHeld.size() >= cols) ? grabHeld : dO; std::vector<Peak> cand; const int S = (int) (2.0f / kStep); const int k = 5 * S; struct C { int i; float v, prom; }; std::vector<C> cc;
        for (int i = k; i < cols - k; ++i) {
            bool ok = true; for (int j = 1; j <= k; ++j) if (v[(size_t) i] <= v[(size_t) (i - j)] || v[(size_t) i] < v[(size_t) (i + j)]) { ok = false; break; }
            if (!ok) continue; float mn = 1e9f; for (int j = -14 * S; j <= 14 * S; ++j) mn = std::min(mn, v[(size_t) std::clamp(i + j, 0, cols - 1)]);
            const float prom = v[(size_t) i] - mn; if (prom < 4.0f || v[(size_t) i] < -92.0f || colF[(size_t) i] > 20000.0) continue; cc.push_back({ i, v[(size_t) i], prom });
        }
        std::sort(cc.begin(), cc.end(), [](const C& a, const C& b) { return a.prom > b.prom; });
        std::vector<Peak> out;
        for (auto& c : cc) {
            bool far = true; for (auto& o : out) if (std::abs(o.i - c.i) <= 30 * S) far = false;
            if (far) {
                int l = c.i, r = c.i; while (l > 0 && v[(size_t) l] > c.v - 3.0f) --l; while (r < cols - 1 && v[(size_t) r] > c.v - 3.0f) ++r;
                const double w = std::max(0.08, std::log2(colF[(size_t) r] / colF[(size_t) l]));
                out.push_back({ c.i, (float) colF[(size_t) c.i], c.v, (float) std::clamp(1.4 / w, 0.8, 14.0), 1.0f, 0, false, 0.0f, 100, c.prom });
            }
            if (out.size() >= maxOut) break;
        }
        std::sort(out.begin(), out.end(), [](const Peak& a, const Peak& b) { return a.i < b.i; });
        return out;
    }
    void startGrabDrag(int k, juce::Point<float> pt) {
        const auto pk = grab.peaks[(size_t) k]; const int i = freeSlot(); if (i < 0) { if (host.toast) host.toast("24 / 24"); return; }
        auto& h = ps.b[(size_t) i]; resetBandParams(i); h.type.commit(0.0f); h.freq.commit(std::round(pk.f * 10.0f) / 10.0f); h.q.commit(std::clamp(std::round(pk.q * 141.421356f) / 100.0f, 0.0316f, 31.6f)); h.on.commitBool(true);
        bv[(size_t) i].on = true; bv[(size_t) i].type = 0; bv[(size_t) i].freq = h.freq.get(); bv[(size_t) i].tG = bv[(size_t) i].nG = 0;
        selectOnly(i);
        Drag d; d.kind = Drag::Band; d.i = i; d.moved = true; d.created = true; d.fromGrab = true; d.mode = prefs().showT && prefs().showN ? 'B' : (prefs().showT ? 'T' : 'N'); d.s = d.mode == 'N' ? 1 : 0;
        d.dx = 0; d.dy = pt.y - yOf(0.0); d.f0 = h.freq.get(); drag = d; openGestures(i, {});
        grabGhost = { true, peakXY(pk).x, peakXY(pk).y }; grab.peaks.clear();
    }

    // -------------------- EQ Sketch --------------------
    int fitSketch(const std::vector<juce::Point<float>>& pts) {
        const auto p = P();
        if (pts.size() < 8) { if (host.toast) host.toast(tr("Draw a longer curve", "Deseneaz\304\203 o curb\304\203 mai lung\304\203")); return 0; }
        const int N = 96; auto sorted = pts; std::sort(sorted.begin(), sorted.end(), [](auto& a, auto& b) { return a.x < b.x; });
        const float minx = sorted.front().x, maxx = sorted.back().x; std::vector<double> tgt((size_t) N), fs((size_t) N);
        const bool hold0 = minx < p.getX() + 0.05f * p.getWidth(), hold1 = maxx > p.getRight() - 0.05f * p.getWidth();
        for (int k = 0; k < N; ++k) {
            const float x = p.getX() + ((float) k / (float) (N - 1)) * p.getWidth(); fs[(size_t) k] = fOf(x);
            if ((x < minx && !hold0) || (x > maxx && !hold1)) { tgt[(size_t) k] = 0; continue; }
            const float xx = std::clamp(x, minx, maxx); size_t j = 0; while (j < sorted.size() - 1 && sorted[j + 1].x < xx) ++j;
            const auto a = sorted[j], b = sorted[std::min(j + 1, sorted.size() - 1)]; const float t = b.x == a.x ? 0.0f : std::clamp((xx - a.x) / (b.x - a.x), 0.0f, 1.0f);
            tgt[(size_t) k] = std::clamp((double) dbOf(a.y + (b.y - a.y) * t), -30.0, 30.0);
        }
        auto res = tgt; struct M { int slot; int type; double f, q, g; int slope; }; std::vector<M> made;
        auto sub = [&](int type, double f0, double q, double g, int sl) { for (int k = 0; k < N; ++k) res[(size_t) k] -= eq::magDb(type, f0, q, g, sl, fs[(size_t) k], hfAnalog(), sr()); };
        auto cross = [&](int from, int dir, double level) { int k = from; while (k > 0 && k < N - 1 && std::abs(res[(size_t) k]) > std::abs(level)) k += dir; return fs[(size_t) std::clamp(k, 0, N - 1)]; };
        std::vector<int> freeS; for (int i = 0; i < kNumBands; ++i) if (!bv[(size_t) i].placed) freeS.push_back(i);
        size_t slot = 0; auto add = [&](M m) { if (slot < freeS.size()) { m.slot = freeS[slot++]; made.push_back(m); return true; } return false; };
        if (res[0] < -9) { const double f = cross(0, 1, res[0] / 2); if (add({ 0, 3, f, 1.0, 0, 1 })) sub(3, f, 1.0, 0, 1); }
        else if (std::abs(res[0]) >= 2.5) { const double gg = res[0], f = cross(0, 1, gg / 2); if (add({ 0, 1, f, 1.0, gg, 1 })) sub(1, f, 1.0, gg, 1); }
        if (res[(size_t) N - 1] < -9) { const double f = cross(N - 1, -1, res[(size_t) N - 1] / 2); if (add({ 0, 4, f, 1.0, 0, 1 })) sub(4, f, 1.0, 0, 1); }
        else if (std::abs(res[(size_t) N - 1]) >= 2.5) { const double gg = res[(size_t) N - 1], f = cross(N - 1, -1, gg / 2); if (add({ 0, 2, f, 1.0, gg, 1 })) sub(2, f, 1.0, gg, 1); }
        for (int n = 0; n < 6; ++n) {
            int pk = 0; for (int k = 3; k < N - 3; ++k) if (std::abs(res[(size_t) k]) > std::abs(res[(size_t) pk])) pk = k;
            if (std::abs(res[(size_t) pk]) < 1.5) break;
            const double gg = res[(size_t) pk]; int l = pk, r = pk;
            while (l > 0 && std::abs(res[(size_t) l]) > std::abs(gg) * 0.5 && (res[(size_t) l] > 0) == (gg > 0)) --l;
            while (r < N - 1 && std::abs(res[(size_t) r]) > std::abs(gg) * 0.5 && (res[(size_t) r] > 0) == (gg > 0)) ++r;
            const double w = std::max(0.12, std::log2(fs[(size_t) r] / fs[(size_t) l])), q = std::clamp(1.4 / w, 0.5, 12.0);
            if (!add({ 0, 0, fs[(size_t) pk], q, std::round(gg * 10.0) / 10.0, 1 })) break; sub(0, fs[(size_t) pk], q, gg, 1);
        }
        if (made.empty()) { if (host.toast) host.toast(tr("Nothing to add", "Nimic de ad\304\203ugat")); return 0; }
        multi = 0;
        for (auto& m : made) {
            auto& h = ps.b[(size_t) m.slot]; resetBandParams(m.slot);
            h.type.commit((float) m.type); h.freq.commit((float) (std::round(m.f * 10.0) / 10.0)); h.q.commit((float) m.q); h.slope.commit((float) m.slope);
            h.tGain.commit(prefs().showT ? (float) m.g : 0.0f); h.nGain.commit(prefs().showN ? (float) m.g : 0.0f); h.on.commitBool(true);
            multi |= 1u << m.slot; sel = m.slot;
        }
        if (host.selectionChanged) host.selectionChanged(); if (host.commit) host.commit(); return (int) made.size();
    }

    // -------------------- context menus --------------------
    struct BandSnap { std::vector<float> v; };
    static std::vector<PH> allHandles(BandHandles& h) {
        std::vector<PH> v { h.soloT, h.soloN, h.type, h.freq, h.q, h.slope, h.tGain, h.nGain, h.stereo, h.pan, h.width, h.link, h.nStereo, h.nPan, h.nWidth, h.scScope, h.scSource };
        for (auto* d : { &h.dynT, &h.dynN }) for (PH q : { d->on, d->mode, d->range, d->ceiling, d->thresh, d->ratio, d->attack, d->release, d->aRange, d->aThresh, d->aRatio, d->aAtt, d->aRel }) v.push_back(q);
        return v;
    }
    static inline std::vector<std::vector<float>>& clip() { static std::vector<std::vector<float>> c; return c; }
    void copyBands(bool all) {
        clip().clear();
        for (int i = 0; i < kNumBands; ++i) if ((all ? bv[(size_t) i].on : isMulti(i))) { std::vector<float> v; for (auto& q : allHandles(ps.b[(size_t) i])) v.push_back(q.get()); clip().push_back(v); }
        if (host.toast) host.toast(tr("Copied", "Copiat"));
    }
    void pasteBands() {
        if (clip().empty()) return; std::vector<int> freeS; for (int i = 0; i < kNumBands; ++i) if (!bv[(size_t) i].placed) freeS.push_back(i);
        if (freeS.empty()) { if (host.toast) host.toast("24 / 24"); return; }
        multi = 0;
        for (size_t k = 0; k < clip().size() && k < freeS.size(); ++k) {
            const int i = freeS[k]; auto hs = allHandles(ps.b[(size_t) i]);
            for (size_t j = 0; j < hs.size() && j < clip()[k].size(); ++j) hs[j].commit(clip()[k][j]);
            ps.b[(size_t) i].on.commitBool(true); multi |= 1u << i; sel = i;
        }
        if (host.selectionChanged) host.selectionChanged(); if (host.commit) host.commit();
    }
    bool ctxPending = false, swallowClick = false; juce::Point<float> ctxPos; juce::Point<int> ctxScreen;
    void showContext(juce::Point<float> pos, juce::Point<int> screen) {
        const auto h = hit(pos);
        if (h.valid()) { const auto gp = localPointToGlobal(juce::Point<int>((int) h.x, (int) h.y)); openBandMenu(h.i, juce::Rectangle<int>(gp.x - 9, gp.y - 9, 18, 18), h.s < 2 ? h.s : -1); return; }   // anchored right at the node
        juce::PopupMenu m;
            m.addItem(tr("Paste", "Lipe\310\231te"), !clip().empty(), false, [this] { pasteBands(); });
            m.addItem(tr("Copy all bands", "Copiaz\304\203 toate benzile"), [this] { copyBands(true); });
            m.addSeparator();
            m.addItem("EQ Sketch", true, sketch.on, [this] { setSketch(!sketch.on); });
            m.addItem("Spectrum Grab", [this] { if (!enterGrab(true) && host.toast) host.toast(tr("No peaks to grab", "Niciun v\303\242rf de prins")); });
        fidiu::ui::showMenuIn(m, menuOptions(juce::Rectangle<int>(screen.x, screen.y, 1, 1)));
    }
public:
    // reference style node menu (also opened from the quick-edit bubble)
    // Menus open upwards when the anchor is in the lower half of the window, or when a downward menu would run over the band panel.
    juce::PopupMenu::Options menuOptions(juce::Rectangle<int> target) const {
        auto o = juce::PopupMenu::Options().withTargetScreenArea(target);
        bool up = false;
        if (auto* top = getTopLevelComponent()) up = target.getCentreY() > top->getScreenBounds().getCentreY();
        // would a downward menu (about 190 x 420 px, hanging from the target) intersect the band panel? then it opens upwards, never over the panel
        if (host.panelScreenArea) { const auto pa = host.panelScreenArea(); if (!pa.isEmpty() && juce::Rectangle<int>(target.getX() - 10, target.getBottom(), 210, 420).intersects(pa)) up = true; }
        o = o.withParentComponent(fidiu::ui::menuParentFor(const_cast<PlotComponent*>(this)));   // child of the EDITOR (the GL-attached component): painted into the GL frame, so it is visible on GPU too
        return up ? o.withPreferredPopupDirection(juce::PopupMenu::Options::PopupDirection::upwards) : o;
    }

    void openBandMenu(int bi, juce::Rectangle<int> target, int stream = -1) {   // stream: 0 = Transient node, 1 = Tonal node, -1 = unknown (uses the Dynamics window)
        juce::PopupMenu m; if (!isMulti(bi)) selectOnly(bi);
        auto& b = ps.b[(size_t) bi]; const int type = b.type.getInt();
            // reference style node menu, adapted to Split EQ
            {   // bands whose nodes sit under this one: pick any of them here (selects it and brings it on top, nothing moves)
                Handle hh; for (auto& x : handles()) if (x.i == bi && (stream < 0 || x.s == stream || x.s >= 2)) { hh = x; break; }
                if (!hh.valid()) for (auto& x : handles()) if (x.i == bi) { hh = x; break; }
                std::vector<int> grp; if (hh.valid()) { grp = overlapped(hh); grp.push_back(bi); }
                if (grp.size() > 1) {
                    std::sort(grp.begin(), grp.end(), [this](int p, int q) { return bv[(size_t) p].freq < bv[(size_t) q].freq; });
                    m.addSectionHeader(tr("Bands here", "Benzi aici"));
                    for (int o : grp) { const auto& ob = bv[(size_t) o];
                        const juce::String txt = juce::String(tr("Band ", "Banda ")) + juce::String(o + 1) + "   " + typeName(ob.type) + "   " + fmtHz(ob.freq) + (hasGain(ob.type) ? "   " + sgn1(ob.tG) + " dB" : "");
                        m.addItem(txt, true, o == bi, [this, o] { touchStamp[(size_t) o] = ++touchCounter; selectOnly(o); if (host.selectionChanged) host.selectionChanged(); repaint(); }); }
                    m.addSeparator();
                }
            }
            const bool gain = hasGain(type), cut = type == 3 || type == 4; const bool isOn = b.on.getBool();
            bool freeSlot = false; for (int i = 0; i < kNumBands; ++i) if (!bv[(size_t) i].placed) { freeSlot = true; break; }
            m.addItem(isOn ? tr("Disable", "Dezactiveaz\304\203") : tr("Enable", "Activeaz\304\203"), [this] { for (int i = 0; i < kNumBands; ++i) if (isMulti(i)) toggleBandOn(ps.b[(size_t) i]); if (host.commit) host.commit(); });
            m.addItem(tr("Invert Gain", "Inverseaz\304\203 c\303\242\310\231tigul"), gain, false, [this] { for (int i = 0; i < kNumBands; ++i) if (isMulti(i) && hasGain(ps.b[(size_t) i].type.getInt())) { ps.b[(size_t) i].tGain.commit(-ps.b[(size_t) i].tGain.get()); ps.b[(size_t) i].nGain.commit(-ps.b[(size_t) i].nGain.get()); } if (host.commit) host.commit(); });
            m.addItem(tr("Make Dynamic", "F\304\203 dinamic\304\203"), [this, bi, stream] { const int ch = stream >= 0 ? stream : (host.dynCh ? host.dynCh() : 1); auto& D = ch == 1 ? ps.b[(size_t) bi].dynN : ps.b[(size_t) bi].dynT; for (auto* Dp : { &D, &ps.b[(size_t) bi].dynN }) { if (Dp != &D && !isCombined(bi)) continue; Dp->on.commitBool(true); if (std::abs(Dp->range.get()) < 1.0f) Dp->range.commit(-1.5f); } if (host.setDynCh) host.setDynCh(ch); if (host.openDynamics) host.openDynamics(); if (host.commit) host.commit(); });
            if (gain && prefs().showT && prefs().showN) { const bool comb = isCombined(bi); m.addItem(comb ? juce::String::fromUTF8(FIDIU_GLYPH_T FIDIU_GLYPH_N " ") + tr("Split Transient / Tonal", "Separ\304\203 Transient / Tonal") : tr("Combine Transient + Tonal", "Combin\304\203 Transient + Tonal"), [this, bi, stream, comb] { setSplitMode(bi, comb, stream); }); }
            m.addItem(tr("Swap Transient / Tonal", "Schimb\304\203 Transient / Tonal"), gain, false, [this] { for (int i = 0; i < kNumBands; ++i) if (isMulti(i) && hasGain(ps.b[(size_t) i].type.getInt())) { const float t = ps.b[(size_t) i].tGain.get(), n = ps.b[(size_t) i].nGain.get(); ps.b[(size_t) i].tGain.commit(n); ps.b[(size_t) i].nGain.commit(t); } if (host.commit) host.commit(); });
            {   // Solo Transient / Tonal / Both (same exclusive behaviour as the node bubble)
                const bool sT = b.soloT.getBool(), sN = b.soloN.getBool();
                auto soloSet = [this, bi](bool t, bool n) { for (auto& x : ps.b) { x.soloT.commitBool(false); x.soloN.commitBool(false); } ps.b[(size_t) bi].soloT.commitBool(t); ps.b[(size_t) bi].soloN.commitBool(n); if (host.commit) host.commit(); };
                m.addItem(juce::String::fromUTF8(FIDIU_GLYPH_T " Solo Transient"), true, sT && !sN, [soloSet, sT, sN] { soloSet(!(sT && !sN), false); });
                m.addItem(juce::String::fromUTF8(FIDIU_GLYPH_N " Solo Tonal"), true, sN && !sT, [soloSet, sT, sN] { soloSet(false, !(sN && !sT)); });
                m.addItem(juce::String::fromUTF8(FIDIU_GLYPH_T FIDIU_GLYPH_N) + tr(" Solo Both (T + N)", " Solo ambele (T + N)"), true, sT && sN, [soloSet, sT, sN] { soloSet(!(sT && sN), !(sT && sN)); });
            }
            m.addSeparator();
            { juce::PopupMenu sh; for (const int t : { 0, 1, 3, 2, 4, 5 }) { juce::PopupMenu::Item it(typeName(t)); it.setTicked(type == t); icons::setShapeMenuItem(it, typeName(t), t, type == t ? pal().amber : pal().text2); it.setAction([this, t] { for (int i = 0; i < kNumBands; ++i) if (isMulti(i)) { setBandType(ps.b[(size_t) i], t); ps.b[(size_t) i].on.commitBool(true); } if (host.commit) host.commit(); }); sh.addItem(std::move(it)); }
              m.addSubMenu(tr("Shape", "Form\304\203"), sh); }
            { juce::PopupMenu sl; const int cur = b.slope.getInt(); for (int r = 0; r < eq::kNumSlopes; ++r) { const int t = eq::kSlopeOrder[r]; sl.addItem(juce::String(eq::kSlopeDb[t]) + " dB/oct", true, cur == t, [this, t] { for (int i = 0; i < kNumBands; ++i) if (isMulti(i) && (ps.b[(size_t) i].type.getInt() == 3 || ps.b[(size_t) i].type.getInt() == 4)) ps.b[(size_t) i].slope.commit((float) t); if (host.commit) host.commit(); }); }
              m.addSubMenu(tr("Slope", "Pant\304\203"), sl, true); }
            { juce::PopupMenu st; static const char* en[6] = { "Stereo", "Left", "Right", "Mid", "Side", "Pan / Width" }; static const char* ro[6] = { "Stereo", "St\303\242nga", "Dreapta", "Mid", "Side", "Pan / L\304\203time" }; const int cur = b.stereo.getInt();
              for (int t = 0; t < 6; ++t) st.addItem(juce::String::fromUTF8(prefs().ro ? ro[t] : en[t]), true, cur == t, [this, t] { for (int i = 0; i < kNumBands; ++i) if (isMulti(i)) { ps.b[(size_t) i].stereo.commit((float) t); if (ps.b[(size_t) i].link.getBool()) ps.b[(size_t) i].nStereo.commit((float) t); } if (host.commit) host.commit(); });
              st.addSeparator();
              st.addItem(tr("Link Stereo (T + N)", "Link Stereo (T + N)"), true, b.link.getBool(), [this] { for (int i = 0; i < kNumBands; ++i) if (isMulti(i)) { auto& x = ps.b[(size_t) i]; x.link.commitBool(true); x.nStereo.commit((float) x.stereo.getInt()); x.nPan.commit(x.pan.get()); x.nWidth.commit(x.width.get()); } if (host.commit) host.commit(); });
              st.addItem(tr("Unlink Stereo (T / N)", "Unlink Stereo (T / N)"), true, !b.link.getBool(), [this] { for (int i = 0; i < kNumBands; ++i) if (isMulti(i)) { auto& x = ps.b[(size_t) i]; if (x.link.getBool()) { x.nStereo.commit((float) x.stereo.getInt()); x.nPan.commit(x.pan.get()); x.nWidth.commit(x.width.get()); } x.link.commitBool(false); } if (host.commit) host.commit(); });
              st.addSeparator();
              auto splitSt = [this](int t, int n) { for (int i = 0; i < kNumBands; ++i) if (isMulti(i)) { auto& x = ps.b[(size_t) i]; x.link.commitBool(false); x.stereo.commit((float) t); x.nStereo.commit((float) n); } if (host.commit) host.commit(); };
              st.addItem("Split: T Mid / N Side", true, !b.link.getBool() && b.stereo.getInt() == 3 && b.nStereo.getInt() == 4, [splitSt] { splitSt(3, 4); });
              st.addItem("Split: T Side / N Mid", true, !b.link.getBool() && b.stereo.getInt() == 4 && b.nStereo.getInt() == 3, [splitSt] { splitSt(4, 3); });
              st.addItem("Split: T Stereo / N Pan-Width", true, !b.link.getBool() && b.stereo.getInt() == 0 && b.nStereo.getInt() == 5, [splitSt] { splitSt(0, 5); });
              m.addSubMenu(tr("Stereo Placement", "Plasare stereo"), st); }
            m.addSeparator();
            m.addItem(tr("Cut", "Taie"), [this] { copyBands(false); removeSelected(); });
            m.addItem(tr("Copy", "Copiaz\304\203"), [this] { copyBands(false); });
            m.addItem(tr("Paste", "Lipe\310\231te"), !clip().empty(), false, [this] { pasteBands(); });
            m.addSeparator();
            // Split: the band is divided into a Transient-only band and a Tonal-only band (same frequency / shape)
            m.addItem(tr("Split", "Separ\304\203 T / N"), gain && freeSlot, false, [this, bi] {
                int fs = -1; for (int i = 0; i < kNumBands; ++i) if (!bv[(size_t) i].placed) { fs = i; break; } if (fs < 0) return;
                auto src = allHandles(ps.b[(size_t) bi]), dst = allHandles(ps.b[(size_t) fs]);
                for (size_t j = 0; j < src.size() && j < dst.size(); ++j) dst[j].commit(src[j].get());
                ps.b[(size_t) fs].soloT.commitBool(false); ps.b[(size_t) fs].soloN.commitBool(false);
                ps.b[(size_t) bi].nGain.commit(0.0f); ps.b[(size_t) fs].tGain.commit(0.0f); ps.b[(size_t) fs].on.commitBool(true);
                selectOnly(fs); if (host.commit) host.commit(); });
            {   // host automation: each of these opens the DAW's own parameter menu (create automation clip, link to controller ...)
                juce::PopupMenu am; const auto& bh = ps.b[(size_t) bi]; const auto at = getLocalPoint(nullptr, target.getCentre());
                auto add = [&](const juce::String& n, PH ph) { am.addItem(n, ph.valid(), false, [this, ph, at] { hostParamMenu(*this, ph, at); }); };
                add(tr("Frequency", "Frecven\310\233\304\203"), bh.freq); if (hasGain(bh.type.getInt())) { add(tr("Gain Transient", "Gain Transient"), bh.tGain); add(tr("Gain Tonal", "Gain Tonal"), bh.nGain); }
                add("Q", bh.q); add(tr("Band on / off", "Band\304\203 pornit\304\203 / oprit\304\203"), bh.on);
                m.addSubMenu(tr("Automation", "Automatizare"), am);
            }
            m.addItem(tr("Reset Band", "Resetare band\304\203"), [this] { for (int i = 0; i < kNumBands; ++i) if (isMulti(i)) { resetBandParams(i); ps.b[(size_t) i].type.commit(0.0f); ps.b[(size_t) i].q.commit(1.0f); } if (host.commit) host.commit(); });
            m.addItem(tr("Delete", "\310\230terge"), [this] { removeSelected(); });
        fidiu::ui::showMenuIn(m, menuOptions(target));
    }
private:
    void soloExclusive(int bi, bool transient) {
        const bool cur = transient ? ps.b[(size_t) bi].soloT.getBool() : ps.b[(size_t) bi].soloN.getBool();
        for (auto& x : ps.b) { x.soloT.commitBool(false); x.soloN.commitBool(false); }
        (transient ? ps.b[(size_t) bi].soloT : ps.b[(size_t) bi].soloN).commitBool(!cur);
    }
};

} // namespace fidiu::ui
