// The 19 numbered colours (shared with the AUv3:2 app). Each instance takes one as
// its accent; people refer to them by number, never by name.
#pragma once

#include <juce_graphics/juce_graphics.h>

#include <cstdint>
#include <functional>

namespace NumberedColours
{
constexpr int count = 19;
constexpr uint32_t argb[count] = { 0xffb9ee73, 0xff9ed27b, 0xff83b77e, 0xff6a9b7f, 0xff51817e, 0xff3a667a, 0xff254c75,
                                   0xff14306e, 0xff393283, 0xff5c338f, 0xff7f3391, 0xffa23488, 0xffc23776, 0xffdb435b,
                                   0xffed5935, 0xfff07902, 0xffea9a01, 0xffe2b607, 0xffd2d32f };

// the selection's default: the track colour moved on by the distance from green (2) to red (14)
constexpr int opposite = 12;
// the loop brackets' default: six numbers before the track's
constexpr int loopStep = -6;

inline int wrap (int n) { return ((n - 1) % count + count) % count + 1; } // any int -> 1..19
inline juce::Colour colour (int n) { return juce::Colour (argb[wrap (n) - 1]); }
// the number of an exact palette colour, 0 if it isn't one
inline int numberOf (uint32_t c)
{
    for (int i = 0; i < count; ++i)
        if ((argb[i] & 0xffffff) == (c & 0xffffff)) return i + 1;
    return 0;
}
// black or white, whichever has more contrast on the swatch (WCAG luminance)
inline juce::Colour textOn (juce::Colour c)
{
    auto lin = [] (float v) { return v <= 0.03928f ? v / 12.92f : std::pow ((v + 0.055f) / 1.055f, 2.4f); };
    const float l = 0.2126f * lin (c.getFloatRed()) + 0.7152f * lin (c.getFloatGreen()) + 0.0722f * lin (c.getFloatBlue());
    return (l + 0.05f) / 0.05f >= 1.05f / (l + 0.05f) ? juce::Colours::black : juce::Colours::white;
}
// a new instance: three steps on from the newest one (skipping two), or the next free colour after that
inline int forNewInstance (int newest, const std::function<bool (int)>& taken)
{
    int n = newest > 0 ? wrap (newest + 3) : 1;
    for (int i = 0; i < count; ++i, n = wrap (n + 1))
        if (! taken (n)) return n;
    return newest > 0 ? wrap (newest + 3) : 1; // all 19 in use
}
} // namespace NumberedColours
