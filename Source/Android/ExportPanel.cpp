#include "ExportPanel.h"

namespace vs
{

namespace
{
constexpr int radioGroup = 51;
constexpr int groupTitleBand = 18;
}

juce::String ExportPanel::extensionForFormat (int format)
{
    if (format == bmp)   return ".bmp";
    if (format == webp)  return ".webp";
    return format == jpg ? ".jpg" : ".png";
}

juce::String ExportPanel::cursorStamp (double seconds)
{
    const auto total = juce::jmax (0, static_cast<int> (std::llround (seconds)));
    const auto hours = total / 3600;
    const auto minutes = (total % 3600) / 60;
    const auto plain = total % 60;

    if (hours > 0)
        return juce::String::formatted ("%02d-%02d-%02ds", hours, minutes, plain);

    return juce::String::formatted ("%02d-%02ds", minutes, plain);
}

ExportPanel::ExportPanel()
{
    setLookAndFeel (&lookAndFeel);

    const auto ink = juce::Colour (222, 222, 226);
    const auto field = juce::Colour (38, 38, 42);
    const auto choice = juce::Colour (62, 62, 68);
    const auto edge = juce::Colour (90, 90, 96);

    titleLabel.setFont (juce::Font (14.0f, juce::Font::bold));
    titleLabel.setColour (juce::Label::textColourId, ink);
    addAndMakeVisible (titleLabel);

    for (auto* group : { &scopeGroup, &viewsGroup, &outputGroup })
    {
        group->setColour (juce::GroupComponent::textColourId, ink);
        group->setColour (juce::GroupComponent::outlineColourId, juce::Colour (72, 72, 78));
        addAndMakeVisible (*group);
    }

    for (auto* toggle : { &wholeChoice, &viewsChoice })
    {
        toggle->setRadioGroupId (radioGroup);
        toggle->setColour (juce::ToggleButton::textColourId, ink);
        addAndMakeVisible (*toggle);
    }

    auto rememberScope = [this]
    {
        setSetting ("export.scopeWholeWindow", wholeChoice.getToggleState() ? "1" : "0");
        updateViewsEnabled();
        updateSelection();
    };
    wholeChoice.onClick = rememberScope;
    viewsChoice.onClick = rememberScope;

    for (auto* toggle : { &keyboardToggle, &longTermToggle, &shortTermToggle })
    {
        toggle->setClickingTogglesState (true);
        toggle->setColour (juce::ToggleButton::textColourId, ink);
        toggle->setColour (juce::ToggleButton::tickColourId, ink);
        toggle->setColour (juce::ToggleButton::tickDisabledColourId, juce::Colour (120, 120, 128));
        toggle->onClick = [this]
        {
            juce::StringArray ids;
            const auto views = selectedViews();

            for (auto id : { longTerm, shortTerm, keyboard })
                if (views.contains (id))
                    ids.add (juce::String (id));

            setSetting ("export.views", ids.joinIntoString (","));
            updateSelection();
        };
        addAndMakeVisible (*toggle);
    }

    nameLabel.setColour (juce::Label::textColourId, ink);
    formatLabel.setColour (juce::Label::textColourId, ink);
    addAndMakeVisible (nameLabel);
    addAndMakeVisible (formatLabel);

    nameEdit.setFont (juce::Font (12.0f));
    nameEdit.setColour (juce::TextEditor::backgroundColourId, field);
    nameEdit.setColour (juce::TextEditor::textColourId, ink);
    nameEdit.setColour (juce::TextEditor::outlineColourId, edge);
    nameEdit.onReturnKey = [this] { exportNow(); };
    addAndMakeVisible (nameEdit);

    formatBox.addItem ("PNG", png);
    formatBox.addItem ("JPG", jpg);
    formatBox.addItem ("BMP", bmp);
    formatBox.addItem ("WebP", webp);
    formatBox.setSelectedId (png, juce::dontSendNotification);
    formatBox.setColour (juce::ComboBox::backgroundColourId, choice);
    formatBox.setColour (juce::ComboBox::textColourId, ink);
    formatBox.setColour (juce::ComboBox::outlineColourId, edge);
    addAndMakeVisible (formatBox);

    exportButton.onClick = [this] { exportNow(); };
    closeButton.onClick = [this]
    {
        setVisible (false);

        if (onClose != nullptr)
            onClose();
    };
    addAndMakeVisible (exportButton);
    addAndMakeVisible (closeButton);
}

ExportPanel::~ExportPanel()
{
    setLookAndFeel (nullptr);
}

juce::Rectangle<int> ExportPanel::cardBounds() const
{
    const auto bounds = getLocalBounds();
    const auto width = juce::jlimit (340, 420, juce::roundToInt (static_cast<float> (bounds.getWidth()) * 0.48f));
    const auto height = juce::jlimit (192, 210, juce::roundToInt (static_cast<float> (bounds.getHeight()) * 0.53f));
    const auto w = juce::jmin (width, juce::jmax (1, bounds.getWidth() - 12));
    const auto h = juce::jmin (height, juce::jmax (1, bounds.getHeight() - 8));

    return juce::Rectangle<int> ((bounds.getWidth() - w) / 2, (bounds.getHeight() - h) / 2, w, h);
}

void ExportPanel::paint (juce::Graphics& g)
{
    const auto box = cardBounds().toFloat();
    g.setColour (juce::Colour (0xff242428));
    g.fillRoundedRectangle (box, 10.0f);
    g.setColour (juce::Colour (0xff57575f));
    g.drawRoundedRectangle (box.reduced (0.5f), 10.0f, 1.0f);
}

void ExportPanel::visibilityChanged()
{
    updateSelection();
}

void ExportPanel::updateSelection()
{
    if (onSelectionChanged != nullptr)
        onSelectionChanged (selectedViews(), isVisible() && viewsChoice.getToggleState());
}

void ExportPanel::refreshFromSettings (const juce::String& suggestedStem, bool keyboardShown, bool spectrumShown)
{
    keyboardAvailable = keyboardShown;
    shortTermAvailable = spectrumShown;

    const auto wholeLastTime = getSetting ("export.scopeWholeWindow") == "1";
    wholeChoice.setToggleState (wholeLastTime, juce::dontSendNotification);
    viewsChoice.setToggleState (! wholeLastTime, juce::dontSendNotification);

    const auto storedViews = getSetting ("export.views");

    for (auto* toggle : { &keyboardToggle, &longTermToggle, &shortTermToggle })
    {
        const auto id = toggle == &longTermToggle ? longTerm
                      : toggle == &shortTermToggle ? shortTerm
                                                   : keyboard;
        auto checked = storedViews.isEmpty()
                         ? true
                         : juce::StringArray::fromTokens (storedViews, ",", {}).contains (juce::String (id));

        if (toggle == &keyboardToggle && ! keyboardAvailable)
            checked = false;
        if (toggle == &shortTermToggle && ! shortTermAvailable)
            checked = false;

        toggle->setToggleState (checked, juce::dontSendNotification);
    }

    updateViewsEnabled();
    nameEdit.setText (suggestedStem, false);
    updateSelection();
}

void ExportPanel::updateViewsEnabled()
{
    const auto views = viewsChoice.getToggleState();
    keyboardToggle.setEnabled (views && keyboardAvailable);
    longTermToggle.setEnabled (views);
    shortTermToggle.setEnabled (views && shortTermAvailable);
}

juce::SparseSet<int> ExportPanel::selectedViews() const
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

void ExportPanel::exportNow()
{
    const auto whole = wholeChoice.getToggleState();
    const auto views = selectedViews();
    auto stem = nameEdit.getText().trim();

    if (stem.isEmpty() || (! whole && views.size() == 0))
        return;

    const auto lower = stem.toLowerCase();

    for (auto* suffix : { ".jpeg", ".webp", ".png", ".jpg", ".bmp" })
    {
        const auto length = static_cast<int> (juce::CharPointer_UTF8 (suffix).length());

        if (lower.endsWith (suffix))
        {
            stem = stem.substring (0, stem.length() - length);
            break;
        }
    }

    const auto format = formatBox.getSelectedId();
    setVisible (false);

    if (onExport != nullptr)
        onExport (views, whole, format, stem);
}

void ExportPanel::resized()
{
    auto area = cardBounds().reduced (10, 6);

    titleLabel.setBounds (area.removeFromTop (18));
    area.removeFromTop (2);

    auto buttons = area.removeFromBottom (24);
    area.removeFromBottom (3);

    auto contentOf = [] (const juce::GroupComponent& group)
    {
        return group.getBounds().withTrimmedTop (groupTitleBand).reduced (8, 2);
    };

    auto scopeArea = area.removeFromTop (40);
    area.removeFromTop (4);
    auto viewsArea = area.removeFromTop (40);
    area.removeFromTop (4);
    auto outputArea = area;

    scopeGroup.setBounds (scopeArea);
    viewsGroup.setBounds (viewsArea);
    outputGroup.setBounds (outputArea);

    {
        auto row = contentOf (scopeGroup);
        const auto half = row.getWidth() / 2;
        wholeChoice.setBounds (row.removeFromLeft (half).reduced (1, 0));
        viewsChoice.setBounds (row.reduced (1, 0));
    }

    {
        auto row = contentOf (viewsGroup);
        keyboardToggle.setBounds (row.removeFromLeft (row.getWidth() * 38 / 100).reduced (1, 0));
        longTermToggle.setBounds (row.removeFromLeft (row.getWidth() / 2).reduced (1, 0));
        shortTermToggle.setBounds (row.reduced (1, 0));
    }

    {
        auto inner = contentOf (outputGroup);
        auto row = inner.withSizeKeepingCentre (inner.getWidth(), juce::jmin (22, inner.getHeight()));
        nameLabel.setBounds (row.removeFromLeft (60));
        formatBox.setBounds (row.removeFromRight (84).reduced (0, 1));
        formatLabel.setBounds (row.removeFromRight (48));
        nameEdit.setBounds (row.reduced (0, 1));
    }

    closeButton.setBounds (buttons.removeFromRight (68));
    buttons.removeFromRight (8);
    exportButton.setBounds (buttons.removeFromRight (68));
}

} // namespace vs
