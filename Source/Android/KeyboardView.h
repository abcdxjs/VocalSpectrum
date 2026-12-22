#pragma once

#include <JuceHeader.h>
#include "../Analysis/FrequencyScale.h"
#include "../Engine/AnalysisEngine.h"
#include "LongTermView.h"

namespace vs
{

/** 安卓版左侧的紧凑钢琴键盘：一白键等宽一条，白键面上写音名，黑键是跨在缝上的小黑块；
    点按琴键会响一声参考音，音高检测到的键用红色标出。高度对齐左边长时图的绘图区。 */
class KeyboardView  : public juce::Component,
                      public juce::Timer
{
public:
    explicit KeyboardView (AnalysisEngine& engine);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

    static constexpr int keyWidth = 17;
    static constexpr int nameWidth = 13;
    static constexpr int stripWidth = keyWidth + nameWidth;

private:
    void timerCallback() override;
    double plotHeight() const;
    std::vector<int> whiteKeys() const;

    AnalysisEngine& analysisEngine;
    int pressedMidi = -1;
    juce::int64 pressedAt = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KeyboardView)
};

} // namespace vs
