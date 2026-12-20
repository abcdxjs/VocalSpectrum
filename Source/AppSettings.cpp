#include "AppSettings.h"

#include <algorithm>

namespace vs
{

namespace
{
AppSettings loadPersistedSettings();
}

AppSettings& getAppSettings()
{
    static AppSettings settings = loadPersistedSettings();
    return settings;
}

const char* notationName (FrequencyScaleSettings::Notation notation)
{
    switch (notation)
    {
        case FrequencyScaleSettings::Notation::helmholtz:  return "helmholtz";
        case FrequencyScaleSettings::Notation::galinje:    return "galinje";
        case FrequencyScaleSettings::Notation::latin:      return "latin";
        case FrequencyScaleSettings::Notation::scientific: break;
    }

    return "scientific";
}

FrequencyScaleSettings::Notation notationFromName (const juce::String& name)
{
    if (name == "helmholtz")   return FrequencyScaleSettings::Notation::helmholtz;
    if (name == "galinje")     return FrequencyScaleSettings::Notation::galinje;
    if (name == "latin")       return FrequencyScaleSettings::Notation::latin;

    return FrequencyScaleSettings::Notation::scientific;
}

void saveFrequencyScaleSettings (const FrequencyScaleSettings& settings)
{
    setSetting ("frequencyScale.lowHz",  juce::String (settings.lowFrequencyHz, 3));
    setSetting ("frequencyScale.highHz", juce::String (settings.highFrequencyHz, 3));
    setSetting ("frequencyScale.notation", notationName (settings.notation));
}

void saveAnalyzerSettings (const AnalyzerSettings& settings)
{
    setSetting ("analyzer.spectrogramResolutionHz", juce::String (settings.spectrogramResolutionHz, 3));
    setSetting ("analyzer.spectrumResolutionHz",    juce::String (settings.spectrumResolutionHz, 3));
    setSetting ("analyzer.updatesPerSecond",        juce::String (settings.updatesPerSecond, 3));
    setSetting ("analyzer.pitchWindowResolutionHz", juce::String (settings.pitchWindowResolutionHz, 3));
    setSetting ("analyzer.pitchMinHz",              juce::String (settings.pitchMinFrequencyHz, 2));
    setSetting ("analyzer.pitchMaxHz",              juce::String (settings.pitchMaxFrequencyHz, 2));
}

void saveSpectrumPanePercent (int percent)
{
    setSetting ("layout.spectrumPanePercent", juce::String (percent));
}

void saveAnalysisThreadLimit (int limit)
{
    setSetting ("performance.analysisThreadLimit", juce::String (limit));
}

void saveSpectrumHorizontal (bool horizontal)
{
    setSetting ("layout.spectrumHorizontal", horizontal ? "1" : "0");
}

void saveRecordingSampleRate (double rate)
{
    setSetting ("recording.sampleRate", juce::String (juce::roundToInt (rate)));
}

bool isRecordingSampleRate (double rate)
{
    for (auto offered : recordingSampleRates)
        if (std::abs (rate - offered) < 0.5)
            return true;

    return false;
}

void savePitchLineSettings (bool visible, juce::Colour colour)
{
    setSetting ("display.pitchLineVisible", visible ? "1" : "0");
    setSetting ("display.pitchLineColour", colour.withAlpha (1.0f).toDisplayString (false));
}

void saveViewToggles (bool showKeys, bool showFrequencyScale, bool showIntensityScale, bool showSpectrum)
{
    setSetting ("layout.showKeys",            showKeys ? "1" : "0");
    setSetting ("layout.showFrequencyScale",  showFrequencyScale ? "1" : "0");
    setSetting ("layout.showIntensityScale",  showIntensityScale ? "1" : "0");
    setSetting ("layout.showSpectrum",        showSpectrum ? "1" : "0");
}

ProfileSettings ProfileSettings::from (const AppSettings& settings)
{
    const auto& scale = settings.frequencyScale;
    const auto& analyzer = settings.analyzer;

    ProfileSettings profile;
    profile.lowFrequencyHz          = scale.lowFrequencyHz;
    profile.highFrequencyHz         = scale.highFrequencyHz;
    profile.notation                = scale.notation;
    profile.spectrogramResolutionHz = analyzer.spectrogramResolutionHz;
    profile.spectrumResolutionHz    = analyzer.spectrumResolutionHz;
    profile.updatesPerSecond        = analyzer.updatesPerSecond;
    profile.pitchWindowResolutionHz = analyzer.pitchWindowResolutionHz;
    profile.pitchMinFrequencyHz     = analyzer.pitchMinFrequencyHz;
    profile.pitchMaxFrequencyHz     = analyzer.pitchMaxFrequencyHz;
    profile.spectrumPanePercent     = settings.spectrumPanePercent;
    profile.dbRangeDb               = settings.colorMap.contrastDb;
    profile.spectrumHorizontal      = settings.spectrumHorizontal;
    return profile;
}

void ProfileSettings::copyInto (AppSettings& settings) const
{
    settings.frequencyScale.lowFrequencyHz  = lowFrequencyHz;
    settings.frequencyScale.highFrequencyHz = highFrequencyHz;
    settings.frequencyScale.notation        = notation;

    settings.analyzer.spectrogramResolutionHz  = spectrogramResolutionHz;
    settings.analyzer.spectrumResolutionHz     = spectrumResolutionHz;
    settings.analyzer.updatesPerSecond         = updatesPerSecond;
    settings.analyzer.pitchWindowResolutionHz  = pitchWindowResolutionHz;
    settings.analyzer.pitchMinFrequencyHz      = pitchMinFrequencyHz;
    settings.analyzer.pitchMaxFrequencyHz      = pitchMaxFrequencyHz;

    settings.spectrumPanePercent = spectrumPanePercent;
    settings.colorMap.contrastDb = dbRangeDb;
    settings.spectrumHorizontal  = spectrumHorizontal;
}

int totalLogicalThreads()
{
    /*  Read once, at the first question anybody asks: the count belongs to the machine the program
        started on, and a pass that changed how it splits half way through would be worse than a
        number that has aged. */
    static const int threads = jmax (1, juce::SystemStats::getNumCpus());
    return threads;
}

int defaultAnalysisThreadLimit()
{
    return jmax (1, totalLogicalThreads() / analysisThreadDivisor);
}

//==============================================================================
namespace
{
juce::File settingsFile()
{
   #if JUCE_ANDROID
    /*  There is no writable folder beside the executable on Android -- it lives inside the APK --
        so the file goes in the app's own data directory. The phone build ships fixed parameters
        (no settings page), so this is a place to look, not a place the UI writes to. */
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("settings.ini");
   #else
    return juce::File::getSpecialLocation (juce::File::currentExecutableFile)
               .getParentDirectory()
               .getChildFile ("settings.ini");
   #endif
}

/** Kept in insertion order so the file reads the same way every time it is rewritten. */
std::vector<std::pair<juce::String, juce::String>>& settingsValues()
{
    static std::vector<std::pair<juce::String, juce::String>> values = []
    {
        std::vector<std::pair<juce::String, juce::String>> loaded;

        for (auto line : juce::StringArray::fromLines (settingsFile().loadFileAsString()))
        {
            auto trimmed = line.trim();
            auto equals = trimmed.indexOfChar ('=');

            if (equals > 0 && ! trimmed.startsWithChar ('[') && ! trimmed.startsWithChar (';'))
                loaded.push_back ({ trimmed.substring (0, equals).trim(),
                                    trimmed.substring (equals + 1).trim() });
        }

        return loaded;
    }();

    return values;
}

/** settings.ini only ever holds what was changed, so a missing key keeps its default. A value that
    does not parse reads as zero rather than failing, which the range check below then rejects. */
AppSettings loadPersistedSettings()
{
    AppSettings settings;
    auto& scale = settings.frequencyScale;

    if (auto low = getSetting ("frequencyScale.lowHz"); low.isNotEmpty())
        scale.lowFrequencyHz = low.getDoubleValue();

    if (auto high = getSetting ("frequencyScale.highHz"); high.isNotEmpty())
        scale.highFrequencyHz = high.getDoubleValue();

    scale.notation = notationFromName (getSetting ("frequencyScale.notation"));

    if (scale.lowFrequencyHz <= 0.0 || ! (scale.highFrequencyHz > scale.lowFrequencyHz * 1.05))
        settings.frequencyScale = FrequencyScaleSettings{};

    auto& analyzer = settings.analyzer;

    if (auto value = getSetting ("analyzer.spectrogramResolutionHz"); value.isNotEmpty())
        analyzer.spectrogramResolutionHz = value.getDoubleValue();

    if (auto value = getSetting ("analyzer.spectrumResolutionHz"); value.isNotEmpty())
        analyzer.spectrumResolutionHz = value.getDoubleValue();

    if (auto value = getSetting ("analyzer.updatesPerSecond"); value.isNotEmpty())
        analyzer.updatesPerSecond = value.getDoubleValue();

    if (auto value = getSetting ("analyzer.pitchWindowResolutionHz"); value.isNotEmpty())
        analyzer.pitchWindowResolutionHz = value.getDoubleValue();

    if (auto value = getSetting ("analyzer.pitchMinHz"); value.isNotEmpty())
        analyzer.pitchMinFrequencyHz = value.getDoubleValue();

    if (auto value = getSetting ("analyzer.pitchMaxHz"); value.isNotEmpty())
        analyzer.pitchMaxFrequencyHz = value.getDoubleValue();

    /*  Every one of these turns into a buffer size, so a hand-edited file that names something
        absurd is sent back to the defaults rather than being clamped into a half-working setting. */
    auto inRange = [] (double value, double low, double high)  { return value >= low && value <= high; };

    if (! inRange (analyzer.spectrogramResolutionHz, 0.1, 1000.0)
        || ! inRange (analyzer.spectrumResolutionHz, 0.1, 1000.0)
        || ! inRange (analyzer.updatesPerSecond, 1.0, 60.0)
        || ! inRange (analyzer.pitchWindowResolutionHz, 0.1, 1000.0)
        || ! inRange (analyzer.pitchMinFrequencyHz, 10.0, 20000.0)
        || ! (analyzer.pitchMaxFrequencyHz > analyzer.pitchMinFrequencyHz))
        settings.analyzer = AnalyzerSettings{};

    if (auto value = getSetting ("layout.spectrumPanePercent"); value.isNotEmpty())
        settings.spectrumPanePercent = value.getIntValue();

    if (! inRange (settings.spectrumPanePercent, lowestSpectrumPanePercent, highestSpectrumPanePercent))
        settings.spectrumPanePercent = AppSettings{}.spectrumPanePercent;

    /*  Clamped the same way the settings page clamps it, so a number carried over from a bigger
        computer means "as many as this one has" rather than falling back to the default and quietly
        halving what the user chose. Anything that does not count as a number of threads at all --
        zero, negative, a hand-typed word -- reads as no choice made, and the machine's own default
        stands. */
    if (auto value = getSetting ("performance.analysisThreadLimit"); value.isNotEmpty())
    {
        const auto stored = value.getIntValue();

        settings.analysisThreadLimit = stored > 0 ? juce::jlimit (lowestAnalysisThreadLimit,
                                                                   totalLogicalThreads(), stored)
                                                   : defaultAnalysisThreadLimit();
    }

    settings.spectrumHorizontal = getSetting ("layout.spectrumHorizontal", "0") == "1";

    /*  Only the two rates the page offers: a number a hand-edited file made up would be handed
        straight to the device, which answers with whatever it can actually run at. */
    if (auto value = getSetting ("recording.sampleRate"); value.isNotEmpty())
    {
        const auto stored = value.getDoubleValue();

        if (isRecordingSampleRate (stored))
            settings.recordingSampleRate = stored;
    }

    /*  The four View-menu strips. They default to shown, so a file that predates them -- or one
        that never had the menu touched -- opens looking the way the app always looked. */
    settings.showKeys            = getSetting ("layout.showKeys", "1") == "1";
    settings.showFrequencyScale  = getSetting ("layout.showFrequencyScale", "1") == "1";
    settings.showIntensityScale  = getSetting ("layout.showIntensityScale", "1") == "1";
    settings.showSpectrum        = getSetting ("layout.showSpectrum", "1") == "1";

    /*  The trace defaults to the white line VoceVista draws, so a missing pair is not a choice; an
        unparseable colour reads as transparent black, which would draw an invisible line over a
        black background, so it goes back to white instead. */
    settings.colorMap.pitchLineVisible = getSetting ("display.pitchLineVisible", "1") == "1";

    if (auto stored = getSetting ("display.pitchLineColour"); stored.isNotEmpty())
    {
        const auto colour = juce::Colour::fromString (stored);

        settings.colorMap.pitchLineColour = colour.getARGB() == 0 ? juce::Colours::white
                                                                  : colour.withAlpha (1.0f);
    }

    return settings;
}
} // namespace

juce::String getSetting (const juce::String& key, const juce::String& fallback)
{
    for (auto& [storedKey, value] : settingsValues())
        if (storedKey == key)
            return value;

    return fallback;
}

void setSetting (const juce::String& key, const juce::String& value)
{
    auto& values = settingsValues();
    auto found = std::find_if (values.begin(), values.end(),
                               [&key] (auto& entry)  { return entry.first == key; });

    if (found == values.end())
        values.push_back ({ key, value });
    else if (found->second != value)
        found->second = value;
    else
        return;

    juce::String text;

    for (auto& [storedKey, storedValue] : values)
        text += storedKey + "=" + storedValue + "\n";

    settingsFile().replaceWithText (text);
}

} // namespace vs
