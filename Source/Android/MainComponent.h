#pragma once

#include <JuceHeader.h>
#include "../Engine/AnalysisEngine.h"
#include "LongTermView.h"

namespace vs
{

/** 安卓版主界面：顶栏（打开 + 状态）+ 长时频谱图。
    单文档：打开一个文件就替换掉上一个；没有文件标签、没有菜单、没有设置页。 */
class MainComponent   : public juce::Component,
                        private juce::ChangeListener
{
public:
    MainComponent();
    ~MainComponent() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void openFile();
    void openUrl (const juce::URL& url);
    void loadStagedFile (const juce::File& file);
    void refreshStatus();

    AnalysisEngine analysisEngine;
    LongTermView view;
    juce::TextButton openButton;
    juce::Label statusLabel;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::File stagedFile;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};

} // namespace vs
