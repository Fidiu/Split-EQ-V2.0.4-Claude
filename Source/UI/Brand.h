#pragma once
// Fidiu Audio "split" mark: a rounded tile divided diagonally - transient spikes (amber) on one side, tonal sine (sky) on the other.
#include "Widgets.h"
namespace fidiu::ui {
inline void drawSplitLogo(juce::Graphics& g, juce::Rectangle<float> r) {
    const auto& p = pal(); const float rad = r.getWidth() * 0.26f;
    juce::Path tile; tile.addRoundedRectangle(r, rad);
    g.setColour(juce::Colour(0xff0f0d14)); g.fillPath(tile);
    // Transient half (left of the diagonal)
    juce::Path left, right; const auto a = r.getTopRight().translated(-r.getWidth() * 0.34f, 0), b = r.getBottomLeft().translated(r.getWidth() * 0.34f, 0);
    left.startNewSubPath(r.getTopLeft()); left.lineTo(a); left.lineTo(b); left.lineTo(r.getBottomLeft()); left.closeSubPath();
    right.startNewSubPath(a); right.lineTo(r.getTopRight()); right.lineTo(r.getBottomRight()); right.lineTo(b); right.closeSubPath();
    auto drawIn = [&](const juce::Path& half, juce::Colour c, bool transient) {
        juce::Graphics::ScopedSaveState s(g);
        g.setColour(c.withAlpha(0.16f)); g.fillPath(half);
        g.setColour(c); const float w = r.getWidth(), h = r.getHeight(), cy = r.getCentreY();
        juce::Path sig;
        if (transient) { // impulse spikes with decay
            const float x0 = r.getX() + w * 0.14f; sig.startNewSubPath(x0, cy + h * 0.18f); sig.lineTo(x0 + w * 0.10f, cy - h * 0.30f); sig.lineTo(x0 + w * 0.18f, cy + h * 0.22f); sig.lineTo(x0 + w * 0.26f, cy - h * 0.10f); sig.lineTo(x0 + w * 0.32f, cy + h * 0.12f);
        } else {
            const float x0 = r.getX() + w * 0.52f; sig.startNewSubPath(x0, cy + h * 0.10f);
            for (int i = 0; i <= 16; ++i) { const float t = (float) i / 16.0f; sig.lineTo(x0 + t * w * 0.34f, cy + h * 0.10f - std::sin(t * juce::MathConstants<float>::twoPi) * h * 0.20f); }
        }
        g.strokePath(sig, juce::PathStrokeType(juce::jmax(1.3f, w * 0.07f), juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    };
    // clip everything to the tile with a proper path clip
    {   juce::Graphics::ScopedSaveState s(g); g.reduceClipRegion(tile);
        drawIn(left, p.amber, true); drawIn(right, p.sky, false);
        g.setColour(juce::Colours::white.withAlpha(0.85f)); g.drawLine(a.x, a.y, b.x, b.y, juce::jmax(1.2f, r.getWidth() * 0.05f)); }
    g.setColour(juce::Colours::white.withAlpha(0.14f)); g.drawRoundedRectangle(r.reduced(0.5f), rad, 1.0f);
}
} // namespace fidiu::ui
