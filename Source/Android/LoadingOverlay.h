#pragma once

#include <JuceHeader.h>

namespace vs
{

/** 打开长文件时盖在界面上的"正在载入"进度窗体：居中深色圆角框 + 标题/说明/进度条，
    背后的界面被半透明遮罩压暗并挡住点击，效果对应桌面版的置顶载入提示窗。 */
class LoadingOverlay  : public juce::Component
{
public:
    LoadingOverlay() = default;

    void setProgress (double newProgress)
    {
        newProgress = juce::jlimit (0.0, 1.0, newProgress);

        if (newProgress != progress)
        {
            progress = newProgress;
            repaint();
        }
    }

    void paint (juce::Graphics&) override;

private:
    double progress = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LoadingOverlay)
};

} // namespace vs
