#include "KeyboardView.h"

namespace vs
{

namespace
{
bool isNaturalKey (int midi)
{
    switch (((midi % 12) + 12) % 12)
    {
        case 0: case 2: case 4: case 5: case 7: case 9: case 11: return true;
        default: return false;
    }
}

constexpr juce::int64 pressHoldMs = 180;
}

KeyboardView::KeyboardView (AnalysisEngine& engine) : analysisEngine (engine)
{
    startTimerHz (10);
}

void KeyboardView::timerCallback()
{
    if (pressedMidi >= 0 && juce::Time::getMillisecondCounter() - pressedAt >= pressHoldMs)
        pressedMidi = -1;

    repaint();
}

double KeyboardView::plotHeight() const
{
    return juce::jmax (1.0, static_cast<double> (getHeight() - LongTermView::timeAxisHeight));
}

std::vector<int> KeyboardView::whiteKeys() const
{
    const auto& scale = analysisEngine.getFrequencyScale();
    auto concertA = scale.getSettings().concertPitchA;

    auto lowMidi = static_cast<int> (std::floor (FrequencyScale::frequencyToMidi (scale.getLowHz(), concertA)));
    auto highMidi = static_cast<int> (std::ceil (FrequencyScale::frequencyToMidi (scale.getHighHz(), concertA)));

    std::vector<int> keys;

    for (auto midi = highMidi; midi >= lowMidi; --midi)
        if (isNaturalKey (midi))
            keys.push_back (midi);

    return keys;
}

void KeyboardView::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    auto height = static_cast<float> (plotHeight());

    g.fillAll (juce::Colours::black);

    auto keys = bounds.withHeight (height);
    auto keyStrip = keys.withWidth (static_cast<float> (keyWidth));
    auto nameStrip = keys.withLeft (keys.getX() + static_cast<float> (keyWidth));

    g.setColour (juce::Colour::fromFloatRGBA (0.16f, 0.16f, 0.17f, 1.0f));
    g.fillRect (bounds.withHeight (height));
    g.setColour (juce::Colours::white);
    g.fillRect (keys);

    const auto& scale = analysisEngine.getFrequencyScale();
    auto concertA = scale.getSettings().concertPitchA;
    auto white = whiteKeys();
    auto band = static_cast<float> (plotHeight() / static_cast<double> (jmax (1, static_cast<int> (white.size()))));

    auto pitch = analysisEngine.getPitchResult();
    auto highlight = pitch.valid ? static_cast<int> (std::round (FrequencyScale::frequencyToMidi (pitch.frequencyHz, concertA)))
                                 : -1;

    for (size_t i = 0; i < white.size(); ++i)
    {
        auto yTop = static_cast<float> (i) * band;
        auto yBottom = yTop + band;
        auto midi = white[i];

        if (midi == highlight || midi == pressedMidi)
        {
            g.setColour (midi == pressedMidi ? juce::Colour (190, 190, 196)
                                             : juce::Colour::fromFloatRGBA (0.85f, 0.15f, 0.15f, 1.0f));
            g.fillRect (keys.getX(), yTop, keys.getWidth(), yBottom - yTop);
        }

        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.drawHorizontalLine (static_cast<int> (yTop), keys.getX(), keys.getRight());

        auto name = scale.frequencyToNoteName (FrequencyScale::midiToFrequency (midi, concertA));
        auto isOctave = ((midi % 12) + 12) % 12 == 0;

        g.setColour (isOctave ? juce::Colours::black : juce::Colours::black.withAlpha (0.8f));
        g.setFont (juce::Font (isOctave ? 8.0f : 7.5f, isOctave ? juce::Font::bold : juce::Font::plain));
        g.drawText (name,
                    juce::Rectangle<float> (static_cast<float> (keyWidth), yTop - 2.0f,
                                            static_cast<float> (nameWidth) - 1.0f, band + 4.0f),
                    juce::Justification::centredRight, false);
    }

    auto tabHeight = band * 0.52f;

    for (size_t i = 0; i + 1 < white.size(); ++i)
    {
        if (white[i] - white[i + 1] != 2)
            continue;

        auto midi = white[i] - 1;
        auto yTop = static_cast<float> (i + 1) * band - tabHeight * 0.5f;

        g.setColour (midi == highlight ? juce::Colour::fromFloatRGBA (0.85f, 0.15f, 0.15f, 1.0f)
                                       : (midi == pressedMidi ? juce::Colour (70, 70, 76)
                                                              : juce::Colours::black));
        g.fillRect (keyStrip.getX(), yTop, static_cast<float> (keyWidth), tabHeight);
    }

    g.setColour (juce::Colours::black.withAlpha (0.8f));
    g.drawVerticalLine (getWidth() - 1, 0.0f, height);
}

void KeyboardView::mouseDown (const juce::MouseEvent& e)
{
    if (e.position.y >= static_cast<float> (plotHeight()))
        return;

    auto white = whiteKeys();

    if (white.empty())
        return;

    auto band = plotHeight() / static_cast<double> (white.size());
    auto index = juce::jlimit (static_cast<size_t> (0), white.size() - 1,
                               static_cast<size_t> (static_cast<double> (e.position.y) / band));
    auto midi = white[index];

    if (e.position.x < static_cast<float> (keyWidth)
        && index + 1 < white.size() && white[index] - white[index + 1] == 2)
    {
        if (std::abs (static_cast<double> (e.position.y) - static_cast<double> (index + 1) * band) <= band * 0.26)
            midi = white[index] - 1;
    }

    analysisEngine.playReferencePitch (midi);
    pressedMidi = midi;
    pressedAt = juce::Time::getMillisecondCounter();
    repaint();
}

} // namespace vs
