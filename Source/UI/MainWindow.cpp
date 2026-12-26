#include "MainWindow.h"
#include "ExportWindow.h"
#include "SettingWindow.h"
#include "UiScale.h"

#if JUCE_WINDOWS
 #include <windows.h>
 #include <shobjidl.h>
 #include <wrl/client.h>
#endif

namespace vs
{

namespace
{
juce::Colour panelBackground()  { return juce::Colour::fromFloatRGBA (0.10f, 0.10f, 0.11f, 1.0f); }
juce::Colour toolbarBackground() { return juce::Colour::fromFloatRGBA (0.93f, 0.93f, 0.94f, 1.0f); }

/** VoceVista's glyphs are not black: measured off its toolbar at (80, 80, 82) on the (240) bar. */
juce::Colour toolbarInk()       { return juce::Colour (80, 80, 82); }

/*  JUCE 9 kept nothing of the accelerator machinery: the old MenuBar class is gone, PopupMenu::addItem
    takes no key presses, and no menu code reads or draws a shortcut -- the only thing left is
    KeyPress::getTextDescription, whose "ctrl + o" is a format for storing rather than for a menu.
    So the caption and the keyboard are both the app's own, and each shortcut is described once here,
    which is what keeps a hint from promising something no handler does. */
struct MenuShortcut
{
    int letter = 0;                 // an uppercase ASCII letter, or 0 for a key that has none
    juce::ModifierKeys modifiers;
    int keyCode = 0;                // a KeyPress code, for the keys that are not letters
    const char* keyName = nullptr;  // what the caption shows for such a key

    juce::String caption() const
    {
        juce::String text;

        if (modifiers.isCtrlDown())    text += "Ctrl+";
        if (modifiers.isAltDown())     text += "Alt+";
        if (modifiers.isShiftDown())   text += "Shift+";

        return text + (letter != 0 ? juce::String::charToString (static_cast<juce_wchar> (letter))
                                   : juce::String (keyName));
    }

    /*  A Ctrl+letter reaches the app as whichever form Windows happened to report: WM_KEYDOWN hands
        over the key's own character, WM_CHAR the control code the combination makes. The modifiers
        still have to agree exactly, because Ctrl+S and Ctrl+Shift+S are two different commands. */
    bool matches (const juce::KeyPress& key) const
    {
        if (key.getModifiers() != modifiers)
            return false;

        const auto code = key.getKeyCode();

        if (letter == 0)
            return code == keyCode;

        const auto lower = letter + ('a' - 'A');

        return code == letter || code == lower || code == (lower & 0x1f);
    }
};

/** A menu caption: what the item does, then the keys that do the same thing. */
juce::String menuLabel (const juce::String& name, const MenuShortcut& shortcut)
{
    return name + "    " + shortcut.caption();
}

const MenuShortcut openShortcut        { 'O', juce::ModifierKeys::ctrlModifier },
                   saveShortcut        { 'S', juce::ModifierKeys::ctrlModifier },
                   saveAsShortcut      { 'S', juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::shiftModifier },
                   exportShortcut      { 'I', juce::ModifierKeys::ctrlModifier },
                   newRecordingShortcut{ 'N', juce::ModifierKeys::ctrlModifier },
                   closeShortcut       { 'W', juce::ModifierKeys::ctrlModifier },
                   closeAllShortcut    { 'W', juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier },
                   cutShortcut         { 'X', juce::ModifierKeys::ctrlModifier },
                   copyShortcut        { 'C', juce::ModifierKeys::ctrlModifier },
                   pasteShortcut       { 'V', juce::ModifierKeys::ctrlModifier },
                   selectAllShortcut   { 'A', juce::ModifierKeys::ctrlModifier },
                   cropShortcut        { 'Q', juce::ModifierKeys::ctrlModifier },
                   /*  The marker keys carry no modifier, which is what the question "does S collide
                       with Ctrl+S" turns on: matches() compares the modifiers as a whole, so a bare
                       S and Ctrl+S are two different key presses and never reach the same branch. */
                   markerStartShortcut { 'S', juce::ModifierKeys::noModifiers },
                   markerEndShortcut   { 'E', juce::ModifierKeys::noModifiers },
                   selectVisibleShortcut { 'V', juce::ModifierKeys::noModifiers },
                   deleteSelectionShortcut { 0, juce::ModifierKeys::noModifiers, juce::KeyPress::deleteKey, "Del" },
                   deleteAllShortcut      { 0, juce::ModifierKeys::ctrlModifier, juce::KeyPress::deleteKey, "Del" },
                   clearMarkersShortcut   { 0, juce::ModifierKeys::noModifiers, juce::KeyPress::escapeKey, "Esc" };

/** How many files the 最近打开 submenu is allowed to show, newest first. */
constexpr int maxRecentFiles = 20;

/*  One settings.ini key holding the whole list. '|' is not a character a Windows path may contain,
    so the join cannot be misread, and the reader splits on the first '=' only -- the paths after it
    are taken verbatim apart from the surrounding spaces. */
juce::StringArray recentFilesFromSettings()
{
    juce::StringArray files;

    for (auto& path : juce::StringArray::fromTokens (getSetting ("recentFiles"), "|", juce::String()))
        if (path.isNotEmpty() && files.size() < maxRecentFiles)
            files.add (path);

    return files;
}

#if JUCE_WINDOWS
#ifndef PW_RENDERFULLCONTENT
 #define PW_RENDERFULLCONTENT 0x00000002
#endif

/*  "整个程序窗口" has to carry the title bar, and no JUCE component snapshot can reach it: the bar
    belongs to the shell and sits outside every component this app owns. PrintWindow renders the
    whole non-client area into a bitmap without going through the screen, so a window in front of
    ours does not end up in the picture. A maximised window's frame hangs an invisible eight pixels
    past each edge of the monitor, so the work area crops those back out. */
static bool captureWholeWindow (HWND hwnd, juce::Image& out)
{
    RECT frame { };
    if (hwnd == nullptr || ! GetWindowRect (hwnd, &frame))
        return false;

    const int frameWidth = frame.right - frame.left, frameHeight = frame.bottom - frame.top;
    int cropX = 0, cropY = 0, width = frameWidth, height = frameHeight;

    if (frameWidth <= 0 || frameHeight <= 0)
        return false;

    if (IsZoomed (hwnd))
    {
        RECT work { };

        if (SystemParametersInfo (SPI_GETWORKAREA, 0, &work, 0))
        {
            cropX = work.left - frame.left;
            cropY = work.top - frame.top;
            width = work.right - work.left;
            height = work.bottom - work.top;
        }
    }

    if (cropX < 0 || cropY < 0 || width <= 0 || height <= 0
        || cropX + width > frameWidth || cropY + height > frameHeight)
        return false;

    HDC screen = GetDC (nullptr);
    HDC memory = CreateCompatibleDC (screen);

    BITMAPINFO info { };
    info.bmiHeader.biSize = sizeof (BITMAPINFOHEADER);
    info.bmiHeader.biWidth = frameWidth;
    info.bmiHeader.biHeight = -frameHeight;         // top-down, so row 0 is the title bar
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP dib = CreateDIBSection (screen, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    auto* previous = static_cast<HBITMAP> (SelectObject (memory, dib));
    const BOOL rendered = PrintWindow (hwnd, memory, PW_RENDERFULLCONTENT);

    bool captured = false;

    if (rendered != 0 && bits != nullptr)
    {
        out = juce::Image (juce::Image::ARGB, width, height, true);
        juce::Image::BitmapData pixels (out, juce::Image::BitmapData::writeOnly);
        const auto* source = static_cast<const juce::uint32*> (bits);

        for (int y = 0; y < height; ++y)
        {
            auto* dest = reinterpret_cast<juce::uint32*> (pixels.getLinePointer (y));
            const auto* row = source + static_cast<ptrdiff_t> (y + cropY) * frameWidth + cropX;

            /*  The shell leaves the alpha byte unset; the picture is opaque, and without this the
                PNG and BMP writers would hand on a transparent image that most viewers show as
                black. */
            for (int x = 0; x < width; ++x)
                dest[x] = row[x] | 0xff000000u;
        }

        captured = true;
    }

    SelectObject (memory, previous);
    DeleteObject (dib);
    DeleteDC (memory);
    ReleaseDC (nullptr, screen);
    return captured;
}
#endif
juce::Colour toolbarRecordInk() { return juce::Colour (208, 78, 64); }

const float pi     = juce::MathConstants<float>::pi;

/** The extensions the file chooser offers, turned into the dotted form File::getFileExtension
    returns. A dropped file only counts as audio when its extension is on that list, so Explorer
    drops of e.g. a folder or a .docx are refused instead of failing to decode. */
bool hasAudioExtension (const juce::File& file)
{
    static const auto extensions = []
    {
        juce::StringArray dotted;

        for (auto& pattern : juce::StringArray::fromTokens (audioFileWildcard(), ";", {}))
            if (pattern.startsWith ("*."))
                dotted.add (pattern.substring (1).toLowerCase());

        return dotted;
    }();

    return extensions.contains (file.getFileExtension().toLowerCase());
}

#if JUCE_WINDOWS
/** The shell dialog takes UTF-16, and JUCE only hands out that form from a String that is still
    alive, so this keeps the text and points at it. */
struct WideText
{
    explicit WideText (const juce::String& text) : value (text) {}

    const wchar_t* get() const   { return value.isNotEmpty() ? value.toWideCharPointer() : nullptr; }

private:
    juce::String value;
};

/*  JUCE builds the native dialog a single filter whose display name is the whole pattern list, so
    保存类型 could only ever read "*.wav;*.flac;*.m4a". Three named types is the shell's own dialog,
    and the shell is also what appends the extension of whichever type was picked. */
juce::File askForRecordingFile (HWND owner, const juce::File& startFolder, const juce::String& suggestedName,
                                const juce::String& title, juce::String& extensionOfChosenType)
{
    using Microsoft::WRL::ComPtr;

    extensionOfChosenType = "wav"_u8;

    ComPtr<IFileSaveDialog> dialog;

    if (FAILED (CoCreateInstance (CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS (dialog.GetAddressOf()))))
        return {};

    const WideText wavName ("WAV 文件 (*.wav)"_u8), flacName ("FLAC 文件 (*.flac)"_u8),
                 m4aName ("M4A (AAC) 文件 (*.m4a)"_u8);

    const COMDLG_FILTERSPEC filters[] = { { wavName.get(),  L"*.wav"  },
                                          { flacName.get(), L"*.flac" },
                                          { m4aName.get(),  L"*.m4a"  } };

    if (FAILED (dialog->SetFileTypes (static_cast<UINT> (numElementsInArray (filters)), filters))
        || FAILED (dialog->SetFileTypeIndex (1))
        || FAILED (dialog->SetDefaultExtension (L"wav")))
        return {};

    dialog->SetOptions (FOS_OVERWRITEPROMPT | FOS_FORCEFILESYSTEM);

    const WideText titleText (title), name (suggestedName);
    dialog->SetTitle (titleText.get());
    dialog->SetFileName (name.get());

    if (startFolder.isDirectory())
    {
        ComPtr<IShellItem> folder;
        const WideText path (startFolder.getFullPathName());

        if (SUCCEEDED (SHCreateItemFromParsingName (path.get(), nullptr, IID_PPV_ARGS (folder.GetAddressOf()))))
            dialog->SetFolder (folder.Get());
    }

    if (FAILED (dialog->Show (owner)))
        return {};

    ComPtr<IShellItem> item;

    if (FAILED (dialog->GetResult (item.GetAddressOf())))
        return {};

    PWSTR path = nullptr;

    if (FAILED (item->GetDisplayName (SIGDN_FILESYSPATH, &path)))
        return {};

    const juce::String text (juce::CharPointer_UTF16 { path });
    CoTaskMemFree (path);

    juce::File result (text);

    UINT type = 1;
    dialog->GetFileTypeIndex (&type);
    extensionOfChosenType = type == 2 ? "flac"_u8 : type == 3 ? "m4a"_u8 : "wav"_u8;

    return result;
}
#endif
} // namespace

//==============================================================================
FileTab::FileTab (const juce::File& file)
    : juce::Label (file.getFileName(), shortName (file)), sourceFile (file)
{
    setFont (12.0f);
    setWantsKeyboardFocus (false);
    setActive (false);
}

juce::String FileTab::shortName (const juce::File& file)
{
    return shorten (file.getFileName());
}

juce::String FileTab::shorten (const juce::String& name)
{
    return name.length() > 15 ? name.substring (0, 15) + "..." : name;
}

void FileTab::setActive (bool isActive)
{
    setColour (juce::Label::backgroundColourId,
               isActive ? juce::Colour::fromFloatRGBA (1.0f, 1.0f, 1.0f, 1.0f)
                        : juce::Colour::fromFloatRGBA (0.85f, 0.85f, 0.87f, 1.0f));
    setColour (juce::Label::textColourId, isActive ? juce::Colours::black
                                                   : juce::Colour (90, 90, 92));
}

void FileTab::mouseUp (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        /*  Copied rather than captured through this: closing the tab from its own menu deletes it,
            and a later "close all" could delete it while the menu is still open. */
        auto close = onClose;
        auto file = sourceFile;

        juce::PopupMenu menu;
        menu.addItem (1, "关闭"_u8);
        menu.addItem (2, "在资源管理器中打开所在文件夹"_u8, file.getParentDirectory().exists());

        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this)
                                                      .withTargetScreenArea (getScreenBounds()),
                            [close, file] (int result)
                            {
                                if (result == 1 && close)
                                    close (file);
                                else if (result == 2)
                                    file.revealToUser();
                            });

        return;
    }

    if (e.mouseWasClicked() && onClick)
        onClick (sourceFile);
}

//==============================================================================
void IconButton::paintButton (juce::Graphics& g, bool, bool isButtonDown)
{
    auto area = getLocalBounds().toFloat();
    auto cx = area.getCentreX();
    auto cy = area.getCentreY() + (isButtonDown ? 1.0f : 0.0f);

    /*  A disabled glyph has to look disabled or the gate it stands for is invisible: the record
        button spends most of its life off, waiting for a recording to be created. */
    auto ink = (! isEnabled() || dimmed) ? toolbarInk().withMultipliedAlpha (0.30f)
                                         : (isButtonDown ? toolbarInk().darker() : toolbarInk());

    g.setColour (ink);
    juce::Path shape;

    switch (glyph)
    {
        case Glyph::skipToStart:
            g.fillRect (juce::Rectangle<float> (cx - 4.6f, cy - 5.5f, 1.6f, 11.0f));
            shape.startNewSubPath (cx - 1.4f, cy);
            shape.lineTo (cx + 4.4f, cy - 5.5f);
            shape.lineTo (cx + 4.4f, cy + 5.5f);
            shape.closeSubPath();
            g.fillPath (shape);
            break;

        case Glyph::skipToEnd:
            g.fillRect (juce::Rectangle<float> (cx + 3.0f, cy - 5.5f, 1.6f, 11.0f));
            shape.startNewSubPath (cx + 1.4f, cy);
            shape.lineTo (cx - 4.4f, cy - 5.5f);
            shape.lineTo (cx - 4.4f, cy + 5.5f);
            shape.closeSubPath();
            g.fillPath (shape);
            break;

        case Glyph::play:
            shape.startNewSubPath (cx - 3.6f, cy - 5.5f);
            shape.lineTo (cx + 4.4f, cy);
            shape.lineTo (cx - 3.6f, cy + 5.5f);
            shape.closeSubPath();
            g.fillPath (shape);
            break;

        case Glyph::pause:
            g.fillRect (juce::Rectangle<float> (cx - 3.8f, cy - 5.5f, 2.4f, 11.0f));
            g.fillRect (juce::Rectangle<float> (cx + 1.4f, cy - 5.5f, 2.4f, 11.0f));
            break;

        case Glyph::stop:
            g.fillRoundedRectangle (juce::Rectangle<float> (cx - 5.0f, cy - 5.0f, 10.0f, 10.0f), 1.0f);
            break;

        case Glyph::record:
            g.setColour ((! isEnabled() || dimmed) ? toolbarRecordInk().withMultipliedAlpha (0.28f)
                                                   : toolbarRecordInk());
            g.fillEllipse (cx - 5.5f, cy - 5.5f, 11.0f, 11.0f);

            if (lit)
            {
                g.setColour (ink);
                g.drawEllipse (cx - 6.6f, cy - 6.6f, 13.2f, 13.2f, 1.2f);
            }
            break;

        case Glyph::loop:
        {
            /*  On state is a recessed mark behind the glyph rather than a colour change: the bar is
                light, and the same grey ink is used by every other glyph, so a darker box is the one
                thing here that reads as "this one is left in". */
            if (lit)
            {
                g.setColour (toolbarInk().withAlpha (0.16f));
                g.fillRoundedRectangle (area.reduced (2.0f), 3.0f);
                g.setColour (ink);
            }

            /*  addArc measures its angles from the top of the ellipse and runs clockwise, and it
                joins the current subpath unless told otherwise -- both of which are easy to get
                wrong and show up as a stray line across the icon. */
            juce::Path top, bottom;
            top.addArc (cx - 6.0f, cy - 4.0f, 12.0f, 8.0f, pi * 1.56f, pi * 2.44f, true);
            bottom.addArc (cx - 6.0f, cy - 4.0f, 12.0f, 8.0f, pi * 0.56f, pi * 1.44f, true);

            juce::PathStrokeType stroke (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
            g.strokePath (top, stroke);
            g.strokePath (bottom, stroke);

            shape.startNewSubPath (cx + 3.4f, cy + 0.4f);
            shape.lineTo (cx + 8.6f, cy + 0.4f);
            shape.lineTo (cx + 6.0f, cy + 4.2f);
            shape.closeSubPath();
            shape.startNewSubPath (cx - 3.4f, cy - 0.4f);
            shape.lineTo (cx - 8.6f, cy - 0.4f);
            shape.lineTo (cx - 6.0f, cy - 4.2f);
            shape.closeSubPath();
            g.fillPath (shape);
            break;
        }

        case Glyph::mic:
        {
            g.fillRoundedRectangle (juce::Rectangle<float> (cx - 2.4f, cy - 7.0f, 4.8f, 9.0f), 2.4f);

            juce::Path stand;
            stand.addArc (cx - 5.0f, cy - 4.5f, 10.0f, 9.0f, pi * 0.56f, pi * 1.44f, true);
            stand.startNewSubPath (cx, cy + 4.5f);
            stand.lineTo (cx, cy + 6.6f);
            g.strokePath (stand, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved,
                                                      juce::PathStrokeType::rounded));
            g.fillRect (juce::Rectangle<float> (cx - 3.4f, cy + 6.6f, 6.8f, 1.4f));
            break;
        }

        case Glyph::speaker:
        {
            shape.startNewSubPath (cx - 6.5f, cy - 2.0f);
            shape.lineTo (cx - 3.0f, cy - 2.0f);
            shape.lineTo (cx + 1.0f, cy - 5.5f);
            shape.lineTo (cx + 1.0f, cy + 5.5f);
            shape.lineTo (cx - 3.0f, cy + 2.0f);
            shape.lineTo (cx - 6.5f, cy + 2.0f);
            shape.closeSubPath();
            g.fillPath (shape);

            juce::Path waves;
            waves.addArc (cx + 1.0f, cy - 3.4f, 5.0f, 6.8f, pi * 0.22f, pi * 0.78f, true);
            waves.addArc (cx + 1.0f, cy - 5.6f, 9.0f, 11.2f, pi * 0.25f, pi * 0.75f, true);
            g.strokePath (waves, juce::PathStrokeType (1.3f, juce::PathStrokeType::curved,
                                                       juce::PathStrokeType::rounded));
            break;
        }
    }
}

void ToolbarLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height,
                                           float sliderPos, float, float,
                                           juce::Slider::SliderStyle, juce::Slider&)
{
    auto bar = juce::Rectangle<float> (x, y, width, height);
    auto groove = bar.withHeight (9.0f).withCentre (bar.getCentre());

    g.setColour (juce::Colour (224, 224, 224));
    g.fillRoundedRectangle (groove, 4.0f);
    g.setColour (juce::Colour (204, 204, 207));
    g.drawRoundedRectangle (groove.translated (0.0f, 0.5f), 4.0f, 1.0f);

    auto knob = juce::Rectangle<float> (14.0f, 14.0f).withCentre ({ sliderPos, bar.getCentreY() });
    g.setColour (juce::Colour (250, 250, 250));
    g.fillEllipse (knob);
    g.setColour (juce::Colour (90, 90, 92));
    g.drawEllipse (knob, 1.2f);
}

//==============================================================================
MainContentComponent::MainContentComponent (AnalysisEngine& e)
    : analysisEngine (e), workingSettings (getAppSettings()),
      spectrogram (e), spectrum (e), keyboard (e)
{

    addAndMakeVisible (spectrogram);
    addAndMakeVisible (spectrum);
    addAndMakeVisible (keyboard);

    /*  The four View-menu strips start where the last run left them. The settings file was already
        read into workingSettings before this constructor ran, so nothing here is written back --
        only a click on the menu is. */
    showKeyboard       = workingSettings.showKeys;
    showFrequencyScale = workingSettings.showFrequencyScale;
    showIntensityScale = workingSettings.showIntensityScale;
    showSpectrum       = workingSettings.showSpectrum;

    keyboard.setShowKeys (showKeyboard);
    keyboard.setShowFrequencyScale (showFrequencyScale);
    spectrum.setShowIntensityScale (showIntensityScale);
    spectrum.setVisible (showSpectrum);

    /*  The export mark lies over those three and takes no clicks of its own: it is a note on the
        picture, not something to operate. */
    exportTintOverlay.setInterceptsMouseClicks (false, false);
    addChildComponent (exportTintOverlay);

    auto setHorizontal = [this] (juce::Slider& s)
    {
        s.setSliderStyle (juce::Slider::LinearHorizontal);
        s.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        s.setLookAndFeel (&toolbarStyle);
    };

    setHorizontal (micGainSlider);
    micGainSlider.setRange (0.0, 1.5, 0.01);
    micGainSlider.setValue (workingSettings.micGain);
    micGainSlider.setTooltip ("麦克风输入增益"_u8);

    setHorizontal (playbackSlider);
    playbackSlider.setRange (0.0, 1.5, 0.01);
    playbackSlider.setValue (workingSettings.playbackGain);
    playbackSlider.setTooltip ("回放音量"_u8);

    setHorizontal (brightnessSlider);
    brightnessSlider.setRange (-40.0, 0.0, 0.5);
    brightnessSlider.setValue (workingSettings.colorMap.brightnessDb);
    brightnessSlider.setTooltip ("显示亮度（色标顶端对应的 dB）"_u8);

    setHorizontal (contrastSlider);
    contrastSlider.setRange (lowestContrastDb, highestContrastDb, 1.0);
    contrastSlider.setValue (workingSettings.colorMap.contrastDb);
    contrastSlider.setTooltip ("对比度（色标覆盖的 dB 范围）"_u8);

    for (auto* b : { &startButton, &playButton, &stopButton, &recordButton, &endButton, &loopButton })
    {
        b->setClickingTogglesState (false);
        addAndMakeVisible (b);
    }

    /*  Loop is the one toolbar glyph that stays marked after a click: it is a state of the
        transport, not an action, and VoceVista's Tools menu lists it as a ticked item for the same
        reason. The mark is painted by IconButton, so the toggle state is only the bookkeeping. */
    loopButton.setClickingTogglesState (true);
    loopButton.setToggleState (getSetting ("transport.loopPlayback", "0") == "1",
                               juce::dontSendNotification);
    loopButton.setLit (loopButton.getToggleState());
    analysisEngine.setLoopPlayback (loopButton.getToggleState());

    /*  The microphone and loudspeaker are decoration next to their sliders, so they must not
        swallow the click that belongs to the groove beside them. */
    for (auto* icon : { &micIcon, &speakerIcon })
    {
        icon->setInterceptsMouseClicks (false, false);
        addAndMakeVisible (icon);
    }

    /*  The toolbar is the one light strip in a dark window, and JUCE's default look and feel is the
        dark scheme: an unchecked toggle there paints its box and its caption in near-white, which is
        what made 监听 disappear into the bar. The ink here is the same one the glyphs are drawn
        with, so the box, the tick and the word all read against (240). */
    monitorToggle.setColour (juce::ToggleButton::textColourId,       toolbarInk());
    monitorToggle.setColour (juce::ToggleButton::tickColourId,       toolbarInk());
    monitorToggle.setColour (juce::ToggleButton::tickDisabledColourId, toolbarInk().withMultipliedAlpha (0.45f));
    addAndMakeVisible (monitorToggle);

    for (auto* box : { &inputDeviceBox, &colourMapBox, &viewModeBox, &profileBox })
        addAndMakeVisible (box);

    /*  One name per language, through the mapping tables: the Chinese UI reads 彩色图 / 立体声, the
        English UI reads the ramp's own names (sinebow, grayscale, heat) and stereo / mono. Writing
        both into one string would have needed the toolbar slots widened for a name nobody using
        that language would read. */
    colourMapBox.addItem ("彩色图"_u8, 1);
    colourMapBox.addItem ("灰色图"_u8, 2);
    colourMapBox.addItem ("热力图"_u8, 3);
    viewModeBox.addItem ("立体声"_u8, 1);
    viewModeBox.addItem ("单声道"_u8, 2);
    /*  VoceVista ships two profiles and this app does the same; the third name is not a choice a
        click needs to make for itself, because the box falls into it on its own the moment the
        settings stop matching either preset. */
    profileBox.addItem ("演唱"_u8, 1);
    profileBox.addItem ("说话"_u8, 2);
    profileBox.addItem ("自定义"_u8, 3);

    /*  A preference like the export dialog's: what the last session left is what this one starts
        with, and the ramp has to be put into the settings as well as into the box, or the picture
        would open in one colour while the toolbar claimed another. */
    colourMapBox.setSelectedId (getSetting ("display.colourMap", "1").getIntValue(), juce::dontSendNotification);
    viewModeBox.setSelectedId (getSetting ("display.viewMode", "1").getIntValue(), juce::dontSendNotification);

    /*  Handed to the engine with the box rather than read from it later: the engine is what decides
        how many channels a take is written with, so a save before the box is ever touched has to
        agree with what the toolbar is showing. */
    analysisEngine.setRequestedTakeChannels (viewModeBox.getSelectedId() == 1 ? 2 : 1);

    applyColourMapChoice (colourMapBox.getSelectedId());

    /*  The settings loaded from settings.ini are handed to the engine here, once, so the first
        picture of a start is drawn from the file rather than from the built-in defaults -- every
        other push follows something the user just touched. The profile box reads its own name out
        of those same settings, which is why it is filled before the hand-off rather than after:
        the push is what asks for it. */
    pushSettingsToEngine (false);

    for (auto* s : { &micGainSlider, &playbackSlider, &brightnessSlider, &contrastSlider })
    {
        s->addListener (this);
        addAndMakeVisible (*s);
    }

    spectrum.dbTopChanged = [this] (float newTop)
    {
        workingSettings.colorMap.brightnessDb = juce::jlimit (-40.0, 0.0, static_cast<double> (newTop));
        brightnessSlider.setValue (workingSettings.colorMap.brightnessDb, juce::dontSendNotification);
        pushSettingsToEngine (false);
    };

    for (auto* b : { &startButton, &playButton, &stopButton, &recordButton, &endButton, &loopButton })
        b->addListener (this);

    for (auto* box : { &inputDeviceBox, &colourMapBox, &viewModeBox, &profileBox })
        box->addListener (this);

    spectrogram.editMenuRequested = [this]  { if (editMenuRequested) editMenuRequested(); };

    analysisEngine.stateChanged.addChangeListener (this);

    // The status strip is painted by this component, so the running playhead needs its own tick.
    startTimerHz (20);
}

void MainContentComponent::timerCallback()
{
    /*  The pass reports its progress on its own thread and sends no message while it runs, so the
        notice is what asks for it: while one is up, twenty times a second is how the bar moves.
        Asked for whether or not one is up, since the first one may be waiting out the device
        window's modal state. */
    updateLoadingNotice();

    /*  Restoring a session is one step per tick, and only once the file in front has finished its
        pass: seeking before then would be thrown away by the analysis, and handing the engine the
        next file first would lose the position this one is remembered at. Seeking is what puts the
        playhead into the pass cache as the file is set aside -- so a tab clicked afterwards returns
        to the moment it was left at, exactly as switching between tabs already does. */
    if (! restoreFiles.isEmpty() && ! analysisEngine.isLoadingFile())
    {
        if (restoreAwaitingSeek)
        {
            analysisEngine.seekTo (restoreCursors[0]);
            restoreFiles.remove (0);
            restoreCursors.remove (0);
            restoreAwaitingSeek = false;
            repaint();
        }

        if (! restoreFiles.isEmpty() && ! restoreAwaitingSeek && openFileRequested)
        {
            openFileRequested (juce::File (restoreFiles[0]));

            /*  Asked for and answered in the same breath: the engine has already marked the file as
                loading by the time that call returns, so the notice goes up here rather than waiting
                for the state change to come back around -- otherwise the first thing this start shows
                is the drawing, and the notice that explains it arrives after it. */
            updateLoadingNotice();
            restoreAwaitingSeek = true;
        }

        return;
    }

    /*  The transport stops itself on the audio thread the moment the stream runs out, so with loop
        on this tick has to keep asking even when isTransportPlaying() already answers no -- that is
        how the end of a pass gets noticed at all. Whether a restart is owed is the engine's call. */
    const auto playing = analysisEngine.isTransportPlaying ();

    if (! playing && ! analysisEngine.isLoopPlayback ())
        return;

    analysisEngine.followPlayhead ();

    if (playing)
        repaint (getLocalBounds().withY (toolbarHeight));
}

void MainContentComponent::changeListenerCallback (juce::ChangeBroadcaster*)
{
    refreshState();
}

void MainContentComponent::refreshState()
{
    inputDevices = analysisEngine.getInputDevices();
    auto current = analysisEngine.getCurrentInputDevice();

    inputDeviceBox.clear();

    for (size_t i = 0; i < inputDevices.size(); ++i)
        inputDeviceBox.addItem (inputDevices[i].displayText, static_cast<int> (i) + 1);

    for (size_t i = 0; i < inputDevices.size(); ++i)
    {
        if (inputDevices[i].deviceName == current.deviceName
              && inputDevices[i].typeName == current.typeName)
        {
            inputDeviceBox.setSelectedId (static_cast<int> (i) + 1, juce::dontSendNotification);
            break;
        }
    }

    if (inputDeviceBox.getSelectedId() == 0 && inputDeviceBox.getNumItems() > 0)
        inputDeviceBox.setSelectedId (1, juce::dontSendNotification);

    playButton.setGlyph (analysisEngine.isTransportPlaying() ? IconButton::Glyph::pause
                                                              : IconButton::Glyph::play);
    recordButton.setLit (analysisEngine.isLive());

    /*  VoceVista's rule, drawn: an opened file is read-only until the menu says otherwise, so the
        microphone stays off until then. The button only looks off -- a genuinely disabled component
        is no mouse target, and the hover text is the one place that says why. */
    auto mayRecord = analysisEngine.canStartLive() || analysisEngine.isLive();
    recordButton.setDimmed (! mayRecord);

    auto recordTip = "新建录音文件后使用麦克风录音"_u8;

    if (analysisEngine.isLive())
        recordTip = "停止录音（空格）"_u8;
    else if (mayRecord)
        recordTip = "麦克风录音(Ctrl+R)"_u8;
    else if (analysisEngine.hasFile())
        recordTip = analysisEngine.isDocumentEditable()
                        ? "这份文件的采样率与录音采样率不同，不能直接在上面录音"_u8
                        : "麦克风录音(Ctrl+R)"_u8 + "\n" + "当前音频文件为只读模式"_u8;

    recordButton.setTooltip (recordTip);

    /*  Before the active mark, so a tab created on this same pass is the one that gets lit. */
    refreshRecordingTab();

    /*  A take that has been written out is still a take -- the engine holds no file path for it, so
        marking by the current file would find nothing to light and the strip would show no document
        at all until a tab was clicked. The file the take was saved as is the one on screen, and a
        take made out of an opened file is that file until it is saved as something else. */
    const auto savedTake = analysisEngine.hasRecordingSession() ? analysisEngine.getRecordingFile()
                                                                : juce::File{};
    auto activeFile = savedTake.existsAsFile() ? savedTake : analysisEngine.getCurrentFile();

    if (! activeFile.existsAsFile() && analysisEngine.hasRecordingSession())
        activeFile = analysisEngine.getTakeOriginFile();

    markActiveTab (activeFile);

    auto loadedFile = analysisEngine.getCurrentFile();

    if (loadedFile != lastSizedFile)
    {
        lastSizedFile = loadedFile;

        /*  A new file opens on VoceVista's ten-second window. A file too short to fill it does not
            get the window squeezed down to its own length: anything up to five seconds opens on a
            five-second window and anything longer on the ten-second one, so the axis keeps a scale
            the user can read whatever the file happens to last. */
        if (loadedFile.existsAsFile())
            sizeWindowForDocument();
    }

    updateLoadingNotice();
    repaint();
}

/*  Every state change passes through here, which is what makes the notice need no upkeep of its own
    beyond the one: the open announces itself, the end of the pass announces itself, and a close or a
    refusal does too. The bar is attached to loadProgressShown by reference and JUCE's ProgressBar
    repaints on its own timer, so this only has to keep that number current.

    Called on every tick rather than only while a notice exists, because the pass usually outlasts
    the device window: waiting for a state change that already happened would leave the bar never
    appearing for the long files that need it most. */
void MainContentComponent::updateLoadingNotice()
{
    if (! analysisEngine.isLoadingFile())
    {
        loadingNotice.reset();
        return;
    }

    /*  One window at a time. The device loader's own window is up and modal for the first seconds of
        a start, and a long file is still loading then -- two 正在载入 stacked over each other says
        nothing except that something is wrong. The pass keeps running behind it; the bar simply
        waits its turn. */
    if (juce::ModalComponentManager::getInstance()->getNumModalComponents() > 0)
        return;

    loadProgressShown = analysisEngine.getLoadProgress();

    if (loadingNotice != nullptr)
        return;

    loadingNotice.reset (new juce::AlertWindow ("正在载入"_u8,
                                                "正在把整份文件读一遍并算出声谱图，读完右边那一格才有东西可画。"_u8,
                                                juce::AlertWindow::InfoIcon, this));
    loadingNotice->addProgressBarComponent (loadProgressShown);
    loadingNotice->setUsingNativeTitleBar (true);

    /*  Shown before it is raised, and kept above the main window: the panes go on drawing the pass
        as it arrives, so a notice the window can cover is a notice that says nothing. */
    loadingNotice->setAlwaysOnTop (true);
    loadingNotice->setVisible (true);
    loadingNotice->toFront (false);
}

void MainContentComponent::pushSettingsToEngine (bool rebuildSpectrogram)
{
    getAppSettings() = workingSettings;
    analysisEngine.updateSettings (workingSettings, rebuildSpectrogram);

    /*  Every way the block can move ends here -- the page's 应用, a slider, a profile switch -- so
        this is where the profile box is told which of them it now describes. */
    refreshProfileBox();
}

/*  A profile is one click that sets the whole block the settings page offers from 频率标尺 to
    瞬时频谱图显示方式, which is why it is written through the page's own savers rather than only
    into the working copy: reopening the program has to find the range the profile chose. */
void MainContentComponent::applyProfile (const juce::String& profile)
{
    const auto before = ProfileSettings::from (workingSettings);
    const auto preset = defaultProfileSettings (profile);

    if (preset == before)
        return;

    preset.copyInto (workingSettings);
    saveFrequencyScaleSettings (workingSettings.frequencyScale);
    saveAnalyzerSettings (workingSettings.analyzer);
    saveSpectrumPanePercent (workingSettings.spectrumPanePercent);
    saveSpectrumHorizontal (workingSettings.spectrumHorizontal);

    /*  Two handles, one value: the total dB span is also the toolbar's contrast slider, and a switch
        that left the slider where it was would show a number the settings no longer hold. */
    contrastSlider.setValue (workingSettings.colorMap.contrastDb, juce::dontSendNotification);

    const auto rangeChanged = before.lowFrequencyHz != preset.lowFrequencyHz
                                 || before.highFrequencyHz != preset.highFrequencyHz;
    const auto resolutionChanged = before.spectrogramResolutionHz != preset.spectrogramResolutionHz
                                      || before.spectrumResolutionHz != preset.spectrumResolutionHz;

    pushSettingsToEngine (rangeChanged || resolutionChanged);

    /*  The split and the orientation are layout, and layout is resized()'s to hand on -- the same
        two lines the page pays for them. */
    if (before.spectrumPanePercent != preset.spectrumPanePercent
        || before.spectrumHorizontal != preset.spectrumHorizontal)
        resized();

    if (auto* window = findParentComponentOfClass<MainWindow>())
        window->refreshSettingsPage();
}

/*  Read back rather than remembered: a box that kept the name the user last clicked would go on
    calling itself 演唱 after a settings edit had moved the numbers somewhere else. */
void MainContentComponent::refreshProfileBox()
{
    const auto current = ProfileSettings::from (workingSettings);

    profileBox.setSelectedId (current == defaultProfileSettings (singingProfileName) ? 1
                               : current == defaultProfileSettings (speechProfileName) ? 2
                               : 3,
                               juce::dontSendNotification);
}

void MainContentComponent::applySettings (const FrequencyScaleSettings& scale, const AnalyzerSettings& analyzer,
                                          int spectrumPanePercent, int contrastDb, int analysisThreadLimit,
                                          bool spectrumHorizontal, bool pitchLineVisible,
                                          juce::Colour pitchLineColour, double recordingSampleRate)
{
    auto& currentScale = workingSettings.frequencyScale;
    auto rangeChanged = currentScale.lowFrequencyHz != scale.lowFrequencyHz
                            || currentScale.highFrequencyHz != scale.highFrequencyHz;

    auto& currentAnalyzer = workingSettings.analyzer;
    auto resolutionChanged = currentAnalyzer.spectrogramResolutionHz != analyzer.spectrogramResolutionHz
                                || currentAnalyzer.spectrumResolutionHz != analyzer.spectrumResolutionHz;

    currentScale = scale;
    currentAnalyzer = analyzer;

    /*  The capture rate travels with the rest of the block, so the engine reopens the device as
        part of the same push rather than this page reaching for the device itself. */
    workingSettings.recordingSampleRate = recordingSampleRate;

    /*  The total dB span is the number the toolbar's contrast slider already owns, so the page
        writes the same member and moves that slider to match: two handles, one value. */
    if (workingSettings.colorMap.contrastDb != static_cast<double> (contrastDb))
    {
        workingSettings.colorMap.contrastDb = contrastDb;
        contrastSlider.setValue (contrastDb, juce::dontSendNotification);
    }

    pushSettingsToEngine (rangeChanged || resolutionChanged);
    saveFrequencyScaleSettings (scale);
    saveAnalyzerSettings (analyzer);

    /*  The split is only a layout decision, so it re-lays the window rather than touching the
        analysis -- and a page that changed nothing but this must not cost a pass over the file. */
    if (workingSettings.spectrumPanePercent != spectrumPanePercent)
    {
        workingSettings.spectrumPanePercent = spectrumPanePercent;
        saveSpectrumPanePercent (spectrumPanePercent);
        resized();
    }

    /*  The thread ceiling is read when a pass starts, so applying it costs nothing the file has
        already paid: no re-lay and no re-analysis -- the next open is what runs differently. */
    if (workingSettings.analysisThreadLimit != analysisThreadLimit)
    {
        workingSettings.analysisThreadLimit = analysisThreadLimit;
        saveAnalysisThreadLimit (analysisThreadLimit);
    }

    /*  Which way the instantaneous spectrum is drawn. Nothing the processors are built from moves,
        so this is a re-lay rather than a re-analysis -- and the re-lay is the whole effect, since
        resized() is what hands the flag to the pane. */
    if (workingSettings.spectrumHorizontal != spectrumHorizontal)
    {
        workingSettings.spectrumHorizontal = spectrumHorizontal;
        saveSpectrumHorizontal (spectrumHorizontal);
        resized();
    }

    /*  The trace's colour and visibility reach the pane through the colour map, which is what the
        long-term view already asks the engine for on every paint -- so no re-lay and no re-analysis,
        and the next 30 Hz repaint is the whole of the change. */
    if (workingSettings.colorMap.pitchLineVisible != pitchLineVisible
        || workingSettings.colorMap.pitchLineColour != pitchLineColour)
    {
        workingSettings.colorMap.pitchLineVisible = pitchLineVisible;
        workingSettings.colorMap.pitchLineColour = pitchLineColour;
    }
}

//==============================================================================
void MainContentComponent::fileWasOpened (const juce::File& file)
{
    for (auto* tab : fileTabs)
    {
        if (tab->getFile() == file)
        {
            markActiveTab (file);
            return;
        }
    }

    auto* tab = new FileTab (file);

    /*  Clicking a tab replaces the document just as 打开 does, so it asks the same question first:
        an unsaved recording is the one thing a stray click on an old take can throw away -- which
        is exactly why the tabs used to be cleared when a recording started, and they are not any
        more. */
    tab->onClick = [this] (const juce::File& f)  { switchToFileTab (f); };
    tab->onClose = [this] (const juce::File& f)  { closeFileTab (f); };

    fileTabs.add (tab);
    addAndMakeVisible (*tab);
    markActiveTab (file);
    resized();
}

bool MainContentComponent::hasPreservableRecording() const
{
    return recordingTab != nullptr
        && (analysisEngine.hasRecordingSession() || analysisEngine.hasStashedRecording());
}

bool MainContentComponent::preserveRecordingForAnotherFile()
{
    if (analysisEngine.hasStashedRecording())
        return true;

    if (recordingTab != nullptr && analysisEngine.hasRecordingSession())
        return analysisEngine.stashRecordingSession();

    return false;
}

void MainContentComponent::switchToFileTab (const juce::File& file)
{
    /*  A recording tab is another document, not a reason to close the take: tuck the recording away
        in memory and open the clicked file, leaving the recording tab where it was so clicking it
        brings the take back untouched. */
    if (preserveRecordingForAnotherFile())
    {
        showFile (file);
        return;
    }

    if (guardUnsavedRecording)
        guardUnsavedRecording ([this, file] { showFile (file); });
    else
        showFile (file);
}

void MainContentComponent::showFile (const juce::File& file)
{
    juce::String error;

    if (analysisEngine.loadFile (file, error))
        markActiveTab (file);
    else
        juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon, "打开失败"_u8, error);
}

/*  The engine writes the new file; opening it goes through the window so the tab, the folder the
    next dialog starts in and the recent list all get told about it -- a copy that appears in the
    picture but nowhere else would be a document the user cannot get back to. */
void MainContentComponent::copyRegionToNewFile()
{
    juce::String error;
    const auto file = analysisEngine.copyRegionToNewFile (error);

    /*  JUCE 9's File has no isNull to ask, and the engine answers with a default-constructed one
        when it could not do the copy. */
    if (file == juce::File{})
    {
        juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon, "复制所选区域"_u8, error);
        return;
    }

    if (openFileRequested)
        openFileRequested (file);
}

void MainContentComponent::closeFileTab (const juce::File& file)
{
    auto index = indexOfTab (file);

    if (index < 0)
        return;

    /*  Two kinds of tab stand for a take rather than for the file on disk: the file the take was
        made out of, and the file the take was saved as. The engine holds no current file for a
        take, so the ordinary path below would remove the tab and leave the document -- and its
        picture -- on screen, which is the opposite of what a close means. Both ask first, because
        what the microphone or an edit added afterwards may not be written out yet. */
    if (analysisEngine.hasRecordingSession()
         && (analysisEngine.getTakeOriginFile() == file || analysisEngine.getRecordingFile() == file))
    {
        auto proceed = [this, file] { closeTakeTab (file); };

        if (guardUnsavedRecording)
            guardUnsavedRecording (std::move (proceed));
        else
            proceed();

        return;
    }

    auto wasOnScreen = (analysisEngine.getCurrentFile() == file);

    fileTabs.remove (index, true);
    resized();

    if (! wasOnScreen)
        return;

    /*  The neighbour that took the closed tab's slot is the one to show, so the strip never
        jumps to the far end when a file in the middle goes away. */
    if (fileTabs.isEmpty())
        analysisEngine.closeFile();
    else
    {
        auto* next = fileTabs[jlimit (0, index, fileTabs.size() - 1)];

        if (next == recordingTab)
            showRecording();
        else
            showFile (next->getFile());
    }
}

/*  The tab that stands for a take, whether it carries the file the take was made out of or the
    file the take was saved as: the document goes with the tab, and whichever tab sat beside the
    one that just went takes the screen. */
void MainContentComponent::closeTakeTab (const juce::File& file)
{
    const auto index = indexOfTab (file);

    analysisEngine.closeRecording();

    if (index < 0)
        return;

    fileTabs.remove (index, true);
    resized();

    if (! fileTabs.isEmpty())
    {
        auto* next = fileTabs[jlimit (0, index, fileTabs.size() - 1)];

        if (next == recordingTab)
            showRecording();
        else
            showFile (next->getFile());
    }
}

void MainContentComponent::forgetFileTab (const juce::File& file)
{
    auto index = indexOfTab (file);

    if (index < 0)
        return;

    /*  loadFile had to answer "yes" before the background decode could refuse the file, so the
        tab was booked for a load that never happened. The engine still holds the file it had,
        which is the one to mark active again — reloading it here would only repeat work it has
        already finished. */
    fileTabs.remove (index, true);
    markActiveTab (analysisEngine.getCurrentFile());
    resized();
}

int MainContentComponent::indexOfTab (const juce::File& file) const
{
    for (auto* tab : fileTabs)
        if (tab->getFile() == file)
            return fileTabs.indexOf (tab);

    return -1;
}

void MainContentComponent::closeAllFileTabs()
{
    analysisEngine.closeFile();
    clearFileTabs();
}

/*  The tabs are the session. Each file's playhead comes from the engine, which knows the document on
    screen directly and every other one from the finished pass it handed to the cache when it was put
    aside -- so writing this down costs no extra bookkeeping anywhere.
    An unsaved recording is deliberately absent: its tab has no file to come back to, and closing the
    program has always dropped that take. */
void MainContentComponent::saveOpenSession()
{
    juce::StringArray paths, cursors;

    for (auto* tab : fileTabs)
    {
        const auto file = tab->getFile();

        if (file == juce::File{})
            continue;

        paths.add (file.getFullPathName());
        cursors.add (juce::String (juce::jmax (0.0, analysisEngine.rememberedCursorFor (file)), 3));
    }

    /*  Written even when nothing is open: somebody who closed every tab before quitting should get
        an empty start, not a resurrection of files they threw away. */
    setSetting ("session.openFiles", paths.joinIntoString ("|"));
    setSetting ("session.openCursors", cursors.joinIntoString ("|"));
    setSetting ("session.activeFile", analysisEngine.getCurrentFile().getFullPathName());
}

/*  Queued rather than opened in a loop here: the engine holds one document at a time, and the pass
    over a long file is still running when the next would be asked for. The timer walks the list. */
void MainContentComponent::queueSessionRestore()
{
    restoreFiles.clear();
    restoreCursors.clear();
    restoreAwaitingSeek = false;

    const auto paths = juce::StringArray::fromTokens (getSetting ("session.openFiles"), "|", juce::String());
    const auto stored = juce::StringArray::fromTokens (getSetting ("session.openCursors"), "|", juce::String());
    const auto active = juce::File (getSetting ("session.activeFile"));

    /*  Two passes so the file that was on screen ends up last: opening a file hands the previous one
        to the pass cache with its playhead, and the last one is the one that stays displayed. A file
        that has moved or gone is dropped here rather than opened into an error box at start-up. */
    for (int pass = 0; pass < 2; ++pass)
    {
        for (int i = 0; i < paths.size(); ++i)
        {
            const juce::File file (paths[i]);
            const bool isActive = file == active;

            const bool wantedNow = pass == 1 ? isActive : ! isActive;

            if (! wantedNow || ! file.existsAsFile())
                continue;

            restoreFiles.add (paths[i]);
            restoreCursors.add (i < stored.size() ? stored[i].getDoubleValue() : 0.0);
        }
    }

    if (restoreFiles.isEmpty())
        return;

    restoreAwaitingSeek = true;

    if (openFileRequested)
        openFileRequested (juce::File (restoreFiles[0]));
}

void MainContentComponent::clearFileTabs()
{
    fileTabs.clear();
    recordingTab = nullptr;   // it went with the rest of the strip, and must not be touched again

    auto status = getLocalBounds().withY (getHeight() - statusHeight).withHeight (statusHeight);
    repaint (status);
}

void MainContentComponent::beginRecordingTab (const juce::String& suggestedName)
{
    recordingTabName = suggestedName;
    refreshRecordingTab();
}

void MainContentComponent::retireRecordingTab()
{
    if (recordingTab == nullptr)
        return;

    fileTabs.removeObject (recordingTab, true);
    recordingTab = nullptr;
    resized();
}

/*  One tab kept in step with whatever document the engine is holding: it exists while a recording
    session is open, carries the name the save dialog will offer until something has actually been
    written, and then hands over to that file's own tab. The state change a save sends is what does
    all of this, so no caller has to remember to say so.

    Handing over is the point: a recording that has been written out IS a file, and until it was
    treated as one, clicking a different file's tab retired the session and took the tab -- and with
    it the only way back to audio that had been safely saved. */
void MainContentComponent::refreshRecordingTab()
{
    const bool hasRecordingDoc = analysisEngine.hasRecordingSession()
                                   || analysisEngine.hasStashedRecording();
    const auto saved = hasRecordingDoc ? analysisEngine.getRecordingFile() : juce::File{};

    if (hasRecordingDoc && saved.existsAsFile())
    {
        retireRecordingTab();
        fileWasOpened (saved);
        return;
    }

    if (! hasRecordingDoc)
    {
        retireRecordingTab();
        return;
    }

    /*  A take made out of an opened file is still that file on screen: 粘贴, 剪切 and 在文件上录音
        all write on a document the user opened, and a second tab saying 未命名录音 beside its own
        would say that what they pasted into is something else. */
    const auto origin = hasRecordingDoc ? analysisEngine.getTakeOriginFile() : juce::File{};

    if (origin.existsAsFile())
    {
        retireRecordingTab();
        markActiveTab (origin);
        return;
    }

    const auto label = FileTab::shorten (recordingTabName.isNotEmpty() ? recordingTabName
                                                                        : "未命名录音"_u8);
    /*  The strip cuts every name to fifteen characters, which for a recording is exactly where the
        part that identifies it begins -- so the whole name, and the fact that it is not written yet,
        go on the hover instead. */
    const auto tip = juce::String ("录音：还没保存"_u8) + "\n" + recordingTabName;

    if (recordingTab == nullptr)
    {
        recordingTab = new FileTab ({});   // no file behind it yet, which is what makes it a recording
        recordingTab->setText (label, juce::dontSendNotification);
        recordingTab->setTooltip (tip);

        recordingTab->onClick = [this] (const juce::File&)  { showRecording(); };

        /*  Closing the tab of a recording that was never saved is the one way this strip throws
            audio away, so it asks the same question 关闭当前文件 asks before it does. */
        recordingTab->onClose = [this] (const juce::File&)
        {
            auto closeIt = [this]
            {
                if (analysisEngine.hasRecordingSession())
                    analysisEngine.closeRecording();

                if (analysisEngine.hasStashedRecording())
                    analysisEngine.discardStashedRecording();
            };

            if (guardUnsavedRecording)
                guardUnsavedRecording (closeIt);
            else
                closeIt();
        };

        fileTabs.add (recordingTab);
        addAndMakeVisible (*recordingTab);
        resized();
        return;
    }

    recordingTab->setTooltip (tip);

    if (recordingTab->getText() != label)
    {
        recordingTab->setText (label, juce::dontSendNotification);
        resized();
    }
}

/*  The recording is either on screen already or it no longer exists, so this click has no document
    to load -- what it does is bring the view back to where the take ends, which is the one thing a
    tab has ever meant here: "this is the document I am looking at". */
void MainContentComponent::showRecording()
{
    if (analysisEngine.hasStashedRecording())
    {
        analysisEngine.restoreStashedRecording();
        markActiveTab (juce::File{});
    }

    spectrogram.followCursor();
    repaint();
}

void MainContentComponent::markActiveTab (const juce::File& file)
{
    for (auto* tab : fileTabs)
        tab->setActive (tab->getFile() == file);
}

void MainContentComponent::layoutFileTabs (juce::Rectangle<int> status)
{
    /*  The right-hand 176 px belongs to the time read-out, so the strip only ever grows leftwards
        from there; a file that no longer fits is hidden rather than squeezed. */
    auto area = status.withTrimmedLeft (px (4)).withRight (status.getRight() - px (176));
    auto x = area.getX();

    for (auto* tab : fileTabs)
    {
        auto width = px (juce::GlyphArrangement::getStringWidthInt (tab->getFont(), tab->getText()) + 14);

        if (x + width > area.getRight())
        {
            tab->setVisible (false);
            continue;
        }

        tab->setVisible (true);
        tab->setBounds (x, area.getY() + px (3), width, area.getHeight() - px (6));
        x += width + px (3);
    }
}

void MainContentComponent::sliderValueChanged (juce::Slider* slider)
{
    if (slider == &playbackSlider)
    {
        analysisEngine.setPlaybackGain (slider->getValue());
        return;
    }

    if (slider == &micGainSlider)
        workingSettings.micGain = slider->getValue();
    else if (slider == &brightnessSlider)
        workingSettings.colorMap.brightnessDb = slider->getValue();
    else if (slider == &contrastSlider)
        workingSettings.colorMap.contrastDb = slider->getValue();
    else
        return;

    /*  None of these change an FFT size, so the stored dB data is reused as-is. */
    pushSettingsToEngine (false);
}

void MainContentComponent::goToStart()
{
    analysisEngine.seekTo (0.0);
    spectrogram.followCursor();
}

void MainContentComponent::goToEnd()
{
    analysisEngine.seekTo (analysisEngine.getDurationSeconds());
    spectrogram.followCursor();
}

void MainContentComponent::togglePlay()    { analysisEngine.togglePlayback(); }

void MainContentComponent::stopTransport()
{
    analysisEngine.stopPlayback();
    analysisEngine.stopLive();
}

void MainContentComponent::toggleRecord()
{
    /*  The gate the dimmed look stands for: with no recording document on screen the action is
        swallowed, so the button can stay a mouse target for its tooltip without recording -- and
        the key has to run into the same gate, or Ctrl+R would record where the button cannot. */
    if (! (analysisEngine.canStartLive() || analysisEngine.isLive()))
    {
        /*  The tooltip already says why, but a press that does nothing at all is the one answer a
            user cannot read without going looking for it. A file the menu has made modifiable and
            that still refuses has exactly one reason, and it is worth saying out loud. */
        if (analysisEngine.hasFile() && analysisEngine.isDocumentEditable())
            juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon, "打开音频文件"_u8,
                                                    "这份文件的采样率与麦克风不同，不能直接在上面录音"_u8);

        return;
    }

    if (analysisEngine.isLive())
    {
        analysisEngine.stopLive();
    }
    else
    {
        analysisEngine.startLive();
    }
}

void MainContentComponent::buttonClicked (juce::Button* button)
{
    if (button == &startButton)
        goToStart();
    else if (button == &playButton)
        togglePlay();
    else if (button == &stopButton)
        stopTransport();
    else if (button == &endButton)
        goToEnd();
    else if (button == &recordButton)
        toggleRecord();
    else if (button == &loopButton)
    {
        const auto on = loopButton.getToggleState();
        loopButton.setLit (on);
        analysisEngine.setLoopPlayback (on);
        setSetting ("transport.loopPlayback", on ? "1" : "0");
    }

    if (monitorToggle.getToggleState() != workingSettings.inputMonitoringEnabled)
    {
        workingSettings.inputMonitoringEnabled = monitorToggle.getToggleState();
        pushSettingsToEngine (false);
    }
}

/*  The three ramps the toolbar offers. Written out here rather than inline in the combo's answer
    because the same choice has to be made from settings.ini before the first paint, and a second
    copy of the control points is how a saved setting ends up disagreeing with the box that shows it. */
void MainContentComponent::applyColourMapChoice (int id)
{
    auto& map = workingSettings.colorMap;

    switch (id)
    {
        case 2:     // grayscale
            map.useVoceColourTable = false;
            map.controlPoints = { { 0.00f, juce::Colour::fromFloatRGBA (0.02f, 0.02f, 0.02f, 1.0f) },
                                  { 0.50f, juce::Colour::fromFloatRGBA (0.55f, 0.55f, 0.58f, 1.0f) },
                                  { 1.00f, juce::Colour::fromFloatRGBA (1.00f, 1.00f, 1.00f, 1.0f) } };
            break;

        case 3:     // heat
            map.useVoceColourTable = false;
            map.controlPoints = { { 0.00f, juce::Colour::fromFloatRGBA (0.02f, 0.02f, 0.20f, 1.0f) },
                                  { 0.40f, juce::Colour::fromFloatRGBA (0.85f, 0.10f, 0.10f, 1.0f) },
                                  { 0.75f, juce::Colour::fromFloatRGBA (1.00f, 0.75f, 0.05f, 1.0f) },
                                  { 1.00f, juce::Colour::fromFloatRGBA (1.00f, 1.00f, 0.85f, 1.0f) } };
            break;

        default:    // sinebow, VoceVista's own ramp
            map.useVoceColourTable = true;
            break;
    }
}

void MainContentComponent::comboBoxChanged (juce::ComboBox* box)
{
    if (box == &inputDeviceBox)
    {
        auto index = box->getSelectedId() - 1;

        if (index >= 0 && static_cast<size_t> (index) < inputDevices.size())
        {
            const auto& device = inputDevices[static_cast<size_t> (index)];

            /*  A capture device that is busy or gone leaves the manager on whatever it had before,
                and a picker that shows a device the engine never opened is worse than no picker:
                the microphone would silently keep recording the old input. */
            if (auto error = analysisEngine.setInputDevice (device.typeName, device.deviceName);
                ! error.isEmpty())
            {
                refreshState();
                juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon,
                                                        "输入设备"_u8, error);
            }
        }
    }
    else if (box == &colourMapBox)
    {
        applyColourMapChoice (box->getSelectedId());
        setSetting ("display.colourMap", juce::String (box->getSelectedId()));
        pushSettingsToEngine (false);
    }
    else if (box == &viewModeBox)
    {
        /*  VoceVista's box, and it now does what it says: it decides how many channels the next
            take is captured and saved with. A device with only one input has that one channel
            written twice, which is what VoceVista's own stereo files are -- measured on
            F#4 ta.flac, its two channels differ by at most 1.5e-4, the rounding of the copy.
            What is drawn does not change: the picture, the pitch and the meter have always been
            cut from the first channel. A take already in memory keeps the layout it was made
            with, the way it keeps the rate it was made at. */
        analysisEngine.setRequestedTakeChannels (box->getSelectedId() == 1 ? 2 : 1);
        setSetting ("display.viewMode", juce::String (box->getSelectedId()));
    }
    else if (box == &profileBox)
    {
        if (auto id = box->getSelectedId())
        {
            if (id == 1 || id == 2)
            {
                applyProfile (id == 2 ? speechProfileName : singingProfileName);
            }
            else
            {
                /*  自定义 is a description of the settings rather than a preset to switch to, so a
                    click on it opens the page that holds them and the box is read back at once: JUCE
                    has already written the clicked name into the label, and until something on that
                    page is 应用'd the numbers still match the profile they came from. Apply something
                    and the next push renames it 自定义 on its own; 取消 leaves the old name standing. */
                if (auto* window = findParentComponentOfClass<MainWindow>())
                    window->openSettingsPage();

                refreshProfileBox();
            }
        }
    }
}

void MainContentComponent::setShowKeyboard (bool show)
{
    showKeyboard = show;
    keyboard.setShowKeys (show);
    resized();
    saveViewToggles (showKeyboard, showFrequencyScale, showIntensityScale, showSpectrum);
}

void MainContentComponent::setShowFrequencyScale (bool show)
{
    showFrequencyScale = show;
    keyboard.setShowFrequencyScale (show);
    resized();
    saveViewToggles (showKeyboard, showFrequencyScale, showIntensityScale, showSpectrum);
}

void MainContentComponent::setShowIntensityScale (bool show)
{
    showIntensityScale = show;
    spectrum.setShowIntensityScale (show);
    resized();
    saveViewToggles (showKeyboard, showFrequencyScale, showIntensityScale, showSpectrum);
}

void MainContentComponent::setShowSpectrum (bool show)
{
    showSpectrum = show;
    spectrum.setVisible (show);
    resized();
    saveViewToggles (showKeyboard, showFrequencyScale, showIntensityScale, showSpectrum);
}

void MainContentComponent::fitWholeFile()
{
    auto duration = analysisEngine.getDurationSeconds();

    if (duration > 0.0)
        spectrogram.setVisibleSeconds (duration);
}

void MainContentComponent::sizeWindowForDocument()
{
    spectrogram.setVisibleSeconds (analysisEngine.getDurationSeconds() <= SpectrogramView::shortVisibleSeconds
                                       ? SpectrogramView::shortVisibleSeconds
                                       : SpectrogramView::defaultVisibleSeconds);
}

void MainContentComponent::zoomTimeAxis (bool zoomIn)
{
    spectrogram.setVisibleSeconds (spectrogram.getVisibleSeconds() * (zoomIn ? 0.7 : 1.4));
}

void MainContentComponent::writeScreenshot (const juce::File& file, const juce::SparseSet<int>& views,
                                            bool wholeWindow, bool revealFolder)
{
    /*  Each pane is snapshotted at its own pixels and put back where it already sits, with the
        canvas cropped to the box the ticked ones cover. Nothing is rescaled on the way, which is
        what lets the result be laid over VoceVista's own export and measured, rather than merely
        compared. */
    struct Shot
    {
        juce::Image image;
        juce::Rectangle<int> bounds;
    };

    std::vector<Shot> shots;

    auto grab = [&shots, &views] (int view, juce::Component& pane)
    {
        if (! views.contains (view) || ! pane.isVisible() || pane.getWidth() <= 1 || pane.getHeight() <= 1)
            return;

        auto snapshot = pane.createComponentSnapshot (pane.getLocalBounds());
        if (snapshot.isValid())
            shots.push_back ({ std::move (snapshot), pane.getBounds() });
    };

    if (wholeWindow)
    {
        /*  The whole window as the shell draws it, title bar included - which is why this goes
            through Win32 rather than a component snapshot. Nothing in front of the window leaks in,
            because PrintWindow asks the window to paint itself rather than reading the screen. */
        juce::Image shot;
#if JUCE_WINDOWS
        if (auto* window = findParentComponentOfClass<juce::TopLevelWindow>())
            captureWholeWindow (reinterpret_cast<HWND> (window->getWindowHandle()), shot);
#endif
        if (shot.isValid())
        {
            /*  Measured before the move: a braced list evaluates left to right, so reading the size
                off the image on the right-hand side of the same statement reads it after it has been
                moved out - a 0x0 box, an empty canvas, and a PNG that comes out as no bytes at all. */
            const auto bounds = shot.getBounds();
            shots.push_back ({ std::move (shot), bounds });
        }
    }
    else
    {
        grab (ExportWindow::keyboard, keyboard);
        grab (ExportWindow::longTerm, spectrogram);
        grab (ExportWindow::shortTerm, spectrum);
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

    juce::Image canvas (juce::Image::ARGB, box.getWidth(), box.getHeight(), true);

    {
        /*  Scoped because it has to be destroyed before the pixels are read out: a Graphics keeps
            the image's context and only flushes into the image itself as it goes away, so writing
            the PNG with this still alive wrote the freshly cleared canvas -- a black picture. */
        juce::Graphics g (canvas);

        g.fillAll (juce::Colour (8, 8, 10));

        for (auto& shot : shots)
            g.drawImageAt (shot.image, shot.bounds.getX() - box.getX(), shot.bounds.getY() - box.getY());
    }

    /*  The dropdown in the dialog already committed to one of these by the extension it put on the
        name. PNG, JPEG and WebP are JUCE's own writers, compiled into juce_graphics along with
        libwebp; BMP is the 24-bit one written beside the dialog, because JUCE 9 dropped that codec
        outright. None of the four costs a DLL. The canvas is filled opaque before the panes go on
        it, which is what lets jpeg, webp and bmp be options at all - none of them has alpha to
        lose. WebP is written losslessly: at a screenshot's sharp edges and flat colours the lossy
        mode smears the spectrogram's text and gridlines, and lossless still beats PNG on size. */
    const auto extension = file.getFileExtension().toLowerCase();

    /*  JUCE 9's FileOutputStream opens with OPEN_ALWAYS and seeks to the end -- it appends to
        whatever is already there, and the flag that used to ask for a truncate is gone. Exporting
        twice to one name would leave the first picture sitting in front of the second, so the old
        file goes before the writer is handed a stream. */
    auto out = (! file.existsAsFile() || file.deleteFile()) ? file.createOutputStream() : nullptr;
    auto written = out != nullptr;

    if (written)
    {
        if (extension == ".bmp")
            written = ExportWindow::writeBitmap (canvas, *out);
        else if (extension == ".webp")
        {
            juce::WebPImageFormat webp;
            webp.setLossless (true);
            written = webp.writeImageToStream (canvas, *out);
        }
        else if (extension == ".jpg" || extension == ".jpeg")
        {
            juce::JPEGImageFormat jpeg;
            jpeg.setQuality (0.92f);
            written = jpeg.writeImageToStream (canvas, *out);
        }
        else
        {
            juce::PNGImageFormat png;
            written = png.writeImageToStream (canvas, *out);
        }
    }

    /*  _u8 rather than a bare narrow literal: juce::String(const char*) reads the bytes in the
        system's ANSI codepage, which turns a UTF-8 caption into mojibake on a Chinese Windows. */
    juce::AlertWindow::showMessageBoxAsync (written ? juce::AlertWindow::InfoIcon : juce::AlertWindow::WarningIcon,
                                            "导出频谱图"_u8,
                                            (written ? "已写出：\n"_u8 : "无法写出：\n"_u8) + file.getFullPathName());

    /*  Only after a write that actually landed, and only because the dialog was ticked for it:
        Explorer opens on the folder with the new picture picked out. */
    if (written && revealFolder)
        file.revealToUser();
}

/*  VoceVista gives no such hint, and it is worth one: the dialog's tick boxes say what will go out,
    but the picture is where the user is looking, so the panes about to be written are the ones that
    wear the colour. 整个程序窗口 takes every pane whatever the boxes say, so there nothing wears
    anything -- and the same set with the flag off is what clears the page when the dialog closes. */
void MainContentComponent::setExportHighlight (const juce::SparseSet<int>& views, bool tinted)
{
    tintedViews = views;
    tintActive = tinted;
    applyExportTint();
}

void MainContentComponent::applyExportTint()
{
    juce::Array<juce::Rectangle<int>> panes;

    if (tintActive)
    {
        /*  The strip stays visible as a component whatever the boxes say -- it simply takes no room
            with both halves switched off -- so the box is marked only where it actually paints. */
        if (tintedViews.contains (ExportWindow::keyboard) && keyboard.getWidth() > 0)
            panes.add (keyboard.getBounds());
        if (tintedViews.contains (ExportWindow::longTerm) && spectrogram.isShowing())
            panes.add (spectrogram.getBounds());
        if (tintedViews.contains (ExportWindow::shortTerm) && spectrum.isShowing())
            panes.add (spectrum.getBounds());
    }

    exportTintOverlay.panes = panes;
    exportTintOverlay.setVisible (! panes.isEmpty());
    exportTintOverlay.repaint();
}

void MainContentComponent::ExportTint::paint (juce::Graphics& g)
{
    g.setColour (juce::Colour::fromFloatRGBA (0.20f, 0.45f, 1.0f, 0.30f));

    for (auto& pane : panes)
        g.fillRect (pane);
}

void MainContentComponent::resized()
{
    auto b = getLocalBounds();

    /*  Every measure below is written against VoceVista's own 1080p screen. Windows scaling makes
        JUCE scale them for us, but a high-resolution panel left at 100% only makes the canvas
        bigger -- so the chrome grows with it here, and the three views are told before they lay
        out their own strips. */
    chrome = uiScaleFor (b.getWidth());
    keyboard.setChrome (chrome);
    spectrum.setChrome (chrome);
    spectrogram.setChrome (chrome);

    /*  Which way the instantaneous spectrum lies. The rectangle it is given does not change -- the
        pane keeps the width the settings page was told to give it -- so this is the only place the
        flag reaches the drawing. */
    spectrum.setHorizontal (workingSettings.spectrumHorizontal);

    auto toolbar = b.removeFromTop (px (toolbarHeight));
    auto status = b.removeFromBottom (px (statusHeight));

    int x = toolbar.getX() + px (6);
    auto slot = [&x, toolbar, this] (juce::Component& c, int width)
    {
        c.setBounds (x, toolbar.getY() + px (6), px (width), toolbar.getHeight() - px (12));
        x += px (width) + px (5);
    };

    /*  VoceVista's bar reads left to right: transport glyphs, the microphone and its slider, the
        loudspeaker and its slider, then the pickers. The glyphs sit on a thirty-pixel pitch and
        the icons touch their own grooves, so nothing here needs a label to be understood. */
    slot (startButton, 28);
    slot (playButton, 28);
    slot (stopButton, 28);
    slot (recordButton, 28);
    slot (endButton, 28);
    slot (loopButton, 28);

    x += px (12);
    slot (micIcon, 16);
    slot (micGainSlider, 140);

    x += px (12);
    slot (speakerIcon, 16);
    slot (playbackSlider, 140);

    x += px (12);
    slot (inputDeviceBox, 190);
    /*  The box needs room for the word as well as the tick: the caption is 监听 in Chinese and
        "Monitor" in English, and at the old 52 the tick ate everything but two characters' width,
        which drawFittedText then stacked into a column. */
    slot (monitorToggle, 86);

    slot (brightnessSlider, 110);
    slot (contrastSlider, 110);

    x += px (10);
    slot (colourMapBox, 130);
    slot (viewModeBox, 80);
    slot (profileBox, 110);

    /*  The strip already counts only the halves that are switched on, so a hidden keyboard takes no
        room and the spectrogram slides left to fill it. */
    int keyboardWidth = keyboard.stripWidth();

    /*  The share the settings page offers, but never so much that the spectrogram loses the room it
        needs to show a whole take -- the 260 below is the narrowest span its own axis and playhead
        can survive on. */
    auto room = b.getWidth() - keyboardWidth - px (260);
    int spectrumWidth = showSpectrum
        ? juce::jlimit (juce::jmin (px (240), room), room,
                        juce::roundToInt (static_cast<double> (b.getWidth())
                                          * workingSettings.spectrumPanePercent / 100.0))
        : 0;

    keyboard.setBounds (b.getX(), b.getY(), keyboardWidth, b.getHeight());
    spectrum.setBounds (b.getRight() - spectrumWidth, b.getY(), spectrumWidth, b.getHeight());
    spectrogram.setBounds (b.getX() + keyboardWidth, b.getY(),
                           b.getWidth() - keyboardWidth - spectrumWidth, b.getHeight());

    layoutFileTabs (status);

    /*  The overlay spans the whole page so its rectangles are in the same coordinates the panes
        report, and it has to stay the last child or a pane painted after it would hide the mark. */
    exportTintOverlay.setBounds (getLocalBounds());
    exportTintOverlay.toFront (false);
    applyExportTint();
}

void MainContentComponent::paint (juce::Graphics& g)
{
    g.fillAll (panelBackground());

    g.setColour (toolbarBackground());
    g.fillRect (getLocalBounds().withHeight (px (toolbarHeight)));

    g.setColour (juce::Colour::fromFloatRGBA (0.85f, 0.85f, 0.87f, 1.0f));
    g.fillRect (getLocalBounds().withY (px (toolbarHeight)).withHeight (1));

    auto status = getLocalBounds().withY (getHeight() - px (statusHeight)).withHeight (px (statusHeight));
    g.setColour (toolbarBackground());
    g.fillRect (status);

    g.setColour (juce::Colours::black);
    g.setFont (static_cast<float> (12.0 * chrome));

    auto position = analysisEngine.getPositionSeconds();
    auto minutes = static_cast<int> (position) / 60;
    auto seconds = position - minutes * 60.0;

    g.drawText (juce::String::formatted ("Time:  %d:%05.2fm", minutes, seconds),
                status.withLeft (status.getWidth() - px (170)).withWidth (px (160)),
                juce::Justification::centredRight, false);

    /*  A recording has no name until it is saved, and no tab either, so the strip is where the user
        can see which document the microphone is pointed at. */
    if (fileTabs.isEmpty() && analysisEngine.canStartLive())
    {
        auto savedName = analysisEngine.getRecordingFile().getFileName();

        /*  The name alone, exactly as a file tab would show it: the suggestion the save dialog
            offered already begins with "录音", so a prefix here only says it twice. */
        g.drawText (savedName.isNotEmpty() ? savedName + (analysisEngine.isLive() ? " （正在录）"_u8 : juce::String())
                                           : (analysisEngine.isLive() ? "未命名录音：正在录"_u8
                                                                      : "未命名录音：可按录音"_u8),
                    status.withLeft (8).withWidth (status.getWidth() - 190),
                    juce::Justification::centredLeft, false);
    }
}

//==============================================================================
MainWindow::MainWindow()
    : DocumentWindow ("VocalSpectrum", panelBackground(),
                      static_cast<int> (juce::DocumentWindow::TitleBarButtons::allButtons), true),
      content (new MainContentComponent (engine))
{
    setUsingNativeTitleBar (true);
    setMenuBar (this, 24);

    setContentOwned (content, true);
    setResizable (true, this);
    setResizeLimits (1100, 600, 6000, 4000);
    centreWithSize (1600, 900);
    setVisible (true);

    /*  VoceVista opens maximised, and the analysis panes only really fill the screen that way.
        1600x900 stays as the geometry the restore button falls back to. JUCE has no wrapper for
        the maximised state, so this is the shell's own ShowWindow. */
    if (auto* hwnd = reinterpret_cast<HWND> (getWindowHandle()))
        ShowWindow (hwnd, SW_MAXIMIZE);

    lastOpenFolder = juce::File (getSetting ("lastOpenFolder"));
    recentFiles = recentFilesFromSettings();

    /*  Left running on its own thread: the driver list and the first device open take seconds,
        and a "Loading..." window only gets painted if the message thread is free to paint it. */
    engine.initialiseDevicesAsync();
    engine.fileLoadFailed = [this] (const juce::File& file, juce::String error)
    {
        content->forgetFileTab (file);
        juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon, "打开失败"_u8, error);
    };
    content->openFileRequested = [this] (const juce::File& file)  { openFile (file); };
    content->editMenuRequested = [this]  { showEditMenu (content->getSpectrogram()); };
    content->guardUnsavedRecording = [this] (std::function<void()> proceed)
                                     { askAboutUnsavedRecording (std::move (proceed)); };
    content->refreshState();

    /*  Opt-in, and read the way 语言 is: it says what this start should do, so it is looked at once
        here and never again. The files then arrive through the timer, one per finished pass. */
    if (getSetting ("session.restoreOnStart", "0") == "1")
        content->queueSessionRestore();
}

MainWindow::~MainWindow()
{
    /*  The window owns the content, so it must go before the engine it points at. */
    setContentOwned (nullptr, false);
    content = nullptr;

    engine.shutdown();
}

void MainWindow::closeButtonPressed()
{
    /*  Closing the window is the one way out that used to skip the question, so a take nobody saved
        was simply gone. It asks now, and the session is written on the way out either way: the tabs
        and their playheads are the session, and by the time the destructor runs the engine has
        already been shut down. */
    askAboutUnsavedRecording ([this]
                              {
                                  content->saveOpenSession();
                                  juce::JUCEApplication::getInstance()->quit();
                              });
}

namespace
{
    /*  The bar titles are translated, so "File" is only one spelling of what the user may be
        looking at. The submenu bodies are picked by the position they were listed in instead of
        by the name, which keeps them working whichever language the app started in.

        Settings is a position of its own rather than an item inside Tools: VoceVista buries it two
        levels deep and the user asked for one. It is also the one bar entry that is not a menu --
        MainWindow installs a mouse listener on the bar and opens the dialog on the press, so the
        name is written in both languages and never translated. */
    enum MenuBarIndex
    {
        barFile = 0, barEdit, barView, barFilters, barSettings, barHelp
    };

    /*  Both languages in one string, and deliberately not in the mapping tables: it is a title that
        means the same thing whichever language the app is in. fromUTF8 rather than _u8 because _u8
        would look the string up, and a narrow literal would not be read as UTF-8 at all -- the bar
        would then wear mojibake, which is exactly what it did the first time. */
    const juce::String settingsBarTitle = juce::String::fromUTF8 ("设置 Settings");
}

bool MainWindow::keyPressed (const juce::KeyPress& key)
{
    /*  The keys the File menu advertises go through the menu's own answer, so a shortcut and a click
        cannot grow into doing different things -- the guard an unsaved recording puts in front of
        replacing it included. Each one carries the same condition the item is enabled by, because a
        shortcut that saves audio which is not there is worse than the item being greyed. */
    if (openShortcut.matches (key))
    {
        menuItemSelected (fileOpen, 0);
        return true;
    }

    if (saveShortcut.matches (key) && engine.hasRecordingAudio())
    {
        menuItemSelected (fileSaveRecording, 0);
        return true;
    }

    if (saveAsShortcut.matches (key) && (engine.hasFile() || engine.hasRecordingAudio()))
    {
        menuItemSelected (fileSaveAs, 0);
        return true;
    }

    if (exportShortcut.matches (key) && engine.hasFile())
    {
        menuItemSelected (fileExport, 0);
        return true;
    }

    if (newRecordingShortcut.matches (key))
    {
        menuItemSelected (fileNewRecording, 0);
        return true;
    }

    /*  The two closing keys carry the same condition as the items, so a Ctrl+W with nothing open
        does nothing rather than closing a document that is not there. */
    if (closeShortcut.matches (key) && (engine.hasFile() || engine.hasRecordingSession()))
    {
        menuItemSelected (fileCloseCurrent, 0);
        return true;
    }

    if (closeAllShortcut.matches (key)
        && (engine.hasFile() || engine.hasRecordingSession() || content->getNumFileTabs() > 0))
    {
        menuItemSelected (fileCloseAll, 0);
        return true;
    }

    /*  The edit and marker keys go through the same answers the menu gives, and carry the same
        condition the item is enabled by -- a shortcut that cut into a read-only document would be
        the one way round the rule the greyed item states. */
    const struct { const MenuShortcut& shortcut; int itemId; } editKeys[] =
    {
        { cutShortcut,            editCut },
        { copyShortcut,           editCopy },
        { pasteShortcut,          editPaste },
        { selectAllShortcut,      markersSelectAll },
        { deleteSelectionShortcut, editDeleteSelection },
        { deleteAllShortcut,      editDeleteAll },
        { clearMarkersShortcut,   markersClear },
        { cropShortcut,           editCrop },
        { markerStartShortcut,    markersStart },
        { markerEndShortcut,      markersEnd },
        { selectVisibleShortcut,  markersSelectVisible }
    };

    for (const auto& entry : editKeys)
        if (entry.shortcut.matches (key) && editItemEnabled (entry.itemId))
        {
            menuItemSelected (entry.itemId, barEdit);
            return true;
        }

    /*  VoceVista's five transport keys, run through the same actions as the toolbar buttons. They
        are not menu items, so nothing advertises them but the buttons' own tooltips -- which is why
        the tooltip text and these branches name the same keys. */
    const auto code = key.getKeyCode();
    const auto mods = key.getModifiers();

    if (mods == juce::ModifierKeys::noModifiers && code == juce::KeyPress::homeKey)
    {
        content->goToStart();
        return true;
    }

    if (mods == juce::ModifierKeys::noModifiers && code == juce::KeyPress::endKey)
    {
        content->goToEnd();
        return true;
    }

    if (mods == juce::ModifierKeys::ctrlModifier && code == 'R')
    {
        content->toggleRecord();
        return true;
    }

    if (mods == juce::ModifierKeys::noModifiers && code == juce::KeyPress::spaceKey)
    {
        /*  One key for both transports, exactly as VoceVista's Tools menu has it: space stops the
            take or the playback, and plays when neither is running. Recording is started only by
            Ctrl+space, so a stray space can never begin writing over a take. */
        if (engine.isLive() || engine.isTransportPlaying())
            content->stopTransport();
        else
            content->togglePlay();

        return true;
    }

    return false;
}

juce::StringArray MainWindow::getMenuBarNames()
{
    return { "File"_u8, "Edit & Markers"_u8, "View"_u8, "Filters"_u8,
             settingsBarTitle, "Help"_u8 };
}

/*  One answer for "may this be done right now", asked by the menu, by the right click and by the
    keyboard alike -- a shortcut that runs an item the menu has greyed would be the one way round
    the read-only rule. */
bool MainWindow::editItemEnabled (int itemId) const
{
    const auto canEdit = engine.canEditAudio();
    const auto hasRegion = engine.hasRegion();
    const auto hasAudio = engine.getDurationSeconds() > 0.0;

    switch (itemId)
    {
        case editToggleEditable:      return engine.hasFile() || engine.hasRecordingSession();
        case editCut:                 return hasRegion && canEdit;
        case editCopy:                return engine.canCopyRegion();
        case editPaste:               return engine.hasClipboardAudio() && canEdit;
        case editDeleteSelection:     return hasRegion && canEdit;
        case editDeleteAll:           return canEdit && hasAudio;
        case editCrop:                return hasRegion && canEdit;
        case markersSelectVisible:    return hasAudio;
        case markersSelectAll:        return hasAudio;
        case markersClear:            return engine.getMarkerStart() >= 0.0 || engine.getMarkerEnd() >= 0.0;
        case markersCopy:             return hasRegion;

        default:                      return true;
    }
}

void MainWindow::addEditMenuItems (juce::PopupMenu& menu)
{
    /*  The document's own state, and the first thing in the menu because it is what decides
        whether the microphone may write on what is on screen at all. The text says which of the
        two it is now and what a click would make it, so the menu never has to be read twice. */
    const auto hasFile = engine.hasFile();

    menu.addItem (editToggleEditable,
                  engine.isDocumentEditable()
                      ? (hasFile ? "当前音频文件为可修改模式(点击变为只读)"_u8
                                 : "当前录音文件为可修改模式(点击变为只读)"_u8)
                      : (hasFile ? "当前音频文件为只读模式(点击变为可修改)"_u8
                                 : "当前录音文件为只读模式(点击变为可修改)"_u8),
                  editItemEnabled (editToggleEditable), false);
    menu.addSeparator();

    /*  Everything that changes the audio is dimmed on a read-only document, and 复制 is not,
        because copying only reads: that is what lets a selection be carried out of a file
        nobody may touch and into a document that may be written on. */
    menu.addItem (editCut, menuLabel ("剪切"_u8, cutShortcut), editItemEnabled (editCut));
    menu.addItem (editCopy, menuLabel ("复制"_u8, copyShortcut), editItemEnabled (editCopy));
    menu.addItem (editPaste, menuLabel ("粘贴"_u8, pasteShortcut), editItemEnabled (editPaste));
    menu.addItem (editDeleteSelection, menuLabel ("删除所选区域"_u8, deleteSelectionShortcut),
                  editItemEnabled (editDeleteSelection));
    menu.addItem (editDeleteAll, menuLabel ("删除全部"_u8, deleteAllShortcut),
                  editItemEnabled (editDeleteAll));
    menu.addItem (editCrop, menuLabel ("裁剪-只保留所选区域"_u8, cropShortcut),
                  editItemEnabled (editCrop));

    menu.addSeparator();
    menu.addItem (markersStart, menuLabel ("添加区域开始标记"_u8, markerStartShortcut));
    menu.addItem (markersEnd, menuLabel ("添加区域结束标记"_u8, markerEndShortcut));
    menu.addItem (markersSelectVisible, menuLabel ("选择可视区域"_u8, selectVisibleShortcut),
                  editItemEnabled (markersSelectVisible));
    menu.addItem (markersSelectAll, menuLabel ("全选(整个音频文件)"_u8, selectAllShortcut),
                  editItemEnabled (markersSelectAll));
    menu.addItem (markersClear, menuLabel ("清除标记"_u8, clearMarkersShortcut),
                  editItemEnabled (markersClear));
    menu.addSeparator();
    menu.addItem (markersCopy, "复制所选区域到新音频文件"_u8, editItemEnabled (markersCopy));
}

void MainWindow::showEditMenu (juce::Component& target)
{
    juce::PopupMenu menu;
    addEditMenuItems (menu);

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&target).withMousePosition(),
                        [this] (int result)
                        {
                            if (result != 0)
                                menuItemSelected (result, barEdit);
                        });
}

juce::PopupMenu MainWindow::getMenuForIndex (int index, const juce::String&)
{
    juce::PopupMenu menu;
    switch (index)
    {
    case barFile:
    {
        menu.addItem (fileOpen, menuLabel ("打开音频文件…"_u8, openShortcut), true, false);

        /*  VoceVista keeps its recent files under the open item, and so here: the list is the
            quickest way back to the take that was just being worked on. */
        addRecentFiles (menu);

        /*  VoceVista never records onto an opened file: the microphone only has somewhere to go
            once the user creates a recording, which starts out empty. Same protection as the
            record button being off -- an accidental click should not be able to touch a file. */
        menu.addSeparator();
        menu.addItem (fileNewRecording, menuLabel ("新建录音文件"_u8, newRecordingShortcut));
        /*  A document that has a file of its own is saved back into it, so the item says so and
            asks for nothing: the path was chosen once, when the file was opened or when the take
            was first written out. Only a take that has never been written anywhere still needs a
            name, and only that one keeps the dialog. */
        menu.addItem (fileSaveRecording,
                      engine.getDocumentFile().existsAsFile() ? menuLabel ("保存音频文件"_u8, saveShortcut)
                                                              : menuLabel ("保存录音为…"_u8, saveShortcut),
                      engine.hasRecordingAudio());

        /*  另存为 covers the other half: an opened file goes to the same three writers, which is also
            the only way to reach the AAC encoder without a microphone. */
        menu.addItem (fileSaveAs, menuLabel ("另存为…"_u8, saveAsShortcut), engine.hasFile() || engine.hasRecordingAudio());

        /*  With several files open, a single "关闭" could only mean one of two things, so both
            are on the menu and the user picks. A recording is a document too, and the only one
            there is when no file was opened -- the strip has no tab to close on its own. */
        auto mayClose = engine.hasFile() || engine.hasRecordingSession();
        menu.addSeparator();
        menu.addItem (fileCloseCurrent, menuLabel ("关闭当前文件"_u8, closeShortcut), mayClose);
        menu.addItem (fileCloseAll, menuLabel ("关闭全部文件"_u8, closeAllShortcut), mayClose || content->getNumFileTabs() > 0);

        menu.addSeparator();
        menu.addItem (fileExport, menuLabel ("导出频谱图…"_u8, exportShortcut), engine.hasFile());
        menu.addSeparator();
        menu.addItem (fileQuit, "退出"_u8);
        break;
    }
    case barEdit:
        addEditMenuItems (menu);
        break;
    case barView:
    {
        menu.addItem (viewToggleKeyboard, "钢琴键盘"_u8, true, content->isKeyboardShown());
        menu.addItem (viewToggleFrequencyScale, "频率刻度"_u8, true, content->isFrequencyScaleShown());
        menu.addItem (viewToggleSpectrum, "瞬时频谱面板"_u8, true, content->isSpectrumShown());
        /*  Greyed while the pane it belongs to is switched off, rather than answering a click that
            would change nothing the user can see. */
        menu.addItem (viewToggleIntensityScale, "音量状态栏"_u8, content->isSpectrumShown(),
                      content->isIntensityScaleShown());
        menu.addSeparator();
        menu.addItem (viewFitFile, "适应整个文件"_u8, engine.hasFile());
        menu.addItem (viewZoomIn, "放大时间轴"_u8);
        menu.addItem (viewZoomOut, "缩小时间轴"_u8);
        break;
    }
    case barFilters:
    {
        /*  VoceVista's Filters, reduced to what this app can do with them: the one item adds a band,
            the band is then dragged across the long-term view, and up to three of them can be
            standing at once. There is deliberately no dialog for it -- the picture is the control,
            and it is the only place the frequency axis is big enough to aim at. */
        menu.addItem (filtersAdd, "增加滤波器"_u8,
                      engine.getFilterCount() < AnalysisEngine::maxPlaybackFilters
                          && ! content->isAwaitingFilterDrag());

        for (int i = 0; i < engine.getFilterCount(); ++i)
            menu.addItem (filtersToggleFirst + i,
                          "滤波器"_u8 + " " + juce::String (i + 1) + ": "
                              + juce::String (juce::roundToInt (engine.getFilterLowHz (i))) + "-"
                              + juce::String (juce::roundToInt (engine.getFilterHighHz (i))) + " Hz",
                          true, engine.isFilterOn (i));

        menu.addSeparator();
        menu.addItem (filtersReset, "重置所有滤波器"_u8, engine.getFilterCount() > 0);
        break;
    }
    case barSettings:
        /*  The same hardcoded bilingual text as the title above it, so one word is doing both jobs
            whatever language the rest of the bar is wearing. */
        menu.addItem (settingsOpen, settingsBarTitle);
        break;
    case barHelp:
    {
        menu.addItem (helpAbout, "关于 VocalSpectrum"_u8);
        break;
    }
    }

    return menu;
}

void MainWindow::menuItemSelected (int itemId, int)
{
    /*  The recent entries are numbered by their position in the list, so the answer is an offset
        rather than an id off the enum -- and a list that has moved underneath an open menu is the
        one way this can point past the end. */
    if (itemId >= recentFileFirst && itemId - recentFileFirst < recentFiles.size())
    {
        const juce::File file (recentFiles[itemId - recentFileFirst]);

        if (file.existsAsFile())
            prepareToOpenFile ([this, file] { openFile (file); });

        return;
    }

    switch (itemId)
    {
        case fileOpen:
            prepareToOpenFile ([this] { chooseFilesToOpen(); });
            break;

        case fileNewRecording:
            askAboutUnsavedRecording ([this] { startNewRecording(); });
            break;

        case fileSaveRecording:
            saveRecording();
            break;

        case fileSaveAs:
            saveCopy();
            break;

        case fileCloseCurrent:
            /*  A recording with no tab of its own has only this item to put it away, and closing it
                is the one place audio can be thrown away without an open replacing it, so it asks
                first. A take that does have a tab -- the file it was made out of, or the file it
                was saved as -- goes through that tab instead, so the strip loses the tab along with
                the document rather than leaving a tab that stands for nothing. */
            if (engine.hasFile())
                content->closeFileTab (engine.getCurrentFile());
            else if (engine.hasRecordingSession())
            {
                const auto shown = engine.getTakeOriginFile().existsAsFile() ? engine.getTakeOriginFile()
                                                                            : engine.getRecordingFile();

                if (shown.existsAsFile())
                    content->closeFileTab (shown);
                else
                    askAboutUnsavedRecording ([this] { engine.closeRecording(); });
            }
            break;

        case fileCloseAll:
            askAboutUnsavedRecording ([this]
                                      {
                                          engine.closeRecording();
                                          content->closeAllFileTabs();
                                      });
            break;

        case fileQuit:
            closeButtonPressed();
            break;

        case fileExport:
            showExport();
            break;

        case editToggleEditable:
            engine.setDocumentEditable (! engine.isDocumentEditable());
            break;

        case viewToggleKeyboard:
            content->setShowKeyboard (! content->isKeyboardShown());
            break;

        case viewToggleFrequencyScale:
            content->setShowFrequencyScale (! content->isFrequencyScaleShown());
            break;

        case viewToggleSpectrum:
            content->setShowSpectrum (! content->isSpectrumShown());
            break;

        case viewToggleIntensityScale:
            content->setShowIntensityScale (! content->isIntensityScaleShown());
            break;

        case viewFitFile:
            content->fitWholeFile();
            break;

        case viewZoomIn:
            content->zoomTimeAxis (true);
            break;

        case viewZoomOut:
            content->zoomTimeAxis (false);
            break;

        case filtersAdd:
            content->awaitFilterDrag();
            break;

        case filtersReset:
            engine.clearFilters();
            break;

        case markersStart:
            engine.setMarkerStartAtCursor();
            break;

        case markersEnd:
            engine.setMarkerEndAtCursor();
            break;

        case markersSelectVisible:
        {
            /*  The window can be zoomed out past the ten seconds the long-term view opens at, and a
                region longer than that is not what 选择可视区域 means. */
            auto& view = content->getSpectrogram();
            const auto origin = view.getViewOriginSeconds();
            engine.selectRange (origin, origin + juce::jmin (view.getVisibleSeconds(), 10.0));
            break;
        }

        case markersSelectAll:
            engine.selectAll();
            break;

        case editCut:
            if (auto error = engine.cutSelection(); ! error.isEmpty())
                juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon, "剪切"_u8, error);
            break;

        case editCopy:
            if (auto error = engine.copySelection(); ! error.isEmpty())
                juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon, "复制"_u8, error);
            break;

        case editPaste:
            if (auto error = engine.pasteAtCursor(); ! error.isEmpty())
                juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon, "粘贴"_u8, error);
            break;

        case editDeleteSelection:
            if (auto error = engine.deleteSelection(); ! error.isEmpty())
                juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon, "删除所选区域"_u8, error);
            break;

        case editDeleteAll:
            confirmDeleteAll();
            break;

        case editCrop:
            if (auto error = engine.cropToSelection(); ! error.isEmpty())
                juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon,
                                                        "裁剪-只保留所选区域"_u8, error);
            break;

        case markersClear:
            engine.clearMarkers();
            break;

        case markersCopy:
            content->copyRegionToNewFile();
            break;

        case settingsOpen:
            showSettings();
            break;

        case helpAbout:
            showAbout();
            break;

        default:
            /*  The band items are numbered by position the same way the recent files are, and their
                answer is the tick: which of the bands are actually heard is the one thing worth
                switching from the menu, and the reason a dimmed band stays on the picture. */
            if (itemId >= filtersToggleFirst && itemId - filtersToggleFirst < engine.getFilterCount())
            {
                const auto i = itemId - filtersToggleFirst;
                engine.setFilterOn (i, ! engine.isFilterOn (i));
            }
            break;
    }
}

void MainWindow::chooseFilesToOpen()
{
    /*  isDirectory rather than exists: the folder may be gone, on an offline share, or the
        path may have been edited into something meaningless, and a plain exists() would
        also accept a file that happens to have taken the folder's old name. */
    auto startFolder = lastOpenFolder.isDirectory() ? lastOpenFolder
                                                    : juce::File::getSpecialLocation (juce::File::userHomeDirectory);

    chooser.reset (new juce::FileChooser ("打开音频文件"_u8, startFolder, audioFileWildcard()));
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                            | juce::FileBrowserComponent::canSelectMultipleItems,
                          [this] (const juce::FileChooser& fc)
                          {
                              auto selected = fc.getResults();

                              /*  Every file picked gets a tab; the last one opened is the one on
                                  screen, because loadFile replaces the analysis of the previous. */
                              for (auto& file : selected)
                                  if (file.existsAsFile())
                                      openFile (file);
                          });
}

/*  Dots instead of colons, because a Windows file name can hold neither. */
static juce::String recordingSuggestion()
{
    return "录音 "_u8 + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H.%M.%S");
}

void MainWindow::startNewRecording()
{
    engine.createNewRecording();

    currentRecordingSuggestion = recordingSuggestion();
    content->beginRecordingTab (currentRecordingSuggestion + ".wav");

    /*  The tabs stay where they were. They used to be thrown away on the reasoning that a tab one
        click from loading a file over an unsaved recording was the danger -- but losing every file
        the user had open was the worse danger, and the click now asks the same question 打开 asks
        before it replaces anything. The recording is on screen; the file tabs are not marked active,
        because no file is -- the recording's own tab is. */
}

void MainWindow::saveRecording()
{
    /*  保存音频文件: the document already has a file of its own, so it is written straight back
        into it. Nothing is asked -- asking again would only offer to overwrite the file the user
        already named. */
    if (auto own = engine.getDocumentFile(); own.existsAsFile())
    {
        const auto error = engine.saveRecordingTo (own);

        if (! error.isEmpty())
            juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon, "保存失败"_u8, error);
        else
            content->sizeWindowForDocument();

        return;
    }

    auto startFolder = lastOpenFolder.isDirectory() ? lastOpenFolder
                                                    : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);

    /*  A recording has no name of its own, so the dialog offers the moment it was made -- the same
        name the tab has been showing since 新建录音文件, not a fresh timestamp that would leave the
        strip and the dialog calling the take two different things. */
    const auto suggestion = (currentRecordingSuggestion.isNotEmpty() ? currentRecordingSuggestion
                                                                      : recordingSuggestion()) + ".wav";

   #if JUCE_WINDOWS
    juce::String chosenExtension;
    auto dest = askForRecordingFile (static_cast<HWND> (getWindowHandle()), startFolder, suggestion,
                                     "保存录音"_u8, chosenExtension);

    if (writeAudioTo (dest, chosenExtension))
        content->sizeWindowForDocument();
   #else
    chooser.reset (new juce::FileChooser ("保存录音"_u8, startFolder.getChildFile (suggestion),
                                          "*.wav;*.flac;*.m4a"));
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                            | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& fc)
                          {
                              if (writeAudioTo (fc.getResult(), "wav"_u8))
                                  content->sizeWindowForDocument();
                          });
   #endif
}

void MainWindow::saveCopy()
{
    auto startFolder = lastOpenFolder.isDirectory() ? lastOpenFolder
                                                    : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);

    /*  An opened file keeps its own name, so only the type has to be chosen again; a recording has
        no name and falls back on the same timestamp 保存录音为… offers. */
    const auto opened = engine.getCurrentFile();
    auto suggestion = (opened.getFileNameWithoutExtension().isNotEmpty()
                        ? opened.getFileNameWithoutExtension() : recordingSuggestion()) + ".wav";

   #if JUCE_WINDOWS
    juce::String chosenExtension;
    auto dest = askForRecordingFile (static_cast<HWND> (getWindowHandle()), startFolder, suggestion,
                                     "另存为"_u8, chosenExtension);
    writeAudioTo (dest, chosenExtension);
   #else
    chooser.reset (new juce::FileChooser ("另存为"_u8, startFolder.getChildFile (suggestion),
                                          "*.wav;*.flac;*.m4a"));
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                            | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& fc)  { writeAudioTo (fc.getResult(), "wav"_u8); });
   #endif
}

bool MainWindow::writeAudioTo (const juce::File& dest, const juce::String& extensionOfChosenType)
{
    if (dest.getFullPathName().isEmpty())
        return false;

    /*  A name typed without an extension belongs to whichever type the dialog had selected, not to
        the default one the suggestion was built with. */
    auto target = dest.getFileExtension().isEmpty() && extensionOfChosenType.isNotEmpty()
                    ? dest.withFileExtension (extensionOfChosenType) : dest;

    if (auto error = engine.saveCopyTo (target); ! error.isEmpty())
    {
        juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon,
                                                "保存失败"_u8, error);
        return false;
    }

    lastOpenFolder = target.getParentDirectory();
    setSetting ("lastOpenFolder", lastOpenFolder.getFullPathName());

    /*  From here the file's own name is the recording's name: the tab picks it up off the engine's
        state change, and the next save offers it back rather than a second timestamp. */
    currentRecordingSuggestion = target.getFileNameWithoutExtension();

    return true;
}

void MainWindow::askAboutUnsavedRecording (std::function<void()> proceed)
{
    const bool activeUnsaved = engine.hasRecordingSession() && engine.hasUnsavedRecording();
    const bool stashedUnsaved = engine.hasStashedRecording() && engine.hasUnsavedStashedRecording();

    if (! activeUnsaved && ! stashedUnsaved)
    {
        proceed();
        return;
    }

    const auto seconds = activeUnsaved ? engine.getRecordingSeconds()
                                       : engine.getStashedRecordingSeconds();

    /*  Replacing the document is the one way a recording gets thrown away by accident, which is
        the same rule the record button follows: nothing the user meant for a file may quietly cost
        them the audio the microphone just gave. */
    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                    .withIconType (juce::AlertWindow::WarningIcon)
                                    .withTitle ("录音还没保存"_u8)
                                    .withMessage ("这段录音有 "_u8 + juce::String (seconds, 1)
                                                    + " 秒，还没保存。继续的话它就没了。"_u8)
                                    .withButton ("保存"_u8, 2)
                                    .withButton ("丢弃并继续"_u8, 1)
                                    .withButton ("取消"_u8, 0),
                                  [this, proceed] (int result)
                                  {
                                      /*  Saving first is the answer that costs nothing: the take is
                                          written out and what the user asked for then goes ahead. A
                                          cancelled save -- or a microphone that is still running,
                                          which would leave the tail unwritten -- leaves the question
                                          standing instead, so nothing is thrown away by a click
                                          that meant to keep it. */
                                      if (result == 2)
                                      {
                                          /*  The save dialog is a modal loop of its own, and the alert
                                              is only torn down once this callback has returned --
                                              so asking for a name from in here leaves the alert
                                              standing over whatever comes next. Let it go first. */
                                          juce::MessageManager::callAsync ([this, proceed]
                                          {
                                              if (engine.hasStashedRecording() && ! engine.hasRecordingSession())
                                                  engine.restoreStashedRecording();

                                              saveRecording();

                                              if (! engine.hasUnsavedRecording()
                                                  && ! engine.hasUnsavedStashedRecording()
                                                  && proceed)
                                                  proceed();
                                          });

                                          return;
                                      }

                                      if (result == 1 && proceed)
                                      {

                                          if (engine.hasRecordingSession())
                                              engine.closeRecording();

                                          if (engine.hasStashedRecording())
                                              engine.discardStashedRecording();

                                          proceed();
                                      }
                                  });
}

void MainWindow::confirmDeleteAll()
{
    /*  The one edit that cannot be taken back by doing the opposite, and the only one that takes the
        whole document with it, so it asks first. Nothing is saved at this point either way: the take
        only exists in memory until 保存录音为… writes it. */
    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                    .withIconType (juce::AlertWindow::WarningIcon)
                                    .withTitle ("删除全部"_u8)
                                    .withMessage ("整个音频文件的内容都会被删掉，这一步不能撤销。确定吗？"_u8)
                                    .withButton ("删除"_u8, 1)
                                    .withButton ("取消"_u8, 0),
                                  [this] (int result)
                                  {
                                      if (result != 1)
                                          return;

                                      if (auto error = engine.deleteAllAudio(); ! error.isEmpty())
                                          juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon,
                                                                                  "删除全部"_u8, error);
                                  });
}

/*  The list is a way back to a take, not a catalogue: newest at the front, one entry per file, and
    the oldest dropped once twenty are in. Rewritten whole rather than patched, because the order is
    the only thing it carries. */
void MainWindow::rememberRecentFile (const juce::File& file)
{
    const auto path = file.getFullPathName();

    juce::StringArray kept;

    for (auto& existing : recentFiles)
        if (juce::File (existing).getFullPathName().equalsIgnoreCase (path))
            continue;
        else if (kept.size() < maxRecentFiles - 1)
            kept.add (existing);

    kept.insert (0, path);
    recentFiles = kept;

    setSetting ("recentFiles", recentFiles.joinIntoString ("|"));
}

void MainWindow::addRecentFiles (juce::PopupMenu& menu) const
{
    if (recentFiles.isEmpty())
        return;

    juce::PopupMenu recent;

    for (int i = 0; i < recentFiles.size(); ++i)
    {
        const juce::File file (recentFiles[i]);

        /*  A file that has gone stays on the list, greyed: silently dropping it would move every
            entry under it, and the one the user was aiming at would arrive under his cursor as a
            different file. */
        recent.addItem (recentFileFirst + i, file.getFullPathName(), file.existsAsFile());
    }

    menu.addSubMenu ("最近打开的音频文件"_u8, recent);
}

void MainWindow::prepareToOpenFile (std::function<void()> proceed)
{
    if (content->hasPreservableRecording())
    {
        proceed();
        return;
    }

    askAboutUnsavedRecording (std::move (proceed));
}

void MainWindow::openFile (const juce::File& file)
{
    const bool hadStash = engine.hasStashedRecording();
    const bool stashedNow = ! hadStash && content->preserveRecordingForAnotherFile();

    juce::String error;

    if (! engine.loadFile (file, error))
    {
        if (stashedNow)
            engine.restoreStashedRecording();

        juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon, "打开失败"_u8, error);
        return;
    }

    /*  Remembered before the folder is taken from it, because a file that could not be opened is
        not one the user will want to find in this list tomorrow. */
    rememberRecentFile (file);

    lastOpenFolder = file.getParentDirectory();
    setSetting ("lastOpenFolder", lastOpenFolder.getFullPathName());

    content->fileWasOpened (file);
}

//==============================================================================
bool MainWindow::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& path : files)
        if (hasAudioExtension (juce::File (path)))
            return true;

    return false;
}

void MainWindow::filesDropped (const juce::StringArray& files, int, int)
{
    juce::StringArray accepted;

    for (auto& path : files)
    {
        auto file = juce::File (path);

        if (file.existsAsFile() && hasAudioExtension (file))
            accepted.add (path);
    }

    /*  Dropping a file is just an open from the side, so it keeps an unsaved recording tab too. */
    prepareToOpenFile ([this, accepted]
                       {
                           for (auto& path : accepted)
                               openFile (juce::File (path));
                       });
}

void MainWindow::openSettingsPage()
{
    showSettings();
}

void MainWindow::refreshSettingsPage()
{
    /*  Only a page that is actually open: a closed one reads the settings again when showSettings
        opens it, and re-reading a hidden page would do nothing but discard edits somebody left typed
        in it -- which the visible one has to accept, because the toolbar just changed the numbers
        it is showing. */
    if (settingsWindow != nullptr && settingsWindow->isVisible())
        settingsWindow->refreshFromSettings();
}

void MainWindow::showSettings()
{
    if (settingsWindow == nullptr)
    {
        settingsWindow.reset (new SettingWindow (this));

        settingsWindow->onApply = [this] (const FrequencyScaleSettings& scale, const AnalyzerSettings& analyzer,
                                          int spectrumPanePercent, int contrastDb, int analysisThreadLimit,
                                          bool spectrumHorizontal, bool pitchLineVisible,
                                          juce::Colour pitchLineColour, double recordingSampleRate)
        {
            content->applySettings (scale, analyzer, spectrumPanePercent, contrastDb, analysisThreadLimit,
                                    spectrumHorizontal, pitchLineVisible, pitchLineColour,
                                    recordingSampleRate);
        };
    }

    settingsWindow->refreshFromSettings();
    settingsWindow->setVisible (true);
    settingsWindow->toFront (true);
}

void MainWindow::showExport()
{
    /*  VoceVista opens on the current recording's own folder and names the picture after it; the
        file on screen is the nearest thing this app has to that, and both are re-read on every
        opening because the tab under the playhead may have changed since. */
    const auto current = engine.getCurrentFile();
    const auto folder = current.getParentDirectory().isDirectory() ? current.getParentDirectory()
                                                                   : lastOpenFolder;
    /*  The name field holds the stem only; the extension is the dropdown's to say. VoceVista's
        picture names carry the moment they were taken, and so do these: the stem of the file on
        screen, then the playhead, so a comparison set from one take sorts into order by name
        instead of overwriting itself. */
    const auto stamp = ExportWindow::cursorStamp (engine.getPositionSeconds ());
    const auto suggested = (current.existsAsFile() ? current.getFileNameWithoutExtension()
                                                   : folder.getFileName())
                           + "_" + stamp;

    if (exportWindow == nullptr)
    {
        exportWindow.reset (new ExportWindow (this, folder, suggested));

        exportWindow->onExport = [this] (const juce::File& file, const juce::SparseSet<int>& views,
                                         bool wholeWindow, bool revealFolder)
        {
            content->writeScreenshot (file, views, wholeWindow, revealFolder);
            exportWindow->setVisible (false);
        };

        exportWindow->onSelectionChanged = [this] (const juce::SparseSet<int>& views, bool tinted)
        {
            content->setExportHighlight (views, tinted);
        };
    }
    else
        exportWindow->setTargets (folder, suggested);

    exportWindow->setAvailableViews (content->isKeyboardShown(), content->isSpectrumShown());
    exportWindow->setVisible (true);
    exportWindow->toFront (true);

    /*  The tint goes on the way in as well as on every change: a dialog that was already visible
        reports no change of visibility when it is only raised, and the page would then be wearing
        whatever the last session left on it. */
    exportWindow->updateSelection();
}

void MainWindow::showAbout()
{
    /*  The version is asked for rather than written again: the one in Main.cpp is what the
        executable's own version resource carries, and a second copy here would be a number that
        quietly stops agreeing with it. */
    const auto version = juce::JUCEApplication::getInstance() != nullptr
                           ? juce::JUCEApplication::getInstance()->getApplicationVersion()
                           : juce::String();

    // Adjacent literals would concatenate into one before _u8 runs, and no mapping key holds the
    // whole paragraph -- hence the +, which keeps each line its own lookup.
    const juce::String message =
        "用 JUCE 9 复刻 VoceVista 的核心分析功能：\n"_u8
        + "实时频谱 / 音高追踪 (YIN) / 文件声谱图。\n\n"_u8
        + "设置项目见菜单栏的\"设置 Settings\"。"_u8 + "\n"
        + "VoceVista 官网：www.sygyt.com"_u8 + "\n\n"
        + "版本"_u8 + " " + version + "\n"
        + "开发 Agent：Qoder（主要模型 Qwen3.8-Flash）"_u8;

    /*  AlertWindow lays its own message out at the width it guessed from the string's square root
        before any custom component is seen: the probe below widens the dialog, but textLayout has
        already been wrapped for the narrow column. So the message goes in a fixed-width Label
        instead, and the alert itself carries only its title. */
    constexpr int messageWidth = 520;
    auto* alert = new juce::AlertWindow ("关于 VocalSpectrum"_u8, {}, juce::AlertWindow::InfoIcon, nullptr);
    alert->addButton ("OK"_u8, 1, juce::KeyPress (juce::KeyPress::returnKey));

    auto messageFont = alert->getLookAndFeel().getAlertWindowMessageFont();
    juce::AttributedString attributed;
    attributed.append (message, messageFont);
    juce::TextLayout layout;
    layout.createLayout (attributed, static_cast<float> (messageWidth));

    auto* messageLabel = new juce::Label();
    messageLabel->setFont (messageFont);
    messageLabel->setColour (juce::Label::textColourId, alert->findColour (juce::AlertWindow::textColourId));
    messageLabel->setJustificationType (juce::Justification::topLeft);
    messageLabel->setInterceptsMouseClicks (false, false);
    messageLabel->setBorderSize (juce::BorderSize<int> (0, 25, 0, 0));
    messageLabel->setText (message, juce::dontSendNotification);
    messageLabel->setSize (messageWidth, juce::jmax (1, juce::roundToInt (std::ceil (layout.getHeight())) + 12));
    alert->addCustomComponent (messageLabel);

    alert->enterModalState (true, juce::ModalCallbackFunction::create ([messageLabel] (int)
    {
        delete messageLabel;
    }), true);
}

} // namespace vs
