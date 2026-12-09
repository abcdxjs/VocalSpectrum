#pragma once

#include "../AppSettings.h"

namespace vs
{

/** dB -> ARGB lookup table, rebuilt whenever the Colormap Editor settings change. */
class ColorMap
{
public:
    static constexpr int lutSize = 1024;

    void update (const ColorMapSettings& settings);

    float getDbMin() const  { return dbMin; }
    float getDbMax() const  { return dbMax; }

    /** Normalises a dB value into 0..1 across the displayed dynamic range. */
    float normalise (float dB) const   { return jlimit (0.0f, 1.0f, (dB - dbMin) / (dbMax - dbMin)); }

    juce::uint32 argbAt (float normalised) const;
    juce::Colour colourAt (float normalised) const  { return juce::Colour (argbAt (normalised)); }
    juce::uint32 argbForDb (float dB) const         { return argbAt (normalise (dB)); }

    /** The trace drawn over the long-term columns. It is not part of the ramp, but it is decided by
        the same settings struct, so it travels with it rather than needing a channel of its own. */
    bool isPitchLineVisible() const     { return current.pitchLineVisible; }
    juce::Colour getPitchLineColour() const  { return current.pitchLineColour; }

private:
    juce::Colour sampleRamp (float normalised) const;
    static juce::uint32 voceColourAt (float normalised);

    ColorMapSettings current;
    juce::uint32 lut[lutSize] = {};
    float dbMin = -69.0f;
    float dbMax = -9.0f;
};

} // namespace vs
