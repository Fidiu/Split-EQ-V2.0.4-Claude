#pragma once
// Per-user UI preferences (language, GPU on/off, analyzer options). Stored next to the processor settings.
#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>

namespace fidiu::ui {

struct UiPrefs {
    bool ro = false;            // Romanian UI
    bool gpu = true;            // OpenGL hardware rendering
    bool anPre = true, anPost = true, anSC = false;
    bool grabOn = true;         // Spectrum Grab enabled
    bool showT = true, showN = true;
    bool piano = false;
    bool freeze = false;
    float tilt = 4.5f;          // analyzer tilt dB/oct
    int rangeMode = 3;          // default 12 dB like Pro-Q; 0 auto, 1 3dB, 2 6dB, 3 12dB, 4 30dB

    static juce::File file() {
        auto dir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                       .getChildFile("Fidiu Audio").getChildFile("Fidiu Split EQ");
        if (!dir.exists()) dir.createDirectory();
        return dir.getChildFile("ui_v204.xml");
    }
    void load() {
        std::unique_ptr<juce::XmlElement> x(juce::XmlDocument::parse(file()));
        if (!x || !x->hasTagName("FidiuUi")) return;
        ro = x->getBoolAttribute("ro", ro);       gpu = x->getBoolAttribute("gpu", gpu);
        anPre = x->getBoolAttribute("anPre", anPre); anPost = x->getBoolAttribute("anPost", anPost); anSC = x->getBoolAttribute("anSC", anSC);
        grabOn = x->getBoolAttribute("grab", grabOn); piano = x->getBoolAttribute("piano", piano);
        tilt = (float) juce::jlimit(0.0, 9.0, x->getDoubleAttribute("tilt", tilt));
        rangeMode = juce::jlimit(0, 4, x->getIntAttribute("range", rangeMode));
    }
    void save() const {
        juce::XmlElement x("FidiuUi");
        x.setAttribute("ro", ro); x.setAttribute("gpu", gpu); x.setAttribute("anPre", anPre); x.setAttribute("anPost", anPost);
        x.setAttribute("anSC", anSC); x.setAttribute("grab", grabOn); x.setAttribute("piano", piano);
        x.setAttribute("tilt", (double) tilt); x.setAttribute("range", rangeMode);
        x.writeTo(file());
    }
};

inline UiPrefs& prefs() {
    static UiPrefs p = [] { UiPrefs q; q.load(); return q; }();
    return p;
}

// Inline translation helper: English / Romanian (UTF-8 literals).
inline juce::String tr(const char* en, const char* ro) { return juce::String::fromUTF8(prefs().ro ? ro : en); }

} // namespace fidiu::ui
