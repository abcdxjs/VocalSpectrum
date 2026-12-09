#include "ColorMap.h"

#include "VoceColourTable.h"

namespace vs
{

void ColorMap::update (const ColorMapSettings& settings)
{
    current = settings;

    std::sort (current.controlPoints.begin(), current.controlPoints.end(),
               [] (const ColorMapSettings::ControlPoint& a, const ColorMapSettings::ControlPoint& b)
               {
                   return a.position < b.position;
               });

    for (int i = 0; i < lutSize; ++i)
    {
        auto t = static_cast<float> (i) / static_cast<float> (lutSize - 1);
        lut[i] = settings.useVoceColourTable ? voceColourAt (t)
                                            : static_cast<juce::uint32> (sampleRamp (t).getARGB());
    }

    dbMin = settings.getRangeStartDb();
    dbMax = settings.getRangeEndDb();
}

/*  VoceVista looks its ramp up by 8-bit intensity, so the nearest entry is the whole of the
    sampling: spreading the 256 colours over the 1024-entry table by interpolation would smooth
    out the very steps that make its spectrogram look the way it does. */
juce::uint32 ColorMap::voceColourAt (float normalised)
{
    auto index = jlimit (0, 255, roundToInt (normalised * 255.0f));
    return voceColourTable[index];
}

juce::Colour ColorMap::sampleRamp (float normalised) const
{
    const auto& points = current.controlPoints;

    if (points.empty())
        return juce::Colours::black;

    if (normalised <= points.front().position)
        return points.front().colour;

    if (normalised >= points.back().position)
        return points.back().colour;

    for (size_t i = 1; i < points.size(); ++i)
    {
        if (normalised <= points[i].position)
        {
            const auto& lo = points[i - 1];
            const auto& hi = points[i];
            auto span = hi.position - lo.position;

            if (span <= 0.0f)
                return hi.colour;

            auto t = jlimit (0.0f, 1.0f, (normalised - lo.position) / span);

            // Interpolating in HSL keeps the ramp saturated; a straight RGB lerp muddies the blue->cyan knee.
            auto h0 = lo.colour.getHue(), h1 = hi.colour.getHue();

            if (std::abs (h1 - h0) > 0.5f)    // take the short way round the colour wheel
                h0 += h1 > h0 ? 1.0f : -1.0f;

            auto hue   = juce::jmap (t, h0, h1);
            auto sat   = juce::jmap (t, lo.colour.getSaturation(), hi.colour.getSaturation());
            auto lum   = juce::jmap (t, lo.colour.getLightness(),  hi.colour.getLightness());
            auto alpha = juce::jmap (t, static_cast<float> (lo.colour.getAlpha()),
                                        static_cast<float> (hi.colour.getAlpha()));

            hue = hue < 0.0f ? hue + 1.0f : (hue > 1.0f ? hue - 1.0f : hue);

            return juce::Colour::fromHSL (hue, sat, lum, alpha);
        }
    }

    return points.back().colour;
}

juce::uint32 ColorMap::argbAt (float normalised) const
{
    auto index = jlimit (0, lutSize - 1, roundToInt (normalised * static_cast<float> (lutSize - 1)));
    return lut[index];
}

} // namespace vs
