#include "SpectrogramView.h"

namespace vs
{

namespace
{
/*  The narrowest band a drag is allowed to leave behind, on the axis's own 0..1 scale. Half a
    semitone on the logarithmic axis this app draws by default; below that the two edges fall inside
    one row of the analysis and the filter would only be shaving the top off it. */
constexpr double narrowestBand = 0.5 / 12.0 / 6.0;

/** How much white the marked region is given. VoceVista's selection is a pale wash over the
    picture rather than a change to it, so the trace and the harmonics stay readable under it. */
constexpr float regionShadeAlpha = 0.18f;

/** VoceVista's filter is a band across the picture with a handle at each end, and the handles are
    where the finger goes -- so they are drawn here too, and the same shape serves the band still
    under the pointer. `strength` is what a switched-off band is dimmed to. */
void paintFilterBand (juce::Graphics& g, juce::Rectangle<float> band, float strength)
{
    g.setColour (juce::Colours::white.withAlpha (strength * 0.09f));
    g.fillRect (band);

    g.setColour (juce::Colours::white.withAlpha (strength));
    g.drawLine (band.getX(), band.getY(), band.getRight(), band.getY(), 2.0f);
    g.drawLine (band.getX(), band.getBottom(), band.getRight(), band.getBottom(), 2.0f);
    g.drawLine (band.getX(), band.getY(), band.getX(), band.getBottom(), 1.0f);
    g.drawLine (band.getRight(), band.getY(), band.getRight(), band.getBottom(), 1.0f);

    for (auto y : { band.getY(), band.getBottom() })
        g.fillRect (band.withX (band.getX()).withWidth (9.0f).withY (y - 4.0f).withHeight (8.0f));
}
} // namespace

SpectrogramView::SpectrogramView (AnalysisEngine& engine) : analysisEngine (engine)
{
    analysisEngine.stateChanged.addChangeListener (this);
    startTimerHz (30);
}

SpectrogramView::~SpectrogramView()
{
    analysisEngine.stateChanged.removeChangeListener (this);
}

void SpectrogramView::changeListenerCallback (juce::ChangeBroadcaster*)
{
    lastRenderedBounds = {};
    repaint();
}

void SpectrogramView::resized()
{
    lastRenderedBounds = {};
    repaint();
}

juce::Rectangle<float> SpectrogramView::getPlotArea() const
{
    auto b = getLocalBounds().toFloat();
    return b.withTrimmedBottom (px (timeAxisHeight));
}

void SpectrogramView::setVisibleSeconds (double seconds)
{
    visibleSeconds = juce::jlimit (0.5, 600.0, seconds);
    viewOriginSeconds = juce::jlimit (0.0, jmax (0.0, analysisEngine.getDurationSeconds() - visibleSeconds),
                                      viewOriginSeconds);
    lastRenderedBounds = {};
    repaint();
}

/*  The timer follows the playhead only while audio is running, so that a paused view stays where
    the user left it. A jump is the opposite case: they asked to see the other end of the file, and
    on a long one the window is nowhere near it. */
void SpectrogramView::followCursor()
{
    auto duration = analysisEngine.getDurationSeconds();
    auto cursor = analysisEngine.getPositionSeconds();

    viewOriginSeconds = juce::jlimit (0.0, jmax (0.0, duration - visibleSeconds),
                                      cursor - visibleSeconds * 0.5);
    repaint();
}

void SpectrogramView::timerCallback()
{
    auto plot = getPlotArea();

    if (plot.getWidth() < 10.0f)
        return;

    if (analysisEngine.isLive())
    {
        const juce::ScopedLock sl (analysisEngine.getDataLock());

        /*  The newest column rides the right edge only once the pane is full; a recording that has
            just started has to begin at the left edge like any short file. Letting the origin fall
            below zero pushed the first seconds off to the left, where the axis labelled them with
            negative times and a click could not reach them. */
        viewOriginSeconds = juce::jmax (0.0, analysisEngine.getLiveData().getEndTime() - visibleSeconds);
    }
    else if (analysisEngine.hasFile () && analysisEngine.isTransportPlaying ())
    {
        /*  The window follows the playhead only while audio is actually running; a paused view
            stays where the user put it, otherwise panning to another part of the file snaps back. */
        auto cursor = analysisEngine.getPositionSeconds();
        auto duration = analysisEngine.getDurationSeconds();

        if (cursor < viewOriginSeconds || cursor > viewOriginSeconds + visibleSeconds)
        {
            viewOriginSeconds = cursor - visibleSeconds * 0.5;

            /*  The same hole panTo had: the cached picture is keyed on where it lands on screen and
                on the data's version, and once the file is fully analysed a sliding window changes
                neither -- so the pane kept blitting the slice it rendered before the jump while the
                trace over it was drawn from the columns the new window names. The two are only
                consistent if the picture is re-rendered by the jump itself. */
            lastRenderedBounds = {};
        }

        viewOriginSeconds = juce::jlimit (0.0, jmax (0.0, duration - visibleSeconds), viewOriginSeconds);
    }

    repaint();
}

void SpectrogramView::renderVisibleRegion (SpectrogramData& data, const ColorMap& map,
                                          int firstColumn, int numColumns)
{
    auto width = lastRenderedBounds.getWidth();
    auto height = lastRenderedBounds.getHeight();

    if (width <= 0 || height <= 0 || numColumns <= 0)
        return;

    renderCache = juce::Image (juce::Image::ARGB, width, height, true);
    juce::Image::BitmapData bd (renderCache, juce::Image::BitmapData::writeOnly);

    auto numRows = data.getNumRows();
    auto maxColumn = data.getNumColumns() - 1;

    for (int x = 0; x < width; ++x)
    {
        auto relative = firstColumn + static_cast<int> (static_cast<double> (x) * numColumns / width);
        auto* rows = data.getRows (juce::jlimit (0, maxColumn, relative));

        if (rows == nullptr)
            continue;

        for (int y = 0; y < height; ++y)
        {
            /*  Analysis row 0 is the lowest frequency; on screen it belongs at the bottom. */
            auto highRow = jlimit (0, numRows - 1,
                                   static_cast<int> (static_cast<double> (height - 1 - y) * numRows / height));
            auto lowRow = juce::jmax (highRow - 1,
                                      jlimit (0, numRows - 1,
                                              static_cast<int> (static_cast<double> (height - 2 - y) * numRows / height)));

            /*  A texture filter averages the colours that fall inside a pixel, not the decibels, so
                that is what is done here: a comb of bright noise rows and the black between them
                lands on a dimmer blue, which is the colour VoceVista's quiet regions measure.

                Tried widening this window to +/- 6 rows to stretch the lines out to VoceVista's
                width, both as a triangular mean and as a per-channel maximum, and both are worse:
                the mean took H3 from 233 down to 143 and left H5 and above with no hot pixels at
                all (the harmonics up there are one row wide, so blending them with the black around
                them is the "high frequencies too faint" failure again), and the maximum turned every
                line into a 30-47 px bright bar with the quiet area reading 255. VoceVista's wide
                dim skirt is not something a display filter can produce from our rows. */
            double sumA = 0.0, sumR = 0.0, sumG = 0.0, sumB = 0.0;
            auto counted = 0;

            for (auto row = lowRow; row <= highRow; ++row)
            {
                auto db = rows[juce::jlimit (0, numRows - 1, row)];

                // VoceVista leaves everything under the displayed range as the black panel rather
                // than painting the ramp's floor colour into it. Nothing is painted at all there:
                // the picture is drawn on the note grid, so an area it has nothing to say about
                // stays the grid rather than a black that covers it.
                auto argb = db < map.getDbMin() ? static_cast<juce::uint32> (0x00000000)
                                                : map.argbForDb (db);

                sumA += static_cast<double> ((argb >> 24) & 0xff);
                sumR += static_cast<double> ((argb >> 16) & 0xff);
                sumG += static_cast<double> ((argb >> 8) & 0xff);
                sumB += static_cast<double> (argb & 0xff);
                ++counted;
            }

            auto mean = [sumA, sumR, sumG, sumB, counted] (double sum)
            {
                return static_cast<juce::uint32> (sum / static_cast<double> (jmax (1, counted)));
            };

            *reinterpret_cast<juce::uint32*> (reinterpret_cast<char*> (bd.data)
                                              + static_cast<ptrdiff_t> (y) * bd.lineStride
                                              + static_cast<ptrdiff_t> (x) * bd.pixelStride)
                = (mean (sumA) << 24) | (mean (sumR) << 16) | (mean (sumG) << 8) | mean (sumB);
        }
    }
}

void SpectrogramView::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    auto plot = getPlotArea();

    g.fillAll (juce::Colours::black);

    if (plot.getWidth() < 10.0f || plot.getHeight() < 10.0f)
        return;

    analysisEngine.getFrequencyScale().drawBackgroundGrid (g, plot);

    auto& data = analysisEngine.getActiveData();
    const auto& map = analysisEngine.getColorMap();

    /*  The window belongs to the document it was scrolled for, and nothing else moves it when the
        document changes: the cached pass hands the playhead back where it was left, but a window
        still sitting on the previous file puts that playhead outside the picture -- where this pane
        does not draw it at all -- so coming back looked like the position had been thrown away. */
    auto shown = analysisEngine.getCurrentFile();

    if (shown != shownFile)
    {
        shownFile = shown;
        viewOriginSeconds = juce::jlimit (0.0, jmax (0.0, analysisEngine.getDurationSeconds() - visibleSeconds),
                                          analysisEngine.getPositionSeconds() - visibleSeconds * 0.5);
    }

    auto firstTime = viewOriginSeconds;

    {
        const juce::ScopedLock sl (analysisEngine.getDataLock());

        /*  Columns exist only for the time that was actually analysed, so the picture has to land in
            that slice of the window. Painting it across the whole pane made a recording that had just
            started claim the full ten seconds, and the axis then labelled times the picture did not
            hold -- which is also why clicking near the left edge moved the playhead somewhere else. */
        auto dataStart = juce::jmax (firstTime, data.getStartTime());
        auto dataEnd = juce::jmin (firstTime + visibleSeconds, data.getEndTime());
        auto firstColumn = data.indexOfTime (dataStart);
        auto lastColumn = data.indexOfTime (dataEnd);
        auto dest = plot;

        if (firstColumn >= 0 && lastColumn > firstColumn)
        {
            auto numColumns = lastColumn - firstColumn + 1;

            dest = plot.withLeft (plot.getX() + static_cast<float> ((dataStart - firstTime) / visibleSeconds) * plot.getWidth())
                       .withRight (plot.getX() + static_cast<float> ((dataEnd - firstTime) / visibleSeconds) * plot.getWidth());

            auto destInt = dest.toNearestInt();

            if (destInt != lastRenderedBounds || data.getVersion() != lastRenderedVersion)
            {
                lastRenderedBounds = destInt;
                lastRenderedVersion = data.getVersion();
                renderVisibleRegion (data, map, firstColumn, numColumns);
            }
        }
        else
        {
            // Nothing in this window: the cache has to go with it, or a closed file keeps painting.
            lastRenderedBounds = {};
            renderCache = {};
        }

        if (renderCache.isValid())
        {
            /*  JUCE scales a drawImage by the alpha of the *current* fill colour, and the note grid
                above leaves a 6% white fill behind -- without resetting it the whole spectrogram
                paints at 6% brightness. */
            g.setColour (juce::Colours::white);
            g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality);
            g.drawImage (renderCache, dest, juce::RectanglePlacement::stretchToFit, false);
        }

        if (map.isPitchLineVisible())
            drawPitchContour (g, plot, data, firstColumn);
    }

    drawRegion (g, plot);

    /*  VoceVista carries the spectrum cursor into this pane too, and it lands on the same reading
        the vertical rule points at over there -- a frequency, which on this axis is a horizontal
        line. Sharing the figure rather than a pixel height is what makes the two panes consistent. */
    auto cursorHz = analysisEngine.getCursorFrequency();

    if (cursorHz > 0.0)
    {
        auto normalised = static_cast<float> (analysisEngine.getFrequencyScale().frequencyToNormalised (cursorHz));
        auto y = plot.getBottom() - normalised * plot.getHeight();

        if (y >= plot.getY() && y <= plot.getBottom())
        {
            g.setColour (juce::Colours::white.withAlpha (0.55f));
            g.drawHorizontalLine (roundToInt (y), plot.getX(), plot.getRight());
        }
    }

    drawFilterMask (g, plot);
    drawFilterBands (g, plot);

    /*  The first band is the one that needs saying: 增加滤波器 leaves no other hint of what the
        pointer is about to do, and on this axis the direction matters -- the press is one edge and
        the drag the other. It goes with the arming, so the second and third bands are drawn in. */
    if (awaitingFilter && analysisEngine.getFilterCount() == 0)
    {
        const auto text = "由下到上拖拉出一个频率范围"_u8;
        const auto font = juce::Font (px (36.0f));

        const auto centre = juce::Point<float> (plot.getCentre().getX(), plot.getBottom() - px (40.0));
        auto hint = juce::Rectangle<float> (0.0f, 0.0f,
                        static_cast<float> (juce::GlyphArrangement::getStringWidthInt (font, text)) + px (30.0),
                        px (56.0)).withCentre (centre);

        g.setColour (juce::Colour (0.07f, 0.07f, 0.09f).withMultipliedAlpha (0.88f));
        g.fillRoundedRectangle (hint, 8.0f);

        /*  Red rather than white, and three times the first size tried: the line has to read as an
            instruction over a picture that is itself full of bright horizontal lines. */
        g.setColour (juce::Colour (255, 80, 80));
        g.setFont (font);
        g.drawText (text, hint, juce::Justification::centred, false);
    }

    drawTimeAxis (g, juce::Rectangle<float> (plot.getX(), plot.getBottom(), plot.getWidth(), px (timeAxisHeight)));

    auto cursor = analysisEngine.getPositionSeconds();

    if (cursor >= firstTime && cursor <= firstTime + visibleSeconds && data.getNumColumns() > 0)
    {
        auto x = plot.getX() + static_cast<float> ((cursor - firstTime) / visibleSeconds) * plot.getWidth();
        g.setColour (juce::Colour::fromFloatRGBA (0.30f, 0.95f, 0.35f, 1.0f));
        g.drawVerticalLine (static_cast<int> (x), plot.getY(), plot.getBottom());
    }
}

void SpectrogramView::drawPitchContour (juce::Graphics& g, juce::Rectangle<float> plot,
                                        SpectrogramData& data, int firstColumn)
{
    if (firstColumn < 0)
        return;

    const auto& scale = analysisEngine.getFrequencyScale();
    auto lastX = 0.0f, lastY = 0.0f;
    auto started = false;

    /*  White is only the default: the settings page owns this colour, because a trace that vanishes
        into the bright formant band is the one way the line becomes unreadable on its own. */
    g.setColour (analysisEngine.getColorMap().getPitchLineColour());

    for (int i = firstColumn; i < data.getNumColumns(); ++i)
    {
        auto t = data.getTimeOfColumn (i);

        if (t > viewOriginSeconds + visibleSeconds)
            break;

        auto hz = data.getPitch (i);

        if (hz <= 0.0f)
        {
            started = false;
            continue;
        }

        auto x = plot.getX() + static_cast<float> ((t - viewOriginSeconds) / visibleSeconds) * plot.getWidth();
        auto y = plot.getBottom() - static_cast<float> (scale.frequencyToNormalised (hz)) * plot.getHeight();

        if (started)
            g.drawLine (lastX, lastY, x, y, 2.0f);

        lastX = x;
        lastY = y;
        started = true;
    }
}

void SpectrogramView::drawTimeAxis (juce::Graphics& g, juce::Rectangle<float> area)
{
    g.setColour (juce::Colour::fromFloatRGBA (0.12f, 0.12f, 0.13f, 1.0f));
    g.fillRect (area);

    g.setColour (juce::Colours::white.withAlpha (0.85f));
    g.setFont (px (11.0));

    auto plot = getPlotArea();
    auto secondsPerPixel = visibleSeconds / static_cast<double> (jmax (1, static_cast<int> (plot.getWidth())));

    // Tick pitch adapts to zoom so labels never collide.
    static const double candidates[] = { 0.1, 0.25, 0.5, 1.0, 2.0, 5.0, 10.0, 15.0, 30.0, 60.0, 120.0, 300.0 };
    auto step = candidates[11];

    for (auto c : candidates)
    {
        if (c / secondsPerPixel >= 70.0 * chrome)
        {
            step = c;
            break;
        }
    }

    /*  Minor ticks at a tenth of the label pitch: in the default ten-second window that is the 0.1 s
        grid, fine enough to tell which frame of the pitch trace a dip belongs to. They stop being
        drawn once they would crowd each other out. */
    auto minorStep = step / 10.0;

    if (minorStep / secondsPerPixel >= 4.0 * chrome)
    {
        g.setColour (juce::Colours::white.withAlpha (0.4f));

        for (auto t = std::ceil (viewOriginSeconds / minorStep) * minorStep;
             t <= viewOriginSeconds + visibleSeconds; t += minorStep)
        {
            auto x = plot.getX() + static_cast<float> ((t - viewOriginSeconds) / visibleSeconds) * plot.getWidth();
            g.drawLine (x, area.getY(), x, area.getY() + 2.0f, 1.0f);
        }

        g.setColour (juce::Colours::white.withAlpha (0.85f));
        g.setFont (px (11.0));
    }

    auto first = std::ceil (viewOriginSeconds / step) * step;

    for (auto t = first; t <= viewOriginSeconds + visibleSeconds; t += step)
    {
        auto x = plot.getX() + static_cast<float> ((t - viewOriginSeconds) / visibleSeconds) * plot.getWidth();
        auto minutes = static_cast<int> (t) / 60;
        auto seconds = static_cast<int> (std::fmod (t, 60.0));

        g.drawLine (x, area.getY(), x, area.getY() + 4.0f, 1.0f);

        // Sub-second steps need the fraction, otherwise every label in a second reads the same.
        auto label = step < 1.0
            ? juce::String::formatted ("%d:%02d.%02d", minutes, seconds,
                                       static_cast<int> (std::lround (std::fmod (t, 1.0) * 100.0)))
            : juce::String::formatted ("%d:%02d", minutes, seconds);

        g.drawText (label, juce::Rectangle<float> (x - 30.0f, area.getY() + 4.0f, 60.0f, 14.0f),
                    juce::Justification::centred, false);
    }

    g.drawText ("Time (m.s)", area.withLeft (area.getRight() - 70.0f).withWidth (66.0f),
                juce::Justification::centredRight, false);

    /*  When the file is longer than the window, the strip doubles as the handle that selects
        which slice is on screen: the outline marks the shown interval on the whole-file scale. */
    auto duration = analysisEngine.getDurationSeconds();

    if (duration > visibleSeconds)
    {
        auto band = juce::Rectangle<float> (plot.getX(), area.getBottom() - 7.0f, plot.getWidth(), 6.0f);
        auto x0 = band.getX() + static_cast<float> (viewOriginSeconds / duration) * band.getWidth();
        auto w = jmax (3.0f, std::min (static_cast<float> (band.getWidth() - (x0 - band.getX())),
                                       static_cast<float> (visibleSeconds / duration) * band.getWidth()));

        g.setColour (juce::Colours::white.withAlpha (0.16f));
        g.fillRect (band);
        g.setColour (juce::Colours::white.withAlpha (0.75f));
        g.drawRect (juce::Rectangle<float> (x0, band.getY(), w, band.getHeight()), 1.0f);

        // The playhead can be outside the window the user panned to; keep it on the strip so the
        // green line is never simply gone.
        auto cursor = analysisEngine.getPositionSeconds();

        if (cursor >= 0.0 && cursor <= duration)
        {
            g.setColour (juce::Colour::fromFloatRGBA (0.30f, 0.95f, 0.35f, 1.0f));
            g.fillRect (band.getX() + static_cast<float> (cursor / duration) * band.getWidth() - 1.0f,
                        band.getY() - 2.0f, 2.0f, band.getHeight() + 2.0f);
        }
    }
}

void SpectrogramView::drawRegion (juce::Graphics& g, juce::Rectangle<float> plot)
{
    auto xOf = [this, plot] (double seconds)
    {
        return plot.getX() + static_cast<float> ((seconds - viewOriginSeconds) / visibleSeconds) * plot.getWidth();
    };

    const auto start = analysisEngine.getMarkerStart();
    const auto end = analysisEngine.getMarkerEnd();

    if (start >= 0.0 && end > start)
    {
        auto left = juce::jmax (plot.getX(), xOf (start));
        auto right = juce::jmin (plot.getRight(), xOf (end));

        if (right > left)
        {
            g.setColour (juce::Colours::white.withAlpha (regionShadeAlpha));
            g.fillRect (plot.withLeft (left).withRight (right));
        }
    }

    g.setColour (juce::Colours::white.withAlpha (0.75f));

    for (auto seconds : { start, end })
    {
        if (seconds < 0.0)
            continue;

        auto x = xOf (seconds);

        if (x >= plot.getX() && x <= plot.getRight())
            g.drawVerticalLine (roundToInt (x), plot.getY(), plot.getBottom());
    }
}

void SpectrogramView::mouseDown (const juce::MouseEvent& e)
{
    auto plot = getPlotArea();

    if (e.mods.isPopupMenu())
    {
        if (plot.contains (e.position) && editMenuRequested)
            editMenuRequested();

        return;
    }

    /*  A filter takes the pointer before the cursor does, in both directions: while 增加滤波器 is
        armed the press is the first edge of a new band, and a press on a band's edge or inside one
        is a pull or a slide. Only anywhere else does this pane go back to seeking, which is what
        keeps the two readings of a vertical drag from colliding. */
    if (plot.contains (e.position))
    {
        const auto& scale = analysisEngine.getFrequencyScale();

        /*  The close box wins over everything else in this pane: it is the one click here whose
            meaning is never in doubt, and it sits right on the edge the drag would grab. */
        if (auto closing = filterCloseAt (e.position.toFloat(), plot); closing >= 0)
        {
            awaitingFilter = false;
            analysisEngine.removeFilter (closing);
            return;
        }

        if (awaitingFilter)
        {
            awaitingFilter = false;
            filterDrag = FilterHit::creating;
            filterDragIndex = -1;
            filterDragStart = normalisedAt (e.y, plot);
            filterDragLower = filterDragUpper = filterDragStart;
            repaint();
            return;
        }

        int index = -1;

        if (auto hit = hitTestFilter (e.y, plot, index); hit != FilterHit::none)
        {
            filterDrag = hit;
            filterDragIndex = index;
            filterDragStart = normalisedAt (e.y, plot);
            filterDragLower = scale.frequencyToNormalised (analysisEngine.getFilterLowHz (index));
            filterDragUpper = scale.frequencyToNormalised (analysisEngine.getFilterHighHz (index));
            return;
        }
    }

    drag = e.y > plot.getBottom() ? ViewDrag::window : ViewDrag::seek;
    mouseDrag (e);
}

void SpectrogramView::mouseUp (const juce::MouseEvent&)
{
    if (filterDrag == FilterHit::creating)
    {
        /*  A click that never became a drag is not a band: a band of no width filters everything out,
            which is the opposite of what was asked for. */
        if (filterDragUpper - filterDragLower > narrowestBand)
        {
            const auto& scale = analysisEngine.getFrequencyScale();
            analysisEngine.addFilter (scale.normalisedToFrequency (filterDragLower),
                                      scale.normalisedToFrequency (filterDragUpper));
        }

        repaint();
    }

    filterDrag = FilterHit::none;
    filterDragIndex = -1;
    drag = ViewDrag::none;
}

void SpectrogramView::mouseDrag (const juce::MouseEvent& e)
{
    auto plot = getPlotArea();

    if (filterDrag != FilterHit::none)
    {
        if (plot.getHeight() <= 0.0f)
            return;

        const auto& scale = analysisEngine.getFrequencyScale();
        const auto at = normalisedAt (e.y, plot);
        auto low = filterDragLower, high = filterDragUpper;

        /*  A new band is only drawn while the pointer is down, and reaches the engine on the
            release; an existing one is moved live, because hearing what the edge is doing is the
            whole reason for dragging it. */
        if (filterDrag == FilterHit::creating)
        {
            filterDragLower = juce::jmin (filterDragStart, at);
            filterDragUpper = juce::jmax (filterDragStart, at);
            repaint();
            return;
        }

        if (filterDrag == FilterHit::upper)
            high = juce::jmax (low + narrowestBand, at);
        else if (filterDrag == FilterHit::lower)
            low = juce::jmin (high - narrowestBand, at);
        else
        {
            /*  Sliding keeps the width and follows the pointer, clamped so the band cannot leave the
                axis -- a band pushed off the top would keep filtering above what can even be shown. */
            auto width = high - low;
            auto centre = juce::jlimit (width * 0.5, 1.0 - width * 0.5,
                                        0.5 * (filterDragLower + filterDragUpper) + (at - filterDragStart));
            low = centre - width * 0.5;
            high = centre + width * 0.5;
        }

        analysisEngine.setFilterRange (filterDragIndex, scale.normalisedToFrequency (low),
                                                    scale.normalisedToFrequency (high));
        repaint();
        return;
    }

    if (drag == ViewDrag::window)
    {
        panTo (e.x);
        return;
    }

    if (drag != ViewDrag::seek || ! plot.contains (e.position))
    {
        return;
    }

    auto fraction = (e.x - plot.getX()) / plot.getWidth();
    const auto target = viewOriginSeconds + static_cast<double> (fraction) * visibleSeconds;
    analysisEngine.seekTo (target);
}

double SpectrogramView::normalisedAt (int y, juce::Rectangle<float> plot)
{
    if (plot.getHeight() <= 0.0f)
        return 0.0;

    return juce::jlimit (0.0, 1.0, 1.0 - (static_cast<double> (y) - plot.getY()) / plot.getHeight());
}

SpectrogramView::FilterHit SpectrogramView::hitTestFilter (int y, juce::Rectangle<float> plot, int& index) const
{
    index = -1;

    const auto count = analysisEngine.getFilterCount();

    if (count == 0 || plot.getHeight() <= 0.0f)
        return FilterHit::none;

    const auto& scale = analysisEngine.getFrequencyScale();
    const auto row = static_cast<float> (y);
    const auto reach = px (7.0);
    const auto height = plot.getHeight();

    /*  The band as the screen sees it: start is the upper edge's row, end the lower edge's, and the
        frequencies come out the same order they went in because a higher one is always nearer the
        top of this axis. */
    auto bandOf = [this, &scale, height, &plot] (int i)
    {
        return juce::Range<float> (plot.getY() + static_cast<float> (scale.frequencyToY (analysisEngine.getFilterHighHz (i), height)),
                                   plot.getY() + static_cast<float> (scale.frequencyToY (analysisEngine.getFilterLowHz (i), height)));
    };

    auto best = FilterHit::none;
    auto bestGap = reach;

    /*  The edges come first, and the nearest one wins: two bands whose edges nearly touch are pulled
        apart by which side of the 7 pixels the press landed on. */
    for (int i = 0; i < count; ++i)
    {
        auto band = bandOf (i);

        if (auto gap = std::abs (row - band.getStart()); gap <= bestGap)
            bestGap = gap, best = FilterHit::upper, index = i;

        if (auto gap = std::abs (row - band.getEnd()); gap <= bestGap)
            bestGap = gap, best = FilterHit::lower, index = i;
    }

    if (best != FilterHit::none)
        return best;

    auto nearest = std::numeric_limits<float>::max();

    for (int i = 0; i < count; ++i)
    {
        auto band = bandOf (i);

        if (! band.contains (row))
            continue;

        if (auto gap = std::abs (row - 0.5f * (band.getStart() + band.getEnd())); gap < nearest)
            nearest = gap, index = i, best = FilterHit::inside;
    }

    return best;
}

/*  VoceVista blacks out everything the filters do not pass. Here it is a veil at filterMaskAlpha
    instead, so the masked harmonics stay readable while the band is being aimed at -- which is the
    moment they are the useful clue. Nothing is veiled while every band is switched off: the audio is
    whole then, and a mask over a whole picture would be a lie. Drawn under the band outlines, which
    have to stay crisp to be grabbed. */
void SpectrogramView::drawFilterMask (juce::Graphics& g, juce::Rectangle<float> plot)
{
    const auto bands = analysisEngine.passingFrequencyBands();

    if (bands.isEmpty())
        return;

    g.setColour (juce::Colours::black.withAlpha (filterMaskAlpha));

    auto veil = [&g, plot] (double from, double to)
    {
        if (to <= from)
            return;

        /*  0 is the bottom of this axis, so the wider end of a span is the one nearer the top of
            the screen. */
        auto bottom = plot.getBottom() - static_cast<float> (from) * plot.getHeight();
        auto top = plot.getBottom() - static_cast<float> (to) * plot.getHeight();

        g.fillRect (plot.withTop (top).withBottom (bottom));
    };

    double walked = 0.0;

    for (auto& band : bands)
    {
        veil (walked, band.getStart());
        walked = band.getEnd();
    }

    veil (walked, 1.0);
}

juce::Rectangle<float> SpectrogramView::filterCloseRect (float bandTop, juce::Rectangle<float> plot) const
{
    const auto side = px (16.0f);

    /*  Straddling the corner rather than sitting inside the band: inside, it would land on the very
        line the edge drag grabs. */
    return juce::Rectangle<float> (plot.getRight() - side, bandTop - side * 0.5f, side, side);
}

void SpectrogramView::paintFilterClose (juce::Graphics& g, float bandTop, juce::Rectangle<float> plot, float strength) const
{
    auto box = filterCloseRect (bandTop, plot);
    const auto inset = px (4.0f);

    g.setColour (juce::Colour (0.08f, 0.08f, 0.10f).withMultipliedAlpha (0.9f));
    g.fillRoundedRectangle (box, 3.0f);

    g.setColour (juce::Colours::white.withAlpha (strength));
    g.drawLine (box.getX() + inset, box.getY() + inset, box.getRight() - inset, box.getBottom() - inset, 1.4f);
    g.drawLine (box.getRight() - inset, box.getY() + inset, box.getX() + inset, box.getBottom() - inset, 1.4f);
}

int SpectrogramView::filterCloseAt (juce::Point<float> position, juce::Rectangle<float> plot) const
{
    const auto& scale = analysisEngine.getFrequencyScale();

    for (int i = 0; i < analysisEngine.getFilterCount(); ++i)
    {
        auto bandTop = plot.getY() + static_cast<float> (scale.frequencyToY (analysisEngine.getFilterHighHz (i),
                                                                              plot.getHeight()));
        if (filterCloseRect (bandTop, plot).contains (position))
            return i;
    }

    return -1;
}

void SpectrogramView::drawFilterBands (juce::Graphics& g, juce::Rectangle<float> plot)
{
    if (plot.getHeight() <= 0.0f)
        return;

    const auto& scale = analysisEngine.getFrequencyScale();

    auto rectFor = [&] (double lowHz, double highHz)
    {
        auto top = plot.getY() + static_cast<float> (scale.frequencyToY (juce::jmax (lowHz, highHz), plot.getHeight()));
        auto bottom = plot.getY() + static_cast<float> (scale.frequencyToY (juce::jmin (lowHz, highHz), plot.getHeight()));

        return plot.withTop (top).withBottom (bottom);
    };

    for (int i = 0; i < analysisEngine.getFilterCount(); ++i)
    {
        auto band = rectFor (analysisEngine.getFilterLowHz (i), analysisEngine.getFilterHighHz (i));
        const auto strength = analysisEngine.isFilterOn (i) ? 0.85f : 0.35f;

        paintFilterBand (g, band, strength);
        paintFilterClose (g, band.getY(), plot, strength);
    }

    if (filterDrag == FilterHit::creating)
        paintFilterBand (g, rectFor (scale.normalisedToFrequency (filterDragLower),
                                     scale.normalisedToFrequency (filterDragUpper)), 0.55f);
}

/*  The pointer says what it can do here: a cross while a new band is armed, up-and-down arrows over
    anything it could pull or slide, and the ordinary arrow everywhere else -- which is also the
    reassurance that a vertical drag in the middle of the picture is still a seek. */
void SpectrogramView::updateFilterCursor (const juce::MouseEvent& e)
{
    auto plot = getPlotArea();
    int index = -1;

    if (filterCloseAt (e.position.toFloat(), plot) >= 0)
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    else if (awaitingFilter)
        setMouseCursor (juce::MouseCursor::CrosshairCursor);
    else if (plot.contains (e.position) && hitTestFilter (e.y, plot, index) != FilterHit::none)
        setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
    else
        setMouseCursor (juce::MouseCursor::NormalCursor);
}

void SpectrogramView::mouseEnter (const juce::MouseEvent& e)  { updateFilterCursor (e); }
void SpectrogramView::mouseMove  (const juce::MouseEvent& e)  { updateFilterCursor (e); }

void SpectrogramView::mouseExit (const juce::MouseEvent&)
{
    setMouseCursor (juce::MouseCursor::NormalCursor);
}

/** The strip under the plot selects which slice of the file is on screen: whatever sits under
    the pointer moves to the middle of the window. */
void SpectrogramView::panTo (int x)
{
    auto plot = getPlotArea();
    auto duration = analysisEngine.getDurationSeconds();

    if (duration <= 0.0)
        return;

    auto centre = (static_cast<double> (x) - plot.getX()) / plot.getWidth() * duration;
    viewOriginSeconds = juce::jlimit (0.0, jmax (0.0, duration - visibleSeconds),
                                      centre - visibleSeconds * 0.5);

    /*  The cache is keyed on where the picture lands on screen and on the data's version, and once
        a file is fully analysed neither of those moves when the window slides -- so without this the
        pan repaints the previous slice. Clicking in the pane used to "fix" it only because the seek
        posts a change message, which clears the same member. */
    lastRenderedBounds = {};
    repaint();
}

void SpectrogramView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (std::abs (wheel.deltaY) < 0.01)
        return;

    auto plot = getPlotArea();
    auto anchor = viewOriginSeconds + static_cast<double> ((e.x - plot.getX()) / plot.getWidth()) * visibleSeconds;
    setVisibleSeconds (visibleSeconds * (wheel.deltaY > 0 ? 0.8 : 1.25));

    auto duration = analysisEngine.getDurationSeconds();
    viewOriginSeconds = juce::jlimit (0.0, jmax (0.0, duration - visibleSeconds),
                                      anchor - static_cast<double> ((e.x - plot.getX()) / plot.getWidth()) * visibleSeconds);
    repaint();
}

} // namespace vs
