#pragma once
#include "UI/PaintProf.h"
#include "PluginProcessor.h"
#include "UI/Theme.h"
#include "UI/UiPrefs.h"
#include "UI/Params.h"
#include "UI/Widgets.h"
#include "UI/Brand.h"
#include "UI/SpectrumAnalyzer.h"
#include "UI/SpectrumGL.h"
#include "UI/PlotComponent.h"
#include "UI/BandPanel.h"
#include "UI/NodeBubble.h"
#include "UI/Popovers1.h"
#include "UI/Popovers2.h"

// Fidiu Split EQ V2.0.4 editor: 1440x900 design space scaled to the window. The plot is drawn by an OpenGL renderer
// (analyzer + background) with transparent JUCE components above it. Audio processing is untouched.
class FidiuSplitEQAudioProcessorEditor : public juce::AudioProcessorEditor, private juce::Timer, private juce::OpenGLRenderer
{
public:
    explicit FidiuSplitEQAudioProcessorEditor(FidiuSplitEQAudioProcessor&);
    ~FidiuSplitEQAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;

    bool slowTimer = false;   // true while the editor is hidden: the 60 Hz UI timer runs at ~8 Hz and does nothing
    int chipsRight = 0; bool chipsInBar = false; int chipRoomX0 = 0, chipRoomX1 = 0; juce::Rectangle<int> platePreset, plateRight;
    static constexpr int kW = 1180, kH = 724, kMinW = 760, kMinH = 360, kTop = 52, kBottom = 42, kRail = 60;   // kW/kH = default size; the window is freely resizable, chrome keeps its pixel size
    int rootW = kW, rootH = kH;                     // current size of the root (== editor size, scale is always 1)
    double lastResizeMs = 0.0; juce::Point<float> resizeMouse;   // hover/Grab stay off after a resize until the mouse really moves

private:
    // OpenGLRenderer: delegate to the spectrum renderer
    void newOpenGLContextCreated() override { gl->newOpenGLContextCreated(); }
    void renderOpenGL() override { gl->renderOpenGL(); }
    void openGLContextClosing() override { gl->openGLContextClosing(); }

    struct Root : juce::Component {
        FidiuSplitEQAudioProcessorEditor& ed; explicit Root(FidiuSplitEQAudioProcessorEditor& e) : ed(e) { setOpaque(false); }
        void paint(juce::Graphics& g) override { fidiu::ui::pp::Scope _pp(fidiu::ui::pp::Root); ed.paintRoot(g); }
    };
    struct Meters : juce::Component {
        FidiuSplitEQAudioProcessor& p; float v[4] = {}, hold[4] = {}; double t[4] = {}; double lastTick = 0.0; int div = 0, every = 2; float mapY = 34.0f, mapH = 800.0f;
        explicit Meters(FidiuSplitEQAudioProcessor& pr) : p(pr) { setOpaque(false); }
        void tick();
        void paint(juce::Graphics& g) override;
    };

    FidiuSplitEQAudioProcessor& proc;
    fidiu::ui::ParamSet ps;
    fidiu::ui::SpectrumAnalyzer analyzer;
    fidiu::ui::GLScene scene;
    juce::OpenGLContext glContext;
    std::unique_ptr<fidiu::ui::SpectrumGL> gl;
    bool glAttached = false;
    juce::ComponentBoundsConstrainer constrainer;

    fidiu::ui::FidiuLookAndFeel laf;    // per-editor (was a function-local static shared by every instance); declared before root => destroyed after it
    int bubbleBandShown = -1;                       // band the bubble was last laid out for
    juce::String hoverTxt;                          // frequency / dB readout shown in the bottom bar
    std::atomic<bool> isShuttingDown{ false };      // first thing the destructor sets; every timer / GL / deferred callback checks it
    std::unique_ptr<juce::TooltipWindow> tipWin;   // created after build(), destroyed first
    std::unique_ptr<Root> root;
    std::unique_ptr<fidiu::ui::PlotComponent> plot;
    std::unique_ptr<fidiu::ui::BandPanel> panel;
    std::unique_ptr<fidiu::ui::NodeBubble> bubble; double bubbleSeen = 0; int bubbleCreatedSeen = -1; int bubbleSide = 0; bool bubbleHide = false; bool trackTipOn = false, trackTipLang = false; juce::String lastSrcLabel; float panelDragMul = 1.0f; bool panelTooSmall = false, miniUi = false, narrowUi = false, narrowTheme = false;
    void updateBubble();
    std::unique_ptr<Meters> meters;
    std::unique_ptr<juce::Component> pop; juce::Component* popAnchor = nullptr; int popKind = -1;
    std::unique_ptr<juce::Component> popOut; int popOutKind = -1;                 // popover that is fading out
    fidiu::ui::FadeSlide popFx, popOutFx, panelFx; float panelCx = 0.0f;
    fidiu::ui::PopCard::ShadowCache shadowPop, shadowOut;   // per-editor shadow images (never static)
    std::unique_ptr<fidiu::ui::InstanceOverlay> instOverlay;
    bool shortInst = false;   // footer instance / masking text without the "Split EQ - " prefix when the footer is narrow
    
    // top bar
    fidiu::ui::FButton bUndo{ "", fidiu::ui::FButton::Icon }, bRedo{ "", fidiu::ui::FButton::Icon }, bA{ "A", fidiu::ui::FButton::Mini }, bB{ "B", fidiu::ui::FButton::Mini }, bCopy{ "", fidiu::ui::FButton::Flat },
        pPrev{ "", fidiu::ui::FButton::Icon }, pNext{ "", fidiu::ui::FButton::Icon }, pName{ "", fidiu::ui::FButton::Flat }, bReset{ "", fidiu::ui::FButton::Flat }, bDelta{ "", fidiu::ui::FButton::Flat },
        bTheme{ "", fidiu::ui::FButton::Flat }, bRO{ "RO", fidiu::ui::FButton::Mini }, bEN{ "EN", fidiu::ui::FButton::Mini }, bHelp{ "", fidiu::ui::FButton::Flat }, bGear{ "", fidiu::ui::FButton::Icon };
    // plot overlay chips
    fidiu::ui::FButton chT{ "", fidiu::ui::FButton::Chip }, chN{ "", fidiu::ui::FButton::Chip }, chMask{ "", fidiu::ui::FButton::Chip }, chSolo{ "", fidiu::ui::FButton::Chip },
        bRange{ "", fidiu::ui::FButton::Chip }, bSketch{ "", fidiu::ui::FButton::Icon }, bPiano{ "", fidiu::ui::FButton::Icon };
    // bottom bar
    fidiu::ui::FButton bbSrc{ "", fidiu::ui::FButton::Bar }, bbHF{ "", fidiu::ui::FButton::Bar }, bbBands{ "", fidiu::ui::FButton::Bar }, bbInst{ "", fidiu::ui::FButton::Bar },
        bbAn{ "", fidiu::ui::FButton::Bar }, bbGd{ "", fidiu::ui::FButton::Bar }, bbTrack{ "", fidiu::ui::FButton::Bar }, bbOut{ "", fidiu::ui::FButton::Bar }, bbSize{ "", fidiu::ui::FButton::Bar };
    juce::String hintText; juce::String toastText; double toastUntil = 0;
    fidiu::ui::BandPanel* panelPtr = nullptr;
    float scale = 1.0f; double glAttachedAt = 0.0; int themeShown = 0;
    // lifetime / re-entrancy guards
    bool building = false;              // build() or the destructor is tearing components down: timers / commits / callbacks must not touch them
    bool inCommit = false;              // commit() re-entrancy guard (a refresh must never trigger another commit)
    // OpenGL lifecycle (deferred attach, health check, crash sentinel)
    bool glFrameReady = false; double glFirstFrameAt = 0.0;   // the scene counts as GL only ~50 ms after the first real GL frame (before that the CPU path keeps painting: no black flash on re-attach)
    bool glSuspended = false;           // GL detached because another window took the focus; re-attached when we get it back
    bool glToken = false;               // this editor owns the (single) GL context allowed per plugin DLL
    bool glWanted = false, glGaveUp = false; double showSince = 0.0, glHealthySince = 0.0;
    std::atomic<double> resizeUntilMs{ 0.0 };   // isResizing: no timer-driven GL frame for 120 ms after each resized()
    void attachGl();
    void forceSoftwareRenderer();   // pins this editor's native peer to JUCE's GDI software renderer (engine 0): JUCE 8 creates Windows peers on Direct2D (engine 1) by default
    void parentHierarchyChanged() override { forceSoftwareRenderer(); }
    void detachGl();
    void serviceGl(double now);
    // Focus watchdog: when another window (a the reference plugin plugin, the host...) takes the keyboard focus, open popovers / menus / drags are cancelled.
    int uiTick = 0; bool hadFocus = false; double focusLostSince = 0.0;
    void watchFocus(double now);
    void cancelTransientUi();

    // undo / redo (snapshots of the parameter tree)
    std::vector<juce::ValueTree> history; int histIdx = -1; bool restoring = false;
    void pushHistory();
    void undoRedo(int d);

    void build();                       // (re)creates every component for the current theme / language
    void rebuildLater();
    void closeFloating();                           // closes every menu, popover, the band panel and the node bubble (no bands left / Reset / Default preset)
    bool glScene() const;                           // the GL context is attached AND GPU rendering is selected (GL draws the page background + spectrum)
    bool hadBands = false;
    void commit();
    void toast(const juce::String& s) { toastText = s; toastUntil = juce::Time::getMillisecondCounterHiRes() + 2200.0; repaint(); }
    void timerCallback() override;
    void layoutRoot();
    void showPresetMenu();
    float computeScale() const;                      // interface scale: the saved choice, or Auto from the display's usable height
    void setUiScalePct(int pct);                     // 0 = Auto
    void updateCompact();
    void layoutPanel();
    void layoutTopBottom();
    void paintRoot(juce::Graphics& g);
    void updateGl();
    fidiu::ui::Ctx ctx();
    void showPop(int kind, juce::Component& anchor);
    void closePop(bool animate = true);
    juce::Rectangle<int> anaRect(juce::Component& anchor, int w, int h, int& arrowX) const;   // Analyzer window: above its button, arrow pointing down at it
    void toggleInstOverlay();
    void updateSoloChip();
    void saveSize();
    void presetStep(int d);
    void showThemeMenu();
    void showSizeMenu();
    juce::String sourceLabel() const;
    juce::String analyzerLabel() const;
    juce::String outLabel() const;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FidiuSplitEQAudioProcessorEditor)
};
