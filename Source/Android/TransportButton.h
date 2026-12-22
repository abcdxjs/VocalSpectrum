#pragma once

#include <JuceHeader.h>

namespace vs
{

/** 安卓顶栏的播放控制小图标：只画字形，没有边框和文字，和桌面版 IconButton 同一套形状。 */
class TransportButton  : public juce::Button
{
public:
    enum class Glyph  { skipToStart, play, pause, stop, record, skipToEnd, loop };

    TransportButton (Glyph g, const juce::String& tip)
        : juce::Button (tip), glyph (g)
    {
        setWantsKeyboardFocus (false);
    }

    void setGlyph (Glyph newGlyph)
    {
        if (glyph != newGlyph)
        {
            glyph = newGlyph;
            repaint();
        }
    }

    void setLit (bool isLit)
    {
        if (lit != isLit)
        {
            lit = isLit;
            repaint();
        }
    }

    void paintButton (juce::Graphics&, bool isMouseOverButton, bool isButtonDown) override;

private:
    Glyph glyph;
    bool lit = false;
};

/** 顶栏文字按钮用小一号字：默认 LAF 按按钮高度算字号，28 高的按钮仍然顶到 16 号。 */
class CompactButtonLookAndFeel  : public juce::LookAndFeel_V4
{
public:
    juce::Font getTextButtonFont (juce::TextButton&, int) override
    {
        return juce::Font (12.0f);
    }

    juce::Font getComboBoxFont (juce::ComboBox&) override
    {
        return juce::Font (12.0f);
    }
};

} // namespace vs
