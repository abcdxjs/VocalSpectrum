#pragma once

#include <JuceHeader.h>

namespace vs
{

/** Every fixed measure in the interface is written for VoceVista's own 1080p screen, and JUCE's
    per-monitor DPI awareness already multiplies them whenever Windows scaling is set the usual way
    -- 150% on a 2K panel, 200% on a 4K one, which leaves the logical canvas at about 1920 wide and
    this factor at one.

    What that does not cover is a high-resolution panel run at 100% scaling: the canvas doubles but
    only the spectrogram grows with it, so the chrome has to notice the width itself. Never below
    one -- a window narrower than the reference is not a layout this app targets. */
inline double uiScaleFor (int clientWidth)
{
    return juce::jmax (1.0, static_cast<double> (clientWidth) / 1920.0);
}

/** The band every pane in the frequency column reserves along its bottom edge for its own axis: the
    long-term pane's time scale, the horizontal instantaneous pane's dB scale, and the keyboard's
    foot. One number rather than three because the plots have to start and end at the same pixel --
    otherwise "these two panes share a frequency axis" is a claim the screenshot contradicts. */
inline constexpr int bottomAxisHeight = 22;

} // namespace vs
