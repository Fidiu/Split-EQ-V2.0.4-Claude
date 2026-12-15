#include <map>
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "UI/Theme.h"
#include "DSP/BandCount.h"
#include "Diagnostics.h"

namespace {
// Synced snapshot from Fidiu Split EQ V1.0.3 Web Studio (Soundcheck Quick De-Box)
static constexpr std::array<fidiu::BandSpec, (size_t) fidiu::kLegacyBands> kDefaultBands = {{
    { 1, true, fidiu::FilterType::LowCut, 30.0, 0.72, 0.00, 0.00, fidiu::StereoMode::Stereo, 0.0, 100.0, false, -18.0, 2.40, 0.0, 2, false, fidiu::StereoMode::Stereo, 0.0, 100.0 },
    { 2, true, fidiu::FilterType::Bell, 68.0, 1.25, 0.80, 1.30, fidiu::StereoMode::Mid, 0.0, 100.0, false, -18.0, 2.60, 0.0, 1, false, fidiu::StereoMode::Mid, 0.0, 100.0 },
    { 3, true, fidiu::FilterType::Bell, 260.0, 1.80, -0.40, -2.60, fidiu::StereoMode::Stereo, 0.0, 100.0, false, -18.0, 2.60, 0.0, 1, false, fidiu::StereoMode::Stereo, 0.0, 100.0 },
    { 4, true, fidiu::FilterType::Bell, 1250.0, 1.50, 2.20, 0.60, fidiu::StereoMode::Stereo, 0.0, 100.0, false, -18.0, 2.60, 0.0, 1, true, fidiu::StereoMode::PanWidth, 0.0, 100.0 },
    { 5, false, fidiu::FilterType::Bell, 2800.0, 1.00, 0.00, 0.00, fidiu::StereoMode::Stereo, 0.0, 100.0, false, -18.0, 3.00, 6.0, 1, false, fidiu::StereoMode::Stereo, 0.0, 100.0 },
    { 6, false, fidiu::FilterType::Bell, 5600.0, 1.00, 0.00, 0.00, fidiu::StereoMode::Stereo, 0.0, 100.0, false, -18.0, 3.00, 6.0, 1, false, fidiu::StereoMode::Stereo, 0.0, 100.0 },
    { 7, true, fidiu::FilterType::Bell, 62.0, 2.60, -1.20, -2.40, fidiu::StereoMode::Stereo, 0.0, 100.0, true, -18.0, 3.20, 2.8, 1, false, fidiu::StereoMode::Stereo, 0.0, 100.0 },
    { 8, false, fidiu::FilterType::HighShelf, 14000.0, 0.72, 0.00, 0.00, fidiu::StereoMode::Stereo, 0.0, 100.0, false, -18.0, 3.00, 6.0, 1, false, fidiu::StereoMode::Stereo, 0.0, 100.0 }
}};

// Bands 9..24 (reference style extension): OFF by default, flat, spread logarithmically so that a freshly
// enabled band lands in a useful place. "Default" therefore stays flat (In == Out).
static const double kExtraBandFreqs[fidiu::kNumBands - fidiu::kLegacyBands] = {
    40.0, 90.0, 150.0, 200.0, 340.0, 500.0, 700.0, 1000.0, 1800.0, 2200.0, 3200.0, 4500.0, 7000.0, 8500.0, 12000.0, 16000.0 };

static fidiu::BandSpec defaultBandSpec(size_t i) {
    if (i < kDefaultBands.size()) return kDefaultBands[i];
    const double f = kExtraBandFreqs[i - kDefaultBands.size()];
    return { (int) i + 1, false, fidiu::FilterType::Bell, f, 1.00, 0.00, 0.00, fidiu::StereoMode::Stereo, 0.0, 100.0,
             false, -18.0, 3.00, 6.0, 1, false, fidiu::StereoMode::Stereo, 0.0, 100.0 };
}

inline juce::String uint64ToHex(uint64_t val) {
    static constexpr char kHex[] = "0123456789abcdef";
    char buf[17]{};
    for (int i = 15; i >= 0; --i) {
        buf[i] = kHex[val & 0xFULL];
        val >>= 4;
    }
    return juce::String(buf, 16);
}

inline uint64_t hexToUint64(const juce::String& hex) noexcept {
    uint64_t out = 0;
    const auto s = hex.trim();
    for (int i = 0; i < s.length(); ++i) {
        const auto c = s[i];
        uint64_t nib = 0;
        if (c >= '0' && c <= '9') nib = static_cast<uint64_t>(c - '0');
        else if (c >= 'a' && c <= 'f') nib = static_cast<uint64_t>(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') nib = static_cast<uint64_t>(c - 'A' + 10);
        else continue;
        out = (out << 4) | nib;
    }
    return out;
}
// Title bar of the floating peer window: own bar in the colour of the host mixer track (when the host reports it), drag + close.
class PeerTitleBar : public juce::Component {
public:
    static constexpr int kH = 26;
    std::function<void()> onClose;
    void setWindow(juce::Component* w) { win = w; }
    void setTrack(const juce::String& t, juce::uint32 argb) {
        if (t != title || argb != colour) { title = t; colour = argb; repaint(); }
    }
    void paint(juce::Graphics& g) override {
        const auto bg = colour != 0 ? juce::Colour(colour).withAlpha(1.0f) : juce::Colour(0xff2a2a31);
        g.fillAll(bg);
        const auto fg = bg.getPerceivedBrightness() > 0.62f ? juce::Colour(0xff101014) : juce::Colours::white;
        g.setColour(fg);
        g.setFont(fidiu::ui::uiSemi(12.5f));
        g.drawText(title, getLocalBounds().withTrimmedLeft(12).withTrimmedRight(kH + 6), juce::Justification::centredLeft, true);
        const auto cb = closeRect().toFloat();
        if (overClose) { g.setColour(fg.withAlpha(0.22f)); g.fillRoundedRectangle(cb.reduced(2.0f), 4.0f); }
        g.setColour(fg);
        const auto c = cb.getCentre();
        g.drawLine(c.x - 5.0f, c.y - 5.0f, c.x + 5.0f, c.y + 5.0f, 1.6f);
        g.drawLine(c.x - 5.0f, c.y + 5.0f, c.x + 5.0f, c.y - 5.0f, 1.6f);
    }
    void mouseMove(const juce::MouseEvent& e) override { setOver(closeRect().contains(e.getPosition())); }
    void mouseExit(const juce::MouseEvent&) override { setOver(false); }
    void mouseDown(const juce::MouseEvent& e) override {
        closeDown = closeRect().contains(e.getPosition());
        if (!closeDown && win != nullptr) dragger.startDraggingComponent(win, e);
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (!closeDown && win != nullptr) dragger.dragComponent(win, e, nullptr);
    }
    void mouseUp(const juce::MouseEvent& e) override {
        if (closeDown && closeRect().contains(e.getPosition()) && onClose) { auto cb = onClose; cb(); }
        closeDown = false;
    }
private:
    juce::Rectangle<int> closeRect() const { return { getWidth() - kH - 2, 0, kH, kH }; }
    void setOver(bool o) { if (o != overClose) { overClose = o; repaint(); } }
    juce::Component* win = nullptr;
    juce::ComponentDragger dragger;
    juce::String title;
    juce::uint32 colour = 0;
    bool overClose = false, closeDown = false;
};

// Content of the peer window: title bar + the editor underneath; follows the editor when it resizes itself.
class PeerContent : public juce::Component, private juce::ComponentListener {
public:
    explicit PeerContent(FidiuSplitEQAudioProcessor& p) : ed(new FidiuSplitEQAudioProcessorEditor(p)) {
        addAndMakeVisible(bar);
        addAndMakeVisible(*ed);
        ed->addComponentListener(this);
        setSize(ed->getWidth(), ed->getHeight() + PeerTitleBar::kH);
    }
    ~PeerContent() override { ed->removeComponentListener(this); }
    void resized() override {
        bar.setBounds(0, 0, getWidth(), PeerTitleBar::kH);
        ed->setBounds(0, PeerTitleBar::kH, getWidth(), getHeight() - PeerTitleBar::kH);
    }
    PeerTitleBar bar;
    std::unique_ptr<FidiuSplitEQAudioProcessorEditor> ed;
private:
    void componentMovedOrResized(juce::Component& c, bool, bool wasResized) override {
        if (&c != ed.get() || !wasResized) return;
        const int w = ed->getWidth(), h = ed->getHeight() + PeerTitleBar::kH;
        if (w != getWidth() || h != getHeight()) setSize(w, h);
    }
};

class PeerEditorWindow : public juce::DocumentWindow {
public:
    PeerEditorWindow(FidiuSplitEQAudioProcessor& proc, const juce::String& title)
        : juce::DocumentWindow(title, juce::Colour(0xff141416), 0, false),
          owner(proc),
          ownerAlive(proc.getAliveToken())
    {
        setUsingNativeTitleBar(false);
        setTitleBarHeight(0);
        setOpaque(true);
        content = new PeerContent(owner);
        content->bar.setWindow(this);
        content->bar.onClose = [this] { closeButtonPressed(); };
        content->bar.setTrack(title, fidiu::InstanceRegistry::getInstance().getTrackColourForId(owner.getInstanceId()));
        setContentOwned(content, true);
        setResizable(true, false);
        if (auto* c = content->ed->getConstrainer())
            setResizeLimits(c->getMinimumWidth(), c->getMinimumHeight() + PeerTitleBar::kH, c->getMaximumWidth(), c->getMaximumHeight() + PeerTitleBar::kH);
        juce::Component::addToDesktop(getDesktopWindowStyleFlags());
        const int stagger = ((proc.getInstanceNumber() - 1) % 4) * 28;
        centreWithSize(getWidth(), getHeight());
        setTopLeftPosition(getX() + stagger, getY() + stagger);
        setVisible(true);
        setAlwaysOnTop(true);
        toFront(true);
    }

    void setTrack(const juce::String& title, juce::uint32 argb) {
        setName(title);
        if (content != nullptr) content->bar.setTrack(title, argb);
    }

    void closeButtonPressed() override {
        auto* procPtr = &owner;
        auto alive = ownerAlive;
        if (juce::MessageManager::getInstanceWithoutCreating() != nullptr) {
            juce::MessageManager::callAsync([procPtr, alive = std::move(alive)] {
                if (alive && alive->load(std::memory_order_acquire)) {
                    procPtr->closePeerFloatingWindow();
                }
            });
        }
    }

protected:
    int getDesktopWindowStyleFlags() const override {
        return juce::DocumentWindow::getDesktopWindowStyleFlags() & ~juce::ComponentPeer::windowAppearsOnTaskbar;   // no second taskbar button
    }

private:
    FidiuSplitEQAudioProcessor& owner;
    std::shared_ptr<std::atomic<bool>> ownerAlive;
    PeerContent* content = nullptr;
};

static void refreshPeerWindow(juce::DocumentWindow* w, const juce::String& title, juce::uint32 argb) {
    if (w != nullptr) static_cast<PeerEditorWindow*>(w)->setTrack(title, argb);
}
} // namespace

// Dynamic Range became signed (-30..+30 dB: negative = compression, positive = expansion; the Compress / Expand pills and Ceiling were removed).
// States and presets saved before that carry Range 0..18 plus a separate Mode: convert them once (marker attribute "dynSigned").
static void migrateDynSigned(juce::XmlElement& xml) {
    if (xml.getIntAttribute("dynSigned", 0) != 0) return;
    std::map<juce::String, bool> expand;   // "<prefix>dynMode" / "<prefix>dynTonalMode" -> true when the stream was set to Expand
    for (auto* e : xml.getChildIterator()) {
        const auto id = e->getStringAttribute("id");
        if (id.endsWith("dynMode") || id.endsWith("dynTonalMode")) expand[id] = e->getDoubleAttribute("value", 0.0) > 0.5;
    }
    for (auto* e : xml.getChildIterator()) {
        const auto id = e->getStringAttribute("id");
        if (!(id.endsWith("dynRange") || id.endsWith("dynTonalRange"))) continue;
        const auto it = expand.find(id.dropLastCharacters(5) + "Mode");
        const bool ex = it != expand.end() && it->second;
        const double v = std::abs(e->getDoubleAttribute("value", 0.0));
        e->setAttribute("value", ex ? v : -v);
    }
    xml.setAttribute("dynSigned", 1);
}

// reference style Q for every filter: the knob value 1.00 now means Q_filter = 0.7071 on Bell / shelves / Notch too (cuts already worked like this).
// Older states and presets stored the true Q: multiply it by sqrt(2) once so the sound stays identical (marker attribute "qHalf").
static void migrateQHalf(juce::XmlElement& xml) {
    if (xml.getIntAttribute("qHalf", 0) != 0) return;
    std::map<juce::String, int> typeOf;
    for (auto* e : xml.getChildIterator()) {
        const auto id = e->getStringAttribute("id");
        if (id.startsWith("b") && id.endsWith("_type")) typeOf[id.dropLastCharacters(4)] = (int) std::lround(e->getDoubleAttribute("value", 0.0));
    }
    for (auto* e : xml.getChildIterator()) {
        const auto id = e->getStringAttribute("id");
        if (!(id.startsWith("b") && id.endsWith("_q"))) continue;
        const auto it = typeOf.find(id.dropLastCharacters(1));
        const int t = it != typeOf.end() ? it->second : 0;
        if (t == 3 || t == 4) continue;
        e->setAttribute("value", juce::jlimit(0.0316, 31.6, e->getDoubleAttribute("value", 1.0) * 1.41421356237));
    }
    xml.setAttribute("qHalf", 1);
}

FidiuSplitEQAudioProcessor::FidiuSplitEQAudioProcessor()
    : AudioProcessor(BusesProperties()
          .withInput("Input", juce::AudioChannelSet::stereo(), true)
          .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)
          .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "FidiuSplitEQState", createParameterLayout())
{
    fidiuInstallCrashLogger();
    for (auto& g : bandGainReductionDb) g.store(0.0f);
    for (auto& g : bandTransGrDb) g.store(0.0f);
    for (auto& g : bandTonalGrDb) g.store(0.0f);
    for (auto& g : bandTransLvlDb) g.store(-120.0f);
    for (auto& g : bandTonalLvlDb) g.store(-120.0f);
    initCachedParams();
    apvts.addParameterListener("phaseMode", this);
    initTrackedPresetParams();
    applyFactoryPreset(0);   // V2.0.4: start flat, no bands (Default)
    slotStateA = apvts.copyState();
    slotStateB = apvts.copyState();
    capturePresetBaseline();
    slotBaselineHashA = presetBaselineHash;
    slotBaselineHashB = presetBaselineHash;
    refreshUserPresetCount();
    loadUserPreferences();

    auto alive = aliveToken;
    instanceId = fidiu::InstanceRegistry::getInstance().registerInstance(
        {},
        sharedAudioBuffer,
        alive,
        [this, alive]() {
            if (alive && alive->load(std::memory_order_acquire)) {
                focusOrOpenEditorWindow();
            }
        },
        instanceNumber);

    fidiu::InstanceRegistry::PeerAnalyzeCallbacks analyzeCb;
    analyzeCb.captureState = [this, alive]() -> juce::ValueTree {
        if (!alive || !alive->load(std::memory_order_acquire)) return {};
        return apvts.copyState();
    };
    analyzeCb.restoreState = [this, alive](const juce::ValueTree& tree) {
        if (!alive || !alive->load(std::memory_order_acquire) || !tree.isValid()) return;
        apvts.replaceState(tree.createCopy());
    };
    analyzeCb.applyBandPatch = [this, alive](const fidiu::AnalyzedBandPlan& plan, float strengthPct) {
        if (!alive || !alive->load(std::memory_order_acquire)) return;
        applyAnalyzedBandPlan(plan, strengthPct);
    };
    fidiu::InstanceRegistry::getInstance().registerAnalyzeCallbacks(instanceId, std::move(analyzeCb));
}

FidiuSplitEQAudioProcessor::~FidiuSplitEQAudioProcessor() {
    apvts.removeParameterListener("phaseMode", this);
    cancelPendingUpdate();
    if (aliveToken) {
        aliveToken->store(false, std::memory_order_release);
    }
    fidiu::InstanceRegistry::getInstance().unregisterInstance(instanceId);
    if (peerFloatingWindow != nullptr) {
        if (juce::MessageManager::existsAndIsCurrentThread()) {
            peerFloatingWindow.reset();
        } else {
            // Release ownership safely if DAW tears down processor on a background thread
            auto* rawWin = peerFloatingWindow.release();
            if (juce::MessageManager::getInstanceWithoutCreating() != nullptr) {
                juce::MessageManager::callAsync([rawWin]() { delete rawWin; });
            } else {
                delete rawWin;
            }
        }
    }
}

void FidiuSplitEQAudioProcessor::updateTrackProperties(const TrackProperties& properties) {
    const auto name = properties.name.has_value() ? properties.name->trim() : juce::String();
    {
        std::lock_guard<std::mutex> lock(instanceMetaMutex);
        hostTrackName = name;
    }
    fidiu::InstanceRegistry::getInstance().updateTrackName(instanceId, name);
    {   // FL Studio reports the mixer colour with red and blue swapped (tested: red track -> blue bar): swap them back
        juce::uint32 argb = 0u;
        if (properties.colour.has_value()) { const auto c = *properties.colour; argb = juce::Colour(c.getBlue(), c.getGreen(), c.getRed()).getARGB(); }
        fidiu::InstanceRegistry::getInstance().updateTrackColour(instanceId, argb);
    }
    if (juce::MessageManager::getInstanceWithoutCreating() != nullptr) {
        const auto title = "Fidiu " + getInstanceDisplayName();
        auto alive = aliveToken;
        juce::MessageManager::callAsync([this, title, alive = std::move(alive)] {
            if (alive && alive->load(std::memory_order_acquire) && peerFloatingWindow != nullptr)
                refreshPeerWindow(peerFloatingWindow.get(), title, fidiu::InstanceRegistry::getInstance().getTrackColourForId(instanceId));
        });
    }
}

juce::String FidiuSplitEQAudioProcessor::getInstanceDisplayName() const {
    std::lock_guard<std::mutex> lock(instanceMetaMutex);
    return fidiu::InstanceRegistry::formatDisplayName(hostTrackName, instanceNumber);
}

void FidiuSplitEQAudioProcessor::setSelectedMaskingPeer(uint64_t peerId, const juce::String& peerName) {
    selectedMaskingPeerId.store(peerId, std::memory_order_relaxed);
    std::lock_guard<std::mutex> lock(instanceMetaMutex);
    desiredMaskingPeerName = peerName.trim();
}

juce::String FidiuSplitEQAudioProcessor::getDesiredMaskingPeerName() const {
    std::lock_guard<std::mutex> lock(instanceMetaMutex);
    return desiredMaskingPeerName;
}

void FidiuSplitEQAudioProcessor::closePeerFloatingWindow() {
    if (juce::MessageManager::existsAndIsCurrentThread()) {
        peerFloatingWindow.reset();
    }
}

void FidiuSplitEQAudioProcessor::focusOrOpenEditorWindow() {
    if (!juce::MessageManager::existsAndIsCurrentThread()) return;
    if (auto* activeEd = getActiveEditor()) {
        if (auto* top = activeEd->getTopLevelComponent()) {
            if (!top->isVisible()) top->setVisible(true);
            top->toFront(true);
            return;
        }
    }
    const auto title = "Fidiu " + getInstanceDisplayName();
    if (peerFloatingWindow != nullptr) {
        refreshPeerWindow(peerFloatingWindow.get(), title, fidiu::InstanceRegistry::getInstance().getTrackColourForId(instanceId));
        if (!peerFloatingWindow->isVisible()) {
            peerFloatingWindow->setVisible(true);
        }
        peerFloatingWindow->toFront(true);
        return;
    }
    peerFloatingWindow = std::make_unique<PeerEditorWindow>(*this, title);
}

juce::AudioProcessorValueTreeState::ParameterLayout FidiuSplitEQAudioProcessor::createParameterLayout() {
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    // Source Tuning & Global Controls
    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{ "sourceType", 1 }, "Source Tuning",
        juce::StringArray{
            "Master", "Drums", "Vocals", "Bass", "Acoustic Guitar", "Piano", "Percussion",
            "Distorted Guitar", "Strings", "Synth Lead", "Synth Pad", "Horn", "Horn Section", "Woodwinds"
        }, 0));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{ "separation", 1 }, "Separation", 0.0f, 100.0f, 50.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{ "transientDecay", 1 }, "Transient Decay", 5.0f, 250.0f, 45.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{ "sensitivity", 1 }, "Sensitivity", -12.0f, 12.0f, 0.0f));
    params.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{ "hfAnalogMatched", 1 }, "Cramping-Free HF", true));
    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{ "phaseMode", 1 }, "Processing Mode",
        juce::StringArray{ "Zero Latency", "Natural Phase", "Linear Phase" }, 0));
    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{ "analyzerSpeed", 1 }, "Analyzer Speed",
        juce::StringArray{ "Slow", "Medium", "Fast" }, 1));

    // Inter-Instance Psychoacoustic Masking Visualization
    params.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{ "maskingOn", 1 }, "Masking Meter", false));

    // Global Dynamics (Pre/Post + Transient & Tonal)
    params.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{ "globalDynPost", 1 }, "Global Dynamics Post", true));
    params.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{ "gTransOn", 1 }, "Global Transient On", false));
    params.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{ "gTransExp", 1 }, "Global Transient Expand", false));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{ "gTransThresh", 1 }, "Global Transient Threshold", -48.0f, 0.0f, -14.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{ "gTransRatio", 1 }, "Global Transient Ratio", 1.0f, 12.0f, 2.6f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{ "gTransRange", 1 }, "Global Transient Range", 0.0f, 18.0f, 6.0f));

    params.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{ "gTonalOn", 1 }, "Global Tonal On", false));
    params.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{ "gTonalExp", 1 }, "Global Tonal Expand", false));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{ "gTonalThresh", 1 }, "Global Tonal Threshold", -48.0f, 0.0f, -18.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{ "gTonalRatio", 1 }, "Global Tonal Ratio", 1.0f, 12.0f, 2.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{ "gTonalRange", 1 }, "Global Tonal Range", 0.0f, 18.0f, 4.5f));

    // Output, Audition & Tracking Bypass Level Match
    params.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{ "auditionMode", 1 }, "Audition Mode",
        juce::StringArray{ "Both", "Transient", "Tonal" }, 0));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{ "transMasterGain", 1 }, "Transient Out", -32.0f, 32.0f, 0.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{ "tonalMasterGain", 1 }, "Tonal Out", -32.0f, 32.0f, 0.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{ "outputGain", 1 }, "Output Gain", -18.0f, 18.0f, 0.0f));
    params.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{ "deltaListen", 1 }, "Delta Audition", false));
    params.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{ "trackingLevelMatch", 1 }, "Tracking Bypass Level Match", true));

    // 24 Full Dynamic Split EQ Bands (1..8 legacy defaults, 9..24 default OFF)
    for (int i = 0; i < fidiu::kNumBands; ++i) {
        const auto p = "b" + juce::String(i + 1) + "_";
        const auto n = "Band " + juce::String(i + 1) + " ";
        const auto def = defaultBandSpec(static_cast<size_t>(i));

        params.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{ p + "on", 1 }, n + "On", def.enabled));
        params.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{ p + "placed", 1 }, n + "Placed", false));   // UI only: a band that is placed on the graph but disabled keeps its (grey) node; the DSP ignores it
        params.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{ p + "splitTN", 1 }, n + "Split T/N", false));   // UI only: false = one combined node (Transient + Tonal move together, like a normal EQ band); true = separate Transient / Tonal nodes. The DSP ignores it
        params.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{ p + "solo", 1 }, n + "Solo", false));
        params.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{ p + "soloTrans", 1 }, n + "Solo Transient", false));
        params.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{ p + "soloTonal", 1 }, n + "Solo Tonal", false));
        params.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID{ p + "type", 1 }, n + "Filter",
            juce::StringArray{ "Bell", "LowShelf", "HighShelf", "LowCut", "HighCut", "Notch" }, static_cast<int>(def.type)));
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ p + "freq", 1 }, n + "Freq",
            juce::NormalisableRange<float>(10.0f, 30000.0f, 0.1f, 0.25f), static_cast<float>(def.freqHz)));
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ p + "q", 1 }, n + "Q",
            juce::NormalisableRange<float>(0.0316f, 31.6f, 0.001f, 0.35f), 1.0f));   // default Q = 1 on every band
        params.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID{ p + "slope", 1 }, n + "Slope",
            juce::StringArray{ "6 dB/oct", "12 dB/oct", "18 dB/oct", "24 dB/oct", "36 dB/oct", "48 dB/oct", "30 dB/oct", "72 dB/oct", "96 dB/oct" }, 1));   // default slope = 12 dB/oct; 30 / 72 / 96 are APPENDED so the stored index of older states and presets keeps its meaning (the UI lists them sorted)
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ p + "tGain", 1 }, n + "Transient Gain", -30.0f, 30.0f, static_cast<float>(def.transientGainDb)));
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ p + "nGain", 1 }, n + "Tonal Gain", -30.0f, 30.0f, static_cast<float>(def.tonalGainDb)));
        params.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID{ p + "stereo", 1 }, n + "Stereo",
            juce::StringArray{ "Stereo", "Left", "Right", "Mid", "Side", "PanWidth" }, static_cast<int>(def.stereoMode)));
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ p + "pan", 1 }, n + "Pan", -100.0f, 100.0f, static_cast<float>(def.pan)));
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ p + "width", 1 }, n + "Width", 0.0f, 200.0f, static_cast<float>(def.width)));
        params.push_back(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID{ p + "stereoLink", 1 }, n + "Stereo Link", true));
        params.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID{ p + "nStereo", 1 }, n + "Tonal Stereo",
            juce::StringArray{ "Stereo", "Left", "Right", "Mid", "Side", "PanWidth" }, static_cast<int>(def.stereoMode)));
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ p + "nPan", 1 }, n + "Tonal Pan", -100.0f, 100.0f, static_cast<float>(def.pan)));
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ p + "nWidth", 1 }, n + "Tonal Width", 0.0f, 200.0f, static_cast<float>(def.width)));

        // Per-band Independent Transient Dynamics (Compress / Expand) + Auto modes
        params.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{ p + "dynOn", 1 }, n + "Trans Dyn On", def.dynEnabled));
        params.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID{ p + "dynTarget", 1 }, n + "Dyn Target",
            juce::StringArray{ "Transient", "Tonal", "Both" }, i == 1 ? 1 : (i == 3 ? 0 : 2)));
        params.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID{ p + "dynMode", 1 }, n + "Trans Dyn Mode",
            juce::StringArray{ "Compress", "Expand" }, 0));
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ p + "dynRange", 1 }, n + "Trans Dyn Range", juce::NormalisableRange<float>(-30.0f, 30.0f, 0.1f), -static_cast<float>(def.rangeDb)));   // signed: negative = compression, positive = expansion
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ p + "dynCeiling", 1 }, n + "Trans Dyn Ceiling",
            juce::NormalisableRange<float>(0.0f, 18.0f, 0.1f), 18.0f));
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ p + "dynThresh", 1 }, n + "Trans Dyn Thresh", -90.0f, 0.0f, static_cast<float>(def.thresholdDb)));
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ p + "dynRatio", 1 }, n + "Trans Dyn Ratio", 1.0f, 12.0f, 2.0f));   // default 2:1
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ p + "dynAttack", 1 }, n + "Trans Dyn Attack",
            juce::NormalisableRange<float>(0.2f, 250.0f, 0.1f, 0.35f), 24.0f));   // Transient default = Tonal default
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ p + "dynRelease", 1 }, n + "Trans Dyn Release",
            juce::NormalisableRange<float>(10.0f, 1500.0f, 1.0f, 0.35f), 180.0f));

        params.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{ p + "dynRangeAuto", 1 }, n + "Trans Range Auto", false));
        params.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{ p + "dynThreshAuto", 1 }, n + "Trans Thresh Auto", true));   // default: Auto threshold
        params.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{ p + "dynRatioAuto", 1 }, n + "Trans Ratio Auto", false));
        params.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{ p + "dynAttAuto", 1 }, n + "Trans Attack Auto", true));
        params.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{ p + "dynRelAuto", 1 }, n + "Trans Release Auto", true));

        // Per-band Independent Tonal Dynamics (Compress / Expand) + Auto modes
        params.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{ p + "dynTonalOn", 1 }, n + "Tonal Dyn On", def.dynEnabled));
        params.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID{ p + "dynTonalMode", 1 }, n + "Tonal Dyn Mode",
            juce::StringArray{ "Compress", "Expand" }, 0));
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ p + "dynTonalRange", 1 }, n + "Tonal Dyn Range", juce::NormalisableRange<float>(-30.0f, 30.0f, 0.1f), -static_cast<float>(def.rangeDb)));
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ p + "dynTonalCeiling", 1 }, n + "Tonal Dyn Ceiling",
            juce::NormalisableRange<float>(0.0f, 18.0f, 0.1f), 18.0f));
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ p + "dynTonalThresh", 1 }, n + "Tonal Dyn Thresh", -90.0f, 0.0f, static_cast<float>(def.thresholdDb)));
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ p + "dynTonalRatio", 1 }, n + "Tonal Dyn Ratio", 1.0f, 12.0f, 2.0f));
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ p + "dynTonalAttack", 1 }, n + "Tonal Dyn Attack",
            juce::NormalisableRange<float>(0.2f, 250.0f, 0.1f, 0.35f), 24.0f));
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ p + "dynTonalRelease", 1 }, n + "Tonal Dyn Release",
            juce::NormalisableRange<float>(10.0f, 1500.0f, 1.0f, 0.35f), 180.0f));

        params.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{ p + "dynTonalRangeAuto", 1 }, n + "Tonal Range Auto", false));
        params.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{ p + "dynTonalThreshAuto", 1 }, n + "Tonal Thresh Auto", true));
        params.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{ p + "dynTonalRatioAuto", 1 }, n + "Tonal Ratio Auto", false));
        params.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{ p + "dynTonalAttAuto", 1 }, n + "Tonal Attack Auto", true));
        params.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{ p + "dynTonalRelAuto", 1 }, n + "Tonal Release Auto", true));

        params.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID{ p + "scScope", 1 }, n + "SC Scope",
            juce::StringArray{ "Broadband", "InBand" }, 1));
        params.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID{ p + "scSource", 1 }, n + "SC Source",
            juce::StringArray{ "All", "Split", "External" }, 1));
    }

    return { params.begin(), params.end() };
}

void FidiuSplitEQAudioProcessor::setParamValue(const juce::String& paramId, float plainValue) {
    if (auto* param = apvts.getParameter(paramId)) {
        const float n = param->convertTo0to1(plainValue);
        if (std::abs(param->getValue() - n) < 1.0e-6f) return;   // unchanged: do not flood the host with redundant notifications
        param->setValueNotifyingHost(n);
    }
}

juce::String FidiuSplitEQAudioProcessor::factoryPresetName(int index) const {
    const auto& presets = fidiu::getFactoryPresets();
    if (index >= 0 && index < static_cast<int>(presets.size())) {
        return juce::String::fromUTF8(presets[static_cast<size_t>(index)].name.c_str());
    }
    return "Default";
}

void FidiuSplitEQAudioProcessor::applyFactoryPreset(int index) {
    const auto& presets = fidiu::getFactoryPresets();
    if (presets.empty()) return;
    currentProgramIndex = juce::jlimit(0, static_cast<int>(presets.size()) - 1, index);
    const auto& preset = presets[static_cast<size_t>(currentProgramIndex)];
    activePresetDisplayName = juce::String::fromUTF8(preset.name.c_str());

    setParamValue("sourceType", static_cast<float>(static_cast<int>(preset.sourceType)));
    setParamValue("separation", preset.separation);
    setParamValue("transientDecay", preset.decayMs);
    setParamValue("sensitivity", preset.sensitivity);
    setParamValue("hfAnalogMatched", 1.0f);
    setParamValue("globalDynPost", preset.globalPost ? 1.0f : 0.0f);
    setParamValue("gTransOn", preset.globalTransOn ? 1.0f : 0.0f);
    setParamValue("gTonalOn", preset.globalTonalOn ? 1.0f : 0.0f);
    setParamValue("outputGain", 0.0f);
    setParamValue("transMasterGain", 0.0f);
    setParamValue("tonalMasterGain", 0.0f);
    setParamValue("auditionMode", 0.0f);
    if (currentProgramIndex == 0) {
        setParamValue("maskingOn", 0.0f);
        setParamValue("deltaListen", 0.0f);
    }

    for (int i = 0; i < fidiu::kNumBands; ++i) {
        const auto p = "b" + juce::String(i + 1) + "_";
        const auto& b = preset.bands[static_cast<size_t>(i)];
        setParamValue(p + "on", b.enabled ? 1.0f : 0.0f);
        setParamValue(p + "placed", 0.0f);
        setParamValue(p + "splitTN", 0.0f);
        setParamValue(p + "solo", 0.0f);
        setParamValue(p + "soloTrans", 0.0f);
        setParamValue(p + "soloTonal", 0.0f);
        setParamValue(p + "type", static_cast<float>(static_cast<int>(b.type)));
        setParamValue(p + "freq", static_cast<float>(b.freqHz));
        setParamValue(p + "q", static_cast<float>((b.type == fidiu::FilterType::LowCut || b.type == fidiu::FilterType::HighCut) ? b.q : juce::jlimit(0.0316, 31.6, b.q * 1.41421356237)));   // presets hold the true Q; the knob is reference style (x 0.7071)
        setParamValue(p + "slope", static_cast<float>(b.slopeIndex));
        setParamValue(p + "tGain", static_cast<float>(b.transientGainDb));
        setParamValue(p + "nGain", static_cast<float>(b.tonalGainDb));
        setParamValue(p + "stereo", static_cast<float>(static_cast<int>(b.stereoMode)));
        setParamValue(p + "pan", static_cast<float>(b.pan));
        setParamValue(p + "width", static_cast<float>(b.width));
        setParamValue(p + "stereoLink", b.separateTonalStereo ? 0.0f : 1.0f);
        setParamValue(p + "nStereo", static_cast<float>(static_cast<int>(b.separateTonalStereo ? b.tonalStereoMode : b.stereoMode)));
        setParamValue(p + "nPan", static_cast<float>(b.separateTonalStereo ? b.tonalPan : b.pan));
        setParamValue(p + "nWidth", static_cast<float>(b.separateTonalStereo ? b.tonalWidth : b.width));
        setParamValue(p + "dynOn", b.dynEnabled ? 1.0f : 0.0f);
        setParamValue(p + "dynMode", 0.0f);
        setParamValue(p + "dynThresh", static_cast<float>(b.thresholdDb));
        setParamValue(p + "dynRatio", static_cast<float>(b.ratio));
        setParamValue(p + "dynRange", -static_cast<float>(b.rangeDb));
        setParamValue(p + "dynCeiling", 30.0f);
        setParamValue(p + "dynTonalOn", b.dynEnabled ? 1.0f : 0.0f);
        setParamValue(p + "dynTonalMode", 0.0f);
        setParamValue(p + "dynTonalThresh", static_cast<float>(b.thresholdDb));
        setParamValue(p + "dynTonalRatio", static_cast<float>(b.ratio));
        setParamValue(p + "dynTonalRange", -static_cast<float>(b.rangeDb));
        setParamValue(p + "dynTonalCeiling", 30.0f);
        // dormant dynamics (not switched on by the preset) get the new defaults: Threshold Auto, Ratio 2:1, Attack / Release Auto; a preset that uses dynamics keeps its explicit values
        const bool dormant = !b.dynEnabled;
        for (const char* pre : { "dyn", "dynTonal" }) {
            setParamValue(p + pre + "ThreshAuto", dormant ? 1.0f : 0.0f);
            if (dormant) { setParamValue(p + pre + "Ratio", 2.0f); setParamValue(p + pre + "AttAuto", 1.0f); setParamValue(p + pre + "RelAuto", 1.0f); }
        }
    }

    capturePresetBaseline();
    updateHostDisplay(juce::AudioProcessor::ChangeDetails().withNonParameterStateChanged(true));
}

void FidiuSplitEQAudioProcessor::resetToDefault() {
    // Loads "Default" (index 0) where Input == Output bit-transparently
    applyFactoryPreset(0);
}

void FidiuSplitEQAudioProcessor::initTrackedPresetParams() {
    trackedPresetParams.clear();
    auto addId = [this](const juce::String& id) {
        if (auto* ptr = apvts.getRawParameterValue(id)) {
            trackedPresetParams.push_back(ptr);
        }
    };

    // Global audio/EQ parameters (monitoring/UI-only params like analyzerSpeed, auditionMode, trackingLevelMatch, solo are intentionally excluded)
    const char* globalIds[] = {
        "sourceType", "separation", "transientDecay", "sensitivity", "hfAnalogMatched",
        "maskingOn",
        "globalDynPost", "gTransOn", "gTransExp", "gTransThresh", "gTransRatio", "gTransRange",
        "gTonalOn", "gTonalExp", "gTonalThresh", "gTonalRatio", "gTonalRange",
        "transMasterGain", "tonalMasterGain", "outputGain"
    };
    for (const char* id : globalIds) addId(id);

    const char* bandSuffixes[] = {
        "on", "type", "freq", "q", "slope", "tGain", "nGain",
        "stereo", "pan", "width", "stereoLink", "nStereo", "nPan", "nWidth",
        "dynOn", "dynMode", "dynRange", "dynCeiling", "dynThresh", "dynRatio", "dynAttack", "dynRelease",
        "dynRangeAuto", "dynThreshAuto", "dynRatioAuto", "dynAttAuto", "dynRelAuto",
        "dynTonalOn", "dynTonalMode", "dynTonalRange", "dynTonalCeiling", "dynTonalThresh", "dynTonalRatio", "dynTonalAttack", "dynTonalRelease",
        "dynTonalRangeAuto", "dynTonalThreshAuto", "dynTonalRatioAuto", "dynTonalAttAuto", "dynTonalRelAuto",
        "scScope", "scSource"
    };
    for (int i = 0; i < fidiu::kNumBands; ++i) {
        const auto prefix = "b" + juce::String(i + 1) + "_";
        for (const char* suf : bandSuffixes) addId(prefix + suf);
    }
}

void FidiuSplitEQAudioProcessor::initCachedParams() {
    cachedGlobal.sourceType         = apvts.getRawParameterValue("sourceType");
    cachedGlobal.separation         = apvts.getRawParameterValue("separation");
    cachedGlobal.transientDecay     = apvts.getRawParameterValue("transientDecay");
    cachedGlobal.sensitivity        = apvts.getRawParameterValue("sensitivity");
    cachedGlobal.hfAnalogMatched    = apvts.getRawParameterValue("hfAnalogMatched");
    cachedGlobal.phaseMode          = apvts.getRawParameterValue("phaseMode");
    cachedGlobal.globalDynPost      = apvts.getRawParameterValue("globalDynPost");
    cachedGlobal.gTransOn           = apvts.getRawParameterValue("gTransOn");
    cachedGlobal.gTransExp          = apvts.getRawParameterValue("gTransExp");
    cachedGlobal.gTransThresh       = apvts.getRawParameterValue("gTransThresh");
    cachedGlobal.gTransRatio        = apvts.getRawParameterValue("gTransRatio");
    cachedGlobal.gTransRange        = apvts.getRawParameterValue("gTransRange");
    cachedGlobal.gTonalOn           = apvts.getRawParameterValue("gTonalOn");
    cachedGlobal.gTonalExp          = apvts.getRawParameterValue("gTonalExp");
    cachedGlobal.gTonalThresh       = apvts.getRawParameterValue("gTonalThresh");
    cachedGlobal.gTonalRatio        = apvts.getRawParameterValue("gTonalRatio");
    cachedGlobal.gTonalRange        = apvts.getRawParameterValue("gTonalRange");
    cachedGlobal.auditionMode       = apvts.getRawParameterValue("auditionMode");
    cachedGlobal.transMasterGain    = apvts.getRawParameterValue("transMasterGain");
    cachedGlobal.tonalMasterGain    = apvts.getRawParameterValue("tonalMasterGain");
    cachedGlobal.outputGain         = apvts.getRawParameterValue("outputGain");
    cachedGlobal.deltaListen        = apvts.getRawParameterValue("deltaListen");
    cachedGlobal.trackingLevelMatch = apvts.getRawParameterValue("trackingLevelMatch");

    for (size_t i = 0; i < fidiu::kNumBandsZ; ++i) {
        const auto p = "b" + juce::String(static_cast<int>(i) + 1) + "_";
        auto& b = cachedBands[i];
        b.on                 = apvts.getRawParameterValue(p + "on");
        b.solo               = apvts.getRawParameterValue(p + "solo");
        b.soloTrans          = apvts.getRawParameterValue(p + "soloTrans");
        b.soloTonal          = apvts.getRawParameterValue(p + "soloTonal");
        b.type               = apvts.getRawParameterValue(p + "type");
        b.freq               = apvts.getRawParameterValue(p + "freq");
        b.q                  = apvts.getRawParameterValue(p + "q");
        b.slope              = apvts.getRawParameterValue(p + "slope");
        b.tGain              = apvts.getRawParameterValue(p + "tGain");
        b.nGain              = apvts.getRawParameterValue(p + "nGain");
        b.stereo             = apvts.getRawParameterValue(p + "stereo");
        b.pan                = apvts.getRawParameterValue(p + "pan");
        b.width              = apvts.getRawParameterValue(p + "width");
        b.stereoLink         = apvts.getRawParameterValue(p + "stereoLink");
        b.nStereo            = apvts.getRawParameterValue(p + "nStereo");
        b.nPan               = apvts.getRawParameterValue(p + "nPan");
        b.nWidth             = apvts.getRawParameterValue(p + "nWidth");
        b.dynOn              = apvts.getRawParameterValue(p + "dynOn");
        b.dynMode            = apvts.getRawParameterValue(p + "dynMode");
        b.dynRange           = apvts.getRawParameterValue(p + "dynRange");
        b.dynRangeAuto       = apvts.getRawParameterValue(p + "dynRangeAuto");
        b.dynCeiling         = apvts.getRawParameterValue(p + "dynCeiling");
        b.dynThresh          = apvts.getRawParameterValue(p + "dynThresh");
        b.dynThreshAuto      = apvts.getRawParameterValue(p + "dynThreshAuto");
        b.dynRatio           = apvts.getRawParameterValue(p + "dynRatio");
        b.dynRatioAuto       = apvts.getRawParameterValue(p + "dynRatioAuto");
        b.dynAttack          = apvts.getRawParameterValue(p + "dynAttack");
        b.dynAttAuto         = apvts.getRawParameterValue(p + "dynAttAuto");
        b.dynRelease         = apvts.getRawParameterValue(p + "dynRelease");
        b.dynRelAuto         = apvts.getRawParameterValue(p + "dynRelAuto");
        b.dynTonalOn         = apvts.getRawParameterValue(p + "dynTonalOn");
        b.dynTonalMode       = apvts.getRawParameterValue(p + "dynTonalMode");
        b.dynTonalRange      = apvts.getRawParameterValue(p + "dynTonalRange");
        b.dynTonalRangeAuto  = apvts.getRawParameterValue(p + "dynTonalRangeAuto");
        b.dynTonalCeiling    = apvts.getRawParameterValue(p + "dynTonalCeiling");
        b.dynTonalThresh     = apvts.getRawParameterValue(p + "dynTonalThresh");
        b.dynTonalThreshAuto = apvts.getRawParameterValue(p + "dynTonalThreshAuto");
        b.dynTonalRatio      = apvts.getRawParameterValue(p + "dynTonalRatio");
        b.dynTonalRatioAuto  = apvts.getRawParameterValue(p + "dynTonalRatioAuto");
        b.dynTonalAttack     = apvts.getRawParameterValue(p + "dynTonalAttack");
        b.dynTonalAttAuto    = apvts.getRawParameterValue(p + "dynTonalAttAuto");
        b.dynTonalRelease    = apvts.getRawParameterValue(p + "dynTonalRelease");
        b.dynTonalRelAuto    = apvts.getRawParameterValue(p + "dynTonalRelAuto");
        b.scScope            = apvts.getRawParameterValue(p + "scScope");
        b.scSource           = apvts.getRawParameterValue(p + "scSource");
    }
}

uint64_t FidiuSplitEQAudioProcessor::computePresetParamsHash() const noexcept {
    // 64-bit FNV-1a over quantized parameter values (0.001 precision prevents XML float-roundtrip false positives)
    uint64_t h = 14695981039346656037ULL;
    for (auto* ptr : trackedPresetParams) {
        const float v = ptr ? ptr->load(std::memory_order_relaxed) : 0.0f;
        const int64_t q = static_cast<int64_t>(std::llround(static_cast<double>(v) * 1000.0));
        uint64_t u = static_cast<uint64_t>(q);
        for (int b = 0; b < 8; ++b) {
            h ^= (u & 0xFFULL);
            h *= 1099511628211ULL;
            u >>= 8;
        }
    }
    return h;
}

void FidiuSplitEQAudioProcessor::capturePresetBaseline() noexcept {
    presetBaselineHash = computePresetParamsHash();
}

bool FidiuSplitEQAudioProcessor::isPresetModified() const noexcept {
    return computePresetParamsHash() != presetBaselineHash;
}

juce::String FidiuSplitEQAudioProcessor::getFormattedPresetDisplayName() const {
    return isPresetModified() ? ("*" + activePresetDisplayName) : activePresetDisplayName;
}

juce::File FidiuSplitEQAudioProcessor::getUserPresetsDir() {
    auto dir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("Fidiu Audio")
        .getChildFile("Fidiu Split EQ")
        .getChildFile("Presets");
    if (!dir.exists()) dir.createDirectory();
    return dir;
}

juce::File FidiuSplitEQAudioProcessor::getUserSettingsFile() {
    auto dir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("Fidiu Audio")
        .getChildFile("Fidiu Split EQ");
    if (!dir.exists()) dir.createDirectory();
    return dir.getChildFile("settings.xml");
}

void FidiuSplitEQAudioProcessor::loadUserPreferences() {
    const auto file = getUserSettingsFile();
    if (!file.existsAsFile()) return;
    std::unique_ptr<juce::XmlElement> xml(juce::XmlDocument::parse(file));
    if (!xml || !xml->hasTagName("FidiuSplitEQSettings")) return;

    if (xml->hasAttribute("uiScale")) {
        const float sc = static_cast<float>(xml->getDoubleAttribute("uiScale", 1.0));
        uiScale.store(juce::jlimit(0.50f, 2.00f, sc), std::memory_order_relaxed);
    }
    if (xml->hasAttribute("editorWidth") && xml->hasAttribute("editorHeight")) {
        const int w = xml->getIntAttribute("editorWidth", 0);
        const int h = xml->getIntAttribute("editorHeight", 0);
        if (w >= 720 && w <= 2880 && h >= 410 && h <= 1640) {
            savedEditorWidth.store(w, std::memory_order_relaxed);
            savedEditorHeight.store(h, std::memory_order_relaxed);
        }
    }
    if (xml->hasAttribute("uiTheme")) {
        uiTheme.store(fidiu::ui::sanitizeThemeIndex(xml->getIntAttribute("uiTheme", fidiu::ui::kDefaultThemeIndex)), std::memory_order_relaxed);
    }
    if (xml->hasAttribute("displayRangePreset")) {
        displayRangePreset.store(juce::jlimit(0, 5, xml->getIntAttribute("displayRangePreset", 1)), std::memory_order_relaxed);
    }
    if (xml->hasAttribute("displayRangeAuto")) {
        displayRangeAuto.store(xml->getIntAttribute("displayRangeAuto", 1) != 0, std::memory_order_relaxed);
    }
}

void FidiuSplitEQAudioProcessor::saveUserPreferences() const {
    const auto file = getUserSettingsFile();
    juce::XmlElement xml("FidiuSplitEQSettings");
    xml.setAttribute("uiScale", static_cast<double>(uiScale.load(std::memory_order_relaxed)));
    const int w = savedEditorWidth.load(std::memory_order_relaxed);
    const int h = savedEditorHeight.load(std::memory_order_relaxed);
    if (w >= 720 && w <= 2880 && h >= 410 && h <= 1640) {
        xml.setAttribute("editorWidth", w);
        xml.setAttribute("editorHeight", h);
    }
    xml.setAttribute("uiTheme", uiTheme.load(std::memory_order_relaxed));
    xml.setAttribute("displayRangePreset", displayRangePreset.load(std::memory_order_relaxed));
    xml.setAttribute("displayRangeAuto", displayRangeAuto.load(std::memory_order_relaxed) ? 1 : 0);
    xml.writeTo(file);
}

juce::Array<juce::File> FidiuSplitEQAudioProcessor::getUserPresetFiles() const {
    auto dir = getUserPresetsDir();
    auto files = dir.findChildFiles(juce::File::findFiles, false, "*.xml");
    files.sort();
    return files;
}

void FidiuSplitEQAudioProcessor::refreshUserPresetCount() {
    cachedUserPresetCount.store(getUserPresetFiles().size(), std::memory_order_relaxed);
}

bool FidiuSplitEQAudioProcessor::deleteUserPreset(const juce::File& f) {
    if (f.getFileExtension().toLowerCase() != ".xml" || f.getParentDirectory() != getUserPresetsDir() || !f.existsAsFile()) return false;
    const bool ok = f.deleteFile(); refreshUserPresetCount(); return ok;
}

bool FidiuSplitEQAudioProcessor::saveUserPreset(const juce::String& presetName) {
    const auto trimmed = presetName.trim();
    const auto safeName = juce::File::createLegalFileName(trimmed);
    if (safeName.isEmpty()) return false;
    auto target = getUserPresetsDir().getChildFile(safeName + ".xml");
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    if (!xml) return false;
    xml->setAttribute("presetName", trimmed);
    xml->setAttribute("dynSigned", 1); xml->setAttribute("qHalf", 1);
    if (xml->writeTo(target)) {
        activePresetDisplayName = trimmed;
        capturePresetBaseline();
        refreshUserPresetCount();
        updateHostDisplay(juce::AudioProcessor::ChangeDetails().withNonParameterStateChanged(true));
        return true;
    }
    return false;
}

bool FidiuSplitEQAudioProcessor::loadUserPreset(const juce::File& file) {
    if (!file.existsAsFile()) return false;
    std::unique_ptr<juce::XmlElement> xml(juce::XmlDocument::parse(file));
    if (xml && xml->hasTagName(apvts.state.getType())) {
        migrateDynSigned(*xml); migrateQHalf(*xml);
        apvts.replaceState(juce::ValueTree::fromXml(*xml));
        activePresetDisplayName = xml->getStringAttribute("presetName", file.getFileNameWithoutExtension());
        capturePresetBaseline();
        updateHostDisplay(juce::AudioProcessor::ChangeDetails().withNonParameterStateChanged(true));
        return true;
    }
    return false;
}

void FidiuSplitEQAudioProcessor::switchABSlot(int slotIndex) {
    if (slotIndex == activeSlot) return;
    if (activeSlot == 0) {
        slotStateA = apvts.copyState();
        slotPresetNameA = activePresetDisplayName;
        slotProgramIndexA = currentProgramIndex;
        slotBaselineHashA = presetBaselineHash;
        activeSlot = 1;
        if (slotStateB.isValid()) apvts.replaceState(slotStateB.createCopy());
        activePresetDisplayName = slotPresetNameB;
        currentProgramIndex = slotProgramIndexB;
        presetBaselineHash = slotBaselineHashB;
    } else {
        slotStateB = apvts.copyState();
        slotPresetNameB = activePresetDisplayName;
        slotProgramIndexB = currentProgramIndex;
        slotBaselineHashB = presetBaselineHash;
        activeSlot = 0;
        if (slotStateA.isValid()) apvts.replaceState(slotStateA.createCopy());
        activePresetDisplayName = slotPresetNameA;
        currentProgramIndex = slotProgramIndexA;
        presetBaselineHash = slotBaselineHashA;
    }
}

void FidiuSplitEQAudioProcessor::copyActiveSlotToOther() {
    if (activeSlot == 0) {
        slotStateA = apvts.copyState();
        slotStateB = slotStateA.createCopy();
        slotPresetNameA = activePresetDisplayName;
        slotPresetNameB = activePresetDisplayName;
        slotProgramIndexA = currentProgramIndex;
        slotProgramIndexB = currentProgramIndex;
        slotBaselineHashA = presetBaselineHash;
        slotBaselineHashB = presetBaselineHash;
    } else {
        slotStateB = apvts.copyState();
        slotStateA = slotStateB.createCopy();
        slotPresetNameB = activePresetDisplayName;
        slotPresetNameA = activePresetDisplayName;
        slotProgramIndexB = currentProgramIndex;
        slotProgramIndexA = currentProgramIndex;
        slotBaselineHashB = presetBaselineHash;
        slotBaselineHashA = presetBaselineHash;
    }
}

void FidiuSplitEQAudioProcessor::copyFftSamples(std::array<float, kFftSize>& outTransient,
                                                std::array<float, kFftSize>& outTonal) const noexcept {
    if (sharedAudioBuffer) {
        double ignoredSr = 48000.0;
        sharedAudioBuffer->copyOrdered(outTransient, outTonal, ignoredSr);
    } else {
        outTransient.fill(0.0f);
        outTonal.fill(0.0f);
    }
}

int FidiuSplitEQAudioProcessor::copyFftSamplesWithPos(std::array<float, kFftSize>& outTransient,
                                                      std::array<float, kFftSize>& outTonal) const noexcept {
    if (!sharedAudioBuffer) { outTransient.fill(0.0f); outTonal.fill(0.0f); return 0; }
    const auto& r = *sharedAudioBuffer;
    const int wp = r.ringWritePos.load(std::memory_order_acquire) & (kFftSize - 1);
    for (size_t i = 0; i < (size_t) kFftSize; ++i) {
        const size_t idx = ((size_t) wp + i) & (size_t) (kFftSize - 1);
        outTransient[i] = r.transientRing[idx];
        outTonal[i] = r.tonalRing[idx];
    }
    return wp;
}

bool FidiuSplitEQAudioProcessor::copyAnalyzerRings(float* pre, float* post, int n) const noexcept {
    if (pre == nullptr || post == nullptr || n <= 0) return false;
    n = std::clamp(n, 1, kAnaRing / 2);
    constexpr int mask = kAnaRing - 1;
    for (int attempt = 0; attempt < 3; ++attempt) {
        const int wp0 = anaWp.load(std::memory_order_acquire) & mask;
        for (int i = 0; i < n; ++i) {
            const size_t idx = (size_t) ((wp0 - n + i) & mask);
            pre[i] = anaRingPre[idx]; post[i] = anaRingPost[idx];
        }
        const int wp1 = anaWp.load(std::memory_order_acquire) & mask;
        // the writer may have advanced while copying; the copy stays intact as long as it moved by less than the unused half of the ring
        if (((wp1 - wp0) & mask) < kAnaRing - n) return true;
    }
    return true;
}

void FidiuSplitEQAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    // Block the audio thread out of processBlock() while buffers / DSP state are rebuilt (host re-routing can call prepareToPlay while a block is still running)
    isPrepared.store(false);
    for (int i = 0; i < 500 && inProcess.load() > 0; ++i) juce::Thread::sleep(1);   // bounded wait (max ~0.5 s)
    currentSampleRate = sampleRate > 8000.0 ? sampleRate : 48000.0;
    if (sharedAudioBuffer) {
        sharedAudioBuffer->sampleRate.store(currentSampleRate, std::memory_order_relaxed);
    }
    const int preallocSamples = std::max(8192, samplesPerBlock * 2);
    const int preallocChans = std::max(4, std::max(getTotalNumInputChannels(), getTotalNumOutputChannels()));
    scratchDoubleBuffer.setSize(preallocChans, preallocSamples, false, true, true);
    splitter.prepare(currentSampleRate);
    smartAnalyze.prepare(currentSampleRate);
    globalDynamics.prepare(currentSampleRate);
    for (auto& b : bands) b.prepare(currentSampleRate);
    bandKeyValid.fill(false);
    lpEngine.prepare(currentSampleRate, &bands);
    lpDryDelay.prepare(6, kLinearPhaseLatency); lpSoloDelay.prepare(4, kLinearPhaseLatency);
    phaseActive = juce::jlimit(0, 2, static_cast<int>(loadParam(cachedGlobal.phaseMode, 0.0f)));
    phaseFade = 1.0;
    for (auto& b : bands) b.setLinearPhase(phaseActive == 2);
    setLatencySamples(phaseActive == 2 ? kLinearPhaseLatency : 0);
    smoothBypassGain = 1.0;
    smoothBypassMix = fidiu::GlobalTrackingBypassBus::state().load(std::memory_order_relaxed) ? 1.0 : 0.0;
    smoothTransMasterLin = std::pow(10.0, static_cast<double>(loadParam(cachedGlobal.transMasterGain, 0.0f)) / 20.0);
    smoothTonalMasterLin = std::pow(10.0, static_cast<double>(loadParam(cachedGlobal.tonalMasterGain, 0.0f)) / 20.0);
    smoothOutLin = std::pow(10.0, static_cast<double>(loadParam(cachedGlobal.outputGain, 0.0f)) / 20.0);
    const int aud = static_cast<int>(loadParam(cachedGlobal.auditionMode, 0.0f));
    smoothAudTrans = (aud == 2) ? 0.0 : 1.0;
    smoothAudTonal = (aud == 1) ? 0.0 : 1.0;
    smoothDeltaMix = (loadParam(cachedGlobal.deltaListen, 0.0f) > 0.5f) ? 1.0 : 0.0;
    smoothSoloMix = 0.0;
    smoothBandSoloTransGain.fill(0.0);
    smoothBandSoloTonalGain.fill(0.0);
    isPrepared.store(true);   // everything above is allocated and initialised
}

void FidiuSplitEQAudioProcessor::handleAsyncUpdate() {
    const int m = juce::jlimit(0, 2, static_cast<int>(loadParam(cachedGlobal.phaseMode, 0.0f)));
    setLatencySamples(m == 2 ? kLinearPhaseLatency : 0);
}

bool FidiuSplitEQAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto mainOut = layouts.getMainOutputChannelSet();
    const auto mainIn  = layouts.getMainInputChannelSet();
    if (mainOut != juce::AudioChannelSet::stereo()) return false;
    if (mainIn != juce::AudioChannelSet::stereo() && mainIn != juce::AudioChannelSet::mono()) return false;

    if (layouts.inputBuses.size() > 1) {
        const auto scIn = layouts.inputBuses[1];
        if (!scIn.isDisabled() && scIn != juce::AudioChannelSet::stereo() && scIn != juce::AudioChannelSet::mono()) {
            return false;
        }
    }
    return true;
}

namespace {
// RAII marker for a running processBlock(). seq_cst on both sides (Dekker pattern with prepareToPlay): either prepare sees us and waits, or we see isPrepared == false and leave.
struct ProcessGuard {
    std::atomic<int>& counter; bool ok;
    ProcessGuard(const std::atomic<bool>& prepared, std::atomic<int>& c) noexcept : counter(c) { counter.fetch_add(1); ok = prepared.load(); }
    ~ProcessGuard() { counter.fetch_sub(1); }
};
}

void FidiuSplitEQAudioProcessor::processBlock(juce::AudioBuffer<double>& buffer, juce::MidiBuffer&) {
    juce::ScopedNoDenormals noDenormals;
    const ProcessGuard pg(isPrepared, inProcess);
    if (!pg.ok) return;   // not prepared / being re-prepared: buffer untouched (pass-through)

    const int totalBufCh = buffer.getNumChannels();
    const int numSamples = buffer.getNumSamples();
    if (totalBufCh <= 0 || numSamples <= 0) return;

    const auto* mainOutBusObj = getBus(false, 0);
    const auto* mainInBusObj  = getBus(true, 0);
    const int outCh = mainOutBusObj ? mainOutBusObj->getNumberOfChannels() : 0;
    const int inCh  = mainInBusObj  ? mainInBusObj->getNumberOfChannels()  : 0;
    if (outCh < 2 || inCh < 1) return;
    const bool prof = profOn.load(std::memory_order_relaxed);
    const juce::int64 profT0 = prof ? juce::Time::getHighResolutionTicks() : 0;
    juce::int64 profPt = profT0; double profAcc[6] = { 0, 0, 0, 0, 0, 0 };
    auto lap = [&](int k) { if (prof) { const auto t = juce::Time::getHighResolutionTicks(); profAcc[k] += (double) (t - profPt); profPt = t; } };

    const int inIdxL  = getChannelIndexInProcessBlockBuffer(true, 0, 0);
    const int inIdxR  = (inCh >= 2) ? getChannelIndexInProcessBlockBuffer(true, 0, 1) : inIdxL;
    const int outIdxL = getChannelIndexInProcessBlockBuffer(false, 0, 0);
    const int outIdxR = getChannelIndexInProcessBlockBuffer(false, 0, 1);
    if (inIdxL < 0 || inIdxL >= totalBufCh || inIdxR < 0 || inIdxR >= totalBufCh
        || outIdxL < 0 || outIdxL >= totalBufCh || outIdxR < 0 || outIdxR >= totalBufCh) {
        return;
    }
    // never write through a null channel pointer (host routing changes / empty buffers)
    if (buffer.getReadPointer(inIdxL) == nullptr || buffer.getReadPointer(inIdxR) == nullptr
        || buffer.getWritePointer(outIdxL) == nullptr || buffer.getWritePointer(outIdxR) == nullptr) return;

    // Safely resolve optional external sidechain bus (bus 1) for mono or stereo DAW routing
    bool hasSC = false;
    const double* scL = nullptr;
    const double* scR = nullptr;
    if (getBusCount(true) > 1) {
        if (const auto* scBusObj = getBus(true, 1); scBusObj != nullptr && scBusObj->isEnabled()) {
            const int scBusCh = scBusObj->getNumberOfChannels();
            if (scBusCh >= 1) {
                const int scIdx0 = getChannelIndexInProcessBlockBuffer(true, 1, 0);
                if (scIdx0 >= 0 && scIdx0 < totalBufCh) {
                    const int scIdx1 = (scBusCh >= 2) ? getChannelIndexInProcessBlockBuffer(true, 1, 1) : scIdx0;
                    const int safeScR = (scIdx1 >= 0 && scIdx1 < totalBufCh) ? scIdx1 : scIdx0;
                    scL = buffer.getReadPointer(scIdx0);
                    scR = buffer.getReadPointer(safeScR);
                    hasSC = (scL != nullptr && scR != nullptr);
                }
            }
        }
    }
    externalSidechainBusEnabled.store(hasSC, std::memory_order_relaxed);

    const bool trackingBypassed = fidiu::GlobalTrackingBypassBus::state().load(std::memory_order_relaxed);
    const double srSafe = getSampleRateSafe();
    const double ctrlRamp = 1.0 - std::exp(-1.0 / std::max(1.0, 0.008 * srSafe)); // 8 ms click-free smoothing
    const bool levelMatchOn = loadParam(cachedGlobal.trackingLevelMatch, 1.0f) > 0.5f;
    const double targetBypassGain = levelMatchOn ? levelMatchGainLin : 1.0;

    auto* ringBuf = sharedAudioBuffer.get();

    // Pure 0.0 ms zero-latency bypass fast-path once crossfade has fully settled into bypass
    const int phaseTarget = juce::jlimit(0, 2, static_cast<int>(loadParam(cachedGlobal.phaseMode, 0.0f)));
    const double phaseStep = 1.0 / std::max(16.0, 0.010 * srSafe);   // 10 ms mode-switch fade
    if (trackingBypassed && smoothBypassMix >= 0.9999 && phaseActive == phaseTarget && phaseActive != 2) {
        smoothBypassMix = 1.0;

        const auto* rL = buffer.getReadPointer(inIdxL);
        const auto* rR = buffer.getReadPointer(inIdxR);
        auto* wL = buffer.getWritePointer(outIdxL);
        auto* wR = buffer.getWritePointer(outIdxR);
        double pkInL = 0.0, pkInR = 0.0, pkOutL = 0.0, pkOutR = 0.0;
        int awpB = anaWp.load(std::memory_order_relaxed) & (kAnaRing - 1);
        int wpBypass = ringBuf ? (ringBuf->ringWritePos.load(std::memory_order_relaxed) & (kFftSize - 1)) : 0;
        for (int n = 0; n < numSamples; ++n) {
            smoothBypassGain += (targetBypassGain - smoothBypassGain) * ctrlRamp;
            const double inL = std::isfinite(rL[n]) ? rL[n] : 0.0;
            const double inR = std::isfinite(rR[n]) ? rR[n] : 0.0;
            pkInL = std::max(pkInL, std::abs(inL));
            pkInR = std::max(pkInR, std::abs(inR));

            const double outL = inL * smoothBypassGain;
            const double outR = inR * smoothBypassGain;
            wL[n] = outL;
            wR[n] = outR;
            pkOutL = std::max(pkOutL, std::abs(outL));
            pkOutR = std::max(pkOutR, std::abs(outR));

            anaRingPre[(size_t) awpB] = (float) (0.5 * (inL + inR)); anaRingPost[(size_t) awpB] = (float) (0.5 * (outL + outR)); awpB = (awpB + 1) & (kAnaRing - 1);
            if (ringBuf) {
                const float mono = static_cast<float>(0.5 * (outL + outR));
                ringBuf->transientRing[static_cast<size_t>(wpBypass)] = mono * 0.5f;
                ringBuf->tonalRing[static_cast<size_t>(wpBypass)] = mono * 0.5f;
                wpBypass = (wpBypass + 1) & (kFftSize - 1);
            }
        }
        anaWp.store(awpB, std::memory_order_release);
        if (ringBuf) ringBuf->ringWritePos.store(wpBypass, std::memory_order_release);
        meterInL.store(static_cast<float>(pkInL), std::memory_order_relaxed);
        meterInR.store(static_cast<float>(pkInR), std::memory_order_relaxed);
        meterOutL.store(static_cast<float>(pkOutL), std::memory_order_relaxed);
        meterOutR.store(static_cast<float>(pkOutR), std::memory_order_relaxed);
        globalTransGrDb.store(0.0f, std::memory_order_relaxed);
        globalTonalGrDb.store(0.0f, std::memory_order_relaxed);
        for (auto& g : bandGainReductionDb) g.store(0.0f, std::memory_order_relaxed);
        for (auto& g : bandTransGrDb) g.store(0.0f, std::memory_order_relaxed);
        for (auto& g : bandTonalGrDb) g.store(0.0f, std::memory_order_relaxed);
        return;
    }

    const auto srcIdx = static_cast<fidiu::SourceType>(juce::jlimit(0, 13, static_cast<int>(loadParam(cachedGlobal.sourceType, 0.0f))));
    splitter.setParameters(
        srcIdx,
        loadParam(cachedGlobal.separation, 50.0f),
        loadParam(cachedGlobal.transientDecay, 45.0f),
        loadParam(cachedGlobal.sensitivity, 0.0f)
    );

    const bool analogHF = loadParam(cachedGlobal.hfAnalogMatched, 1.0f) > 0.5f;   // Cramping-Free HF parameter (default on): now also in Zero Latency
    const bool globalPost = loadParam(cachedGlobal.globalDynPost, 1.0f) > 0.5f;
    const int audition = juce::jlimit(0, 2, static_cast<int>(loadParam(cachedGlobal.auditionMode, 0.0f)));
    const double transMasterDb = static_cast<double>(loadParam(cachedGlobal.transMasterGain, 0.0f));
    const double tonalMasterDb = static_cast<double>(loadParam(cachedGlobal.tonalMasterGain, 0.0f));
    const double outGainDb     = static_cast<double>(loadParam(cachedGlobal.outputGain, 0.0f));
    const double transMasterLin = std::pow(10.0, transMasterDb / 20.0);
    const double tonalMasterLin = std::pow(10.0, tonalMasterDb / 20.0);
    const double outLin = std::pow(10.0, outGainDb / 20.0);

    bool anySolo = false;
    std::array<bool, fidiu::kNumBands> soloTransFlags{};
    std::array<bool, fidiu::kNumBands> soloTonalFlags{};
    for (size_t i = 0; i < fidiu::kNumBandsZ; ++i) {
        const auto& cb = cachedBands[i];
        const bool legacySolo = loadParam(cb.solo, 0.0f) > 0.5f;
        const bool st = (loadParam(cb.soloTrans, 0.0f) > 0.5f) || legacySolo;
        const bool sn = (loadParam(cb.soloTonal, 0.0f) > 0.5f) || legacySolo;
        soloTransFlags[i] = st;
        soloTonalFlags[i] = sn;
        if (st || sn) anySolo = true;
    }

    bool allBandsFlat = true;
    for (size_t i = 0; i < fidiu::kNumBandsZ; ++i) {
        const auto& cb = cachedBands[i];
        fidiu::BandSpec s = defaultBandSpec(i);
        const bool isBandSolo = soloTransFlags[i] || soloTonalFlags[i];
        s.enabled = (loadParam(cb.on, 0.0f) > 0.5f || isBandSolo) && (!anySolo || isBandSolo);
        s.type = static_cast<fidiu::FilterType>(juce::jlimit(0, 5, static_cast<int>(loadParam(cb.type, 0.0f))));
        s.freqHz = loadParam(cb.freq, static_cast<float>(s.freqHz));
        s.q = loadParam(cb.q, static_cast<float>(s.q));
        // reference style cut Q: the knob value 1.00 is Q_filter = 0.7071 (flat Butterworth for cuts), so Q > 1 adds a resonance bump and
        // Q < 1 rounds the corner. The plot applies the very same mapping (eq::magDb).
        s.q = std::clamp(s.q * 0.70710678, 0.02, 40.0);   // all filter types (Bell, shelves, Notch too)
        s.slopeIndex = juce::jlimit(0, 8, static_cast<int>(loadParam(cb.slope, 1.0f)));
        s.transientGainDb = loadParam(cb.tGain, 0.0f);
        s.tonalGainDb = loadParam(cb.nGain, 0.0f);
        s.stereoMode = static_cast<fidiu::StereoMode>(juce::jlimit(0, 5, static_cast<int>(loadParam(cb.stereo, 0.0f))));
        s.pan = loadParam(cb.pan, 0.0f);
        s.width = loadParam(cb.width, 100.0f);
        const bool stereoLinked = loadParam(cb.stereoLink, 1.0f) > 0.5f;
        s.separateTonalStereo = !stereoLinked;
        s.tonalStereoMode = stereoLinked
            ? s.stereoMode
            : static_cast<fidiu::StereoMode>(juce::jlimit(0, 5, static_cast<int>(loadParam(cb.nStereo, 0.0f))));
        s.tonalPan = stereoLinked ? s.pan : static_cast<double>(loadParam(cb.nPan, 0.0f));
        s.tonalWidth = stereoLinked ? s.width : static_cast<double>(loadParam(cb.nWidth, 100.0f));

        // Independent Transient Dynamics channel
        fidiu::BandDynParams transDyn;
        transDyn.enabled = loadParam(cb.dynOn, 0.0f) > 0.5f;
        transDyn.mode = static_cast<fidiu::DynamicsMode>(juce::jlimit(0, 1, static_cast<int>(loadParam(cb.dynMode, 0.0f))));
        const bool tRangeAuto  = loadParam(cb.dynRangeAuto, 0.0f) > 0.5f;
        const bool tThreshAuto = loadParam(cb.dynThreshAuto, 0.0f) > 0.5f;
        const bool tRatioAuto  = loadParam(cb.dynRatioAuto, 0.0f) > 0.5f;
        const bool tAttAuto    = loadParam(cb.dynAttAuto, 1.0f) > 0.5f;
        const bool tRelAuto    = loadParam(cb.dynRelAuto, 1.0f) > 0.5f;
        transDyn.rangeDb     = tRangeAuto  ? -6.0  : static_cast<double>(loadParam(cb.dynRange, -6.0f));
        transDyn.ceilingDb   = 30.0;
        transDyn.threshAuto = tThreshAuto;
        transDyn.thresholdDb = static_cast<double>(loadParam(cb.dynThresh, -18.0f));
        transDyn.ratio       = tRatioAuto  ? 3.0   : static_cast<double>(loadParam(cb.dynRatio, 3.0f));
        transDyn.attackMs    = tAttAuto    ? std::clamp(1400.0 / std::max(60.0, s.freqHz), 1.0, 20.0)
                                           : static_cast<double>(loadParam(cb.dynAttack, 12.0f));
        transDyn.releaseMs   = tRelAuto    ? std::clamp(11000.0 / std::max(60.0, s.freqHz), 35.0, 220.0)
                                           : static_cast<double>(loadParam(cb.dynRelease, 110.0f));

        // Independent Tonal Dynamics channel
        fidiu::BandDynParams tonalDyn;
        tonalDyn.enabled = loadParam(cb.dynTonalOn, 0.0f) > 0.5f;
        tonalDyn.mode = static_cast<fidiu::DynamicsMode>(juce::jlimit(0, 1, static_cast<int>(loadParam(cb.dynTonalMode, 0.0f))));
        const bool nRangeAuto  = loadParam(cb.dynTonalRangeAuto, 0.0f) > 0.5f;
        const bool nThreshAuto = loadParam(cb.dynTonalThreshAuto, 0.0f) > 0.5f;
        const bool nRatioAuto  = loadParam(cb.dynTonalRatioAuto, 0.0f) > 0.5f;
        const bool nAttAuto    = loadParam(cb.dynTonalAttAuto, 1.0f) > 0.5f;
        const bool nRelAuto    = loadParam(cb.dynTonalRelAuto, 1.0f) > 0.5f;
        tonalDyn.rangeDb     = nRangeAuto  ? -6.0  : static_cast<double>(loadParam(cb.dynTonalRange, -6.0f));
        tonalDyn.ceilingDb   = 30.0;
        tonalDyn.threshAuto = nThreshAuto;
        tonalDyn.thresholdDb = static_cast<double>(loadParam(cb.dynTonalThresh, -18.0f));
        tonalDyn.ratio       = nRatioAuto  ? 3.0   : static_cast<double>(loadParam(cb.dynTonalRatio, 3.0f));
        tonalDyn.attackMs    = nAttAuto    ? std::clamp(2600.0 / std::max(60.0, s.freqHz), 4.0, 45.0)
                                           : static_cast<double>(loadParam(cb.dynTonalAttack, 22.0f));
        tonalDyn.releaseMs   = nRelAuto    ? std::clamp(18000.0 / std::max(60.0, s.freqHz), 70.0, 340.0)
                                           : static_cast<double>(loadParam(cb.dynTonalRelease, 180.0f));

        s.dynEnabled = transDyn.enabled || tonalDyn.enabled;
        if (s.enabled) {
            const bool isCutFilter = (s.type == fidiu::FilterType::LowCut || s.type == fidiu::FilterType::HighCut || s.type == fidiu::FilterType::Notch);
            if (isCutFilter || s.dynEnabled || std::abs(s.transientGainDb) > 0.02 || std::abs(s.tonalGainDb) > 0.02) {
                allBandsFlat = false;
            }
        }
        const auto scScope = static_cast<fidiu::SidechainScope>(juce::jlimit(0, 1, static_cast<int>(loadParam(cb.scScope, 1.0f))));
        const auto scSource = static_cast<fidiu::SidechainSource>(juce::jlimit(0, 2, static_cast<int>(loadParam(cb.scSource, 1.0f))));

        {
            auto D = [](auto v) { return static_cast<double>(v); };
            const std::array<double, 40> key = {
                D(s.id), D(s.enabled), D(s.type), s.freqHz, s.q, s.transientGainDb, s.tonalGainDb, D(s.stereoMode), s.pan, s.width, D(s.dynEnabled),
                s.thresholdDb, s.ratio, s.rangeDb, D(s.slopeIndex), D(s.separateTonalStereo), D(s.tonalStereoMode), s.tonalPan, s.tonalWidth,
                D(transDyn.enabled), D(transDyn.mode), transDyn.rangeDb, transDyn.ceilingDb, transDyn.thresholdDb, D(transDyn.threshAuto), transDyn.ratio, transDyn.attackMs, transDyn.releaseMs,
                D(tonalDyn.enabled), D(tonalDyn.mode), tonalDyn.rangeDb, tonalDyn.ceilingDb, tonalDyn.thresholdDb, D(tonalDyn.threshAuto), tonalDyn.ratio, tonalDyn.attackMs, tonalDyn.releaseMs,
                D(analogHF), D(scScope), D(scSource) };
            if (!bandKeyValid[i] || key != lastBandKey[i]) {
                bands[i].configure(s, analogHF, transDyn, tonalDyn, scScope, scSource);
                lastBandKey[i] = key; bandKeyValid[i] = true;
            }
        }
    }

    fidiu::GlobalDynChannel gTrans{
        loadParam(cachedGlobal.gTransOn, 0.0f) > 0.5f,
        loadParam(cachedGlobal.gTransExp, 0.0f) > 0.5f,
        static_cast<double>(loadParam(cachedGlobal.gTransThresh, -14.0f)),
        static_cast<double>(loadParam(cachedGlobal.gTransRatio, 2.6f)),
        static_cast<double>(loadParam(cachedGlobal.gTransRange, 6.0f)),
        6.0, 85.0
    };
    fidiu::GlobalDynChannel gTonal{
        loadParam(cachedGlobal.gTonalOn, 0.0f) > 0.5f,
        loadParam(cachedGlobal.gTonalExp, 0.0f) > 0.5f,
        static_cast<double>(loadParam(cachedGlobal.gTonalThresh, -18.0f)),
        static_cast<double>(loadParam(cachedGlobal.gTonalRatio, 2.0f)),
        static_cast<double>(loadParam(cachedGlobal.gTonalRange, 4.5f)),
        28.0, 240.0
    };

    const bool isProcessingFlat = allBandsFlat && !anySolo && !gTrans.enabled && !gTonal.enabled
        && audition == 0
        && std::abs(transMasterDb) < 0.02
        && std::abs(tonalMasterDb) < 0.02
        && std::abs(outGainDb) < 0.02;

    const auto* inPtrL = buffer.getReadPointer(inIdxL);
    const auto* inPtrR = buffer.getReadPointer(inIdxR);
    auto* chL = buffer.getWritePointer(outIdxL);
    auto* chR = buffer.getWritePointer(outIdxR);

    double peakInL = 0.0, peakInR = 0.0, peakOutL = 0.0, peakOutR = 0.0;
    double sumInSq = 0.0, sumOutSq = 0.0;
    int wp = ringBuf ? (ringBuf->ringWritePos.load(std::memory_order_relaxed) & (kFftSize - 1)) : 0;
    int awp = anaWp.load(std::memory_order_relaxed) & (kAnaRing - 1);
    const double targetSoloMix = anySolo ? 1.0 : 0.0;
    const double targetBypassMix = trackingBypassed ? 1.0 : 0.0;
    // While Band Solo is active, keep both Transient & Tonal output paths open so soloing T, N, or T+N
    // always hears the isolated stream(s) cleanly regardless of Output Audition mode.
    const double targetAudTrans = (anySolo || audition != 2) ? 1.0 : 0.0;
    const double targetAudTonal = (anySolo || audition != 1) ? 1.0 : 0.0;
    const bool deltaOn = loadParam(cachedGlobal.deltaListen, 0.0f) > 0.5f;
    const double targetDeltaMix = deltaOn ? 1.0 : 0.0;

    // Transparent safety guard strictly linear up to +18 dBFS (8.0); soft-saturates only runaway spikes
    auto protectSample = [](double x) noexcept -> double {
        if (!std::isfinite(x)) return 0.0;
        const double ax = std::abs(x);
        if (ax <= 8.0) return x;
        const double excess = (ax - 8.0) / 8.0;
        const double soft = 8.0 + 8.0 * std::tanh(excess);
        return (x >= 0.0) ? soft : -soft;
    };

    lap(5);   // end of the per-block setup (parameter reads, band configure, solo flags, ...)
    std::array<fidiu::DynamicSplitBand64*, fidiu::kNumBands> activeBands{}; size_t numActiveBands = 0;   // fully faded-out bands (nothing to decay) are not visited per sample
    for (auto& b : bands) if (!b.isIdle()) activeBands[numActiveBands++] = &b;
    for (int n = 0; n < numSamples; ++n) {
        const double inL = std::isfinite(inPtrL[n]) ? inPtrL[n] : 0.0;
        const double inR = std::isfinite(inPtrR[n]) ? inPtrR[n] : 0.0;
        peakInL = std::max(peakInL, std::abs(inL));
        peakInR = std::max(peakInR, std::abs(inR));
        sumInSq += 0.5 * (inL * inL + inR * inR);

        // Stereo-linked, ripple-free 64-bit structural split (dryTL + dryNL == inL bit-for-bit)
        double tL = 0.0, nL = 0.0, tR = 0.0, nR = 0.0;
        splitter.processStereo(inL, inR, tL, tR, nL, nR);
        const double dryTL = tL, dryTR = tR, dryNL = nL, dryNR = nR;
        smartAnalyze.processSample(dryTL, dryTR, dryNL, dryNR);
        lap(0);

        // Processing-mode switch: 10 ms fade out -> swap engine state -> fade in
        if (phaseTarget != phaseActive) {
            phaseFade -= phaseStep;
            if (phaseFade <= 0.0) {
                phaseFade = 0.0; phaseActive = phaseTarget; lpEngine.reset(); lpDryDelay.reset(); lpSoloDelay.reset();
                for (auto& b : bands) b.setLinearPhase(phaseActive == 2);
            }
        } else if (phaseFade < 1.0) phaseFade = std::min(1.0, phaseFade + phaseStep);
        const bool lpOn = (phaseActive == 2);
        // time-aligned references (Delta / Tracking Bypass) in Linear Phase mode
        double refTL = dryTL, refTR = dryTR, refNL = dryNL, refNR = dryNR, bypL = inL, bypR = inR;
        if (lpOn) { double d[6] = { dryTL, dryTR, dryNL, dryNR, inL, inR }; lpDryDelay.process(d); refTL = d[0]; refTR = d[1]; refNL = d[2]; refNR = d[3]; bypL = d[4]; bypR = d[5]; }

        if (!globalPost) globalDynamics.processStereo(tL, tR, nL, nR, gTrans, gTonal);
        lap(1);

        const double preTL = tL, preTR = tR, preNL = nL, preNR = nR;

        const double eL = (hasSC && std::isfinite(scL[n])) ? scL[n] : 0.0;
        const double eR = (hasSC && std::isfinite(scR[n])) ? scR[n] : 0.0;
        for (size_t ab = 0; ab < numActiveBands; ++ab) activeBands[ab]->processStereo(tL, tR, nL, nR, eL, eR);
        lap(2);
        double sTapTL = tL, sTapTR = tR, sTapNL = nL, sTapNR = nR;   // un-delayed post-band tap for Band Solo
        if (lpOn) lpEngine.process(tL, tR, nL, nR);
        lap(3);

        if (globalPost) globalDynamics.processStereo(tL, tR, nL, nR, gTrans, gTonal);
        lap(1);

        if (!lpOn) { sTapTL = tL; sTapTR = tR; sTapNL = nL; sTapNR = nR; }
        // True frequency-isolated Band Solo audition with independent Transient & Tonal stream routing
        smoothSoloMix += (targetSoloMix - smoothSoloMix) * ctrlRamp;
        if (anySolo || smoothSoloMix > 1.0e-5) {
            double sumSoloTL = 0.0, sumSoloTR = 0.0, sumSoloNL = 0.0, sumSoloNR = 0.0;
            for (size_t bi = 0; bi < fidiu::kNumBandsZ; ++bi) {
                const double targetT = soloTransFlags[bi] ? 1.0 : 0.0;
                const double targetN = soloTonalFlags[bi] ? 1.0 : 0.0;
                smoothBandSoloTransGain[bi] += (targetT - smoothBandSoloTransGain[bi]) * ctrlRamp;
                smoothBandSoloTonalGain[bi] += (targetN - smoothBandSoloTonalGain[bi]) * ctrlRamp;

                const double bgT = smoothBandSoloTransGain[bi];
                const double bgN = smoothBandSoloTonalGain[bi];
                if (soloTransFlags[bi] || soloTonalFlags[bi] || bgT > 1.0e-5 || bgN > 1.0e-5) {
                    const bool usePre = bands[bi].soloUsesPreEqTap();
                    double sTL = 0.0, sTR = 0.0, sNL = 0.0, sNR = 0.0;
                    bands[bi].extractSoloSignal(
                        usePre ? preTL : sTapTL, usePre ? preTR : sTapTR,
                        usePre ? preNL : sTapNL, usePre ? preNR : sTapNR,
                        sTL, sTR, sNL, sNR);
                    sumSoloTL += sTL * bgT;
                    sumSoloTR += sTR * bgT;
                    sumSoloNL += sNL * bgN;
                    sumSoloNR += sNR * bgN;
                }
            }
            if (lpOn) { double d[4] = { sumSoloTL, sumSoloTR, sumSoloNL, sumSoloNR }; lpSoloDelay.process(d); sumSoloTL = d[0]; sumSoloTR = d[1]; sumSoloNL = d[2]; sumSoloNR = d[3]; }
            const double dryMix = 1.0 - smoothSoloMix;
            tL = tL * dryMix + sumSoloTL * smoothSoloMix;
            tR = tR * dryMix + sumSoloTR * smoothSoloMix;
            nL = nL * dryMix + sumSoloNL * smoothSoloMix;
            nR = nR * dryMix + sumSoloNR * smoothSoloMix;
        } else {
            smoothSoloMix = 0.0;
            smoothBandSoloTransGain.fill(0.0);
            smoothBandSoloTonalGain.fill(0.0);
            if (lpOn) { double d[4] = { 0.0, 0.0, 0.0, 0.0 }; lpSoloDelay.process(d); }
        }

        // Click-free per-sample output, split master, audition & bypass crossfade smoothing
        smoothTransMasterLin += (transMasterLin - smoothTransMasterLin) * ctrlRamp;
        smoothTonalMasterLin += (tonalMasterLin - smoothTonalMasterLin) * ctrlRamp;
        smoothOutLin         += (outLin - smoothOutLin) * ctrlRamp;
        smoothAudTrans       += (targetAudTrans - smoothAudTrans) * ctrlRamp;
        smoothAudTonal       += (targetAudTonal - smoothAudTonal) * ctrlRamp;
        smoothDeltaMix       += (targetDeltaMix - smoothDeltaMix) * ctrlRamp;
        smoothBypassGain     += (targetBypassGain - smoothBypassGain) * ctrlRamp;
        smoothBypassMix      += (targetBypassMix - smoothBypassMix) * ctrlRamp;

        // Snap settled binary control smoothers to exact 0.0 / 1.0 for bit-exact -inf dBFS Delta nulling
        if (std::abs(targetAudTrans - smoothAudTrans) < 1.0e-6) smoothAudTrans = targetAudTrans;
        if (std::abs(targetAudTonal - smoothAudTonal) < 1.0e-6) smoothAudTonal = targetAudTonal;
        if (std::abs(targetDeltaMix - smoothDeltaMix) < 1.0e-6) smoothDeltaMix = targetDeltaMix;
        if (std::abs(transMasterLin - smoothTransMasterLin) < 1.0e-9) smoothTransMasterLin = transMasterLin;
        if (std::abs(tonalMasterLin - smoothTonalMasterLin) < 1.0e-9) smoothTonalMasterLin = tonalMasterLin;

        tL *= smoothTransMasterLin;
        tR *= smoothTransMasterLin;
        nL *= smoothTonalMasterLin;
        nR *= smoothTonalMasterLin;

        // Feed lock-free ref-counted FFT analyzer rings
        if (ringBuf) {
            ringBuf->transientRing[static_cast<size_t>(wp)] = static_cast<float>(0.5 * (tL + tR));
            ringBuf->tonalRing[static_cast<size_t>(wp)] = static_cast<float>(0.5 * (nL + nR));
            wp = (wp + 1) & (kFftSize - 1);
        }

        // Pre-output-gain processed mix and matching stream-aware dry reference
        // In Mix Split (1, 1): dryRef == dryT + dryN == in (bit-for-bit).
        // In Transient-only or Tonal-only audition: isolates the exact delta on that stream alone.
        const double rawProcL = tL * smoothAudTrans + nL * smoothAudTonal;
        const double rawProcR = tR * smoothAudTrans + nR * smoothAudTonal;
        const double dryRefL  = refTL * smoothAudTrans + refNL * smoothAudTonal;
        const double dryRefR  = refTR * smoothAudTrans + refNR * smoothAudTonal;

        // Gain-compensated phase-aligned Delta subtraction: apply smoothOutLin AFTER subtraction
        // so Output trim scales Delta monitoring volume without breaking -inf dBFS null cancellation.
        const double wetOrDeltaL = (rawProcL - dryRefL * smoothDeltaMix) * smoothOutLin;
        const double wetOrDeltaR = (rawProcR - dryRefR * smoothDeltaMix) * smoothOutLin;

        double outL = wetOrDeltaL;
        double outR = wetOrDeltaR;
        if (smoothBypassMix > 1.0e-6) {
            const double bpL = bypL * smoothBypassGain;
            const double bpR = bypR * smoothBypassGain;
            outL = wetOrDeltaL + (bpL - wetOrDeltaL) * smoothBypassMix;
            outR = wetOrDeltaR + (bpR - wetOrDeltaR) * smoothBypassMix;
        } else {
            smoothBypassMix = 0.0;
        }

        outL = protectSample(outL) * phaseFade;
        outR = protectSample(outR) * phaseFade;

        chL[n] = outL;
        chR[n] = outR;
        anaRingPre[(size_t) awp] = (float) (0.5 * (inL + inR)); anaRingPost[(size_t) awp] = (float) (0.5 * (outL + outR)); awp = (awp + 1) & (kAnaRing - 1);
        peakOutL = std::max(peakOutL, std::abs(outL));
        peakOutR = std::max(peakOutR, std::abs(outR));
        sumOutSq += 0.5 * (outL * outL + outR * outR);
        lap(4);
    }

    // Update continuous wet/dry RMS loudness ratio for zero-latency Tracking Bypass level matching
    const double blockInMs = sumInSq / static_cast<double>(std::max(1, numSamples));
    const double blockOutMs = sumOutSq / static_cast<double>(std::max(1, numSamples));
    if (isProcessingFlat) {
        // Smoothly return Level Match offset to 0.0 dB whenever all bands & master gains are flat (e.g. Default)
        levelMatchGainLin = levelMatchGainLin * 0.82 + 1.0 * 0.18;
        if (std::abs(levelMatchGainLin - 1.0) < 1.0e-4) levelMatchGainLin = 1.0;
        dryRmsSq = dryRmsSq * 0.85 + std::max(1e-6, blockInMs) * 0.15;
        wetRmsSq = dryRmsSq;
        float lmDb = static_cast<float>(20.0 * std::log10(std::max(1e-6, levelMatchGainLin)));
        if (std::abs(lmDb) < 0.05f) lmDb = 0.0f;
        levelMatchDb.store(lmDb, std::memory_order_relaxed);
    } else if (!anySolo && !deltaOn && !trackingBypassed && blockInMs > 1e-6) {
        dryRmsSq = dryRmsSq * 0.88 + blockInMs * 0.12;
        wetRmsSq = wetRmsSq * 0.88 + blockOutMs * 0.12;
        const double targetRatio = std::clamp(std::sqrt(wetRmsSq / std::max(1e-9, dryRmsSq)), 0.125, 8.0);
        levelMatchGainLin = levelMatchGainLin * 0.85 + targetRatio * 0.15;
        float lmDb = static_cast<float>(20.0 * std::log10(std::max(1e-6, levelMatchGainLin)));
        if (std::abs(lmDb) < 0.05f) lmDb = 0.0f;
        levelMatchDb.store(lmDb, std::memory_order_relaxed);
    }

    if (prof) {
        const double toUs = 1.0e6 / (double) juce::Time::getHighResolutionTicksPerSecond();
        const float a = 0.08f;   // smoothing over ~12 blocks
        auto put = [&](int k, double us) { const float o = profUs[(size_t) k].load(std::memory_order_relaxed); profUs[(size_t) k].store(o + a * ((float) us - o), std::memory_order_relaxed); };
        const double total = (double) (juce::Time::getHighResolutionTicks() - profT0) * toUs;
        put(0, total); for (int k = 0; k < 5; ++k) put(k + 1, profAcc[k] * toUs); put(7, profAcc[5] * toUs);
        const float pk = profUs[6].load(std::memory_order_relaxed);
        profUs[6].store(std::max((float) total, pk * 0.995f), std::memory_order_relaxed);   // peak, slow decay
        profBlock.store(numSamples, std::memory_order_relaxed);
    }
    anaWp.store(awp, std::memory_order_release);
    if (ringBuf) ringBuf->ringWritePos.store(wp, std::memory_order_release);
    meterInL.store(static_cast<float>(peakInL), std::memory_order_relaxed);
    meterInR.store(static_cast<float>(peakInR), std::memory_order_relaxed);
    meterOutL.store(static_cast<float>(peakOutL), std::memory_order_relaxed);
    meterOutR.store(static_cast<float>(peakOutR), std::memory_order_relaxed);
    globalTransGrDb.store(static_cast<float>(globalDynamics.getTransientDeltaDb()), std::memory_order_relaxed);
    globalTonalGrDb.store(static_cast<float>(globalDynamics.getTonalDeltaDb()), std::memory_order_relaxed);
    for (size_t i = 0; i < fidiu::kNumBandsZ; ++i) {
        bandTransGrDb[i].store(static_cast<float>(bands[i].getTransientGainDeltaDb()), std::memory_order_relaxed);
        bandTonalGrDb[i].store(static_cast<float>(bands[i].getTonalGainDeltaDb()), std::memory_order_relaxed);
        bandTransLvlDb[i].store(static_cast<float>(bands[i].getTransientEnvDb()), std::memory_order_relaxed);
        bandTonalLvlDb[i].store(static_cast<float>(bands[i].getTonalEnvDb()), std::memory_order_relaxed);
        bandGainReductionDb[i].store(static_cast<float>(bands[i].getGainDeltaDb()), std::memory_order_relaxed);
    }
}

void FidiuSplitEQAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals noDenormals;
    const ProcessGuard pg(isPrepared, inProcess);
    if (!pg.ok) return;
    const int numCh = buffer.getNumChannels();
    const int numSamples = buffer.getNumSamples();
    if (numCh <= 0 || numSamples <= 0) return;

    // Zero-allocation audio-thread buffer reuse (only grows if DAW unexpectedly exceeds preallocated size)
    if (scratchDoubleBuffer.getNumChannels() < numCh || scratchDoubleBuffer.getNumSamples() < numSamples) {
        scratchDoubleBuffer.setSize(std::max(numCh, scratchDoubleBuffer.getNumChannels()),
                                    std::max(numSamples, scratchDoubleBuffer.getNumSamples()),
                                    false, false, true);
    }

    // Create lightweight non-owning view of exact (numCh, numSamples) with ZERO heap allocation
    double* channelPtrs[16]{};
    const int safeCh = std::min(numCh, 16);
    for (int ch = 0; ch < safeCh; ++ch) {
        channelPtrs[ch] = scratchDoubleBuffer.getWritePointer(ch);
        const auto* src = buffer.getReadPointer(ch);
        auto* dst = channelPtrs[ch];
        if (dst == nullptr || src == nullptr) return;   // scratch could not grow / empty host channel: leave the buffer untouched
        for (int n = 0; n < numSamples; ++n) dst[n] = static_cast<double>(src[n]);
    }

    juce::AudioBuffer<double> doubleView(channelPtrs, safeCh, numSamples);
    processBlock(doubleView, midi);

    // Copy back ONLY main output bus channels (never clobbering host external sidechain bus channels)
    const auto* mainOutBusObj = getBus(false, 0);
    const int outBusCh = mainOutBusObj ? mainOutBusObj->getNumberOfChannels() : std::min(2, safeCh);
    for (int ch = 0; ch < outBusCh; ++ch) {
        const int outIdx = getChannelIndexInProcessBlockBuffer(false, 0, ch);
        if (outIdx >= 0 && outIdx < safeCh) {
            const auto* src = channelPtrs[outIdx];
            auto* dst = buffer.getWritePointer(outIdx);
            if (src == nullptr || dst == nullptr) continue;
            for (int n = 0; n < numSamples; ++n) dst[n] = static_cast<float>(src[n]);
        }
    }
}

void FidiuSplitEQAudioProcessor::getStateInformation(juce::MemoryBlock& destData) {
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    if (xml) {
        xml->setAttribute("dynSigned", 1); xml->setAttribute("qHalf", 1);
        xml->setAttribute("uiScale", static_cast<double>(uiScale.load(std::memory_order_relaxed)));
        const int w = savedEditorWidth.load(std::memory_order_relaxed);
        const int h = savedEditorHeight.load(std::memory_order_relaxed);
        if (w >= 720 && w <= 2880 && h >= 410 && h <= 1640) {
            xml->setAttribute("editorWidth", w);
            xml->setAttribute("editorHeight", h);
        }
        xml->setAttribute("uiTheme", uiTheme.load(std::memory_order_relaxed));
        xml->setAttribute("displayRangePreset", displayRangePreset.load(std::memory_order_relaxed));
        xml->setAttribute("displayRangeAuto", displayRangeAuto.load(std::memory_order_relaxed) ? 1 : 0);
        xml->setAttribute("displayRangeLatchedPreset", displayRangeLatchedPreset.load(std::memory_order_relaxed));
        xml->setAttribute("activePresetName", activePresetDisplayName);
        xml->setAttribute("currentProgramIndex", currentProgramIndex);
        xml->setAttribute("presetBaselineHash", uint64ToHex(presetBaselineHash));
        xml->setAttribute("presetModified", isPresetModified() ? 1 : 0);
        const auto savedPeer = getDesiredMaskingPeerName();
        if (savedPeer.isNotEmpty()) {
            xml->setAttribute("maskingPeerName", savedPeer);
        }
        copyXmlToBinary(*xml, destData);
    }
}

void FidiuSplitEQAudioProcessor::setStateInformation(const void* data, int sizeInBytes) {
    std::unique_ptr<juce::XmlElement> xmlState(getXmlFromBinary(data, sizeInBytes));
    if (xmlState && xmlState->hasTagName(apvts.state.getType())) {
        if (xmlState->hasAttribute("uiScale")) {
            const float restored = static_cast<float>(xmlState->getDoubleAttribute("uiScale", 1.0));
            uiScale.store(juce::jlimit(0.50f, 2.00f, restored), std::memory_order_relaxed);
        }
        if (xmlState->hasAttribute("editorWidth") && xmlState->hasAttribute("editorHeight")) {
            const int w = xmlState->getIntAttribute("editorWidth", 0);
            const int h = xmlState->getIntAttribute("editorHeight", 0);
            if (w >= 720 && w <= 2880 && h >= 410 && h <= 1640) {
                savedEditorWidth.store(w, std::memory_order_relaxed);
                savedEditorHeight.store(h, std::memory_order_relaxed);
            }
        }
        if (xmlState->hasAttribute("uiTheme")) {
            const int restoredTheme = xmlState->getIntAttribute("uiTheme", fidiu::ui::kDefaultThemeIndex);
            uiTheme.store(fidiu::ui::sanitizeThemeIndex(restoredTheme), std::memory_order_relaxed);
        }
        if (xmlState->hasAttribute("displayRangePreset")) {
            displayRangePreset.store(juce::jlimit(0, 5, xmlState->getIntAttribute("displayRangePreset", 1)), std::memory_order_relaxed);
        }
        if (xmlState->hasAttribute("displayRangeAuto")) {
            displayRangeAuto.store(xmlState->getIntAttribute("displayRangeAuto", 1) != 0, std::memory_order_relaxed);
        }
        if (xmlState->hasAttribute("displayRangeLatchedPreset")) {
            displayRangeLatchedPreset.store(juce::jlimit(-1, 5, xmlState->getIntAttribute("displayRangeLatchedPreset", -1)), std::memory_order_relaxed);
        } else {
            displayRangeLatchedPreset.store(-1, std::memory_order_relaxed);
        }
        if (xmlState->hasAttribute("maskingPeerName")) {
            const auto restoredPeer = xmlState->getStringAttribute("maskingPeerName", "").trim();
            const uint64_t matchedId = fidiu::InstanceRegistry::getInstance().findPeerByDisplayName(instanceId, restoredPeer);
            setSelectedMaskingPeer(matchedId, restoredPeer);
        }

        const bool hasSavedPresetName = xmlState->hasAttribute("activePresetName");
        juce::String restoredPresetName = xmlState->getStringAttribute("activePresetName", "Default").trim();
        if (restoredPresetName == "Fidiu Default") restoredPresetName = "Default";   // renamed in this version; old sessions keep working
        const int maxProg = std::max(0, getNumFactoryPresets() - 1);
        const int restoredProg = juce::jlimit(0, maxProg, xmlState->getIntAttribute("currentProgramIndex", 0));
        const bool hasSavedBaseline = xmlState->hasAttribute("presetBaselineHash");
        const juce::String savedBaselineHex = xmlState->getStringAttribute("presetBaselineHash", "");
        const bool savedModifiedFlag = xmlState->getIntAttribute("presetModified", 0) != 0;

        migrateDynSigned(*xmlState); migrateQHalf(*xmlState);
        apvts.replaceState(juce::ValueTree::fromXml(*xmlState));

        currentProgramIndex = restoredProg;
        if (hasSavedPresetName && restoredPresetName.isNotEmpty()) {
            activePresetDisplayName = restoredPresetName;
        } else {
            activePresetDisplayName = factoryPresetName(currentProgramIndex);
        }

        if (hasSavedBaseline && savedBaselineHex.isNotEmpty()) {
            presetBaselineHash = hexToUint64(savedBaselineHex);
        } else if (savedModifiedFlag) {
            presetBaselineHash = ~computePresetParamsHash();
        } else {
            capturePresetBaseline();
        }

        // Sync active A/B slot baseline with restored session state
        if (activeSlot == 0) {
            slotPresetNameA = activePresetDisplayName;
            slotProgramIndexA = currentProgramIndex;
            slotBaselineHashA = presetBaselineHash;
        } else {
            slotPresetNameB = activePresetDisplayName;
            slotProgramIndexB = currentProgramIndex;
            slotBaselineHashB = presetBaselineHash;
        }
    }
}

void FidiuSplitEQAudioProcessor::applyAnalyzedBandPlan(const fidiu::AnalyzedBandPlan& plan, float strengthPct) {
    const int bi = juce::jlimit(0, fidiu::kNumBands - 1, plan.bandIndex);
    const auto p = "b" + juce::String(bi + 1) + "_";
    const float scale = juce::jlimit(0.0f, 1.5f, strengthPct * 0.01f);

    setParamValue(p + "on", plan.enabled ? 1.0f : 0.0f);
    setParamValue(p + "solo", 0.0f);
    setParamValue(p + "soloTrans", 0.0f);
    setParamValue(p + "soloTonal", 0.0f);
    setParamValue(p + "type", static_cast<float>(static_cast<int>(plan.type)));
    setParamValue(p + "freq", static_cast<float>(juce::jlimit(10.0, 30000.0, plan.freqHz)));
    setParamValue(p + "q", (plan.type == fidiu::FilterType::LowCut || plan.type == fidiu::FilterType::HighCut) ? 1.0f : static_cast<float>(juce::jlimit(0.0316, 31.6, plan.q * 1.41421356237)));   // cuts: Q 1.00 = flat
    setParamValue(p + "slope", static_cast<float>(juce::jlimit(0, 8, plan.slopeIndex)));

    const float scaledTGain = juce::jlimit(-24.0f, 24.0f, static_cast<float>(plan.baseTransGainDb) * scale);
    const float scaledNGain = juce::jlimit(-24.0f, 24.0f, static_cast<float>(plan.baseTonalGainDb) * scale);
    setParamValue(p + "tGain", scaledTGain);
    setParamValue(p + "nGain", scaledNGain);

    setParamValue(p + "stereo", static_cast<float>(static_cast<int>(plan.stereoMode)));
    setParamValue(p + "stereoLink", plan.separateTonalStereo ? 0.0f : 1.0f);
    setParamValue(p + "nStereo", static_cast<float>(static_cast<int>(plan.separateTonalStereo ? plan.tonalStereoMode : plan.stereoMode)));

    setParamValue(p + "dynOn", plan.dynTransEnabled ? 1.0f : 0.0f);
    setParamValue(p + "dynMode", static_cast<float>(static_cast<int>(plan.dynTransMode)));
    setParamValue(p + "dynRangeAuto", 0.0f);
    setParamValue(p + "dynRange", (plan.dynTransMode == fidiu::DynamicsMode::Expand ? 1.0f : -1.0f) * juce::jlimit(0.0f, 24.0f, static_cast<float>(plan.baseDynTransRangeDb) * scale));
    setParamValue(p + "dynThreshAuto", 0.0f);
    setParamValue(p + "dynThresh", juce::jlimit(-90.0f, 0.0f, static_cast<float>(plan.dynTransThreshDb)));
    setParamValue(p + "dynRatioAuto", 0.0f);
    setParamValue(p + "dynRatio", juce::jlimit(1.0f, 12.0f, static_cast<float>(plan.dynTransRatio)));

    setParamValue(p + "dynTonalOn", plan.dynTonalEnabled ? 1.0f : 0.0f);
    setParamValue(p + "dynTonalMode", static_cast<float>(static_cast<int>(plan.dynTonalMode)));
    setParamValue(p + "dynTonalRangeAuto", 0.0f);
    setParamValue(p + "dynTonalRange", (plan.dynTonalMode == fidiu::DynamicsMode::Expand ? 1.0f : -1.0f) * juce::jlimit(0.0f, 24.0f, static_cast<float>(plan.baseDynTonalRangeDb) * scale));
    setParamValue(p + "dynTonalThreshAuto", 0.0f);
    setParamValue(p + "dynTonalThresh", juce::jlimit(-90.0f, 0.0f, static_cast<float>(plan.dynTonalThreshDb)));
    setParamValue(p + "dynTonalRatioAuto", 0.0f);
    setParamValue(p + "dynTonalRatio", juce::jlimit(1.0f, 12.0f, static_cast<float>(plan.dynTonalRatio)));

    setParamValue(p + "scScope", static_cast<float>(static_cast<int>(plan.scScope)));
    setParamValue(p + "scSource", static_cast<float>(static_cast<int>(plan.scSource)));
}

void FidiuSplitEQAudioProcessor::applyAnalyzeSolutionScaled(const fidiu::AnalyzeSolution& sol, float strengthPct) {
    if (!sol.valid) return;
    setParamValue("sourceType", static_cast<float>(static_cast<int>(sol.recommendedSourceType)));
    setParamValue("separation", sol.recommendedSeparation);
    setParamValue("transientDecay", sol.recommendedDecayMs);
    setParamValue("sensitivity", sol.recommendedSensitivityDb);

    // Smart Analyze only plans the 8 classic slots; user bands 9..24 are left untouched.
    for (size_t i = 0; i < (size_t) fidiu::kLegacyBands; ++i) {
        applyAnalyzedBandPlan(sol.bands[i], strengthPct);
    }
}

void FidiuSplitEQAudioProcessor::startSmartAnalyze(fidiu::AnalyzeProfile profile, bool allTracks, bool continuousLearn) {
    const int srcIdx = juce::jlimit(0, 13, static_cast<int>(loadParam(cachedGlobal.sourceType, 0.0f)));
    fidiu::InstanceRegistry::getInstance().updateInstanceAnalyzeMeta(
        instanceId, srcIdx, profile == fidiu::AnalyzeProfile::AutoDetect ? 0 : static_cast<int>(profile));
    smartAnalyze.startCapture(profile, allTracks, continuousLearn);
}

void FidiuSplitEQAudioProcessor::pushAnalyzeSpectrumFromUI() {
    const int srcIdx = juce::jlimit(0, 13, static_cast<int>(loadParam(cachedGlobal.sourceType, 0.0f)));
    const int roleHint = smartAnalyze.hasPreliminaryResult()
        ? static_cast<int>(smartAnalyze.getPreliminaryProfile())
        : (smartAnalyze.getRequestedProfile() != fidiu::AnalyzeProfile::AutoDetect
            ? static_cast<int>(smartAnalyze.getRequestedProfile()) : 0);
    fidiu::InstanceRegistry::getInstance().updateInstanceAnalyzeMeta(instanceId, srcIdx, roleHint);

    if (!smartAnalyze.isCapturing()) return;
    fidiu::CachedSpectrum256 spec;
    const double nowMs = juce::Time::getMillisecondCounterHiRes();
    if (fidiu::InstanceRegistry::getInstance().tryGetCachedSpectrum(instanceId, nowMs, 250.0, false, spec) && spec.hasAudio) {
        smartAnalyze.pushSpectrumFrame(
            spec.hasSplit ? spec.transDb : spec.combinedDb,
            spec.hasSplit ? spec.tonalDb : spec.combinedDb,
            spec.combinedDb);
    }
}

void FidiuSplitEQAudioProcessor::applySmartAnalyzeNow(bool stopAfterApply) {
    if (!hasAnalyzeUndo) {
        preAnalyzeSelfSnapshot = apvts.copyState();
        preAnalyzePeerSnapshots.clear();
        hasAnalyzeUndo = true;
    }

    lastAnalyzeSolution = smartAnalyze.computeSolution();
    const float strPct = analyzeStrengthPct.load(std::memory_order_relaxed);
    applyAnalyzeSolutionScaled(lastAnalyzeSolution, strPct);

    const int srcIdx = static_cast<int>(lastAnalyzeSolution.recommendedSourceType);
    fidiu::InstanceRegistry::getInstance().updateInstanceAnalyzeMeta(
        instanceId, srcIdx, static_cast<int>(lastAnalyzeSolution.appliedProfile));

    lastPeerUnmaskPlans.clear();
    if (smartAnalyze.isAllTracksMode()) {
        const double nowMs = juce::Time::getMillisecondCounterHiRes();
        auto snapshots = fidiu::InstanceRegistry::getInstance().collectAllAnalyzeSnapshots(nowMs, 2000.0);
        for (auto& snap : snapshots) {
            if (snap.instanceId == instanceId) {
                snap.role = lastAnalyzeSolution.appliedProfile;
                break;
            }
        }
        lastPeerUnmaskPlans = fidiu::SmartAnalyzeEngine::computeCrossInstanceUnmasking(snapshots);

        for (const auto& instr : lastPeerUnmaskPlans) {
            if (instr.targetInstanceId == instanceId) {
                applyAnalyzedBandPlan(instr.bandPlan, strPct);
            } else {
                const bool alreadySaved = std::any_of(
                    preAnalyzePeerSnapshots.begin(), preAnalyzePeerSnapshots.end(),
                    [&](const auto& kv) { return kv.first == instr.targetInstanceId; });
                if (!alreadySaved) {
                    juce::ValueTree peerState;
                    if (fidiu::InstanceRegistry::getInstance().capturePeerState(instr.targetInstanceId, peerState)) {
                        preAnalyzePeerSnapshots.emplace_back(instr.targetInstanceId, std::move(peerState));
                    }
                }
                fidiu::InstanceRegistry::getInstance().applyPeerBandPatch(instr.targetInstanceId, instr.bandPlan, strPct);
            }
        }
    }

    if (stopAfterApply) {
        smartAnalyze.stopCapture();
    }
}

void FidiuSplitEQAudioProcessor::setSmartAnalyzeStrength(float strengthPct) {
    const float clamped = juce::jlimit(0.0f, 150.0f, strengthPct);
    analyzeStrengthPct.store(clamped, std::memory_order_relaxed);
    if (lastAnalyzeSolution.valid) {
        applyAnalyzeSolutionScaled(lastAnalyzeSolution, clamped);
        for (const auto& instr : lastPeerUnmaskPlans) {
            if (instr.targetInstanceId == instanceId) {
                applyAnalyzedBandPlan(instr.bandPlan, clamped);
            } else {
                fidiu::InstanceRegistry::getInstance().applyPeerBandPatch(instr.targetInstanceId, instr.bandPlan, clamped);
            }
        }
    }
}

void FidiuSplitEQAudioProcessor::undoSmartAnalyze() {
    smartAnalyze.stopCapture();
    if (!hasAnalyzeUndo) return;
    if (preAnalyzeSelfSnapshot.isValid()) {
        apvts.replaceState(preAnalyzeSelfSnapshot.createCopy());
    }
    for (const auto& [peerId, peerTree] : preAnalyzePeerSnapshots) {
        fidiu::InstanceRegistry::getInstance().restorePeerState(peerId, peerTree);
    }
    preAnalyzePeerSnapshots.clear();
    lastPeerUnmaskPlans.clear();
    lastAnalyzeSolution = fidiu::AnalyzeSolution{};
    hasAnalyzeUndo = false;
}

juce::AudioProcessorEditor* FidiuSplitEQAudioProcessor::createEditor() {
    if (peerFloatingWindow != nullptr) {
        peerFloatingWindow.reset();
    }
    try {
        auto* ed = new FidiuSplitEQAudioProcessorEditor(*this);
        return ed;
    } catch (const std::exception& e) {
        fidiuTrace((juce::String("createEditor EXCEPTION: ") + e.what()).toRawUTF8());
        throw;
    } catch (...) {
        fidiuTrace("createEditor EXCEPTION (unknown)");
        throw;
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return new FidiuSplitEQAudioProcessor();
}
