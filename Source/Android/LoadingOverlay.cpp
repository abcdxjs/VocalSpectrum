#include "LoadingOverlay.h"

#include "../Utf8Literal.h"

namespace vs
{

void LoadingOverlay::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();

    g.fillAll (juce::Colours::black.withAlpha (0.55f));

    const auto boxWidth = juce::jmin (bounds.getWidth() - 48.0f, 520.0f);
    const auto boxHeight = 146.0f;
    auto box = juce::Rectangle<float> ((bounds.getWidth() - boxWidth) * 0.5f,
                                       (bounds.getHeight() - boxHeight) * 0.5f,
                                       boxWidth, boxHeight);

    g.setColour (juce::Colour (0xff2b2b30));
    g.fillRoundedRectangle (box, 10.0f);
    g.setColour (juce::Colour (0xff57575f));
    g.drawRoundedRectangle (box.reduced (0.5f), 10.0f, 1.0f);

    auto inner = box.reduced (18.0f, 14.0f);

    g.setColour (juce::Colours::white.withAlpha (0.95f));
    g.setFont (juce::Font (16.0f, juce::Font::bold));
    g.drawText ("正在载入"_u8, inner.removeFromTop (24.0f), juce::Justification::centredLeft, false);

    inner.removeFromTop (4.0f);

    g.setColour (juce::Colours::white.withAlpha (0.82f));
    g.setFont (juce::Font (12.0f));
    auto message = inner.removeFromTop (44.0f);
    g.drawFittedText ("正在把整份文件读一遍并算出声谱图，读完右边那一格才有东西可画。"_u8,
                      message.toNearestInt(), juce::Justification::topLeft, 3);

    auto bar = inner.removeFromBottom (22.0f).reduced (0.0f, 2.0f);
    g.setColour (juce::Colour (0xff19191d));
    g.fillRoundedRectangle (bar, 5.0f);

    auto fill = bar.withWidth (juce::jmax (6.0f, bar.getWidth() * static_cast<float> (progress)));
    g.setColour (juce::Colour (0xff4a8cff));
    g.fillRoundedRectangle (fill, 5.0f);

    g.setColour (juce::Colours::white);
    g.setFont (juce::Font (11.0f));
    g.drawText (juce::String (juce::roundToInt (progress * 100.0)) + "%", bar,
                juce::Justification::centred, false);
}

} // namespace vs
