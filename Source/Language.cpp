#include "Language.h"

#include "AppSettings.h"

namespace vs
{

namespace
{
juce::String runningLanguage = "zh";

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

    return juce::File::getSpecialLocation (juce::File::currentExecutableFile)
               .getParentDirectory()
               .getChildFile ("i18n")
               .getChildFile (name);
}
} // namespace

void applyLanguage()
{
    auto wanted = getSetting ("language", "zh");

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
