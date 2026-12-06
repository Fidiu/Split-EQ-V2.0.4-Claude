#pragma once
#include <cmath>
#include "../DSP/BandCount.h"
// Fidiu Split EQ V2.0.4 - design tokens. Mirrors the browser preview 1:1 (default theme: "Pro Studio").
#include <juce_gui_basics/juce_gui_basics.h>
#include <BinaryData.h>
#include <array>

namespace fidiu::ui {

constexpr int kNumThemes = 5;          // 0 Pro Studio, 1 Marble & Obsidian, 2 Graphite, 3 Studio Noir, 4 Daylight
constexpr int kDefaultThemeIndex = 0;  // Pro Studio

// Legacy (V1.x) saved states stored a theme index 0..27. Anything outside the V2 range maps to Pro Studio.
inline int sanitizeThemeIndex(int v) noexcept { return (v >= 0 && v < kNumThemes) ? v : kDefaultThemeIndex; }

inline const char* themeName(int i) noexcept {
    static constexpr const char* n[kNumThemes] = { "Pro Studio", "Marble & Obsidian", "Graphite", "Studio Noir", "Daylight" };
    return n[sanitizeThemeIndex(i)];
}

struct Palette {
    juce::Colour page, bg, panel, panel2, raise, plot, plotTop, line, line2, text, text2, text3;
    juce::Colour amber, sky, green, coral, violet, silver, grid, grid2;
    bool light = false;
};

inline Palette makePalette(int idx) {
    using C = juce::Colour;
    Palette p;
    auto h = [](uint32_t v) { return C(0xff000000u | v); };
    switch (sanitizeThemeIndex(idx)) {
        default:
        case 0: // Pro Studio
            p = { h(0x09080c), h(0x1a1822), h(0x24212d), h(0x2d2a38), h(0x3a3747), h(0x1b1923), h(0x2b2535), h(0x33303f), h(0x474355),
                  h(0xecebf2), h(0xaeabbd), h(0x777487),
                  h(0xffd23f), h(0x58c9ff), h(0x3ddc97), h(0xff5a6e), h(0xb266ff), h(0xe6e4ee),
                  C::fromFloatRGBA(1, 1, 1, .05f), C::fromFloatRGBA(1, 1, 1, .11f), false };
            break;
        case 1: // Marble & Obsidian
            p = { h(0x050608), h(0x0a0b0f), h(0x101117), h(0x151720), h(0x1c1f2a), h(0x0b0c11), h(0x0b0c11), h(0x21242f), h(0x2d313e),
                  h(0xeef1f6), h(0xa4abbb), h(0x6b7283),
                  h(0xf5a113), h(0x38bdf8), h(0x17ba84), h(0xf0556a), h(0x8b5cf6), h(0xd6dae1),
                  C::fromFloatRGBA(1, 1, 1, .045f), C::fromFloatRGBA(1, 1, 1, .09f), false };
            break;
        case 2: // Graphite
            p = { h(0x0b0d11), h(0x14171d), h(0x1a1e26), h(0x20252f), h(0x2a303c), h(0x12151b), h(0x12151b), h(0x2a303b), h(0x394152),
                  h(0xf1f4f9), h(0xb0b8c8), h(0x778095),
                  h(0xf5a113), h(0x4cc2ff), h(0x17ba84), h(0xf0556a), h(0x8b5cf6), h(0xd6dae1),
                  C::fromFloatRGBA(1, 1, 1, .045f), C::fromFloatRGBA(1, 1, 1, .09f), false };
            break;
        case 3: // Studio Noir
            p = { h(0x000000), h(0x050506), h(0x0b0b0d), h(0x101013), h(0x17171c), h(0x060607), h(0x060607), h(0x1a1a20), h(0x26262e),
                  h(0xeef1f6), h(0xa4abbb), h(0x6b7283),
                  h(0xffb020), h(0x5ad1ff), h(0x17ba84), h(0xf0556a), h(0x8b5cf6), h(0xd6dae1),
                  C::fromFloatRGBA(1, 1, 1, .045f), C::fromFloatRGBA(1, 1, 1, .09f), false };
            break;
        case 4: // Daylight
            p = { h(0xd9dde4), h(0xe8ebf0), h(0xf5f6f9), h(0xeceef3), h(0xdfe3ea), h(0xfbfbfd), h(0xfbfbfd), h(0xd3d8e1), h(0xbfc6d3),
                  h(0x14161c), h(0x4a5160), h(0x7b8394),
                  h(0xd98200), h(0x0a86c7), h(0x0e9a6c), h(0xd63a50), h(0x6d3fe0), h(0x3b4150),
                  C::fromFloatRGBA(.08f, .09f, .11f, .07f), C::fromFloatRGBA(.08f, .09f, .11f, .14f), true };
            break;
    }
    return p;
}

// Band colours (identical to the preview)
inline juce::Colour bandColour(int i) {
    static const std::array<juce::uint32, 8> c = { 0xff38bdf8, 0xfff5a113, 0xffff6b7d, 0xff4ade80, 0xffb794ff, 0xffe0c07a, 0xff60a5fa, 0xfff9a8d4 };
    i = juce::jlimit(0, fidiu::kNumBands - 1, i);
    if (i < 8) return juce::Colour(c[(size_t) i]);
    // bands 9..24: golden-ratio hue walk so neighbouring extra bands stay distinguishable
    const float hue = std::fmod(0.58f + 0.381966f * (float) (i - 8), 1.0f);
    return juce::Colour::fromHSV(hue, (i % 2) ? 0.45f : 0.62f, (i % 3) ? 0.96f : 0.86f, 1.0f);
}

struct Fonts {
    juce::Typeface::Ptr regular, semi, bold, mono;
    Fonts() {
        regular = juce::Typeface::createSystemTypefaceFor(BinaryData::InterRegular_ttf, BinaryData::InterRegular_ttfSize);
        semi    = juce::Typeface::createSystemTypefaceFor(BinaryData::InterSemiBold_ttf, BinaryData::InterSemiBold_ttfSize);
        bold    = juce::Typeface::createSystemTypefaceFor(BinaryData::InterBold_ttf, BinaryData::InterBold_ttfSize);
        mono    = juce::Typeface::createSystemTypefaceFor(BinaryData::JetBrainsMonoSemiBold_ttf, BinaryData::JetBrainsMonoSemiBold_ttfSize);
    }
};
// Intentionally heap-allocated and never destroyed: a function-local static would be torn down at DLL unload, i.e. after the host / JUCE
// have shut down (typeface caches, DirectWrite), which is a classic crash when several plugins share one host process.
inline Fonts& fonts() { static Fonts& f = *new Fonts(); return f; }

inline float rd(float h) { return std::max(11.0f, h * 1.06f); }   // slightly larger / never tiny: easier to read
inline juce::Font ui(float h)    { return juce::Font(juce::FontOptions(fonts().regular).withHeight(rd(h))); }
inline juce::Font uiSemi(float h){ return juce::Font(juce::FontOptions(fonts().semi).withHeight(h)); }
inline juce::Font uiBold(float h){ return juce::Font(juce::FontOptions(fonts().bold).withHeight(rd(h))); }
inline juce::Font mono(float h)  { return juce::Font(juce::FontOptions(fonts().mono).withHeight(rd(h))); }

// ---- Formatting helpers (same output as the preview) ----
inline juce::String fmtHz(double v) {
    if (v >= 1000.0) {
        auto s = juce::String(v / 1000.0, v >= 10000.0 ? 1 : 2);
        if (s.contains(".")) s = s.trimCharactersAtEnd("0").trimCharactersAtEnd(".");
        return s + " kHz";
    }
    if (v < 100.0) { auto s = juce::String(v, 1); if (s.endsWith(".0")) s = s.dropLastCharacters(2); return s + " Hz"; }
    return juce::String(juce::roundToInt(v)) + " Hz";
}
inline juce::String sgn1(double v) { return juce::String(v > 0.049 ? "+" : v < -0.049 ? juce::String::fromUTF8("\342\210\222") : "") + juce::String(std::abs(v), 1); }
inline juce::String fmtDb(double v, int d = 1) {
    return juce::String(v > 0.049 ? "+" : v < -0.049 ? juce::String::fromUTF8("\342\210\222") : "") + juce::String(std::abs(v), d) + " dB";
}
inline juce::String fmtMs(double v) { return (v < 10.0 ? juce::String(v, 1) : juce::String(juce::roundToInt(v))) + " ms"; }

inline double hz2midi(double f) { return 69.0 + 12.0 * std::log2(f / 440.0); }
inline double midi2hz(double m) { return 440.0 * std::pow(2.0, (m - 69.0) / 12.0); }
inline juce::String noteName(double f) {
    static const char* names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const int m = juce::roundToInt(hz2midi(f));
    return juce::String(names[((m % 12) + 12) % 12]) + juce::String(m / 12 - 1 + ((m % 12 < 0) ? -1 : 0));
}

// Parse "1k", "A4", "C#2+13" (cents), "250" ... returns false if not understood.
inline bool parseFreq(juce::String s, double& out) {
    s = s.trim().toLowerCase().replace("hz", "").replace(",", ".").trim();
    if (s.isEmpty()) return false;
    // note name
    static const std::array<int, 7> semis = { 9, 11, 0, 2, 4, 5, 7 }; // a b c d e f g
    const juce::juce_wchar c0 = s[0];
    if (c0 >= 'a' && c0 <= 'g' && s.length() >= 2) {
        int semi = semis[(size_t) (c0 - 'a')];
        int i = 1;
        if (s[i] == '#') { ++semi; ++i; } else if (s[i] == 'b' && i + 1 < s.length() && (juce::CharacterFunctions::isDigit(s[i + 1]) || s[i + 1] == '-')) { --semi; ++i; }
        int j = i; if (s[j] == '-') ++j;
        while (j < s.length() && juce::CharacterFunctions::isDigit(s[j])) ++j;
        if (j > i) {
            const int oct = s.substring(i, j).getIntValue();
            double cents = 0.0;
            if (j < s.length() && (s[j] == '+' || s[j] == '-')) cents = s.substring(j).getDoubleValue();
            const double midi = 12.0 * (oct + 1) + semi + cents / 100.0;
            out = midi2hz(midi);
            return true;
        }
    }
    double mult = 1.0;
    if (s.endsWith("k")) { mult = 1000.0; s = s.dropLastCharacters(1); }
    if (!s.containsOnly("0123456789.-+")) return false;
    out = s.getDoubleValue() * mult;
    return out > 0.0;
}

} // namespace fidiu::ui
