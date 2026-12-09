#pragma once
// Thin parameter helpers shared by every UI component. All values are plain (un-normalised) host values.
#include <juce_audio_processors/juce_audio_processors.h>
#include "../DSP/BandCount.h"

namespace fidiu::ui {

struct PH {
    juce::RangedAudioParameter* p = nullptr;
    PH() = default;
    explicit PH(juce::RangedAudioParameter* q) : p(q) {}
    bool valid() const noexcept { return p != nullptr; }
    float get() const noexcept { return p ? p->convertFrom0to1(p->getValue()) : 0.0f; }
    int getInt() const noexcept { return juce::roundToInt(get()); }
    bool getBool() const noexcept { return get() > 0.5f; }
    float norm() const noexcept { return p ? p->getValue() : 0.0f; }
    float defaultPlain() const noexcept { return p ? p->convertFrom0to1(p->getDefaultValue()) : 0.0f; }
    float lo() const noexcept { return p ? p->getNormalisableRange().start : 0.0f; }
    float hi() const noexcept { return p ? p->getNormalisableRange().end : 1.0f; }
    void begin() const { if (p) p->beginChangeGesture(); }
    void end() const { if (p) p->endChangeGesture(); }
    // plain value, no gesture (inside an open gesture or for one-shot changes)
    void set(float v) const { if (p) p->setValueNotifyingHost(p->convertTo0to1(juce::jlimit(lo(), hi(), v))); }
    void setNorm(float n) const { if (p) p->setValueNotifyingHost(juce::jlimit(0.0f, 1.0f, n)); }
    void setBool(bool b) const { set(b ? 1.0f : 0.0f); }
    // one-shot with gesture
    void commit(float v) const { begin(); set(v); end(); }
    void commitBool(bool b) const { commit(b ? 1.0f : 0.0f); }
    void toggle() const { commitBool(!getBool()); }
    void reset() const { commit(defaultPlain()); }
};

struct BandHandles {
    PH on, placed, split, solo, soloT, soloN, type, freq, q, slope, tGain, nGain, stereo, pan, width, link, nStereo, nPan, nWidth, scScope, scSource;
    struct Dyn { PH on, mode, range, ceiling, thresh, ratio, attack, release, aRange, aThresh, aRatio, aAtt, aRel; };
    Dyn dynT, dynN;
};

struct GlobalHandles {
    PH sourceType, separation, decay, sensitivity, hf, analyzerSpeed, maskingOn, gdPost,
       gTransOn, gTransExp, gTransThresh, gTransRatio, gTransRange,
       gTonalOn, gTonalExp, gTonalThresh, gTonalRatio, gTonalRange,
       audition, transOut, tonalOut, outGain, delta, levelMatch, phase;
};

inline bool hasGain(int type) noexcept { return type <= 2; }

// Disable keeps the node on the graph (grey); Delete removes it. `placed` is only meaningful while `on` is false.
inline void setBandOn(BandHandles& b, bool v) { if (v) b.on.commitBool(true); else { b.placed.commitBool(true); b.on.commitBool(false); } }
inline void toggleBandOn(BandHandles& b) { setBandOn(b, !b.on.getBool()); }
inline void deleteBand(BandHandles& b) { b.placed.commitBool(false); b.on.commitBool(false); }

// Changes a band's filter type.
inline void setBandType(BandHandles& b, int t) {
    b.type.commit((float) t);   // cut Q is mapped inside the filter design (knob 1.00 = flat), so nothing else to adjust
}

struct ParamSet {
    std::array<BandHandles, kNumBands> b;
    GlobalHandles g;
    explicit ParamSet(juce::AudioProcessorValueTreeState& apvts) {
        auto P = [&](const juce::String& id) { return PH(apvts.getParameter(id)); };
        for (int i = 0; i < kNumBands; ++i) {
            const auto s = "b" + juce::String(i + 1) + "_";
            auto& x = b[(size_t) i];
            x.on = P(s + "on"); x.placed = P(s + "placed"); x.split = P(s + "splitTN"); x.solo = P(s + "solo"); x.soloT = P(s + "soloTrans"); x.soloN = P(s + "soloTonal");
            x.type = P(s + "type"); x.freq = P(s + "freq"); x.q = P(s + "q"); x.slope = P(s + "slope");
            x.tGain = P(s + "tGain"); x.nGain = P(s + "nGain");
            x.stereo = P(s + "stereo"); x.pan = P(s + "pan"); x.width = P(s + "width"); x.link = P(s + "stereoLink");
            x.nStereo = P(s + "nStereo"); x.nPan = P(s + "nPan"); x.nWidth = P(s + "nWidth");
            x.scScope = P(s + "scScope"); x.scSource = P(s + "scSource");
            auto D = [&](BandHandles::Dyn& d, const juce::String& n) {
                d.on = P(s + "dyn" + n + "On"); d.mode = P(s + "dyn" + n + "Mode"); d.range = P(s + "dyn" + n + "Range");
                d.ceiling = P(s + "dyn" + n + "Ceiling"); d.thresh = P(s + "dyn" + n + "Thresh"); d.ratio = P(s + "dyn" + n + "Ratio");
                d.attack = P(s + "dyn" + n + "Attack"); d.release = P(s + "dyn" + n + "Release");
                d.aRange = P(s + "dyn" + n + "RangeAuto"); d.aThresh = P(s + "dyn" + n + "ThreshAuto"); d.aRatio = P(s + "dyn" + n + "RatioAuto");
                d.aAtt = P(s + "dyn" + n + "AttAuto"); d.aRel = P(s + "dyn" + n + "RelAuto");
            };
            // transient: dynOn / dynMode / dynRange ... ; tonal: dynTonalOn ...
            x.dynT.on = P(s + "dynOn"); x.dynT.mode = P(s + "dynMode"); x.dynT.range = P(s + "dynRange"); x.dynT.ceiling = P(s + "dynCeiling");
            x.dynT.thresh = P(s + "dynThresh"); x.dynT.ratio = P(s + "dynRatio"); x.dynT.attack = P(s + "dynAttack"); x.dynT.release = P(s + "dynRelease");
            x.dynT.aRange = P(s + "dynRangeAuto"); x.dynT.aThresh = P(s + "dynThreshAuto"); x.dynT.aRatio = P(s + "dynRatioAuto");
            x.dynT.aAtt = P(s + "dynAttAuto"); x.dynT.aRel = P(s + "dynRelAuto");
            D(x.dynN, "Tonal");
        }
        auto& G = g;
        G.sourceType = P("sourceType"); G.separation = P("separation"); G.decay = P("transientDecay"); G.sensitivity = P("sensitivity");
        G.hf = P("hfAnalogMatched"); G.analyzerSpeed = P("analyzerSpeed"); G.maskingOn = P("maskingOn"); G.gdPost = P("globalDynPost");
        G.gTransOn = P("gTransOn"); G.gTransExp = P("gTransExp"); G.gTransThresh = P("gTransThresh"); G.gTransRatio = P("gTransRatio"); G.gTransRange = P("gTransRange");
        G.gTonalOn = P("gTonalOn"); G.gTonalExp = P("gTonalExp"); G.gTonalThresh = P("gTonalThresh"); G.gTonalRatio = P("gTonalRatio"); G.gTonalRange = P("gTonalRange");
        G.audition = P("auditionMode"); G.transOut = P("transMasterGain"); G.tonalOut = P("tonalMasterGain"); G.outGain = P("outputGain");
        G.phase = P("phaseMode"); G.delta = P("deltaListen"); G.levelMatch = P("trackingLevelMatch");
    }
};

} // namespace fidiu::ui
