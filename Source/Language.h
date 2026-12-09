#pragma once

#include <JuceHeader.h>

namespace vs
{

/** Installs the mapping file that settings.ini names under "language", so every string drawn
    afterwards comes out in that language. Called once before the window is built: the page in
    the Tools menu writes the key for the *next* start, because text already handed to a control
    -- menu titles, tooltips, the note list -- would have to be re-set everywhere to change
    mid-run.

    A missing or unreadable file falls back to Chinese, which is what the literals in the source
    already are, so the app still shows its own text rather than raw keys. */
void applyLanguage();

/** The language code the running app was started with: "zh" or "en". */
const juce::String& currentLanguage();

} // namespace vs
