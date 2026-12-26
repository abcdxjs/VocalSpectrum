#pragma once

#include <functional>

#include "../Engine/AnalysisEngine.h"
#include "KeyboardView.h"
#include "SpectrogramView.h"
#include "SpectrumView.h"

namespace vs
{

class SettingWindow;
class ExportWindow;

/** One opened file in the status strip. Clicking the label reloads that file; right-clicking it
    offers to close that one file or to show it in Explorer. */
class FileTab : public juce::Label
{
public:
    explicit FileTab (const juce::File& file);

    const juce::File& getFile() const   { return sourceFile; }
    void setActive (bool isActive);

    std::function<void (const juce::File&)> onClick;
    std::function<void (const juce::File&)> onClose;

    /** VoceVista's own strip keeps names short; so do we: fifteen characters, then "...". */
    static juce::String shortName (const juce::File& file);

    /** The same cut applied to a name that has no file behind it yet -- an unsaved recording is
        named, but nothing on disk carries that name. */
    static juce::String shorten (const juce::String& name);

private:
    void mouseUp (const juce::MouseEvent&) override;

    juce::File sourceFile;
};

/** VoceVista's transport controls are bare glyphs on the grey bar: the component is only a click
    target, and everything visible is painted by paintButton. */
class IconButton : public juce::Button
{
public:
    enum class Glyph  { skipToStart, play, pause, stop, record, skipToEnd, loop, mic, speaker };

    IconButton (Glyph g, const juce::String& tip) : juce::Button (tip), glyph (g)
    {
        setTooltip (tip);
        setWantsKeyboardFocus (false);
    }

    void setGlyph (Glyph newGlyph)   { glyph = newGlyph; repaint(); }
    void setLit (bool isLit)         { lit = isLit; repaint(); }

    /** The off look without the off state: a JUCE component that is not enabled is not a mouse
        target either, and the record button has to keep answering a hover so its tooltip -- the
        only explanation of why recording is not available -- can still be read. */
    void setDimmed (bool isDimmed)   { dimmed = isDimmed; repaint(); }

    void paintButton (juce::Graphics&, bool isMouseOverButton, bool isButtonDown) override;

private:
    Glyph glyph;
    bool lit = false;
    bool dimmed = false;
};

/** The toolbar's volume sliders: a shallow recessed groove with a round white knob. */
class ToolbarLookAndFeel : public juce::LookAndFeel_V4
{
public:
    int getSliderThumbRadius (juce::Slider&) override   { return 7; }

    void drawLinearSlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPos, float minSliderPos, float maxSliderPos,
                           juce::Slider::SliderStyle, juce::Slider&) override;
};

/** Toolbar + the three panes + the status strip, laid out like VoceVista's main window. */
class MainContentComponent   : public juce::Component,
                               public juce::Timer,
                               public juce::ChangeListener,
                               public juce::Slider::Listener,
                               public juce::Button::Listener,
                               public juce::ComboBox::Listener
{
public:
    explicit MainContentComponent (AnalysisEngine&);

    void resized() override;
    void paint (juce::Graphics&) override;


    void setShowKeyboard (bool show);
    void setShowSpectrum (bool show);
    /** The Hz column beside the keys, which is the long-term pane's own frequency scale. VoceVista
        lets it stand without the keyboard, and the keyboard without it, so the two are switched
        apart rather than as one strip. */
    void setShowFrequencyScale (bool show);
    /** The intensity scale of the instantaneous pane -- the grey bar upright, the bottom band lying
        down -- which is also the handle that drags the displayed level. */
    void setShowIntensityScale (bool show);
    void fitWholeFile ();
    void zoomTimeAxis (bool zoomIn);
    /** The window the long-time view shows a document of this length on: five seconds for anything
        up to five, ten otherwise. Asked when a file is opened and again once a document has been
        saved, because recording and editing can have made a short file a longer one. */
    void sizeWindowForDocument();

    bool isKeyboardShown() const  { return showKeyboard; }
    bool isFrequencyScaleShown() const  { return showFrequencyScale; }
    bool isIntensityScaleShown() const  { return showIntensityScale; }

    /** 增加滤波器: hands the next vertical drag inside the long-term view to the band being drawn,
        and says whether one is still outstanding -- which is what keeps the menu from arming a
        second band before the first has been let go. */
    void awaitFilterDrag()                { spectrogram.awaitFilterDrag(); }
    bool isAwaitingFilterDrag() const     { return spectrogram.isAwaitingFilter(); }
    bool isSpectrumShown() const  { return showSpectrum; }

    /** True while a new, still-open recording tab is being kept in memory (or active). Opening
        another audio file tucks it away instead of treating the open as closing the recording. */
    bool hasPreservableRecording() const;
    bool preserveRecordingForAnotherFile();

    /** Re-reads device names, transport state and the file title from the engine. */
    void refreshState();

    /*  The five transport actions, one per toolbar button. The keyboard goes through the same five,
        which is what keeps a shortcut from meaning something slightly other than the click -- the
        record gate in particular is one rule written once. */
    void goToStart();
    void goToEnd();
    void togglePlay();
    void stopTransport();
    void toggleRecord();

    /** The Frequency Scale and Analyzer pages of the settings window. A new range is not a
        paint-only change: every stored column was picked by the row map the old range built, so the
        file has to be read again -- and a new resolution changes the transform those columns came
        from, which costs the same pass. A notation change only relabels, and leaves the analysis
        alone. */
    void applySettings (const FrequencyScaleSettings&, const AnalyzerSettings&, int spectrumPanePercent,
                        int contrastDb, int analysisThreadLimit, bool spectrumHorizontal,
                        bool pitchLineVisible, juce::Colour pitchLineColour, double recordingSampleRate);

    /** VoceVista's export writes the panes as they sit on screen. This does the same, cropped to the
        bounding box of whichever ones the dialog ticked, at their own pixel size - so the picture
        lines up with VoceVista's without anything being rescaled on the way. With wholeWindow it
        takes the entire client area instead, which is the other half of VoceVista's Export Area. */
    void writeScreenshot (const juce::File&, const juce::SparseSet<int>&, bool wholeWindow, bool revealFolder);

    /** The panes about to be written wear a translucent blue while the export dialog is open, so the
        tick boxes have an answer the user can see without moving his eyes to the dialog. */
    void setExportHighlight (const juce::SparseSet<int>&, bool tinted);

    /** 复制到新音频文件, from either the right-click menu or the Markers menu: the engine writes
        the file, the window opens it -- the tab, the folder memory and the recent list all live up
        there, so this component asks rather than doing either job itself. */
    void copyRegionToNewFile();
    std::function<void (const juce::File&)> openFileRequested;
    /** The long-term view's right click, handed up to the window so the menu it opens is the very
        same 编辑与标记 menu the bar shows. */
    std::function<void()> editMenuRequested;

    /** The same question MainWindow puts in front of every other way of replacing the document,
        reached from here because a tab click starts in this component. */
    std::function<void (std::function<void()>)> guardUnsavedRecording;
    /** What that leaves on the screen, recomputed from the panes' current bounds -- so a resize or a
        hidden pane moves the mark with the picture instead of leaving it where the picture was. */
    void applyExportTint();

    /** Adds a tab for the file that has just been loaded, and marks it as the one on screen. */
    void fileWasOpened (const juce::File&);

    /** The recording document gets a tab of its own while it is on screen -- named after the file it
        will be saved as, and after that file once it has been. Without one a fresh recording exists
        only as a line of status text, which is why 新建录音文件 looked to the strip like nothing at all
        had happened. */
    void beginRecordingTab (const juce::String& suggestedName);
    void clearFileTabs();

    /** Drops one tab. When it was the file on screen, its neighbour takes over, and only the
        last tab closing hands the engine back to idle. */
    void closeFileTab (const juce::File&);
    /** Closes a document that is a take: the take goes, and so does the tab that has been standing
        for it -- the file it was made out of, or the file it was saved as. Both of those tabs mean
        the document on screen rather than the untouched bytes on disk. */
    void closeTakeTab (const juce::File& file);
    /** Drops the tab of a file whose background decode failed. The engine never took that file,
        so the tab simply goes away and the file really on screen is marked active again. */
    void forgetFileTab (const juce::File&);
    void closeAllFileTabs();
    int getNumFileTabs() const     { return fileTabs.size(); }

    /** What is open right now, written down for the next start: the tabs in order, the playhead this
        program remembers for each of them, and which one was on the screen. Called on the way out. */
    void saveOpenSession();
    /** Queues the files that were written down, so the next tick of the timer can walk them. Files
        that are no longer on the disk are dropped here rather than opened into an error box. */
    void queueSessionRestore();

    SpectrogramView& getSpectrogram()  { return spectrogram; }

    static constexpr int toolbarHeight = 36;
    static constexpr int statusHeight = 22;

private:
    /** The 1080p measures taken at the current canvas scale; see UiScale.h. */
    int px (int reference) const   { return juce::roundToInt (static_cast<double> (reference) * chrome); }

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void sliderValueChanged (juce::Slider*) override;
    void buttonClicked (juce::Button*) override;
    void comboBoxChanged (juce::ComboBox*) override;
    void pushSettingsToEngine (bool rebuildSpectrogram);
    /** Puts one of the three ramps into the working settings; see the toolbar's colour box. */
    void applyColourMapChoice (int id);
    /** Applies one of the two shipped profiles to the whole block the settings page offers from
        频率标尺 to 瞬时频谱图显示方式, and writes it where the page's own 应用 writes it. */
    void applyProfile (const juce::String&);
    /** Reads which profile the settings on screen match, and puts that name in the box. */
    void refreshProfileBox();
    void layoutFileTabs (juce::Rectangle<int> status);
    int indexOfTab (const juce::File&) const;
    /** Puts the recording tab in, renames it, or takes it out -- whichever the engine's document
        says it should be. Called with every state change, so a save renaming it needs no other
        wiring. */
    void refreshRecordingTab();
    void retireRecordingTab();
    void showRecording();
    void switchToFileTab (const juce::File&);
    FileTab* recordingTab = nullptr;
    juce::String recordingTabName;
    void markActiveTab (const juce::File&);
    void showFile (const juce::File&);

    AnalysisEngine& analysisEngine;
    AppSettings workingSettings;
    std::vector<AnalysisEngine::InputDeviceInfo> inputDevices;

    SpectrogramView spectrogram;
    SpectrumView spectrum;
    KeyboardView keyboard;

    /** Declared ahead of the components that borrow it, so it outlives every setLookAndFeel call. */
    ToolbarLookAndFeel toolbarStyle;

    /*  VoceVista's own keys for these five, and the tooltips say so -- the menu is not where they
        are advertised here, so the hover text is the only place a user can read them. */
    IconButton startButton  { IconButton::Glyph::skipToStart, "回到开头（Home）"_u8 };
    IconButton playButton   { IconButton::Glyph::play, "播放 / 停止（空格）"_u8 };
    IconButton stopButton   { IconButton::Glyph::stop, "停止（空格）"_u8 };
    IconButton recordButton { IconButton::Glyph::record, "麦克风实时音图（Ctrl+R）"_u8 };
    IconButton endButton    { IconButton::Glyph::skipToEnd, "跳到结尾（End）"_u8 };
    IconButton loopButton   { IconButton::Glyph::loop, "循环回放（播到末尾后从头再播）"_u8 };
    IconButton micIcon     { IconButton::Glyph::mic, {} };
    IconButton speakerIcon { IconButton::Glyph::speaker, {} };

    juce::ComboBox inputDeviceBox, colourMapBox, viewModeBox, profileBox;
    juce::Slider micGainSlider, playbackSlider, brightnessSlider, contrastSlider;
    juce::OwnedArray<FileTab> fileTabs;

    /** The session being loaded back, one file at a time: the engine holds a single document, and
        each one has to be handed its playhead before the next arrives, so a tick either seeks or
        opens and never both. */
    juce::StringArray restoreFiles;
    juce::Array<double> restoreCursors;
    bool restoreAwaitingSeek = false;
    juce::ToggleButton monitorToggle { "监听"_u8 };

    bool showKeyboard = true;
    bool showSpectrum = true;
    bool showFrequencyScale = true;
    bool showIntensityScale = true;

    /** VoceVista's export dialog ticks boxes in a window off to the side; the tint is the same
        answer given where the user is already looking. It is one component laid over the three views
        rather than a colour inside each of them, because it has to leave the pixels underneath alone
        -- the picture is still what is being judged, only marked. */
    struct ExportTint : public juce::Component
    {
        void paint (juce::Graphics&) override;
        juce::Array<juce::Rectangle<int>> panes;
    };

    ExportTint exportTintOverlay;
    juce::SparseSet<int> tintedViews;
    bool tintActive = false;

    /** Recomputed in resized: how much bigger the canvas is than VoceVista's 1080p reference. */
    double chrome = 1.0;
    /** A freshly loaded file is sized to a ten-second window once; later repaints must not undo a manual zoom. */
    juce::File lastSizedFile;

    /** 载入中: shown while a file's first pass over itself is still running, because the
        instantaneous pane has nothing to draw until that ends and seconds of nothing looks like a
        crash. */
    void updateLoadingNotice();
    std::unique_ptr<juce::AlertWindow> loadingNotice;
    /** The bar reads this by reference and repaints itself, so keeping it current is all the work
        the notice needs while it is up. */
    double loadProgressShown = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainContentComponent)
};

/** Window chrome: menu bar, file chooser, about box. Also the drop target for files dragged in
    from Explorer, which JUCE routes to any component implementing FileDragAndDropTarget. */
class MainWindow   : public juce::DocumentWindow,
                     public juce::MenuBarModel,
                     public juce::FileDragAndDropTarget
{
public:
    MainWindow();
    ~MainWindow() override;

    void closeButtonPressed() override;

    /** The space bar toggles playback. Handled here because a key message always bubbles up to
        the top-level component, whatever child currently holds the focus. */
    bool keyPressed (const juce::KeyPress&) override;

    /** Used for the document types declared in CMakeLists and for drag-and-drop launches. */
    void openInputFile (const juce::File& file)   { openFile (file); }

    /** The toolbar's profile switch changes settings the open page is showing, and the page keeps
        its own copies of them to compare against -- so it is re-read the way showSettings re-reads
        it, rather than left displaying numbers the app no longer runs. */
    void refreshSettingsPage();

    /** Opens the settings page the way the menu bar's 设置 item does: the profile box's 自定义 is not
        a preset to switch to but an invitation to look at the settings behind the name. */
    void openSettingsPage();

    juce::StringArray getMenuBarNames() override;
    juce::PopupMenu getMenuForIndex (int index, const juce::String& name) override;
    void menuItemSelected (int itemId, int topLevelMenuIndex) override;

    /** The whole 编辑与标记 menu, written into whatever menu is handed over. The bar and the long-term
        view's right click both ask for it here, which is what keeps the two from drifting apart. */
    void addEditMenuItems (juce::PopupMenu&);
    /** That same menu, opened where the pointer is over the pane that asked for it. */
    void showEditMenu (juce::Component& target);

    enum MenuIds
    {
        fileOpen = 1000, fileCloseCurrent, fileCloseAll, fileNewRecording, fileSaveRecording,
        fileSaveAs, fileExport, fileQuit,
        editToggleEditable,
        editCut, editCopy, editPaste, editDeleteSelection, editDeleteAll, editCrop,
        viewToggleKeyboard, viewToggleSpectrum, viewToggleFrequencyScale, viewToggleIntensityScale,
        viewFitFile, viewZoomIn, viewZoomOut,
        filtersAdd, filtersReset, markersStart, markersEnd, markersSelectVisible, markersSelectAll,
        markersClear, markersCopy,
        settingsOpen,
        helpAbout,

        /** The 最近打开 submenu hands back its own position: recentFileFirst + i. */
        recentFileFirst = 2000,

        /** One tickable item per band the user has dragged, likewise: filtersToggleFirst + i. */
        filtersToggleFirst = 2100
    };

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;

private:
    /** Whether an item of the 编辑与标记 menu may be used right now; asked by the menu, by the right
        click and by the keyboard alike. */
    bool editItemEnabled (int itemId) const;

    void openFile (const juce::File&);
    void chooseFilesToOpen();
    /** Opening another audio file keeps an unsaved new-recording tab alive in memory; only a
        recording without such a tab still asks the save/discard question. */
    void prepareToOpenFile (std::function<void()> proceed);
    void startNewRecording();
    void saveRecording();
    /** 另存为: the audio on screen -- an opened file or a recording -- out again under another name
        or in another format. */
    void saveCopy();
    /** What the save dialog answered, once there is an answer: writes the audio and keeps the
        folder for the next time. False when nothing was written. */
    bool writeAudioTo (const juce::File& dest, const juce::String& extensionOfChosenType);
    /** VoceVista's protection in the other direction: an unsaved recording is the one thing a
        stray click can lose, so anything that would replace it asks first. */
    void askAboutUnsavedRecording (std::function<void()> proceed);
    /** 删除全部 is the one edit that takes the whole document with it, so it asks before it acts. */
    void confirmDeleteAll();
    void showAbout();
    /** Opens the settings window, or brings the one already open back to the front with fresh values. */
    void showSettings();
    /** The same for the export dialog, whose folder and name are re-read from the file on screen. */
    void showExport();

    /** Puts the file at the head of the 最近打开 list, drops any older copy of it, and keeps at most
        the twenty newest in settings.ini. Called from openFile, so a drag from Explorer or a
        double-clicked document is remembered the same way a menu open is. */
    void rememberRecentFile (const juce::File&);
    /** The submenu itself, or nothing at all while the list is still empty. */
    void addRecentFiles (juce::PopupMenu&) const;

    AnalysisEngine engine;
    MainContentComponent* content = nullptr;

    std::unique_ptr<juce::FileChooser> chooser;
    /** Kept after closing rather than destroyed: the window is a place to watch the panes change,
        so it comes back where it was left instead of as a new one. */
    std::unique_ptr<SettingWindow> settingsWindow;
    /** Same reasoning as the settings window, and the same reason it is re-handed the folder and
        name every time: the file on screen changes underneath it. */
    std::unique_ptr<ExportWindow> exportWindow;
    /** Where the next "打开音频文件" dialog starts, remembered between runs in settings.ini. */
    juce::File lastOpenFolder;
    /** The name the current recording was given when it started: the tab shows it and the save
        dialog offers the same one, so the strip and the dialog cannot disagree about what the
        recording is called. */
    juce::String currentRecordingSuggestion;
    /** The 最近打开 submenu, newest first, read from settings.ini at startup and rewritten there by
        rememberRecentFile. */
    juce::StringArray recentFiles;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainWindow)
};

} // namespace vs
