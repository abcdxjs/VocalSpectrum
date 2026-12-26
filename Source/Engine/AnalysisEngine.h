#pragma once

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <thread>
#include <vector>

#include "../AppSettings.h"
#include "../Utf8Literal.h"
#include "../Analysis/ColorMap.h"
#include "../Analysis/FrequencyScale.h"
#include "../Analysis/PitchDetector.h"
#include "../Analysis/SpectrogramData.h"
#include "../Analysis/SpectrumProcessor.h"

namespace vs
{

/** Fixed vertical resolution of the stored spectrogram, independent of window size;
    the views stretch it, which keeps re-rendering cheap and the data stable across resizes.

    1024 rather than 2048: doubling it again did not dim the quiet regions, because below a couple
    of kilohertz the log axis makes neighbouring rows share the same FFT bin, so averaging them
    averages one value with itself. What is left to explain is how the bins are gathered into a row,
    not how many rows there are. */
constexpr int analysisRows = 1024;

/** How dark the part the filters do not pass is drawn over. VoceVista blacks it out completely; the
    veil started at 0.35 and was judged too pale, so this is the second try -- one number to move if
    it should go all the way to a blackout. */
constexpr float filterMaskAlpha = 0.75f;

/** The offline pass splits its columns over the threads the settings page allows, and no chunk of
    audio is shorter than this. A chunk has to re-read the samples its first column's window reaches
    back into -- one transform plus one pitch window, about 0.2 s -- and that overlap is work thrown
    away: at 20 s it is under 1% of the chunk, at 5 s it is 4%. Below one chunk's length the pass
    stays on the serial path it has always used. */
constexpr double minSecondsPerChunk = 20.0;

/** Extensions the file chooser may offer: what JUCE and Media Foundation read directly, plus
    the lossless containers that only an external ffmpeg can decode. */
juce::String audioFileWildcard();

/** Single-producer (audio thread) / single-consumer (analysis thread) float ring. */
class SampleFifo
{
public:
    void reset (int capacitySamples);
    bool push (const float* samples, int numSamples);
    int pop (float* dest, int maxSamples);
    int getAvailable() const;

private:
    std::vector<float> data;
    size_t mask = 0;
    std::atomic<size_t> writePos { 0 };
    std::atomic<size_t> readPos  { 0 };
};

/** Owns the audio device, the file reader, the analysis thread and every result the panes draw. */
class AnalysisEngine   : public juce::AudioIODeviceCallback
{
public:
    enum class Mode  { idle, file, live };

    AnalysisEngine();
    ~AnalysisEngine() override;

    void initialiseDevices();
    void initialiseDevices (int numInputChannels, int numOutputChannels);

    /** Re-opens the device with input channels once microphone permission has been granted. */
    void enableInputDevice();

    /** Opens the device on a worker thread under a "Loading..." window. Enumerating the drivers
        and starting the first stream costs seconds, and seconds spent on the message thread are
        seconds the app cannot paint its own hint. */
    void initialiseDevicesAsync();

    void shutdown();

    /** Re-applies the Analyzer Settings / Colormap / Frequency Scale pages. */
    void updateSettings (const AppSettings& newSettings, bool rebuildFileSpectrogram);

    Mode getMode() const           { return mode.load(); }
    bool isLive() const            { return getMode() == Mode::live; }
    bool hasFile() const           { return fileLoaded.load(); }

    /** True from the moment an open is accepted until its first pass over the file ends, in either
        direction. That is exactly the window in which the instantaneous pane still has nothing to
        draw, and so what the 载入中 notice is for. */
    bool isLoadingFile() const     { return loadingFile.load(); }

    /** How far that pass has got, 0..1 -- and it stays at 0 for as long as a format is being
        decoded before the analysis even starts. */
    double getLoadProgress() const { return analysisProgress.load(); }

    //==============================================================================
    /** Returns false only when the file itself is missing. Anything JUCE cannot open is decoded
        on a background thread -- Media Foundation first, then ffmpeg -- so a true result means
        "accepted", not "playing". */
    bool loadFile (const juce::File& file, juce::String& error);
    void closeFile();
    juce::File getCurrentFile() const;

    /** Where this program last left the playhead on a document: the one on screen answers from the
        live cursor, any other from the finished pass waiting in the cache. Files the engine knows
        nothing about answer zero, which is what a document opened for the first time starts at. */
    double rememberedCursorFor (const juce::File& file) const;

    void play();
    void stopPlayback();
    void togglePlayback();
    bool isTransportPlaying() const;

    void seekTo (double seconds);
    double getPositionSeconds() const;
    double getDurationSeconds() const;


    /** Analyses the audio the transport is actually reading, so the spectrum, the pitch and the
        playhead keep moving while the file plays. */
    void followPlayhead();

    /** VoceVista's toolbar loop: with it on, reaching the end of the document winds the transport
        back to the top and keeps playing instead of stopping. */
    void setLoopPlayback (bool on)      { loopPlayback.store (on); }
    bool isLoopPlayback() const         { return loopPlayback.load(); }

    /** Sounds a piano-like reference note for the keyboard strip. */
    void playReferencePitch (int midiNote);

    /** The frequency the spectrum cursor points at; zero or below means no cursor. VoceVista marks
        that same frequency in the long-term view too, where it reads as a horizontal line because
        this pane's axis is frequency. */
    void setCursorFrequency (double hz) { cursorFrequencyHz.store (hz); }
    double getCursorFrequency() const   { return cursorFrequencyHz.load(); }

    //==============================================================================
    /** VoceVista's region markers: two moments on the timeline, landed where the playhead stands
        when the user asks, that the long-term view shades and the copy command reads between. */
    static constexpr double noMarker = -1.0;

    double getMarkerStart() const   { return markerStartSeconds.load(); }
    double getMarkerEnd() const     { return markerEndSeconds.load(); }
    bool hasRegion() const          { return markerStartSeconds.load() >= 0.0
                                          && markerEndSeconds.load() > markerStartSeconds.load(); }
    void setMarkerStartAtCursor();
    void setMarkerEndAtCursor();
    void clearMarkers();

    /** 复制所选区域到新音频文件: the marked span written out beside its source under a name that
        says where it came from, and handed back so the caller can open it -- a real file, with a
        tab, a name and everything that goes with one, rather than an in-memory document the panes
        have to be coaxed into showing. Empty file on failure, with the reason in `error`. */
    juce::File copyRegionToNewFile (juce::String& error);

    //==============================================================================
    /** The markers as a selection. Everything below acts on the span between them, so 选择可视区域
        and 全选 are nothing more than two ways of putting the pair down. */
    void selectRange (double startSeconds, double endSeconds);
    /** 开始标记 at the top of the document, 结束标记 at its end. */
    void selectAll();

    /** Whether the clipboard holds audio at all. */
    bool hasClipboardAudio() const         { return ! clipboardSamples.empty(); }

    /** Whether the document on screen may be written on right now: it has to be editable, it has to
        hold audio, and the microphone must not be in the middle of capturing into it. */
    bool canEditAudio() const;

    /** Whether 复制 has anything to copy. Copying only reads, so it stays available on a read-only
        document -- which is what lets a selection be carried from a file nobody may touch into a
        document that may. */
    bool canCopyRegion() const;

    /** All six return an empty string on success, otherwise why nothing was done. Cut, delete,
        delete-all, crop and paste change the audio, so each of them turns an opened file into a take
        first and leaves it unsaved; copying never touches the document. */
    juce::String copySelection();
    juce::String cutSelection();
    /** 粘贴 puts the clipboard in at the playhead. The two sample rates have to agree: this program
        does not resample behind the user's back. */
    juce::String pasteAtCursor();
    juce::String deleteSelection();
    juce::String deleteAllAudio();
    juce::String cropToSelection();

    //==============================================================================
    /** VoceVista's Filters, one step at a time: each one is a band the user drags across the
        spectrogram, and the playback is the sum of whichever bands are switched on -- so two bands
        let you hear the fundamental and one formant cluster together and lose the rest. Up to three
        at once, which is as many as the picture stays readable with. */
    static constexpr int maxPlaybackFilters = 3;

    /** How many bands exist; a band exists once its upper edge is above zero. */
    int getFilterCount() const          { return filterCount.load(); }
    double getFilterLowHz (int index) const;
    double getFilterHighHz (int index) const;
    bool isFilterOn (int index) const;
    /** Appends a band, or replaces the one at that index -- both capped at maxPlaybackFilters. */
    void addFilter (double lowHz, double highHz);
    void setFilterRange (int index, double lowHz, double highHz);
    void setFilterOn (int index, bool on);
    /** Takes one band out and lets the ones below it up, so the menu list and the picture stay
        numbered the same way the bands were added. */
    void removeFilter (int index);
    void clearFilters();

    /** The bands the switched-on filters pass, as intervals on the frequency axis's own 0..1 scale,
        merged so overlapping bands count once. Empty when nothing is passing -- which is the same as
        saying the picture needs no veil over it. Both panes ask for this and mask the rest their own
        way: the long-term view's frequency runs upward, the spectrum pane's runs sideways. */
    juce::Array<juce::Range<float>> passingFrequencyBands() const;

    //==============================================================================
    void startLive();
    void stopLive();

    /** VoceVista never writes on an opened file, and it keeps the record button off for one until
        the user makes a recording of their own: the new document starts empty and is only then
        somewhere the microphone can put audio. Same reason -- an accidental click should never be
        able to touch the file on screen. */
    void createNewRecording ();

    /** Whether the document on screen may be written to. An opened file starts read-only and a
        recording document starts editable; the menu item is what turns the first into the second,
        and nothing but that item ever does. */
    bool isDocumentEditable() const      { return documentEditable.load(); }
    void setDocumentEditable (bool editable);

    /** Whether the microphone has somewhere to go right now. */
    bool canStartLive() const;
    bool hasRecordingSession() const    { return recordingSession.load(); }

    /** Ends the recording document: the capture, its name and the record button all go back to
        having no document to belong to. */
    void closeRecording ();

    /** Keeps the recording document in memory while another file is shown on its tab. The next
        time the recording tab is clicked it comes back exactly as it was: samples, picture,
        cursor, markers and unsaved state. */
    bool stashRecordingSession();
    bool restoreStashedRecording();
    void discardStashedRecording();
    bool hasStashedRecording() const          { return stashedRecording != nullptr; }
    bool hasUnsavedStashedRecording() const;
    double getStashedRecordingSeconds() const;

    /** Seconds of microphone audio the current recording holds. */
    double getRecordingSeconds() const;
    bool hasRecordingAudio() const;
    /** What the capture holds that the last save did not write out -- recording on after a save
        counts, because closing then throws the tail away just as much as never saving at all.
        Message thread only: it reads the name the save dialog writes. */
    bool hasUnsavedRecording() const;
    /** The file a saved recording was written to, empty while the capture is still nameless. */
    const juce::File& getRecordingFile() const   { return recordingFile; }
    /** 立体声 / 单声道: how many channels the next take is captured, kept and saved with. What is
        asked here reaches a document only when that document is made -- a take already in memory
        keeps the layout it was made with, exactly as it keeps the rate it was made at. */
    void setRequestedTakeChannels (int channels);
    /** The layout the take on screen actually has: 1 or 2. */
    int getTakeChannels() const    { return takeChannels.load(); }
    /** The opened file this take was made out of, empty for a recording that was never a file.
        粘贴 and 在文件上录音 both write on a document the user opened, and the strip needs to know
        that so it keeps showing that file rather than adding a second, nameless tab beside it. */
    const juce::File& getTakeOriginFile() const   { return takeOriginFile; }
    /** The file 保存音频文件 writes to without asking: the file a saved take was written to, the
        opened file the take was made out of, or the opened file itself. Empty for a take that has
        never been written out, which is what leaves 保存录音为… a dialog instead. */
    juce::File getDocumentFile() const;
    /** Empty on success, otherwise why the file was not written. */
    juce::String saveRecordingTo (const juce::File& dest);
    /** 另存为: a copy of whatever audio is on screen -- the capture when there is one, the opened
        file otherwise -- in the format dest's extension names. Only a recording takes the new name;
        an opened file keeps the one on its tab. */
    juce::String saveCopyTo (const juce::File& dest);

    //==============================================================================
    /** A pickable capture device. AudioDeviceSetup addresses a device by its bare name inside one
        device type, and the same name can exist under several types (WASAPI, DirectSound, ASIO),
        so both halves have to travel together. */
    struct InputDeviceInfo
    {
        juce::String deviceName;    // what AudioDeviceSetup::inputDeviceName wants
        juce::String typeName;      // the AudioIODeviceType it belongs to
        juce::String displayText;   // type + name, for the picker
    };

    std::vector<InputDeviceInfo> getInputDevices();
    InputDeviceInfo getCurrentInputDevice();
    /** Empty on success, otherwise what the device manager reported. */
    juce::String setInputDevice (const juce::String& typeName, const juce::String& deviceName);
    void setPlaybackGain (double gain);
    double getPlaybackGain() const;
    juce::AudioDeviceManager& getDeviceManager() { return deviceManager; }

    //==============================================================================
    /** Views must hold the data lock while touching SpectrogramData. */
    juce::CriticalSection& getDataLock()        { return dataLock; }
    SpectrogramData& getFileData()              { return fileData; }
    SpectrogramData& getLiveData()              { return liveData; }
    SpectrogramData& getActiveData()            { return getMode() == Mode::file ? fileData : liveData; }

    const ColorMap& getColorMap() const         { return colorMap; }
    const FrequencyScale& getFrequencyScale() const { return frequencyScale; }
    const AnalyzerSettings& getAnalyzer() const { return appSettings.analyzer; }

    void copyCurrentSpectrum (juce::Array<float>& out) const;
    PitchResult getPitchResult() const;
    double getLevelDb() const                   { return levelDb.load(); }

    /** Bumped whenever transport state, mode or the loaded file changes. */
    juce::ChangeBroadcaster stateChanged;

    /** Reports the failure of a load that had to finish after loadFile returned; runs on the
        message thread and is only called when a background decode goes wrong. The file comes
        along because loadFile already accepted it, and whatever the UI booked for it has to be
        taken back. */
    std::function<void (const juce::File&, juce::String)> fileLoadFailed;

    std::atomic<double> analysisProgress { 0.0 };
    std::atomic<bool> analysisRunning { false };

private:
    struct StashedRecording
    {
        std::vector<float> samples, right;
        SpectrogramData data;
        double rate = 0.0, cursor = 0.0, duration = 0.0;
        double markerStart = noMarker, markerEnd = noMarker;
        int channels = 1;
        bool layoutLatched = false;
        size_t savedFrames = 0, appendedSamples = 0;
        int64 lastVoiced = -1, streamStart = 0;
        juce::File recordingFile, takeOriginFile;
        bool editable = false;
    };

    std::unique_ptr<StashedRecording> stashedRecording;

    void audioDeviceAboutToStart (juce::AudioIODevice* device) override;
    void audioDeviceStopped() override;
    void audioDeviceIOCallbackWithContext (const float* const* inputChannelData, int numInputChannels,
                                           float* const* outputChannelData, int numOutputChannels,
                                           int numSamples, const juce::AudioIODeviceCallbackContext& context) override;

    void configureProcessors();
    /** The rate a capture is stored and analysed at: what 录音采样率 asks for. The device is left
        at whatever rate it will open at and the capture converted to this one, because in shared
        mode WASAPI only ever offers the device's own mix format and silently ignores anything else. */
    double takeRate() const   { return appSettings.recordingSampleRate; }
    /** Hands an already-decoded file to the readers and queues its spectrogram pass. */
    void openWithReader (const juce::File& requested, const juce::File& decoded,
                         std::unique_ptr<juce::AudioFormatReader> probe);
    /** Hands the stored take to the transport so a stopped recording can be listened to. Message
        thread only: it swaps the transport's source, which the audio callback is reading. */
    void attachRecordingSource();
    void detachRecordingSource();
    /** Turns the opened file into a document the microphone may write on, keeping its audio and its
        picture. False when that cannot be done, in which case nothing has been touched. */
    bool convertFileToRecordingSession();
    /** Reads the marked span out of whatever holds the document's audio without changing either. */
    bool readRegion (double startSeconds, double endSeconds, std::vector<float>& out, double& rate);
    /** Turns the document into a take the edits may write on. False when that cannot be done, in
        which case nothing has been touched. */
    bool ensureEditableTake();
    /** Every edit ends here: the samples are not the ones the transport was handed, the timeline the
        markers were laid on is gone, and the long-term picture has to be cut again from what is left. */
    void finishEdit();
    /** The long-term picture, re-cut from the edited take. Runs on the analysis thread. */
    void rebuildTakePicture();
    /** Loop playback: back to the top of whatever the transport is reading, running again. */
    void rewindForLoop();
    /** Decodes in the background so a long lossless file cannot freeze the window. */
    void startExternalDecode (const juce::File& requested);
    /** Runs on the message thread after a pass had to postpone a rebuild. */
    void applyDeferredReconfigure();
    /** The analyzer settings as the FFT sizes and time base should actually use them:
        a file is analysed at its own rate, the microphone at the device rate, and a recording
        that has stopped at the rate its stored samples were captured at. */
    AnalyzerSettings effectiveAnalyzer() const;
    void runAnalysisThread();
    void runOfflineJob();
    /** How many column chunks a pass of this many seconds is worth splitting into. */
    int analysisChunksFor (double durationSeconds) const;
    /** The grid every chunk has to work on, taken from the processors once per pass. */
    struct PassGrid
    {
        int64 columnHop = 0, frameHop = 0, frameOffset = 0;
        int fftSize = 0, pitchSize = 0;
    };
    /** One chunk's columns, oldest first: rows holds numColumns * analysisRows. */
    struct PassChunk
    {
        int64 firstIndex = 0, lastIndex = 0;      // column grid indices, inclusive
        std::vector<float> rows;
        std::vector<double> times;
        std::vector<float> pitches;
        bool aborted = false;
    };
    void runFilePassChunk (const juce::File& file, const AnalyzerSettings& settings,
                           const RowMap& rowMap, const PassGrid& grid, int64 totalSamples,
                           PassChunk& chunk, std::atomic<int64>& columnsDone,
                           const std::atomic<int>& generation, int myGeneration);
    /** The pass spread over `chunks` column ranges and merged back in order. Returns false when a
        chunk could not be read at all, which the caller treats as "this pass produced nothing". */
    bool runSplitFilePass (const juce::File& file, const AnalyzerSettings& settings,
                           int64 totalSamples, int chunks);
    void processLiveSamples();
    void appendHistory (const float* samples, int numSamples);
    void smoothTracedOctaves();
    void emitPendingColumns (bool toFile);
    void resetStreamCounters (int64 startSample = 0);
    void publishFrame (const float* spectrumRows, const PitchResult& pitch);
    void refreshFrameFromFile (double seconds, bool restartAveraging = true);
    /** The analysed frame at one position of the retained microphone capture. */
    void readFrameFromRecording (double seconds, bool restartAveraging = true);
    /** One frame read from audio that is already in hand: the file and a stopped recording share
        this, so a seek lands on the same reading whichever source it came from. */
    void publishStoredFrame (const float* spectrumWindow, const float* pitchWindow, bool restartAveraging);

    AppSettings appSettings;
    juce::File currentFilePath;
    /** What the readers actually open: the same file, unless an external decode produced a PCM copy. */
    juce::File analysisFilePath;

    juce::AudioDeviceManager deviceManager;

    /** Android keeps the chosen capture source across the output-only -> input-open restart: the
        input is only opened once the microphone permission has been granted. */
    juce::String preferredInputDeviceType, preferredInputDeviceName;

    /** The "Loading..." window and the thread underneath it. It drops itself once the device is
        open, so the engine only ever holds it while a load is in flight. */
    struct DeviceLoader;
    std::unique_ptr<DeviceLoader> deviceLoader;
    juce::AudioFormatManager formatManager;
    juce::AudioTransportSource transport;
    juce::TimeSliceThread readAhead { "FileReadAhead" };

    /** Outlives the engine by one shared_ptr copy, so a decode callback that arrives after
        shutdown can drop itself instead of touching a dead object. */
    struct Lifetime  { std::atomic<bool> alive { true }; };
    std::shared_ptr<Lifetime> lifetime;

    juce::ThreadPool decodePool { 1 };
    std::atomic<bool> decodeCancel { false };
    std::atomic<int> loadRequestId { 0 };
    std::unique_ptr<juce::AudioFormatReaderSource> readerSource;

    /*  The take, turned into a memory source for the transport when Play is pressed on a stopped
        recording. The source points into recordingBuffer, so the source always goes first and the
        buffer is only ever rebuilt with no source attached. */
    juce::AudioBuffer<float> recordingBuffer;
    std::unique_ptr<juce::MemoryAudioSource> recordingSource;
    std::atomic<bool> recordingSourceAttached { false };

    /** The toolbar's loop mark; read on the message thread by followPlayhead. */
    std::atomic<bool> loopPlayback { false };

    /** Whether the transport was running the last time followPlayhead looked. Message thread
        only, and only ever read together with the transport. */
    bool wasPlayingLastTick = false;

    /** Separate reader so the message thread can pull one high-resolution frame around the
        playhead without racing the reader the audio callback is using. */
    std::unique_ptr<juce::AudioFormatReader> scrubReader;
    juce::CriticalSection scrubLock;

    STFT spectrogramStft, spectrumStft;
    RowMap spectrogramRows, spectrumRows;
    PitchDetector pitchDetector;
    SpectrumAverager spectrumAverager;
    ColorMap colorMap;
    FrequencyScale frequencyScale;

    SpectrogramData fileData, liveData;

    SampleFifo liveFifo;
    /** What the microphone gave since startLive, kept after the recording stops so the spectrum
        pane still has an audio source to read. A stopped capture otherwise leaves the pane on
        whatever the peak hold had already drained to, which reads as the recording vanishing. */
    std::vector<float> liveRecording;
    /** The take's second channel when it has one, frame-for-frame the length of liveRecording.
        Nothing that is drawn reads it: the picture, the pitch trace and the level are all cut from
        the first channel. It exists so that a 立体声 take can be saved and played back as the two
        channels VoceVista's own stereo files are, and so that a device with a real second input is
        not thrown away. */
    std::vector<float> liveRecordingRight;
    /** How many channels the take on screen was made with. Latched when the take is made, by
        新建录音文件 or by turning an opened file into one -- see setRequestedTakeChannels(). */
    std::atomic<int> takeChannels { 1 };
    std::atomic<int> requestedTakeChannels { 1 };
    /** Whether the take on screen already has its layout. A take made from nothing keeps the chance
        to change until the microphone first writes on it; a take made from a file is decided the
        moment it becomes one. */
    std::atomic<bool> takeLayoutLatched { false };
    /** The second input's samples, on its way from the callback to the storage. The analysis never
        sees this one. */
    SampleFifo liveFifoRight;
    std::atomic<double> liveRecordingRate { 0.0 };
    std::atomic<bool> recordingLoaded { false };
    /** End sample of the last live frame that carried phonation: a stopped recording opens there
        rather than on the room noise at its tail. */
    std::atomic<int64> lastVoicedSample { -1 };
    mutable juce::CriticalSection recordingLock;
    /** Whether the document on screen is one the microphone may write on. */
    std::atomic<bool> recordingSession { false };
    /** Whether the document on screen may be written to at all -- see isDocumentEditable(). An
        opened file is read-only until the menu says otherwise, which is what keeps a stray click on
        the record button from turning somebody's file into a take. */
    std::atomic<bool> documentEditable { false };
    /** Frames of the capture the last save wrote out; anything longer than this is audio no file
        holds yet. */
    std::atomic<size_t> savedRecordingFrames { 0 };
    /** What the microphone has added to this document, which is what maxLiveRecordingSeconds bounds.
        Audio that was already in the document when it was created or converted does not count
        against it, so recording onto a long file can still lengthen it. */
    std::atomic<size_t> liveAppendedSamples { 0 };
    juce::File recordingFile;   // message thread only: the save dialog sets it, the strip reads it
    /** The opened file the current take was converted from; empty for a take that began as a
        recording. Message thread only, like the take itself. */
    juce::File takeOriginFile;
    /** The audio the edit commands carry between documents: 复制 fills it, 粘贴 empties it. Message
        thread only, like every command that reads or writes it. */
    std::vector<float> clipboardSamples;
    std::atomic<double> clipboardRate { 0.0 };
    /** Set by finishEdit and picked up by the analysis thread, so a long take does not freeze the
        window while its columns are cut again. */
    std::atomic<bool> rebuildPending { false };
    /** Turns what the device handed over at its own rate into takeRate(). Analysis thread only,
        like the samples it feeds and the carry it has not used yet. */
    juce::WindowedSincInterpolator captureResampler;
    std::vector<float> captureCarry, captureOut;
    /** The second channel's own copy of the same conversion. It has to be a separate interpolator
        and a separate carry: the state is per stream, and sharing one across two channels is what
        made the playback filters skip once per block back in November. Both streams are handed the
        same counts, so the two produce the same number of frames and stay aligned. */
    juce::WindowedSincInterpolator captureResamplerRight;
    std::vector<float> captureCarryRight, captureOutRight;
    /** Asks the analysis thread to start the conversion over, because the device changed rate or a
        new capture began. Set from the message and device threads, so it is a flag rather than a
        call. */
    std::atomic<bool> captureResetPending { false };
    std::vector<float> history;
    std::vector<float> columnRows;
    std::vector<float> pitchFrame;
    std::vector<float> popBuffer;
    std::vector<float> popBufferRight;

    mutable juce::CriticalSection dataLock;
    mutable juce::CriticalSection frameLock;
    juce::Array<float> currentSpectrum;
    PitchResult currentPitch;
    std::atomic<double> levelDb { -120.0 };

    std::atomic<Mode> mode { Mode::idle };
    std::atomic<bool> fileLoaded { false };
    /** Set the moment an open is accepted and cleared when the first pass over that file is over;
        see isLoadingFile(). */
    std::atomic<bool> loadingFile { false };
    std::atomic<bool> liveActive { false };
    std::atomic<bool> workerStop { false };
    std::thread analysisWorker;

    std::atomic<bool> offlinePending { false };
    std::atomic<bool> reconfigurePending { false };
    /** Bumped when the microphone takes over, so a file pass that is already running hands the
        analysis thread back instead of declaring its own source the live one. */
    std::atomic<int> offlineGeneration { 0 };
    juce::File offlineFile;
    double fileSampleRate = 44100.0;

    std::vector<float> mixScratch;
    /** The second input's block on its way into liveFifoRight, and the level the meter reads --
        the first channel's, because that is the one the picture is cut from. */
    std::vector<float> rightScratch;

    /*  带通滤波. The edges live in atomics because the message thread writes them while the pointer
        is dragged and the audio callback reads them every block; the biquads and the two buffers
        belong to the callback thread alone, which is why rebuilding them is asked for by a flag
        rather than done where the click happened. */
    std::atomic<int> filterCount { 0 };
    std::atomic<double> filterLowHz[maxPlaybackFilters]  { 0.0, 0.0, 0.0 };
    std::atomic<double> filterHighHz[maxPlaybackFilters] { 0.0, 0.0, 0.0 };
    std::atomic<bool> filterOn[maxPlaybackFilters]       { false, false, false };
    std::atomic<bool> filterRebuild { false };
    std::atomic<bool> filterReset { false };
    juce::IIRFilter* playbackSection (int band, int section, int channel);
    std::vector<juce::IIRFilter> filterSections;   // [band][section][channel]
    int filterSectionChannels = 0;
    double filterBuiltAtRate = 0.0;
    juce::AudioBuffer<float> filterSource, filterWork;
    void applyPlaybackFilter (juce::AudioBuffer<float>&);
    int historyFill = 0;
    int64 totalAppended = 0;
    int64 nextColumnSample = 0;
    int64 nextFrameSample = 0;
    /** Sample of the retained capture a live take started at, so a re-recorded take keeps being
        timed from the green line even after configureProcessors rebuilds the processors. */
    std::atomic<int64> liveStreamStartSample { 0 };
    float lastPitchHz = 0.0f;

    /** Pitches already computed on the frame clock, waiting for the columns at or after their
        moment. The two clocks are run over one chunk at a time and the frame loop finishes first,
        so stamping every column with whatever it ended on put the trace up to a whole chunk ahead
        of the picture it belonged to. */
    std::vector<std::pair<int64, float>> pendingPitches;

    std::atomic<double> cursorSeconds { 0.0 };
    /** The region markers, in seconds of whatever is on screen; see getMarkerStart(). */
    std::atomic<double> markerStartSeconds { noMarker }, markerEndSeconds { noMarker };

    /** What a finished pass over one file leaves behind, kept so that coming back to a tab does not
        read the file and recompute the whole picture again -- which is what made every switch feel
        like a fresh open. The two settings structs travel with it because the columns only mean
        what the analysis that made them said: a different resolution, a different frequency range,
        or a file that changed on disk is a different picture, and then the pass runs again.

        The current document is not in here -- it is the live one -- so a file being looked at costs
        its memory once, not twice. */
    struct CachedPass
    {
        SpectrogramData data;
        double duration = 0.0, sampleRate = 0.0, cursor = 0.0;
        juce::Time modified;
        AnalyzerSettings analyzer;
        FrequencyScaleSettings scale;
    };

    std::map<juce::String, CachedPass> passedFiles;
    void storePassFor (const juce::File&);
    std::atomic<double> fileDuration { 0.0 };
    /** The file's own cursor and length, kept while the live clock uses those two. */
    double fileCursorBeforeLive = 0.0;
    double fileDurationBeforeLive = 0.0;
    std::atomic<double> cursorFrequencyHz { 0.0 };

    juce::CriticalSection pianoLock;
    std::unique_ptr<juce::AudioBuffer<float>> pianoBuffer;
    int pianoReadPos = 0;
    std::atomic<double> deviceSampleRate { 44100.0 };
};

} // namespace vs
