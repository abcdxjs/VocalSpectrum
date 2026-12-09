#pragma once

#include "../AppSettings.h"
#include "FrequencyScale.h"

namespace vs
{

juce::Array<float> makeWindowCoefficients (WindowFunction function, int numSamples);

/** One real-input FFT of a fixed length, producing dB magnitudes. */
class STFT
{
public:
    /** numAnalysisSamples is how many time-domain samples actually enter the window; the rest of the
        transform is zero padding. VoceVista keeps the two apart: its "Spectrum Time Window" is 83.4 ms
        while the transform runs to 32768 points, which buys 1.3 Hz of bin spacing without asking a
        vibrato'd harmonic to stay put for three quarters of a second. -1 means the whole transform. */
    void prepare (double sampleRate, int fftSize, WindowFunction window, int numAnalysisSamples = -1);

    int getFftSize() const      { return fftSize; }
    int getAnalysisLength() const { return analysisLength; }
    int getNumBins() const      { return fftSize / 2 + 1; }
    double getSampleRate() const { return sr; }
    double getBinWidthHz() const { return sr / static_cast<double> (fftSize); }

    /** Reads getAnalysisLength() time-domain samples and writes getNumBins() dB values. */
    void process (const float* timeSamples, float* dBOut) const;

private:
    std::unique_ptr<juce::dsp::FFT> fft;
    juce::Array<float> window;
    mutable juce::Array<float> scratch;
    double sr = 44100.0;
    int fftSize = 8192;
    int analysisLength = 8192;
    float amplitudeScale = 1.0f;
};

/** Precomputed table that squeezes FFT bins onto the screen rows of a frequency axis.
    A row owns the part of the spectrum its own slice of the axis covers, and reports the loudest
    point inside it -- reading the curve between bins rather than snapping the slice to whole bins.
    Snapping made a peak one bin wide cover every row that touched any part of that bin, so a
    harmonic drew as a flat-topped block with a hard edge; VoceVista draws the same peak as a spine
    with graded skirts, which is what makes its low lines thick and its high lines thin.
    Rows above ~1 kHz are wider than a bin, and there the whole-bin maximum is kept: a harmonic
    peak is only one or two bins wide and sampling one point inside it would shave the high
    frequencies, which is the bug this table was first built to fix.
    Rows are filled bottom-to-top so row 0 is the lowest frequency. */
struct RowMap
{
    int numRows = 0;
    int numBins = 0;
    juce::Array<double> lowBin;    // the row's slice, in bins, both ends fractional
    juce::Array<double> highBin;

    void build (const FrequencyScale& scale, const STFT& stft, int rows);
    void apply (const float* dB, float* rowOut) const;
};

/** Exponential moving average over a time span, used for the LTAS and the smoothed spectrum. */
class SpectrumAverager
{
public:
    void prepare (int numValues, double timeConstantSeconds, double updateRateHz);
    void reset()  { primed = false; }
    void process (const float* values, float* out, int numValuesToCopy);

private:
    juce::Array<float> state;
    double alpha = 0.1;
    bool primed = false;
};

} // namespace vs
