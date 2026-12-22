#include "SettingsPanel.h"

namespace vs
{

namespace
{
constexpr int firstNoteMidi = 12;
constexpr int lastNoteMidi  = 135;
constexpr double minimumSpread = 1.05;

double lowestBoundHz (double concertA)   { return FrequencyScale::midiToFrequency (firstNoteMidi, concertA); }
double highestBoundHz (double concertA)  { return FrequencyScale::midiToFrequency (lastNoteMidi, concertA); }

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

int languageId (const juce::String& language)   { return language == "en" ? 2 : 1; }
juce::String languageFromId (int id)            { return id == 2 ? "en" : "zh"; }

juce::String defaultSystemLanguage()
{
    return juce::SystemStats::getUserLanguage().toLowerCase().startsWith ("zh") ? "zh" : "en";
}

constexpr int groupTitleBand = 18, strokeInset = 8, rowHeight = 26, rowGap = 4;

juce::Rectangle<int> contentOf (const juce::GroupComponent& box)
{
    return box.getBounds().withTrimmedTop (groupTitleBand).reduced (strokeInset, 4);
}
}

SettingsPanel::SettingsPanel()
{
    setLookAndFeel (&lookAndFeel);
    setOpaque (true);

    const auto ink = juce::Colour (222, 222, 226);
    const auto field = juce::Colour (38, 38, 42);
    const auto outline = juce::Colour (72, 72, 78);

    titleLabel.setFont (juce::Font (14.0f, juce::Font::bold));
    titleLabel.setColour (juce::Label::textColourId, ink);
    addAndMakeVisible (titleLabel);

    for (auto* group : { &scaleGroup, &interfaceGroup })
    {
        group->setColour (juce::GroupComponent::textColourId, ink);
        group->setColour (juce::GroupComponent::outlineColourId, outline);
        addAndMakeVisible (*group);
    }

    for (auto* label : { &lowName, &highName, &notationLabel, &lowUnit, &highUnit,
                         &paneWidthLabel, &paneWidthUnit, &dbRangeLabel, &dbRangeUnit,
                         &orientationLabel, &pitchLineLabel, &languageLabel })
    {
        label->setColour (juce::Label::textColourId, ink);
        addAndMakeVisible (*label);
    }

    notationBox.addItem ("Scientific 科学音高记法 (C4 = 中央C)"_u8, 1);
    notationBox.addItem ("Helmholtz 赫尔姆霍兹记法 (c¹ = 中央C)"_u8, 2);
    languageBox.addItem (juce::String (juce::CharPointer_UTF8 ("中文")), 1);
    languageBox.addItem ("English", 2);

    for (auto* combo : { &lowNoteBox, &highNoteBox, &notationBox, &languageBox })
    {
        combo->setEditableText (false);
        combo->addListener (this);
        addAndMakeVisible (*combo);
    }

    for (auto* edit : { &lowHzEdit, &highHzEdit, &paneWidthEdit, &dbRangeEdit })
    {
        edit->setFont (juce::Font (12.0f));
        edit->setInputRestrictions (5, "0123456789");
        edit->setJustification (juce::Justification::centredLeft);
        edit->setColour (juce::TextEditor::textColourId, ink);
        edit->setColour (juce::TextEditor::backgroundColourId, field);
        edit->setColour (juce::TextEditor::outlineColourId, outline);
        addAndMakeVisible (*edit);
    }

    octaveUpButton.onClick = [this]   { shiftOctaves (2.0); };
    octaveDownButton.onClick = [this] { shiftOctaves (0.5); };

    for (auto* choice : { &horizontalChoice, &verticalChoice })
    {
        choice->setRadioGroupId (41);
        choice->setColour (juce::ToggleButton::textColourId, ink);
        addAndMakeVisible (*choice);
    }

    pitchShowToggle.setColour (juce::ToggleButton::textColourId, ink);
    pitchShowToggle.setColour (juce::ToggleButton::tickColourId, ink);
    addAndMakeVisible (pitchShowToggle);

    pitchColourButton.setTooltip ("音高线颜色：点击选择"_u8);
    pitchColourButton.onClick = [this]
    {
        juce::PopupMenu menu;
        menu.addItem (1, "白"_u8);
        menu.addItem (2, "黄"_u8);
        menu.addItem (3, "绿"_u8);
        menu.addItem (4, "青"_u8);
        menu.addItem (5, "蓝"_u8);
        menu.addItem (6, "品红"_u8);
        menu.addItem (7, "红"_u8);
        menu.addItem (8, "橙"_u8);
        menu.addItem (9, "黑"_u8);

        juce::Component::SafePointer<SettingsPanel> safe (this);

        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&pitchColourButton),
                            [safe] (int result)
                            {
                                static const juce::uint32 palette[] =
                                {
                                    0xffffffff, 0xffffff00, 0xff00ff00, 0xff00ffff,
                                    0xff0000ff, 0xffff00ff, 0xffff0000, 0xffff8000, 0xff000000
                                };

                                if (safe == nullptr || result < 1
                                    || result > static_cast<int> (std::size (palette)))
                                    return;

                                safe->pitchColour = juce::Colour (palette[result - 1]);
                                safe->updateColourSwatch();
                            });
    };
    addAndMakeVisible (pitchColourButton);

    languageHint.setText (juce::String (juce::CharPointer_UTF8 ("修改语言必须在重启程序后生效。\n"
                                                                "Please restart the program before the new language takes effect.")),
                          juce::dontSendNotification);
    languageHint.setFont (juce::Font (9.5f));
    languageHint.setColour (juce::Label::textColourId, ink.withMultipliedAlpha (0.8f));
    languageHint.setJustificationType (juce::Justification::topLeft);
    languageHint.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (languageHint);

    resetButton.onClick = [this]   { resetToDefaults(); };
    cancelButton.onClick = [this]
    {
        setVisible (false);
        if (onCancel != nullptr)
            onCancel();
    };
    okButton.onClick = [this]      { applyAndClose(); };

    for (auto* button : { &octaveUpButton, &octaveDownButton, &resetButton,
                          &cancelButton, &okButton })
        addAndMakeVisible (*button);
}

SettingsPanel::~SettingsPanel()
{
    setLookAndFeel (nullptr);
}

void SettingsPanel::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour::fromFloatRGBA (0.10f, 0.10f, 0.11f, 1.0f));
}

void SettingsPanel::resized()
{
    auto area = getLocalBounds().reduced (8);

    titleLabel.setBounds (area.removeFromTop (20));
    area.removeFromTop (2);

    auto buttons = area.removeFromBottom (30);
    area.removeFromBottom (4);

    auto left = area.removeFromLeft ((area.getWidth() - 10) / 2);
    area.removeFromLeft (10);
    auto right = area;

    scaleGroup.setBounds (left);
    interfaceGroup.setBounds (right);

    {
        auto inner = contentOf (scaleGroup);

        auto nextRow = [&inner]
        {
            auto row = inner.removeFromTop (rowHeight);
            inner.removeFromTop (rowGap);
            return row;
        };

        auto placeBound = [] (juce::Rectangle<int> row, juce::Label& name, juce::ComboBox& note,
                              juce::TextEditor& hz, juce::Label& unit)
        {
            name.setBounds (row.removeFromLeft (42));
            note.setBounds (row.removeFromLeft (92));
            hz.setBounds (row.removeFromLeft (58).reduced (0, 3));
            unit.setBounds (row.removeFromLeft (22));
        };

        auto row = nextRow();
        placeBound (row, lowName, lowNoteBox, lowHzEdit, lowUnit);

        row = nextRow();
        placeBound (row, highName, highNoteBox, highHzEdit, highUnit);

        row = nextRow();
        octaveUpButton.setBounds (row.removeFromLeft (104));
        row.removeFromLeft (6);
        octaveDownButton.setBounds (row.removeFromLeft (104));

        row = nextRow();
        notationLabel.setBounds (row.removeFromLeft (52));
        notationBox.setBounds (row);
    }

    {
        auto inner = contentOf (interfaceGroup);

        auto nextRow = [&inner]
        {
            auto row = inner.removeFromTop (rowHeight);
            inner.removeFromTop (rowGap);
            return row;
        };

        auto placeNumber = [] (juce::Rectangle<int> row, juce::Label& label, juce::TextEditor& edit,
                               juce::Label& unit)
        {
            label.setBounds (row.removeFromLeft (112));
            edit.setBounds (row.removeFromLeft (48).reduced (0, 3));
            unit.setBounds (row.removeFromLeft (24));
        };

        auto row = nextRow();
        placeNumber (row, paneWidthLabel, paneWidthEdit, paneWidthUnit);

        row = nextRow();
        placeNumber (row, dbRangeLabel, dbRangeEdit, dbRangeUnit);

        row = nextRow();
        orientationLabel.setBounds (row.removeFromLeft (126));
        horizontalChoice.setBounds (row.removeFromLeft (70));
        verticalChoice.setBounds (row.removeFromLeft (70));

        row = nextRow();
        pitchLineLabel.setBounds (row.removeFromLeft (52));
        pitchShowToggle.setBounds (row.removeFromLeft (56));
        pitchColourButton.setBounds (row.removeFromLeft (46).reduced (0, 3));

        row = nextRow();
        languageLabel.setBounds (row.removeFromLeft (64));
        languageBox.setBounds (row.removeFromLeft (110));

        languageHint.setBounds (inner.removeFromTop (26));
    }

    resetButton.setBounds (buttons.removeFromLeft (110));
    okButton.setBounds (buttons.removeFromRight (64));
    buttons.removeFromRight (6);
    cancelButton.setBounds (buttons.removeFromRight (64));
}

void SettingsPanel::updateColourSwatch()
{
    pitchColourButton.setColour (juce::TextButton::buttonColourId, pitchColour);
    pitchColourButton.setColour (juce::TextButton::buttonOnColourId, pitchColour);
    pitchColourButton.repaint();
}

void SettingsPanel::rebuildNoteBoxes()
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

void SettingsPanel::showRange()
{
    syncing = true;
    shownLowHz = juce::String (juce::roundToInt (settings.lowFrequencyHz));
    shownHighHz = juce::String (juce::roundToInt (settings.highFrequencyHz));
    lowHzEdit.setText (shownLowHz, juce::dontSendNotification);
    highHzEdit.setText (shownHighHz, juce::dontSendNotification);
    syncing = false;
}

void SettingsPanel::refreshFromSettings()
{
    settings = getAppSettings().frequencyScale;
    horizontal = getAppSettings().spectrumHorizontal;
    pitchVisible = getAppSettings().colorMap.pitchLineVisible;
    pitchColour = getAppSettings().colorMap.pitchLineColour.withAlpha (1.0f);
    language = getSetting ("language", defaultSystemLanguage());

    syncing = true;
    notationBox.setSelectedId (notationId (settings.notation), juce::dontSendNotification);
    languageBox.setSelectedId (languageId (language), juce::dontSendNotification);
    rebuildNoteBoxes();
    showRange();
    paneWidthEdit.setText (juce::String (getAppSettings().spectrumPanePercent), juce::dontSendNotification);
    dbRangeEdit.setText (juce::String (juce::roundToInt (getAppSettings().colorMap.contrastDb)),
                         juce::dontSendNotification);
    horizontalChoice.setToggleState (horizontal, juce::dontSendNotification);
    verticalChoice.setToggleState (! horizontal, juce::dontSendNotification);
    pitchShowToggle.setToggleState (pitchVisible, juce::dontSendNotification);
    updateColourSwatch();
    syncing = false;
}

void SettingsPanel::comboBoxChanged (juce::ComboBox* combo)
{
    if (syncing)
        return;

    if (combo == &notationBox)
    {
        settings.notation = notationFromId (combo->getSelectedId());
        rebuildNoteBoxes();
        return;
    }

    if (combo == &languageBox)
    {
        language = languageFromId (combo->getSelectedId());
        return;
    }

    auto hz = FrequencyScale::midiToFrequency (combo->getSelectedId(), settings.concertPitchA);

    if (combo == &lowNoteBox)
        settings.lowFrequencyHz = juce::jlimit (lowestBoundHz (settings.concertPitchA),
                                                settings.highFrequencyHz / minimumSpread, hz);
    else
        settings.highFrequencyHz = juce::jlimit (settings.lowFrequencyHz * minimumSpread,
                                                 highestBoundHz (settings.concertPitchA), hz);

    showRange();
}

void SettingsPanel::shiftOctaves (double factor)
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
}

void SettingsPanel::commitHzFields()
{
    /*  只有用户真的改过 Hz 输入框才把文本解析回来：界面显示的是四舍五入后的整数，
        没改过却拿它改写内部值，会把 65.5 变成 66、八度回去也对不上。 */
    if (lowHzEdit.getText() != shownLowHz)
    {
        if (auto hz = lowHzEdit.getText().getIntValue(); hz > 0)
            settings.lowFrequencyHz = juce::jlimit (lowestBoundHz (settings.concertPitchA),
                                                    settings.highFrequencyHz / minimumSpread,
                                                    static_cast<double> (hz));
    }

    if (highHzEdit.getText() != shownHighHz)
    {
        if (auto hz = highHzEdit.getText().getIntValue(); hz > 0)
            settings.highFrequencyHz = juce::jlimit (settings.lowFrequencyHz * minimumSpread,
                                                     highestBoundHz (settings.concertPitchA),
                                                     static_cast<double> (hz));
    }

    showRange();
    rebuildNoteBoxes();
}

void SettingsPanel::resetToDefaults()
{
    settings = FrequencyScaleSettings{};
    horizontal = AppSettings{}.spectrumHorizontal;
    pitchVisible = AppSettings{}.colorMap.pitchLineVisible;
    pitchColour = AppSettings{}.colorMap.pitchLineColour;

    syncing = true;
    notationBox.setSelectedId (notationId (settings.notation), juce::dontSendNotification);
    rebuildNoteBoxes();
    showRange();
    paneWidthEdit.setText (juce::String (AppSettings{}.spectrumPanePercent), juce::dontSendNotification);
    dbRangeEdit.setText (juce::String (juce::roundToInt (AppSettings{}.colorMap.contrastDb)),
                         juce::dontSendNotification);
    horizontalChoice.setToggleState (horizontal, juce::dontSendNotification);
    verticalChoice.setToggleState (! horizontal, juce::dontSendNotification);
    pitchShowToggle.setToggleState (pitchVisible, juce::dontSendNotification);
    updateColourSwatch();
    syncing = false;
}

void SettingsPanel::applyAndClose()
{
    commitHzFields();

    const auto paneWidth = paneWidthEdit.getText().getIntValue();
    const auto panePercent = paneWidth > 0
        ? juce::jlimit (lowestSpectrumPanePercent, highestSpectrumPanePercent, paneWidth)
        : getAppSettings().spectrumPanePercent;

    const auto dbRange = dbRangeEdit.getText().getIntValue();
    const auto dbRangeDb = dbRange > 0
        ? juce::jlimit (lowestContrastDb, highestContrastDb, dbRange)
        : juce::roundToInt (getAppSettings().colorMap.contrastDb);

    horizontal = horizontalChoice.getToggleState();
    pitchVisible = pitchShowToggle.getToggleState();
    language = languageFromId (languageBox.getSelectedId());

    const auto scale = settings;
    setVisible (false);

    if (onApply != nullptr)
        onApply (scale, panePercent, dbRangeDb, horizontal, pitchVisible, pitchColour, language);
}

} // namespace vs
