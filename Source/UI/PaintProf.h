#pragma once
#include <juce_core/juce_core.h>
#include <atomic>

// UI timing diagnostics (Help > About): measures how long selected message-thread jobs take while the About tab is open.
// Message thread only, so plain statics are enough. Costs nothing (one bool test) while the tab is closed.
namespace fidiu::ui::pp {
enum Id { Root = 0, Plot, Panel, Meters, Tick, Timer, SecBg, SecGrid, SecSpec, SecCurves, SecNodes, SecPre, SecBand, SecMain, SecRib, kCount };
struct Stat { double ema = 0.0, peak = 0.0, winMs = 0.0, busyMs = 0.0; int winCnt = 0, fps = 0; double winStart = 0.0; };
inline bool& on() { static bool v = false; return v; }
// state of the plot's repaint logic (written by the plot's tick, shown in About): 1 = GPU, focus yes; every = timer ticks per repaint
inline int& stGpu() { static int v = 0; return v; }
inline int& stFocus() { static int v = 1; return v; }
inline int& stEvery() { static int v = 0; return v; }
// gap between two UI timer ticks (message-thread stalls show up here): avg and max over the last second
struct Gap { double last = 0.0, winMax = 0.0, winSum = 0.0, winStart = 0.0, shownMax = 0.0, shownAvg = 0.0; int n = 0; };
inline Gap& gap() { static Gap g; return g; }
inline void noteTick(double now) {
    auto& g = gap();
    if (g.last > 0.0) { const double d = now - g.last; g.winMax = juce::jmax(g.winMax, d); g.winSum += d; ++g.n; }
    g.last = now; if (g.winStart == 0.0) g.winStart = now;
    if (now - g.winStart >= 1000.0) { g.shownMax = g.winMax; g.shownAvg = g.n ? g.winSum / g.n : 0.0; g.winMax = 0.0; g.winSum = 0.0; g.n = 0; g.winStart = now; }
}
inline Stat* stats() { static Stat s[kCount]; return s; }
inline void reset() { for (int i = 0; i < kCount; ++i) stats()[i] = Stat{}; gap() = Gap{}; }
struct Scope {
    int id; double t0 = 0.0;
    explicit Scope(int i) noexcept : id(i) { if (on()) t0 = juce::Time::getMillisecondCounterHiRes(); }
    ~Scope() {
        if (t0 == 0.0 || !on()) return;
        const double now = juce::Time::getMillisecondCounterHiRes(), ms = now - t0;
        auto& s = stats()[id];
        s.ema += 0.15 * (ms - s.ema); s.peak = juce::jmax(ms, s.peak * 0.995);
        if (s.winStart == 0.0) s.winStart = now;
        s.winMs += ms; ++s.winCnt;
        if (now - s.winStart >= 1000.0) { s.fps = s.winCnt; s.busyMs = s.winMs * 1000.0 / (now - s.winStart); s.winCnt = 0; s.winMs = 0.0; s.winStart = now; }
    }
};
}
