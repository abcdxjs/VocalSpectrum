#include "FrequencyScale.h"

namespace vs
{

void FrequencyScale::update (const FrequencyScaleSettings& settings)
{
    current = settings;
    current.lowFrequencyHz  = jmax (1.0, current.lowFrequencyHz);
    current.highFrequencyHz = jmax (current.lowFrequencyHz * 1.05, current.highFrequencyHz);
}

double FrequencyScale::normalisedToFrequency (double t) const
{
    t = juce::jlimit (0.0, 1.0, t);

    if (current.axis == FrequencyScaleSettings::Axis::linear)
        return current.lowFrequencyHz + t * (current.highFrequencyHz - current.lowFrequencyHz);

    return current.lowFrequencyHz * std::pow (current.highFrequencyHz / current.lowFrequencyHz, t);
}

double FrequencyScale::frequencyToNormalised (double hz) const
{
    if (current.axis == FrequencyScaleSettings::Axis::linear)
        return (hz - current.lowFrequencyHz) / (current.highFrequencyHz - current.lowFrequencyHz);

    return std::log (hz / current.lowFrequencyHz) / std::log (current.highFrequencyHz / current.lowFrequencyHz);
}

double FrequencyScale::yToFrequency (double yInPlot, double plotHeight) const
{
    if (plotHeight <= 0.0)
        return current.lowFrequencyHz;

    return normalisedToFrequency (1.0 - yInPlot / plotHeight);
}

double FrequencyScale::frequencyToY (double hz, double plotHeight) const
{
    return (1.0 - frequencyToNormalised (hz)) * plotHeight;
}

double FrequencyScale::midiToFrequency (double midiNote, double concertA)
{
    return concertA * std::pow (2.0, (midiNote - 69.0) / 12.0);
}

double FrequencyScale::frequencyToMidi (double hz, double concertA)
{
    if (hz <= 0.0)
        return 0.0;

    return 69.0 + 12.0 * std::log2 (hz / concertA);
}

double FrequencyScale::frequencyToCents (double hz) const
{
    auto midi = frequencyToMidi (hz, current.concertPitchA);
    return (midi - std::round (midi)) * 100.0;
}

juce::String noteNameForMidi (int midi, FrequencyScaleSettings::Notation notation, bool preferFlats)
{
    static const char* sharps[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    static const char* flats[]  = { "C", "Db",  "D", "Eb",  "E", "F", "Gb",  "G", "Ab",  "A", "Bb",  "B" };
    static const char* latin[]  = { "do", "do#", "re", "re#", "mi", "fa", "fa#", "sol", "sol#", "la", "la#", "si" };

    auto nameIndex = ((midi % 12) + 12) % 12;
    auto octave = midi / 12 - 1;

    if (notation == FrequencyScaleSettings::Notation::latin)
        return juce::String (latin[nameIndex]);

    auto letter = juce::String (preferFlats ? flats[nameIndex] : sharps[nameIndex]);

    if (notation != FrequencyScaleSettings::Notation::helmholtz)
        return letter + juce::String (octave);

    /*  Helmholtz names its octaves instead of numbering them, and the Chinese ladder is the same
        one: 大字组 C..B (scientific C2..B2) and 小字组 c..b (scientific C3..B3) carry no digit at
        all, and the digit only counts the groups away from those two -- 小字一组 c1 is middle C,
        大字一组 C1 sits a group under the great one. So the number is not the scientific octave. */
    static const char* supers[] = { "⁰", "¹", "²", "³", "⁴", "⁵", "⁶", "⁷", "⁸", "⁹" };
    static const char* subs[]   = { "₀", "₁", "₂", "₃", "₄", "₅", "₆", "₇", "₈", "₉" };

    if (octave >= 4)
        return letter.toLowerCase()
                 + juce::String (juce::CharPointer_UTF8 (supers[juce::jlimit (0, 9, octave - 3)]));

    if (octave <= 1)
        return letter.toUpperCase()
                 + juce::String (juce::CharPointer_UTF8 (subs[juce::jlimit (0, 9, 2 - octave)]));

    return octave == 3 ? letter.toLowerCase() : letter.toUpperCase();
}

juce::String FrequencyScale::frequencyToNoteName (double hz, bool preferFlats) const
{
    if (hz <= 0.0)
        return {};

    return noteNameForMidi (static_cast<int> (std::round (frequencyToMidi (hz, current.concertPitchA))),
                             current.notation, preferFlats);
}

void FrequencyScale::drawBackgroundGrid (juce::Graphics& g, juce::Rectangle<float> plotArea) const
{
    if (! current.drawNoteLinesOnBackground)
        return;

    auto lowest  = frequencyToMidi (current.lowFrequencyHz, current.concertPitchA);
    auto highest = frequencyToMidi (current.highFrequencyHz, current.concertPitchA);

    for (auto midi = std::ceil (lowest); midi <= highest; midi += 1.0)
    {
        auto hz = midiToFrequency (midi, current.concertPitchA);
        auto y = static_cast<float> (frequencyToY (hz, plotArea.getHeight())) + plotArea.getY();
        auto isOctave = (static_cast<int> (std::round (midi)) % 12) == 0;

        g.setColour (juce::Colours::white.withAlpha (isOctave ? 0.16f : 0.06f));
        g.drawHorizontalLine (static_cast<int> (y), plotArea.getX(), plotArea.getRight());
    }
}

} // namespace vs
