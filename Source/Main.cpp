#include <JuceHeader.h>

#include "Language.h"
#include "UI/MainWindow.h"

namespace vs
{

class VocalSpectrumApplication   : public juce::JUCEApplication
{
public:
    static constexpr auto name = "VocalSpectrum";

    const juce::String getApplicationName() override    { return name; }
    const juce::String getApplicationVersion() override { return "1.0.0"; }
    /*  One window per machine, so two launches cannot both claim the microphone and write over
        each other's settings.ini. */
    bool moreThanOneInstanceAllowed() override          { return false; }

    void initialise (const juce::String& commandLine) override
    {

        /*  Before anything that builds a string: the mapping file has to be in place when the
            first menu title or tooltip is made, or the window opens in the wrong language. */
        applyLanguage();

        /*  JUCE paints no tooltip at all until a single TooltipWindow exists -- the texts set on
            the toolbar's controls had nowhere to appear. */
        tooltipWindow.reset (new juce::TooltipWindow());

        mainWindow.reset (new MainWindow());

        openFromCommandLine (commandLine);
    }

    /*  A second launch never reaches initialise: JUCE passes its command line to this callback on
        the instance already holding the lock and quits. The file the user double-clicked has to
        arrive here, or that click would look as though nothing happened. */
    void anotherInstanceStarted (const juce::String& commandLine) override
    {
        openFromCommandLine (commandLine);
        mainWindow->toFront (true);
    }

    void shutdown() override
    {
        mainWindow.reset();
        tooltipWindow.reset();
    }

    void suspended() override  {}
    void resumed() override    {}

private:
    std::unique_ptr<MainWindow> mainWindow;
    std::unique_ptr<juce::TooltipWindow> tooltipWindow;

    /** Windows hands over the raw tail of the command line: a path padded with spaces still opens
        through the file APIs but no longer matches any format extension, so the analysis would
        report it as unsupported. Both launches need that same tidying. */
    void openFromCommandLine (const juce::String& commandLine)
    {
        auto path = commandLine.trim().unquoted().trim();

        if (path.isNotEmpty())
            mainWindow->openInputFile (juce::File (path));
    }
};

} // namespace vs

START_JUCE_APPLICATION (vs::VocalSpectrumApplication)
