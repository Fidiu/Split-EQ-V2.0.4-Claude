#pragma once
#include <array>
#include <string>
#include <vector>
#include "BandCount.h"
#include "DynamicSplitBand.h"
#include "StructuralSplitter.h"

namespace fidiu {

struct FactoryPresetEntry {
    std::string name;
    std::string category;
    SourceType sourceType;
    float separation;
    float decayMs;
    float sensitivity;
    bool globalPost;
    bool globalTransOn;
    bool globalTonalOn;
    std::array<BandSpec, kNumBands> bands;
};

// Bands 9..24: OFF + flat, logarithmically spread (a brace list with 8 entries leaves the rest zeroed, so fill them).
inline void fillExtraBands(std::array<BandSpec, kNumBands>& b) noexcept {
    static constexpr double kF[kNumBands - kLegacyBands] = {
        40.0, 90.0, 150.0, 200.0, 340.0, 500.0, 700.0, 1000.0, 1800.0, 2200.0, 3200.0, 4500.0, 7000.0, 8500.0, 12000.0, 16000.0 };
    for (int i = kLegacyBands; i < kNumBands; ++i)
        b[(size_t) i] = { i + 1, false, FilterType::Bell, kF[i - kLegacyBands], 1.0, 0.0, 0.0, StereoMode::Stereo, 0.0, 100.0, false, -18.0, 3.0, 6.0 };
}

inline const std::vector<FactoryPresetEntry>& getFactoryPresets() {
    static const std::vector<FactoryPresetEntry> presets = [] {
        std::vector<FactoryPresetEntry> list;
        list.reserve(305);

        // Index 0: Default — 100% transparent unity pass-through (Input == Output)
        {
            FactoryPresetEntry def;
            def.name = "Default";
            def.category = "Default";
            def.sourceType = SourceType::Master;
            def.separation = 50.0f;
            def.decayMs = 45.0f;
            def.sensitivity = 0.0f;
            def.globalPost = true;
            def.globalTransOn = false;
            def.globalTonalOn = false;
            def.bands = {{
                { 1, false, FilterType::LowShelf,  65.0,    1.0, 0.0, 0.0, StereoMode::Stereo, 0.0, 100.0, false, -18.0, 3.0, 6.0 },
                { 2, false, FilterType::Bell,      220.0,   1.0, 0.0, 0.0, StereoMode::Stereo, 0.0, 100.0, false, -18.0, 3.0, 6.0 },
                { 3, false, FilterType::Bell,      720.0,   1.0, 0.0, 0.0, StereoMode::Stereo, 0.0, 100.0, false, -18.0, 3.0, 6.0 },
                { 4, false, FilterType::Bell,      2400.0,  1.0, 0.0, 0.0, StereoMode::Stereo, 0.0, 100.0, false, -18.0, 3.0, 6.0 },
                { 5, false, FilterType::Bell,      8200.0,  1.0, 0.0, 0.0, StereoMode::Stereo, 0.0, 100.0, false, -18.0, 3.0, 6.0 },
                { 6, false, FilterType::HighShelf, 12500.0, 1.0, 0.0, 0.0, StereoMode::Stereo, 0.0, 100.0, false, -18.0, 3.0, 6.0 },
                { 7, false, FilterType::Bell,      140.0,   1.0, 0.0, 0.0, StereoMode::Stereo, 0.0, 100.0, false, -18.0, 3.0, 6.0 },
                { 8, false, FilterType::Bell,      4600.0,  1.0, 0.0, 0.0, StereoMode::Stereo, 0.0, 100.0, false, -18.0, 3.0, 6.0 },
            }};
            fillExtraBands(def.bands);
            list.push_back(std::move(def));
        }

        struct Template {
            const char* category;
            SourceType src;
            float sep;
            float decay;
            std::array<double, 5> freqs;
            std::array<double, 5> tGains;
            std::array<double, 5> nGains;
        };

        static constexpr std::array<Template, 15> templates = {{
            { "Mastering & Bus",  SourceType::Master,          68.0f, 42.0f, { 65, 220, 720, 2400, 8200 },   {  2.2, -1.5,  1.0,  3.2,  1.8 }, { -1.4, -2.4,  0.8, -0.6,  2.6 } },
            { "Drums",            SourceType::Drums,           82.0f, 24.0f, { 58, 195, 580, 3200, 9500 },   {  4.0,  2.8, -2.2,  3.5,  2.6 }, { -2.0, -3.5, -1.8, -0.5,  1.2 } },
            { "Vocals",           SourceType::Vocals,          64.0f, 52.0f, { 90, 240, 1200, 3400, 10500 }, { -1.2, -0.8,  1.4, -2.2, -1.8 }, { -2.5, -1.8,  1.8,  2.8,  3.4 } },
            { "Bass",             SourceType::Bass,            72.0f, 38.0f, { 52, 130, 420, 1600, 4200 },   {  1.5,  2.4, -1.5,  3.2,  1.5 }, {  2.8, -2.2, -1.2,  0.5, -1.8 } },
            { "Acoustic Guitar",  SourceType::AcousticGuitar,  76.0f, 32.0f, { 100, 260, 880, 3100, 11000 }, { -1.0, -2.0,  0.8,  2.2,  2.4 }, { -1.8, -2.6,  1.2,  1.6,  2.8 } },
            { "Piano",            SourceType::Piano,           70.0f, 44.0f, { 85, 280, 950, 2800, 8800 },   {  1.4, -1.2,  0.6,  2.4,  1.8 }, {  1.0, -1.8,  1.2,  0.8,  2.4 } },
            { "Percussion",       SourceType::Percussion,      86.0f, 18.0f, { 110, 360, 1400, 4600, 12000 },{  2.6,  1.8,  2.4,  3.8,  3.0 }, { -3.2, -2.4, -1.2, -0.8,  0.6 } },
            { "Distorted Guitar", SourceType::DistortedGuitar, 74.0f, 28.0f, { 115, 290, 920, 2600, 6200 },  {  2.8, -1.2,  1.6,  2.8, -1.5 }, { -2.8, -3.2,  1.2,  0.6, -2.4 } },
            { "Strings",          SourceType::Strings,         58.0f, 74.0f, { 130, 340, 1100, 3600, 9800 }, { -2.2, -1.6, -1.2, -1.8, -1.4 }, {  1.4, -1.8,  1.8,  2.2,  3.2 } },
            { "Synth Lead",       SourceType::SynthLead,       78.0f, 26.0f, { 140, 460, 1500, 3800, 9200 }, {  1.2,  1.6,  2.2,  3.4,  2.4 }, { -2.2, -1.0,  1.6,  1.8,  2.0 } },
            { "Synth Pad",        SourceType::SynthPad,        52.0f, 96.0f, { 120, 320, 820, 2400, 8400 },  { -2.5, -2.0, -1.4, -1.8, -1.2 }, {  1.2, -2.4,  1.4,  1.8,  3.6 } },
            { "Horn",             SourceType::Horn,            66.0f, 46.0f, { 160, 420, 1300, 3200, 7400 }, {  1.8, -0.8,  2.2,  1.6, -0.8 }, { -1.6, -1.4,  2.4,  1.2,  1.4 } },
            { "Horn Section",     SourceType::HornSection,     70.0f, 40.0f, { 150, 390, 1250, 3100, 8200 }, {  2.6, -1.0,  2.8,  2.2,  1.2 }, { -2.2, -2.0,  1.8,  1.4,  2.0 } },
            { "Woodwinds",        SourceType::Woodwinds,       62.0f, 58.0f, { 180, 480, 1450, 3600, 9400 }, { -1.6, -1.2, -0.8, -1.4, -1.2 }, { -1.4, -1.2,  1.8,  2.4,  2.8 } },
            { "Spatial & Stereo", SourceType::Master,          72.0f, 36.0f, { 70, 230, 850, 2800, 10200 },  {  1.8, -1.2,  0.8,  2.6,  2.2 }, { -1.8, -2.2,  0.6,  1.2,  3.2 } },
        }};

        static constexpr std::array<const char*, 20> modifiers = {{
            "Reference Split", "Punch & Air", "Tight Transient", "Warm Tonal Glue",
            "Wide Stereo Lift", "Surgical De-Mud", "Modern Clarity", "Analog Presence",
            "Dynamic Control", "Soft Attack Silk", "Crisp Snap Focus", "Mid/Side Balance",
            "Deep Low Anchor", "Harmonic Sheen", "De-Harsh Upper Mid", "Open Stage Width",
            "Broadcast Polish", "Studio Contour", "Transparent Master", "Hyper Detail"
        }};

        for (size_t t = 0; t < templates.size(); ++t) {
            const auto& tpl = templates[t];
            for (size_t m = 0; m < modifiers.size(); ++m) {
                const double scale = 0.72 + 0.032 * static_cast<double>(m);
                const double shift = (m % 2 == 0) ? 1.0 : -0.65;
                FactoryPresetEntry entry;
                entry.name = (t == 0 && m == 0)
                    ? std::string("Fidiu Reference Split")
                    : (std::string(tpl.category) + " - " + modifiers[m]);
                entry.category = tpl.category;
                entry.sourceType = tpl.src;
                entry.separation = std::clamp(tpl.sep + static_cast<float>((static_cast<int>(m) % 5) * 3 - 6), 15.0f, 95.0f);
                entry.decayMs = std::clamp(tpl.decay + static_cast<float>((static_cast<int>(m) % 4) * 5 - 7), 10.0f, 180.0f);
                entry.sensitivity = static_cast<float>((static_cast<int>(m) % 5) - 2);
                entry.globalPost = (m % 3 != 2);
                entry.globalTransOn = (m % 2 == 0);
                entry.globalTonalOn = false;

                entry.bands = {{
                    { 1, true,  FilterType::LowShelf,  tpl.freqs[0], 0.72, std::clamp(tpl.tGains[0] * scale, -12.0, 12.0), std::clamp(tpl.nGains[0] * scale, -12.0, 12.0), StereoMode::Mid,      0.0, 100.0, false, -18.0, 3.0, 6.0 },
                    { 2, true,  FilterType::Bell,      tpl.freqs[1], 1.25, std::clamp(tpl.tGains[1] * scale, -12.0, 12.0), std::clamp(tpl.nGains[1] * scale, -12.0, 12.0), StereoMode::Stereo,   0.0, 100.0, true,  -20.0, 2.8, 4.5 },
                    { 3, true,  FilterType::Bell,      tpl.freqs[2], 1.15, std::clamp(tpl.tGains[2] * scale * shift, -10.0, 10.0), std::clamp(tpl.nGains[2] * scale, -10.0, 10.0), StereoMode::Stereo, 0.0, 100.0, false, -18.0, 3.0, 6.0 },
                    { 4, true,  FilterType::Bell,      tpl.freqs[3], 1.34, std::clamp(tpl.tGains[3] * scale, -12.0, 12.0), std::clamp(tpl.nGains[3] * scale, -12.0, 12.0), StereoMode::PanWidth, 0.0, 128.0, true,  -16.0, 3.5, 5.5 },
                    { 5, true,  FilterType::Bell,      tpl.freqs[4], 1.10, std::clamp(tpl.tGains[4] * scale, -12.0, 12.0), std::clamp(tpl.nGains[4] * scale, -12.0, 12.0), StereoMode::Side,     0.0, 100.0, false, -18.0, 3.0, 6.0 },
                    { 6, false, FilterType::HighShelf, 12500.0,      0.72, 0.0, 0.0, StereoMode::Stereo, 0.0, 100.0, false, -18.0, 3.0, 6.0 },
                    { 7, false, FilterType::Bell,      140.0,        1.20, 0.0, 0.0, StereoMode::Stereo, 0.0, 100.0, false, -18.0, 3.0, 6.0 },
                    { 8, false, FilterType::Bell,      4600.0,       1.20, 0.0, 0.0, StereoMode::Stereo, 0.0, 100.0, false, -18.0, 3.0, 6.0 },
                }};
                fillExtraBands(entry.bands);
                list.push_back(std::move(entry));
            }
        }
        // Templates (appended after the 300 sound presets, so existing preset indices never move): Flat 5 / 6 / 7 = that many bands already on the graph at 0 dB
        // (Low Shelf first, High Shelf last, Bells between), Q 1.00 as displayed (true Q 0.7071), nothing changes in the sound until a node is moved.
        {
            struct Flat { const char* name; int n; std::array<double, 7> f; };
            static constexpr std::array<Flat, 3> flats = {{
                { "Templates - Flat 5", 5, {   80.0,  300.0, 1000.0,  3500.0, 10000.0,     0.0,     0.0 } },
                { "Templates - Flat 6", 6, {   60.0,  200.0,  600.0,  1800.0,  5000.0, 12000.0,     0.0 } },
                { "Templates - Flat 7", 7, {   50.0,  150.0,  400.0,  1000.0,  2500.0,  6000.0, 13000.0 } },
            }};
            for (const auto& fl : flats) {
                FactoryPresetEntry e;
                e.name = fl.name; e.category = "Templates"; e.sourceType = SourceType::Master;
                e.separation = 50.0f; e.decayMs = 45.0f; e.sensitivity = 0.0f; e.globalPost = true; e.globalTransOn = false; e.globalTonalOn = false;
                for (size_t i = 0; i < 8; ++i) {
                    const bool used = (int) i < fl.n;
                    const FilterType ty = !used ? FilterType::Bell : (i == 0 ? FilterType::LowShelf : ((int) i == fl.n - 1 ? FilterType::HighShelf : FilterType::Bell));
                    e.bands[i] = { (int) i + 1, used, ty, used ? fl.f[i] : 4600.0, 0.70710678, 0.0, 0.0, StereoMode::Stereo, 0.0, 100.0, false, -18.0, 3.0, 6.0 };
                }
                fillExtraBands(e.bands);
                list.push_back(std::move(e));
            }
        }
        return list;
    }();
    return presets;
}

} // namespace fidiu
