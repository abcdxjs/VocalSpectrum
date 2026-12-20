#include <JuceHeader.h>
#include "MainComponent.h"
#include "../Language.h"

namespace
{
class VocalSpectrumApplication  : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override    { return "VocalSpectrum"; }
    const juce::String getApplicationVersion() override { return "1.0.0"; }
    bool moreThanOneInstanceAllowed() override          { return true; }

    void initialise (const juce::String&) override
    {
        vs::applyLanguage();
        mainWindow = std::make_unique<MainWindow> (getApplicationName());
    }

    void shutdown() override   { mainWindow.reset(); }

private:
    class MainWindow : public juce::DocumentWindow
    {
    public:
        explicit MainWindow (const juce::String& name)
            : juce::DocumentWindow (name, juce::Colours::black, juce::DocumentWindow::closeButton)
        {
            setUsingNativeTitleBar (true);
            setContentOwned (new vs::MainComponent(), true);
            setResizable (false, false);
            setFullScreen (true);
            setVisible (true);
        }

        void closeButtonPressed() override
        {
            juce::JUCEApplication::getInstance()->systemRequestedQuit();
        }
    };

    std::unique_ptr<MainWindow> mainWindow;
};
}

START_JUCE_APPLICATION (VocalSpectrumApplication)
