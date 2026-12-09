#include "SettingWindow.h"

#include "../Analysis/FrequencyScale.h"

#if JUCE_WINDOWS
 #include <windows.h>
 #include <commdlg.h>
#endif

namespace vs
{

namespace
{
/*  The note list runs from the bottom of the audible range to just past the top of what the
    analysis can show -- the same span VoceVista's own dropdowns offer, whose default upper bound is
    D9 at 9397 Hz. */
constexpr int firstNoteMidi = 12;    // C0,  16.4 Hz
constexpr int lastNoteMidi  = 135;   // D#10, 19.9 kHz

/*  The two Hz boxes are limited to the list's own ends rather than to a pair of round numbers that
    fall outside it: a legal number the note box cannot name leaves the two controls disagreeing
    about where the axis ends, which is what 16000 Hz used to do -- it stayed 16000 while the note
    went to the top of the list, D#9, at 9955. */
double lowestBoundHz (double concertA)   { return FrequencyScale::midiToFrequency (firstNoteMidi, concertA); }
double highestBoundHz (double concertA)  { return FrequencyScale::midiToFrequency (lastNoteMidi, concertA); }

/** The spread FrequencyScale::update insists on between the two bounds. The window clamps to it
    here so a field never shows a number the scale then goes on ignoring. */
constexpr double minimumSpread = 1.05;

/*  The page is read at the same distance as the panes it sits in front of, so its text is a step
    above the default and every measure below grows with it. */
constexpr float textHeight = 18.0f;
constexpr int groupTitleBand = 26, strokeInset = 14;

/** 15 px is written into LookAndFeel_V2::drawGroupComponentOutline with no getter to override, so
    the whole outline is drawn here instead: the title on its own band, the box under it. */
struct LargeTextLookAndFeel : juce::LookAndFeel_V4
{
    juce::Font getLabelFont (juce::Label&) override { return juce::Font (textHeight); }
    juce::Font getComboBoxFont (juce::ComboBox&) override { return juce::Font (textHeight); }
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

    /*  A choice between two states has to look like a choice: JUCE 9 dropped the RadioButton class
        altogether, so a toggle that belongs to a radio group is drawn here as the ring-and-dot
        VoceVista uses, while a lone toggle keeps the tick box that means on/off. The mutual
        exclusion itself is still the Button base class's doing -- this only changes the glyph. */
    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& button, bool, bool) override
    {
        if (button.getRadioGroupId() == 0)
        {
            juce::LookAndFeel_V4::drawToggleButton (g, button, false, false);
            return;
        }

        auto ring = juce::Rectangle<float> (14.0f, 14.0f).withCentre (
                        { 11.0f, static_cast<float> (button.getHeight()) / 2.0f });

        g.setColour (button.isEnabled() ? juce::Colour (120, 120, 128) : juce::Colour (70, 70, 76));
        g.drawEllipse (ring, 1.5f);

        if (button.getToggleState())
            g.fillEllipse (ring.reduced (2.0f));

        g.setColour (button.findColour (juce::ToggleButton::textColourId));
        g.setFont (juce::Font (textHeight));
        g.drawText (button.getButtonText(), roundToInt (ring.getRight()) + 6, 0,
                    button.getWidth() - roundToInt (ring.getRight()) - 8, button.getHeight(),
                    juce::Justification::centredLeft, true);
    }
};

/** Lives for the whole run: a look and feel has to outlast every component wearing it. */
LargeTextLookAndFeel largeText;

/*  Every number on this page is a whole one, so the fields take digits and nothing else. JUCE's own
    character restriction judges each character on its own and would let "130.5" or "--7" through as
    a paste; this splices the text about to be inserted back into the whole field and judges that
    instead, which is also what a pasted block arrives as. An empty field stays legal mid-edit, and
    goes back to its old value once the field is left. */
struct WholeNumberInputFilter : juce::TextEditor::InputFilter
{
    juce::String filterNewText (juce::TextEditor& editor, const juce::String& newInput) override
    {
        auto selected = editor.getHighlightedRegion();
        auto text = editor.getText();
        auto candidate = text.substring (0, selected.getStart()) + newInput + text.substring (selected.getEnd());

        if (candidate.length() > maxLength || ! isWholeNumber (candidate))
            return {};

        return newInput;
    }

    static constexpr int maxLength = 8;

    static bool isWholeNumber (const juce::String& text)
    {
        for (auto i = 0; i < text.length(); ++i)
            if (text[i] < '0' || text[i] > '9')
                return false;

        return true;
    }
};

/*  The two bounds share one row, so their labels are the short 下限: / 上限: and their fields are
    narrower than the rest of the page; the notation and language rows keep the wide label column
    their longer names need. */
constexpr int rangeLabelWidth = 66, noteWidth = 92, hzWidth = 66, unitWidth = 30;
constexpr int labelWidth = 96, rowGap = 10, rowHeight = 30;
constexpr int columnGap = 20, fieldGap = 8;
constexpr int buttonWidth = 104, buttonGap = 10;

/*  Five Chinese characters, or "Octave Up" with room to spare in either language. */
constexpr int octaveButtonWidth = 118;

/*  The reset names a whole action rather than answering a dialog, so its caption is the longest of
    the four -- in English as much as in Chinese, where "Restore Defaults" needs the room too. */
constexpr int resetButtonWidth = 156;

/*  The analyzer labels name a whole setting rather than one bound of it, and the page has to hold
    the longest of them in either language without ellipsising it, so they get their own -- and a
    row of their own, which is how VoceVista's analyzer page reads as well. */
constexpr int analyzerLabelWidth = 200, resolutionWidth = 116, numberWidth = 76, toWidth = 26;

/*  Four Chinese characters beside the tick, in either language, with the padding JUCE's own radio
    button leaves. One id for the pair so the two answer to each other. */
constexpr int radioWidth = 108, orientationRadioGroup = 3;

/*  VoceVista's resolution dropdowns list the width of one FFT bin, and the engine takes the nearest
    power-of-two transform from it -- at 44.1 kHz these land on 131072, 65536, 32768, 16384, 8192,
    4096, 2048, 1024 and 512 points. All three dropdowns share the list, and the three values the
    app ships with (5.4, 1.3, 43.1) are members of it, so a number read back from settings.ini
    always selects a row instead of being snapped sideways into a neighbour. */
constexpr double resolutionStepsHz[] = { 0.34, 0.7, 1.3, 2.7, 5.4, 10.8, 21.5, 43.1, 86.1 };
constexpr int numResolutionSteps = static_cast<int> (std::size (resolutionStepsHz));

constexpr double lowestUpdatesPerSecond = 1.0, highestUpdatesPerSecond = 60.0;
constexpr double lowestPitchHz = 20.0, highestPitchHz = 8000.0;

/** YIN needs two periods inside its window and the detector reads a gap of zero as a mistake, so
    the two bounds of the detect range are kept a whole hertz apart here rather than merely
    ordered. */
constexpr double minimumPitchGap = 1.0;

int resolutionIdFor (double hz)
{
    auto best = 0;
    auto bestGap = 1.0e9;

    for (auto i = 0; i < numResolutionSteps; ++i)
    {
        auto gap = std::abs (std::log (resolutionStepsHz[i] / jmax (1.0e-3, hz)));

        if (gap < bestGap)
            bestGap = gap, best = i;
    }

    return best + 1;
}

double resolutionForId (int id)
{
    return resolutionStepsHz [juce::jlimit (1, numResolutionSteps, id) - 1];
}

/*  VoceVista writes these numbers with however many digits they need: 5.40 reads as 5.4 and 12.00
    as 12, so a field never shows a precision the analysis behind it does not have. */
juce::String trimmedNumber (double value, int decimals)
{
    return juce::String (value, decimals).trimCharactersAtEnd ("0").trimCharactersAtEnd (".");
}

juce::String resolutionName (double hz)  { return trimmedNumber (hz, 2) + " Hz"; }

int noteIdFor (double hz, double concertA)
{
    auto midi = juce::roundToInt (static_cast<float> (FrequencyScale::frequencyToMidi (hz, concertA)));
    return juce::jlimit (firstNoteMidi, lastNoteMidi, midi);
}

int notationId (FrequencyScaleSettings::Notation notation)
{
    return notation == FrequencyScaleSettings::Notation::helmholtz ? 2 : 1;
}

FrequencyScaleSettings::Notation notationFromId (int id)
{
    return id == 2 ? FrequencyScaleSettings::Notation::helmholtz
                   : FrequencyScaleSettings::Notation::scientific;
}

int languageId (const juce::String& language)  { return language == "en" ? 2 : 1; }

const char* languageFromId (int id)  { return id == 2 ? "en" : "zh"; }

/*  The two rates 录音采样率 offers, and the ids the box holds them under. Numbers and a unit that
    reads the same in both languages, so neither goes through the mapping tables. */
int recordingRateId (double rate)       { return std::abs (rate - 48000.0) < 0.5 ? 2 : 1; }
double recordingRateFromId (int id)     { return id == 2 ? 48000.0 : 44100.0; }

/*  What an install whose settings.ini has never named a language starts on, and what the language
    row therefore shows before anything has been chosen. 全部设为默认 deliberately leaves the language
    out of its reach -- it is read at the next start only, so restoring it would swap the whole
    interface of the next run to undo one number -- which is why this names the start rather than a
    reset. */
constexpr const char* defaultLanguage = "en";

/** GroupComponent only draws an outline and a title and hands back no content area, so the inset
    here is the title's own band plus the stroke's indent. */
juce::Rectangle<int> contentOf (const juce::GroupComponent& box)
{
    return box.getBounds().withTrimmedTop (groupTitleBand).reduced (strokeInset);
}

/** The height a group needs for the rows it holds, title and stroke included. */
int heightOfRows (int rows)
{
    return groupTitleBand + strokeInset * 2 + rows * rowHeight + (rows - 1) * rowGap;
}

/** And for one of those rows plus a two-line note under it - the language page's restart hint. */
constexpr int hintHeight = 40;
} // namespace

/*  Two lines, both tongues, always the same: the sentence says what the *next* start will do, so it
    has to be readable whichever language the page is otherwise in -- the same reason 语言Language
    is written by hand. It is a member of the class because the header's own initialiser needs it,
    and that runs before anything in this file is in scope. Adjacent literals concatenate into one
    before the UTF-8 pointer is taken, so the newline is part of the text, not a stray escape. */
juce::String SettingWindow::restartHintText()
{
    return { juce::CharPointer_UTF8 ("修改语言必须在重启程序后生效。\n"
                                     "Please restart the program before the new language takes effect.") };
}

SettingWindow::SettingWindow (juce::Component* owner)
    : DocumentWindow ("设置"_u8, juce::Colour::fromFloatRGBA (0.10f, 0.10f, 0.11f, 1.0f),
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
    setColour (juce::ComboBox::backgroundColourId, choice);
    setColour (juce::ComboBox::textColourId, ink);
    setColour (juce::ComboBox::buttonColourId, juce::Colour (120, 120, 128));
    setColour (juce::ComboBox::outlineColourId, edge);
    setColour (juce::TextEditor::backgroundColourId, field);
    setColour (juce::TextEditor::textColourId, ink);
    setColour (juce::TextEditor::outlineColourId, edge);
    setColour (juce::TextEditor::focusedOutlineColourId, juce::Colour (130, 170, 220));
    setColour (juce::TextButton::buttonColourId, choice);
    setColour (juce::TextButton::textColourOffId, ink);
    setColour (juce::TextButton::textColourOnId, ink);
    setColour (juce::TextButton::buttonOnColourId, juce::Colour (84, 84, 92));
    setColour (juce::ToggleButton::textColourId, ink);

    /*  A combo's list is a PopupMenu, and JUCE paints that with the desktop defaults unless it is
        told otherwise -- a pale window with pale text on it. */
    setColour (juce::PopupMenu::backgroundColourId, choice);
    setColour (juce::PopupMenu::textColourId, ink);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (70, 100, 140));
    setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);

    addAndMakeVisible (group);
    addAndMakeVisible (analyzerGroup);
    addAndMakeVisible (interfaceGroup);
    addAndMakeVisible (otherGroup);

    for (auto* label : { &lowName, &highName, &notationLabel, &lowUnit, &highUnit,
                         &spectrogramLabel, &spectrumLabel, &updatesLabel, &pitchWindowLabel,
                         &detectLabel, &detectTo, &pitchMinUnit, &pitchMaxUnit,
                         &languageLabel, &languageHint, &paneWidthLabel, &paneWidthUnit,
                         &dbRangeLabel, &dbRangeUnit, &threadsLabel, &threadsHint,
                         &orientationLabel, &recordingRateLabel })
        addAndMakeVisible (label);

    addAndMakeVisible (restoreToggle);

    /*  One choice, two buttons: whichever is clicked leaves the other, and the click is what tells
        应用 there is something to apply -- a toggle nobody clicks on would leave the button greyed
        while the page already shows a different answer than the app is running. */
    for (auto* choice : { &horizontalChoice, &verticalChoice })
    {
        choice->setRadioGroupId (orientationRadioGroup);
        choice->onClick = [this]  { updateApplyButton(); };
        addAndMakeVisible (choice);
    }

    /*  The trace gets one row for two decisions: whether it is drawn at all, and in what colour.
        The swatch carries no word of its own -- a label on a square that is itself the answer would
        have to be legible on every colour the picker can produce, and white on white is the first
        one the user tries. */
    pitchShowToggle.onClick = [this]  { updateApplyButton(); };
    pitchShowToggle.setColour (juce::ToggleButton::textColourId, ink);
    pitchShowToggle.setColour (juce::ToggleButton::tickColourId, ink);
    addAndMakeVisible (pitchShowToggle);

    pitchColourButton.setTooltip ("音高线颜色：点击选择"_u8);
    pitchColourButton.onClick = [this]
    {
    #if JUCE_WINDOWS
        /*  The system's own colour dialog: it is the palette Windows already shows everywhere, and
            the one this program has no reason to redraw. CC_FULLOPEN is what opens it on the
            expanded view rather than the collapsed one, and the sixteen custom cells are kept here
            rather than rebuilt so a colour the user mixed last time is still in the box next time. */
        static COLORREF customColours[16] =
        {
            RGB (255, 255, 255), RGB (0, 0, 0),     RGB (255, 255, 0), RGB (0, 255, 255),
            RGB (255, 0, 255),   RGB (0, 255, 0),   RGB (255, 128, 0), RGB (255, 0, 0),
            RGB (0, 128, 255),   RGB (128, 0, 255), RGB (192, 192, 192), RGB (128, 128, 128),
            RGB (128, 128, 0),   RGB (0, 128, 128), RGB (128, 0, 0),     RGB (0, 0, 128)
        };

        CHOOSECOLORW choice = {};
        choice.lStructSize = sizeof (choice);
        choice.hwndOwner = static_cast<HWND> (getWindowHandle());
        choice.lpCustColors = customColours;
        choice.rgbResult = RGB (pitchColour.getRed(), pitchColour.getGreen(), pitchColour.getBlue());
        choice.Flags = CC_RGBINIT | CC_FULLOPEN | CC_ANYCOLOR;

        if (ChooseColorW (&choice))
        {
            pitchColour = juce::Colour (static_cast<juce::uint8> (GetRValue (choice.rgbResult)),
                                        static_cast<juce::uint8> (GetGValue (choice.rgbResult)),
                                        static_cast<juce::uint8> (GetBValue (choice.rgbResult)));
            pitchColourButton.setColour (juce::TextButton::buttonColourId, pitchColour);
            pitchColourButton.setColour (juce::TextButton::buttonOnColourId, pitchColour);
            updateApplyButton();
        }
    #endif
    };
    addAndMakeVisible (pitchColourButton);
    addAndMakeVisible (pitchLineLabel);

    notationBox.addItem ("Scientific 科学音高记法 (C4 = 中央C)"_u8, 1);
    notationBox.addItem ("Helmholtz 赫尔姆霍兹记法 (c¹ = 中央C)"_u8, 2);

    /*  The three resolution rows share one ladder of bin widths, so which analysis a row belongs
        to is carried by the label beside it and not by the list. These are numbers and a unit that
        reads the same in both languages, hence no _u8 suffix. */
    for (auto i = 0; i < numResolutionSteps; ++i)
    {
        auto name = resolutionName (resolutionStepsHz[i]);
        spectrogramBox.addItem (name, i + 1);
        spectrumBox.addItem (name, i + 1);
        pitchWindowBox.addItem (name, i + 1);
    }

    /*  Each language names itself in its own tongue, the way every language picker on earth does,
        so these two stay out of the mapping files -- hence the raw UTF-8 rather than the _u8
        suffix, which is what asks the mapping table. */
    languageBox.addItem (juce::String (juce::CharPointer_UTF8 ("中文")), 1);
    languageBox.addItem ("English", 2);

    recordingRateBox.addItem ("44100 Hz", 1);
    recordingRateBox.addItem ("48000 Hz", 2);

    for (auto* combo : { &lowNoteBox, &highNoteBox, &notationBox, &spectrogramBox, &spectrumBox,
                         &pitchWindowBox, &languageBox, &recordingRateBox })
    {
        combo->setEditableText (false);
        combo->addListener (this);
        addAndMakeVisible (combo);
    }

    for (auto* edit : { &lowHzEdit, &highHzEdit, &updatesEdit, &pitchMinEdit, &pitchMaxEdit,
                        &paneWidthEdit, &dbRangeEdit, &threadsEdit })
    {
        // A TextEditor carries its own font rather than asking the look and feel for one.
        edit->setFont (juce::Font (textHeight));
        edit->setInputFilter (new WholeNumberInputFilter, true);
        edit->setJustification (juce::Justification::left);
        edit->addListener (this);
        addAndMakeVisible (edit);
    }

    applyButton.onClick = [this]  { applyPending(); };

    okButton.onClick = [this]
    {
        applyPending();
        setVisible (false);
    };

    // 取消 drops the page as it stands; the next 设置… reads the values still in force.
    cancelButton.onClick = [this]  { setVisible (false); };

    resetButton.onClick = [this]  { resetToDefaults(); };

    octaveUpButton.onClick = [this]  { shiftOctaves (2.0); };
    octaveDownButton.onClick = [this]  { shiftOctaves (0.5); };

    for (auto* button : { &applyButton, &okButton, &cancelButton, &resetButton,
                          &octaveUpButton, &octaveDownButton })
        addAndMakeVisible (button);

    /*  Parented to the main window rather than left floating on its own: the point of the page is
        to watch the panes change once the change is applied. */
    addToDesktop (0, owner);

    /*  Two columns rather than one long page. A single column had already reached the bottom of a
        1080 screen -- its buttons sat under the taskbar -- and 录音采样率 is one more row on top of
        that. The groups do not depend on each other, so the scale and the analyzer take the left
        column and the interface and the rest take the right, which also leaves the page wide enough
        for the two frequency bounds to stay on one row. */
    setBounds (120, 60, 1304, 564);
    refreshFromSettings();
}

void SettingWindow::refreshFromSettings()
{
    settings = applied = getAppSettings().frequencyScale;
    analyzer = analyzerApplied = getAppSettings().analyzer;
    paneWidthPercent = paneWidthApplied = getAppSettings().spectrumPanePercent;
    dbRangeDb = dbRangeApplied = juce::roundToInt (getAppSettings().colorMap.contrastDb);
    threadLimit = threadLimitApplied = getAppSettings().analysisThreadLimit;
    recordingRate = recordingRateApplied = getAppSettings().recordingSampleRate;
    restoreApplied = getSetting ("session.restoreOnStart", "0") == "1";
    horizontalApplied = getAppSettings().spectrumHorizontal;
    pitchVisible = pitchVisibleApplied = getAppSettings().colorMap.pitchLineVisible;
    pitchColour = pitchColourApplied = getAppSettings().colorMap.pitchLineColour;
    pendingLanguage = appliedLanguage = getSetting ("language", defaultLanguage);

    refreshControls();
    updateApplyButton();
}

/*  The two members are the source of truth and the widgets are a view of them, which is what lets a
    re-read of the running settings and a reset to the shipped ones share one path. Nothing here
    sends a notification: the listeners would read the page's own write-back as a fresh edit. */
void SettingWindow::refreshControls()
{
    notationBox.setSelectedId (notationId (settings.notation), juce::dontSendNotification);
    languageBox.setSelectedId (languageId (pendingLanguage), juce::dontSendNotification);
    rebuildNoteBoxes();
    showRange();
    showAnalyzer();

    paneWidthEdit.setText (juce::String (paneWidthPercent), juce::dontSendNotification);
    dbRangeEdit.setText (juce::String (dbRangeDb), juce::dontSendNotification);

    /*  Written here rather than as a fixed string: it is the machine's own count, and it is also the
        top of the range the field above it will accept. */
    threadsHint.setText ("本机总线程数"_u8 + ": " + juce::String (totalLogicalThreads()),
                         juce::dontSendNotification);
    threadsEdit.setText (juce::String (threadLimit), juce::dontSendNotification);
    recordingRateBox.setSelectedId (recordingRateId (recordingRate), juce::dontSendNotification);
    restoreToggle.setToggleState (restoreApplied, juce::dontSendNotification);
    horizontalChoice.setToggleState (horizontalApplied, juce::dontSendNotification);
    verticalChoice.setToggleState (! horizontalApplied, juce::dontSendNotification);
    pitchShowToggle.setToggleState (pitchVisible, juce::dontSendNotification);
    pitchColourButton.setColour (juce::TextButton::buttonColourId, pitchColour);
    pitchColourButton.setColour (juce::TextButton::buttonOnColourId, pitchColour);
}

/*  The defaults are the struct members' own initialisers, so the button cannot drift behind a value
    changed in AppSettings.h the way a second list of numbers here would. It only fills the page:
    the reset is as uncommitted as a typed number, and 取消 drops it the same way.

    The language is deliberately left alone. It is not a parameter of the analysis, and it lands only
    on the next start -- restoring it would quietly change which language the whole app opens in,
    which is a bigger surprise than the number it was meant to undo. The same reasoning covers
    程序启动时打开上一次未关闭的音频文件: it describes a later run, and its own checkbox is one click
    from off without anyone having to go through 全部设为默认. */
void SettingWindow::resetToDefaults()
{
    settings = {};
    analyzer = {};
    paneWidthPercent = AppSettings{}.spectrumPanePercent;
    dbRangeDb = juce::roundToInt (AppSettings{}.colorMap.contrastDb);
    threadLimit = AppSettings{}.analysisThreadLimit;
    recordingRate = AppSettings{}.recordingSampleRate;

    notationBox.setSelectedId (notationId (settings.notation), juce::dontSendNotification);
    rebuildNoteBoxes();
    showRange();
    showAnalyzer();
    paneWidthEdit.setText (juce::String (paneWidthPercent), juce::dontSendNotification);
    dbRangeEdit.setText (juce::String (dbRangeDb), juce::dontSendNotification);
    threadsEdit.setText (juce::String (threadLimit), juce::dontSendNotification);
    recordingRateBox.setSelectedId (recordingRateId (recordingRate), juce::dontSendNotification);

    /*  The orientation is restored here because it does take effect in this run -- unlike the session
        checkbox above, which describes a later start and is left alone for the same reason as 语言. */
    horizontalChoice.setToggleState (AppSettings{}.spectrumHorizontal, juce::dontSendNotification);
    verticalChoice.setToggleState (! AppSettings{}.spectrumHorizontal, juce::dontSendNotification);
    pitchShowToggle.setToggleState (AppSettings{}.colorMap.pitchLineVisible, juce::dontSendNotification);
    pitchColour = AppSettings{}.colorMap.pitchLineColour;
    pitchColourButton.setColour (juce::TextButton::buttonColourId, pitchColour);
    pitchColourButton.setColour (juce::TextButton::buttonOnColourId, pitchColour);
    updateApplyButton();
}

void SettingWindow::rebuildNoteBoxes()
{
    auto fill = [this] (juce::ComboBox& combo, double hz)
    {
        auto selected = noteIdFor (hz, settings.concertPitchA);
        combo.clear (juce::dontSendNotification);

        for (auto midi = firstNoteMidi; midi <= lastNoteMidi; ++midi)
            combo.addItem (noteNameForMidi (midi, settings.notation), midi);

        combo.setSelectedId (selected, juce::dontSendNotification);
    };

    fill (lowNoteBox, settings.lowFrequencyHz);
    fill (highNoteBox, settings.highFrequencyHz);
}

void SettingWindow::showRange()
{
    syncing = true;
    lowHzEdit.setText (juce::String (juce::roundToInt (settings.lowFrequencyHz)), juce::dontSendNotification);
    highHzEdit.setText (juce::String (juce::roundToInt (settings.highFrequencyHz)), juce::dontSendNotification);
    syncing = false;
}

void SettingWindow::showAnalyzer()
{
    syncing = true;
    spectrogramBox.setSelectedId (resolutionIdFor (analyzer.spectrogramResolutionHz), juce::dontSendNotification);
    spectrumBox.setSelectedId (resolutionIdFor (analyzer.spectrumResolutionHz), juce::dontSendNotification);
    pitchWindowBox.setSelectedId (resolutionIdFor (analyzer.pitchWindowResolutionHz), juce::dontSendNotification);

    updatesEdit.setText (trimmedNumber (analyzer.updatesPerSecond, 2), juce::dontSendNotification);
    pitchMinEdit.setText (juce::String (juce::roundToInt (analyzer.pitchMinFrequencyHz)), juce::dontSendNotification);
    pitchMaxEdit.setText (juce::String (juce::roundToInt (analyzer.pitchMaxFrequencyHz)), juce::dontSendNotification);
    syncing = false;
}

void SettingWindow::resized()
{
    auto area = getLocalBounds().reduced (12);
    auto buttons = area.removeFromBottom (rowHeight);
    area.removeFromBottom (12);

    /*  Two columns of equal width. The left one holds the two groups that decide how the audio is
        read, the right one the two that decide how it is drawn and what the program remembers --
        so neither column is a list of things the other one is missing. */
    auto left = area.removeFromLeft ((area.getWidth() - columnGap * 2) / 2);
    area.removeFromLeft (columnGap * 2);
    auto right = area;

    group.setBounds (left.removeFromTop (heightOfRows (3)));
    left.removeFromTop (10);
    analyzerGroup.setBounds (left.removeFromTop (heightOfRows (5)));

    interfaceGroup.setBounds (right.removeFromTop (heightOfRows (6) + hintHeight));
    right.removeFromTop (10);
    otherGroup.setBounds (right.removeFromTop (heightOfRows (3)));

    auto inner = contentOf (group);

    auto nextRow = [&inner]
    {
        auto row = inner.removeFromTop (rowHeight);
        inner.removeFromTop (rowGap);
        return row;
    };

    /*  Both bounds on one row, the way VoceVista's own scale page reads: the two numbers are
        one decision, and seeing them side by side is what makes a too-narrow range obvious. */
    auto place = [] (juce::Rectangle<int> row, int x, juce::Label& name, juce::ComboBox& note,
                     juce::TextEditor& hz, juce::Label& unit)
    {
        auto y = row.getY();
        name.setBounds (x, y, rangeLabelWidth, rowHeight);
        note.setBounds (x + rangeLabelWidth + fieldGap, y, noteWidth, rowHeight);
        hz.setBounds (x + rangeLabelWidth + noteWidth + fieldGap * 2, y, hzWidth, rowHeight);
        unit.setBounds (x + rangeLabelWidth + noteWidth + hzWidth + fieldGap * 3, y, unitWidth, rowHeight);

        return x + rangeLabelWidth + noteWidth + hzWidth + unitWidth + fieldGap * 3;
    };

    auto rangeRow = nextRow();
    auto afterLow = place (rangeRow, rangeRow.getX(), lowName, lowNoteBox, lowHzEdit, lowUnit);
    place (rangeRow, afterLow + columnGap, highName, highNoteBox, highHzEdit, highUnit);

    /*  The octave buttons go under the two bounds they move rather than under the notation, because
        they are just a second way of setting the same pair of numbers. */
    auto octaveRow = nextRow();
    octaveUpButton.setBounds (octaveRow.getX(), octaveRow.getY(), octaveButtonWidth, rowHeight);
    octaveDownButton.setBounds (octaveRow.getX() + octaveButtonWidth + fieldGap, octaveRow.getY(),
                                octaveButtonWidth, rowHeight);

    auto row = nextRow();
    notationLabel.setBounds (row.getX(), row.getY(), labelWidth, rowHeight);
    notationBox.setBounds (row.getX() + labelWidth + rowGap, row.getY(), 380, rowHeight);

    /*  One setting to a row, label then field: the longest of these names needs the whole label
        column to itself in English, and VoceVista's own analyzer page lists them the same way. */
    auto analyzerInner = contentOf (analyzerGroup);

    auto nextAnalyzerRow = [&analyzerInner]
    {
        auto aRow = analyzerInner.removeFromTop (rowHeight);
        analyzerInner.removeFromTop (rowGap);
        return aRow;
    };

    auto placeField = [] (juce::Rectangle<int> aRow, juce::Label& name, juce::Component& field, int fieldWidth)
    {
        name.setBounds (aRow.getX(), aRow.getY(), analyzerLabelWidth, rowHeight);
        field.setBounds (aRow.getX() + analyzerLabelWidth + fieldGap, aRow.getY(), fieldWidth, rowHeight);
    };

    placeField (nextAnalyzerRow(), spectrogramLabel, spectrogramBox, resolutionWidth);
    placeField (nextAnalyzerRow(), spectrumLabel, spectrumBox, resolutionWidth);
    placeField (nextAnalyzerRow(), updatesLabel, updatesEdit, numberWidth);
    placeField (nextAnalyzerRow(), pitchWindowLabel, pitchWindowBox, resolutionWidth);

    /*  The detect range is one decision, so both bounds share a row with the word between them
        where VoceVista puts its "to". */
    auto detectRow = nextAnalyzerRow();
    detectLabel.setBounds (detectRow.getX(), detectRow.getY(), analyzerLabelWidth, rowHeight);

    auto minField = detectRow.getX() + analyzerLabelWidth + fieldGap;
    auto maxField = minField + numberWidth + unitWidth + fieldGap * 2 + toWidth;

    pitchMinEdit.setBounds (minField, detectRow.getY(), numberWidth, rowHeight);
    pitchMinUnit.setBounds (minField + numberWidth + 4, detectRow.getY(), unitWidth, rowHeight);
    detectTo.setBounds (minField + numberWidth + unitWidth + fieldGap, detectRow.getY(), toWidth, rowHeight);
    pitchMaxEdit.setBounds (maxField, detectRow.getY(), numberWidth, rowHeight);
    pitchMaxUnit.setBounds (maxField + numberWidth + 4, detectRow.getY(), unitWidth, rowHeight);

    auto interfaceInner = contentOf (interfaceGroup);

    /*  Both rows of this group share the analyzer's label column, because the longer of its two
        names -- in either language -- needs it, and a field that starts where the row above's
        does is what lets the eye read down the page. */
    auto nextInterfaceRow = [&interfaceInner]
    {
        auto row = interfaceInner.removeFromTop (rowHeight);
        interfaceInner.removeFromTop (rowGap);
        return row;
    };

    auto otherInner = contentOf (otherGroup);

    auto nextOtherRow = [&otherInner]
    {
        auto row = otherInner.removeFromTop (rowHeight);
        otherInner.removeFromTop (rowGap);
        return row;
    };

    /*  The two numbers of the display go first, one to a row, in the order they sit on the toolbar
        they duplicate; the language stays at the bottom with its own restart note under it, because
        it is the one row on the page that does not take effect when 应用 does. */
    auto paneRow = nextInterfaceRow();
    paneWidthLabel.setBounds (paneRow.getX(), paneRow.getY(), analyzerLabelWidth, rowHeight);
    paneWidthEdit.setBounds (paneRow.getX() + analyzerLabelWidth + fieldGap, paneRow.getY(), numberWidth, rowHeight);
    paneWidthUnit.setBounds (paneRow.getX() + analyzerLabelWidth + fieldGap + numberWidth + 4,
                             paneRow.getY(), unitWidth, rowHeight);

    auto dbRow = nextInterfaceRow();
    dbRangeLabel.setBounds (dbRow.getX(), dbRow.getY(), analyzerLabelWidth, rowHeight);
    dbRangeEdit.setBounds (dbRow.getX() + analyzerLabelWidth + fieldGap, dbRow.getY(), numberWidth, rowHeight);
    dbRangeUnit.setBounds (dbRow.getX() + analyzerLabelWidth + fieldGap + numberWidth + 4,
                           dbRow.getY(), unitWidth, rowHeight);

    auto threadsRow = nextOtherRow();
    threadsLabel.setBounds (threadsRow.getX(), threadsRow.getY(), analyzerLabelWidth, rowHeight);
    threadsEdit.setBounds (threadsRow.getX() + analyzerLabelWidth + fieldGap, threadsRow.getY(),
                           numberWidth, rowHeight);
    threadsHint.setBounds (threadsRow.getX() + analyzerLabelWidth + fieldGap + numberWidth + 8,
                           threadsRow.getY(), 260, rowHeight);

    /*  Its own row, spanning the group's width: the sentence is the whole setting, and a label of
        200 px followed by a box would push the text the user has to read into a corner. */
    auto restoreRow = nextOtherRow();
    restoreToggle.setBounds (restoreRow.getX(), restoreRow.getY(),
                             restoreRow.getWidth(), rowHeight);

    auto recordingRateRow = nextOtherRow();
    recordingRateLabel.setBounds (recordingRateRow.getX(), recordingRateRow.getY(),
                                  analyzerLabelWidth, rowHeight);
    recordingRateBox.setBounds (recordingRateRow.getX() + analyzerLabelWidth + fieldGap,
                                recordingRateRow.getY(), resolutionWidth, rowHeight);

    /*  A label and the two choices it names, on the field column every other row on this page uses:
        the setting is a choice between two states, so it is drawn as one instead of as a box that
        could also be read as a third, in-between answer. */
    auto orientationRow = nextInterfaceRow();
    orientationLabel.setBounds (orientationRow.getX(), orientationRow.getY(), analyzerLabelWidth, rowHeight);

    auto choiceX = orientationRow.getX() + analyzerLabelWidth + fieldGap;
    horizontalChoice.setBounds (choiceX, orientationRow.getY(), radioWidth, rowHeight);
    verticalChoice.setBounds (choiceX + radioWidth + fieldGap, orientationRow.getY(), radioWidth, rowHeight);

    /*  One row, three parts: the name, the decision about whether the trace is drawn at all, and the
        square that is its colour. The swatch follows the checkbox rather than the right edge of the
        group so the two read as one setting rather than as two unrelated controls. */
    auto pitchRow = nextInterfaceRow();
    pitchLineLabel.setBounds (pitchRow.getX(), pitchRow.getY(), analyzerLabelWidth, rowHeight);
    pitchShowToggle.setBounds (pitchRow.getX() + analyzerLabelWidth + fieldGap, pitchRow.getY(),
                               90, rowHeight);
    pitchColourButton.setBounds (pitchRow.getX() + analyzerLabelWidth + fieldGap + 100,
                                 pitchRow.getY(), 60, rowHeight);

    auto languageRow = nextInterfaceRow();
    languageLabel.setBounds (languageRow.getX(), languageRow.getY(), analyzerLabelWidth, rowHeight);
    languageBox.setBounds (languageRow.getX() + analyzerLabelWidth + fieldGap, languageRow.getY(), 160, rowHeight);

    /*  The restart note is two fixed lines, so it needs more than the rowGap left over by the last
        row: the group is sized for it (heightOfRows (5) + hintHeight) rather than the note being
        squeezed into one line. */
    languageHint.setBounds (interfaceInner.getX(), interfaceInner.getY(),
                            interfaceInner.getWidth(), hintHeight);

    /*  The reset belongs apart from the three that answer the dialog: it neither commits nor closes,
        it only rewrites the page, and sitting it among the answers reads like a fourth answer. */
    resetButton.setBounds (buttons.withTrimmedLeft (12).removeFromLeft (resetButtonWidth));

    auto slot = buttons.withTrimmedRight (12);
    applyButton.setBounds (slot.removeFromRight (buttonWidth));
    slot.removeFromRight (buttonGap);
    okButton.setBounds (slot.removeFromRight (buttonWidth));
    slot.removeFromRight (buttonGap);
    cancelButton.setBounds (slot.removeFromRight (buttonWidth));
}

void SettingWindow::comboBoxChanged (juce::ComboBox* combo)
{
    if (syncing)
        return;

    if (combo == &notationBox)
    {
        settings.notation = notationFromId (combo->getSelectedId());
        rebuildNoteBoxes();   // the same pitch reads "c'" where scientific read "C5"
        updateApplyButton();
        return;
    }

    if (combo == &languageBox)
    {
        pendingLanguage = languageFromId (combo->getSelectedId());
        updateApplyButton();
        return;
    }

    if (combo == &recordingRateBox)
    {
        recordingRate = recordingRateFromId (combo->getSelectedId());
        updateApplyButton();
        return;
    }

    /*  A resolution row can only land on a rung of the ladder, so the number comes back off the
        item id and the field is never typed into. */
    if (combo == &spectrogramBox || combo == &spectrumBox || combo == &pitchWindowBox)
    {
        auto hz = resolutionForId (combo->getSelectedId());

        if (combo == &spectrogramBox)  analyzer.spectrogramResolutionHz = hz;
        if (combo == &spectrumBox)     analyzer.spectrumResolutionHz = hz;
        if (combo == &pitchWindowBox)  analyzer.pitchWindowResolutionHz = hz;

        updateApplyButton();
        return;
    }

    /*  Only the bound being touched moves, and it stops at the spread the scale requires, so the
        two fields can never be shown crossed over. */
    auto hz = FrequencyScale::midiToFrequency (combo->getSelectedId(), settings.concertPitchA);

    if (combo == &lowNoteBox)
        settings.lowFrequencyHz = juce::jlimit (lowestBoundHz (settings.concertPitchA),
                                                settings.highFrequencyHz / minimumSpread, hz);
    else
        settings.highFrequencyHz = juce::jlimit (settings.lowFrequencyHz * minimumSpread,
                                                 highestBoundHz (settings.concertPitchA), hz);

    showRange();
    updateApplyButton();
}

void SettingWindow::textEditorReturnKeyPressed (juce::TextEditor& editor)  { commitValue (editor); }
void SettingWindow::textEditorFocusLost (juce::TextEditor& editor)         { commitValue (editor); }

/*  Enter and tabbing out are the two ways a field commits, and which page half the field belongs to
    decides which bounds it is checked against. */
void SettingWindow::commitValue (juce::TextEditor& editor)
{
    if (&editor == &paneWidthEdit)
        commitPaneWidth();
    else if (&editor == &dbRangeEdit)
        commitDbRange();
    else if (&editor == &threadsEdit)
        commitThreadLimit();
    else if (&editor == &updatesEdit || &editor == &pitchMinEdit || &editor == &pitchMaxEdit)
        commitAnalyzerValue (editor);
    else
        commitHz (editor);
}

/*  A percent of the window, so the same digit-only field as the rest and a clamp rather than a
    rejection: 10 is the narrowest pane whose dB labels still fit, and past 60 the long-term view
    stops being the main picture the window is for. */
void SettingWindow::commitPaneWidth()
{
    if (syncing)
        return;

    auto whole = paneWidthEdit.getText().getIntValue();

    if (whole <= 0)
    {
        paneWidthEdit.setText (juce::String (paneWidthPercent), juce::dontSendNotification);
        return;
    }

    paneWidthPercent = juce::jlimit (lowestSpectrumPanePercent, highestSpectrumPanePercent, whole);
    paneWidthEdit.setText (juce::String (paneWidthPercent), juce::dontSendNotification);
    updateApplyButton();
}

bool SettingWindow::paneWidthPending() const
{
    return paneWidthPercent != paneWidthApplied;
}

/*  The span the toolbar's contrast slider is limited to, so the two ways of setting this number
    cannot disagree about what either end of the slider means. */
void SettingWindow::commitDbRange()
{
    if (syncing)
        return;

    auto whole = dbRangeEdit.getText().getIntValue();

    if (whole <= 0)
    {
        dbRangeEdit.setText (juce::String (dbRangeDb), juce::dontSendNotification);
        return;
    }

    dbRangeDb = juce::jlimit (lowestContrastDb, highestContrastDb, whole);
    dbRangeEdit.setText (juce::String (dbRangeDb), juce::dontSendNotification);
    updateApplyButton();
}

bool SettingWindow::dbRangePending() const
{
    return dbRangeDb != dbRangeApplied;
}

/*  A count, not a code: what is in the box is what the next pass gets, up to the number of threads the
    machine has, which is written beside the field so the top of the range is not a mystery. One means
    no splitting at all -- the single walk over the file the analysis had before this row existed. */
void SettingWindow::commitThreadLimit()
{
    if (syncing)
        return;

    auto text = threadsEdit.getText().trim();

    if (text.getIntValue() <= 0 || text.isEmpty())
    {
        threadsEdit.setText (juce::String (threadLimit), juce::dontSendNotification);
        return;
    }

    threadLimit = juce::jlimit (lowestAnalysisThreadLimit, totalLogicalThreads(), text.getIntValue());
    threadsEdit.setText (juce::String (threadLimit), juce::dontSendNotification);
    updateApplyButton();
}

bool SettingWindow::threadLimitPending() const
{
    return threadLimit != threadLimitApplied;
}

void SettingWindow::commitAnalyzerValue (const juce::TextEditor& editor)
{
    if (syncing)
        return;

    /*  The box takes digits only, so an empty one is the sole reading that is not a number; it goes
        back to the value the page was showing rather than becoming zero updates a second. */
    auto whole = editor.getText().getIntValue();

    if (whole <= 0)
    {
        showAnalyzer();
        return;
    }

    if (&editor == &updatesEdit)
    {
        analyzer.updatesPerSecond = juce::jlimit (lowestUpdatesPerSecond, highestUpdatesPerSecond,
                                                  static_cast<double> (whole));
    }
    else
    {
        /*  YIN needs two periods of the lowest note inside its window, so a detect range whose
            bounds have crossed is not a setting the detector can use; the field being typed into
            stops short of the other one instead. */
        auto hz = static_cast<double> (whole);

        if (&editor == &pitchMinEdit)
            analyzer.pitchMinFrequencyHz = juce::jlimit (lowestPitchHz,
                                                         analyzer.pitchMaxFrequencyHz - minimumPitchGap, hz);
        else
            analyzer.pitchMaxFrequencyHz = juce::jlimit (analyzer.pitchMinFrequencyHz + minimumPitchGap,
                                                         highestPitchHz, hz);
    }

    showAnalyzer();
    updateApplyButton();
}

void SettingWindow::commitHz (const juce::TextEditor& editor)
{
    if (syncing)
        return;

    auto hz = static_cast<double> (editor.getText().getIntValue());

    if (hz <= 0.0)
    {
        showRange();   // an empty field goes back to the number it was showing
        return;
    }

    auto wasLow = settings.lowFrequencyHz;
    auto wasHigh = settings.highFrequencyHz;

    if (&editor == &lowHzEdit)
        settings.lowFrequencyHz = juce::jlimit (lowestBoundHz (settings.concertPitchA),
                                                settings.highFrequencyHz / minimumSpread, hz);
    else
        settings.highFrequencyHz = juce::jlimit (settings.lowFrequencyHz * minimumSpread,
                                                 highestBoundHz (settings.concertPitchA), hz);

    // Pressing enter and then tabbing out is one edit, not two.
    if (settings.lowFrequencyHz == wasLow && settings.highFrequencyHz == wasHigh)
        return;

    showRange();
    rebuildNoteBoxes();
    updateApplyButton();
}

/*  Both bounds move by the same factor, so the span between them is untouched and the spread the
    scale insists on needs no re-check. The factor gives up before either bound leaves the note
    list: an octave that would push the top past D#10 becomes as much of an octave as will fit,
    since a button that silently does nothing is worse than one that stops short. */
void SettingWindow::shiftOctaves (double factor)
{
    auto lowest = lowestBoundHz (settings.concertPitchA);
    auto highest = highestBoundHz (settings.concertPitchA);

    if (factor > 1.0)
        factor = juce::jlimit (1.0, 2.0, highest / settings.highFrequencyHz);
    else
        factor = juce::jlimit (0.5, 1.0, lowest / settings.lowFrequencyHz);

    if (factor == 1.0)
        return;

    settings.lowFrequencyHz *= factor;
    settings.highFrequencyHz *= factor;

    showRange();
    rebuildNoteBoxes();
    updateApplyButton();
}

void SettingWindow::applyPending()
{
    if (! hasPendingChanges())
        return;

    /*  The halves commit differently: the scale and the analyzer go to the engine, which has to
        re-run the analysis over the file; the pane width, the dB span, the thread ceiling and the
        orientation change only how things are drawn or how the next pass is spread; and the language
        and the session checkbox go to settings.ini for the next start. Moving any of the last six
        alone must not cost a pass over the audio. */
    auto scaleChanged = scalePending();
    auto analyzerChanged = analyzerPending();
    auto paneChanged = paneWidthPending();
    auto rangeChanged = dbRangePending();
    auto threadsChanged = threadLimitPending();
    auto orientationChanged = horizontalChoice.getToggleState() != horizontalApplied;
    auto pitchChanged = pitchPending();
    auto rateChanged = recordingRate != recordingRateApplied;

    applied = settings;
    analyzerApplied = analyzer;
    paneWidthApplied = paneWidthPercent;
    dbRangeApplied = dbRangeDb;
    threadLimitApplied = threadLimit;
    pitchVisibleApplied = pitchShowToggle.getToggleState();
    pitchColourApplied = pitchColour;
    recordingRateApplied = recordingRate;

    if (pendingLanguage != appliedLanguage)
    {
        appliedLanguage = pendingLanguage;
        setSetting ("language", appliedLanguage);   // read by the next start, not this one
    }

    /*  Also a next-start switch, and also written straight to settings.ini: nothing in this run reads
        it back, which is why it commits here rather than going through the engine with the rest. */
    if (restoreToggle.getToggleState() != restoreApplied)
    {
        restoreApplied = restoreToggle.getToggleState();
        setSetting ("session.restoreOnStart", restoreApplied ? "1" : "0");
    }

    /*  The orientation is a drawing decision, not an analysis one, so it is saved through the same
        path the pane width uses and reaches the engine with the rest of AppSettings -- which is also
        why it is not in AnalyzerSettings' comparison: turning the pane over must not cost a pass. */
    if (orientationChanged)
    {
        horizontalApplied = horizontalChoice.getToggleState();
        saveSpectrumHorizontal (horizontalApplied);
    }

    if (pitchChanged)
        savePitchLineSettings (pitchVisibleApplied, pitchColourApplied);

    if (rateChanged)
        saveRecordingSampleRate (recordingRateApplied);

    if ((scaleChanged || analyzerChanged || paneChanged || rangeChanged || threadsChanged
          || orientationChanged || pitchChanged || rateChanged) && onApply)
        onApply (applied, analyzerApplied, paneWidthApplied, dbRangeApplied, threadLimitApplied,
                 horizontalApplied, pitchVisibleApplied, pitchColourApplied, recordingRateApplied);

    updateApplyButton();
}

bool SettingWindow::scalePending() const
{
    return settings.lowFrequencyHz != applied.lowFrequencyHz
        || settings.highFrequencyHz != applied.highFrequencyHz
        || settings.notation != applied.notation;
}

bool SettingWindow::analyzerPending() const
{
    return analyzer.spectrogramResolutionHz != analyzerApplied.spectrogramResolutionHz
        || analyzer.spectrumResolutionHz != analyzerApplied.spectrumResolutionHz
        || analyzer.updatesPerSecond != analyzerApplied.updatesPerSecond
        || analyzer.pitchWindowResolutionHz != analyzerApplied.pitchWindowResolutionHz
        || analyzer.pitchMinFrequencyHz != analyzerApplied.pitchMinFrequencyHz
        || analyzer.pitchMaxFrequencyHz != analyzerApplied.pitchMaxFrequencyHz;
}

bool SettingWindow::pitchPending() const
{
    return pitchShowToggle.getToggleState() != pitchVisibleApplied
        || pitchColour != pitchColourApplied;
}

bool SettingWindow::hasPendingChanges() const
{
    return scalePending() || analyzerPending() || paneWidthPending() || dbRangePending()
        || threadLimitPending() || pitchPending() || recordingRate != recordingRateApplied
        || restoreToggle.getToggleState() != restoreApplied
        || horizontalChoice.getToggleState() != horizontalApplied
        || pendingLanguage != appliedLanguage;
}

void SettingWindow::updateApplyButton()
{
    applyButton.setEnabled (hasPendingChanges());
}

} // namespace vs
