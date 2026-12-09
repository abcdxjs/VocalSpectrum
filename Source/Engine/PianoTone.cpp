#include "PianoTone.h"

namespace vs
{

void renderPianoTone (int midiNote, double sampleRate, juce::AudioBuffer<float>& dest)
{
    auto freq = 440.0 * std::pow (2.0, (midiNote - 69) / 12.0);

    if (! std::isfinite (freq) || freq <= 0.0 || sampleRate <= 0.0)
        return;

    auto nyquist = sampleRate * 0.5;

    /*  Bass strings ring for seconds; the top of the keyboard is over in half of one. */
    auto seconds = juce::jlimit (0.6, 4.0, 700.0 / freq);
    auto numSamples = juce::roundToInt (seconds * sampleRate);

    if (numSamples <= 0)
        return;

    dest.setSize (1, numSamples, false, true, true);
    dest.clear();

    auto* out = dest.getWritePointer (0);
    auto twoPi = 2.0 * juce::MathConstants<double>::pi;

    /*  Stiff strings pull the octaves sharp apart, and the shorter the string the stiffer it is,
        so inharmonicity grows with the note instead of being one constant. */
    auto inharmonicity = 0.00012 * std::pow (2.0, (midiNote - 57) / 24.0);

    /*  Past 42% of Nyquist a partial folds back into the audible band as a dissonant alias, which
        is what made the top of the keyboard sizzle. */
    auto lastPartial = juce::jlimit (1, 16, static_cast<int> (0.42 * nyquist / freq));

    for (int n = 1; n <= lastPartial; ++n)
    {
        auto p = static_cast<double> (n);
        auto base = freq * p * std::sqrt (1.0 + inharmonicity * p * p);
        auto amplitude = std::pow (p, -0.9) * std::exp (-p / (1.6 * lastPartial));
        auto life = seconds / (1.0 + 0.18 * (p - 1.0));

        /*  The lowest partials are struck as a hair-detuned unison, the way a piano puts two
            strings on one note: the beating between them is most of the liveliness. */
        auto voices = n <= 6 ? 2 : 1;

        for (int v = 0; v < voices; ++v)
        {
            auto detune = voices == 2 ? (v == 0 ? -0.0011 : 0.0011) : 0.0;
            auto voiceGain = voices == 2 ? amplitude * 0.5 : amplitude;
            auto step = twoPi * base * (1.0 + detune) / sampleRate;
            auto decayStep = std::exp (-3.0 / (sampleRate * life));
            auto phase = 0.0;
            auto envelope = 1.0;

            for (int i = 0; i < numSamples; ++i)
            {
                out[i] += static_cast<float> (voiceGain * std::sin (phase) * envelope);

                phase += step;
                if (phase >= twoPi)
                    phase -= twoPi;

                envelope *= decayStep;
            }
        }
    }

    /*  The hammer: four milliseconds of noise, low-passed to a thump. Left white and loud it was a
        click that read as a fault rather than a strike. */
    auto hammer = juce::jmax (1, juce::roundToInt (0.004 * sampleRate));
    auto lpState = 0.0;

    for (int i = 0; i < hammer; ++i)
    {
        auto t = static_cast<double> (i) / sampleRate;
        lpState += 0.15 * (juce::Random::getSystemRandom().nextDouble() * 2.0 - 1.0 - lpState);
        out[i] += static_cast<float> (lpState * 0.5 * std::exp (-t / 0.0012));
    }

    /*  A struck string loses its first burst quickly and then coasts; one exponential per partial
        cannot do both, so the fast stage goes over the whole note. */
    for (int i = 0; i < numSamples; ++i)
        out[i] *= static_cast<float> (0.55 + 0.45 * std::exp (-static_cast<double> (i) / (sampleRate * 0.06)));

    auto peak = 0.0;

    for (int i = 0; i < numSamples; ++i)
        peak = juce::jmax (peak, std::abs (static_cast<double> (out[i])));

    if (peak <= 0.0)
        return;

    auto scale = 0.42 / peak;
    auto attack = juce::jmax (1, juce::roundToInt (0.002 * sampleRate));
    auto release = juce::jmax (1, juce::roundToInt (0.03 * sampleRate));

    for (int i = 0; i < numSamples; ++i)
    {
        /*  Only a two-millisecond ramp: a longer one softens the onset out of recognition, and the
            partials are already band-limited so there is no click left to hide. */
        auto ramp = i < attack ? 0.5 - 0.5 * std::cos (juce::MathConstants<double>::pi * i / attack) : 1.0;

        //  The buffer has to land on silence, or the last sample clicks when the note runs out.
        auto remaining = numSamples - i;

        if (remaining < release)
            ramp *= 0.5 + 0.5 * std::cos (juce::MathConstants<double>::pi * remaining / release);

        out[i] *= static_cast<float> (scale * ramp);
    }
}

} // namespace vs
