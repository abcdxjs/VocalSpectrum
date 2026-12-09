#pragma once

#include "../Engine/AnalysisEngine.h"

namespace vs
{

/** Left strip: the keyboard VoceVista draws -- one equal band per white key, its name written on
    the face, and the frequency column beside it. That column, and only that column, is on the
    spectrogram's true axis.

    The two halves are switched separately, because VoceVista's own screenshots show the Hz column
    standing alone with no keys beside it: the column is the long-term pane's axis, so it keeps its
    place when the keyboard is switched off, and the keyboard keeps its when the column is switched
    off. With both off the strip has no width at all. */
class KeyboardView   : public juce::Component,
                       public juce::Timer
{
public:
    explicit KeyboardView (AnalysisEngine& engine);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

    /** The keys and the note names that go with them. */
    void setShowKeys (bool show)
    {
        if (showKeys != show)
        {
            showKeys = show;
            repaint();
        }
    }

    /** The frequency column that carries the long-term pane's axis. */
    void setShowFrequencyScale (bool show)
    {
        if (showFrequencyScale != show)
        {
            showFrequencyScale = show;
            repaint();
        }
    }

    bool isShowingKeys() const           { return showKeys; }
    bool isShowingFrequencyScale() const { return showFrequencyScale; }

    /** VoceVista's strip, measured off its screenshot: keys 42 px, the white face the names sit on
        another 26, then its frequency column -- 58 px there, kept narrower here. These are the
        1080p reference values; setChrome scales them on a wider canvas. */
    static constexpr int keyWidth = 42;
    static constexpr int nameWidth = 26;
    static constexpr int hzWidth = 46;

    /** How much room the strip needs at the current scale, for whoever lays it out. Only the parts
        switched on are counted, so a pane laid out against this never leaves a gap where a hidden
        half used to be. */
    int stripWidth() const;

    /** The factor every fixed measure here is multiplied by; see UiScale.h. */
    void setChrome (double factor)   { chrome = factor; }

private:
    void timerCallback() override;

    /** A measure written against the 1080p reference, taken at the current scale. */
    float px (double reference) const   { return static_cast<float> (reference * chrome); }

    /** The keyboard shares the spectrogram's frequency axis, which ends above the time-axis strip
        -- above the same strip grown the same way, or the two would drift apart on a wide canvas. */
    double axisHeight() const;

    /** The naturals the strip is divided between, highest first -- one equal band each. */
    std::vector<int> whiteKeys() const;

    /** The key a click leaves sunken, and when it springs back. */
    int pressedMidi = -1;
    juce::int64 pressedAt = 0;

    /** The narrow frequency column to the right of the keys, labelled the way its own is. */
    void drawFrequencyColumn (juce::Graphics&, juce::Rectangle<float> area, double plotHeight) const;

    AnalysisEngine& analysisEngine;
    double chrome = 1.0;
    bool showKeys = true;
    bool showFrequencyScale = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KeyboardView)
};

} // namespace vs
