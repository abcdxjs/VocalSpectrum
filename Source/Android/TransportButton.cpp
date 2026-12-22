#include "TransportButton.h"

namespace vs
{

void TransportButton::paintButton (juce::Graphics& g, bool isMouseOverButton, bool isButtonDown)
{
    auto area = getLocalBounds().toFloat();
    auto cx = area.getCentreX();
    auto cy = area.getCentreY() + (isButtonDown ? 1.0f : 0.0f);

    if (isButtonDown || isMouseOverButton)
    {
        g.setColour (juce::Colours::white.withAlpha (isButtonDown ? 0.12f : 0.06f));
        g.fillRoundedRectangle (area.reduced (1.5f, 2.5f), 4.0f);
    }

    auto ink = ! isEnabled() ? juce::Colours::white.withAlpha (0.28f)
                             : juce::Colours::white.withAlpha (isButtonDown ? 0.60f : 0.88f);

    g.setColour (ink);
    juce::Path shape;

    switch (glyph)
    {
        case Glyph::skipToStart:
            g.fillRect (juce::Rectangle<float> (cx - 4.6f, cy - 5.5f, 1.6f, 11.0f));
            shape.startNewSubPath (cx - 1.4f, cy);
            shape.lineTo (cx + 4.4f, cy - 5.5f);
            shape.lineTo (cx + 4.4f, cy + 5.5f);
            shape.closeSubPath();
            g.fillPath (shape);
            break;

        case Glyph::skipToEnd:
            g.fillRect (juce::Rectangle<float> (cx + 3.0f, cy - 5.5f, 1.6f, 11.0f));
            shape.startNewSubPath (cx + 1.4f, cy);
            shape.lineTo (cx - 4.4f, cy - 5.5f);
            shape.lineTo (cx - 4.4f, cy + 5.5f);
            shape.closeSubPath();
            g.fillPath (shape);
            break;

        case Glyph::play:
            shape.startNewSubPath (cx - 3.6f, cy - 5.5f);
            shape.lineTo (cx + 4.4f, cy);
            shape.lineTo (cx - 3.6f, cy + 5.5f);
            shape.closeSubPath();
            g.fillPath (shape);
            break;

        case Glyph::pause:
            g.fillRect (juce::Rectangle<float> (cx - 3.8f, cy - 5.5f, 2.4f, 11.0f));
            g.fillRect (juce::Rectangle<float> (cx + 1.4f, cy - 5.5f, 2.4f, 11.0f));
            break;

        case Glyph::stop:
            g.fillRoundedRectangle (juce::Rectangle<float> (cx - 5.0f, cy - 5.0f, 10.0f, 10.0f), 1.0f);
            break;

        case Glyph::record:
        {
            auto red = juce::Colour::fromFloatRGBA (0.92f, 0.28f, 0.30f, 1.0f);
            g.setColour (! isEnabled() ? red.withMultipliedAlpha (0.35f) : red);
            g.fillEllipse (cx - 5.5f, cy - 5.5f, 11.0f, 11.0f);

            if (lit)
            {
                g.setColour (ink);
                g.drawEllipse (cx - 7.2f, cy - 7.2f, 14.4f, 14.4f, 1.4f);
            }
            break;
        }

        case Glyph::loop:
        {
            if (lit)
            {
                g.setColour (juce::Colours::white.withAlpha (0.18f));
                g.fillRoundedRectangle (area.reduced (2.0f, 3.0f), 4.0f);
                g.setColour (ink);
            }

            juce::Path top, bottom;
            top.addArc (cx - 6.0f, cy - 4.0f, 12.0f, 8.0f, juce::MathConstants<float>::pi * 1.56f,
                        juce::MathConstants<float>::pi * 2.44f, true);
            bottom.addArc (cx - 6.0f, cy - 4.0f, 12.0f, 8.0f, juce::MathConstants<float>::pi * 0.56f,
                           juce::MathConstants<float>::pi * 1.44f, true);

            juce::PathStrokeType stroke (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
            g.strokePath (top, stroke);
            g.strokePath (bottom, stroke);

            shape.startNewSubPath (cx + 3.4f, cy + 0.4f);
            shape.lineTo (cx + 8.6f, cy + 0.4f);
            shape.lineTo (cx + 6.0f, cy + 4.2f);
            shape.closeSubPath();
            shape.startNewSubPath (cx - 3.4f, cy - 0.4f);
            shape.lineTo (cx - 8.6f, cy - 0.4f);
            shape.lineTo (cx - 6.0f, cy - 4.2f);
            shape.closeSubPath();
            g.fillPath (shape);
            break;
        }
    }
}

} // namespace vs
