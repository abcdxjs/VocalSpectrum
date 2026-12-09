#pragma once

#include "../AppSettings.h"

namespace vs
{

struct PitchResult
{
    double frequencyHz = 0.0;
    double clarity = 0.0;       // 0..1, from 1 - CMNDF
    double levelDb = -120.0;
    bool valid = false;

    juce::String noteName (double concertA, FrequencyScaleSettings::Notation notation = FrequencyScaleSettings::Notation::scientific,
                           bool preferFlats = false) const;
    juce::String centsText (double concertA) const;
};

/** YIN (de Cheveigné & Kawahara) with a harmonic-fundamental preference pass.
    Plain FFT peak picking confuses the second partial with the f0 of a sung voice,
    so the difference function is the only reliable route here.
    The difference function is evaluated through an FFT autocorrelation; the direct
    O(W*tauMax) form costs a couple of million ops per frame and makes whole-file
    contours unusable. */
class PitchDetector
{
public:
    struct Config
    {
        double sampleRate = 44100.0;
        double pitchWindowResolutionHz = 43.1;   // VoceVista's "Pitch Detection Time Window"
        double minFrequencyHz = 65.0;
        double maxFrequencyHz = 1400.0;
        double clarityThreshold = 0.10;     // CMNDF must dip below this
        double minClarity = 0.50;           // reported as 1 - CMNDF
        double minLevelDb = -50.0;
        bool preferHarmonicFundamental = true;

        /** Nothing dipped below clarityThreshold, so a trough is taken on trust - but only one this
            much cleaner than the reporting gate, which is the same bar the answer has to clear to be
            drawn at all. Left to its own device the CMNDF drifts downward with the lag, and the
            whole-range minimum that used to answer here lands on a multiple of the period; on three
            singing files that read 0.8 of an octave off, mostly low, against 0.14 with this in place.
            Tighter than the reporting gate is what punched holes in the trace for frames that were
            only a little unclear, and the holes are what gets noticed. */
        double fallbackMaxCmndf = 0.50;

        /** How much better a longer period has to repeat before the estimate is moved to it.
            Measured against the same files: without a margin the switch fires on almost every
            frame and doubles the octave-down errors it is meant to be preventing. */
        double harmonicSwitchMargin = 0.10;

        /** How far below the loudest partial the fundamental's own band may sit before the reading
            is dismissed as the beat of two voices rather than a pitch. Generous on purpose: a real
            voice's first overtone can outweigh f0 by a wide margin, and that is what the absolute
            floor below is for, not this. See spectrumSupports(). */
        double minFundamentalEnergyDb = 50.0;

        /** And how quiet that band may be in absolute terms, on the same dBFS scale the spectrum
            pane draws. Measured on the Kelly take: sung fundamentals sit around -29 dB there,
            the sub-harmonic artifacts of the accompaniment around -78 dB. */
        double minFundamentalLevelDb = -70.0;
    };

    void configure (const Config& newConfig);
    void configure (const AnalyzerSettings& settings);

    /** Number of samples process() expects. */
    int getWindowSize() const   { return windowSize; }
    int getTransformSize() const { return transformSize; }

    PitchResult process (const float* samples) const;

private:
    /** Whether a lag's own fundamental band clears both floors: near the loudest partial in the
        frame, and audible in absolute terms. Two voices a fourth apart repeat together at a period
        neither of them sings at, and no autocorrelation can tell that composite from a
        fundamental - the spectrum can, because nothing sounds down there. */
    bool spectrumSupports (int lag, double loudestBandPower) const;

    /** The lag with the lowest CMNDF within `reach` samples of a period guessed as a multiple or a
        divisor of the chosen one, which is almost never the exact trough. */
    int nearestTrough (const double* cmndf, int lag, int reach) const;

    /** Pearson correlation of the two equal-length halves a lag compares - x[0..n) against
        x[tau..tau+n), mean removed from both. Fixed n is the point: the CMNDF and the raw
        autocorrelation both read better or worse purely according to how much of the window
        still overlaps itself, so neither can tell a true longer period from a flattering one. */
    static double repeatScore (const float* samples, int length, int tau);

    Config config;
    int windowSize = 1024;
    int tauMin = 2;
    int tauMax = 512;
    int transformSize = 2048;

    std::unique_ptr<juce::dsp::FFT> fft;
    mutable juce::Array<float> fftData;
    mutable juce::Array<double> suffixEnergy;
    mutable juce::Array<double> difference;
    mutable juce::Array<double> cmndf;

    /** The frame's power spectrum, kept because the inverse transform overwrites the buffer it was
        built in and spectrumSupports() needs it after the period has been chosen. Built on a second,
        tapered transform - see process(). */
    mutable juce::Array<float> powerSpectrum;
    mutable juce::Array<double> energyWindow;
    double energyAmplitudeScale = 0.0;
};

} // namespace vs
