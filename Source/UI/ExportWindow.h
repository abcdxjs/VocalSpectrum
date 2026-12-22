#pragma once

#include <JuceHeader.h>

#include "../Utf8Literal.h"

namespace vs
{

/** VoceVista's export page, cut down to what this app can actually draw: which panes go into the
    picture, where it is written and what it is called. Its own dialog offers thirteen views, an
    image size, a hotkey and a keep-open box; none of those mean anything to three panes. */
class ExportWindow   : public juce::DocumentWindow
{
public:
    /** VoceVista's dialog opens on the current recording's own folder and names the file after it;
        this is handed the same two things, and re-handed them each time it is shown again. */
    ExportWindow (juce::Component* owner, const juce::File& startFolder, const juce::String& suggestedName);

    /** The time part the default name ends with, counted from the playhead: minutes and seconds
        normally, hours only when the take runs past an hour -- 03-50s, 01-02-06s. */
    static juce::String cursorStamp (double seconds);

    /** Which of the three panes 导出 asked for. */
    enum View : int
    {
        longTerm = 1,
        shortTerm = 2,
        keyboard = 3
    };

    /** Handed the file to write, the ticked views, whether the whole window was asked for
        instead, and whether the folder should be opened once it is written. The window owns no
        pixels: only the main window can snapshot the panes, so it does the drawing. */
    std::function<void (const juce::File&, juce::SparseSet<int>, bool wholeWindow, bool revealFolder)> onExport;

    /** Called whenever the ticked set changes and whenever the dialog is shown or hidden, with the
        set the picture should be wearing and whether to wear it at all: a tick box in a dialog off to
        the side says what will go out, and the panes themselves are where the user is looking. */
    std::function<void (const juce::SparseSet<int>&, bool tinted)> onSelectionChanged;

    void setTargets (const juce::File& startFolder, const juce::String& suggestedName);

    /** Which panes are actually on screen right now: a hidden pane cannot go into the picture,
        so its tick box is greyed out and left unticked rather than promising something absent. */
    void setAvailableViews (bool keyboardShown, bool shortTermShown);

    /** Tells the owner what the page currently asks for. Called on every change and on showing the
        dialog -- a window that is already visible reports no change of visibility when it is raised. */
    void updateSelection();

    /** The four writers this app can produce. PNG, JPEG and WebP are JUCE's own, compiled into
        juce_graphics along with libwebp; BMP is the 24-bit uncompressed one written here, because
        JUCE 9 dropped that codec. None of the four costs a DLL at the far end. */
    enum Format : int
    {
        png = 1,
        jpg = 2,
        bmp = 3,
        webp = 4
    };

    /** JUCE 9 ships no BMP writer, so the bitmap the dialog can ask for is written here: 24-bit,
        uncompressed, rows bottom-up. Handed an already opaque image - it has no alpha to store. */
    static bool writeBitmap (const juce::Image&, juce::OutputStream&);

    void closeButtonPressed() override   { setVisible (false); }
    void resized() override;
    void visibilityChanged() override;

private:
    void browseFolder();
    void exportNow();
    void setViewsEnabled (bool);
    /** The three tick boxes as a set, in the order the panes sit across the window. */
    juce::SparseSet<int> selectedViews() const;

    /** VoceVista's Export Area, as a pair of radio rows: the whole window, or the panes ticked
        below it. */
    juce::GroupComponent scopeGroup { {}, "导出范围"_u8 };
    juce::ToggleButton wholeChoice { "整个程序窗口"_u8 }, viewsChoice { "所选视图"_u8 };

    juce::GroupComponent viewsGroup { {}, "选择视图"_u8 }, outputGroup { {}, "输出"_u8 };
    juce::ToggleButton longTermToggle { "长时图"_u8 }, shortTermToggle { "短时图"_u8 }, keyboardToggle { "钢琴键盘"_u8 };
    juce::Label folderLabel { {}, "输出目录:"_u8 }, nameLabel { {}, "文件名:"_u8 };
    juce::Label formatLabel { {}, "格式:"_u8 };
    juce::TextEditor folderEdit, nameEdit;
    juce::ComboBox formatBox;
    juce::TextButton browseButton { "…" };
    /** A preference rather than a per-export choice, so it goes back into settings.ini the way the
        folder the dialog starts in does. */
    juce::ToggleButton revealToggle { "导出后打开文件夹"_u8 };
    juce::TextButton exportButton { "导出"_u8 }, closeButton { "关闭"_u8 };

    std::unique_ptr<juce::FileChooser> chooser;
    bool keyboardAvailable = true, shortTermAvailable = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ExportWindow)
};

} // namespace vs
