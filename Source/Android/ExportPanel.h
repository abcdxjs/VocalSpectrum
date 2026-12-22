#pragma once

#include <JuceHeader.h>
#include "../AppSettings.h"
#include "../Utf8Literal.h"
#include "SettingsPanel.h"

namespace vs
{

/** 导出面板的控件比设置页还挤：复选框统一用 12 号字和更小的勾选格，长英文标签才放得进半宽列。 */
class ExportLookAndFeel  : public SettingsLookAndFeel
{
public:
    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& button,
                           bool highlighted, bool down) override
    {
        if (button.getRadioGroupId() != 0)
        {
            SettingsLookAndFeel::drawToggleButton (g, button, highlighted, down);
            return;
        }

        const auto fontSize = juce::jmin (12.0f, static_cast<float> (button.getHeight()) * 0.8f);
        const auto tickWidth = fontSize * 1.05f;

        drawTickBox (g, button, 2.0f, (static_cast<float> (button.getHeight()) - tickWidth) * 0.5f,
                     tickWidth, tickWidth, button.getToggleState(), button.isEnabled(),
                     highlighted, down);

        g.setColour (button.findColour (juce::ToggleButton::textColourId));
        g.setFont (fontSize);

        if (! button.isEnabled())
            g.setOpacity (0.5f);

        g.drawFittedText (button.getButtonText(),
                          button.getLocalBounds().withTrimmedLeft (juce::roundToInt (tickWidth) + 5)
                                                 .withTrimmedRight (1),
                          juce::Justification::centredLeft, 2);
    }
};

/** 安卓版导出截图面板：选项和 Windows 的 ExportWindow 对齐（导出范围、三个视图、文件名、格式），
    文件写到哪由随后的系统保存对话框决定。 */
class ExportPanel  : public juce::Component
{
public:
    enum View : int
    {
        longTerm = 1,
        shortTerm = 2,
        keyboard = 3
    };

    enum Format : int
    {
        png = 1,
        jpg = 2,
        bmp = 3,
        webp = 4
    };

    ExportPanel();
    ~ExportPanel() override;

    std::function<void (juce::SparseSet<int> views, bool wholeWindow, int format,
                        const juce::String& stem)> onExport;
    std::function<void()> onClose;
    std::function<void (const juce::SparseSet<int>& views, bool tinted)> onSelectionChanged;

    void refreshFromSettings (const juce::String& suggestedStem, bool keyboardShown, bool spectrumShown);
    void updateSelection();

    void paint (juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;

    static juce::String extensionForFormat (int format);
    static juce::String cursorStamp (double seconds);

private:
    juce::Rectangle<int> cardBounds() const;
    void updateViewsEnabled();
    juce::SparseSet<int> selectedViews() const;
    void exportNow();

    ExportLookAndFeel lookAndFeel;

    juce::Label titleLabel { {}, "导出频谱图"_u8 };
    juce::GroupComponent scopeGroup { {}, "导出范围"_u8 };
    juce::ToggleButton wholeChoice { "整个程序窗口"_u8 }, viewsChoice { "所选视图"_u8 };
    juce::GroupComponent viewsGroup { {}, "选择视图"_u8 };
    juce::ToggleButton keyboardToggle { "钢琴键盘"_u8 }, longTermToggle { "长时图"_u8 }, shortTermToggle { "短时图"_u8 };
    juce::GroupComponent outputGroup { {}, "输出"_u8 };
    juce::Label nameLabel { {}, "文件名:"_u8 }, formatLabel { {}, "格式:"_u8 };
    juce::TextEditor nameEdit;
    juce::ComboBox formatBox;
    juce::TextButton exportButton { "导出"_u8 }, closeButton { "关闭"_u8 };
    bool keyboardAvailable = true, shortTermAvailable = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ExportPanel)
};

} // namespace vs
