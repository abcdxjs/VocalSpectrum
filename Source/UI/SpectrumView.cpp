#include "SpectrumView.h"
#include "UiScale.h"

namespace vs
{

SpectrumView::SpectrumView (AnalysisEngine& engine) : analysisEngine (engine)
{
    startTimerHz (30);
}

juce::Rectangle<float> SpectrumView::getPlotArea() const
{
    auto b = getLocalBounds().toFloat();

    /*  Lying along the long-term pane's frequency axis, this pane keeps only the band at its bottom
        -- and it is the same band the long-term pane trims for its time scale, because two panes
        that share an axis have to end at the same pixel, not nearly. Everything else (the Hz
        numbers, the keyboard) belongs to the neighbours on the left. Switching the intensity scale
        off frees that band, or the grey bar upright, and the curve takes the room. */
    if (horizontal)
        return intensityScaleVisible ? b.withTrimmedBottom (px (bottomAxisHeight)) : b;

    return (intensityScaleVisible ? b.withTrimmedLeft (px (dbAxisWidth)) : b)
            .withTrimmedBottom (px (frequencyAxisHeight));
}

juce::Point<float> SpectrumView::pointAt (float frequencyPixel, float levelPixel) const
{
    return horizontal ? juce::Point<float> (levelPixel, frequencyPixel)
                      : juce::Point<float> (frequencyPixel, levelPixel);
}

/*  VoceVista squeezes the analysis rows onto the screen the same way the spectrogram's RowMap
    squeezes FFT bins onto rows: a position owns a slice of the axis and reports the loudest row
    inside it, so a peak never lands between two pixels and halves itself. */
void SpectrumView::poolRowsAlongFrequency (const juce::Array<float>& rows, int numSteps)
{
    frequencyLevels.ensureStorageAllocated (numSteps);
    frequencyLevels.clear();

    auto numRows = rows.size();

    if (numRows < 2 || numSteps < 1)
        return;

    for (int step = 0; step < numSteps; ++step)
    {
        auto lo = static_cast<int> (static_cast<double> (step) * numRows / numSteps);
        auto hi = static_cast<int> (std::ceil (static_cast<double> (step + 1) * numRows / numSteps));
        hi = juce::jmax (lo + 1, juce::jmin (hi, numRows));

        auto loudest = rows.getUnchecked (lo);

        for (int row = lo + 1; row < hi; ++row)
            loudest = juce::jmax (loudest, rows.getUnchecked (row));

        frequencyLevels.add (loudest);
    }
}

/*  One polygon per contiguous group of steps: up the skirt, along the envelope, back down the
    skirt. Stroking it closed would underline the noise floor, so the path stays open and the edge
    along the floor is never drawn -- which is also why the two skirts are the only places the
    floor position is needed. */
void SpectrumView::addEnvelopeOutline (juce::Path& path, float dbBottom,
                                       const std::function<float (float)>& frequencyAt,
                                       const std::function<float (float)>& levelAt) const
{
    auto numSteps = frequencyLevels.size();
    auto floor = levelAt (dbBottom);
    int runStart = -1;

    /*  frequencyAt takes a position along the axis, not an analysis step, so the step has to be
        turned into one first -- handing it the bare index put the whole path thousands of pixels off
        the pane, which is why the outline went missing when the drawing learned to turn. */
    const auto stepDivisor = static_cast<float> (numSteps > 0 ? static_cast<int> (numSteps) : 1);

    auto stepAt = [frequencyAt, stepDivisor] (float step)
    {
        return frequencyAt (step / stepDivisor);
    };

    auto finishRun = [&] (int end)
    {
        path.startNewSubPath (pointAt (stepAt (static_cast<float> (runStart)), floor));

        for (int step = runStart; step <= end; ++step)
            path.lineTo (pointAt (stepAt (static_cast<float> (step) + 0.5f),
                                  levelAt (frequencyLevels.getUnchecked (step))));

        path.lineTo (pointAt (stepAt (static_cast<float> (end + 1)), floor));
        runStart = -1;
    };

    for (int step = 0; step < numSteps; ++step)
    {
        auto filled = frequencyLevels.getUnchecked (step) > dbBottom;

        if (filled && runStart < 0)
            runStart = step;
        else if (! filled && runStart >= 0)
            finishRun (step - 1);
    }

    if (runStart >= 0)
        finishRun (numSteps - 1);
}

void SpectrumView::timerCallback()
{
    repaint();
}

void SpectrumView::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    auto plot = getPlotArea();

    /*  VoceVista's plot is not quite black: measured off its own screenshot the empty background
        is (6,6,6), which is what keeps the grid lines readable at (46,46,46). */
    g.fillAll (juce::Colour (0xff060606));

    /*  Upright only: the dB scale is drawn inside this grey bar, which is also the handle for
        dragging the displayed level. Lying along the other pane there is no room for a bar -- the
        scale moves to the bottom band and the whole width goes to the curve. */
    auto bar = bounds.withWidth (px (dbAxisWidth));

    if (! horizontal && intensityScaleVisible)
    {
        g.setColour (juce::Colour::fromFloatRGBA (0.145f, 0.145f, 0.145f, 1.0f));
        g.fillRect (bar);
        g.setColour (juce::Colour::fromFloatRGBA (0.27f, 0.27f, 0.27f, 1.0f));
        g.drawLine (bar.getRight() - 1.0f, bar.getY(), bar.getRight() - 1.0f, bar.getBottom(), 1.0f);
    }

    if (plot.getWidth() < 10.0f || plot.getHeight() < 10.0f)
        return;

    analysisEngine.copyCurrentSpectrum (rows);

    const auto& scale = analysisEngine.getFrequencyScale();
    const auto& map = analysisEngine.getColorMap();

    auto dbTop = map.getDbMax();
    auto dbBottom = map.getDbMin();
    auto dbRange = jmax (1.0f, dbTop - dbBottom);

    /*  Each orientation gets its own pixels-per-dB, and the two are deliberately not tied together:
        upright the window fills the pane's height, lying down it fills the pane's width, so the
        whole scale is on screen either way. VoceVista does exactly this -- measured off its own
        horizontal pane, the -65 mark is at the left edge and -15 near the right, i.e. the 674 px
        width carries the full window, while its upright pane carries the same window down its
        height. Tying the two together (one pixels-per-dB for both) is what made the lying-down
        blades start in mid-pane with their quiet end off the left edge, and cut the loud end off
        on the right. Upright is untouched by this branch. */
    const auto levelAxis = static_cast<float> (horizontal ? plot.getWidth() : plot.getHeight());

    auto frequencyAt = [plot, this] (double normalised)
    {
        return horizontal ? plot.getBottom() - static_cast<float> (normalised) * plot.getHeight()
                          : plot.getX() + static_cast<float> (normalised) * plot.getWidth();
    };

    auto levelAt = [plot, dbBottom, dbRange, levelAxis, this] (float dB)
    {
        auto t = juce::jlimit (0.0f, 1.0f, (dB - dbBottom) / dbRange);
        return horizontal ? plot.getRight() - (1.0f - t) * levelAxis
                          : plot.getBottom() - t * levelAxis;
    };

    // Frequency grid, shared with the spectrogram so both panes line up.
    auto lowest = scale.getLowHz();
    auto highest = scale.getHighHz();

    /*  VoceVista rules a line at every semitone rather than at the decade marks the axis labels
        use, which is what lets the eye read a peak as "the fourth harmonic of F#4" instead of
        having to look up its frequency. Measured off its own screenshot: one grey (46,46,46)
        line per semitone, octaves no heavier than the rest. Turned sideways these are the same
        rows the long-term pane rules, so the two halves of the window read as one grid. */
    if (scale.getSettings().drawNoteLinesOnBackground)
    {
        auto concertA = scale.getSettings().concertPitchA;
        auto firstNote = std::ceil (FrequencyScale::frequencyToMidi (lowest, concertA));
        auto lastNote  = std::floor (FrequencyScale::frequencyToMidi (highest, concertA));

        g.setColour (juce::Colour (0xff2e2e2e));

        for (auto midi = firstNote; midi <= lastNote; midi += 1.0)
        {
            auto hz = FrequencyScale::midiToFrequency (midi, concertA);
            auto p = roundToInt (frequencyAt (scale.frequencyToNormalised (hz)));

            if (horizontal)
                g.drawHorizontalLine (p, plot.getX(), plot.getRight());
            else
                g.drawVerticalLine (p, plot.getY(), plot.getBottom());
        }
    }

    /*  The other half of VoceVista's grid: one line per decade of the display, landing exactly on
        the -10 / -20 / ... marks of the dB scale. Semitone lines alone read as stripes; it is these
        that make the pane look like graph paper. */
    g.setColour (juce::Colour (0xff282828));

    for (auto dB = std::ceil (dbBottom / 10.0f) * 10.0f; dB <= dbTop; dB += 10.0f)
    {
        auto p = roundToInt (levelAt (dB));

        if (horizontal)
            g.drawVerticalLine (p, plot.getY(), plot.getBottom());
        else
            g.drawHorizontalLine (p, plot.getX(), plot.getRight());
    }

    /*  One pixel per position along the level axis, holding the colour that position reads, counted
        from the end the axis starts at on screen -- the top upright, the left edge lying down.
        Rebuilt each paint because dragging the scale moves the window the ramp covers. */
    const auto levelSpan = static_cast<int> (levelAxis);
    const auto steps = static_cast<int> (horizontal ? plot.getHeight() : plot.getWidth());

    if (rampImage.isNull() || rampImage.getWidth() != (horizontal ? levelSpan : 1)
        || rampImage.getHeight() != (horizontal ? 1 : levelSpan))
    {
        rampImage = juce::Image (juce::Image::ARGB,
                                 horizontal ? jmax (1, levelSpan) : 1,
                                 horizontal ? 1 : jmax (1, levelSpan), false);
    }

    /*  One pixel per position along the level axis, counted in screen order from the quiet end --
        the bottom edge upright, the left edge lying down -- so the same dB is the same colour
        whichever way the pane is turned. That is what VoceVista does: along its own f0 ridge lying
        down and up the same ridge standing up the runs match almost value for value (cyan
        (0,178,243) against (0,199,240), yellow (246,241,104) against (231,250,116), orange
        (217,125,89) against (218,140,96)), blue at the quiet end and rose at the tip in both.
        Rebuilt each paint because dragging the scale moves the window the ramp covers. */
    for (int i = 0; i < levelSpan; ++i)
    {
        auto t = (static_cast<float> (i) + 0.5f) / static_cast<float> (levelSpan);
        rampImage.setPixelAt (horizontal ? i : 0, horizontal ? 0 : i,
                              map.colourAt (horizontal ? t : 1.0f - t));
    }

    poolRowsAlongFrequency (rows, steps);

    /*  Blitting the ramp instead of laying a two-stop gradient from floor to peak: the ends of
        VoceVista's ramp are rose and blue, and interpolating between them gives rose-purple-blue
        while the yellow and green that sit in the middle of its table never appear. */
    if (frequencyLevels.size() == steps)
    {
        for (int step = 0; step < steps; ++step)
        {
            auto dB = frequencyLevels.getUnchecked (step);

            if (dB <= dbBottom)
                continue;

            /*  Where the curve reaches, measured from the edge the level axis starts at on screen:
                the top upright, the left edge lying down. */
            auto fromEdge = roundToInt (levelAt (dB) - (horizontal ? plot.getX() : plot.getY()));
            auto length = horizontal ? fromEdge : levelSpan - fromEdge;

            if (length < 1)
                continue;

            /*  Analysis step 0 is the lowest frequency, which sits at the left edge upright and at
                the bottom edge lying down -- counting strips from the top is the one place the
                second orientation really does run the other way. */
            auto stepPixel = horizontal ? roundToInt (plot.getBottom()) - 1 - step
                                        : roundToInt (plot.getX()) + step;

            auto destX = horizontal ? roundToInt (plot.getX()) : stepPixel;
            auto destY = horizontal ? stepPixel : roundToInt (plot.getY()) + fromEdge;
            auto destW = horizontal ? length : 1;
            auto destH = horizontal ? 1 : length;

            /*  The ramp is indexed from the quiet end of the level axis -- the bottom edge upright,
                the left edge lying down -- so a strip takes the slice it stands on. Lying down that
                end is the pane's own edge, so the slice always starts at pixel 0. */
            const auto fromRampStart = horizontal ? 0 : fromEdge;

            g.drawImage (rampImage, destX, destY, destW, destH,
                         horizontal ? fromRampStart : 0,
                         horizontal ? 0 : fromRampStart, destW, destH);
        }

        /*  The outline is a fixed light blue rather than a colour from the ramp, so a peak reads as
            a shape with an edge even where the fill below it is already the same dark blue. */
        juce::Path outline;
        addEnvelopeOutline (outline, dbBottom, frequencyAt, levelAt);
        g.setColour (juce::Colour::fromFloatRGBA (0.475f, 0.475f, 1.0f, 1.0f));
        g.strokePath (outline, juce::PathStrokeType (2.0f));
    }

    auto dbStep = dbRange > 45.0f ? 5.0f : 2.0f;

    if (horizontal && intensityScaleVisible)
    {
        /*  The dB scale in the band the other orientation spends on its frequency axis -- same
            height, same colours as the long-term pane's time axis, because the two bands sit side
            by side and one lighter than the other would read as a mistake. */
        auto axisArea = juce::Rectangle<float> (bounds.getX(), plot.getBottom(),
                                                bounds.getWidth(), px (bottomAxisHeight));
        g.setColour (juce::Colour::fromFloatRGBA (0.12f, 0.12f, 0.13f, 1.0f));
        g.fillRect (axisArea);

        g.setColour (juce::Colours::white.withAlpha (0.85f));
        g.setFont (px (11.0));

        /*  VoceVista keeps a mark per decibel between the numbers, which is what makes the band a
            ruler rather than a handful of figures floating in it. The numbers stop short of the
            caption at the right end: the last one would otherwise be written over it. Note the
            withRightX, not withRight -- the latter keeps the left edge and stretches, which would
            make the caption the width of the whole band and skip every number. */
        auto caption = axisArea.withWidth (px (90.0)).withRightX (axisArea.getRight());

        for (auto dB = std::ceil (dbBottom); dB <= dbTop; dB += 1.0f)
        {
            auto x = levelAt (dB);

            /*  dbBottom itself is rarely a whole decibel, so the first mark can fall short of the
                pane; everything the window actually covers has room. */
            if (x < axisArea.getX())
                continue;

            /*  The numbers stop short of the caption: the last one would otherwise be written over
                it. */
            if (x > axisArea.getRight())
                break;

            auto major = std::fmod (dB, dbStep) == 0.0f;

            g.setColour (major ? juce::Colours::white.withAlpha (0.85f)
                               : juce::Colours::white.withAlpha (0.4f));
            g.drawLine (x, axisArea.getY(), x, axisArea.getY() + px (major ? 5.0 : 2.5), 1.0f);

            if (! major)
                continue;

            auto label = juce::Rectangle<float> (x - px (22.0), axisArea.getY() + px (5.0),
                                                 px (44.0), px (14.0));

            if (label.getRight() > caption.getX() - px (4.0))
                continue;

            g.setColour (juce::Colours::white.withAlpha (0.85f));
            g.drawText (juce::String (dB, 0), label, juce::Justification::centred, false);
        }

        g.drawText ("Intensity (dB)", caption, juce::Justification::centredRight, false);
    }
    else
    {
        // dB axis, inside the grey bar.
        if (intensityScaleVisible)
        {
            g.setColour (juce::Colours::white.withAlpha (0.85f));
            g.setFont (px (11.0));
            g.drawText ("Intensity\n(dB)", bar.withHeight (px (28.0)).withTrimmedLeft (px (3.0)),
                        juce::Justification::topLeft, true);

            for (auto dB = std::ceil (dbBottom / dbStep) * dbStep; dB <= dbTop; dB += dbStep)
            {
                auto y = levelAt (dB);
                g.drawLine (bar.getRight() - px (5.0), y, bar.getRight(), y, 1.0f);
                g.drawText (juce::String (dB, 0), bar.withTrimmedRight (px (8.0)).withY (y - px (7.0)).withHeight (px (14.0)),
                            juce::Justification::centredRight, false);
            }
        }

        // Frequency axis
        auto axisArea = juce::Rectangle<float> (plot.getX(), plot.getBottom(), plot.getWidth(), px (frequencyAxisHeight));
        g.setColour (juce::Colour::fromFloatRGBA (0.12f, 0.12f, 0.13f, 1.0f));
        g.fillRect (axisArea);

        g.setColour (juce::Colours::white.withAlpha (0.85f));

        /** VoceVista's fixed label set, kept as it is rather than derived from the visible range. */
        static const std::pair<double, const char*> labelledTicks[]
        {
            { 200.0, "200" }, { 300.0, "300" }, { 400.0, "400" }, { 500.0, "500" }, { 600.0, "600" },
            { 800.0, "800" }, { 1000.0, "1000" }, { 2000.0, "2000" }, { 3000.0, "3000" },
            { 4000.0, "4000" }, { 5000.0, "5K" }
        };

        for (const auto& tick : labelledTicks)
        {
            if (tick.first < lowest || tick.first > highest)
                continue;

            auto x = frequencyAt (scale.frequencyToNormalised (tick.first));

            g.drawLine (x, axisArea.getY(), x, axisArea.getY() + 3.0f, 1.0f);
            g.drawText (tick.second, juce::Rectangle<float> (x - 22.0f, axisArea.getY() + 3.0f, 44.0f, 14.0f),
                        juce::Justification::centred, false);
        }

        /*  Past the "5K" label VoceVista stops writing numbers and keeps only the marks, so a scale
            that reaches 9K, 10K or further still reads as evenly spaced ticks without crowding. */
        for (auto f = 6000.0; f <= 20000.0 && f <= highest; f += 1000.0)
        {
            if (f < lowest)
                continue;

            auto x = frequencyAt (scale.frequencyToNormalised (f));
            g.drawLine (x, axisArea.getY(), x, axisArea.getY() + 3.0f, 1.0f);
        }

        g.drawText ("Frequency (Hz)", axisArea.withWidth (jmin (px (90.0), axisArea.getWidth ()))
                                    .withRight (axisArea.getRight()),
                    juce::Justification::centredRight, false);
    }

    /*  The veil goes over the curve and the grid but under the read-out and the cursor rule: the
        point is that what is filtered out is not being heard, not that the numbers about it should
        be hard to read. Same rule as the long-term view, and the same one answer from the engine --
        here the masked spans are strips across the pane the frequency axis runs through. */
    drawFilterMask (g, plot);

    /*  One box, two readings. While the pointer is inside the plot it reports the frequency it
        points at -- VoceVista's "Cursor:" -- and the rule drawn under it sits at the level the
        curve reaches *there*, which is the dB figure in the box. The tracked f0 keeps its own
        reading over the width of the grid behind the plot: the pointer counts as being on the
        fundamental while it misses by less than one gap between the semitone lines, which on a log
        axis is the same distance everywhere. */
    auto concertA = scale.getSettings().concertPitchA;
    auto pitch = analysisEngine.getPitchResult();
    auto cursorActive = cursorInside && steps > 0 && frequencyLevels.size() == steps;

    /*  The pointer's position back out along the frequency axis, in analysis steps: the inverse of
        the mapper, and the reason the two orientations need only one version of the read-out. */
    auto stepUnder = [plot, steps, this] (int pixel)
    {
        auto t = horizontal ? (plot.getBottom() - static_cast<float> (pixel)) / plot.getHeight()
                            : (static_cast<float> (pixel) - plot.getX()) / plot.getWidth();
        return juce::jlimit (0, juce::jmax (0, steps - 1), roundToInt (t * static_cast<float> (steps)));
    };

    auto cursorStep = cursorActive ? stepUnder (horizontal ? cursorPoint.y : cursorPoint.x) : -1;
    auto pitchStep = pitch.valid ? stepUnder (roundToInt (frequencyAt (scale.frequencyToNormalised (pitch.frequencyHz))))
                                 : -1;
    auto gridGapSteps = 0.0f;

    if (pitch.valid)
    {
        auto f0Midi = std::round (FrequencyScale::frequencyToMidi (pitch.frequencyHz, concertA));

        gridGapSteps = std::abs (frequencyAt (scale.frequencyToNormalised (FrequencyScale::midiToFrequency (f0Midi + 1.0, concertA)))
                                 - frequencyAt (scale.frequencyToNormalised (FrequencyScale::midiToFrequency (f0Midi, concertA))));
    }

    auto onPitch = pitch.valid && cursorActive
                     && std::abs (static_cast<float> (cursorStep - pitchStep)) <= gridGapSteps;

    double cursorFrequencyHz = 0.0;

    if (cursorActive)
    {
        cursorFrequencyHz = scale.normalisedToFrequency ((static_cast<float> (cursorStep) + 0.5f)
                                                         / static_cast<float> (steps));

        auto db = frequencyLevels.getUnchecked (cursorStep);

        /*  The long-term view marks the same reading the rule points at; handing it the frequency
            rather than a height makes the two panes agree even though this one plots level and
            that one plots frequency. */
        analysisEngine.setCursorFrequency (cursorFrequencyHz);

        g.setColour (juce::Colours::white.withAlpha (0.55f));

        /*  Two rules, one at the frequency the pointer is on and one at the level the curve reaches
            there; which of x and y each is stays the mappers' business. */
        auto ruleFrequency = frequencyAt ((static_cast<float> (cursorStep) + 0.5f) / static_cast<float> (steps));

        if (horizontal)
        {
            g.drawHorizontalLine (ruleFrequency, plot.getX(), plot.getRight());
            g.drawVerticalLine (roundToInt (levelAt (db)), plot.getY(), plot.getBottom());
        }
        else
        {
            g.drawVerticalLine (ruleFrequency, plot.getY(), plot.getBottom());
            g.drawHorizontalLine (roundToInt (levelAt (db)), plot.getX(), plot.getRight());
        }
    }
    else
    {
        analysisEngine.setCursorFrequency (0.0);
    }

    if (cursorActive && ! onPitch)
    {
        PitchResult atCursor;
        atCursor.frequencyHz = cursorFrequencyHz;
        atCursor.levelDb = frequencyLevels.getUnchecked (cursorStep);
        atCursor.valid = true;

        drawInfoBox (g, plot, "Cursor:",
                     atCursor.noteName (concertA, scale.getSettings().notation) + " " + atCursor.centsText (concertA),
                     juce::String (juce::roundToInt (atCursor.frequencyHz)) + " Hz",
                     juce::String (atCursor.levelDb, 0) + " dB");
    }
    else if (pitch.valid)
    {
        drawInfoBox (g, plot, "Pitch:",
                     pitch.noteName (concertA, scale.getSettings().notation) + " " + pitch.centsText (concertA),
                     juce::String (juce::roundToInt (pitch.frequencyHz)) + " Hz",
                     juce::String (pitch.levelDb, 3) + " dB");
    }
}

void SpectrumView::drawFilterMask (juce::Graphics& g, juce::Rectangle<float> plot)
{
    const auto bands = analysisEngine.passingFrequencyBands();

    if (bands.isEmpty())
        return;

    g.setColour (juce::Colours::black.withAlpha (filterMaskAlpha));

    auto frequencyAt = [plot, this] (double normalised)
    {
        return horizontal ? plot.getBottom() - static_cast<float> (normalised) * plot.getHeight()
                          : plot.getX() + static_cast<float> (normalised) * plot.getWidth();
    };

    /*  A span of the axis, whichever way the axis runs -- the two ends come out of the mapper in
        whichever order the orientation puts them. */
    auto veil = [&g, plot, frequencyAt, this] (double from, double to)
    {
        if (to <= from)
            return;

        auto a = frequencyAt (from);
        auto b = frequencyAt (to);
        auto low = juce::jmin (a, b);
        auto high = juce::jmax (a, b);

        g.fillRect (horizontal ? plot.withTop (low).withBottom (high)
                               : plot.withLeft (low).withRight (high));
    };

    double walked = 0.0;

    for (auto& band : bands)
    {
        veil (walked, band.getStart());
        walked = band.getEnd();
    }

    veil (walked, 1.0);
}

/*  Four lines, drawn one per row: a single multi-line drawText clips everything below the first
    row once the text is taller than its box. */
void SpectrumView::drawInfoBox (juce::Graphics& g, juce::Rectangle<float> plot, const juce::String& title,
                                const juce::String& note, const juce::String& frequency,
                                const juce::String& level) const
{
    auto box = juce::Rectangle<float> (plot.getX() + px (6.0), plot.getBottom() - px (82.0),
                                       px (118.0), px (78.0));

    g.setColour (juce::Colours::black.withAlpha (0.55f));
    g.fillRect (box);

    g.setColour (juce::Colours::white);
    g.setFont (juce::Font (px (14.0), juce::Font::bold));

    auto row = box.withHeight (px (19.0));

    for (const auto& text : { title, note, frequency, level })
    {
        g.drawText (text, row.withLeft (row.getX() + px (5.0)).withWidth (row.getWidth() - px (8.0)),
                    juce::Justification::centredLeft, false);
        row = row.translated (0.0f, px (19.0));
    }
}

bool SpectrumView::isOverLevelHandle (juce::Point<int> p) const
{
    if (! intensityScaleVisible)
        return false;

    return horizontal ? static_cast<float> (p.y) >= getPlotArea().getBottom()
                      : static_cast<float> (p.x) < px (dbAxisWidth);
}

void SpectrumView::mouseDown (const juce::MouseEvent& e)
{
    /*  The handle is wherever the scale is drawn: the grey bar down the left edge upright, the
        band along the bottom lying down. */
    draggingDbBar = isOverLevelHandle (e.getPosition());

    dragStartPosition = horizontal ? static_cast<float> (e.x) : static_cast<float> (e.y);
    dragStartDbTop = analysisEngine.getColorMap().getDbMax();
}

void SpectrumView::mouseMove (const juce::MouseEvent& e)
{
    cursorPoint = e.getPosition();

    auto plot = getPlotArea();
    cursorInside = plot.contains (cursorPoint.toFloat());

    /*  The open hand over the scale is the only thing that says the band can be dragged -- it moves
        the displayed level, and nothing about a grey strip of numbers suggests that on its own.
        This is DraggingHandCursor, the five-finger hand, kept distinct from the one-finger hand the
        keyboard strip uses: here the gesture is a drag, there it is a press. (On Windows the
        pointing hand is IDC_HAND; the open hand is a GIF JUCE carries itself.) */
    setMouseCursor (isOverLevelHandle (cursorPoint) ? juce::MouseCursor (juce::MouseCursor::DraggingHandCursor)
                                                    : juce::MouseCursor (juce::MouseCursor::NormalCursor));

    repaint();
}

void SpectrumView::mouseExit (const juce::MouseEvent&)
{
    cursorInside = false;
    setMouseCursor (juce::MouseCursor::NormalCursor);
    repaint();
}

void SpectrumView::mouseUp (const juce::MouseEvent& e)
{
    draggingDbBar = false;
    setMouseCursor (isOverLevelHandle (e.getPosition()) ? juce::MouseCursor (juce::MouseCursor::DraggingHandCursor)
                                                        : juce::MouseCursor (juce::MouseCursor::NormalCursor));
}

void SpectrumView::mouseDrag (const juce::MouseEvent& e)
{
    if (! draggingDbBar || dbTopChanged == nullptr)
        return;

    /*  A drag that slides up out of the bar is still a drag, so the hand stays until the button
        comes up rather than flicking back to the arrow. */
    setMouseCursor (juce::MouseCursor::DraggingHandCursor);

    auto plot = getPlotArea();
    const auto& map = analysisEngine.getColorMap();
    auto dbRange = jmax (1.0f, map.getDbMax() - map.getDbMin());

    /*  The scale travels with the pointer along its own axis: pulling the bar down, or the band to
        the right, asks for a higher top value. Measuring from the value held at mouseDown keeps the
        drag steady while the engine catches up with the new setting. The pointer covers the whole
        window over whichever axis the scale is drawn along, so each orientation uses its own length. */
    auto moved = (horizontal ? static_cast<float> (e.x) : static_cast<float> (e.y)) - dragStartPosition;

    dbTopChanged (dragStartDbTop + moved * dbRange
                  / jmax (1.0f, horizontal ? plot.getWidth() : plot.getHeight()));
}

} // namespace vs
