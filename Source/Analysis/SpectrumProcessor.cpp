#include "SpectrumProcessor.h"

namespace vs
{

juce::Array<float> makeWindowCoefficients (WindowFunction function, int numSamples)
{
    juce::Array<float> w;
    w.ensureStorageAllocated (numSamples);

    for (int n = 0; n < numSamples; ++n)
    {
        auto x = static_cast<double> (n) / static_cast<double> (jmax (1, numSamples - 1));
        auto cosN = std::cos (2.0 * juce::MathConstants<double>::pi * x);

        double value = 1.0;

        switch (function)
        {
            case WindowFunction::rectangular:
                value = 1.0;
                break;

            case WindowFunction::hann:
                value = 0.5 - 0.5 * std::cos (2.0 * juce::MathConstants<double>::pi * x);
                break;

            case WindowFunction::hamming:
                value = 0.54 - 0.46 * std::cos (2.0 * juce::MathConstants<double>::pi * x);
                break;

            case WindowFunction::blackman:
                value = 0.42 - 0.5 * cosN + 0.08 * std::cos (4.0 * juce::MathConstants<double>::pi * x);
                break;

            case WindowFunction::blackmanNuttall:
                value = 0.3635819 - 0.4891775 * cosN
                      + 0.1365999 * std::cos (4.0 * juce::MathConstants<double>::pi * x)
                      - 0.0106411 * std::cos (6.0 * juce::MathConstants<double>::pi * x);
                break;
        }

        w.add (static_cast<float> (value));
    }

    return w;
}

void STFT::prepare (double sampleRate, int fftSize, WindowFunction windowFunction, int numAnalysisSamples)
{
    sr = jmax (1.0, sampleRate);

    auto order = jlimit (5, 17, static_cast<int> (std::round (std::log2 (static_cast<double> (jmax (32, fftSize))))));
    this->fftSize = 1 << order;

    /*  Zero padding: the window is what decides how long a harmonic has to hold still, the transform
        length only decides how finely its spectrum is sampled. */
    analysisLength = numAnalysisSamples > 0 ? jmin (numAnalysisSamples, this->fftSize) : this->fftSize;

    fft = std::make_unique<juce::dsp::FFT> (order);
    window = makeWindowCoefficients (windowFunction, analysisLength);
    scratch.clear();
    scratch.insertMultiple (0, 0.0f, this->fftSize * 2);

    // A sine of amplitude A lands at A * sum(window) / 2, so dividing by that makes 0 dBFS = 0 dB.
    double windowSum = 0.0;
    for (int i = 0; i < analysisLength; ++i)
        windowSum += static_cast<double> (window[i]);

    amplitudeScale = static_cast<float> (2.0 / jmax (1.0e-9, windowSum));
}

void STFT::process (const float* timeSamples, float* dBOut) const
{
    if (fft == nullptr)
        return;

    auto* data = scratch.data();

    for (int i = 0; i < analysisLength; ++i)
        data[i] = timeSamples[i] * window[i];

    std::fill (data + analysisLength, data + fftSize * 2, 0.0f);

    fft->performFrequencyOnlyForwardTransform (data, true);

    auto* first = reinterpret_cast<const float*> (data);
    static constexpr float floorMagnitude = 1.0e-5f;   // -100 dBFS

    for (int i = 0; i < getNumBins(); ++i)
        dBOut[i] = 20.0f * std::log10 (jmax (floorMagnitude, std::abs (first[i]) * amplitudeScale));
}

void RowMap::build (const FrequencyScale& scale, const STFT& stft, int rows)
{
    numRows = jmax (1, rows);
    numBins = stft.getNumBins();

    lowBin.clear();
    highBin.clear();
    lowBin.ensureStorageAllocated (numRows);
    highBin.ensureStorageAllocated (numRows);

    auto binWidth = jmax (1.0e-9, stft.getBinWidthHz());
    auto rowStep = 1.0 / jmax (1, numRows - 1);

    for (int r = 0; r < numRows; ++r)
    {
        auto t = static_cast<double> (r) * rowStep;

        // The slice of the axis this row stands for, kept fractional so a bin belongs to the rows
        // that really cover it and to no others. Neighbouring rows meet exactly, so every bin
        // centre still lands in one row's slice and none of the spectrum is dropped.
        auto below = scale.normalisedToFrequency (t - 0.5 * rowStep) / binWidth;
        auto above = scale.normalisedToFrequency (t + 0.5 * rowStep) / binWidth;

        lowBin.add  (jlimit (0.0, static_cast<double> (numBins - 1), below));
        highBin.add (jlimit (0.0, static_cast<double> (numBins - 1), above));
    }
}

namespace
{
    /** The spectrum's level at a fractional bin, along the straight line between its neighbours. */
    float levelAtBin (const float* dB, int numBins, double bin)
    {
        const auto below = jlimit (0, numBins - 1, static_cast<int> (std::floor (bin)));
        const auto above = jmin (numBins - 1, below + 1);
        const auto part = bin - static_cast<double> (below);

        return dB[below] + (dB[above] - dB[below]) * static_cast<float> (part);
    }
}

void RowMap::apply (const float* dB, float* rowOut) const
{
    for (int r = 0; r < numRows; ++r)
    {
        const auto a = lowBin[r];
        const auto b = highBin[r];

        /*  The curve is piecewise straight between bins, so its loudest point over a slice is at
            one of the slice's ends or at a whole bin inside it. Taking that maximum leaves a row
            that only touches the flank of a peak with the flank's own level -- which is the graded
            skirt VoceVista shows -- while a row wider than a bin still hears every bin inside it. */
        auto best = jmax (levelAtBin (dB, numBins, a), levelAtBin (dB, numBins, b));

        for (int k = static_cast<int> (std::floor (a)) + 1; k <= static_cast<int> (std::floor (b)); ++k)
            best = jmax (best, dB[jlimit (0, numBins - 1, k)]);

        rowOut[r] = best;
    }
}

void SpectrumAverager::prepare (int numValues, double timeConstantSeconds, double updateRateHz)
{
    state.clear();
    state.insertMultiple (0, -100.0f, jmax (1, numValues));
    primed = false;

    auto dt = 1.0 / jmax (0.001, updateRateHz);
    auto tau = jmax (0.001, timeConstantSeconds);
    alpha = 1.0 - std::exp (-dt / tau);
}

void SpectrumAverager::process (const float* values, float* out, int numValuesToCopy)
{
    if (state.size() < numValuesToCopy)
    {
        std::copy (values, values + numValuesToCopy, out);
        return;
    }

    auto* s = state.data();

    if (! primed)
    {
        std::copy (values, values + numValuesToCopy, s);
        primed = true;
    }
    else
    {
        for (int i = 0; i < numValuesToCopy; ++i)
            s[i] += static_cast<float> (alpha) * (values[i] - s[i]);
    }

    std::copy (s, s + numValuesToCopy, out);
}

} // namespace vs
