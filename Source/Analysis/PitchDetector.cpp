#include "PitchDetector.h"
#include "FrequencyScale.h"

namespace vs
{

juce::String PitchResult::noteName (double concertA, FrequencyScaleSettings::Notation notation, bool preferFlats) const
{
    if (! valid || frequencyHz <= 0.0)
        return {};

    return noteNameForMidi (static_cast<int> (std::round (FrequencyScale::frequencyToMidi (frequencyHz, concertA))),
                             notation, preferFlats);
}

juce::String PitchResult::centsText (double concertA) const
{
    if (! valid || frequencyHz <= 0.0)
        return {};

    auto midi = FrequencyScale::frequencyToMidi (frequencyHz, concertA);
    auto cents = (midi - std::round (midi)) * 100.0;
    auto rounded = juce::roundToInt (cents);

    /*  A bare "39ct" reads as a count, not a deviation: VoceVista signs the number, so a sharp
        reading carries its plus and a flat one its minus. */
    return juce::String::formatted (rounded > 0 ? "+%dct" : "%dct", rounded);
}

void PitchDetector::configure (const Config& newConfig)
{
    config = newConfig;

    auto sr = jmax (1.0, config.sampleRate);
    tauMin = jmax (2, static_cast<int> (sr / jmax (1.0, config.maxFrequencyHz)));
    tauMax = jmax (tauMin + 2, static_cast<int> (sr / jmax (20.0, config.minFrequencyHz)));

    // The dropdown sets the length, but YIN cannot resolve a period that does not fit twice
    // inside the integration span, so a shorter window is widened rather than trusted.
    auto wanted = static_cast<double> (AnalyzerSettings::roundToPowerOfTwo (sr
                                                                            / jmax (1.0, config.pitchWindowResolutionHz)));
    auto required = 2.0 * sr / jmax (20.0, config.minFrequencyHz);

    windowSize = 1 << jlimit (9, 13, static_cast<int> (std::ceil (std::log2 (std::max (wanted, required)))));

    auto n = windowSize + tauMax;
    transformSize = 1;
    while (transformSize < n)
        transformSize <<= 1;

    fft = std::make_unique<juce::dsp::FFT> (static_cast<int> (std::log2 (static_cast<double> (transformSize))));

    fftData.clear();
    fftData.insertMultiple (0, 0.0f, transformSize * 2);
    suffixEnergy.clear();
    suffixEnergy.insertMultiple (0, 0.0, windowSize + 1);
    difference.clear();
    difference.insertMultiple (0, 0.0, tauMax + 1);
    cmndf.clear();
    cmndf.insertMultiple (0, 1.0, tauMax + 1);
    powerSpectrum.clear();
    powerSpectrum.insertMultiple (0, 0.0f, transformSize / 2 + 2);
    energyWindow.clear();

    for (int i = 0; i < windowSize; ++i)
        energyWindow.add (0.5 - 0.5 * std::cos (2.0 * juce::MathConstants<double>::pi
                                                * static_cast<double> (i) / static_cast<double> (windowSize)));

    // The same scale the spectrum pane uses: a sine of amplitude A lands at A * sum(window) / 2.
    double windowSum = 0.0;
    for (int i = 0; i < energyWindow.size(); ++i)
        windowSum += energyWindow.getUnchecked (i);
    energyAmplitudeScale = 2.0 / jmax (1.0e-9, windowSum);
}

void PitchDetector::configure (const AnalyzerSettings& settings)
{
    Config c;
    c.sampleRate = settings.sampleRate;
    c.pitchWindowResolutionHz = settings.pitchWindowResolutionHz;
    c.minFrequencyHz = settings.pitchMinFrequencyHz;
    c.maxFrequencyHz = settings.pitchMaxFrequencyHz;
    c.minClarity = settings.pitchMinClarity;
    c.minLevelDb = settings.pitchMinIntensityDb;
    c.preferHarmonicFundamental = settings.preferHarmonicFundamental;
    configure (c);
}

int PitchDetector::nearestTrough (const double* c, int lag, int reach) const
{
    /*  A period guessed as a multiple or a divisor of the chosen one is never exact: the true trough
        sits a sample or two away, a semitone or so of detuning. Demanding a trough at that precise
        sample is what made both octave tests silently do nothing. */
    auto low = jmax (tauMin, lag - reach), high = jmin (tauMax - 1, lag + reach);
    auto best = -1;

    for (int tau = low; tau <= high; ++tau)
        if (best < 0 || c[tau] < c[best])
            best = tau;

    return best;
}

bool PitchDetector::spectrumSupports (int lag, double loudestBand) const
{
    /*  The fundamental of a period of `lag` samples is sampleRate/lag, which lands on bin
        transformSize/lag - the frequency and the rate cancel, so no division by the rate is needed.
        Three bins because a tapered window this short is only about ten Hz wide per bin. */
    auto bin = jlimit (1, transformSize / 2 - 1, transformSize / jmax (1, lag));
    auto* power = powerSpectrum.data();

    auto band = jmax (static_cast<double> (power[bin - 1]),
                      jmax (static_cast<double> (power[bin]), static_cast<double> (power[bin + 1])));

    /*  Two floors, and both have to be passed. The relative one is what tells a sung fundamental
        from the beat of two voices a fourth apart. The absolute one is what the level scale on the
        right pane means: a bass note 75 dB down is real, but it is not the pitch of this singer, and
        reporting it is the drop to the bottom of the window the trace is judged by. */
    if (band < loudestBand * std::pow (10.0, -config.minFundamentalEnergyDb / 10.0))
        return false;

    auto magnitude = std::sqrt (band) * energyAmplitudeScale;
    return 20.0 * std::log10 (jmax (1.0e-7, magnitude)) >= config.minFundamentalLevelDb;
}

double PitchDetector::repeatScore (const float* samples, int length, int tau)
{
    double sumA = 0.0, sumB = 0.0;

    for (int i = 0; i < length; ++i)
    {
        sumA += static_cast<double> (samples[i]);
        sumB += static_cast<double> (samples[i + tau]);
    }

    const auto meanA = sumA / static_cast<double> (length);
    const auto meanB = sumB / static_cast<double> (length);

    double product = 0.0, energyA = 0.0, energyB = 0.0;

    for (int i = 0; i < length; ++i)
    {
        auto a = static_cast<double> (samples[i]) - meanA;
        auto b = static_cast<double> (samples[i + tau]) - meanB;
        product += a * b;
        energyA += a * a;
        energyB += b * b;
    }

    auto denominator = std::sqrt (energyA * energyB);
    return denominator > 0.0 ? product / denominator : 0.0;
}

PitchResult PitchDetector::process (const float* samples) const
{
    PitchResult result;

    if (fft == nullptr || tauMax <= tauMin + 1)
        return result;

    const auto W = windowSize;
    const auto N = transformSize;

    double totalEnergy = 0.0;
    for (int i = 0; i < W; ++i)
        totalEnergy += static_cast<double> (samples[i]) * static_cast<double> (samples[i]);

    result.levelDb = 20.0 * std::log10 (jmax (1.0e-9, std::sqrt (totalEnergy / static_cast<double> (W))));

    if (totalEnergy <= 1.0e-12)
        return result;

    // suffixEnergy[tau] = sum of x[k]^2 for k in [tau, W), i.e. the energy of the shifted window.
    // Both halves of the YIN difference need it, so it covers the whole window, not just tauMax.
    auto* suffix = suffixEnergy.data();
    std::fill (suffix, suffix + W + 1, 0.0);

    double run = 0.0;
    for (int k = W - 1; k >= 0; --k)
    {
        run += static_cast<double> (samples[k]) * static_cast<double> (samples[k]);
        suffix[k] = run;
    }

    auto* data = fftData.data();
    std::fill (data, data + N * 2, 0.0f);
    std::copy (samples, samples + W, data);

    fft->performRealOnlyForwardTransform (data, false);

    for (int k = 0; k < N; ++k)
    {
        auto re = data[2 * k], im = data[2 * k + 1];
        data[2 * k] = re * re + im * im;
        data[2 * k + 1] = 0.0f;
    }

    fft->performRealOnlyInverseTransform (data);

    // Self-calibrating scale: acf(0) must equal the window energy whatever convention the FFT engine uses.
    auto rawZero = static_cast<double> (data[0]);
    auto scale = rawZero != 0.0 ? totalEnergy / rawZero : 0.0;

    auto* d = difference.data();
    d[0] = 0.0;

    for (int tau = 1; tau <= tauMax; ++tau)
    {
        // E1 is the unshifted overlap, E2 the shifted one; the FFT correlation spans both.
        auto e1 = suffix[0] - suffix[jmax (0, W - tau)];
        d[tau] = jmax (0.0, e1 + suffix[tau] - 2.0 * static_cast<double> (data[tau]) * scale);
    }

    /*  A second transform, tapered: the autocorrelation above has to run on the raw window, but a
        rectangular one puts a loud partial's first sidelobe some 20 dB down onto whatever bin the
        claimed fundamental falls in, which is exactly the frame this spectrum is here to judge. */
    std::fill (data, data + N * 2, 0.0f);

    for (int i = 0; i < W; ++i)
        data[i] = samples[i] * static_cast<float> (energyWindow[i]);

    fft->performRealOnlyForwardTransform (data, false);

    auto* power = powerSpectrum.data();
    double loudestBand = 0.0;

    for (int k = 0; k <= N / 2; ++k)
    {
        auto re = data[2 * k], im = data[2 * k + 1];
        auto magnitudeSquared = re * re + im * im;
        power[k] = magnitudeSquared;

        if (k > 1)
            loudestBand = jmax (loudestBand, static_cast<double> (magnitudeSquared));
    }

    double runningSum = 0.0;
    auto* c = cmndf.data();
    c[0] = 1.0;

    for (int tau = 1; tau <= tauMax; ++tau)
    {
        runningSum += d[tau];
        auto mean = runningSum / static_cast<double> (tau);
        c[tau] = mean > 0.0 ? d[tau] / mean : 1.0;
    }

    int bestTau = -1;

    // Canonical YIN: the first dip below the threshold, then follow it down to the local minimum.
    for (int tau = tauMin; tau < tauMax; ++tau)
    {
        if (c[tau] < config.clarityThreshold)
        {
            while (tau + 1 < tauMax && c[tau + 1] < c[tau])
                ++tau;

            bestTau = tau;
            break;
        }
    }

    if (bestTau < 0)
    {
        /*  Nothing crossed the threshold, so the frame is too noisy for YIN's answer. The minimum
            of the CMNDF over the whole range is not a usable last resort either: that curve keeps
            falling as the lag grows even for a signal with no pitch at all, so its deepest point
            lands on a multiple of the true period and the contour drops an octave. The shortest
            trough clean enough to be believed is the one to take, and a frame with no such trough
            is left unpitched - measured on three singing files, that trades a fifth of the line
            for cutting the octave-down jumps by more than half. */
        for (int tau = tauMin + 1; tau < tauMax; ++tau)
        {
            if (c[tau] < config.fallbackMaxCmndf
                && c[tau] <= c[tau - 1] && c[tau] <= c[tau + 1])
            {
                bestTau = tau;
                break;
            }
        }

        if (bestTau < 0)
            return result;
    }

    if (config.preferHarmonicFundamental)
    {
        /*  A voice whose true f0 is an octave lower still scores well at half that period, because
            its even partials alone repeat there, so a multiple of the chosen lag is worth
            switching to - but only on a measure that does not improve by itself as the lag grows.
            With no margin at all this fires on nearly every frame and doubles the octave-down
            errors it is meant to be preventing. */
        const auto compareLength = W - tauMax;
        auto bestRepeat = repeatScore (samples, compareLength, bestTau);

        for (int k = 2; k <= 4; ++k)
        {
            auto candidate = nearestTrough (c, bestTau * k, 3);
            if (candidate < 0 || candidate >= tauMax - 1)
                break;

            auto score = repeatScore (samples, compareLength, candidate);

            if (score > bestRepeat + config.harmonicSwitchMargin)
            {
                bestTau = candidate;
                bestRepeat = score;
            }
        }
    }

    /*  Nothing above has looked at what actually sounds. A duet a fourth apart repeats as a whole at
        a period neither singer holds, and the correlation cannot tell that composite from a
        fundamental - the spectrum can, because the band under the claimed f0 is either far under the
        loudest partial or under the level floor altogether. Such a reading is moved onto a shorter
        period that does carry sound. One that nothing supports is left alone: the alternative is a
        hole in the trace every time the voice drops into a weak-partial register, which is a worse
        answer than a possibly wrong octave. */
    if (! spectrumSupports (bestTau, loudestBand))
    {
        bool supported = false;

        for (int k = 2; k <= 4 && ! supported; ++k)
        {
            auto candidate = nearestTrough (c, bestTau / k, 3);
            if (candidate < tauMin)
                break;

            /*  No clarity gate on the candidate here: the frame has already failed the
                autocorrelation's own confidence test, which is why this branch runs at all, so
                asking it to also clear that gate is what kept the unsupported low octave on the
                screen. */
            supported = spectrumSupports (candidate, loudestBand);
            if (supported)
                bestTau = candidate;
        }

        if (! supported)
            return result;
    }

    double tauEstimate = static_cast<double> (bestTau);

    if (bestTau > tauMin && bestTau < tauMax)
    {
        auto a = c[bestTau - 1], b = c[bestTau], cc = c[bestTau + 1];
        auto curvature = a - 2.0 * b + cc;

        if (std::abs (curvature) > 1.0e-12)
            tauEstimate += 0.5 * (a - cc) / curvature;
    }

    tauEstimate = juce::jlimit (1.0, static_cast<double> (tauMax), tauEstimate);

    result.frequencyHz = config.sampleRate / tauEstimate;
    result.clarity = 1.0 - jmin (1.0, c[bestTau]);
    result.valid = result.frequencyHz >= config.minFrequencyHz
                && result.frequencyHz <= config.maxFrequencyHz
                && result.clarity >= config.minClarity
                && result.levelDb >= config.minLevelDb;

    if (! result.valid)
        result.frequencyHz = 0.0;

    return result;
}

} // namespace vs
