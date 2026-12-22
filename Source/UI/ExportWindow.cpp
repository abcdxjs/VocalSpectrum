#include "ExportWindow.h"
#include "../AppSettings.h"

namespace vs
{

namespace
{
/*  The same reading distance as the settings page: both dialogs are opened from in front of the
    panes they describe, so their text is a step above the toolkit default. */
constexpr float textHeight = 18.0f;
constexpr int groupTitleBand = 26, strokeInset = 14;

struct LargeTextLookAndFeel : juce::LookAndFeel_V4
{
    juce::Font getLabelFont (juce::Label&) override                { return juce::Font (textHeight); }
    juce::Font getTextButtonFont (juce::TextButton&, int) override { return juce::Font (textHeight); }

    void drawGroupComponentOutline (juce::Graphics& g, int width, int height, const juce::String& text,
                                    const juce::Justification&, juce::GroupComponent& group) override
    {
        auto font = juce::Font (textHeight, juce::Font::bold);
        g.setFont (font);

        g.setColour (group.findColour (juce::GroupComponent::textColourId));
        g.drawText (text, 0, 0, width, groupTitleBand, juce::Justification::topLeft, false);

        g.setColour (group.findColour (juce::GroupComponent::outlineColourId));
        g.drawRoundedRectangle (static_cast<float> (strokeInset), static_cast<float> (groupTitleBand),
                                static_cast<float> (width) - strokeInset * 2.0f,
                                static_cast<float> (height) - groupTitleBand - strokeInset,
                                5.0f, 1.0f);
    }
};

LargeTextLookAndFeel largeText;

constexpr int rowHeight = 30, rowGap = 10, inset = 20, labelWidth = 96, browseWidth = 44, buttonWidth = 104;
constexpr int formatLabelWidth = 46, formatWidth = 92;
constexpr int radioGroup = 1;
} // namespace

/*  JUCE 9 ships no BMP writer at all - its image_formats folder holds PNG, JPEG, GIF and WebP only,
    and the BMP reader went away with the old Win32 codec. A 24-bit uncompressed bitmap is small
    enough to write directly: the header is fixed, the rows go bottom-up, and each row is padded to
    four bytes. That keeps BMP on the menu without pulling in GDI or a third-party DLL. */
bool ExportWindow::writeBitmap (const juce::Image& source, juce::OutputStream& out)
{
    const auto width = source.getWidth(), height = source.getHeight();
    if (width <= 0 || height <= 0)
        return false;

    const int rowBytes = width * 3, padding = (4 - (rowBytes % 4)) % 4, pitch = rowBytes + padding;
    const juce::int64 pixelBytes = static_cast<juce::int64> (pitch) * height;

    auto put16 = [] (juce::uint8* at, int v)
    {
        at[0] = (juce::uint8) v; at[1] = (juce::uint8) (v >> 8);
    };

    auto put32 = [] (juce::uint8* at, juce::int64 v)
    {
        at[0] = (juce::uint8) v;    at[1] = (juce::uint8) (v >> 8);
        at[2] = (juce::uint8) (v >> 16); at[3] = (juce::uint8) (v >> 24);
    };

    /*  The file header is 14 bytes, so the info header starts at 14 and not at 12 - writing biSize
        at 12 both shifted every field after it two bytes early and overwrote the top half of
        bfOffBits, which is what made Windows call the result an invalid bitmap. */
    juce::uint8 header[54] = {};
    header[0] = 'B'; header[1] = 'M';
    put32 (header + 2,  54 + pixelBytes);
    put32 (header + 10, 54);                        // bfOffBits
    put32 (header + 14, 40);                        // biSize
    put32 (header + 18, width);
    put32 (header + 22, height);                    // positive means bottom-up
    put16 (header + 26, 1);                         // biPlanes
    put16 (header + 28, 24);                        // biBitCount
    put32 (header + 34, pixelBytes);                // biSizeImage; compression stays BI_RGB

    if (! out.write (header, sizeof (header)))
        return false;

    /*  One row at a time: a full-window picture is a few tens of MB at 24 bpp, and a whole-image
        scratch buffer would double that for no benefit. */
    juce::HeapBlock<juce::uint8> row;
    row.malloc (static_cast<size_t> (pitch));

    for (int y = height - 1; y >= 0; --y)
    {
        for (int x = 0; x < width; ++x)
        {
            const juce::Colour c (source.getPixelAt (x, y));
            row[x * 3 + 0] = (juce::uint8) c.getBlue();
            row[x * 3 + 1] = (juce::uint8) c.getGreen();
            row[x * 3 + 2] = (juce::uint8) c.getRed();
        }

        if (! out.write (row.get(), pitch))
            return false;
    }

    /*  Every write above answered whether its own bytes landed, so there is nothing left to check
        here; flush() has no return value, and the stream is the caller's to close. */
    out.flush();
    return true;
}

/*  Counted from the minutes because a take over an hour is the rare case, and a name written for
    the rare case would read wrong in the common one: 03-50s is a picture at three minutes fifty,
    and only past an hour does the third group appear. */
juce::String ExportWindow::cursorStamp (double seconds)
{
    const auto total = jmax (0, static_cast<int> (std::llround (seconds)));
    const auto hours = total / 3600;
    const auto minutes = (total % 3600) / 60;
    const auto plain = total % 60;

    if (hours > 0)
        return juce::String::formatted ("%02d-%02d-%02ds", hours, minutes, plain);

    return juce::String::formatted ("%02d-%02ds", minutes, plain);
}

ExportWindow::ExportWindow (juce::Component* owner, const juce::File& startFolder, const juce::String& suggestedName)
    : DocumentWindow ("导出频谱图"_u8, juce::Colour::fromFloatRGBA (0.10f, 0.10f, 0.11f, 1.0f),
                      static_cast<int> (juce::DocumentWindow::TitleBarButtons::closeButton), false)
{
    const auto ink = juce::Colour (222, 222, 226);
    const auto field = juce::Colour (38, 38, 42);
    const auto choice = juce::Colour (62, 62, 68);
    const auto edge = juce::Colour (90, 90, 96);

    setUsingNativeTitleBar (true);
    setLookAndFeel (&largeText);
    setColour (juce::Label::textColourId, ink);
    setColour (juce::GroupComponent::textColourId, ink);
    setColour (juce::GroupComponent::outlineColourId, juce::Colour (70, 70, 76));
    setColour (juce::TextEditor::backgroundColourId, field);
    setColour (juce::TextEditor::textColourId, ink);
    setColour (juce::TextEditor::outlineColourId, edge);
    setColour (juce::TextEditor::focusedOutlineColourId, juce::Colour (130, 170, 220));
    setColour (juce::ComboBox::backgroundColourId, choice);
    setColour (juce::ComboBox::textColourId, ink);
    setColour (juce::ComboBox::buttonColourId, juce::Colour (120, 120, 128));
    setColour (juce::ComboBox::outlineColourId, edge);
    setColour (juce::TextButton::buttonColourId, choice);
    setColour (juce::TextButton::textColourOffId, ink);
    setColour (juce::TextButton::textColourOnId, ink);
    setColour (juce::TextButton::buttonOnColourId, juce::Colour (84, 84, 92));
    setColour (juce::ToggleButton::textColourId, ink);
    setColour (juce::ToggleButton::tickColourId, ink);
    setColour (juce::ToggleButton::tickDisabledColourId, juce::Colour (120, 120, 128));
    setColour (juce::PopupMenu::backgroundColourId, choice);
    setColour (juce::PopupMenu::textColourId, ink);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (70, 100, 140));
    setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);

    addAndMakeVisible (scopeGroup);
    addAndMakeVisible (viewsGroup);
    addAndMakeVisible (outputGroup);

    /*  VoceVista's Export Area as a radio pair. Which of the two scopes was last asked for is kept,
        the same way the reveal box below is: the dialog exists to make the same picture again after
        a change, and the scope is part of what "the same picture" means. */
    wholeChoice.setRadioGroupId (radioGroup);
    viewsChoice.setRadioGroupId (radioGroup);

    const auto wholeWindowLastTime = getSetting ("export.scopeWholeWindow") == "1";
    wholeChoice.setToggleState (wholeWindowLastTime, juce::dontSendNotification);
    viewsChoice.setToggleState (! wholeWindowLastTime, juce::dontSendNotification);
    setViewsEnabled (! wholeWindowLastTime);

    auto rememberScope = [this]
    {
        setSetting ("export.scopeWholeWindow", wholeChoice.getToggleState() ? "1" : "0");
        setViewsEnabled (viewsChoice.getToggleState());
        updateSelection();
    };

    wholeChoice.onClick = rememberScope;
    viewsChoice.onClick = rememberScope;
    addAndMakeVisible (wholeChoice);
    addAndMakeVisible (viewsChoice);

    /*  All three ticked the first time the dialog is ever opened: it exists to leave one pane out
        of a comparison picture, not to pick a single pane to save. After that the set they left is
        put back -- the same reason the scope above is kept. */
    const auto storedViews = getSetting ("export.views");

    for (auto* toggle : { &keyboardToggle, &longTermToggle, &shortTermToggle })
    {
        toggle->setClickingTogglesState (true);

        const auto id = toggle == &longTermToggle ? longTerm
                      : toggle == &shortTermToggle ? shortTerm
                                                   : keyboard;

        toggle->setToggleState (storedViews.isEmpty() ? true
                                    : juce::StringArray::fromTokens (storedViews, ",", {}).contains (juce::String (id)),
                                juce::dontSendNotification);
        toggle->onClick = [this]
        {
            /*  The ids are written out because a SparseSet has no text form of its own -- and the
                ids, not the tick order, are what the reader below looks for. */
            const auto views = selectedViews();
            juce::StringArray ids;

            for (auto id : { longTerm, shortTerm, keyboard })
                if (views.contains (id))
                    ids.add (juce::String (id));

            setSetting ("export.views", ids.joinIntoString (","));
            updateSelection();
        };
        addAndMakeVisible (*toggle);
    }

    folderEdit.setText (startFolder.getFullPathName(), false);
    folderEdit.setReadOnly (true);
    folderEdit.setColour (juce::TextEditor::backgroundColourId, juce::Colour (30, 30, 34));
    nameEdit.setText (suggestedName, false);
    nameEdit.onReturnKey = [this] { exportNow(); };

    /*  The names of the three codecs are file formats, not words, so they are written once and left
        out of the mapping tables -- the same call the toolbar's "stereo / mono" boxes make. */
    formatBox.addItem ("PNG", png);
    formatBox.addItem ("JPG", jpg);
    formatBox.addItem ("BMP", bmp);
    formatBox.addItem ("WebP", webp);
    formatBox.setSelectedId (png, juce::dontSendNotification);

    /*  VoceVista leaves the folder open after a picture; here it is a box the user ticks once and
        keeps, the same way the folder the dialog starts in is kept -- so it goes straight back into
        settings.ini rather than waiting for 导出 to say it was wanted. */
    revealToggle.setClickingTogglesState (true);
    revealToggle.setToggleState (getSetting ("export.revealFolder") == "1", juce::dontSendNotification);
    revealToggle.onClick = [this]  { setSetting ("export.revealFolder", revealToggle.getToggleState() ? "1" : "0"); };
    addAndMakeVisible (revealToggle);

    addAndMakeVisible (folderLabel);
    addAndMakeVisible (folderEdit);
    addAndMakeVisible (browseButton);
    addAndMakeVisible (nameLabel);
    addAndMakeVisible (nameEdit);
    addAndMakeVisible (formatLabel);
    addAndMakeVisible (formatBox);

    browseButton.onClick = [this] { browseFolder(); };
    exportButton.onClick = [this] { exportNow(); };
    closeButton.onClick = [this] { setVisible (false); };

    addAndMakeVisible (exportButton);
    addAndMakeVisible (closeButton);

    setResizable (false, false);

    /*  A native title bar and an 8-pixel frame sit outside the client area, so the measures here
        are the page's own height plus those: the layout below works from the client bounds and any
        slack lands under the buttons rather than squeezing them into the group above. Three groups
        of one row each and 输出 with three. */
    centreWithSize (636, 466);

    /*  The same as the settings page: owned by the main window, so the dialog rides with it and the
        single-instance forward of a second launch cannot leave the dialog stranded on its own. */
    addToDesktop (0, owner);
}

void ExportWindow::setTargets (const juce::File& startFolder, const juce::String& suggestedName)
{
    /*  Re-handed every time the dialog opens, because the file on screen may have changed since:
        a dialog left showing the previous take's folder and name exports into the wrong place. */
    folderEdit.setText (startFolder.getFullPathName(), false);
    nameEdit.setText (suggestedName, false);
}

void ExportWindow::resized()
{
    auto area = getLocalBounds().reduced (inset);

    /*  Every group is one row tall except 输出, which carries two; the page is laid from the top
        down so the last group's bottom is what the buttons sit under. The inside is trimmed to
        exactly the rows it has to hold, so nothing overflows the outline. */
    auto stack = [&area] (juce::GroupComponent& group, int rows)
    {
        const auto inner = rows * rowHeight + (rows - 1) * rowGap;
        group.setBounds (area.withHeight (groupTitleBand + 6 + inner + strokeInset));

        auto inside = group.getBounds().withTrimmedTop (groupTitleBand + 6)
                                       .withTrimmedBottom (strokeInset)
                                       .withTrimmedLeft (12)
                                       .withTrimmedRight (strokeInset);

        area = area.withTrimmedTop (group.getHeight() + 14);
        return inside;
    };

    auto scopeRow = stack (scopeGroup, 1);
    for (auto* radio : { &wholeChoice, &viewsChoice })
        radio->setBounds (scopeRow.removeFromLeft (scopeRow.getWidth() / 2).reduced (2, 0));

    /*  One row, left to right, in the order the three panes actually sit across the window - the
        keyboard strip, the long-term view, the spectrum - so the row reads as a picture of the
        window rather than as a list. Equal thirds because the captions differ a lot between the
        two languages, and "Piano keyboard" is the longest of them in either. */
    auto viewRow = stack (viewsGroup, 1);
    for (auto* toggle : { &keyboardToggle, &longTermToggle, &shortTermToggle })
        toggle->setBounds (viewRow.removeFromLeft (viewRow.getWidth() / 3).reduced (2, 0));

    auto out = stack (outputGroup, 3);

    auto folderRow = out.removeFromTop (rowHeight);
    folderLabel.setBounds (folderRow.removeFromLeft (labelWidth));
    browseButton.setBounds (folderRow.removeFromRight (browseWidth).reduced (4, 0));
    folderEdit.setBounds (folderRow.reduced (0, 1));

    out.removeFromTop (rowGap);

    auto nameRow = out.removeFromTop (rowHeight);
    nameLabel.setBounds (nameRow.removeFromLeft (labelWidth));
    formatBox.setBounds (nameRow.removeFromRight (formatWidth).reduced (4, 0));
    formatLabel.setBounds (nameRow.removeFromRight (formatLabelWidth));
    nameEdit.setBounds (nameRow.reduced (0, 1));

    out.removeFromTop (rowGap);

    /*  The one row on the page that says what happens after the file is written, so it sits under
        the two that say what goes into it rather than beside them. */
    revealToggle.setBounds (out.removeFromTop (rowHeight));

    /*  Below the group rather than measured up from the bottom of the window: the group's own
        bottom is where the filename field ends, and anchoring to the window instead let the two
        buttons land on top of it. */
    auto buttons = getLocalBounds().withTrimmedLeft (inset).withTrimmedRight (inset)
                                   .withTrimmedTop (outputGroup.getBottom() + 12)
                                   .withHeight (rowHeight);
    closeButton.setBounds (buttons.removeFromRight (buttonWidth));
    exportButton.setBounds (buttons.removeFromRight (buttonWidth + 10));
}

void ExportWindow::setViewsEnabled (bool enabled)
{
    keyboardToggle.setEnabled (enabled && keyboardAvailable);
    longTermToggle.setEnabled (enabled);
    shortTermToggle.setEnabled (enabled && shortTermAvailable);
}

void ExportWindow::setAvailableViews (bool keyboardShown, bool shortTermShown)
{
    keyboardAvailable = keyboardShown;
    shortTermAvailable = shortTermShown;

    const auto storedViews = getSetting ("export.views");
    const auto stored = [&storedViews] (int id)
    {
        return storedViews.isEmpty()
            || juce::StringArray::fromTokens (storedViews, ",", {}).contains (juce::String (id));
    };

    keyboardToggle.setToggleState (stored (keyboard) && keyboardAvailable, juce::dontSendNotification);
    longTermToggle.setToggleState (stored (longTerm), juce::dontSendNotification);
    shortTermToggle.setToggleState (stored (shortTerm) && shortTermAvailable, juce::dontSendNotification);
    setViewsEnabled (viewsChoice.getToggleState());
    updateSelection();
}

void ExportWindow::browseFolder()
{
    const auto start = juce::File (folderEdit.getText());

    chooser.reset (new juce::FileChooser ("选择输出目录"_u8,
                                         start.isDirectory() ? start : juce::File::getCurrentWorkingDirectory()));

    /*  launchAsync rather than the modal browseForDirectory: the modal one blocks this thread and
        JUCE 9 wants the caller to pump it. The callback runs for a cancel too, with a null result,
        which is why the field is only written when the answer really is a directory. */
    chooser->launchAsync (juce::FileBrowserComponent::canSelectDirectories | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& fc)
                          {
                              auto chosen = fc.getResult();

                              if (chosen.isDirectory())
                                  folderEdit.setText (chosen.getFullPathName(), false);
                          });
}

juce::String extensionFor (int format)
{
    if (format == ExportWindow::bmp)
        return ".bmp";
    if (format == ExportWindow::webp)
        return ".webp";
    return format == ExportWindow::jpg ? ".jpg" : ".png";
}

/*  VoceVista overwrites the previous picture. Here the usual way to use the dialog is to grab
    several pictures of one passage in a row and compare them afterwards, and silently throwing
    away the first of them is the worse failure - so an existing name gets _1, _2, ... appended
    instead, and the alert reports whichever one was actually taken. */
static juce::File unusedChildOf (const juce::File& folder, const juce::String& stem, const juce::String& extension)
{
    auto candidate = folder.getChildFile (stem + extension);

    for (int n = 1; candidate.exists(); ++n)
        candidate = folder.getChildFile (stem + "_" + juce::String (n) + extension);

    return candidate;
}

/*  The three boxes as a set, in the order the panes sit across the window. In 整个程序窗口 the set is
    empty because every pane goes out whatever the boxes say -- and the ticks are deliberately left
    alone when the choice switches, so going back restores what was picked before. */
juce::SparseSet<int> ExportWindow::selectedViews() const
{
    juce::SparseSet<int> views;

    if (wholeChoice.getToggleState())
        return views;

    if (longTermToggle.getToggleState() && longTermToggle.isEnabled())
        views.addRange ({ longTerm, longTerm + 1 });
    if (shortTermToggle.getToggleState() && shortTermToggle.isEnabled())
        views.addRange ({ shortTerm, shortTerm + 1 });
    if (keyboardToggle.getToggleState() && keyboardToggle.isEnabled())
        views.addRange ({ keyboard, keyboard + 1 });

    return views;
}

void ExportWindow::updateSelection()
{
    if (onSelectionChanged)
        onSelectionChanged (selectedViews(), isVisible() && ! wholeChoice.getToggleState());
}

/*  The tint goes on and off with the dialog itself: a picture wearing a colour the dialog asked for
    would otherwise stay wearing it after the dialog closed, and the next export would be judged from
    a lie. */
void ExportWindow::visibilityChanged()
{
    updateSelection();
}

void ExportWindow::exportNow()
{
    const auto whole = wholeChoice.getToggleState();
    const auto views = selectedViews();

    auto name = nameEdit.getText().trim();
    if (name.isEmpty() || (! whole && views.size() == 0))
        return;

    /*  The dropdown is the one that says what the file will be, so an extension left in the name
        field from an earlier edit is dropped rather than stacked onto it - "a.png" with JPG chosen
        would otherwise land on disk as a.png.jpg. */
    const auto lower = name.toLowerCase();
    for (auto* suffix : { ".jpeg", ".webp", ".png", ".jpg", ".bmp" })
    {
        const auto length = static_cast<int> (juce::CharPointer_UTF8 (suffix).length());

        if (lower.endsWith (suffix))
        {
            name = name.substring (0, name.length() - length);
            break;
        }
    }

    const auto extension = extensionFor (formatBox.getSelectedId());

    if (onExport)
        onExport (unusedChildOf (juce::File (folderEdit.getText()), name, extension), views, whole,
                  revealToggle.getToggleState());
}

} // namespace vs
