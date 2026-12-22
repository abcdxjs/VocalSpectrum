#pragma once

#include <JuceHeader.h>
#include "../Utf8Literal.h"
#include "TransportButton.h"

namespace vs
{

/** 安卓版“关于”面板：盖在主界面上的居中卡片，不走系统/独立窗口。
    真机上 AlertWindow 的独立弹窗会卡住主线程，设置页和导出页也都是这种组件内覆盖层。 */
class AboutPanel  : public juce::Component
{
public:
    explicit AboutPanel (const juce::String& version);
    ~AboutPanel() override;

    std::function<void()> onClose;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    juce::Rectangle<int> cardBounds() const;

    juce::String message;
    CompactButtonLookAndFeel lookAndFeel;
    juce::TextButton closeButton { "关闭"_u8 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AboutPanel)
};

} // namespace vs
