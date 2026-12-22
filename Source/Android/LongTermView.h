#pragma once

#include <JuceHeader.h>
#include "../Engine/AnalysisEngine.h"

namespace vs
{
/** 安卓版的长时频谱图：只画（网格、列图、音高线、时间轴、频率轴、播放头），
    不带桌面版的标记、选区、滤波器、右键菜单。手势按触屏重写：
    单指左右拖 = 平移时间窗；双指 = 捏合缩放（以两指中点为锚）。
    安卓上 JUCE 不会调 mouseMagnify —— 每根手指是独立的 MouseInputSource，见
    ComponentPeerView.java 的 onTouchEvent，所以这里按 e.source.getIndex() 记两根手指。 */
class LongTermView   : public juce::Component,
                       public juce::Timer
{
public:
    explicit LongTermView (AnalysisEngine& engine);
    ~LongTermView() override = default;

    void paint (juce::Graphics&) override;
    void resized() override   { repaint(); }

    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

    void setVisibleSeconds (double seconds);
    double getVisibleSeconds() const   { return visibleSeconds; }
    double getViewOriginSeconds() const   { return viewOriginSeconds; }

    /** 把时间窗挪到播放头居中：回到开头/跳到结尾时用，和桌面版 followCursor 一致。 */
    void followCursor();

    /** 新建录音/换文档时回到默认时间窗。 */
    void resetForNewDocument()   { fitWindowToDocument(); }

    /** 色标/亮度/对比度变了：列图缓存里存的是旧颜色，作废后重画。 */
    void refreshColours()        { lastRenderedBounds = {}; repaint(); }

    /** "界面"菜单里的"频率刻度"开关：隐藏时绘图区向左铺满。 */
    void setShowFrequencyScale (bool show)
    {
        if (showFrequencyScale != show)
        {
            showFrequencyScale = show;
            lastRenderedBounds = {};
            repaint();
        }
    }

    bool isShowingFrequencyScale() const   { return showFrequencyScale; }

    static constexpr double defaultVisibleSeconds = 10.0;
    static constexpr double shortVisibleSeconds = 5.0;

    static constexpr int timeAxisHeight = 24;
    static constexpr int freqAxisWidth = 27;

private:
    void timerCallback() override;
    juce::Rectangle<float> getPlotArea() const;
    void renderVisibleRegion (SpectrogramData& data, const ColorMap& map, int firstColumn, int numColumns);
    void drawTimeAxis (juce::Graphics&, juce::Rectangle<float> area);
    void drawPitchContour (juce::Graphics&, juce::Rectangle<float> plot, SpectrogramData& data, int firstColumn);
    void drawFrequencyAxis (juce::Graphics&, juce::Rectangle<float> area, juce::Rectangle<float> plot) const;
    void fitWindowToDocument();

    AnalysisEngine& analysisEngine;
    juce::Image renderCache;
    juce::uint64 lastRenderedVersion = 0;
    juce::Rectangle<int> lastRenderedBounds;
    juce::uint64 lastSeenVersion = 0;
    double lastSeenPosition = -1.0;

    double visibleSeconds = defaultVisibleSeconds;
    double viewOriginSeconds = 0.0;
    bool showFrequencyScale = true;
    juce::File shownFile;

    struct TouchPoint { int source = -1; float x = 0.0f; float y = 0.0f; };
    TouchPoint touches[2];
    int touchCount = 0;

    bool panning = false;
    float panStartX = 0.0f;
    double panStartOrigin = 0.0;

    bool pinching = false;
    float pinchStartDistance = 1.0f;
    double pinchStartVisible = defaultVisibleSeconds;
    double pinchAnchorTime = 0.0;
    float pinchAnchorFraction = 0.0f;

    bool gestureMoved = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LongTermView)
};

} // namespace vs
