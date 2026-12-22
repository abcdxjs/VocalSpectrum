#include "LongTermView.h"


namespace vs
{

LongTermView::LongTermView (AnalysisEngine& engine) : analysisEngine (engine)
{
    startTimerHz (30);
}

juce::Rectangle<float> LongTermView::getPlotArea() const
{
    auto b = getLocalBounds().toFloat();

    b = b.withTrimmedBottom (static_cast<float> (timeAxisHeight));

    if (showFrequencyScale)
        b = b.withTrimmedLeft (static_cast<float> (freqAxisWidth));

    return b;
}

void LongTermView::setVisibleSeconds (double seconds)
{
    visibleSeconds = juce::jlimit (0.5, 600.0, seconds);

    auto duration = analysisEngine.getDurationSeconds();
    viewOriginSeconds = juce::jlimit (0.0, juce::jmax (0.0, duration - visibleSeconds), viewOriginSeconds);

    lastRenderedBounds = {};
    repaint();
}

void LongTermView::fitWindowToDocument()
{
    auto duration = analysisEngine.getDurationSeconds();

    visibleSeconds = duration <= shortVisibleSeconds ? shortVisibleSeconds : defaultVisibleSeconds;
    viewOriginSeconds = 0.0;
    lastRenderedBounds = {};
    renderCache = {};
    lastRenderedVersion = 0;
    lastSeenVersion = 0;
    lastSeenPosition = -1.0;
    repaint();
}

void LongTermView::followCursor()
{
    auto duration = analysisEngine.getDurationSeconds();
    auto cursor = analysisEngine.getPositionSeconds();

    viewOriginSeconds = juce::jlimit (0.0, juce::jmax (0.0, duration - visibleSeconds),
                                      cursor - visibleSeconds * 0.5);
    lastRenderedBounds = {};
    repaint();
}

void LongTermView::timerCallback()
{
    auto file = analysisEngine.getCurrentFile();

    if (file != shownFile)
    {
        shownFile = file;
        fitWindowToDocument();
    }

    /*  录音时最新的列始终贴着窗口右边缘：刚开始录时从左边开始，录满一窗再往后卷。 */
    if (analysisEngine.isLive())
    {
        double liveEnd = 0.0;

        {
            const juce::ScopedLock sl (analysisEngine.getDataLock());
            liveEnd = analysisEngine.getActiveData().getEndTime();
        }

        if (liveEnd > viewOriginSeconds + visibleSeconds)
        {
            viewOriginSeconds = juce::jmax (0.0, liveEnd - visibleSeconds);
            lastRenderedBounds = {};
        }
    }

    /*  播放时播放头跑出可视时间窗，就把窗挪到它居中——和桌面版一样，暂停时不动用户拖到的位置。 */
    auto position = analysisEngine.getPositionSeconds();

    if (analysisEngine.isTransportPlaying())
    {
        if (position < viewOriginSeconds || position > viewOriginSeconds + visibleSeconds)
        {
            followCursor();
            position = analysisEngine.getPositionSeconds();
        }
    }

    /*  The picture is a cache keyed on the data version, so a tick only has to ask whether the
        columns moved on (analysis running) or the playhead did. */
    juce::uint64 version = 0;

    {
        const juce::ScopedLock sl (analysisEngine.getDataLock());
        version = analysisEngine.getActiveData().getVersion();
    }

    if (version != lastSeenVersion || position != lastSeenPosition)
    {
        lastSeenVersion = version;
        lastSeenPosition = position;
        repaint();
    }
}

//==============================================================================
void LongTermView::renderVisibleRegion (SpectrogramData& data, const ColorMap& map,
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
            /*  Analysis row 0 is the lowest frequency; on screen it belongs at the bottom. The two
                rows a pixel covers are averaged by colour so a comb of bright rows and the black
                between them lands on the dimmer blue quiet regions read as -- the same reasoning as
                the desktop SpectrogramView. */
            auto highRow = juce::jlimit (0, numRows - 1,
                               static_cast<int> (static_cast<double> (height - 1 - y) * numRows / height));
            auto lowRow = juce::jmax (highRow - 1,
                              juce::jlimit (0, numRows - 1,
                                 static_cast<int> (static_cast<double> (height - 2 - y) * numRows / height)));

            double sumA = 0.0, sumR = 0.0, sumG = 0.0, sumB = 0.0;
            auto counted = 0;

            for (auto row = lowRow; row <= highRow; ++row)
            {
                auto db = rows[juce::jlimit (0, numRows - 1, row)];

                // Below the displayed range nothing is painted: the note grid behind shows through.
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

            /*  Through PixelARGB rather than a hand-packed uint32: JUCE lays PixelARGB out as
                B,G,R,A on the desktop but R,G,B,A on Android (juce_PixelFormats.h, indexR differs),
                so a value written in ARGB mask order has red and blue swapped on the phone. */
            auto* pixel = reinterpret_cast<juce::PixelARGB*> (reinterpret_cast<char*> (bd.data)
                                                              + static_cast<ptrdiff_t> (y) * bd.lineStride
                                                              + static_cast<ptrdiff_t> (x) * bd.pixelStride);
            *pixel = juce::PixelARGB (static_cast<juce::uint8> (mean (sumA)), static_cast<juce::uint8> (mean (sumR)),
                                      static_cast<juce::uint8> (mean (sumG)), static_cast<juce::uint8> (mean (sumB)));
        }
    }
}

void LongTermView::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    auto plot = getPlotArea();

    g.fillAll (juce::Colours::black);

    if (plot.getWidth() < 10.0f || plot.getHeight() < 10.0f)
        return;

    analysisEngine.getFrequencyScale().drawBackgroundGrid (g, plot);

    auto& data = analysisEngine.getActiveData();
    const auto& map = analysisEngine.getColorMap();

    auto firstTime = viewOriginSeconds;
    int firstColumn = -1;

    {
        const juce::ScopedLock sl (analysisEngine.getDataLock());

        /*  Columns exist only for the time that was actually analysed, so the picture has to land
            in that slice of the window: painting it across the whole pane made a recording that
            had just started claim the full ten seconds. */
        auto dataStart = juce::jmax (firstTime, data.getStartTime());
        auto dataEnd = juce::jmin (firstTime + visibleSeconds, data.getEndTime());
        firstColumn = data.indexOfTime (dataStart);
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
            lastRenderedBounds = {};
            renderCache = {};
        }

        if (renderCache.isValid())
        {
            g.setColour (juce::Colours::white);
            g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality);
            g.drawImage (renderCache, dest, juce::RectanglePlacement::stretchToFit, false);
        }

        if (map.isPitchLineVisible())
            drawPitchContour (g, plot, data, firstColumn);
    }

    auto cursor = analysisEngine.getPositionSeconds();

    if (cursor >= firstTime && cursor <= firstTime + visibleSeconds && data.getNumColumns() > 0)
    {
        auto x = plot.getX() + static_cast<float> ((cursor - firstTime) / visibleSeconds) * plot.getWidth();
        g.setColour (juce::Colour::fromFloatRGBA (0.30f, 0.95f, 0.35f, 1.0f));
        g.drawVerticalLine (static_cast<int> (x), plot.getY(), plot.getBottom());
    }

    if (showFrequencyScale)
        drawFrequencyAxis (g, bounds.withWidth (static_cast<float> (freqAxisWidth))
                                    .withTrimmedBottom (static_cast<float> (timeAxisHeight)), plot);

    drawTimeAxis (g, juce::Rectangle<float> (plot.getX(), plot.getBottom(), plot.getWidth(),
                                             static_cast<float> (timeAxisHeight)));
}

void LongTermView::drawPitchContour (juce::Graphics& g, juce::Rectangle<float> plot,
                                     SpectrogramData& data, int firstColumn)
{
    if (firstColumn < 0)
        return;

    const auto& scale = analysisEngine.getFrequencyScale();
    auto lastX = 0.0f, lastY = 0.0f;
    auto started = false;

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

void LongTermView::drawTimeAxis (juce::Graphics& g, juce::Rectangle<float> area)
{
    g.setColour (juce::Colour::fromFloatRGBA (0.12f, 0.12f, 0.13f, 1.0f));
    g.fillRect (area);

    auto plot = getPlotArea();
    auto secondsPerPixel = visibleSeconds / static_cast<double> (jmax (1, static_cast<int> (plot.getWidth())));

    static const double candidates[] = { 0.1, 0.25, 0.5, 1.0, 2.0, 5.0, 10.0, 15.0, 30.0, 60.0, 120.0, 300.0 };
    auto step = candidates[11];

    for (auto c : candidates)
    {
        if (c / secondsPerPixel >= 56.0)
        {
            step = c;
            break;
        }
    }

    g.setColour (juce::Colours::white.withAlpha (0.85f));
    g.setFont (13.0f);

    auto first = std::ceil (viewOriginSeconds / step) * step;

    for (auto t = first; t <= viewOriginSeconds + visibleSeconds + 1.0e-9; t += step)
    {
        auto x = plot.getX() + static_cast<float> ((t - viewOriginSeconds) / visibleSeconds) * plot.getWidth();
        auto minutes = static_cast<int> (t) / 60;
        auto seconds = static_cast<int> (std::fmod (t, 60.0));

        g.drawLine (x, area.getY(), x, area.getY() + 4.0f, 1.0f);

        auto label = step < 1.0
            ? juce::String::formatted ("%d:%02d.%02d", minutes, seconds,
                                       static_cast<int> (std::lround (std::fmod (t, 1.0) * 100.0)))
            : juce::String::formatted ("%d:%02d", minutes, seconds);

        /*  末尾的刻度就在窗格右边缘，文字居中会有一半被右边的瞬时图裁掉；把标签框往里收。 */
        auto labelRight = juce::jmin (x + 30.0f, area.getRight() - 2.0f);

        g.drawText (label, juce::Rectangle<float> (labelRight - 60.0f, area.getY() + 4.0f, 60.0f, 16.0f),
                    juce::Justification::centred, false);
    }
}

void LongTermView::drawFrequencyAxis (juce::Graphics& g, juce::Rectangle<float> area,
                                      juce::Rectangle<float> plot) const
{
    const auto& scale = analysisEngine.getFrequencyScale();

    g.setColour (juce::Colour::fromFloatRGBA (0.16f, 0.16f, 0.17f, 1.0f));
    g.fillRect (area);

    g.setColour (juce::Colours::white.withAlpha (0.85f));
    g.setFont (9.5f);
    g.drawText ("Hz", area.withHeight (13.0f).withTrimmedRight (2.5f),
                juce::Justification::centredRight, false);

    auto lastY = 1.0e9;
    auto rowHeight = 12.0f;

    for (auto decade = 10.0; decade <= 100000.0; decade *= 10.0)
    {
        for (auto stepIndex = 1; stepIndex <= 9; ++stepIndex)
        {
            auto hz = decade * stepIndex;

            if (hz < scale.getLowHz() || hz > scale.getHighHz())
                continue;

            auto y = plot.getY() + static_cast<float> (scale.frequencyToY (hz, plot.getHeight()));

            if (y < plot.getY() + 14.0f || lastY - y < rowHeight)
                continue;

            lastY = y;

            g.drawText (juce::String (static_cast<int> (hz)),
                        area.withY (y - rowHeight * 0.5f).withHeight (rowHeight).withTrimmedRight (2.5f),
                        juce::Justification::centredRight, false);
            g.drawLine (area.getRight() - 2.5f, y, area.getRight(), y, 1.0f);
        }
    }
}

//==============================================================================
void LongTermView::mouseDown (const juce::MouseEvent& e)
{
    const auto source = e.source.getIndex();
    int slot = -1;

    for (int i = 0; i < 2; ++i)
        if (touches[i].source == source)
            slot = i;

    if (slot < 0)
        for (int i = 0; i < 2; ++i)
            if (touches[i].source < 0)
            {
                slot = i;
                break;
            }

    if (slot < 0)
        return;

    touches[slot] = { source, e.position.x, e.position.y };
    touchCount = 0;

    for (auto& t : touches)
        if (t.source >= 0)
            ++touchCount;

    auto plot = getPlotArea();

    if (touchCount == 1)
    {
        panning = true;
        pinching = false;
        panStartX = e.position.x;
        panStartOrigin = viewOriginSeconds;
        gestureMoved = false;
    }
    else if (touchCount == 2)
    {
        /*  第二根手指落下：进入捏合。以两指中点为锚——缩放时中点下面的那个时刻保持在同一
            屏幕位置，和桌面上滚轮缩放围绕的东西是一个意思。 */
        panning = false;
        pinching = true;
        gestureMoved = true;

        const auto dx = touches[0].x - touches[1].x;
        const auto dy = touches[0].y - touches[1].y;
        pinchStartDistance = juce::jmax (1.0f, std::hypot (dx, dy));
        pinchStartVisible = visibleSeconds;

        const auto midX = 0.5f * (touches[0].x + touches[1].x);
        pinchAnchorFraction = juce::jlimit (0.0f, 1.0f,
                                            (midX - plot.getX()) / juce::jmax (1.0f, plot.getWidth()));
        pinchAnchorTime = viewOriginSeconds + pinchAnchorFraction * visibleSeconds;
    }
}

void LongTermView::mouseDrag (const juce::MouseEvent& e)
{
    const auto source = e.source.getIndex();
    int slot = -1;

    for (int i = 0; i < 2; ++i)
        if (touches[i].source == source)
            slot = i;

    if (slot < 0)
        return;

    touches[slot].x = e.position.x;
    touches[slot].y = e.position.y;

    auto plot = getPlotArea();
    auto duration = analysisEngine.getDurationSeconds();

    if (touchCount == 1 && panning)
    {
        const auto dx = touches[slot].x - panStartX;

        if (std::abs (dx) > 4.0f)
            gestureMoved = true;

        const auto secPerPixel = visibleSeconds / juce::jmax (1.0f, plot.getWidth());
        const auto maxOrigin = juce::jmax (0.0, duration - visibleSeconds);

        viewOriginSeconds = juce::jlimit (0.0, maxOrigin, panStartOrigin - dx * secPerPixel);
        lastRenderedBounds = {};
        repaint();
    }
    else if (touchCount == 2 && pinching)
    {
        const auto dx = touches[0].x - touches[1].x;
        const auto dy = touches[0].y - touches[1].y;
        const auto distance = juce::jmax (1.0f, std::hypot (dx, dy));

        const auto newVisible = juce::jlimit (0.5, 600.0, pinchStartVisible * pinchStartDistance / distance);
        const auto maxOrigin = juce::jmax (0.0, duration - newVisible);

        visibleSeconds = newVisible;
        viewOriginSeconds = juce::jlimit (0.0, maxOrigin, pinchAnchorTime - pinchAnchorFraction * newVisible);
        lastRenderedBounds = {};
        repaint();
    }
}

void LongTermView::mouseUp (const juce::MouseEvent& e)
{
    const auto source = e.source.getIndex();
    int slot = -1;

    for (int i = 0; i < 2; ++i)
        if (touches[i].source == source)
            slot = i;

    if (slot < 0)
        return;

    touches[slot].source = -1;
    touchCount = 0;

    for (auto& t : touches)
        if (t.source >= 0)
            ++touchCount;

    if (touchCount == 1)
    {
        /*  捏合松掉一根手指：剩下那根接着当拖动，从当前位置起算，不算一次点击。 */
        panning = true;
        pinching = false;
        gestureMoved = true;

        for (auto& t : touches)
            if (t.source >= 0)
            {
                panStartX = t.x;
                panStartOrigin = viewOriginSeconds;
            }
    }
    else if (touchCount == 0)
    {
        const auto wasTap = ! gestureMoved && ! pinching;
        panning = false;
        pinching = false;

        if (wasTap && analysisEngine.getDurationSeconds() > 0.0)
        {
            auto plot = getPlotArea();

            if (plot.contains (e.position))
            {
                const auto fraction = juce::jlimit (0.0f, 1.0f, (e.position.x - plot.getX()) / plot.getWidth());
                const auto time = viewOriginSeconds + fraction * visibleSeconds;

                analysisEngine.seekTo (time);
            }
        }
    }
}

} // namespace vs
