#include "InstantSpectrumView.h"

#include "../Utf8Literal.h"

namespace vs
{

InstantSpectrumView::InstantSpectrumView (AnalysisEngine& engine) : analysisEngine (engine)
{
    startTimerHz (30);
}

void InstantSpectrumView::setHorizontal (bool on)
{
    if (horizontal != on)
    {
        horizontal = on;
        rampImage = {};
        repaint();
    }
}

void InstantSpectrumView::timerCallback()
{
    repaint();
}

bool InstantSpectrumView::isOverLevelHandle (juce::Point<int> p) const
{
    if (! showIntensityScale)
        return false;

    auto plot = getPlotArea();

    return horizontal ? static_cast<float> (p.y) >= plot.getBottom()
                      : static_cast<float> (p.x) < static_cast<float> (dbAxisWidth);
}

void InstantSpectrumView::mouseDown (const juce::MouseEvent& e)
{
    draggingDbBar = isOverLevelHandle (e.getPosition());

    if (draggingDbBar)
    {
        dragStartPosition = horizontal ? e.position.x : e.position.y;
        dragStartDbTop = analysisEngine.getColorMap().getDbMax();
    }
}

void InstantSpectrumView::mouseDrag (const juce::MouseEvent& e)
{
    if (! draggingDbBar || dbTopChanged == nullptr)
        return;

    auto plot = getPlotArea();
    const auto& map = analysisEngine.getColorMap();
    auto dbRange = juce::jmax (1.0f, map.getDbMax() - map.getDbMin());
    auto moved = (horizontal ? e.position.x : e.position.y) - dragStartPosition;
    auto axisLength = juce::jmax (1.0f, horizontal ? plot.getWidth() : plot.getHeight());

    dbTopChanged (dragStartDbTop + moved * dbRange / axisLength);
    repaint();
}

void InstantSpectrumView::mouseUp (const juce::MouseEvent&)
{
    draggingDbBar = false;
}

juce::Rectangle<float> InstantSpectrumView::getPlotArea() const
{
    auto b = getLocalBounds().toFloat();

    if (horizontal)
        return showIntensityScale ? b.withTrimmedBottom (static_cast<float> (LongTermView::timeAxisHeight))
                                  : b;

    b = b.withTrimmedBottom (static_cast<float> (LongTermView::timeAxisHeight));

    return showIntensityScale ? b.withTrimmedLeft (static_cast<float> (dbAxisWidth)) : b;
}

void InstantSpectrumView::poolRowsAlongFrequency (const juce::Array<float>& sourceRows, int numSteps)
{
    frequencyLevels.ensureStorageAllocated (numSteps);
    frequencyLevels.clear();

    auto numRows = sourceRows.size();

    if (numRows < 2 || numSteps < 1)
        return;

    for (int step = 0; step < numSteps; ++step)
    {
        auto lo = static_cast<int> (static_cast<double> (step) * numRows / numSteps);
        auto hi = static_cast<int> (std::ceil (static_cast<double> (step + 1) * numRows / numSteps));
        hi = juce::jmax (lo + 1, juce::jmin (hi, numRows));

        auto loudest = sourceRows.getUnchecked (lo);

        for (int row = lo + 1; row < hi; ++row)
            loudest = juce::jmax (loudest, sourceRows.getUnchecked (row));

        frequencyLevels.add (loudest);
    }
}

void InstantSpectrumView::drawHorizontalLevelAxis (juce::Graphics& g, juce::Rectangle<float> bounds,
                                                   juce::Rectangle<float> plot) const
{
    const auto& map = analysisEngine.getColorMap();
    auto dbTop = map.getDbMax();
    auto dbBottom = map.getDbMin();
    auto dbRange = juce::jmax (1.0f, dbTop - dbBottom);
    auto levelAt = [plot, dbBottom, dbRange] (float dB)
    {
        auto t = juce::jlimit (0.0f, 1.0f, (dB - dbBottom) / dbRange);
        return plot.getX() + t * plot.getWidth();
    };

    auto axisArea = juce::Rectangle<float> (bounds.getX(), plot.getBottom(),
                                            bounds.getWidth(),
                                            static_cast<float> (LongTermView::timeAxisHeight));
    g.setColour (juce::Colour::fromFloatRGBA (0.12f, 0.12f, 0.13f, 1.0f));
    g.fillRect (axisArea);

    g.setColour (juce::Colours::white.withAlpha (0.85f));
    g.setFont (juce::Font (10.0f));

    auto caption = juce::Rectangle<float> (axisArea.getRight() - 24.0f, axisArea.getY(), 24.0f, axisArea.getHeight());

    for (auto dB = std::ceil (dbBottom); dB <= dbTop + 1.0e-3f; dB += 1.0f)
    {
        auto x = levelAt (dB);

        if (x < axisArea.getX() - 0.5f || x > axisArea.getRight() + 0.5f)
            continue;

        const auto rounded = juce::roundToInt (dB);
        const auto majorFive = (rounded % 5) == 0;
        const auto majorTen = (rounded % 10) == 0;

        g.setColour (juce::Colours::white.withAlpha (majorFive ? 0.85f : 0.40f));
        g.drawLine (x, axisArea.getY(), x, axisArea.getY() + (majorFive ? 5.0f : 2.5f), 1.0f);

        if (majorTen && x < caption.getX() - 6.0f)
        {
            g.setColour (juce::Colours::white.withAlpha (0.85f));
            g.drawText (juce::String (rounded),
                        juce::Rectangle<float> (x - 16.0f, axisArea.getY() + 4.0f, 32.0f, 14.0f),
                        juce::Justification::centred, false);
        }
    }

    g.setColour (juce::Colours::white.withAlpha (0.85f));
    g.drawText ("dB", caption, juce::Justification::centredRight, false);
}

void InstantSpectrumView::drawUprightAxes (juce::Graphics& g, juce::Rectangle<float> bounds,
                                           juce::Rectangle<float> plot) const
{
    const auto& scale = analysisEngine.getFrequencyScale();
    const auto& map = analysisEngine.getColorMap();
    auto dbTop = map.getDbMax();
    auto dbBottom = map.getDbMin();
    auto dbRange = juce::jmax (1.0f, dbTop - dbBottom);

    auto levelAt = [plot, dbBottom, dbRange] (float dB)
    {
        auto t = juce::jlimit (0.0f, 1.0f, (dB - dbBottom) / dbRange);
        return plot.getBottom() - t * plot.getHeight();
    };

    // 左侧灰条：dB 刻度，和桌面版一样放在条里。
    auto bar = bounds.withWidth (static_cast<float> (dbAxisWidth));

    if (showIntensityScale)
    {
        g.setColour (juce::Colour::fromFloatRGBA (0.145f, 0.145f, 0.145f, 1.0f));
        g.fillRect (bar);
        g.setColour (juce::Colour::fromFloatRGBA (0.27f, 0.27f, 0.27f, 1.0f));
        g.drawLine (bar.getRight() - 1.0f, bar.getY(), bar.getRight() - 1.0f, bar.getBottom(), 1.0f);

        g.setColour (juce::Colours::white.withAlpha (0.85f));
        g.setFont (juce::Font (8.0f));
        g.drawText ("dB", bar.withHeight (13.0f).withTrimmedRight (2.0f),
                    juce::Justification::centredRight, false);

        auto lastLabelY = 1.0e9f;

        for (auto dB = std::ceil (dbBottom); dB <= dbTop + 1.0e-3f; dB += 1.0f)
        {
            auto y = levelAt (dB);

            if (y < bar.getY() + 14.0f || y > bar.getBottom() - 1.0f)
                continue;

            const auto rounded = juce::roundToInt (dB);
            const auto majorFive = (rounded % 5) == 0;
            const auto majorTen = (rounded % 10) == 0;

            g.setColour (juce::Colours::white.withAlpha (majorFive ? 0.85f : 0.35f));
            g.drawLine (bar.getRight() - (majorFive ? 3.5f : 2.0f), y, bar.getRight(), y, 1.0f);

            if (majorTen && std::abs (y - lastLabelY) >= 12.5f)
            {
                g.setColour (juce::Colours::white.withAlpha (0.85f));
                g.drawText (juce::String (rounded),
                            juce::Rectangle<float> (bar.getX() + 1.0f, y - 6.5f,
                                                    bar.getWidth() - 4.5f, 13.0f),
                            juce::Justification::centredRight, false);
                lastLabelY = y;
            }
        }
    }

    // 底部频率轴：按对数轴画刻度，标签太挤就跳过，保证窄窗格里也读得清。
    auto axisArea = juce::Rectangle<float> (plot.getX(), plot.getBottom(), plot.getWidth(),
                                            static_cast<float> (LongTermView::timeAxisHeight));
    g.setColour (juce::Colour::fromFloatRGBA (0.12f, 0.12f, 0.13f, 1.0f));
    g.fillRect (axisArea);

    g.setColour (juce::Colours::white.withAlpha (0.85f));
    g.setFont (juce::Font (9.5f));

    auto captionX = axisArea.getRight() - 18.0f;
    g.drawText ("Hz", juce::Rectangle<float> (captionX, axisArea.getY(), 18.0f, axisArea.getHeight()),
                juce::Justification::centredRight, false);

    auto lastLabelRight = -1.0e9f;

    for (auto decade = 10.0; decade <= 100000.0; decade *= 10.0)
    {
        for (int stepIndex = 1; stepIndex <= 9; ++stepIndex)
        {
            auto hz = decade * stepIndex;

            if (hz < scale.getLowHz() || hz > scale.getHighHz())
                continue;

            auto x = plot.getX() + static_cast<float> (scale.frequencyToNormalised (hz)) * plot.getWidth();

            g.setColour (juce::Colours::white.withAlpha (0.55f));
            g.drawLine (x, axisArea.getY(), x, axisArea.getY() + 3.0f, 1.0f);

            auto text = hz >= 1000.0
                          ? juce::String (hz / 1000.0, std::fmod (hz, 1000.0) < 1.0 ? 0 : 1) + "k"
                          : juce::String (static_cast<int> (hz));

            auto width = juce::jmax (18.0f, static_cast<float> (text.length()) * 5.6f);

            if (x - width * 0.5f >= lastLabelRight + 2.0f && x + width * 0.5f <= captionX - 1.0f)
            {
                g.setColour (juce::Colours::white.withAlpha (0.85f));
                g.drawText (text, juce::Rectangle<float> (x - width * 0.5f, axisArea.getY() + 4.0f,
                                                          width, 14.0f),
                            juce::Justification::centred, false);
                lastLabelRight = x + width * 0.5f;
            }
        }
    }
}

void InstantSpectrumView::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    auto plot = getPlotArea();

    g.fillAll (juce::Colour (0xff060606));

    /*  与左侧长时图之间的一根分隔线。 */
    g.setColour (juce::Colour (0xff2a2a2c));
    g.drawVerticalLine (0, 0.0f, bounds.getHeight());

    if (plot.getWidth() < 10.0f || plot.getHeight() < 10.0f)
        return;

    const auto& scale = analysisEngine.getFrequencyScale();
    const auto& map = analysisEngine.getColorMap();

    auto dbTop = map.getDbMax();
    auto dbBottom = map.getDbMin();
    auto dbRange = juce::jmax (1.0f, dbTop - dbBottom);
    auto levelAxis = static_cast<float> (horizontal ? plot.getWidth() : plot.getHeight());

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

    auto pointAt = [this] (float frequencyPixel, float levelPixel)
    {
        return horizontal ? juce::Point<float> (levelPixel, frequencyPixel)
                          : juce::Point<float> (frequencyPixel, levelPixel);
    };

    // 半音网格：竖着放时是竖线；横着放时是横线，和左边长时图的频率网格同一套。
    if (scale.getSettings().drawNoteLinesOnBackground)
    {
        auto concertA = scale.getSettings().concertPitchA;
        auto lowest = scale.getLowHz();
        auto highest = scale.getHighHz();
        auto firstNote = std::ceil (FrequencyScale::frequencyToMidi (lowest, concertA));
        auto lastNote  = std::floor (FrequencyScale::frequencyToMidi (highest, concertA));

        g.setColour (juce::Colour (0xff2e2e2e));

        for (auto midi = firstNote; midi <= lastNote; midi += 1.0)
        {
            auto hz = FrequencyScale::midiToFrequency (midi, concertA);
            auto p = juce::roundToInt (frequencyAt (scale.frequencyToNormalised (hz)));

            if (horizontal)
                g.drawHorizontalLine (p, plot.getX(), plot.getRight());
            else
                g.drawVerticalLine (p, plot.getY(), plot.getBottom());
        }
    }

    g.setColour (juce::Colour (0xff282828));

    for (auto dB = std::ceil (dbBottom / 10.0f) * 10.0f; dB <= dbTop; dB += 10.0f)
    {
        auto p = juce::roundToInt (levelAt (dB));

        if (horizontal)
            g.drawVerticalLine (p, plot.getY(), plot.getBottom());
        else
            g.drawHorizontalLine (p, plot.getX(), plot.getRight());
    }

    const auto levelSpan = juce::jmax (1, juce::roundToInt (levelAxis));

    if (rampImage.isNull() || rampImage.getWidth() != (horizontal ? levelSpan : 1)
        || rampImage.getHeight() != (horizontal ? 1 : levelSpan))
    {
        rampImage = juce::Image (juce::Image::ARGB,
                                 horizontal ? levelSpan : 1,
                                 horizontal ? 1 : levelSpan, false);
    }

    for (int i = 0; i < levelSpan; ++i)
    {
        auto t = (static_cast<float> (i) + 0.5f) / static_cast<float> (levelSpan);
        rampImage.setPixelAt (horizontal ? i : 0, horizontal ? 0 : i,
                              map.colourAt (horizontal ? t : 1.0f - t));
    }

    analysisEngine.copyCurrentSpectrum (rows);

    const auto steps = static_cast<int> (horizontal ? plot.getHeight() : plot.getWidth());
    poolRowsAlongFrequency (rows, steps);

    if (frequencyLevels.size() == steps)
    {
        for (int step = 0; step < steps; ++step)
        {
            auto dB = frequencyLevels.getUnchecked (step);

            if (dB <= dbBottom)
                continue;

            auto fromEdge = juce::roundToInt (levelAt (dB) - (horizontal ? plot.getX() : plot.getY()));
            auto length = horizontal ? fromEdge : levelSpan - fromEdge;

            if (length < 1)
                continue;

            auto stepPixel = horizontal ? juce::roundToInt (plot.getBottom()) - 1 - step
                                        : juce::roundToInt (plot.getX()) + step;

            auto destX = horizontal ? juce::roundToInt (plot.getX()) : stepPixel;
            auto destY = horizontal ? stepPixel : juce::roundToInt (plot.getY()) + fromEdge;
            auto destW = horizontal ? length : 1;
            auto destH = horizontal ? 1 : length;

            const auto fromRampStart = horizontal ? 0 : fromEdge;

            g.drawImage (rampImage, destX, destY, destW, destH,
                         horizontal ? fromRampStart : 0,
                         horizontal ? 0 : fromRampStart, destW, destH);
        }

        // 浅蓝色包络描边，和桌面版一样让峰的形状读得出来。
        auto stepAt = [&frequencyAt, steps] (float step)
        {
            return frequencyAt (step / static_cast<float> (juce::jmax (1, steps)));
        };

        const auto floorLevel = levelAt (dbBottom);
        juce::Path outline;
        int runStart = -1;

        auto finishRun = [&] (int end)
        {
            outline.startNewSubPath (pointAt (stepAt (static_cast<float> (runStart)), floorLevel));

            for (int step = runStart; step <= end; ++step)
                outline.lineTo (pointAt (stepAt (static_cast<float> (step) + 0.5f),
                                         levelAt (frequencyLevels.getUnchecked (step))));

            outline.lineTo (pointAt (stepAt (static_cast<float> (end + 1)), floorLevel));
            runStart = -1;
        };

        for (int step = 0; step < steps; ++step)
        {
            auto filled = frequencyLevels.getUnchecked (step) > dbBottom;

            if (filled && runStart < 0)
                runStart = step;
            else if (! filled && runStart >= 0)
                finishRun (step - 1);
        }

        if (runStart >= 0)
            finishRun (steps - 1);

        g.setColour (juce::Colour::fromFloatRGBA (0.475f, 0.475f, 1.0f, 1.0f));
        g.strokePath (outline, juce::PathStrokeType (1.5f));
    }

    if (horizontal)
    {
        if (showIntensityScale)
            drawHorizontalLevelAxis (g, bounds, plot);
    }
    else
    {
        drawUprightAxes (g, bounds, plot);
    }

    /*  和 Windows 一样，把音高读数放在右图左下角的小黑框里。 */
    auto pitch = analysisEngine.getPitchResult();

    if (pitch.valid && plot.getWidth() > 90.0f && plot.getHeight() > 80.0f)
    {
        const auto concertA = scale.getSettings().concertPitchA;
        const auto notation = scale.getSettings().notation;
        auto box = juce::Rectangle<float> (plot.getX() + 4.0f, plot.getBottom() - 58.0f, 96.0f, 55.0f);

        g.setColour (juce::Colours::white);
        g.setFont (juce::Font (8.5f, juce::Font::bold));

        auto row = box.reduced (3.0f, 0.0f).withY (box.getY() + 2.0f).withHeight (13.0f);

        for (const auto& line : { juce::String ("Pitch:"_u8),
                                  pitch.noteName (concertA, notation) + " " + pitch.centsText (concertA),
                                  juce::String (juce::roundToInt (pitch.frequencyHz)) + " Hz",
                                  juce::String (pitch.levelDb, 1) + " dB" })
        {
            g.drawText (line, row, juce::Justification::centredLeft, false);
            row = row.translated (0.0f, 13.0f);
        }
    }
}

} // namespace vs
