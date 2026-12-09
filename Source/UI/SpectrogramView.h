#pragma once

#include "../Engine/AnalysisEngine.h"
#include "UiScale.h"

namespace vs
{

/** Centre pane: time on X, frequency on Y, colour = intensity in dB. */
class SpectrogramView   : public juce::Component,
                          public juce::Timer,
                          public juce::ChangeListener
{
public:
    explicit SpectrogramView (AnalysisEngine& engine);
    ~SpectrogramView() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

    double getVisibleSeconds() const   { return visibleSeconds; }
    void setVisibleSeconds (double seconds);

    /** Where the shown window starts, in seconds of the document. 选择可视区域 turns the window into
        a region, and the window can be zoomed out past the ten seconds it opens at, so the caller
        caps the length rather than this pane deciding what a region may be. */
    double getViewOriginSeconds() const   { return viewOriginSeconds; }

    /** Moves the shown window onto the playhead. The timer refuses to do that while paused, so an
        explicit jump has to ask for it. */
    void followCursor();

    /** VoceVista opens a file on a ten-second window; the axis strip below the plot moves it. */
    static constexpr double defaultVisibleSeconds = 10.0;

    /** A file too short to fill that window is still shown on a window rather than on its own
        length: anything up to this long opens on a window of exactly this, so a two-second take
        does not get an axis squeezed down to two seconds. */
    static constexpr double shortVisibleSeconds = 5.0;

    /** 增加滤波器: the next press inside the plot draws a band instead of moving the cursor, and the
        band reaches the engine only when the pointer is let go -- which is what lets the menu refuse
        a second one until this one is settled. */
    void awaitFilterDrag()            { awaitingFilter = true; repaint(); }
    bool isAwaitingFilter() const     { return awaitingFilter; }

    /** The right click. The whole 编辑与标记 menu belongs to the window -- it is the same menu the
        bar shows, with the same greyed items -- so this pane only says that a right click landed
        inside the plot and lets the window put the menu up. */
    std::function<void()> editMenuRequested;

    /** The band along the bottom holding the time scale. Shared with the other panes' bottom axes
        through UiScale.h so the frequency column lines up to the pixel; see there. */
    static constexpr int timeAxisHeight = bottomAxisHeight;

    /** The factor every fixed measure here is multiplied by; see UiScale.h. */
    void setChrome (double factor)   { chrome = factor; }

private:
    /** A measure written against the 1080p reference, taken at the current scale. */
    float px (double reference) const   { return static_cast<float> (reference * chrome); }

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;

    juce::Rectangle<float> getPlotArea() const;
    void renderVisibleRegion (SpectrogramData& data, const ColorMap& map, int firstColumn, int numColumns);
    void drawTimeAxis (juce::Graphics&, juce::Rectangle<float> area);
    void drawPitchContour (juce::Graphics&, juce::Rectangle<float> plot, SpectrogramData& data, int firstColumn);
    void panTo (int x);

    /** Where a press lands as far as the filters are concerned: an edge to pull, a band to slide,
        or neither -- in which case the pointer belongs to the cursor and the pan as before.
        `creating` is the state a drag armed by 增加滤波器 runs in, not a hit test result. */
    enum class FilterHit  { none, upper, lower, inside, creating };
    FilterHit hitTestFilter (int y, juce::Rectangle<float> plot, int& index) const;
    void drawFilterBands (juce::Graphics&, juce::Rectangle<float> plot);
    /** VoceVista puts a close box on the top-right corner of the band. One place works that corner
        out, because the click has to be judged against exactly what was drawn. */
    juce::Rectangle<float> filterCloseRect (float bandTop, juce::Rectangle<float> plot) const;
    void paintFilterClose (juce::Graphics&, float bandTop, juce::Rectangle<float> plot, float strength) const;
    /** Which band's close box the pointer is on, or -1 for none. */
    int filterCloseAt (juce::Point<float> position, juce::Rectangle<float> plot) const;
    /** Everything the switched-on filters do not pass, veiled where the frequency axis runs upward. */
    void drawFilterMask (juce::Graphics&, juce::Rectangle<float> plot);
    /** The marked region, shaded, and a line at each marker -- a lone marker is still the line the
        next one will be measured against. */
    void drawRegion (juce::Graphics&, juce::Rectangle<float> plot);
    /** The axis's own 0..1 position of a pixel row, 0 at the bottom: dragging in those terms is
        what lets a band keep its musical width on a log axis instead of its pixel height. */
    static double normalisedAt (int y, juce::Rectangle<float> plot);
    void updateFilterCursor (const juce::MouseEvent&);

    AnalysisEngine& analysisEngine;
    juce::Image renderCache;
    juce::uint64 lastRenderedVersion = 0;
    juce::Rectangle<int> lastRenderedBounds;

    /** What the left button is doing: nothing, moving the cursor, or moving the shown window. */
    enum class ViewDrag  { none, seek, window };
    ViewDrag drag = ViewDrag::none;

    bool awaitingFilter = false;
    /** What the pointer holds, which band, and where the press started -- all in the axis's 0..1
        space, so a drag reads the same whichever way the frequency axis is scaled. */
    FilterHit filterDrag = FilterHit::none;
    int filterDragIndex = -1;
    double filterDragStart = 0.0;
    double filterDragLower = 0.0, filterDragUpper = 0.0;

    double visibleSeconds = defaultVisibleSeconds;
    double viewOriginSeconds = 0.0;
    /** The document the window was last scrolled for; a different one means the time window has to
        move to the playhead that came back with it. */
    juce::File shownFile;

    double chrome = 1.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SpectrogramView)
};

} // namespace vs
