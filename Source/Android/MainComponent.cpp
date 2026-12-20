#include "MainComponent.h"

#include "../Utf8Literal.h"

namespace vs
{

namespace
{
#if JUCE_ANDROID
juce::String extensionForMimeType (const juce::String& mime)
{
    static const char* const map[][2] =
    {
        { "audio/mpeg", ".mp3" }, { "audio/mp3", ".mp3" },
        { "audio/flac", ".flac" }, { "audio/x-flac", ".flac" },
        { "audio/wav", ".wav" }, { "audio/x-wav", ".wav" }, { "audio/wave", ".wav" },
        { "audio/ogg", ".ogg" }, { "application/ogg", ".ogg" }, { "audio/opus", ".opus" },
        { "audio/mp4", ".m4a" }, { "audio/m4a", ".m4a" }, { "audio/x-m4a", ".m4a" },
        { "audio/aac", ".aac" }, { "audio/aiff", ".aiff" }, { "audio/x-aiff", ".aiff" },
        { "audio/x-ms-wma", ".wma" }, { "video/mp4", ".mp4" }
    };

    for (auto& entry : map)
        if (mime.equalsIgnoreCase (entry[0]))
            return entry[1];

    return {};
}
#endif
}

MainComponent::MainComponent() : view (analysisEngine)
{
    /*  安卓版没有设置页：把内置默认（演唱档）交给引擎，之后不再变。 */
    analysisEngine.updateSettings (getAppSettings(), true);
    analysisEngine.stateChanged.addChangeListener (this);

    analysisEngine.fileLoadFailed = [this] (const juce::File&, juce::String message)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon, "打开失败"_u8, message);
        refreshStatus();
    };

    openButton.setButtonText ("打开文件"_u8);
    openButton.setColour (juce::TextButton::buttonColourId, juce::Colour::fromFloatRGBA (0.24f, 0.27f, 0.32f, 1.0f));
    openButton.setColour (juce::TextButton::textColourOffId, juce::Colours::white);
    openButton.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    openButton.onClick = [this] { openFile(); };

    statusLabel.setColour (juce::Label::textColourId, juce::Colours::white.withAlpha (0.9f));
    statusLabel.setFont (juce::Font (14.0f));
    statusLabel.setJustificationType (juce::Justification::centredRight);
    statusLabel.setInterceptsMouseClicks (false, false);

    addAndMakeVisible (openButton);
    addAndMakeVisible (view);
    addAndMakeVisible (statusLabel);

    setSize (640, 360);
    refreshStatus();
}

MainComponent::~MainComponent()
{
    analysisEngine.stateChanged.removeChangeListener (this);
    analysisEngine.fileLoadFailed = nullptr;
}

void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour::fromFloatRGBA (0.10f, 0.10f, 0.11f, 1.0f));
}

void MainComponent::resized()
{
    auto bounds = getLocalBounds();

   #if JUCE_ANDROID
    /*  顶栏和频谱图都让开系统栏/刘海：JUCE 在安卓上强制 edge-to-edge，不自己留边的话状态栏会压在
        "打开文件"按钮上，横屏时的导航键会盖住图的右边缘。safeAreaInsets 已经是逻辑像素。 */
    if (auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
    {
        const auto& safe = display->safeAreaInsets;
        bounds.removeFromTop (safe.getTop());
        bounds.removeFromLeft (safe.getLeft());
        bounds.removeFromRight (safe.getRight());
        bounds.removeFromBottom (safe.getBottom());
    }
   #endif

    auto top = bounds.removeFromTop (54);

    openButton.setBounds (top.removeFromLeft (136).reduced (10, 10));
    statusLabel.setBounds (top.reduced (8, 0));

    view.setBounds (bounds);
}

void MainComponent::changeListenerCallback (juce::ChangeBroadcaster*)
{
    refreshStatus();
    view.repaint();
}

void MainComponent::refreshStatus()
{
    juce::String text;

    if (! analysisEngine.hasFile())
    {
        text = "未打开文件"_u8;
    }
    else if (analysisEngine.isLoadingFile())
    {
        text = "分析中 "_u8 + juce::String (juce::roundToInt (analysisEngine.getLoadProgress() * 100.0)) + "%";
    }
    else
    {
        const auto pitch = analysisEngine.getPitchResult();
        const auto& scale = analysisEngine.getFrequencyScale();
        const auto concertA = scale.getSettings().concertPitchA;
        const auto notation = scale.getSettings().notation;

        if (pitch.valid)
            text = "音高: "_u8 + pitch.noteName (concertA, notation) + " " + pitch.centsText (concertA)
                 + "   " + juce::String (juce::roundToInt (pitch.frequencyHz)) + " Hz";
        else
            text = "音高: --"_u8;
    }

    statusLabel.setText (text, juce::dontSendNotification);
}

void MainComponent::openFile()
{
    chooser = std::make_unique<juce::FileChooser> ("打开音频文件"_u8, juce::File(), audioFileWildcard());

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
                          {
                              const auto& urls = fc.getURLResults();

                              if (urls.isEmpty())
                                  return;

                              openUrl (urls.getReference (0));
                          });
}

void MainComponent::openUrl (const juce::URL& url)
{
#if JUCE_ANDROID
    /*  SAF 给的是一根内容 URL（content://…），不是文件路径。引擎读的是 File，所以先拷到
        app 缓存里成一个真正的文件；扩展名必须留着——AudioFormatManager 是按扩展名挑格式的，
        有些提供者给的名字不带扩展名，那就按 MIME 类型补。 */
    auto doc = juce::AndroidDocument::fromDocument (url);

    if (! doc)
        return;

    const auto info = doc.getInfo();
    auto name = info.getName();
    auto extension = juce::File (name).getFileExtension().toLowerCase();

    if (extension.isEmpty())
        extension = extensionForMimeType (info.getType());

    if (extension.isEmpty())
        extension = ".bin";

    auto safeName = juce::File::createLegalFileName (name);

    if (safeName.isEmpty())
        safeName = "picked";

    if (juce::File (safeName).getFileExtension().isEmpty())
        safeName << extension;

    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("vs-open");
    dir.createDirectory();
    auto target = dir.getChildFile (safeName);
    target.deleteFile();

    auto in = doc.createInputStream();

    if (in == nullptr)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon, "打开失败"_u8,
                                                "读不到这个文件。"_u8);
        return;
    }

    {
        auto out = target.createOutputStream();

        if (out == nullptr)
        {
            juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon, "打开失败"_u8,
                                                    "写不出缓存文件。"_u8);
            return;
        }

        out->writeFromInputStream (*in, -1);
    }

    if (stagedFile != juce::File{} && stagedFile != target)
        stagedFile.deleteFile();

    loadStagedFile (target);
#else
    loadStagedFile (url.getLocalFile());
#endif
}

void MainComponent::loadStagedFile (const juce::File& file)
{
    juce::String error;

    if (! analysisEngine.loadFile (file, error))
    {
        juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon, "打开失败"_u8, error);
        return;
    }

    stagedFile = file;
    refreshStatus();
}

} // namespace vs
