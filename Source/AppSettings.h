#pragma once

#include <JuceHeader.h>

#include <vector>

namespace vs
{

enum class WindowFunction
{
    blackmanNuttall,
    hann,
    hamming,
    blackman,
    rectangular
};

/** Mirrors the "Analyzer Settings" page of VoceVista. */
struct AnalyzerSettings
{
    double sampleRate = 44100.0;

    /** Resolution of the scrolling spectrogram, in Hz per FFT bin. */
    double spectrogramResolutionHz = 5.4;

    /** Resolution of the instantaneous spectrum panel, in Hz per FFT bin. */
    double spectrumResolutionHz = 1.3;

    /** The "Spectrum Time Window" control. VoceVista also offers a fixed-length window; the app
        only ever runs the updates-per-second form of it, so the mode itself is not a setting. */
    double updatesPerSecond = 12.0;

    WindowFunction windowFunction = WindowFunction::blackmanNuttall;
    double spectrumAveragingMs = 200.0;

    /** The "Pitch Detection Time Window" dropdown: 43.1 Hz is VoceVista's default (23.2 ms, 1024 samples). */
    double pitchWindowResolutionHz = 43.1;

    double pitchMinFrequencyHz = 65.0;
    double pitchMaxFrequencyHz = 1400.0;
    double pitchMinClarity = 0.50;      // 0..1
    double pitchMinIntensityDb = -50.0;
    bool preferHarmonicFundamental = true;

    /** VoceVista picks the nearest power of two, so 5.4 Hz lands on its stated 8192 points. */
    int getSpectrogramFftSize() const   { return roundToPowerOfTwo (sampleRate / spectrogramResolutionHz); }

    /** FFT length for the instantaneous spectrum: 1.3 Hz lands on VoceVista's 32768 points. */
    int getSpectrumFftSize() const      { return roundToPowerOfTwo (sampleRate / spectrumResolutionHz); }

    /** Samples advanced between two consecutive instantaneous spectrum / pitch frames. */
    int getSpectrogramHop() const
    {
        return jmax (1, roundToInt (sampleRate / updatesPerSecond));
    }

    /** Samples advanced between two consecutive long-term spectrogram columns. VoceVista's
        scrolling view is far finer than 12 updates/s would allow, so it re-uses the spectrogram
        window eight times per slide instead of tying its column pitch to the spectrum rate. */
    int getSpectrogramColumnHop() const    { return jmax (1, getSpectrogramFftSize() / 8); }

    /** Columns stored per second of audio, the rate every long-term buffer capacity is sized by. */
    double getSpectrogramColumnsPerSecond() const { return sampleRate / static_cast<double> (getSpectrogramColumnHop()); }

    /** Sample count behind the "Pitch Detection Time Window" reading. */
    int getPitchWindowSize() const      { return roundToPowerOfTwo (sampleRate / pitchWindowResolutionHz); }

    static int roundToPowerOfTwo (double value)
    {
        auto order = jlimit (5, 17, static_cast<int> (std::round (std::log2 (jmax (1.0, value)))));
        return 1 << order;
    }

    /** Compared whole, because a settings push has to know whether anything the processors are
        built from actually moved -- see AnalysisEngine::updateSettings. A new field belongs in this
        list for exactly the same reason it belongs in the transform sizes above. */
    bool operator== (const AnalyzerSettings& other) const
    {
        return sampleRate == other.sampleRate
            && spectrogramResolutionHz == other.spectrogramResolutionHz
            && spectrumResolutionHz == other.spectrumResolutionHz
            && updatesPerSecond == other.updatesPerSecond
            && windowFunction == other.windowFunction
            && spectrumAveragingMs == other.spectrumAveragingMs
            && pitchWindowResolutionHz == other.pitchWindowResolutionHz
            && pitchMinFrequencyHz == other.pitchMinFrequencyHz
            && pitchMaxFrequencyHz == other.pitchMaxFrequencyHz
            && pitchMinClarity == other.pitchMinClarity
            && pitchMinIntensityDb == other.pitchMinIntensityDb
            && preferHarmonicFundamental == other.preferHarmonicFundamental;
    }

    bool operator!= (const AnalyzerSettings& other) const  { return ! (*this == other); }
};

/** Mirrors the "Colormap Editor" page. */
struct ColorMapSettings
{
    struct ControlPoint
    {
        float position;     // 0..1 across the displayed dynamic range
        juce::Colour colour;
    };

    double brightnessDb = -9.0;     // dB value that maps to the middle of the ramp
    double contrastDb = 60.0;       // total dB span covered by the ramp
    bool useShadedRelief = true;

    /** The f0 trace drawn over the long-term picture. VoceVista ships it white and lets it be
        switched off, and both belong here rather than in the analyzer because nothing about the
        reading changes -- only the line drawn on top of the columns that carry it. */
    bool pitchLineVisible = true;
    juce::Colour pitchLineColour = juce::Colours::white;

    /** VoceVista's own ramp: 256 entries read straight off its Colormap Editor, which is what the
        "VoceVista Video" map is made of. The control points below only describe the other two
        presets, so the two ways of defining a ramp stay apart instead of fighting over one list. */
    bool useVoceColourTable = true;

    std::vector<ControlPoint> controlPoints;

    /** The ramp runs from (brightness - contrast) at the bottom up to brightness at the top. */
    float getRangeEndDb() const     { return static_cast<float> (brightnessDb); }
    float getRangeStartDb() const   { return static_cast<float> (brightnessDb - contrastDb); }
};

/** Mirrors the "Frequency Scale" page. */
struct FrequencyScaleSettings
{
    enum class Axis  { logarithmic, linear };
    enum class Notation { scientific, helmholtz, galinje, latin };

    Axis axis = Axis::logarithmic;
    double lowFrequencyHz = 131.0;
    double highFrequencyHz = 9397.0;
    double concertPitchA = 440.0;
    bool showNoteNames = true;
    bool showFrequency = true;
    bool drawNoteLinesOnBackground = true;
    Notation notation = Notation::scientific;

    /** The same reason as in AnalyzerSettings: the row maps and the axis labels are built from this
        struct, so a push has to be able to tell a scale change from a colour or gain tweak. */
    bool operator== (const FrequencyScaleSettings& other) const
    {
        return axis == other.axis
            && lowFrequencyHz == other.lowFrequencyHz
            && highFrequencyHz == other.highFrequencyHz
            && concertPitchA == other.concertPitchA
            && showNoteNames == other.showNoteNames
            && showFrequency == other.showFrequency
            && drawNoteLinesOnBackground == other.drawNoteLinesOnBackground
            && notation == other.notation;
    }

    bool operator!= (const FrequencyScaleSettings& other) const  { return ! (*this == other); }
};

/** What the machine this program is running on reports as its total logical threads, taken once at
    startup. It is both the ceiling the settings page offers and the number written beside the field,
    so a stronger machine is not capped by what a smaller one was configured with. */
int totalLogicalThreads();

/** The shipped default: half the logical threads, never less than one -- a single thread is the
    serial walk over the file, which is what asking for no splitting at all means. */
constexpr int analysisThreadDivisor = 2;
int defaultAnalysisThreadLimit();

/** Everything the app remembers between the panes. */
struct AppSettings
{
    AnalyzerSettings analyzer;
    ColorMapSettings colorMap;
    FrequencyScaleSettings frequencyScale;

    bool inputMonitoringEnabled = false;
    bool recordStereo = false;
    double micGain = 1.0;
    double playbackGain = 1.0;

    /** The rate the microphone capture is stored and written at. The device is left at whatever rate
        it will open at and the capture converted to this one, because in shared mode WASAPI only
        ever offers the device's own mix format and silently ignores a request for anything else. */
    double recordingSampleRate = 44100.0;

    /** How much of the window's width the instantaneous-spectrum pane takes. VoceVista's own split
        at 1080p is 679 px of 1920, which is 35.36% -- the setting is a whole percent, so the
        reference it starts from is the rounded 35. */
    int spectrumPanePercent = 35;

    /** How many threads a long file's columns may be split over -- always a real number, because the
        shipped value is resolved from the machine this program starts on rather than left as a
        placeholder. One is the serial walk over the file, which is what asking for no splitting at
        all means; the most that means anything is the thread count of the machine. */
    int analysisThreadLimit = defaultAnalysisThreadLimit();

    /** Whether the instantaneous spectrum is drawn with its frequency axis pointing up, as a
        neighbour of the long-term view rather than a plot of its own. VoceVista's default: the two
        panes then share the one vertical frequency scale on the far left, and the dB scale moves to
        the bottom of the right pane. Nothing the processors are built from changes, so this is not
        part of AnalyzerSettings -- turning it over costs no pass over the file. */
    bool spectrumHorizontal = false;

    /** The four strips the View menu switches. They travel with the layout because they describe
        what sits on screen, not how the audio was cut: an uncommitted page leaves them at the
        shipped default, and 应用 is what writes them back. */
    bool showKeys = true;
    bool showFrequencyScale = true;
    bool showIntensityScale = true;
    bool showSpectrum = true;
};

AppSettings& getAppSettings();

/** The name a notation is stored under in settings.ini, and back. Kept as text rather than the
    enum's number so a reordered enum cannot silently relabel an existing file. */
const char* notationName (FrequencyScaleSettings::Notation notation);
FrequencyScaleSettings::Notation notationFromName (const juce::String& name);

/** Writes the fields the settings window can change, so the next run opens where this one left off. */
void saveFrequencyScaleSettings (const FrequencyScaleSettings& settings);
void saveAnalyzerSettings (const AnalyzerSettings& settings);
void saveSpectrumPanePercent (int percent);
void saveAnalysisThreadLimit (int limit);
void saveSpectrumHorizontal (bool horizontal);

/** 录音采样率, which reopens the capture device rather than resampling what it gives. */
void saveRecordingSampleRate (double rate);

/** The pitch trace's two display settings, which the settings page commits on its own -- the ramp
    itself is rebuilt from the toolbar's sliders and never written here. */
void savePitchLineSettings (bool visible, juce::Colour colour);

/** The four strips the View menu switches, kept together so one commit can't leave the page half
    restored: a partial save would show the keys without their frequency scale, or the curve
    without the bar that drags its level. */
void saveViewToggles (bool showKeys, bool showFrequencyScale, bool showIntensityScale, bool showSpectrum);

/** The block of settings the toolbar's profile picker switches as one unit: everything the settings
    page offers from 频率标尺 down to 瞬时频谱图显示方式. The language, the thread ceiling and the
    session-restore checkbox describe the program rather than the reading of a voice, and the rest of
    the toolbar sliders belong to the picture on screen rather than to the analysis, so none of them
    travel with it.

    Only the fields the page can change are listed: a whole-struct copy would drag in the sample rate
    the running file set and the concert pitch, and a profile that reads as 自定义 because a 48 kHz
    file was opened is a profile that tells the user nothing true. */
struct ProfileSettings
{
    double lowFrequencyHz  = AppSettings{}.frequencyScale.lowFrequencyHz;
    double highFrequencyHz = AppSettings{}.frequencyScale.highFrequencyHz;
    FrequencyScaleSettings::Notation notation = AppSettings{}.frequencyScale.notation;

    double spectrogramResolutionHz   = AppSettings{}.analyzer.spectrogramResolutionHz;
    double spectrumResolutionHz      = AppSettings{}.analyzer.spectrumResolutionHz;
    double updatesPerSecond          = AppSettings{}.analyzer.updatesPerSecond;
    double pitchWindowResolutionHz   = AppSettings{}.analyzer.pitchWindowResolutionHz;
    double pitchMinFrequencyHz       = AppSettings{}.analyzer.pitchMinFrequencyHz;
    double pitchMaxFrequencyHz       = AppSettings{}.analyzer.pitchMaxFrequencyHz;

    int spectrumPanePercent = AppSettings{}.spectrumPanePercent;
    double dbRangeDb = AppSettings{}.colorMap.contrastDb;
    bool spectrumHorizontal = AppSettings{}.spectrumHorizontal;

    static ProfileSettings from (const AppSettings&);
    void copyInto (AppSettings&) const;

    bool operator== (const ProfileSettings& other) const
    {
        return lowFrequencyHz == other.lowFrequencyHz
            && highFrequencyHz == other.highFrequencyHz
            && notation == other.notation
            && spectrogramResolutionHz == other.spectrogramResolutionHz
            && spectrumResolutionHz == other.spectrumResolutionHz
            && updatesPerSecond == other.updatesPerSecond
            && pitchWindowResolutionHz == other.pitchWindowResolutionHz
            && pitchMinFrequencyHz == other.pitchMinFrequencyHz
            && pitchMaxFrequencyHz == other.pitchMaxFrequencyHz
            && spectrumPanePercent == other.spectrumPanePercent
            && dbRangeDb == other.dbRangeDb
            && spectrumHorizontal == other.spectrumHorizontal;
    }

    bool operator!= (const ProfileSettings& other) const  { return ! (*this == other); }
};

/** The three states the picker reads. VoceVista ships two profiles; the third is not a preset but
    what the box has to say once the settings match neither of them. */
inline const juce::String singingProfileName = "singing";
inline const juce::String speechProfileName  = "speech";
inline const juce::String customProfileName  = "custom";

/** The block a profile names: 演唱 is the shipped default, 说话 the same block with the frequency
    range moved to the keyboard's own span, C2 to G8 at A=440. Nothing else differs between them --
    that range is the whole of what the two are documented to be. */
inline ProfileSettings defaultProfileSettings (const juce::String& profile)
{
    ProfileSettings settings;

    if (profile == speechProfileName)
    {
        settings.lowFrequencyHz  = 65.406;    // C2
        settings.highFrequencyHz = 6271.927;   // G8
    }

    return settings;
}

/** The span 长时分析并行线程 accepts. The bottom is one thread, which is the serial pass rather than a
    disabled analysis; the top is not a constant at all but the thread count of the machine the page is
    running on, so the highest choice on offer is the last one that can still go faster. */
constexpr int lowestAnalysisThreadLimit = 1;

/** The span 瞬时频谱宽度 accepts, in percent of the window -- shared because both the loader's
    range check and the settings page's own clamp need it. */
constexpr int lowestSpectrumPanePercent = 10, highestSpectrumPanePercent = 60;

/** The only two rates 录音采样率 offers, for now. */
inline constexpr double recordingSampleRates[] = { 44100.0, 48000.0 };

/** Whether a rate is one of those two. A hand-edited settings.ini that names anything else falls
    back to the default rather than asking the device for a rate it may not have. */
bool isRecordingSampleRate (double rate);

/** The span 音量dB总范围 accepts, in dB, and the same one the toolbar's contrast slider is set to:
    the two ways of changing this number have to run out of the same limit. */
constexpr int lowestContrastDb = 20, highestContrastDb = 100;

/** settings.ini, next to VocalSpectrum.exe. The folder of the last opened file and the settings
    the settings window changes live there.

    Read once on first use, so the file is only touched when a value actually changes. */
juce::String getSetting (const juce::String& key, const juce::String& fallback = {});
void setSetting (const juce::String& key, const juce::String& value);

} // namespace vs
