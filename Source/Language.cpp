#include "Language.h"

#include "AppSettings.h"

namespace vs
{

namespace
{
juce::String runningLanguage = "en";

/*  Two places a mapping file is looked for. The folder the build was configured from comes first
    so that editing a mapping file takes effect on the next start, with no rebuild in between;
    the folder beside the executable is where the build leaves a copy, and is all a machine
    without the source tree has. */
juce::File mappingFile (const juce::String& language)
{
    auto name = language + ".txt";

   #ifdef VS_I18N_DIR
    auto builtFrom = juce::File (VS_I18N_DIR).getChildFile (name);

    if (builtFrom.existsAsFile())
        return builtFrom;
   #endif

   #if JUCE_ANDROID
    // No file beside the executable to read on Android; unmapped, the Chinese source text shows.
    return {};
   #else
    return juce::File::getSpecialLocation (juce::File::currentExecutableFile)
               .getParentDirectory()
               .getChildFile ("i18n")
               .getChildFile (name);
   #endif
}
} // namespace

void applyLanguage()
{
    /*  English on a machine that has never said otherwise: the program is published, and the
        settings page's language row is where a user chooses Chinese, not settings.ini. An install
        that has been used before carries its own value and is untouched by this default. */
    auto wanted = getSetting ("language", "en");

    /*  Chinese as the last resort rather than English, because the source text of every string is
        Chinese: with no mapping file to load the interface is Chinese whatever this says, so the
        name of the running language should at least match what is on the screen. */
    if (! mappingFile (wanted).existsAsFile())
        wanted = "zh";

    runningLanguage = wanted;

    auto file = mappingFile (runningLanguage);
    juce::LocalisedStrings::setCurrentMappings (file.existsAsFile()
        ? new juce::LocalisedStrings (file, false)
        : nullptr);
}

const juce::String& currentLanguage()  { return runningLanguage; }

} // namespace vs
