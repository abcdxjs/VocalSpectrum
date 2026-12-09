#include "KeyboardView.h"
#include "SpectrogramView.h"

namespace vs
{

namespace
{
    auto isNatural = [] (int midi)
    {
        switch (((midi % 12) + 12) % 12)
        {
            case 0: case 2: case 4: case 5: case 7: case 9: case 11: return true;
            default: return false;
        }
    };

    /** How long a clicked key stays down. The note itself rings far longer; this is only the
        click's own feedback. */
    constexpr juce::int64 pressHoldMs = 180;

    /*  Sunken means pulled in from both seams and darkened a step. The strip is barely forty
        pixels across, so a drawn shadow would read as a smudge rather than as depth. */
    void drawPressed (juce::Graphics& g, float x, float yTop, float width, float height,
                      juce::Colour face, juce::Colour edge)
    {
        auto inset = height * 0.15f;

        g.setColour (face);
        g.fillRect (x, yTop + inset, width, height - inset * 2.0f);

        g.setColour (edge);
        g.fillRect (x, yTop + inset, width, 1.5f);
        g.fillRect (x, yTop + height - inset - 1.5f, width, 1.5f);
    }
}

KeyboardView::KeyboardView (AnalysisEngine& engine) : analysisEngine (engine)
{
    startTimerHz (10);
}

/*  The press is dropped on this timer rather than on a one-shot, which would outlive the view and
    fire into a deleted component. */
void KeyboardView::timerCallback()
{
    if (pressedMidi >= 0 && juce::Time::getMillisecondCounter() - pressedAt >= pressHoldMs)
        pressedMidi = -1;

    repaint();
}

int KeyboardView::stripWidth() const
{
    return juce::roundToInt (px ((showKeys ? keyWidth + nameWidth : 0.0)
                                 + (showFrequencyScale ? hzWidth : 0.0)));
}

double KeyboardView::axisHeight() const
{
    return juce::jmax (1.0, static_cast<double> (getHeight())
                            - static_cast<double> (SpectrogramView::timeAxisHeight) * chrome);
}

std::vector<int> KeyboardView::whiteKeys() const
{
    const auto& scale = analysisEngine.getFrequencyScale();
    auto concertA = scale.getSettings().concertPitchA;

    auto lowMidi = static_cast<int> (std::floor (FrequencyScale::frequencyToMidi (scale.getLowHz(), concertA)));
    auto highMidi = static_cast<int> (std::ceil (FrequencyScale::frequencyToMidi (scale.getHighHz(), concertA)));

    std::vector<int> keys;

    for (auto midi = highMidi; midi >= lowMidi; --midi)
        if (isNatural (midi))
            keys.push_back (midi);

    return keys;
}

void KeyboardView::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();

    /*  Each half takes the room it is given from the left, so switching one off slides the other
        into its place rather than leaving a gap where the keys used to be. */
    const auto keysWidth = px (showKeys ? keyWidth + nameWidth : 0.0);
    const auto keys = bounds.withWidth (keysWidth);
    const auto hzArea = bounds.withX (keys.getRight())
                                  .withWidth (px (showFrequencyScale ? hzWidth : 0.0));

    const auto& scale = analysisEngine.getFrequencyScale();
    auto concertA = scale.getSettings().concertPitchA;

    g.fillAll (juce::Colour::fromFloatRGBA (0.16f, 0.16f, 0.17f, 1.0f));

    if (showKeys)
    {
        g.setColour (juce::Colours::white);
        g.fillRect (keys);
    }

    auto plotHeight = axisHeight();
    auto white = whiteKeys();

    auto pitch = analysisEngine.getPitchResult();
    auto highlight = pitch.valid ? static_cast<int> (std::round (FrequencyScale::frequencyToMidi (pitch.frequencyHz, concertA))) : -1;

    /*  VoceVista divides the strip into one equal band per white key rather than laying the keys on
        the pitch axis, so E-F and B-C get the same width as the rest and the names sit up to
        0.7 of a semitone off the rows they name. The Hz column beside it is left on the true axis,
        which is what makes the two readable against each other. */
    auto band = plotHeight / static_cast<double> (jmax (1, static_cast<int> (white.size())));

    /*  VoceVista's default range puts a semitone row at barely twelve pixels, and a Helmholtz name
        spends half of that on its superscript, so the labels are drawn a size up and given a band
        taller than the row instead of being clipped by it. */
    auto labelFont = juce::Font (px (13.0));
    auto octaveFont = juce::Font (px (14.0), juce::Font::bold);

    for (size_t i = 0; showKeys && i < white.size(); ++i)
    {
        auto yTop = static_cast<float> (static_cast<double> (i) * band);
        auto yBottom = static_cast<float> (static_cast<double> (i + 1) * band);
        auto midi = white[i];

        if (midi == highlight)
        {
            g.setColour (juce::Colour::fromFloatRGBA (0.85f, 0.15f, 0.15f, 1.0f));
            g.fillRect (keys.getX(), yTop, keys.getWidth(), yBottom - yTop);
        }

        if (midi == pressedMidi)
            drawPressed (g, keys.getX(), yTop, keys.getWidth(), static_cast<float> (band),
                         juce::Colour (204, 204, 208), juce::Colour (118, 118, 124));

        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.drawHorizontalLine (static_cast<int> (yTop), keys.getX(), keys.getRight());

        // VoceVista names the white keys only; the blacks are read off the neighbouring rows.
        auto name = scale.frequencyToNoteName (FrequencyScale::midiToFrequency (midi, concertA));
        auto isOctave = (midi % 12 + 12) % 12 == 0;

        /*  The name goes on the white face itself, right-aligned in the strip the black keys stop
            short of, which is where VoceVista writes it and why the strip is wider than a key. */
        g.setColour (isOctave ? juce::Colours::black
                              : juce::Colours::black.withAlpha (0.8f));
        g.setFont (isOctave ? octaveFont : labelFont);
        g.drawText (name, juce::Rectangle<float> (keys.getRight() - px (nameWidth), yTop - px (4.0),
                                                  px (nameWidth) - 2.0f, band + px (8.0)),
                    juce::Justification::centredRight, true);
    }

    /*  Half a band tall and centred on the seam, so the tab bites into both faces it belongs
        between -- and only where the two naturals are a whole tone apart, because E-F and B-C
        have no black key between them. */
    auto tabHeight = band * 0.5;

    for (size_t i = 0; showKeys && i + 1 < white.size(); ++i)
    {
        if (white[i] - white[i + 1] != 2)
            continue;

        auto midi = white[i] - 1;
        auto yTop = static_cast<float> (static_cast<double> (i + 1) * band - tabHeight * 0.5);

        g.setColour (midi == highlight ? juce::Colour::fromFloatRGBA (0.85f, 0.15f, 0.15f, 1.0f)
                                       : juce::Colours::black);
        g.fillRect (keys.getX(), yTop, px (keyWidth), static_cast<float> (tabHeight));

        if (midi == pressedMidi)
            drawPressed (g, keys.getX(), yTop, px (keyWidth),
                         static_cast<float> (tabHeight),
                         juce::Colour (74, 74, 80), juce::Colour (26, 26, 30));
    }

    if (showFrequencyScale)
        drawFrequencyColumn (g, hzArea, plotHeight);

    /*  A seam is drawn only where two drawn things meet, or where a drawn thing meets the pane
        beside it -- a line down the middle of nothing would read as a broken key. */
    g.setColour (juce::Colours::black.withAlpha (0.8f));

    if (showKeys && showFrequencyScale)
        g.drawVerticalLine (static_cast<int> (keys.getRight()), 0.0f, bounds.getHeight());

    if (showKeys || showFrequencyScale)
        g.drawVerticalLine (static_cast<int> (hzArea.getRight()), 0.0f, bounds.getHeight());
}

/*  VoceVista marks the column at every 1-9 step of every decade -- 2000, 3000, 8000, 900, 200 --
    because those are the rows the ear actually reads. The column here is narrower than its, so a
    label is dropped rather than squeezed whenever two land closer than a row of text. */
void KeyboardView::drawFrequencyColumn (juce::Graphics& g, juce::Rectangle<float> area,
                                        double plotHeight) const
{
    const auto& scale = analysisEngine.getFrequencyScale();

    g.setColour (juce::Colours::white.withAlpha (0.85f));
    g.setFont (px (11.0));
    g.drawText ("Hz"_u8, area.withHeight (px (16.0)).withTrimmedRight (px (5.0)),
                juce::Justification::centredRight, false);

    auto lastY = 1.0e9;
    auto rowHeight = px (14.0);

    for (auto decade = 10.0; decade <= 100000.0; decade *= 10.0)
    {
        for (auto step = 1; step <= 9; ++step)
        {
            auto hz = decade * step;

            if (hz < scale.getLowHz() || hz > scale.getHighHz())
                continue;

            auto y = static_cast<float> (scale.frequencyToY (hz, plotHeight));

            if (y < px (20.0) || lastY - y < rowHeight)
                continue;

            lastY = y;

            g.drawText (juce::String (static_cast<int> (hz)),
                        area.withY (y - rowHeight * 0.5f).withHeight (rowHeight).withTrimmedRight (px (8.0)),
                        juce::Justification::centredRight, false);
            g.drawLine (area.getRight() - px (4.0), y, area.getRight(), y, 1.0f);
        }
    }
}

/*  The keys sound a reference pitch when clicked, so they get the pointing hand over the key strip
    -- and over the note names beside it, which belong to the same rows and answer a click the same
    way -- and leave the plain arrow over the Hz column, which is a readout and does nothing. */
void KeyboardView::mouseMove (const juce::MouseEvent& e)
{
    const auto overKeys = showKeys && static_cast<double> (e.x) < px (keyWidth + nameWidth);

    setMouseCursor (overKeys ? juce::MouseCursor (juce::MouseCursor::PointingHandCursor)
                             : juce::MouseCursor (juce::MouseCursor::NormalCursor));
}

void KeyboardView::mouseExit (const juce::MouseEvent&)
{
    setMouseCursor (juce::MouseCursor::NormalCursor);
}

void KeyboardView::mouseDown (const juce::MouseEvent& e)
{
    /*  A key sounds only for a left click on the key strip, and only above the time axis. The Hz
        column beside the keys is a readout, and a right click is how the panes ask for their menus,
        so neither may ring a note. */
    if (! showKeys || ! e.mods.isLeftButtonDown())
        return;

    if (static_cast<double> (e.x) >= px (keyWidth + nameWidth)
        || static_cast<double> (e.y) >= axisHeight())
        return;

    auto white = whiteKeys();

    if (white.empty())
        return;

    auto band = axisHeight() / static_cast<double> (white.size());
    auto index = juce::jlimit (static_cast<size_t> (0), white.size() - 1,
                               static_cast<size_t> (static_cast<double> (e.y) / band));
    auto midi = white[index];

    // The tab over the seam below this band is the black key between the two naturals.
    if (e.x < px (keyWidth) && index + 1 < white.size() && white[index] - white[index + 1] == 2)
        if (std::abs (static_cast<double> (e.y) - static_cast<double> (index + 1) * band) <= band * 0.25)
            midi = white[index] - 1;

    analysisEngine.playReferencePitch (midi);

    pressedMidi = midi;
    pressedAt = juce::Time::getMillisecondCounter();
    repaint();
}

} // namespace vs
