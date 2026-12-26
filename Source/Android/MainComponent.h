#pragma once

#include <JuceHeader.h>
#include "../Engine/AnalysisEngine.h"
#include "AboutPanel.h"
#include "ExportPanel.h"
#include "InstantSpectrumView.h"
#include "KeyboardView.h"
#include "LoadingOverlay.h"
#include "LongTermView.h"
#include "SettingsPanel.h"
#include "TransportButton.h"

namespace vs
{

/** 安卓顶栏的文件标签条：最多三个等宽小标签，点击切换。 */
class AndroidFileTabStrip  : public juce::Component
{
public:
    std::function<void(int)> onSelect;

    void setTabs (const juce::StringArray& names, int activeIndex);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    juce::StringArray labels;
    int active = -1;
};

/** 安卓版主界面：顶栏（文件 / 界面 / 设置 / 走带 / 输入源 / 文件标签 / 导出 / 关于）+ 键盘 +
    长时频谱图 + 右侧瞬时频谱图，外加设置、导出、关于三个组件内覆盖面板。最多同时打开 3 个文档
    （包括新建录音）。 */
class MainComponent   : public juce::Component,
                        private juce::ChangeListener,
                        private juce::Timer
{
public:
    MainComponent();
    ~MainComponent() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    static constexpr int topBarHeight = 40;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void openFile();
    void openFilePicker();
    void openUrl (const juce::URL& url);
    void openStagedFile (const juce::File& file, const juce::String& displayName, bool ownedCopy);
    void activateTab (int index);
    void loadTab (int index);
    void removeTabAt (int index);
    int findRecordingTab() const;
    void refreshTabs();
    void markRecordingTabSaved (const juce::File& stagedCopy, const juce::String& displayName);
    void refreshStatus();
    void refreshTransport();

    void showFileMenu();
    void showViewMenu();
    void showSettings();
    void showExport();
    void showAbout();
    void populateInputDevices();
    void refreshInputSelection();
    void applyViewVisibility();
    void setExportHighlight (const juce::SparseSet<int>& views, bool tinted);
    void applyExportTint();
    void setShowKeyboard (bool show);
    void setShowFrequencyScale (bool show);
    void setShowIntensityScale (bool show);
    void setShowSpectrum (bool show);
    void exportScreenshot (const juce::SparseSet<int>& views, bool wholeWindow, int format,
                           const juce::String& stem);
    void startNewRecording();
    void createNewRecordingNow();
    void saveRecording();
    void saveRecordingAs (const juce::String& extension);
    void closeDocument();
    void closeDocumentNow();
    void toggleRecord();

    AnalysisEngine analysisEngine;
    CompactButtonLookAndFeel buttonLookAndFeel;
    KeyboardView keyboard;
    LongTermView view;
    InstantSpectrumView spectrumView;
    LoadingOverlay loadingOverlay;
    TransportButton startButton;
    TransportButton playButton;
    TransportButton stopButton;
    TransportButton recordButton;
    TransportButton endButton;
    TransportButton loopButton;
    juce::ComboBox inputDeviceBox;
    std::vector<AnalysisEngine::InputDeviceInfo> inputDevices;
    juce::TextButton fileButton;
    juce::TextButton viewButton;
    juce::TextButton settingsButton;
    juce::TextButton exportButton;
    juce::TextButton aboutButton;
    juce::Label statusLabel;
    AndroidFileTabStrip tabStrip;
    struct ExportTint : public juce::Component
    {
        std::vector<juce::Rectangle<int>> panes;
        void paint (juce::Graphics&) override;
    };
    ExportTint exportTintOverlay;
    juce::SparseSet<int> tintedViews;
    bool tintActive = false;
    std::unique_ptr<juce::FileChooser> chooser;
    std::unique_ptr<juce::FileChooser> saveChooser;
    std::unique_ptr<juce::FileChooser> exportChooser;
    std::unique_ptr<SettingsPanel> settingsPanel;
    std::unique_ptr<ExportPanel> exportPanel;
    std::unique_ptr<AboutPanel> aboutPanel;

    struct OpenTab
    {
        juce::String displayName;
        juce::File file;       // staged/cached backing file; empty for an unsaved recording
        bool ownedFile = false; // staged copy created by us and safe to delete when the tab closes
        bool recording = false; // still backed by the engine's recording session
    };
    std::vector<OpenTab> openTabs;
    int activeTab = -1;
    juce::Rectangle<int> safeContentBounds;
    bool lastTransportPlaying = false;
    bool showKeyboard = true;
    bool showFrequencyScale = true;
    bool showIntensityScale = true;
    bool showSpectrum = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};

} // namespace vs
