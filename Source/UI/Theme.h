#pragma once
#include "../Diagnostics.h"
#include <cmath>
#include "../DSP/BandCount.h"
// Fidiu Split EQ V2.0.4 - design tokens. Mirrors the browser preview 1:1 (default theme: "Pro Studio").
#include <juce_gui_basics/juce_gui_basics.h>
#include <BinaryData.h>
#include <array>

namespace fidiu::ui {

constexpr int kNumThemes = 8;          // 0 Pro Studio, 1 Marble & Obsidian, 2 Graphite, 3 Studio Noir, 4 Daylight, 5 Neon Cyan, 6 Neon Magenta, 7 Neon Lime
constexpr int kDefaultThemeIndex = 0;  // Pro Studio

// Legacy (V1.x) saved states stored a theme index 0..27. Anything outside the V2 range maps to Pro Studio.
inline int sanitizeThemeIndex(int v) noexcept { return (v >= 0 && v < kNumThemes) ? v : kDefaultThemeIndex; }

inline const char* themeName(int i) noexcept {
    static constexpr const char* n[kNumThemes] = { "Pro Studio", "Marble & Obsidian", "Graphite", "Studio Noir", "Daylight", "Neon Cyan", "Neon Magenta", "Neon Lime" };
    return n[sanitizeThemeIndex(i)];
}

struct Palette {
    juce::Colour page, bg, panel, panel2, raise, plot, plotTop, line, line2, text, text2, text3;
    juce::Colour amber, sky, green, coral, violet, silver, grid, grid2;
    bool light = false;
    juce::Colour trans, tonal;   // stream identity colours (Transient / Tonal), tuned per theme; set at the end of makePalette
};

// Glyphs used in menus and labels: diamond = Transient, dot = Tonal (UTF-8 as octal escapes)
#define FIDIU_GLYPH_T "\342\227\207"   // outline diamond (U+25C7)
#define FIDIU_GLYPH_N "\342\227\213"   // outline circle (U+25CB)

// Transient diamond / Tonal ring: outline only and optically equal (the diamond's half-diagonal is 1.2 x the circle radius).
inline juce::Path transShapePath(float cx, float cy, float rc) {
    const float q = rc * 1.2f; juce::Path d; d.startNewSubPath(cx, cy - q); d.lineTo(cx + q, cy); d.lineTo(cx, cy + q); d.lineTo(cx - q, cy); d.closeSubPath(); return d;
}
inline void drawTransShape(juce::Graphics& g, float cx, float cy, float rc, juce::Colour c, float w = 1.8f) {
    g.setColour(c); g.strokePath(transShapePath(cx, cy, rc), juce::PathStrokeType(w, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
}
inline void drawTonalShape(juce::Graphics& g, float cx, float cy, float rc, juce::Colour c, float w = 1.8f) {
    g.setColour(c); g.drawEllipse(cx - rc, cy - rc, rc * 2.0f, rc * 2.0f, w);
}

// Stream colours: Transient = magenta / pink, Tonal = sky blue (per theme: see makePalette). Combined node = yellow (amber), dynamics = green.
inline juce::Colour transColour(const Palette& p) { return p.trans; }
inline juce::Colour tonalColour(const Palette& p) { return p.tonal; }
// Delta (listen to the difference) = red; Global Dynamics: Compress = lime, Expand = ultramarine (a darker lime on the light themes)
inline juce::Colour deltaColour() { return juce::Colour(0xffff3b4e); }
inline juce::Colour compColour(const Palette& p) { return p.light ? juce::Colour(0xff7fae1e) : juce::Colour(0xffb8e04a); }
inline juce::Colour expColour(const Palette& p) { (void) p; return juce::Colour(0xff3d5afe); }
inline juce::Colour expTextColour(const Palette& p) { return p.light ? juce::Colour(0xff3d5afe) : juce::Colour(0xff8296ff); }   // ultramarine text needs a lighter tint on dark themes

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
        case 4: // Daylight (toned down: softer greys, less glare, text still >= 7:1 on the panels)
            p = { h(0xc3c8d1), h(0xd3d7de), h(0xe3e6ec), h(0xd9dde5), h(0xcdd2db), h(0xe9ebf0), h(0xe9ebf0), h(0xb7bec9), h(0xa2abba),
                  h(0x14161c), h(0x3d4452), h(0x667084),
                  h(0xc27300), h(0x0878b3), h(0x0c8a60), h(0xc9344a), h(0x6339d0), h(0x353b49),
                  C::fromFloatRGBA(.08f, .09f, .11f, .09f), C::fromFloatRGBA(.08f, .09f, .11f, .17f), true };
            break;
        case 5: // Neon Cyan: deep navy base, electric cyan edges; bright text keeps > 10:1 contrast, muted text > 5:1
            p = { h(0x04070d), h(0x08101a), h(0x0d1724), h(0x122137), h(0x1a2e4a), h(0x060c15), h(0x0a1626), h(0x16314d), h(0x25557d),
                  h(0xeafcff), h(0xa3d9ea), h(0x6fa9bf),
                  h(0xffd60a), h(0x00e5ff), h(0x39ff8a), h(0xff3d7f), h(0xb86bff), h(0xe3f6ff),
                  C::fromFloatRGBA(0.0f, 0.9f, 1.0f, .06f), C::fromFloatRGBA(0.0f, 0.9f, 1.0f, .13f), false };
            break;
        case 6: // Neon Magenta
            p = { h(0x0a050c), h(0x120a16), h(0x1a0f21), h(0x251430), h(0x341c43), h(0x0c0610), h(0x170c1f), h(0x3a1c4c), h(0x5d2c78),
                  h(0xfff0fc), h(0xe2acd8), h(0xb47dac),
                  h(0xffcc00), h(0x4dd8ff), h(0x3dffa0), h(0xff2d95), h(0xc46bff), h(0xf7e8f4),
                  C::fromFloatRGBA(1.0f, 0.2f, 0.8f, .06f), C::fromFloatRGBA(1.0f, 0.2f, 0.8f, .13f), false };
            break;
        case 7: // Neon Lime
            p = { h(0x050a06), h(0x0a120b), h(0x0f1a11), h(0x152418), h(0x1f3424), h(0x070d08), h(0x0d1a10), h(0x1f3e26), h(0x32653b),
                  h(0xeeffec), h(0xabe2a3), h(0x77af72),
                  h(0xffe600), h(0x00d9ff), h(0x6dff3d), h(0xff4d6a), h(0xc27bff), h(0xeaf7e7),
                  C::fromFloatRGBA(0.5f, 1.0f, 0.2f, .06f), C::fromFloatRGBA(0.5f, 1.0f, 0.2f, .13f), false };
            break;
    }
    {   // stream colours per theme (Transient magenta, Tonal sky); Neon Magenta swaps Transient to a violet-lilac so it stays apart from the theme's own magenta
        using C = juce::Colour; auto hx = [](uint32_t v) { return C(0xff000000u | v); };
        switch (sanitizeThemeIndex(idx)) {
            default:
            case 0: p.trans = hx(0xff4fa3); p.tonal = hx(0x4cc2ff); break;
            case 1: p.trans = hx(0xf2559c); p.tonal = hx(0x38bdf8); break;
            case 2: p.trans = hx(0xff5aa8); p.tonal = hx(0x4cc2ff); break;
            case 3: p.trans = hx(0xff4fa3); p.tonal = hx(0x5ad1ff); break;
            case 4: p.trans = hx(0xd0207c); p.tonal = hx(0x0878b3); break;   // Daylight: darker, readable on light panels
            case 5: p.trans = hx(0xff3dac); p.tonal = hx(0x00e5ff); break;
            case 6: p.trans = hx(0xc58bff); p.tonal = hx(0x4dd8ff); break;
            case 7: p.trans = hx(0xff4fa3); p.tonal = hx(0x00d9ff); break;
        }
    }
    return p;
}

// Band colours: 24 fixed colours that avoid the role colours (Transient magenta, Tonal sky blue, combined yellow, dynamics mint green): red-orange, lime / olive,
// teal, indigo, violet, dark / pastel tones and silver. Neighbouring bands alternate between families.
inline juce::Colour bandColour(int i) {
    static const std::array<juce::uint32, 24> c = { 0xff6188ff, 0xffff9326, 0xff9df261, 0xffd573ff, 0xffff6459, 0xff57d9bf, 0xff72e667, 0xff9f80ff, 0xffff7940, 0xffbde645, 0xfff699ff, 0xff3d3df2,
        0xffcc9f52, 0xff69bfb8, 0xff8a39e6, 0xffd9415a, 0xffb2ff99, 0xffa6bcff, 0xffffc28c, 0xffc28dd9, 0xff97bf60, 0xffd98882, 0xffb2a1e6, 0xffe0e0e0 };
    i = juce::jlimit(0, fidiu::kNumBands - 1, i);
    return juce::Colour(c[(size_t) juce::jlimit(0, 23, i)]);
}

struct Fonts {
    juce::Typeface::Ptr regular, semi, bold, mono;
    Fonts() {
        // DM Sans (OFL), static instances 400 / 500 / 600 at opsz 14. The digits are TABULAR (equal advance, baked into the font files) and the 0 is the plain oval (no slash, no dot),
        // so values do not jitter while they change. Numbers use the Medium cut, as before they used the mono face.
        regular = juce::Typeface::createSystemTypefaceFor(BinaryData::DMSansRegular_ttf, BinaryData::DMSansRegular_ttfSize);
        semi    = juce::Typeface::createSystemTypefaceFor(BinaryData::DMSansMedium_ttf, BinaryData::DMSansMedium_ttfSize);
        bold    = juce::Typeface::createSystemTypefaceFor(BinaryData::DMSansSemiBold_ttf, BinaryData::DMSansSemiBold_ttfSize);
        mono    = semi;
        if (regular == nullptr || semi == nullptr || bold == nullptr) fidiuTrace("fonts: DM Sans REJECTED by the OS (using system font)");
        // a typeface that the OS rejects must never leave a null pointer behind (every text draw would dereference it): fall back to the system default
        // A typeface object can exist and still be unusable (the OS accepted the data but cannot build a face from it): the first text measure / glyph outline then dereferences null inside JUCE.
        // Exercise every embedded face once under an SEH guard (width, ascent, glyph outlines); anything that faults or is empty is replaced by the system default font.
        struct Probe { juce::Typeface::Ptr t; bool ok = false; };
        auto usable = [](juce::Typeface::Ptr t) {
            if (t == nullptr) return false;
            Probe pr; pr.t = t;
            const bool ran = fidiuGuardedCall([](void* c) {
                auto& p = *static_cast<Probe*>(c);
                juce::Font f(juce::FontOptions(p.t).withHeight(14.0f));
                const float w = f.getStringWidthFloat("0.1 Hz dB");
                const float a = f.getAscent();
                juce::GlyphArrangement ga; ga.addLineOfText(f, "0Hz", 0.0f, 0.0f);
                juce::Path path; ga.createPath(path);
                p.ok = w > 1.0f && a > 1.0f && !path.isEmpty();
            }, &pr);
            return ran && pr.ok;
        };
        auto safe = [&usable](juce::Typeface::Ptr& t) {
            if (!usable(t)) { fidiuTrace("fonts: embedded face unusable, system default used"); t = juce::Typeface::createSystemTypefaceFor(juce::Font(juce::FontOptions(14.0f))); }
        };
        safe(regular); safe(semi); safe(bold);
        mono = semi;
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
