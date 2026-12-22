#pragma once

#include <JuceHeader.h>
#include "../Analysis/FrequencyScale.h"
#include "../AppSettings.h"
#include "../Utf8Literal.h"

namespace vs
{

/** 手机版设置页的紧凑外观：小一号字号，两个状态的选择画成圆点（JUCE 9 没有 RadioButton）。 */
class SettingsLookAndFeel  : public juce::LookAndFeel_V4
{
public:
    juce::Font getLabelFont (juce::Label&) override                     { return juce::Font (12.0f); }
    juce::Font getComboBoxFont (juce::ComboBox&) override               { return juce::Font (12.0f); }
    juce::Font getTextButtonFont (juce::TextButton&, int) override      { return juce::Font (12.0f); }
    juce::Font getPopupMenuFont() override                              { return juce::Font (13.0f); }

    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& button, bool, bool) override
    {
        if (button.getRadioGroupId() == 0)
        {
            juce::LookAndFeel_V4::drawToggleButton (g, button, false, false);
            return;
        }

        auto ring = juce::Rectangle<float> (12.0f, 12.0f).withCentre (
                        { 9.0f, static_cast<float> (button.getHeight()) / 2.0f });

        g.setColour (button.isEnabled() ? juce::Colour (120, 120, 128) : juce::Colour (70, 70, 76));
        g.drawEllipse (ring, 1.4f);

        if (button.getToggleState())
            g.fillEllipse (ring.reduced (2.0f));

        g.setColour (button.findColour (juce::ToggleButton::textColourId));
        g.setFont (juce::Font (12.0f));
        g.drawText (button.getButtonText(), juce::roundToInt (ring.getRight()) + 5, 0,
                    button.getWidth() - juce::roundToInt (ring.getRight()) - 6, button.getHeight(),
                    juce::Justification::centredLeft, true);
    }
};

/** 安卓版设置面板：只保留“频率标尺”和“界面”两组，覆盖在主界面上。确定才提交。 */
class SettingsPanel  : public juce::Component,
                      private juce::ComboBox::Listener
{
public:
    SettingsPanel();
    ~SettingsPanel() override;

    std::function<void (const FrequencyScaleSettings&, int spectrumPanePercent, int dbRangeDb,
                        bool spectrumHorizontal, bool pitchLineVisible, juce::Colour pitchLineColour,
                        const juce::String& language)> onApply;
    std::function<void()> onCancel;

    /** 每次打开都从当前生效的设置重读，取消过的改动不会留在页面上。 */
    void refreshFromSettings();

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void comboBoxChanged (juce::ComboBox*) override;
    void rebuildNoteBoxes();
    void showRange();
    void shiftOctaves (double factor);
    void commitHzFields();
    void resetToDefaults();
    void applyAndClose();
    void updateColourSwatch();

    FrequencyScaleSettings settings;
    juce::String shownLowHz, shownHighHz;
    bool horizontal = false;
    bool pitchVisible = true;
    juce::Colour pitchColour = juce::Colours::white;
    juce::String language = "en";
    bool syncing = false;

    SettingsLookAndFeel lookAndFeel;

    juce::Label titleLabel { {}, "设置"_u8 };
    juce::GroupComponent scaleGroup { {}, "频率标尺 (Frequency Scale)"_u8 };
    juce::Label lowName { {}, "下限:"_u8 }, highName { {}, "上限:"_u8 };
    juce::Label notationLabel { {}, "记谱法:"_u8 }, lowUnit { {}, "Hz"_u8 }, highUnit { {}, "Hz"_u8 };
    juce::ComboBox lowNoteBox, highNoteBox, notationBox;
    juce::TextEditor lowHzEdit, highHzEdit;
    juce::TextButton octaveUpButton { "总体高八度"_u8 }, octaveDownButton { "总体低八度"_u8 };

    juce::GroupComponent interfaceGroup { {}, "界面 (Interface)"_u8 };
    juce::Label paneWidthLabel { {}, "瞬时频谱宽度:"_u8 }, paneWidthUnit { {}, "%"_u8 };
    juce::TextEditor paneWidthEdit;
    juce::Label dbRangeLabel { {}, "音量dB总范围:"_u8 }, dbRangeUnit { {}, "dB"_u8 };
    juce::TextEditor dbRangeEdit;
    juce::Label orientationLabel { {}, "瞬时频谱图显示方式:"_u8 };
    juce::ToggleButton horizontalChoice { "水平方向"_u8 }, verticalChoice { "垂直方向"_u8 };
    juce::Label pitchLineLabel { {}, "音高线:"_u8 };
    juce::ToggleButton pitchShowToggle { "显示"_u8 };
    juce::TextButton pitchColourButton;
    juce::Label languageLabel { {}, "语言:"_u8 };
    juce::ComboBox languageBox;
    juce::Label languageHint;

    juce::TextButton resetButton { "全部设为默认"_u8 }, cancelButton { "取消"_u8 }, okButton { "确定"_u8 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SettingsPanel)
};

} // namespace vs
