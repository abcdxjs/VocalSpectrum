#pragma once

#include <JuceHeader.h>

#include "../AppSettings.h"
#include "../Utf8Literal.h"

namespace vs
{

/** VoceVista spreads its settings over twelve pages; this carries the few that matter here, in one
    window. Nothing takes effect until 应用 or 确定 commits it: a new frequency range costs a fresh
    pass over the file, so it must not re-run on every keystroke. */
class SettingWindow   : public juce::DocumentWindow,
                        public juce::ComboBox::Listener,
                        public juce::TextEditor::Listener
{
public:
    explicit SettingWindow (juce::Component* owner);

    /** Hands the whole page over when 应用 or 确定 commits it; the owner applies it to the engine. */
    std::function<void (const FrequencyScaleSettings&, const AnalyzerSettings&, int spectrumPanePercent,
                        int contrastDb, int analysisThreadLimit, bool spectrumHorizontal,
                        bool pitchLineVisible, juce::Colour pitchLineColour,
                        double recordingSampleRate)> onApply;

    /** Adopts whatever the panes are using right now, so reopening the window cannot show a stale
        value after some other part of the app changed the same setting. */
    void refreshFromSettings();

    void closeButtonPressed() override   { setVisible (false); }
    void resized() override;

private:
    void comboBoxChanged (juce::ComboBox*) override;
    void textEditorReturnKeyPressed (juce::TextEditor&) override;
    void textEditorFocusLost (juce::TextEditor&) override;

    /** The note list is relabelled rather than rebuilt by hand, because Helmholtz writes the same
        pitch as "c'" where scientific writes "C5". */
    void rebuildNoteBoxes();
    void showRange();
    void commitHz (const juce::TextEditor&);

    /** Moves both bounds together by 2 or 0.5, as far as the note list lets them go. */
    void shiftOctaves (double factor);
    void commitValue (juce::TextEditor&);

    /** The three resolution dropdowns only ever select a row of the shared ladder, so echoing a
        value back is a lookup rather than a rebuild. */
    void showAnalyzer();
    void commitAnalyzerValue (const juce::TextEditor&);

    /** The pane width is a whole percent of the window, so it commits on its own rather than
        borrowing either group's checks. */
    void commitPaneWidth();
    bool paneWidthPending() const;

    /** The dB span the colour scale covers. The toolbar has a slider for the same number, so this
        commits on its own too rather than borrowing either group's checks. */
    void commitDbRange();
    bool dbRangePending() const;

    /** How many threads the long-term pass may use. Its own commit path for the same reason the two
        rows above have one: it belongs to neither group's set of numbers. */
    void commitThreadLimit();
    bool threadLimitPending() const;

    /** The trace's own pair of controls, one row: a checkbox for whether it is drawn at all and a
        swatch that opens the picker. Neither is a number, so neither borrows another row's commit. */
    bool pitchPending() const;

    void applyPending();
    void updateApplyButton();

    /** The restart note under the language row, in both tongues at once and fixed. */
    static juce::String restartHintText();

    bool scalePending() const;

    /** Writes the three members into the widgets, which is what both a re-read of the running
        settings and 全部设为默认 need. */
    void refreshControls();
    void resetToDefaults();
    bool analyzerPending() const;
    bool hasPendingChanges() const;

    /** What the controls show, which may be further from what the panes are using. */
    FrequencyScaleSettings settings;
    AnalyzerSettings analyzer;
    /** What was last handed to the engine, and the reference 应用 greys out against. */
    FrequencyScaleSettings applied;
    AnalyzerSettings analyzerApplied;

    /** The language the running app was started in, and what the box is set to for the next one.
        Only the next start reads it: the mapping file is installed before the window exists. */
    juce::String pendingLanguage, appliedLanguage;

    /** True while the code is echoing a value back into a control: the listeners would otherwise
        read their own write as a new edit and push it a second time. */
    bool syncing = false;

    juce::GroupComponent group { {}, "频率标尺 (Frequency Scale)"_u8 };
    juce::Label lowName { {}, "下限:"_u8 }, highName { {}, "上限:"_u8 };
    juce::Label notationLabel { {}, "记谱法:"_u8 }, lowUnit { {}, "Hz"_u8 }, highUnit { {}, "Hz"_u8 };
    juce::ComboBox lowNoteBox, highNoteBox, notationBox;
    juce::TextEditor lowHzEdit, highHzEdit;
    juce::TextButton octaveUpButton { "总体高八度"_u8 }, octaveDownButton { "总体低八度"_u8 };

    juce::GroupComponent analyzerGroup { {}, "分析 (Analyzer)"_u8 };
    juce::Label spectrogramLabel { {}, "声谱图分辨率:"_u8 }, spectrumLabel { {}, "频谱分辨率:"_u8 };
    juce::Label updatesLabel { {}, "每秒更新次数:"_u8 }, pitchWindowLabel { {}, "音高检测窗口:"_u8 };
    juce::Label detectLabel { {}, "检测频率范围:"_u8 }, detectTo { {}, "至"_u8 };
    juce::Label pitchMinUnit { {}, "Hz"_u8 }, pitchMaxUnit { {}, "Hz"_u8 };
    juce::ComboBox spectrogramBox, spectrumBox, pitchWindowBox;
    juce::TextEditor updatesEdit, pitchMinEdit, pitchMaxEdit;

    juce::GroupComponent interfaceGroup { {}, "界面 (Interface)"_u8 };
    /** The two settings that are neither about how the page looks nor about what the analysis
        computes: how many threads a pass may use, and whether this start reopens last time's
        files. They were the 界面 group's bottom rows, which never said what kind of choice they
        are, so they have a group of their own at the foot of the page. */
    juce::GroupComponent otherGroup { {}, "其它设置 (Other)"_u8 };
    /** Both tongues at once and deliberately outside the mapping tables: the row is about which
        language to pick, so it has to read the same whichever one the page is otherwise in -- the
        same reason the box's own two items are written by hand. */
    juce::Label languageLabel { {}, juce::String (juce::CharPointer_UTF8 ("语言Language")) };
    juce::Label paneWidthLabel { {}, "瞬时频谱宽度:"_u8 }, paneWidthUnit { {}, "%"_u8 };
    juce::TextEditor paneWidthEdit;
    /** What the page shows and what the panes are running, kept apart the same way the other two
        groups keep theirs: only 应用 or 确定 moves the window. */
    int paneWidthPercent = 35, paneWidthApplied = 35;

    /** The total dB span the colour scale covers -- the same number the toolbar's contrast slider
        sets, so the two have to read each other rather than keep separate copies. */
    juce::Label dbRangeLabel { {}, "音量dB总范围:"_u8 }, dbRangeUnit { {}, "dB"_u8 };
    juce::TextEditor dbRangeEdit;
    int dbRangeDb = 60, dbRangeApplied = 60;

    /** The ceiling on threads the file pass splits its columns over. The hint next to the field is the
        machine's own thread count, written at refresh time: it is both the largest value that means
        anything here and the reason a default of six on one computer is not six on another. */
    juce::Label threadsLabel { {}, "长时分析并行线程:"_u8 };
    juce::Label threadsHint;
    juce::TextEditor threadsEdit;
    int threadLimit = 1, threadLimitApplied = 1;

    /** 录音采样率. It is what a new take is stored at, so it commits with the rest of the page
        rather than on the click that changed it. */
    juce::Label recordingRateLabel { {}, "录音采样率:"_u8 };
    juce::ComboBox recordingRateBox;
    double recordingRate = 44100.0, recordingRateApplied = 44100.0;

    /** Whether the next start should reopen the files this one left open. Like the language, it
        describes a later run rather than this one, so it commits on 应用/确定 and is left out of
        全部设为默认 for the same reason. */
    juce::ToggleButton restoreToggle { "程序启动时打开上一次未关闭的音频文件"_u8 };
    bool restoreApplied = false;

    /** Which way the instantaneous spectrum is drawn. Unlike the two above this takes effect in this
        run -- it moves axes and mouse axes around, nothing that the analysis is built from -- so it
        does go through 全部设为默认.

        VoceVista offers it as a choice between two states rather than a switch, and a pair of radio
        buttons says that on screen: a checkbox can be read as a third, in-between setting. */
    juce::Label orientationLabel { {}, "瞬时频谱图显示方式:"_u8 };
    juce::ToggleButton horizontalChoice { "水平方向"_u8 };
    juce::ToggleButton verticalChoice { "垂直方向"_u8 };
    bool horizontalApplied = false;

    /** The f0 trace over the long-term picture: whether it is drawn, and in what colour. Both are
        drawing decisions, so they take effect in this run like the orientation above does, and both
        sit outside the profile block the toolbar switches. */
    juce::Label pitchLineLabel { {}, "音高线:"_u8 };
    juce::ToggleButton pitchShowToggle { "显示"_u8 };
    juce::TextButton pitchColourButton;
    bool pitchVisible = true, pitchVisibleApplied = true;
    juce::Colour pitchColour = juce::Colours::white, pitchColourApplied = juce::Colours::white;
    /** Two fixed lines, both tongues at once, set once at construction: the sentence describes the
        next start rather than this page, so it must read the same whichever language the page is in
        -- and it no longer has anything to do with the language just picked. */
    juce::Label languageHint { {}, restartHintText() };
    juce::ComboBox languageBox;

    juce::TextButton applyButton { "应用"_u8 }, okButton { "确定"_u8 }, cancelButton { "取消"_u8 };
    juce::TextButton resetButton { "全部设为默认"_u8 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SettingWindow)
};

} // namespace vs
