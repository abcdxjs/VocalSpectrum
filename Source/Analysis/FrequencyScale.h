#pragma once

#include "../AppSettings.h"

namespace vs
{

/** A MIDI number written out in the chosen notation: 69 is "A4" in scientific and "a'" in
    Helmholtz. Every note name on screen comes through here, so the settings window's notation
    choice reaches the pitch readout and the keyboard's labels at the same time. */
juce::String noteNameForMidi (int midi, FrequencyScaleSettings::Notation notation, bool preferFlats = false);

/** Maps between frequency, screen rows and note names, honouring the log/linear choice. */
class FrequencyScale
{
public:
    void update (const FrequencyScaleSettings& settings);

    const FrequencyScaleSettings& getSettings() const  { return current; }

    double getLowHz() const   { return current.lowFrequencyHz; }
    double getHighHz() const  { return current.highFrequencyHz; }

    /** 0 = bottom of the plot, 1 = top of the plot. */
    double normalisedToFrequency (double t) const;
    double frequencyToNormalised (double hz) const;

    double yToFrequency (double yInPlot, double plotHeight) const;
    double frequencyToY (double hz, double plotHeight) const;

    static double midiToFrequency (double midiNote, double concertA);
    static double frequencyToMidi (double hz, double concertA);

    /** e.g. "B4" for 492 Hz with A4 = 440 Hz in scientific notation. */
    juce::String frequencyToNoteName (double hz, bool preferFlats = false) const;

    /** Signed cents away from the nearest semitone. */
    double frequencyToCents (double hz) const;

    /** Whole-semitone grid lines drawn behind the spectrogram. */
    void drawBackgroundGrid (juce::Graphics& g, juce::Rectangle<float> plotArea) const;

private:
    FrequencyScaleSettings current;
};

} // namespace vs
