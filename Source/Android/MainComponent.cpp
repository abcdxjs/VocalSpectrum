#include "MainComponent.h"

#include "../Language.h"
#include "../Utf8Literal.h"

namespace vs
{

namespace
{
#if JUCE_ANDROID
/*  JUCE 的 MIME 表里没有 m4a/aac/ogg/opus 等扩展名，FileChooser 在安卓上只拿得到它转出来的
    MIME 列表，结果系统选择器把这些文件显示成灰色不可选。把缺失的补注册进来。 */
void registerAndroidMimeTypes()
{
    static const char* const entries[][2] =
    {
        { "m4a", "audio/mp4" }, { "m4a", "audio/x-m4a" }, { "m4a", "audio/m4a" },
        { "aac", "audio/aac" }, { "aac", "audio/x-aac" }, { "aac", "audio/aac-adts" },
        { "ogg", "audio/ogg" },
        { "opus", "audio/opus" }, { "opus", "audio/ogg" },
        { "ape", "audio/ape" }, { "ape", "audio/x-ape" },
        /*  Android 系统 MIME 表不认 .ape，文件提供者把它报成 octet-stream；不把这条放进
            过滤列表，DocumentsUI 会把 .ape 置灰不可选。选中后 openUrl 还会按扩展名再校验一次。 */
        { "ape", "application/octet-stream" }
    };

    for (const auto& entry : entries)
        juce::FileChooser::registerCustomMimeTypeForFileExtension (entry[1], entry[0]);
}

/*  name 可能来自 provider，只当文件名用，绝不能拿去构造 File（相对路径会触发 JUCE 断言）。 */
juce::String extensionFromFileName (const juce::String& name)
{
    const auto dot = name.lastIndexOfChar ('.');

    if (dot <= 0)
        return {};

    return name.substring (dot).toLowerCase();
}

bool isSupportedAudioExtension (const juce::String& extension)
{
    static const char* const supported[] =
    {
        ".wav", ".aif", ".aiff", ".flac", ".mp3", ".ogg", ".opus", ".m4a", ".aac", ".ape"
    };

    for (auto* candidate : supported)
        if (extension.equalsIgnoreCase (candidate))
            return true;

    return false;
}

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

juce::String formatClock (double seconds)
{
    const auto total = juce::jmax (0, static_cast<int> (seconds));
    return juce::String::formatted ("%d:%02d", total / 60, total % 60);
}

/*  把已经写好的临时音频拷到系统保存对话框选中的位置。SAF 的 CREATE_DOCUMENT 返回的是
    文档 URI，用 AndroidDocument 的 OutputStream 写进去；file:// 则直接拷文件。 */
bool writeAudioFileToUrl (const juce::File& source, const juce::URL& targetUrl, juce::String& error)
{
    auto in = source.createInputStream();

    if (in == nullptr)
    {
        error = "读不到刚写好的录音文件。"_u8;
        return false;
    }

    if (targetUrl.getScheme() == "file")
    {
        auto dest = targetUrl.getLocalFile();
        dest.deleteFile();
        auto out = dest.createOutputStream();

        if (out == nullptr || out->writeFromInputStream (*in, -1) <= 0)
        {
            error = "写不出这个文件。"_u8;
            return false;
        }

        return true;
    }

    auto doc = juce::AndroidDocument::fromDocument (targetUrl);

    if (! doc)
    {
        error = "这个位置写不了文件，请换一个保存位置。"_u8;
        return false;
    }

    auto out = doc.createOutputStream();

    if (out == nullptr)
    {
        error = "这个位置写不了文件，请换一个保存位置。"_u8;
        return false;
    }

    if (out->writeFromInputStream (*in, -1) <= 0)
    {
        error = "写到一半失败了。"_u8;
        return false;
    }

    return true;
}

/*  JUCE 9 没有 BMP 写入器，和桌面版 ExportWindow 一样手写 24 位未压缩 BMP。 */
bool writeBitmapImage (const juce::Image& source, juce::OutputStream& out)
{
    const auto width = source.getWidth(), height = source.getHeight();

    if (width <= 0 || height <= 0)
        return false;

    const int rowBytes = width * 3, padding = (4 - (rowBytes % 4)) % 4, pitch = rowBytes + padding;
    const juce::int64 pixelBytes = static_cast<juce::int64> (pitch) * height;

    auto put16 = [] (juce::uint8* at, int v)
    {
        at[0] = static_cast<juce::uint8> (v);
        at[1] = static_cast<juce::uint8> (v >> 8);
    };

    auto put32 = [] (juce::uint8* at, juce::int64 v)
    {
        at[0] = static_cast<juce::uint8> (v);
        at[1] = static_cast<juce::uint8> (v >> 8);
        at[2] = static_cast<juce::uint8> (v >> 16);
        at[3] = static_cast<juce::uint8> (v >> 24);
    };

    juce::uint8 header[54] = {};
    header[0] = 'B'; header[1] = 'M';
    put32 (header + 2,  54 + pixelBytes);
    put32 (header + 10, 54);
    put32 (header + 14, 40);
    put32 (header + 18, width);
    put32 (header + 22, height);
    put16 (header + 26, 1);
    put16 (header + 28, 24);
    put32 (header + 34, pixelBytes);

    if (! out.write (header, sizeof (header)))
        return false;

    juce::HeapBlock<juce::uint8> row;
    row.malloc (static_cast<size_t> (pitch));

    for (int y = height - 1; y >= 0; --y)
    {
        for (int x = 0; x < width; ++x)
        {
            const juce::Colour c (source.getPixelAt (x, y));
            row[x * 3 + 0] = static_cast<juce::uint8> (c.getBlue());
            row[x * 3 + 1] = static_cast<juce::uint8> (c.getGreen());
            row[x * 3 + 2] = static_cast<juce::uint8> (c.getRed());
        }

        if (! out.write (row.get(), pitch))
            return false;
    }

    out.flush();
    return true;
}

bool writeImageFile (const juce::Image& image, const juce::File& file, int format)
{
    auto out = (! file.existsAsFile() || file.deleteFile()) ? file.createOutputStream() : nullptr;

    if (out == nullptr)
        return false;

    if (format == ExportPanel::bmp)
        return writeBitmapImage (image, *out);

    if (format == ExportPanel::webp)
    {
        juce::WebPImageFormat webp;
        webp.setLossless (true);
        return webp.writeImageToStream (image, *out);
    }

    if (format == ExportPanel::jpg)
    {
        juce::JPEGImageFormat jpeg;
        jpeg.setQuality (0.92f);
        return jpeg.writeImageToStream (image, *out);
    }

    juce::PNGImageFormat png;
    return png.writeImageToStream (image, *out);
}
#endif

/*  文件标签名最多显示前 5 个中文或 10 个英文宽度：全角字符按 2 个宽度单位、半角按 1 个，
    合计不超过 10。 */
juce::String shortenTabName (const juce::String& name)
{
    juce::String shown;
    int width = 0;

    for (int i = 0; i < name.length(); ++i)
    {
        const auto c = name[i];
        const int units = c >= 0x2E80 ? 2 : 1;

        if (width + units > 10)
            break;

        width += units;
        shown += juce::String::charToString (c);
    }

    return shown;
}
}

void AndroidFileTabStrip::setTabs (const juce::StringArray& names, int activeIndex)
{
    labels = names;
    active = activeIndex;
    repaint();
}

void AndroidFileTabStrip::paint (juce::Graphics& g)
{
    if (labels.isEmpty())
        return;

    const auto area = getLocalBounds().toFloat();
    const auto count = labels.size();
    const auto slotWidth = juce::jmin (80.0f, area.getWidth() / static_cast<float> (count));

    for (int i = 0; i < count; ++i)
    {
        const auto tab = juce::Rectangle<float> (area.getX() + static_cast<float> (i) * slotWidth,
                                                  area.getY(), slotWidth - 2.0f, area.getHeight())
                             .reduced (0.5f);

        const bool isActive = i == active;

        g.setColour (isActive ? juce::Colour (62, 69, 80) : juce::Colour (38, 40, 46));
        g.fillRoundedRectangle (tab, 3.0f);
        g.setColour (isActive ? juce::Colour (130, 150, 180) : juce::Colour (78, 80, 86));
        g.drawRoundedRectangle (tab.reduced (0.5f), 3.0f, 1.0f);

        g.setColour (isActive ? juce::Colours::white : juce::Colours::white.withAlpha (0.8f));
        g.setFont (juce::Font (11.0f));
        g.drawFittedText (labels[i], tab.reduced (3.0f, 0.0f).toNearestInt(),
                          juce::Justification::centred, 1);
    }
}

void AndroidFileTabStrip::mouseDown (const juce::MouseEvent& e)
{
    if (labels.isEmpty())
        return;

    const auto count = labels.size();
    const auto slotWidth = juce::jmin (80.0f, static_cast<float> (getWidth()) / static_cast<float> (count));
    const auto index = static_cast<int> (e.x / slotWidth);

    if (index >= 0 && index < count && onSelect != nullptr)
        onSelect (index);
}

MainComponent::MainComponent()
    : keyboard (analysisEngine),
      view (analysisEngine),
      spectrumView (analysisEngine),
      startButton (TransportButton::Glyph::skipToStart, "回到开头"_u8),
      playButton (TransportButton::Glyph::play, "播放 / 暂停"_u8),
      stopButton (TransportButton::Glyph::stop, "停止"_u8),
      recordButton (TransportButton::Glyph::record, "录音"_u8),
      endButton (TransportButton::Glyph::skipToEnd, "跳到结尾"_u8),
      loopButton (TransportButton::Glyph::loop, "循环回放"_u8)
{
   #if JUCE_ANDROID
    registerAndroidMimeTypes();

    /*  先只开输出设备（0 路输入）：安卓上开麦克风要运行时权限，录音前拿到权限再重开输入。 */
    analysisEngine.initialiseDevices (0, 2);
   #endif

    /*  安卓版没有设置页：把内置默认（演唱档）交给引擎，之后不再变。 */
    analysisEngine.updateSettings (getAppSettings(), true);
    analysisEngine.stateChanged.addChangeListener (this);

    analysisEngine.fileLoadFailed = [this] (const juce::File&, juce::String message)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon, "打开失败"_u8, message);
        refreshStatus();
    };

    /*  输入音源只在启动时枚举一次，放在播放按钮右边，和 Windows 工具栏的输入设备下拉框对应。 */
    inputDeviceBox.setLookAndFeel (&buttonLookAndFeel);
    inputDeviceBox.setColour (juce::ComboBox::backgroundColourId, juce::Colour::fromFloatRGBA (0.18f, 0.19f, 0.22f, 1.0f));
    inputDeviceBox.setColour (juce::ComboBox::textColourId, juce::Colours::white.withAlpha (0.9f));
    inputDeviceBox.setColour (juce::ComboBox::outlineColourId, juce::Colour::fromFloatRGBA (0.30f, 0.32f, 0.36f, 1.0f));
    inputDeviceBox.setColour (juce::ComboBox::arrowColourId, juce::Colours::white.withAlpha (0.7f));
    inputDeviceBox.onChange = [this]
    {
        const auto index = inputDeviceBox.getSelectedId() - 1;

        if (index >= 0 && static_cast<size_t> (index) < inputDevices.size())
        {
            const auto device = inputDevices[static_cast<size_t> (index)];

            if (auto error = analysisEngine.setInputDevice (device.typeName, device.deviceName);
                error.isNotEmpty())
            {
                refreshInputSelection();
                juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon,
                                                        "输入设备"_u8, error);
            }
        }
    };
    populateInputDevices();

    fileButton.setLookAndFeel (&buttonLookAndFeel);
    fileButton.setButtonText ("文件"_u8);
    fileButton.setColour (juce::TextButton::buttonColourId, juce::Colour::fromFloatRGBA (0.24f, 0.27f, 0.32f, 1.0f));
    fileButton.setColour (juce::TextButton::textColourOffId, juce::Colours::white);
    fileButton.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    fileButton.onClick = [this] { showFileMenu(); };

    viewButton.setLookAndFeel (&buttonLookAndFeel);
    viewButton.setButtonText ("界面"_u8);
    viewButton.setColour (juce::TextButton::buttonColourId, juce::Colour::fromFloatRGBA (0.24f, 0.27f, 0.32f, 1.0f));
    viewButton.setColour (juce::TextButton::textColourOffId, juce::Colours::white);
    viewButton.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    viewButton.onClick = [this] { showViewMenu(); };

    settingsButton.setLookAndFeel (&buttonLookAndFeel);
    settingsButton.setButtonText ("设置"_u8);
    settingsButton.setColour (juce::TextButton::buttonColourId, juce::Colour::fromFloatRGBA (0.24f, 0.27f, 0.32f, 1.0f));
    settingsButton.setColour (juce::TextButton::textColourOffId, juce::Colours::white);
    settingsButton.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    settingsButton.onClick = [this] { showSettings(); };

    exportButton.setLookAndFeel (&buttonLookAndFeel);
    exportButton.setButtonText ("导出截图"_u8);
    exportButton.setColour (juce::TextButton::buttonColourId, juce::Colour::fromFloatRGBA (0.24f, 0.27f, 0.32f, 1.0f));
    exportButton.setColour (juce::TextButton::textColourOffId, juce::Colours::white);
    exportButton.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    exportButton.onClick = [this] { showExport(); };

    aboutButton.setLookAndFeel (&buttonLookAndFeel);
    aboutButton.setButtonText ("关于"_u8);
    aboutButton.setColour (juce::TextButton::buttonColourId, juce::Colour::fromFloatRGBA (0.24f, 0.27f, 0.32f, 1.0f));
    aboutButton.setColour (juce::TextButton::textColourOffId, juce::Colours::white);
    aboutButton.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    aboutButton.onClick = [this] { showAbout(); };

    spectrumView.setHorizontal (getAppSettings().spectrumHorizontal);

    spectrumView.dbTopChanged = [this] (float newDbTop)
    {
        auto& app = getAppSettings();
        app.colorMap.brightnessDb = juce::jlimit (-40.0, 0.0, static_cast<double> (newDbTop));
        analysisEngine.updateSettings (app, false);
        view.refreshColours();
        spectrumView.repaint();
    };

    statusLabel.setColour (juce::Label::textColourId, juce::Colours::white.withAlpha (0.9f));
    statusLabel.setFont (juce::Font (12.0f));
    statusLabel.setJustificationType (juce::Justification::centredRight);
    statusLabel.setInterceptsMouseClicks (false, false);
    tabStrip.onSelect = [this] (int index) { activateTab (index); };
    exportTintOverlay.setInterceptsMouseClicks (false, false);

    for (auto* b : { &startButton, &playButton, &stopButton, &recordButton, &endButton, &loopButton })
        addAndMakeVisible (*b);

    loopButton.setClickingTogglesState (true);
    const auto loopOn = getSetting ("transport.loopPlayback", "0") == "1";
    loopButton.setToggleState (loopOn, juce::dontSendNotification);
    loopButton.setLit (loopOn);
    analysisEngine.setLoopPlayback (loopOn);

    startButton.onClick = [this]
    {
        analysisEngine.seekTo (0.0);
        view.followCursor();
    };

    playButton.onClick = [this] { analysisEngine.togglePlayback(); };

    stopButton.onClick = [this]
    {
        analysisEngine.stopPlayback();
        analysisEngine.stopLive();
    };

    recordButton.onClick = [this] { toggleRecord(); };

    endButton.onClick = [this]
    {
        analysisEngine.seekTo (analysisEngine.getDurationSeconds());
        view.followCursor();
    };

    loopButton.onClick = [this]
    {
        const auto on = loopButton.getToggleState();
        loopButton.setLit (on);
        analysisEngine.setLoopPlayback (on);
        setSetting ("transport.loopPlayback", on ? "1" : "0");
    };

    addAndMakeVisible (fileButton);
    addAndMakeVisible (viewButton);
    addAndMakeVisible (settingsButton);
    addAndMakeVisible (inputDeviceBox);
    addAndMakeVisible (exportButton);
    addAndMakeVisible (aboutButton);
    addAndMakeVisible (keyboard);
    addAndMakeVisible (view);
    addAndMakeVisible (spectrumView);
    addAndMakeVisible (statusLabel);
    addChildComponent (tabStrip);
    addChildComponent (exportTintOverlay);
    addChildComponent (loadingOverlay);

    showKeyboard = getAppSettings().showKeys;
    showFrequencyScale = getAppSettings().showFrequencyScale;
    showIntensityScale = getAppSettings().showIntensityScale;
    showSpectrum = getAppSettings().showSpectrum;
    applyViewVisibility();
    refreshTabs();

    setSize (640, 360);
    refreshStatus();
    refreshTransport();
    startTimerHz (30);
}

MainComponent::~MainComponent()
{
    stopTimer();
    analysisEngine.stateChanged.removeChangeListener (this);
    analysisEngine.fileLoadFailed = nullptr;
    fileButton.setLookAndFeel (nullptr);
    viewButton.setLookAndFeel (nullptr);
    settingsButton.setLookAndFeel (nullptr);
    inputDeviceBox.setLookAndFeel (nullptr);
    exportButton.setLookAndFeel (nullptr);
    aboutButton.setLookAndFeel (nullptr);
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

    safeContentBounds = bounds;

    auto top = bounds.removeFromTop (topBarHeight);

    fileButton.setBounds (top.removeFromLeft (56).reduced (5, 6));
    top.removeFromLeft (2);
    viewButton.setBounds (top.removeFromLeft (56).reduced (5, 6));
    top.removeFromLeft (2);
    settingsButton.setBounds (top.removeFromLeft (56).reduced (5, 6));
    top.removeFromLeft (2);

    for (auto* b : { &startButton, &playButton, &stopButton, &recordButton, &endButton, &loopButton })
        b->setBounds (top.removeFromLeft (25).reduced (1, 6));

    top.removeFromLeft (4);
    inputDeviceBox.setBounds (top.removeFromLeft (92).reduced (0, 6));

    aboutButton.setBounds (top.removeFromRight (46).reduced (4, 6));
    top.removeFromRight (2);
    exportButton.setBounds (top.removeFromRight (106).reduced (4, 6));
    statusLabel.setBounds (top.reduced (5, 0));
    tabStrip.setBounds (top.reduced (2, 5));

    auto spectrumWidth = 0;

    if (showSpectrum)
    {
        const auto percent = getAppSettings().spectrumPanePercent / 100.0;
        const auto reservedLeft = showKeyboard ? 260 : 140;
        spectrumWidth = juce::roundToInt (static_cast<float> (bounds.getWidth()) * static_cast<float> (percent));
        spectrumWidth = juce::jlimit (140, juce::jmax (140, bounds.getWidth() - reservedLeft), spectrumWidth);
        spectrumView.setBounds (bounds.removeFromRight (spectrumWidth));
    }
    else
    {
        spectrumView.setBounds (juce::Rectangle<int>());
    }

    keyboard.setBounds (showKeyboard ? bounds.removeFromLeft (KeyboardView::stripWidth)
                                     : juce::Rectangle<int>());
    view.setBounds (bounds);

    loadingOverlay.setBounds (getLocalBounds());
    exportTintOverlay.setBounds (getLocalBounds());
    applyExportTint();

    if (settingsPanel != nullptr)
        settingsPanel->setBounds (safeContentBounds);

    if (exportPanel != nullptr)
        exportPanel->setBounds (safeContentBounds);

    if (aboutPanel != nullptr)
        aboutPanel->setBounds (safeContentBounds);
}

void MainComponent::changeListenerCallback (juce::ChangeBroadcaster*)
{
    refreshTransport();
    refreshStatus();
    view.repaint();
    spectrumView.repaint();
}

void MainComponent::timerCallback()
{
    const auto wasPlaying = analysisEngine.isTransportPlaying();

    if (wasPlaying || analysisEngine.isLoopPlayback())
        analysisEngine.followPlayhead();

    const auto playing = analysisEngine.isTransportPlaying();

    if (playing != lastTransportPlaying)
    {
        lastTransportPlaying = playing;
        refreshTransport();
        refreshStatus();
    }

    if (analysisEngine.isLive())
        refreshStatus();

    if (analysisEngine.isLoadingFile())
    {
        loadingOverlay.setProgress (analysisEngine.getLoadProgress());

        if (! loadingOverlay.isVisible())
        {
            loadingOverlay.setVisible (true);
            loadingOverlay.toFront (true);
        }

        refreshStatus();
    }
    else if (loadingOverlay.isVisible())
    {
        loadingOverlay.setVisible (false);
    }
}

void MainComponent::refreshTransport()
{
    const auto playing = analysisEngine.isTransportPlaying();
    const auto live = analysisEngine.isLive();
    const auto loading = analysisEngine.isLoadingFile();

    lastTransportPlaying = playing;
    playButton.setGlyph (playing ? TransportButton::Glyph::pause : TransportButton::Glyph::play);

    const auto transportReady = (analysisEngine.hasFile() || analysisEngine.hasRecordingAudio()) && ! loading && ! live;

    for (auto* b : { &startButton, &playButton, &endButton })
        b->setEnabled (transportReady);

    stopButton.setEnabled (transportReady || live);

    /*  默认没有可写文档时录音键无效，只有新建录音（或已经进入录音）之后才打开。 */
    const auto canRecord = analysisEngine.canStartLive() || live;
    recordButton.setEnabled (canRecord);
    recordButton.setLit (live);
}

int MainComponent::findRecordingTab() const
{
    for (int i = 0; i < static_cast<int> (openTabs.size()); ++i)
        if (openTabs[static_cast<size_t> (i)].recording)
            return i;

    return -1;
}

void MainComponent::removeTabAt (int index)
{
    if (index < 0 || index >= static_cast<int> (openTabs.size()))
        return;

    const auto tab = openTabs[static_cast<size_t> (index)];

    if (tab.ownedFile && tab.file.existsAsFile())
        tab.file.deleteFile();

    openTabs.erase (openTabs.begin() + index);

    if (activeTab == index)
        activeTab = -1;
    else if (activeTab > index)
        --activeTab;
}

void MainComponent::refreshTabs()
{
    juce::StringArray labels;

    for (const auto& tab : openTabs)
        labels.add (shortenTabName (tab.displayName));

    tabStrip.setTabs (labels, activeTab);
    const auto hasTabs = ! openTabs.empty();
    tabStrip.setVisible (hasTabs);
    statusLabel.setVisible (! hasTabs);
    tabStrip.repaint();
}

void MainComponent::markRecordingTabSaved (const juce::File& stagedCopy, const juce::String& displayName)
{
    int index = activeTab;

    if (index < 0 || index >= static_cast<int> (openTabs.size())
        || (! openTabs[static_cast<size_t> (index)].recording
            && findRecordingTab() >= 0))
        index = findRecordingTab();

    if (index < 0)
        return;

    auto& tab = openTabs[static_cast<size_t> (index)];

    if (tab.ownedFile && tab.file != stagedCopy && tab.file.existsAsFile())
        tab.file.deleteFile();

    tab.file = stagedCopy;
    tab.ownedFile = true;

    if (displayName.isNotEmpty())
        tab.displayName = displayName;

    refreshTabs();
    refreshStatus();
    refreshTransport();
}

void MainComponent::loadTab (int index)
{
    if (index < 0 || index >= static_cast<int> (openTabs.size()))
        return;

    auto& tab = openTabs[static_cast<size_t> (index)];

    if (tab.recording)
    {
        if (analysisEngine.hasStashedRecording())
            analysisEngine.restoreStashedRecording();

        activeTab = index;
        view.resetForNewDocument();
        refreshTabs();
        refreshStatus();
        refreshTransport();
        view.repaint();
        spectrumView.repaint();
        return;
    }

    if (! tab.file.existsAsFile())
    {
        juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon, "打开失败"_u8,
                                                "找不到这个文件：\n"_u8 + tab.file.getFullPathName());
        return;
    }

    analysisEngine.stopPlayback();

    juce::String error;

    if (! analysisEngine.loadFile (tab.file, error))
    {
        juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon, "打开失败"_u8, error);
        return;
    }

    activeTab = index;
    view.resetForNewDocument();
    refreshTabs();
    refreshStatus();
    refreshTransport();
    view.repaint();
    spectrumView.repaint();
}

void MainComponent::activateTab (int index)
{
    if (index < 0 || index >= static_cast<int> (openTabs.size()) || index == activeTab)
        return;

    if (openTabs[static_cast<size_t> (index)].recording)
    {
        loadTab (index);
        return;
    }

    /*  Switching to a file keeps the recording tab alive: tuck its take into memory so clicking
        the recording tab brings it back untouched instead of asking to save or discard it. */
    if (analysisEngine.hasRecordingSession())
        analysisEngine.stashRecordingSession();

    activeTab = -1;
    loadTab (index);
}

void MainComponent::openStagedFile (const juce::File& file, const juce::String& displayName, bool ownedCopy)
{
    if (openTabs.size() >= 3)
    {
        if (ownedCopy)
            file.deleteFile();

        juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon, "打开文件"_u8,
                                                "最多同时打开 3 个文件，请先关闭一个。"_u8);
        refreshTabs();
        refreshStatus();
        refreshTransport();
        return;
    }

    if (analysisEngine.hasRecordingSession())
        analysisEngine.stashRecordingSession();

    analysisEngine.stopPlayback();

    juce::String error;

    if (! analysisEngine.loadFile (file, error))
    {
        if (ownedCopy)
            file.deleteFile();

        juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon, "打开失败"_u8, error);
        refreshTabs();
        refreshStatus();
        refreshTransport();
        return;
    }

    openTabs.push_back ({ displayName.isNotEmpty() ? displayName : file.getFileName(),
                          file, ownedCopy, false });
    activeTab = static_cast<int> (openTabs.size()) - 1;
    view.resetForNewDocument();
    refreshTabs();
    refreshStatus();
    refreshTransport();
    view.repaint();
    spectrumView.repaint();
}

void MainComponent::refreshStatus()
{
    juce::String text;

    if (analysisEngine.isLive())
    {
        text = "录音中 "_u8 + formatClock (analysisEngine.getRecordingSeconds());
    }
    else if (analysisEngine.isLoadingFile())
    {
        text = "分析中 "_u8 + juce::String (juce::roundToInt (analysisEngine.getLoadProgress() * 100.0)) + "%";
    }
    else if (! analysisEngine.hasFile() && ! analysisEngine.hasRecordingSession())
    {
        text = "未打开文件"_u8;
    }
    else if (! analysisEngine.hasFile() && ! analysisEngine.hasRecordingAudio())
    {
        text = "新建录音"_u8;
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

void MainComponent::applyViewVisibility()
{
    keyboard.setVisible (showKeyboard);
    spectrumView.setVisible (showSpectrum);
    view.setShowFrequencyScale (showFrequencyScale);
    spectrumView.setShowIntensityScale (showIntensityScale);
    resized();
}

void MainComponent::setShowKeyboard (bool show)
{
    showKeyboard = show;
    getAppSettings().showKeys = show;
    saveViewToggles (showKeyboard, showFrequencyScale, showIntensityScale, showSpectrum);
    applyViewVisibility();
}

void MainComponent::setShowFrequencyScale (bool show)
{
    showFrequencyScale = show;
    getAppSettings().showFrequencyScale = show;
    saveViewToggles (showKeyboard, showFrequencyScale, showIntensityScale, showSpectrum);
    applyViewVisibility();
}

void MainComponent::setShowIntensityScale (bool show)
{
    showIntensityScale = show;
    getAppSettings().showIntensityScale = show;
    saveViewToggles (showKeyboard, showFrequencyScale, showIntensityScale, showSpectrum);
    applyViewVisibility();
}

void MainComponent::setShowSpectrum (bool show)
{
    showSpectrum = show;
    getAppSettings().showSpectrum = show;
    saveViewToggles (showKeyboard, showFrequencyScale, showIntensityScale, showSpectrum);
    applyViewVisibility();
}

void MainComponent::showViewMenu()
{
    juce::PopupMenu menu;
    menu.addItem (1, "钢琴键盘"_u8, true, showKeyboard);
    menu.addItem (2, "频率刻度"_u8, true, showFrequencyScale);
    menu.addItem (3, "瞬时频谱面板"_u8, true, showSpectrum);
    menu.addItem (4, "音量状态栏"_u8, showSpectrum, showIntensityScale);
    menu.addSeparator();
    menu.addItem (5, "适应整个文件"_u8, analysisEngine.hasFile());
    menu.addItem (6, "放大时间轴"_u8);
    menu.addItem (7, "缩小时间轴"_u8);

    juce::Component::SafePointer<MainComponent> safe (this);

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&viewButton),
                        [safe] (int result)
                        {
                            if (safe == nullptr)
                                return;

                            if (result == 1)
                                safe->setShowKeyboard (! safe->showKeyboard);
                            else if (result == 2)
                                safe->setShowFrequencyScale (! safe->showFrequencyScale);
                            else if (result == 3)
                                safe->setShowSpectrum (! safe->showSpectrum);
                            else if (result == 4)
                                safe->setShowIntensityScale (! safe->showIntensityScale);
                            else if (result == 5)
                            {
                                const auto duration = safe->analysisEngine.getDurationSeconds();

                                if (duration > 0.0)
                                    safe->view.setVisibleSeconds (duration);
                            }
                            else if (result == 6)
                                safe->view.setVisibleSeconds (safe->view.getVisibleSeconds() * 0.7);
                            else if (result == 7)
                                safe->view.setVisibleSeconds (safe->view.getVisibleSeconds() * 1.4);
                        });
}

void MainComponent::showAbout()
{
    const auto version = juce::JUCEApplication::getInstance() != nullptr
                           ? juce::JUCEApplication::getInstance()->getApplicationVersion()
                           : juce::String ("1.0.0");

    if (aboutPanel == nullptr)
    {
        aboutPanel = std::make_unique<AboutPanel> (version);
        addChildComponent (*aboutPanel);
    }

    aboutPanel->setBounds (safeContentBounds);
    aboutPanel->setVisible (true);
    aboutPanel->toFront (true);
}

void MainComponent::showFileMenu()
{
    juce::PopupMenu menu;
    menu.addItem (1, "打开文件"_u8);
    menu.addItem (2, "新建录音"_u8);
    menu.addItem (3, "保存文件"_u8, analysisEngine.hasRecordingAudio());
    menu.addItem (4, "关闭文件"_u8, analysisEngine.hasFile() || analysisEngine.hasRecordingSession());

    juce::Component::SafePointer<MainComponent> safe (this);

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&fileButton),
                        [safe] (int result)
                        {
                            if (safe == nullptr || result == 0)
                                return;

                            if (result == 1)
                                safe->openFile();
                            else if (result == 2)
                                safe->startNewRecording();
                            else if (result == 3)
                                safe->saveRecording();
                            else if (result == 4)
                                safe->closeDocument();
                        });
}

void MainComponent::showSettings()
{
    if (settingsPanel == nullptr)
    {
        settingsPanel = std::make_unique<SettingsPanel>();

        settingsPanel->onApply = [this] (const FrequencyScaleSettings& scale, int panePercent,
                                         int dbRangeDb, bool horizontal, bool pitchVisible,
                                         juce::Colour pitchColour, const juce::String& language)
        {
            auto& app = getAppSettings();
            const auto rangeChanged = app.frequencyScale.lowFrequencyHz != scale.lowFrequencyHz
                                   || app.frequencyScale.highFrequencyHz != scale.highFrequencyHz
                                   || app.frequencyScale.notation != scale.notation;

            app.frequencyScale = scale;
            app.spectrumPanePercent = panePercent;
            app.colorMap.contrastDb = dbRangeDb;
            app.spectrumHorizontal = horizontal;
            app.colorMap.pitchLineVisible = pitchVisible;
            app.colorMap.pitchLineColour = pitchColour;

            saveFrequencyScaleSettings (scale);
            saveSpectrumPanePercent (panePercent);
            saveSpectrumHorizontal (horizontal);
            savePitchLineSettings (pitchVisible, pitchColour);

            const auto previousLanguage = getSetting ("language", currentLanguage());

            if (language != previousLanguage)
                setSetting ("language", language);

            analysisEngine.updateSettings (app, rangeChanged);
            spectrumView.setHorizontal (horizontal);
            view.refreshColours();
            spectrumView.repaint();
            resized();
        };

        addChildComponent (*settingsPanel);
    }

    settingsPanel->refreshFromSettings();
    settingsPanel->setBounds (safeContentBounds);
    settingsPanel->setVisible (true);
    settingsPanel->toFront (true);
}

void MainComponent::populateInputDevices()
{
    inputDevices = analysisEngine.getInputDevices();
    inputDeviceBox.clear (juce::dontSendNotification);

    for (size_t i = 0; i < inputDevices.size(); ++i)
        inputDeviceBox.addItem (inputDevices[i].deviceName, static_cast<int> (i) + 1);

    refreshInputSelection();
}

void MainComponent::refreshInputSelection()
{
    const auto current = analysisEngine.getCurrentInputDevice();
    inputDeviceBox.setSelectedId (0, juce::dontSendNotification);

    for (size_t i = 0; i < inputDevices.size(); ++i)
    {
        if (inputDevices[i].deviceName == current.deviceName
            && (current.typeName.isEmpty() || inputDevices[i].typeName == current.typeName))
        {
            inputDeviceBox.setSelectedId (static_cast<int> (i) + 1, juce::dontSendNotification);
            break;
        }
    }

    if (inputDeviceBox.getSelectedId() == 0 && inputDeviceBox.getNumItems() > 0)
        inputDeviceBox.setSelectedId (1, juce::dontSendNotification);
}

void MainComponent::setExportHighlight (const juce::SparseSet<int>& views, bool tinted)
{
    tintedViews = views;
    tintActive = tinted;
    applyExportTint();
}

void MainComponent::applyExportTint()
{
    std::vector<juce::Rectangle<int>> panes;

    if (tintActive)
    {
        if (tintedViews.contains (ExportPanel::keyboard) && keyboard.isVisible() && keyboard.getWidth() > 0)
            panes.push_back (keyboard.getBounds());
        if (tintedViews.contains (ExportPanel::longTerm) && view.isVisible() && view.getWidth() > 0)
            panes.push_back (view.getBounds());
        if (tintedViews.contains (ExportPanel::shortTerm) && spectrumView.isVisible() && spectrumView.getWidth() > 0)
            panes.push_back (spectrumView.getBounds());
    }

    exportTintOverlay.panes = std::move (panes);
    exportTintOverlay.setVisible (! exportTintOverlay.panes.empty());
    exportTintOverlay.repaint();
}

void MainComponent::ExportTint::paint (juce::Graphics& g)
{
    g.setColour (juce::Colour::fromFloatRGBA (0.20f, 0.45f, 1.0f, 0.30f));

    for (auto& pane : panes)
        g.fillRect (pane);
}

void MainComponent::showExport()
{
    if (exportPanel == nullptr)
    {
        exportPanel = std::make_unique<ExportPanel>();

        exportPanel->onExport = [this] (juce::SparseSet<int> views, bool wholeWindow, int format,
                                        const juce::String& stem)
        {
            exportScreenshot (views, wholeWindow, format, stem);
        };

        exportPanel->onSelectionChanged = [this] (const juce::SparseSet<int>& views, bool tinted)
        {
            setExportHighlight (views, tinted);
        };

        addChildComponent (*exportPanel);
    }

    const auto file = analysisEngine.getCurrentFile();
    const auto base = file.existsAsFile() ? file.getFileNameWithoutExtension()
                                          : juce::String ("录音"_u8);
    const auto suggestedStem = base + "_" + ExportPanel::cursorStamp (analysisEngine.getPositionSeconds());

    exportPanel->refreshFromSettings (suggestedStem, showKeyboard, showSpectrum);
    exportPanel->setBounds (safeContentBounds);
    exportPanel->setVisible (true);
    exportPanel->toFront (true);
}

void MainComponent::exportScreenshot (const juce::SparseSet<int>& views, bool wholeWindow, int format,
                                      const juce::String& stem)
{
    struct Shot
    {
        juce::Image image;
        juce::Rectangle<int> bounds;
    };

    std::vector<Shot> shots;
    const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
    const auto scale = juce::jmax (1.0f, display != nullptr
                                            ? static_cast<float> (display->scale)
                                            : getApproximateScaleFactorForComponent (this));

    auto scaledBounds = [scale] (juce::Rectangle<int> r)
    {
        return juce::Rectangle<int> (juce::roundToInt (r.getX() * scale),
                                     juce::roundToInt (r.getY() * scale),
                                     juce::roundToInt (r.getWidth() * scale),
                                     juce::roundToInt (r.getHeight() * scale));
    };

    auto grab = [&shots, &views, scale] (int view, juce::Component& pane)
    {
        if (! views.contains (view) || ! pane.isVisible() || pane.getWidth() <= 1 || pane.getHeight() <= 1)
            return;

        auto snapshot = pane.createComponentSnapshot (pane.getLocalBounds(), true, scale);

        if (snapshot.isValid())
            shots.push_back ({ std::move (snapshot), pane.getBounds() });
    };

    if (wholeWindow)
    {
        auto shot = createComponentSnapshot (getLocalBounds(), true, scale);

        if (shot.isValid())
            shots.push_back ({ std::move (shot), getLocalBounds() });
    }
    else
    {
        grab (ExportPanel::keyboard, keyboard);
        grab (ExportPanel::longTerm, view);
        grab (ExportPanel::shortTerm, spectrumView);
    }

    if (shots.empty())
    {
        juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::InfoIcon, "导出频谱图"_u8,
                                                wholeWindow ? "窗口当前没有可抓取的内容。"_u8
                                                            : "勾选的视图当前没有显示在窗口里。"_u8);
        return;
    }

    auto box = shots.front().bounds;

    for (auto& shot : shots)
        box = box.getUnion (shot.bounds);

    const auto outBox = scaledBounds (box);
    juce::Image canvas (juce::Image::ARGB, outBox.getWidth(), outBox.getHeight(), true);

    {
        juce::Graphics g (canvas);
        g.fillAll (juce::Colour (8, 8, 10));

        for (auto& shot : shots)
        {
            const auto target = scaledBounds (shot.bounds);
            g.drawImageAt (shot.image, target.getX() - outBox.getX(), target.getY() - outBox.getY());
        }
    }

    const auto extension = ExportPanel::extensionForFormat (format);
    const auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory)
                          .getChildFile ("vs-export" + extension);

    if (! writeImageFile (canvas, temp, format))
    {
        juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon, "导出频谱图"_u8,
                                                "生成图片失败。"_u8);
        return;
    }

    const auto suggestedName = stem + extension;

    exportChooser = std::make_unique<juce::FileChooser> ("导出频谱图"_u8,
        juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (suggestedName),
        "*" + extension);

    juce::Component::SafePointer<MainComponent> safe (this);

    exportChooser->launchAsync (juce::FileBrowserComponent::saveMode
                                  | juce::FileBrowserComponent::canSelectFiles
                                  | juce::FileBrowserComponent::warnAboutOverwriting,
                                [safe, temp] (const juce::FileChooser& fc)
                                {
                                    if (safe == nullptr)
                                        return;

                                    const auto& urls = fc.getURLResults();

                                    if (urls.isEmpty())
                                        return;

                                    const auto url = urls.getReference (0);
                                    juce::String error;

                                    if (writeAudioFileToUrl (temp, url, error))
                                    {
                                        const auto name = url.getFileName();
                                        juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::InfoIcon, "导出频谱图"_u8,
                                                                                "已写出：\n"_u8
                                                                                  + (name.isNotEmpty() ? name : temp.getFileName()));
                                    }
                                    else
                                    {
                                        juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon, "导出频谱图"_u8, error);
                                    }

                                    temp.deleteFile();
                                });
}

void MainComponent::startNewRecording()
{
    const auto existingRecordingTab = findRecordingTab();

    if (openTabs.size() >= 3 && (existingRecordingTab < 0
                                 || openTabs[static_cast<size_t> (existingRecordingTab)].file.existsAsFile()))
    {
        juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon, "新建录音"_u8,
                                                "最多同时打开 3 个文件，请先关闭一个。"_u8);
        return;
    }

    const bool activeUnsaved = analysisEngine.hasRecordingSession()
                                      && analysisEngine.hasUnsavedRecording();
    const bool stashedUnsaved = analysisEngine.hasStashedRecording()
                                   && analysisEngine.hasUnsavedStashedRecording();

    if (activeUnsaved || stashedUnsaved)
    {
        juce::Component::SafePointer<MainComponent> safe (this);

        juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                          .withIconType (juce::AlertWindow::WarningIcon)
                                          .withTitle ("新建录音"_u8)
                                          .withMessage ("当前录音还没保存，继续会丢掉它。继续吗？"_u8)
                                          .withButton ("继续"_u8, 1)
                                          .withButton ("取消"_u8, 0),
                                      [safe] (int result)
                                      {
                                          if (safe != nullptr && result == 1)
                                              safe->createNewRecordingNow();
                                      });
        return;
    }

    createNewRecordingNow();
}

void MainComponent::createNewRecordingNow()
{
    const auto oldRecordingTab = findRecordingTab();
    const auto oldSavedCopy = oldRecordingTab >= 0
                                && openTabs[static_cast<size_t> (oldRecordingTab)].file.existsAsFile();
    const auto remainingTabs = static_cast<int> (openTabs.size())
                                - (oldRecordingTab >= 0 && ! oldSavedCopy ? 1 : 0);

    if (remainingTabs >= 3)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon, "新建录音"_u8,
                                                "最多同时打开 3 个文件，请先关闭一个。"_u8);
        return;
    }

    analysisEngine.stopPlayback();

    if (oldRecordingTab >= 0)
    {
        if (analysisEngine.hasRecordingSession())
            analysisEngine.closeRecording();

        if (analysisEngine.hasStashedRecording())
            analysisEngine.discardStashedRecording();

        if (oldSavedCopy)
        {
            openTabs[static_cast<size_t> (oldRecordingTab)].recording = false;
        }
        else
        {
            removeTabAt (oldRecordingTab);
            activeTab = -1;
        }
    }
    else if (analysisEngine.hasStashedRecording())
    {
        analysisEngine.discardStashedRecording();
    }

    analysisEngine.createNewRecording();

    const auto suggestion = "录音 "_u8 + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H.%M.%S") + ".wav";
    openTabs.push_back ({ suggestion, juce::File{}, false, true });
    activeTab = static_cast<int> (openTabs.size()) - 1;

    view.resetForNewDocument();
    refreshTabs();
    refreshStatus();
    refreshTransport();
    view.repaint();
    spectrumView.repaint();
}

void MainComponent::saveRecording()
{
    if (! analysisEngine.hasRecordingAudio())
        return;

    juce::PopupMenu menu;
    menu.addItem (1, "WAV");
    menu.addItem (2, "FLAC");
    menu.addItem (3, "M4A");

    juce::Component::SafePointer<MainComponent> safe (this);

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&fileButton),
                        [safe] (int result)
                        {
                            if (safe == nullptr)
                                return;

                            if (result == 1)
                                safe->saveRecordingAs ("wav");
                            else if (result == 2)
                                safe->saveRecordingAs ("flac");
                            else if (result == 3)
                                safe->saveRecordingAs ("m4a");
                        });
}

void MainComponent::saveRecordingAs (const juce::String& extension)
{
    if (! analysisEngine.hasRecordingAudio())
        return;

    /*  引擎先写进 app 缓存的对应格式文件（wav/flac 用 JUCE 写，m4a 用系统 MediaCodec 编码），
        再由系统保存对话框选目标位置并拷过去。 */
    const auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory)
                          .getChildFile ("vs-save." + extension);

    if (const auto error = analysisEngine.saveRecordingTo (temp); error.isNotEmpty())
    {
        juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon, "保存失败"_u8, error);
        return;
    }

    const auto suggestedName = "录音_"_u8 + juce::Time::getCurrentTime().formatted ("%Y%m%d_%H%M%S")
                               + "." + extension;

    saveChooser = std::make_unique<juce::FileChooser> ("保存文件"_u8,
        juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (suggestedName),
        "*." + extension);

    juce::Component::SafePointer<MainComponent> safe (this);

    saveChooser->launchAsync (juce::FileBrowserComponent::saveMode
                                | juce::FileBrowserComponent::canSelectFiles
                                | juce::FileBrowserComponent::warnAboutOverwriting,
                              [safe, temp, suggestedName, extension] (const juce::FileChooser& fc)
                              {
                                  if (safe == nullptr)
                                      return;

                                  const auto& urls = fc.getURLResults();

                                  if (urls.isEmpty())
                                      return;

                                  const auto url = urls.getReference (0);
                                  juce::String error;

                                  if (writeAudioFileToUrl (temp, url, error))
                                  {
                                      const auto name = url.getFileName();
                                      const auto savedName = name.isNotEmpty() ? name : suggestedName;

                                      /*  Keep a private cache copy for the saved recording's tab so it can
                                          still be switched back to after the system temporary file goes. */
                                      auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                                     .getChildFile ("vs-open");
                                      dir.createDirectory();
                                      auto safeName = juce::File::createLegalFileName (savedName);

                                      if (safeName.isEmpty())
                                          safeName = "recording";

                                      if (extensionFromFileName (safeName).isEmpty())
                                          safeName << "." << extension;

                                      auto cached = dir.getChildFile (safeName);
                                      const auto stem = cached.getFileNameWithoutExtension();
                                      const auto ext = cached.getFileExtension();

                                      for (int n = 1; cached.existsAsFile(); ++n)
                                          cached = dir.getChildFile (stem + "_" + juce::String (n) + ext);

                                      const auto cachedOk = temp.copyFileTo (cached);

                                      if (cachedOk)
                                      {
                                          safe->markRecordingTabSaved (cached, savedName);
                                          temp.deleteFile();
                                      }
                                      else
                                      {
                                          safe->markRecordingTabSaved (temp, savedName);
                                      }

                                      juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::InfoIcon, "已保存"_u8,
                                                                              savedName.isNotEmpty() ? savedName : "file"_u8);
                                  }
                                  else
                                  {
                                      juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon, "保存失败"_u8, error);
                                      temp.deleteFile();
                                  }
                              });
}

void MainComponent::closeDocument()
{
    if (analysisEngine.hasRecordingSession() && analysisEngine.hasUnsavedRecording())
    {
        juce::Component::SafePointer<MainComponent> safe (this);

        juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                          .withIconType (juce::AlertWindow::WarningIcon)
                                          .withTitle ("关闭文件"_u8)
                                          .withMessage ("录音还没保存，关闭会丢掉它。仍然关闭吗？"_u8)
                                          .withButton ("关闭"_u8, 1)
                                          .withButton ("取消"_u8, 0),
                                      [safe] (int result)
                                      {
                                          if (safe != nullptr && result == 1)
                                              safe->closeDocumentNow();
                                      });
        return;
    }

    closeDocumentNow();
}

void MainComponent::closeDocumentNow()
{
    analysisEngine.stopPlayback();

    if (analysisEngine.hasRecordingSession())
        analysisEngine.closeRecording();
    else if (analysisEngine.hasFile())
        analysisEngine.closeFile();

    const auto closedIndex = activeTab;

    if (closedIndex >= 0 && closedIndex < static_cast<int> (openTabs.size()))
        removeTabAt (closedIndex);

    activeTab = -1;

    if (! openTabs.empty())
    {
        const auto next = juce::jlimit (0, static_cast<int> (openTabs.size()) - 1, closedIndex);
        loadTab (next);
        return;
    }

    view.resetForNewDocument();
    refreshTabs();
    refreshStatus();
    refreshTransport();
    view.repaint();
    spectrumView.repaint();
}

void MainComponent::toggleRecord()
{
    if (analysisEngine.isLive())
    {
        analysisEngine.stopLive();
        refreshTransport();
        refreshStatus();
        return;
    }

    if (! analysisEngine.canStartLive())
    {
        refreshTransport();
        return;
    }

    juce::Component::SafePointer<MainComponent> safe (this);

    auto proceed = [safe]()
    {
        if (safe == nullptr)
            return;

        safe->analysisEngine.enableInputDevice();

        if (safe->analysisEngine.canStartLive())
            safe->analysisEngine.startLive();

        safe->refreshTransport();
        safe->refreshStatus();
    };

    if (juce::RuntimePermissions::isGranted (juce::RuntimePermissions::recordAudio))
    {
        proceed();
        return;
    }

    juce::RuntimePermissions::request (juce::RuntimePermissions::recordAudio,
        [safe, proceed] (bool granted)
        {
            if (safe == nullptr)
                return;

            if (! granted)
            {
                juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon,
                                                        "需要麦克风权限"_u8,
                                                        "录音需要使用麦克风，请在系统设置里允许。"_u8);
                return;
            }

            proceed();
        });
}

void MainComponent::openFile()
{
    openFilePicker();
}

void MainComponent::openFilePicker()
{
    if (openTabs.size() >= 3)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon, "打开文件"_u8,
                                                "最多同时打开 3 个文件，请先关闭一个。"_u8);
        return;
    }

    chooser = std::make_unique<juce::FileChooser> ("打开音频文件"_u8, juce::File(), audioFileWildcard());

    juce::Component::SafePointer<MainComponent> safe (this);

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [safe] (const juce::FileChooser& fc)
                          {
                              if (safe == nullptr)
                                  return;

                              const auto& urls = fc.getURLResults();

                              if (urls.isEmpty())
                                  return;

                              safe->openUrl (urls.getReference (0));
                          });
}

void MainComponent::openUrl (const juce::URL& url)
{
#if JUCE_ANDROID
    if (url.getScheme() == "file")
    {
        const auto file = url.getLocalFile();
        openStagedFile (file, file.getFileName(), false);
        return;
    }

    /*  SAF 给的是一根内容 URL（content://…），不是文件路径。引擎读的是 File，所以先拷到
        app 缓存里成一个真正的文件；扩展名必须留着——AudioFormatManager 是按扩展名挑格式的，
        有些提供者给的名字不带扩展名，那就按 MIME 类型补。

        AndroidDocument 只接受 DocumentsProvider 的文档 URI；红米等系统从"音乐/音频"分类选文件时
        给的是 MediaStore 的 content://media/…，fromDocument 会返回空。这种情况以及文档流打不开时，
        统一退到 ContentResolver 的输入流（WebInputStream 对 content:// 就是走它），不再静默返回。 */
    juce::String name, mime;
    std::unique_ptr<juce::InputStream> documentStream;

    if (auto doc = juce::AndroidDocument::fromDocument (url))
    {
        const auto info = doc.getInfo();
        name = info.getName();
        mime = info.getType();
        documentStream = doc.createInputStream();
    }

    if (name.isEmpty())
        name = url.getFileName();

    if (name.isEmpty())
        name = "picked";

    auto extension = extensionFromFileName (name);

    if (extension.isEmpty())
        extension = extensionForMimeType (mime);

    if (extension.isEmpty())
        extension = ".bin";

    /*  octet-stream 也被放进了过滤列表（为了让 .ape 能选），其他未知扩展名的文件可能一起被
        选中；按扩展名再挡一次，不认识的格式不进引擎。 */
    if (! isSupportedAudioExtension (extension) && ! mime.startsWithIgnoreCase ("audio/"))
    {
        juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon, "打开失败"_u8,
                                                "不支持的音频格式："_u8 + name);
        return;
    }

    auto safeName = juce::File::createLegalFileName (name);

    if (safeName.isEmpty())
        safeName = "picked";

    if (extensionFromFileName (safeName).isEmpty())
        safeName << extension;

    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("vs-open");
    dir.createDirectory();
    auto target = dir.getChildFile (safeName);
    const auto baseStem = target.getFileNameWithoutExtension();
    const auto baseExt = target.getFileExtension();

    for (int n = 1; target.existsAsFile(); ++n)
        target = dir.getChildFile (baseStem + "_" + juce::String (n) + baseExt);

    target.deleteFile();

    std::unique_ptr<juce::WebInputStream> contentStream;

    if (documentStream == nullptr)
    {
        contentStream = std::make_unique<juce::WebInputStream> (url, false);

        if (! contentStream->connect (nullptr))
        {
            juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon, "打开失败"_u8,
                                                    "读不到这个文件。"_u8);
            return;
        }
    }

    auto& in = documentStream != nullptr ? *documentStream
                                         : static_cast<juce::InputStream&> (*contentStream);

    {
        auto out = target.createOutputStream();

        if (out == nullptr)
        {
            juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon, "打开失败"_u8,
                                                    "写不出缓存文件。"_u8);
            return;
        }

        out->writeFromInputStream (in, -1);
    }

    if (! target.existsAsFile() || target.getSize() == 0)
    {
        target.deleteFile();
        juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon, "打开失败"_u8,
                                                "读不到这个文件。"_u8);
        return;
    }

    openStagedFile (target, name, true);
#else
    auto file = url.getLocalFile();
    openStagedFile (file, file.getFileName(), false);
#endif
}

} // namespace vs
