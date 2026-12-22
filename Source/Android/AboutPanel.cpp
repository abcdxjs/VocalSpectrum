#include "AboutPanel.h"

#include "../Utf8Literal.h"

namespace vs
{

AboutPanel::AboutPanel (const juce::String& version)
{
    setOpaque (true);

    message = "用 JUCE 9 复刻 VoceVista 的核心分析功能：\n"_u8
            + "实时频谱 / 音高追踪 (YIN) / 文件声谱图。\n\n"_u8
            + "设置项目见菜单栏的\"设置 Settings\"。"_u8 + "\n"
            + "VoceVista 官网：www.sygyt.com"_u8 + "\n\n"
            + "版本"_u8 + " " + version + "\n"
            + "开发 Agent：Qoder（主要模型 Qwen3.8-Flash）"_u8;

    closeButton.setLookAndFeel (&lookAndFeel);
    closeButton.setColour (juce::TextButton::buttonColourId, juce::Colour (62, 62, 68));
    closeButton.setColour (juce::TextButton::textColourOffId, juce::Colour (222, 222, 226));
    closeButton.onClick = [this]
    {
        setVisible (false);

        if (onClose != nullptr)
            onClose();
    };
    addAndMakeVisible (closeButton);
}

AboutPanel::~AboutPanel()
{
    closeButton.setLookAndFeel (nullptr);
}

juce::Rectangle<int> AboutPanel::cardBounds() const
{
    const auto bounds = getLocalBounds();
    const auto width = juce::jmin (bounds.getWidth() - 32, 560);
    const auto height = juce::jmin (bounds.getHeight() - 20, 272);
    return juce::Rectangle<int> ((bounds.getWidth() - width) / 2,
                                 (bounds.getHeight() - height) / 2,
                                 width, height);
}

void AboutPanel::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black.withAlpha (0.55f));

    const auto card = cardBounds();
    const auto box = card.toFloat();

    g.setColour (juce::Colour (0xff2b2b30));
    g.fillRoundedRectangle (box, 10.0f);
    g.setColour (juce::Colour (0xff57575f));
    g.drawRoundedRectangle (box.reduced (0.5f), 10.0f, 1.0f);

    auto inner = card.reduced (18, 14);

    g.setColour (juce::Colours::white.withAlpha (0.95f));
    g.setFont (juce::Font (16.0f, juce::Font::bold));
    g.drawText ("关于 VocalSpectrum"_u8, inner.removeFromTop (22),
                juce::Justification::centredLeft, false);

    inner.removeFromTop (8);
    inner.removeFromBottom (38);

    g.setColour (juce::Colours::white.withAlpha (0.86f));
    g.setFont (juce::Font (12.5f));
    g.drawFittedText (message, inner, juce::Justification::topLeft, 12);
}

void AboutPanel::resized()
{
    auto inner = cardBounds().reduced (18, 14);
    auto buttons = inner.removeFromBottom (28);
    closeButton.setBounds (buttons.getCentreX() - 38, buttons.getY(), 76, buttons.getHeight());
}

} // namespace vs
