#pragma once

#include <functional>

#include "../Engine/AnalysisEngine.h"

namespace vs
{

/** Right pane: single-frame magnitude spectrum, with the tracked pitch read-out in the lower-left
    corner.

    Two ways to draw it, because VoceVista offers both:
    - upright (the older pane): frequency runs left to right along the bottom, the dB scale sits in
      a grey bar on the left edge and is also the handle that drags the displayed level;
    - horizontal (VoceVista's default): the pane is turned on its side so its frequency axis is the
      one the long-term pane already uses -- high at the top, shared down to the last pixel -- with
      the level growing from the left edge and its dB scale in the bottom band. */
class SpectrumView   : public juce::Component,
                       public juce::Timer
{
public:
    explicit SpectrumView (AnalysisEngine& engine);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;    void mouseDrag (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

    /** Receives the dB value that belongs at the top of the scale while the bar is dragged. */
    std::function<void (float newDbTop)> dbTopChanged;

    /** VoceVista's default orientation: lie along the long-term pane's frequency axis. */
    void setHorizontal (bool on)
    {
        if (horizontal != on)
        {
            horizontal = on;
            repaint();
        }
    }

    /** The intensity scale -- the grey bar down the left edge upright, the band along the bottom
        lying down. VoceVista lets it be switched off, and it is the same thing as the drag handle
        for the displayed level, so switching it off takes the handle with it: the curve then fills
        the room the scale used to hold. */
    void setShowIntensityScale (bool show)
    {
        if (intensityScaleVisible != show)
        {
            intensityScaleVisible = show;
            repaint();
        }
    }

    bool isShowingIntensityScale() const  { return intensityScaleVisible; }

    /** The 1080p reference measures; setChrome scales them on a wider canvas. */
    static constexpr int dbAxisWidth = 52;
    static constexpr int frequencyAxisHeight = 20;

    /** The factor every fixed measure here is multiplied by; see UiScale.h. */
    void setChrome (double factor)   { chrome = factor; }

private:
    void timerCallback() override;
    juce::Rectangle<float> getPlotArea() const;

    /** Where the displayed level is dragged from: the dB scale itself, which is the grey bar down
        the left edge upright and the band along the bottom lying down. Both the press and the
        cursor ask this, so the two can never disagree about where the handle is. */
    bool isOverLevelHandle (juce::Point<int>) const;

    /** A measure written against the 1080p reference, taken at the current scale. */
    float px (double reference) const   { return static_cast<float> (reference * chrome); }

    /** Reduces the analysis rows to one level per position along the frequency axis, in place. */
    void poolRowsAlongFrequency (const juce::Array<float>& rows, int numSteps);

    /** Turns a pixel on the frequency axis and a pixel on the level axis into a screen point, which
        is the one thing that differs between the two orientations. */
    juce::Point<float> pointAt (float frequencyPixel, float levelPixel) const;

    /** The curve's edge, one polygon per contiguous group of steps: up the left skirt, along the
        envelope, back down the right skirt. `frequencyAt` and `levelAt` are the pane's two mappers. */
    void addEnvelopeOutline (juce::Path& path, float dbBottom,
                             const std::function<float (float)>& frequencyAt,
                             const std::function<float (float)>& levelAt) const;

    void drawFilterMask (juce::Graphics&, juce::Rectangle<float> plot);

    /** The four-line box in the lower-left corner: "Pitch:" on the column the tracked f0 falls on,
        "Cursor:" everywhere else the pointer goes. */
    void drawInfoBox (juce::Graphics& g, juce::Rectangle<float> plot, const juce::String& title,
                      const juce::String& note, const juce::String& frequency,
                      const juce::String& level) const;

    AnalysisEngine& analysisEngine;
    juce::Array<float> rows;
    juce::Array<float> frequencyLevels;

    /** Where the pointer sits inside the plot, which is what turns the box into "Cursor:". */
    juce::Point<int> cursorPoint;
    bool cursorInside = false;

    /** Whether the intensity scale is drawn. See setShowIntensityScale. */
    bool intensityScaleVisible = true;

    /** One row or one column of pixels, one per position along the level axis: the dB ramp every
        strip of the curve blits a slice out of. Pixel 0 is the top of the scale, so the slice a
        curve reaches is taken from whichever end of the axis that curve's level sits at. */
    juce::Image rampImage;

    bool horizontal = false;

    bool draggingDbBar = false;
    float dragStartPosition = 0.0f;   // along whichever axis carries the level
    float dragStartDbTop = 0.0f;

    double chrome = 1.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SpectrumView)
};

} // namespace vs
