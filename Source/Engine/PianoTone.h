#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

namespace vs
{

/** Renders one piano-like note into a buffer.
    Nothing ships with samples, so the tone is a handful of slightly inharmonic partials, each
    decaying at its own rate, with a short hammer transient: enough of a piano to judge a
    reference pitch by ear. */
void renderPianoTone (int midiNote, double sampleRate, juce::AudioBuffer<float>& dest);

} // namespace vs
