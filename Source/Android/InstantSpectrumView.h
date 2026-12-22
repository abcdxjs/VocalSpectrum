#pragma once

#include <functional>

#include <JuceHeader.h>
#include "../Engine/AnalysisEngine.h"
#include "LongTermView.h"

namespace vs
{

/** 安卓版右侧的瞬时频谱。默认是桌面的竖向模式：频率沿底部横轴，响度从下往上长，
    左侧灰条是 dB 刻度；horizontal 为真时切到横向（频率竖着放、与左边长时图对齐）。
    只画曲线、网格和刻度，不带桌面的拖拽手柄、光标读数和滤波遮罩。 */
class InstantSpectrumView  : public juce::Component,
                             public juce::Timer
{
public:
    explicit InstantSpectrumView (AnalysisEngine& engine);

    void paint (juce::Graphics&) override;
    void resized() override   { repaint(); }

    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

    void setHorizontal (bool on);
    bool isHorizontal() const   { return horizontal; }

    /** "界面"菜单里的"音量状态栏"开关：隐藏 dB 刻度条/带，绘图区铺满。 */
    void setShowIntensityScale (bool show)
    {
        if (showIntensityScale != show)
        {
            showIntensityScale = show;
            repaint();
        }
    }

    /** 单指按住 dB 刻度条上下（横向时左右）拖动，收到新的色标顶端 dB。 */
    std::function<void (float newDbTop)> dbTopChanged;

private:
    void timerCallback() override;
    juce::Rectangle<float> getPlotArea() const;
    void poolRowsAlongFrequency (const juce::Array<float>& rows, int numSteps);
    bool isOverLevelHandle (juce::Point<int>) const;
    void drawHorizontalLevelAxis (juce::Graphics&, juce::Rectangle<float> bounds, juce::Rectangle<float> plot) const;
    void drawUprightAxes (juce::Graphics&, juce::Rectangle<float> bounds, juce::Rectangle<float> plot) const;

    AnalysisEngine& analysisEngine;
    juce::Array<float> rows;
    juce::Array<float> frequencyLevels;
    juce::Image rampImage;
    bool horizontal = false;
    bool showIntensityScale = true;

    bool draggingDbBar = false;
    float dragStartPosition = 0.0f;
    float dragStartDbTop = 0.0f;

    static constexpr int dbAxisWidth = 22;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (InstantSpectrumView)
};

} // namespace vs
