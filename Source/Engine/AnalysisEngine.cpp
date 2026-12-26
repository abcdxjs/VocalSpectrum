#include "AnalysisEngine.h"

#include "PianoTone.h"
#include "MacApeFormat.h"

#include <chrono>

#if JUCE_WINDOWS
 #include <mfapi.h>
 #include <mfidl.h>
 #include <mfreadwrite.h>
#endif

#if JUCE_ANDROID
 #include <fcntl.h>
 #include <unistd.h>
 #include <media/NdkMediaCodec.h>
 #include <media/NdkMediaExtractor.h>
 #include <media/NdkMediaFormat.h>
 #include <media/NdkMediaMuxer.h>
#endif

namespace vs
{

namespace
{
int getUpdatesPerSecond (const AnalyzerSettings& a)
{
    return jmax (1, juce::roundToInt (a.updatesPerSecond));
}

/*  JUCE reads wav, aif, flac, ogg and mp3 itself; Media Foundation, which every desktop Windows
    already ships, adds m4a, aac, wma and mp4; Monkey's Audio has a decoder of its own that travels
    with the program as MACDll64.dll (see MacApeFormat); and only the remaining lossless containers
    need an external ffmpeg. A file no built-in reader opened goes through the fallback decoders in
    that order and the one that answers wins. */
const char* const mediaFoundationExtensions[] = { "m4a", "aac", "mp4", "wma", "wmv", "asf" };

const char* const macDllExtensions[] = { "ape" };

const char* const ffmpegOnlyExtensions[] = { "wv", "tta", "mpc", "tak", "ofr", "ofs",
                                             "la", "shn", "dsf", "dff", "mka", "mlp", "truehd" };

/*  JUCE's Opus reader is already compiled into this program -- libopus and opusfile sit in
    juce_audio_formats/codecs/opus -- but it claims only ".opus", and AudioFormatManager asks each
    registered format `canHandleFile (file)` before letting that format see a single byte. So Opus in
    the container it was designed for, a file named .ogg, was refused on its name alone and fell
    through to Media Foundation (which on Windows 10 has no Ogg source reader) and then to an external
    ffmpeg. This wrapper hands the same reader the Ogg extensions. The verdict is still taken from the
    OpusHead inside the stream, so a Vorbis .ogg is left untouched and reaches libvorbis exactly as it
    always did -- the name only opens the door, the bytes still decide. */
class OggOpusFormat  : public juce::AudioFormat
{
public:
    /*  The extension list is space separated: AudioFormat's own constructor hands it to
        StringArray::fromTokens (extensions, false), which tokenises on whitespace -- the way
        WavAudioFormat declares ".wav .bwf". A comma here would become one unusable token. */
    OggOpusFormat() : AudioFormat ("Opus (Ogg)", ".ogg .oga") {}

    juce::AudioFormatReader* createReaderFor (juce::InputStream* sourceStream,
                                             bool deleteStreamIfOpeningFails) override
    {
        juce::OpusAudioFormat opus;
        return opus.createReaderFor (sourceStream, deleteStreamIfOpeningFails);
    }

    /** Nothing writes through this wrapper: the program's own 保存 uses wav, flac and m4a, and an
        Opus encoder is not a thing anybody has asked for. */
    std::unique_ptr<juce::AudioFormatWriter> createWriterFor (std::unique_ptr<juce::OutputStream>&,
                                                             const juce::AudioFormatWriterOptions&) override
    {
        return {};
    }

    juce::Array<int> getPossibleSampleRates() override  { return { 8000, 12000, 16000, 24000, 48000 }; }
    juce::Array<int> getPossibleBitDepths() override    { return { 32 }; }
    bool canDoStereo() override     { return true; }
    bool canDoMono() override       { return true; }
    bool isCompressed() override    { return true; }
};

/** Both fallback decoders write the same cached PCM file, so whichever manages a file only has to
    be asked once, and asking again is free. */
juce::File cachedDecodeTarget (const juce::File& file)
{
    return juce::File::getSpecialLocation (juce::File::tempDirectory)
             .getChildFile (file.getFileNameWithoutExtension()
                            + "-" + juce::String (file.getFullPathName().hashCode()) + ".wav");
}

bool decodeCacheIsFresh (const juce::File& cached, const juce::File& source)
{
    return cached.existsAsFile() && cached.getLastModificationTime() >= source.getLastModificationTime();
}

juce::File findFFmpeg()
{
    juce::StringArray folders;
    folders.addTokens (juce::SystemStats::getEnvironmentVariable ("PATH", {}), ";", "\"");
    folders.add (juce::File::getSpecialLocation (juce::File::currentExecutableFile)
                   .getParentDirectory().getFullPathName());

    for (auto& folder : folders)
    {
        auto candidate = juce::File (folder.trim()).getChildFile ("ffmpeg.exe");

        if (candidate.existsAsFile())
            return candidate;
    }

    return {};
}

juce::File decodeWithFFmpeg (const juce::File& file, juce::String& error, const std::atomic<bool>& cancel)
{
    auto ffmpeg = findFFmpeg();

    if (! ffmpeg.existsAsFile())
    {
        error = "这种格式需要 ffmpeg.exe 来解码，但在 PATH 里找不到它。\n"_u8
              + "装上 FFmpeg 再打开，或先把它转成 wav / flac。"_u8;
        return {};
    }

    auto out = cachedDecodeTarget (file);

    if (decodeCacheIsFresh (out, file))
        return out;

    juce::ChildProcess decoder;

    if (! decoder.start ("\"" + ffmpeg.getFullPathName()
                         + "\" -hide_banner -loglevel error -y -i \"" + file.getFullPathName()
                         + "\" -vn -c:a pcm_f32le -f wav \"" + out.getFullPathName() + '"'))
    {
        error = "无法启动 ffmpeg.exe。"_u8;
        return {};
    }

    juce::MemoryOutputStream collected;
    const auto deadline = juce::Time::getMillisecondCounter() + 120000;

    for (;;)
    {
        char buffer[512];

        // ffmpeg's diagnostics go to a pipe we asked to read, so it has to be drained while the
        // decode runs: a full pipe buffer would stall ffmpeg and the wait with it.
        if (auto num = decoder.readProcessOutput (buffer, sizeof (buffer)))
            collected.write (buffer, static_cast<size_t> (num));

        if (cancel.load() || ! decoder.isRunning() || juce::Time::getMillisecondCounter() > deadline)
            break;

        decoder.waitForProcessToFinish (50);
    }

    if (decoder.isRunning() || ! out.existsAsFile())
    {
        decoder.kill();
        error = "ffmpeg 解码失败：\n"_u8 + (collected.getDataSize() == 0
                                              ? "ffmpeg 没有产生任何输出。"_u8
                                              : collected.toUTF8());
        return {};
    }

    return out;
}

#if JUCE_ANDROID
juce::String androidMediaFormatString (AMediaFormat* format, const char* key)
{
    const char* value = nullptr;

    if (format != nullptr && AMediaFormat_getString (format, key, &value) && value != nullptr)
        return juce::String::fromUTF8 (value);

    return {};
}

int32_t androidMediaFormatInt (AMediaFormat* format, const char* key, int32_t fallback)
{
    int32_t value = 0;

    if (format != nullptr && AMediaFormat_getInt32 (format, key, &value))
        return value;

    return fallback;
}

/*  Android ships the AAC decoder in every device, so MediaCodec (NDK libmediandk) decodes
    m4a/aac/mp4 into the same cached float wav the other fallback decoders write. Audio comes out
    as interleaved 16-bit PCM unless the codec chooses float; both are turned into floats here. */
juce::File decodeWithAndroidMediaCodec (const juce::File& file, juce::String& error,
                                        const std::atomic<bool>& cancel)
{
    auto out = cachedDecodeTarget (file);

    if (decodeCacheIsFresh (out, file))
        return out;

    struct ExtractorHolder
    {
        AMediaExtractor* extractor = AMediaExtractor_new();
        ~ExtractorHolder()
        {
            if (extractor != nullptr)
                AMediaExtractor_delete (extractor);
        }
    } extractor;

    if (extractor.extractor == nullptr)
    {
        error = "系统的媒体提取器启动不了。"_u8;
        return {};
    }

    const auto fd = ::open (file.getFullPathName().toRawUTF8(), O_RDONLY);

    if (fd < 0)
    {
        error = "打不开要解码的文件。"_u8;
        return {};
    }

    /*  The extractor takes ownership of the descriptor, and a bare path is not a valid URI for
        AMediaExtractor_setDataSource on Android. */
    if (const auto status = AMediaExtractor_setDataSourceFd (extractor.extractor, fd, 0,
                                                             static_cast<off64_t> (file.getSize()));
        status != AMEDIA_OK)
    {
        error = "系统媒体提取器打不开这个文件（"_u8 + juce::String (static_cast<int> (status)) + "）。"_u8;
        return {};
    }

    juce::String mime;
    int32_t sampleRate = 0, numChannels = 0;
    AMediaFormat* inputFormat = nullptr;

    for (size_t track = 0; track < AMediaExtractor_getTrackCount (extractor.extractor); ++track)
    {
        auto* format = AMediaExtractor_getTrackFormat (extractor.extractor, track);

        if (format == nullptr)
            continue;

        const auto trackMime = androidMediaFormatString (format, AMEDIAFORMAT_KEY_MIME);

        if (trackMime.startsWith ("audio/"))
        {
            mime = trackMime;
            sampleRate = androidMediaFormatInt (format, AMEDIAFORMAT_KEY_SAMPLE_RATE, 0);
            numChannels = androidMediaFormatInt (format, AMEDIAFORMAT_KEY_CHANNEL_COUNT, 0);
            AMediaExtractor_selectTrack (extractor.extractor, track);
            inputFormat = format;
            break;
        }

        AMediaFormat_delete (format);
    }

    if (inputFormat == nullptr)
    {
        error = "这个文件里没有音频轨。"_u8;
        return {};
    }

    struct CodecHolder
    {
        AMediaCodec* codec = nullptr;
        bool started = false;
        ~CodecHolder()
        {
            if (codec != nullptr)
            {
                if (started)
                    AMediaCodec_stop (codec);

                AMediaCodec_delete (codec);
            }
        }
    } decoder;

    decoder.codec = AMediaCodec_createDecoderByType (mime.toRawUTF8());

    if (decoder.codec == nullptr)
    {
        AMediaFormat_delete (inputFormat);
        error = "系统里没有 " + mime + " 的解码器。"_u8;
        return {};
    }

    const auto configureStatus = AMediaCodec_configure (decoder.codec, inputFormat, nullptr, nullptr, 0);
    AMediaFormat_delete (inputFormat);

    if (configureStatus != AMEDIA_OK)
    {
        error = "系统解码器不接受这个文件的参数（"_u8 + juce::String (static_cast<int> (configureStatus)) + "）。"_u8;
        return {};
    }

    if (const auto startStatus = AMediaCodec_start (decoder.codec); startStatus != AMEDIA_OK)
    {
        error = "系统解码器启动不了（"_u8 + juce::String (static_cast<int> (startStatus)) + "）。"_u8;
        return {};
    }

    decoder.started = true;

    if (out.existsAsFile() && ! out.deleteFile())
    {
        error = "写不出临时文件：\n"_u8 + out.getFullPathName();
        return {};
    }

    std::unique_ptr<juce::OutputStream> stream (out.createOutputStream());

    if (stream == nullptr)
    {
        error = "写不出临时文件：\n"_u8 + out.getFullPathName();
        return {};
    }

    std::unique_ptr<juce::AudioFormatWriter> writer;
    int32_t pcmEncoding = 2;   // AudioFormat.ENCODING_PCM_16BIT

    auto ensureWriter = [&]() -> bool
    {
        if (writer != nullptr)
            return true;

        if (sampleRate <= 0 || numChannels <= 0)
            return false;

        const auto options = juce::AudioFormatWriterOptions()
                                .withSampleRate (static_cast<double> (sampleRate))
                                .withNumChannels (numChannels)
                                .withBitsPerSample (32)
                                .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint);

        juce::WavAudioFormat wav;
        writer = wav.createWriterFor (stream, options);

        if (writer == nullptr)
            error = "写不出这个临时 wav 的头。"_u8;

        return writer != nullptr;
    };

    juce::AudioBuffer<float> block;
    int64 framesWritten = 0;
    bool inputEOS = false, outputEOS = false;
    int idleCount = 0;

    while (! outputEOS)
    {
        if (cancel.load() || error.isNotEmpty())
            break;

        bool progressed = false;

        if (! inputEOS)
        {
            const auto inputIndex = AMediaCodec_dequeueInputBuffer (decoder.codec, 0);

            if (inputIndex >= 0)
            {
                size_t inSize = 0;
                auto* inBuf = AMediaCodec_getInputBuffer (decoder.codec, static_cast<size_t> (inputIndex), &inSize);

                if (inBuf == nullptr)
                    break;

                const auto sampleSize = AMediaExtractor_readSampleData (extractor.extractor, inBuf, inSize);

                if (sampleSize < 0)
                {
                    AMediaCodec_queueInputBuffer (decoder.codec, inputIndex, 0, 0, 0,
                                                  AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM);
                    inputEOS = true;
                }
                else
                {
                    const auto timestamp = AMediaExtractor_getSampleTime (extractor.extractor);
                    AMediaCodec_queueInputBuffer (decoder.codec, inputIndex, 0,
                                                  static_cast<size_t> (sampleSize),
                                                  timestamp >= 0 ? timestamp : 0, 0);
                    AMediaExtractor_advance (extractor.extractor);
                }

                progressed = true;
            }
        }

        AMediaCodecBufferInfo info {};
        const auto outputIndex = AMediaCodec_dequeueOutputBuffer (decoder.codec, &info, progressed ? 0 : 10000);

        if (outputIndex == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED)
        {
            if (auto* outputFormat = AMediaCodec_getOutputFormat (decoder.codec))
            {
                sampleRate = androidMediaFormatInt (outputFormat, AMEDIAFORMAT_KEY_SAMPLE_RATE, sampleRate);
                numChannels = androidMediaFormatInt (outputFormat, AMEDIAFORMAT_KEY_CHANNEL_COUNT, numChannels);
                pcmEncoding = androidMediaFormatInt (outputFormat, "pcm-encoding", pcmEncoding);
                AMediaFormat_delete (outputFormat);
            }

            if (! ensureWriter())
            {
                if (error.isEmpty())
                    error = "系统解码器没有给出采样率和声道数。"_u8;

                break;
            }

            idleCount = 0;
        }
        else if (outputIndex >= 0)
        {
            idleCount = 0;

            if (! ensureWriter())
            {
                if (error.isEmpty())
                    error = "系统解码器没有给出采样率和声道数。"_u8;

                AMediaCodec_releaseOutputBuffer (decoder.codec, static_cast<size_t> (outputIndex), false);
                break;
            }

            if (info.size > 0)
            {
                size_t outSize = 0;
                auto* outBuf = AMediaCodec_getOutputBuffer (decoder.codec, static_cast<size_t> (outputIndex), &outSize);

                if (outBuf == nullptr)
                {
                    error = "拿不到解码出来的音频缓冲。"_u8;
                    AMediaCodec_releaseOutputBuffer (decoder.codec, static_cast<size_t> (outputIndex), false);
                    break;
                }

                const auto bytesPerSample = pcmEncoding == 4 ? 4 : (pcmEncoding == 3 ? 1 : 2);
                const auto frames = static_cast<int> (info.size / (bytesPerSample * static_cast<size_t> (numChannels)));

                if (frames > 0)
                {
                    block.setSize (numChannels, frames, false, false, true);

                    for (int i = 0; i < frames; ++i)
                    {
                        for (int ch = 0; ch < numChannels; ++ch)
                        {
                            const auto sampleIndex = static_cast<size_t> (i * numChannels + ch);
                            float value = 0.0f;

                            if (pcmEncoding == 4)
                                value = reinterpret_cast<const float*> (outBuf)[sampleIndex];
                            else if (pcmEncoding == 3)
                                value = (static_cast<int> (outBuf[sampleIndex]) - 128) / 128.0f;
                            else
                                value = static_cast<float> (static_cast<int16_t> (outBuf[sampleIndex * 2]
                                                                                   | (outBuf[sampleIndex * 2 + 1] << 8)))
                                          / 32768.0f;

                            block.getWritePointer (ch)[i] = value;
                        }
                    }

                    if (! writer->writeFromFloatArrays (block.getArrayOfReadPointers(), numChannels, frames))
                    {
                        error = "写临时 wav 的时候失败了。"_u8;
                        AMediaCodec_releaseOutputBuffer (decoder.codec, static_cast<size_t> (outputIndex), false);
                        break;
                    }

                    framesWritten += frames;
                }
            }

            AMediaCodec_releaseOutputBuffer (decoder.codec, static_cast<size_t> (outputIndex), false);

            if ((info.flags & AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM) != 0)
                outputEOS = true;
        }
        else if (outputIndex == AMEDIACODEC_INFO_TRY_AGAIN_LATER)
        {
            if (++idleCount > 2000)
            {
                error = "系统解码器等不到输出，超时了。"_u8;
                break;
            }
        }
    }

    writer.reset();   // flushes the sample counts into the header and closes the stream

    if (error.isNotEmpty() || cancel.load() || framesWritten == 0 || ! out.existsAsFile())
    {
        if (error.isEmpty() && ! cancel.load())
            error = "这个文件里没有解出任何音频。"_u8;

        out.deleteFile();
        return {};
    }

    return out;
}
#else
juce::File decodeWithAndroidMediaCodec (const juce::File&, juce::String&, const std::atomic<bool>&)
{
    return {};
}
#endif

#if JUCE_WINDOWS
/** Releases whatever Media Foundation handed back, so the decode below needs no Release calls. */
template <class Interface>
class ComPtr
{
public:
    ComPtr() = default;
    ComPtr (const ComPtr&) = delete;
    ComPtr& operator= (const ComPtr&) = delete;
    ~ComPtr()  { release(); }

    Interface* get() const          { return object; }
    Interface* operator->() const   { return object; }
    operator Interface*() const     { return object; }

    /** Releases the current interface and hands back the address a factory call should write. */
    Interface** resetAndGetAddress()
    {
        release();
        return &object;
    }

private:
    void release()
    {
        if (object != nullptr)
            object->Release();

        object = nullptr;
    }

    Interface* object = nullptr;
};

/** Both CoInitializeEx and MFStartup are reference counted, so a decode that arrives while some
    other part of the app already holds them simply joins in. */
struct MediaFoundationScope
{
    MediaFoundationScope()
    {
        comInitialised = SUCCEEDED (::CoInitializeEx (nullptr, COINIT_MULTITHREADED));
        mfStarted      = SUCCEEDED (::MFStartup (MF_VERSION, MFSTARTUP_LITE));
    }

    ~MediaFoundationScope()
    {
        if (mfStarted)
            ::MFShutdown();

        if (comInitialised)
            ::CoUninitialize();
    }

    bool comInitialised = false, mfStarted = false;
};

juce::String hresultText (HRESULT hr)
{
    return "0x" + juce::String::toHexString (static_cast<unsigned> (hr)).paddedLeft ('0', 8);
}

/*  Windows ships the AAC and WMA decoders every Media Player install needs, so m4a, aac, wma and
    mp4 cost nothing to support. The whole file is decoded once into the same cached float wav the
    ffmpeg path uses, which keeps playback, scrubbing and the spectrogram pass on the one
    sample-accurate reader they already rely on. */
juce::File decodeWithMediaFoundation (const juce::File& file, juce::String& error,
                                      const std::atomic<bool>& cancel)
{
    auto out = cachedDecodeTarget (file);

    if (decodeCacheIsFresh (out, file))
        return out;

    MediaFoundationScope com;
    ComPtr<IMFSourceReader> reader;

    if (const auto hr = MFCreateSourceReaderFromURL (file.getFullPathName().toWideCharPointer(),
                                                     nullptr, reader.resetAndGetAddress());
        FAILED (hr))
    {
        error = "Media Foundation 打不开这个文件（"_u8 + hresultText (hr) + "）。"_u8;
        return {};
    }

    reader->SetStreamSelection (MF_SOURCE_READER_ALL_STREAMS, false);
    reader->SetStreamSelection (MF_SOURCE_READER_FIRST_AUDIO_STREAM, true);

    ComPtr<IMFMediaType> wanted, decoded;

    if (FAILED (MFCreateMediaType (wanted.resetAndGetAddress())))
    {
        error = "Media Foundation 没能启动。"_u8;
        return {};
    }

    wanted->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    wanted->SetGUID (MF_MT_SUBTYPE, MFAudioFormat_Float);

    if (const auto hr = reader->SetCurrentMediaType (MF_SOURCE_READER_FIRST_AUDIO_STREAM,
                                                     nullptr, wanted);
        FAILED (hr))
    {
        error = "Media Foundation 解不了这个文件的音频（"_u8 + hresultText (hr) + "）。"_u8;
        return {};
    }

    reader->GetCurrentMediaType (MF_SOURCE_READER_FIRST_AUDIO_STREAM,
                                 decoded.resetAndGetAddress());

    const auto rate        = static_cast<double> (MFGetAttributeUINT32 (decoded, MF_MT_AUDIO_SAMPLES_PER_SECOND, 0));
    const auto numChannels = static_cast<int> (MFGetAttributeUINT32 (decoded, MF_MT_AUDIO_NUM_CHANNELS, 0));

    if (rate <= 0.0 || numChannels <= 0)
    {
        error = "Media Foundation 没有报出这个文件的采样率和声道数。"_u8;
        return {};
    }

    /*  The same append-instead-of-truncate that writeMonoRecording has to work around: a temp file
        left over from an earlier decode would otherwise have the new audio hung behind the old. */
    if (out.existsAsFile() && ! out.deleteFile())
    {
        error = "写不出临时文件：\n"_u8 + out.getFullPathName();
        return {};
    }

    std::unique_ptr<juce::OutputStream> stream (out.createOutputStream());

    if (stream == nullptr)
    {
        error = "写不出临时文件：\n"_u8 + out.getFullPathName();
        return {};
    }

    const auto options = juce::AudioFormatWriterOptions()
                            .withSampleRate (rate)
                            .withNumChannels (numChannels)
                            .withBitsPerSample (32)
                            .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint);

    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (stream, options));

    if (writer == nullptr)
    {
        error = "写不出这个临时 wav 的头。"_u8;
        return {};
    }

    juce::AudioBuffer<float> block (numChannels, 1024);
    auto channels = block.getArrayOfWritePointers();

    auto writeFrames = [&] (const float* source, int numFrames)
    {
        while (numFrames > 0)
        {
            const auto n = jmin (numFrames, block.getNumSamples());

            for (int ch = 0; ch < numChannels; ++ch)
                for (int i = 0; i < n; ++i)
                    channels[ch][i] = source[i * numChannels + ch];

            if (! writer->writeFromFloatArrays (channels, numChannels, n))
                return false;

            source += static_cast<size_t> (n) * static_cast<size_t> (numChannels);
            numFrames -= n;
        }

        return true;
    };

    for (;;)
    {
        if (cancel.load())
            break;

        ComPtr<IMFSample> sample;
        DWORD streamIndex = 0, flags = 0;
        LONGLONG timestamp = 0;

        const auto hr = reader->ReadSample (MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0,
                                            &streamIndex, &flags, &timestamp,
                                            sample.resetAndGetAddress());

        if (FAILED (hr) || (flags & MF_SOURCE_READERF_ERROR) != 0)
        {
            error = "Media Foundation 解码到一半失败（"_u8 + hresultText (hr) + "）。"_u8;
            break;
        }

        if (sample.get() != nullptr)
        {
            ComPtr<IMFMediaBuffer> buffer;

            if (FAILED (sample->ConvertToContiguousBuffer (buffer.resetAndGetAddress())))
            {
                error = "Media Foundation 交出来的音频块不是连续缓冲。"_u8;
                break;
            }

            BYTE* data = nullptr;
            DWORD size = 0;

            if (FAILED (buffer->Lock (&data, nullptr, &size)))
            {
                error = "Media Foundation 锁不住解码出来的音频缓冲。"_u8;
                break;
            }

            const auto frames = static_cast<int> (size
                                                  / (sizeof (float) * static_cast<size_t> (numChannels)));
            const auto written = writeFrames (reinterpret_cast<const float*> (data), frames);
            buffer->Unlock();

            if (! written)
            {
                error = "写临时 wav 的时候失败了。"_u8;
                break;
            }
        }

        if ((flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0)
            break;
    }

    writer.reset();   // flushes the sample counts into the header and closes the stream

    if (error.isNotEmpty() || cancel.load() || ! out.existsAsFile())
    {
        out.deleteFile();
        return {};
    }

    return out;
}
#else
juce::File decodeWithMediaFoundation (const juce::File&, juce::String&, const std::atomic<bool>&)
{
    return {};
}
#endif

#if JUCE_WINDOWS
constexpr UINT32 aacBitrateBytesPerSecond = 16000;   // 128 kbit: far more than a voice needs

/*  Windows ships an AAC encoder of its own -- the one ffmpeg's aac_mf reaches for -- and the sink
    writer finds it without being pointed at it, so a recording saves with nothing to install.
    AAC travels inside an MP4 container, which is why the extension asked for is m4a. The encoder is
    handed interleaved floats, which is also what a 立体声 take has to be turned into on the way. */
juce::String encodeWithMediaFoundation (const float* const* channelData, int numChannels,
                                        int numFrames, double sampleRate, const juce::File& dest)
{
    MediaFoundationScope com;

    if (! com.mfStarted)
        return "Media Foundation 没能启动，写不了 AAC。"_u8;

    ComPtr<IMFSinkWriter> sink;

    if (const auto hr = MFCreateSinkWriterFromURL (dest.getFullPathName().toWideCharPointer(),
                                                   nullptr, nullptr, sink.resetAndGetAddress());
        FAILED (hr))
        return "Media Foundation 写不出这个文件（"_u8 + hresultText (hr) + "）。"_u8;

    ComPtr<IMFMediaType> output, input;

    if (FAILED (MFCreateMediaType (output.resetAndGetAddress()))
         || FAILED (MFCreateMediaType (input.resetAndGetAddress())))
        return "Media Foundation 没能建出音频格式。"_u8;

    output->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    output->SetGUID (MF_MT_SUBTYPE, MFAudioFormat_AAC);
    output->SetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, static_cast<UINT32> (numChannels));
    output->SetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, static_cast<UINT32> (sampleRate));
    /*  0x29, which is what the encoder's own registered output types carry -- asked for through
        GetOutputAvailableType. The 0x28 that circulates in samples is refused outright: the sink
        writer answers MF_E_INVALIDMEDIATYPE for every input spelling, and nothing else about the
        type changes the answer. Adding the other attributes the registration lists (bitrate, payload
        type, sample-independent, fixed-size) makes it refuse again, so this list stays exactly as
        measured. */
    output->SetUINT32 (MF_MT_AAC_AUDIO_PROFILE_LEVEL_INDICATION, 0x29);
    output->SetUINT32 (MF_MT_AUDIO_AVG_BYTES_PER_SECOND, aacBitrateBytesPerSecond);

    DWORD streamIndex = 0;

    if (const auto hr = sink->AddStream (output, &streamIndex); FAILED (hr))
        return "这个系统上没有可用的 AAC 编码器（"_u8 + hresultText (hr) + "）。"_u8;

    const auto blockBytes = static_cast<UINT32> (sizeof (float) * numChannels);

    input->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    input->SetGUID (MF_MT_SUBTYPE, MFAudioFormat_Float);
    input->SetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, static_cast<UINT32> (numChannels));
    input->SetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, static_cast<UINT32> (sampleRate));
    input->SetUINT32 (MF_MT_AUDIO_BITS_PER_SAMPLE, 32);
    input->SetUINT32 (MF_MT_AUDIO_BLOCK_ALIGNMENT, blockBytes);
    input->SetUINT32 (MF_MT_SAMPLE_SIZE, blockBytes);
    input->SetUINT32 (MF_MT_AUDIO_AVG_BYTES_PER_SECOND,
                      static_cast<UINT32> (sampleRate) * blockBytes);
    input->SetUINT32 (MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE);
    input->SetUINT32 (MF_MT_AUDIO_CHANNEL_MASK, numChannels == 2 ? 0x3u : 0x4u);

    if (const auto hr = sink->SetInputMediaType (streamIndex, input, nullptr); FAILED (hr))
        return "AAC 编码器不肯收这份音频（"_u8 + hresultText (hr) + "）。"_u8;

    if (FAILED (sink->BeginWriting()))
        return "AAC 编码器没能开始写入。"_u8;

    constexpr int blockSamples = 4096;
    LONGLONG sampleTime = 0;
    std::vector<float> interleaved (static_cast<size_t> (blockSamples) * static_cast<size_t> (numChannels));

    for (int offset = 0; offset < numFrames; offset += blockSamples)
    {
        const auto n = jmin (blockSamples, numFrames - offset);
        const auto bytes = static_cast<ULONG> (blockBytes * static_cast<UINT32> (n));
        const auto duration = static_cast<LONGLONG> (10000000.0 * n / sampleRate);   // 100 ns units

        for (int i = 0; i < n; ++i)
            for (int c = 0; c < numChannels; ++c)
                interleaved[static_cast<size_t> (i * numChannels + c)]
                    = channelData[c][static_cast<size_t> (offset + i)];

        ComPtr<IMFMediaBuffer> buffer;
        ComPtr<IMFSample> sample;

        if (FAILED (MFCreateMemoryBuffer (bytes, buffer.resetAndGetAddress()))
             || FAILED (MFCreateSample (sample.resetAndGetAddress())))
            return "AAC 编码的缓冲建不出来。"_u8;

        BYTE* data = nullptr;
        DWORD maxSize = 0, size = 0;

        if (FAILED (buffer->Lock (&data, &maxSize, &size)))
            return "AAC 编码的缓冲锁不住。"_u8;

        std::memcpy (data, interleaved.data(), static_cast<size_t> (bytes));
        buffer->Unlock();

        if (FAILED (buffer->SetCurrentLength (bytes))
             || FAILED (sample->AddBuffer (buffer))
             || FAILED (sample->SetSampleTime (sampleTime))
             || FAILED (sample->SetSampleDuration (duration))
             || FAILED (sink->WriteSample (streamIndex, sample)))
            return "AAC 编码到一半失败了。"_u8;

        sampleTime += duration;
    }

    if (const auto hr = sink->Finalize(); FAILED (hr))
        return "AAC 收尾失败（"_u8 + hresultText (hr) + "）。"_u8;

    return {};
}
#else
juce::String encodeWithMediaFoundation (const float* const*, int, int, double, const juce::File&)
{
    return "这个平台没有 AAC 编码器。"_u8;
}
#endif

#if JUCE_ANDROID
/*  Android ships an AAC encoder in every device and an MP4 muxer in the NDK, so M4A saving
    costs nothing extra: MediaCodec turns the take into AAC-LC and AMediaMuxer wraps it. */
juce::String encodeWithAndroidMediaCodec (const float* const* channelData, int numChannels,
                                          int numFrames, double sampleRate, const juce::File& dest)
{
    if (numChannels <= 0 || numChannels > 2 || numFrames <= 0 || sampleRate <= 0.0)
        return "这段录音没法写成 M4A。"_u8;

    const auto fd = ::open (dest.getFullPathName().toRawUTF8(), O_RDWR | O_CREAT | O_TRUNC, 0600);

    if (fd < 0)
        return "写不出这个文件：\n"_u8 + dest.getFullPathName();

    AMediaCodec* encoder = nullptr;
    bool encoderStarted = false;
    AMediaMuxer* muxer = nullptr;
    bool muxerStarted = false;

    auto cleanup = [&]
    {
        if (encoder != nullptr)
        {
            if (encoderStarted)
                AMediaCodec_stop (encoder);

            AMediaCodec_delete (encoder);
            encoder = nullptr;
        }

        if (muxer != nullptr)
        {
            if (muxerStarted)
                AMediaMuxer_stop (muxer);

            AMediaMuxer_delete (muxer);
            muxer = nullptr;
        }

        if (fd >= 0)
            ::close (fd);
    };

    auto fail = [&] (const juce::String& message) -> juce::String
    {
        cleanup();
        dest.deleteFile();
        return message;
    };

    muxer = AMediaMuxer_new (fd, AMEDIAMUXER_OUTPUT_FORMAT_MPEG_4);

    if (muxer == nullptr)
        return fail ("系统封装器启动不了，写不出 M4A。"_u8);

    encoder = AMediaCodec_createEncoderByType ("audio/mp4a-latm");

    if (encoder == nullptr)
        return fail ("这个设备没有 AAC 编码器，写不了 M4A。"_u8);

    auto* format = AMediaFormat_new();
    AMediaFormat_setString (format, AMEDIAFORMAT_KEY_MIME, "audio/mp4a-latm");
    AMediaFormat_setInt32 (format, AMEDIAFORMAT_KEY_AAC_PROFILE, 2);   // AACObjectLC
    AMediaFormat_setInt32 (format, AMEDIAFORMAT_KEY_SAMPLE_RATE, juce::roundToInt (sampleRate));
    AMediaFormat_setInt32 (format, AMEDIAFORMAT_KEY_CHANNEL_COUNT, numChannels);
    AMediaFormat_setInt32 (format, AMEDIAFORMAT_KEY_BIT_RATE, numChannels > 1 ? 160000 : 96000);
    AMediaFormat_setInt32 (format, AMEDIAFORMAT_KEY_MAX_INPUT_SIZE, 16384);

    const auto configStatus = AMediaCodec_configure (encoder, format, nullptr, nullptr,
                                                     AMEDIACODEC_CONFIGURE_FLAG_ENCODE);
    AMediaFormat_delete (format);

    if (configStatus != AMEDIA_OK)
        return fail ("AAC 编码器不接受这些参数（"_u8 + juce::String (static_cast<int> (configStatus)) + "）。"_u8);

    if (const auto startStatus = AMediaCodec_start (encoder); startStatus != AMEDIA_OK)
        return fail ("AAC 编码器启动不了（"_u8 + juce::String (static_cast<int> (startStatus)) + "）。"_u8);

    encoderStarted = true;

    const auto bytesPerFrame = static_cast<size_t> (numChannels) * sizeof (int16_t);
    int64 framesFed = 0;
    bool eosQueued = false, outputDone = false;
    ssize_t trackIndex = -1;
    int idle = 0;
    juce::String error;

    while (! outputDone && error.isEmpty())
    {
        bool moved = false;

        if (! eosQueued)
        {
            const auto inIndex = AMediaCodec_dequeueInputBuffer (encoder, 0);

            if (inIndex >= 0)
            {
                size_t inSize = 0;
                auto* inBuf = AMediaCodec_getInputBuffer (encoder, static_cast<size_t> (inIndex), &inSize);

                if (inBuf == nullptr)
                {
                    error = "拿不到 AAC 编码器的输入缓冲。"_u8;
                    break;
                }

                const auto maxFrames = static_cast<int> (inSize / bytesPerFrame);
                const auto left = static_cast<int> (jmin (static_cast<int64> (numFrames) - framesFed,
                                                          static_cast<int64> (numFrames)));
                const auto frames = left > 0 && maxFrames > 0 ? juce::jmin (maxFrames, left) : 0;

                if (frames > 0)
                {
                    auto* out = reinterpret_cast<int16_t*> (inBuf);

                    for (int i = 0; i < frames; ++i)
                    {
                        for (int c = 0; c < numChannels; ++c)
                        {
                            const auto sample = juce::jlimit (-1.0f, 1.0f, channelData[c][framesFed + i]);
                            out[static_cast<size_t> (i) * static_cast<size_t> (numChannels)
                                + static_cast<size_t> (c)]
                                = static_cast<int16_t> (sample * 32767.0f);
                        }
                    }

                    const auto pts = static_cast<int64> (std::llround (static_cast<double> (framesFed) * 1000000.0 / sampleRate));
                    AMediaCodec_queueInputBuffer (encoder, static_cast<size_t> (inIndex), 0,
                                                  static_cast<size_t> (frames) * bytesPerFrame,
                                                  pts, 0);
                    framesFed += frames;
                }
                else
                {
                    const auto pts = static_cast<int64> (std::llround (static_cast<double> (framesFed) * 1000000.0 / sampleRate));
                    AMediaCodec_queueInputBuffer (encoder, static_cast<size_t> (inIndex), 0, 0, pts,
                                                  AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM);
                    eosQueued = true;
                }

                moved = true;
            }
        }

        AMediaCodecBufferInfo info {};
        const auto outIndex = AMediaCodec_dequeueOutputBuffer (encoder, &info, moved ? 0 : 10000);

        if (outIndex == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED)
        {
            if (trackIndex < 0)
            {
                if (auto* outFormat = AMediaCodec_getOutputFormat (encoder))
                {
                    trackIndex = AMediaMuxer_addTrack (muxer, outFormat);
                    AMediaFormat_delete (outFormat);
                }

                if (trackIndex < 0 || AMediaMuxer_start (muxer) != AMEDIA_OK)
                {
                    error = "M4A 封装器启动不了。"_u8;
                    break;
                }

                muxerStarted = true;
            }
        }
        else if (outIndex >= 0)
        {
            idle = 0;

            if (info.size > 0 && (info.flags & AMEDIACODEC_BUFFER_FLAG_CODEC_CONFIG) == 0)
            {
                if (! muxerStarted || trackIndex < 0)
                {
                    error = "AAC 编码器还没给出轨道就开始出数据了。"_u8;
                    AMediaCodec_releaseOutputBuffer (encoder, static_cast<size_t> (outIndex), false);
                    break;
                }

                size_t outSize = 0;
                auto* outBuf = AMediaCodec_getOutputBuffer (encoder, static_cast<size_t> (outIndex), &outSize);

                if (outBuf == nullptr
                    || AMediaMuxer_writeSampleData (muxer, static_cast<size_t> (trackIndex),
                                                    outBuf + info.offset, &info) != AMEDIA_OK)
                {
                    error = "写 M4A 容器的时候失败了。"_u8;
                    AMediaCodec_releaseOutputBuffer (encoder, static_cast<size_t> (outIndex), false);
                    break;
                }
            }

            AMediaCodec_releaseOutputBuffer (encoder, static_cast<size_t> (outIndex), false);

            if ((info.flags & AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM) != 0)
                outputDone = true;
        }
        else if (outIndex == AMEDIACODEC_INFO_TRY_AGAIN_LATER)
        {
            if (++idle > 4000)
            {
                error = "AAC 编码器等不到输出，超时了。"_u8;
                break;
            }
        }
    }

    cleanup();

    if (error.isNotEmpty() || ! dest.existsAsFile() || dest.getSize() == 0)
    {
        dest.deleteFile();
        return error.isNotEmpty() ? error : "AAC 编码没有写出任何数据。"_u8;
    }

    return {};
}
#endif

/*  What goes to disk is what the document holds, in as many channels as it was made with. The
    lossless containers get 24 bits, because a recording that has to survive being looked at
    again on a spectrogram cannot stop at the -96 dB a 16-bit file bottoms out at. */
juce::String writeRecording (const float* const* channelData, int numChannels, int numFrames,
                             double sampleRate, const juce::File& dest,
                             juce::AudioFormatManager& formats)
{
    const auto extension = dest.getFileExtension().toLowerCase();

    if (extension == ".aac")
        return "AAC 只写进 MP4 容器，请把扩展名改成 .m4a。"_u8;

    if (extension == ".m4a")
    {
       #if JUCE_ANDROID
        return encodeWithAndroidMediaCodec (channelData, numChannels, numFrames, sampleRate, dest);
       #else
        return encodeWithMediaFoundation (channelData, numChannels, numFrames, sampleRate, dest);
       #endif
    }

    auto* format = formats.findFormatForFileExtension (extension.substring (1));

    if (format == nullptr)
        return "这个扩展名没有编码器："_u8 + dest.getFileExtension();

    /*  JUCE 9's FileOutputStream opens with OPEN_ALWAYS and seeks to the end -- it appends to
        whatever is already there, and the flag that used to ask for a truncate is gone. Left alone,
        a second save hangs its audio behind the first and a reader still sees the first, so the old
        file goes before the writer is handed a stream. A file another program is holding open cannot
        be cleared, and saying so beats writing a file that is two recordings in a row. */
    if (dest.existsAsFile() && ! dest.deleteFile())
        return "写不出这个文件：\n"_u8 + dest.getFullPathName();

    std::unique_ptr<juce::OutputStream> stream (dest.createOutputStream());

    if (stream == nullptr)
        return "写不出这个文件：\n"_u8 + dest.getFullPathName();

    const auto options = juce::AudioFormatWriterOptions()
                            .withSampleRate (sampleRate)
                            .withNumChannels (numChannels)
                            .withBitsPerSample (24)
                            .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::integral);

    std::unique_ptr<juce::AudioFormatWriter> writer (format->createWriterFor (stream, options));

    if (writer == nullptr)
        return format->getFormatName() + " 写不出这个文件。"_u8;

    juce::AudioBuffer<float> block (numChannels, 4096);

    for (int offset = 0; offset < numFrames; offset += block.getNumSamples())
    {
        const auto n = jmin (block.getNumSamples(), numFrames - offset);

        for (int c = 0; c < numChannels; ++c)
            std::memcpy (block.getWritePointer (c), channelData[c] + offset,
                         sizeof (float) * static_cast<size_t> (n));

        if (! writer->writeFromFloatArrays (block.getArrayOfReadPointers(), numChannels, n))
            return "写到一半失败了：\n"_u8 + dest.getFullPathName();
    }

    writer.reset();   // the sample counts go into the header here

    return {};
}

/*  JUCE's FLAC reader loses track of its reservoir on a random-access read: the first attempt at a
    position often decodes nothing and hands back the zero-filled buffer while still reporting
    success, and the very next attempt at the same position returns the real samples. Seek
    positions come from wherever the playhead happens to be, so a scrub landing on a failed attempt
    would paint an empty spectrum. Retrying until the block is audible costs one extra decode in
    the common case and is invisible otherwise. */
bool readAudibleWindow (juce::AudioFormatReader& reader, juce::AudioBuffer<float>& dest,
                        int startInFile, int numSamples)
{
    for (auto attempt = 0; attempt < 4; ++attempt)
    {
        dest.clear();

        if (! reader.read (&dest, 0, numSamples, startInFile, true, false))
            return false;

        auto peak = 0.0f;

        for (auto ch = 0; ch < dest.getNumChannels(); ++ch)
        {
            auto* p = dest.getReadPointer (ch);

            for (auto i = 0; i < numSamples; ++i)
                peak = jmax (peak, std::abs (p[i]));
        }

        if (peak > 0.0f)
            return true;
    }

    return true;   // four silent attempts: the recording really is quiet here
}

/*  The capture is kept in memory, so it has a ceiling: ten minutes of mono at 48 kHz is about
    115 MB, past that it stops extending and the readers work on what is already stored. Saving
    happens from the same buffer, so the ceiling is also the longest recording this build keeps. */
constexpr double maxLiveRecordingSeconds = 600.0;

/*  One fixed threshold separates phonation from the room: the microphone tested here idles near
    -58 dB and a started vowel reads near -12, so a noise-floor tracker would be guesswork for
    nothing. Below it a stopped recording would open on the silence after the last note. */
constexpr float voicedFramePeakDb = -35.0f;

/*  另存为 on an opened file copies the audio the readers actually decode from -- the file itself,
    or the PCM copy an external decode made of it -- so a saved-out m4a holds the same sound the
    spectrogram was drawn from. The reader mixes down to one channel while decoding, and the source
    rate is kept: nothing here resamples. */
juce::String writeMonoCopy (const juce::File& source, const juce::File& dest,
                             juce::AudioFormatManager& formats)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (source));

    if (reader == nullptr)
        return "读不出这个文件的音频：\n"_u8 + source.getFullPathName();

    const auto total = jmax (static_cast<int64> (0), reader->lengthInSamples);
    std::vector<float> samples (static_cast<size_t> (total));

    juce::AudioBuffer<float> block (1, 65536);

    for (int64 position = 0; position < total; position += block.getNumSamples())
    {
        const auto n = static_cast<int> (jmin (static_cast<int64> (block.getNumSamples()),
                                               total - position));

        if (! reader->read (&block, 0, n, position, true, false))
            return "读到一半失败了：\n"_u8 + source.getFullPathName();

        std::memcpy (samples.data() + static_cast<size_t> (position), block.getReadPointer (0),
                     sizeof (float) * static_cast<size_t> (n));
    }

    const float* oneChannel[] = { samples.data() };

    return writeRecording (oneChannel, 1, static_cast<int> (total), reader->sampleRate,
                           dest, formats);
}
} // namespace

juce::String audioFileWildcard()
{
   #if JUCE_ANDROID
    /*  安卓上只列出真能解的音频格式：视频（mp4/wmv/asf…）、wma/wv/ape 这些没有系统解码器
        或本来就不是音频的扩展名不放进选择器。 */
    static const char* const supported[] = { "wav", "aif", "aiff", "flac", "mp3",
                                             "ogg", "opus", "m4a", "aac", "ape" };

    juce::StringArray patterns;

    for (auto* extension : supported)
        patterns.add ("*."_u8 + extension);

    return patterns.joinIntoString (";");
   #else
    static const char* const builtIn[] = { "wav", "aif", "aiff", "flac", "mp3", "ogg", "opus" };

    juce::StringArray patterns;

    for (auto* extension : builtIn)
        patterns.add ("*."_u8 + extension);

    for (auto* extension : mediaFoundationExtensions)
        patterns.add ("*."_u8 + extension);

    for (auto* extension : macDllExtensions)
        patterns.add ("*."_u8 + extension);

    for (auto* extension : ffmpegOnlyExtensions)
        patterns.add ("*."_u8 + extension);

    return patterns.joinIntoString (";");
   #endif
}

//==============================================================================
void SampleFifo::reset (int capacitySamples)
{
    auto n = 1;
    while (n < capacitySamples)
        n <<= 1;

    data.assign (static_cast<size_t> (n), 0.0f);
    mask = static_cast<size_t> (n) - 1;
    writePos.store (0);
    readPos.store (0);
}

bool SampleFifo::push (const float* samples, int numSamples)
{
    if (data.empty() || numSamples <= 0)
        return false;

    auto w = writePos.load (std::memory_order_relaxed);
    auto r = readPos.load (std::memory_order_acquire);
    auto capacity = data.size();

    if (w - r + static_cast<size_t> (numSamples) > capacity)
        return false;   // full: the caller drops this block rather than corrupting the reader

    auto offset = w & mask;
    auto first = static_cast<size_t> (numSamples);

    if (first > capacity - offset)
        first = capacity - offset;

    std::memcpy (data.data() + offset, samples, first * sizeof (float));

    if (static_cast<size_t> (numSamples) > first)
        std::memcpy (data.data(), samples + first, (static_cast<size_t> (numSamples) - first) * sizeof (float));

    writePos.store (w + static_cast<size_t> (numSamples), std::memory_order_release);
    return true;
}

int SampleFifo::pop (float* dest, int maxSamples)
{
    if (data.empty())
        return 0;

    auto r = readPos.load (std::memory_order_relaxed);
    auto w = writePos.load (std::memory_order_acquire);
    auto capacity = data.size();
    auto available = w - r;
    auto count = std::min (available, static_cast<size_t> (maxSamples));

    if (count == 0)
        return 0;

    auto offset = r & mask;
    auto first = std::min (count, capacity - offset);

    std::memcpy (dest, data.data() + offset, first * sizeof (float));

    if (count > first)
        std::memcpy (dest + first, data.data(), (count - first) * sizeof (float));

    readPos.store (r + count, std::memory_order_release);
    return static_cast<int> (count);
}

int SampleFifo::getAvailable() const
{
    return static_cast<int> (writePos.load (std::memory_order_acquire) - readPos.load (std::memory_order_acquire));
}

//==============================================================================
AnalysisEngine::AnalysisEngine()
{
    lifetime = std::make_shared<Lifetime>();
    formatManager.registerBasicFormats();
    formatManager.registerFormat (new MacApeFormat(), true);
    formatManager.registerFormat (new OggOpusFormat(), false);
    readAhead.startThread (juce::Thread::Priority::normal);

    liveFifo.reset (1 << 16);
    liveFifoRight.reset (1 << 16);
    popBuffer.resize (8192);
    popBufferRight.resize (8192);
    mixScratch.resize (4096);
    rightScratch.resize (4096);

    configureProcessors();

    analysisWorker = std::thread ([this] { runAnalysisThread(); });
}

AnalysisEngine::~AnalysisEngine()
{
    shutdown();
}

void AnalysisEngine::initialiseDevices()
{
    initialiseDevices (2, 2);
}

void AnalysisEngine::initialiseDevices (int numInputChannels, int numOutputChannels)
{
    deviceManager.initialiseWithDefaultDevices (numInputChannels, numOutputChannels);
    deviceManager.addAudioCallback (this);

    /*  The capture list the toolbar shows comes from the device types, and those only exist once
        initialise has made them -- so a window that laid itself out while this thread was still
        running fills its dropdown with nothing, and it stays empty until some other event happens
        to broadcast. This is the broadcast that says the list is real from here on.

        Async because the enumeration is not on the message thread, and the guard because the
        callback outlives the thread that posted it if the app quits in between. */
    auto guard = lifetime;
    juce::MessageManager::callAsync ([guard, this]
    {
        if (guard->alive.load())
            stateChanged.sendChangeMessage();
    });
}

/*  ThreadWithProgressWindow gives the two things a load this long needs: the work runs on its own
    thread, and the little window it puts up is modal, so nothing can reach Play or the microphone
    while the device is still half-open. Without a bar or a button it is just the one word.

    That word is the app's own, not JUCE's, and applyLanguage has already run by the time this is
    constructed -- Main::initialise loads the mapping before it builds the window that asks for the
    devices, so the literal goes through the tables like every other string on screen. */
struct AnalysisEngine::DeviceLoader  : juce::ThreadWithProgressWindow
{
    explicit DeviceLoader (AnalysisEngine& engineToLoad)
        : ThreadWithProgressWindow ("正在载入…"_u8, false, false), engine (engineToLoad) {}

    void run() override                 { engine.initialiseDevices(); }

    void threadComplete (bool) override
    {
        /*  JUCE calls this from its own timer and says the object may delete itself here, so
            nothing after the reset can touch *this. */
        engine.deviceLoader.reset();
    }

private:
    AnalysisEngine& engine;
};

void AnalysisEngine::enableInputDevice()
{
    if (auto* device = deviceManager.getCurrentAudioDevice())
        if (device->getActiveInputChannels().countNumberOfSetBits() > 0)
            return;

    deviceManager.removeAudioCallback (this);
    deviceManager.initialiseWithDefaultDevices (2, 2);

    /*  Reopen with the capture source the user picked while the device was still output-only. */
    if (preferredInputDeviceName.isNotEmpty())
    {
        if (preferredInputDeviceType.isNotEmpty()
            && deviceManager.getCurrentAudioDeviceType() != preferredInputDeviceType)
        {
            for (auto* type : deviceManager.getAvailableDeviceTypes())
                if (type->getTypeName() == preferredInputDeviceType)
                {
                    deviceManager.setCurrentAudioDeviceType (preferredInputDeviceType, true);
                    break;
                }
        }

        if (auto* type = deviceManager.getCurrentDeviceTypeObject();
            type != nullptr && type->getDeviceNames (true).contains (preferredInputDeviceName))
        {
            auto setup = deviceManager.getAudioDeviceSetup();
            setup.inputDeviceName = preferredInputDeviceName;
            deviceManager.setAudioDeviceSetup (setup, true);
        }
    }

    deviceManager.addAudioCallback (this);
}

void AnalysisEngine::initialiseDevicesAsync()
{
    deviceLoader = std::make_unique<DeviceLoader> (*this);
    deviceLoader->launchThread();

    /*  launchThread puts the window up and takes its modal state right here, on the message thread,
        so it can be reached at once -- and it has to be: opening last time's take raises the main
        window over it, and a notice that ends up behind the drawing it is waiting for is worse than
        none. Same reason the spectrum pane's own notice is marked the same way. */
    if (auto* modal = juce::ModalComponentManager::getInstance()->getModalComponent (0))
        modal->setAlwaysOnTop (true);
}

void AnalysisEngine::shutdown()
{
    if (lifetime)
        lifetime->alive.store (false);

    // A pending decode must not hold the window open for its full timeout.
    decodeCancel.store (true);
    decodePool.removeAllJobs (true, 3000);

    /*  Quitting mid-load would have one thread opening the device while this one tears it down,
        so the loader goes first: its destructor waits for the thread to stop. */
    deviceLoader.reset();

    deviceManager.removeAudioCallback (this);
    transport.setSource (nullptr);
    readerSource.reset();
    recordingSource.reset();
    recordingSourceAttached.store (false);

    workerStop.store (true);

    if (analysisWorker.joinable())
        analysisWorker.join();

    readAhead.stopThread (4000);

    {
        const juce::ScopedLock sl (scrubLock);
        scrubReader.reset();
    }
}

//==============================================================================
AnalyzerSettings AnalysisEngine::effectiveAnalyzer() const
{
    auto a = appSettings.analyzer;

    /*  Each source is analysed on the clock it actually runs at, not on the rate the settings happen
        to name: at 48 kHz device audio and 44.1 kHz processors every frame is taken from a window
        whose hop no longer matches the stream, so the first second of a recording analyses the wrong
        span and the reconfigure that follows empties the spectrum pane on its way past. */
    if (mode.load() == Mode::live)
        a.sampleRate = liveRecordingRate.load() > 0.0 ? liveRecordingRate.load() : deviceSampleRate.load();
    else if (fileLoaded.load() || (mode.load() == Mode::file && fileSampleRate > 0.0))
        a.sampleRate = fileSampleRate;
    else if (recordingLoaded && liveRecordingRate > 0.0)
        a.sampleRate = liveRecordingRate;

    return a;
}

void AnalysisEngine::configureProcessors()
{
    // The worker reads these FFTs and row maps for the whole length of a pass, so a settings push,
    // a new file or a device-rate change must not rebuild them underneath it. Hold the request
    // instead: runOfflineJob applies it as soon as it stops and the analysis restarts from there.
    if (analysisRunning.load())
    {
        reconfigurePending.store (true);
        return;
    }

    reconfigurePending.store (false);

    const auto a = effectiveAnalyzer();

    spectrogramStft.prepare (a.sampleRate, a.getSpectrogramFftSize(), a.windowFunction);
    /*  VoceVista's 1.3 Hz spectrum figure is the transform spacing, not the window: feeding the
        whole 32768 samples is a 743 ms window, and a drifting harmonic smears into its own skirt --
        13 dB lower than the one-frame window on F#4 ta. */
    spectrumStft.prepare (a.sampleRate, a.getSpectrumFftSize(), a.windowFunction, a.getSpectrogramHop());

    frequencyScale.update (appSettings.frequencyScale);
    colorMap.update (appSettings.colorMap);
    pitchDetector.configure (a);

    auto updates = getUpdatesPerSecond (a);
    auto columnsPerSecond = a.getSpectrogramColumnsPerSecond();
    /*  The trailing fftSize is what lets a column window reach back into the buffer at all:
        emitPendingColumns drops a column whose window has already been shifted out, and a history
        that only holds one reading chunk would therefore lose the first columns of every chunk. */
    auto historySize = std::max ({ spectrogramStft.getFftSize(),
                                   spectrumStft.getAnalysisLength(),
                                   pitchDetector.getWindowSize() + pitchDetector.getTransformSize() / 2,
                                   a.getSpectrogramHop() * 4 })
                       + spectrogramStft.getFftSize();

    {
        const juce::ScopedLock sl (dataLock);
        spectrogramRows.build (frequencyScale, spectrogramStft, analysisRows);
        spectrumRows.build (frequencyScale, spectrumStft, analysisRows);

        /*  Every display tweak runs through here, not only a real re-analysis, so the stored
            columns survive as long as their shape is unchanged: dropping them blanks the
            long-term view and takes the playhead with it. The offline pass prepares the file
            buffer on its own whenever the numbers behind the analysis change. */
        if (fileData.getNumRows() != analysisRows)
            fileData.prepare (spectrogramRows, roundToInt (600.0 * columnsPerSecond));

        if (liveData.getNumRows() != analysisRows)
            liveData.prepare (spectrogramRows, roundToInt (240.0 * columnsPerSecond));
    }

    history.resize (static_cast<size_t> (historySize), 0.0f);
    historyFill = 0;
    columnRows.resize (static_cast<size_t> (analysisRows), 0.0f);
    pitchFrame.resize (static_cast<size_t> (pitchDetector.getWindowSize()), 0.0f);

    spectrumAverager.prepare (analysisRows, a.spectrumAveragingMs / 1000.0, updates);

    {
        const juce::ScopedLock sl (frameLock);
        currentSpectrum.clear();
        currentSpectrum.insertMultiple (0, -120.0f, analysisRows);
        currentPitch = {};
    }

    resetStreamCounters (mode.load() == Mode::live ? liveStreamStartSample.load() : 0);
}

void AnalysisEngine::applyDeferredReconfigure()
{
    configureProcessors();

    if (mode.load() != Mode::live && fileLoaded.load())
    {
        offlineFile = analysisFilePath;
        offlinePending.store (true);
        analysisRunning.store (true);
    }

    stateChanged.sendChangeMessage();
}

void AnalysisEngine::updateSettings (const AppSettings& newSettings, bool rebuildFileSpectrogram)
{
    /*  What configureProcessors rebuilds is derived from the analyzer and the frequency scale and
        from nothing else, so a colour-ramp, gain or monitoring tweak needs none of it.

        Going through it anyway used to cost far more than the rebuild itself: while a pass over the
        file is running, the rebuild is only put on hold, and the held rebuild restarts that pass
        from sample zero -- so one touch of a level slider during or just after an open queued a
        whole second analysis, and dragging queued another one for every pass it let finish. */
    const auto analysisUnchanged = appSettings.analyzer == newSettings.analyzer
                                       && appSettings.frequencyScale == newSettings.frequencyScale;

    appSettings = newSettings;

    /*  A new 录音采样率 is not pushed into the capture that is running: a take keeps the rate it
        started at, because changing it halfway would leave the audio already stored at one rate
        and the audio still arriving at another. The next take picks the new rate up. */

    if (analysisUnchanged && (! rebuildFileSpectrogram))
    {
        // The ramp is read at paint time from here, and by no FFT object at all.
        colorMap.update (newSettings.colorMap);
    }
    else
    {
        /*  Cached passes were made by the analysis as it was, so once anything the processors read
            moves they are all stale. They are dropped rather than kept for the signature check to
            refuse, because a stale one is memory for a picture nothing will ask for again. */
        passedFiles.clear();
        configureProcessors();

        if (rebuildFileSpectrogram && fileLoaded.load())
        {
            offlineFile = analysisFilePath;
            offlinePending.store (true);
            analysisRunning.store (true);
        }
        else if (mode.load() == Mode::file && fileLoaded.load ())
        {
            /*  configureProcessors blanks the analysed frame; without putting the cursor's audio back
                into it the instantaneous spectrum stays flat until something happens to seek. */
            refreshFrameFromFile (cursorSeconds.load());
        }
    }

    stateChanged.sendChangeMessage();
}

//==============================================================================
void AnalysisEngine::resetStreamCounters (int64 startSample)
{
    /*  The counters are positions in the stream the columns are timed from, so a take that
        continues an existing capture has to be re-based to where it starts rather than to zero --
        otherwise its columns would be stamped from the top of the timeline and land on the picture
        that is still on screen. */
    totalAppended = startSample;
    nextColumnSample = startSample + effectiveAnalyzer().getSpectrogramColumnHop();
    nextFrameSample = startSample + std::max (spectrumStft.getAnalysisLength(), pitchDetector.getWindowSize());
    historyFill = 0;
    pendingPitches.clear();
}

void AnalysisEngine::appendHistory (const float* samples, int numSamples)
{
    auto size = static_cast<int> (history.size());

    if (numSamples >= size)
    {
        std::memcpy (history.data(), samples + (numSamples - size), sizeof (float) * static_cast<size_t> (size));
        historyFill = size;
        totalAppended += numSamples;
        return;
    }

    auto keep = std::min (historyFill, size - numSamples);

    if (keep > 0)
        std::memmove (history.data(), history.data() + historyFill - keep, sizeof (float) * static_cast<size_t> (keep));

    std::memcpy (history.data() + keep, samples, sizeof (float) * static_cast<size_t> (numSamples));
    historyFill = keep + numSamples;
    totalAppended += numSamples;
}

void AnalysisEngine::smoothTracedOctaves()
{
    /*  Which repetition of a periodic signal is the fundamental cannot be settled inside one frame:
        the same sung note reads clean at f0 and at half it. Across a whole file it can be settled,
        because a mis-read is an island - the notes on either side of it sit an octave away - while a
        leap the singer really made stays where it went. So the trace is corrected once the pass is
        over, each column against the median of the columns around it. Two-sided, deliberately: a
        rule that only looked backwards folded correct runs onto whatever the previous frame had
        happened to guess. */
    const auto num = fileData.getNumColumns();
    const auto span = jmax (4, roundToInt (effectiveAnalyzer().getSpectrogramColumnsPerSecond() * 0.5));

    juce::Array<float> raw;
    raw.insertMultiple (0, 0.0f, num);

    for (int i = 0; i < num; ++i)
        raw.set (i, fileData.getPitch (i));

    for (int i = 0; i < num; ++i)
    {
        if (raw[i] <= 0.0f)
            continue;

        std::vector<float> around;

        for (int k = i - span; k <= i + span; ++k)
            if (k >= 0 && k < num && k != i && raw[k] > 0.0f)
                around.push_back (raw[k]);

        if (around.size() < 4)
            continue;

        auto middle = around.begin() + static_cast<std::ptrdiff_t> (around.size() / 2);
        std::nth_element (around.begin(), middle, around.end());
        auto ratio = static_cast<double> (raw[i]) / static_cast<double> (*middle);

        if (ratio > 0.44 && ratio < 0.57)
            fileData.setPitch (i, raw[i] * 2.0f);
        else if (ratio > 1.75 && ratio < 2.27)
            fileData.setPitch (i, raw[i] * 0.5f);
    }
}

void AnalysisEngine::emitPendingColumns (bool toFile)
{
    const auto a = effectiveAnalyzer();
    auto hop = a.getSpectrogramHop();
    auto columnHop = a.getSpectrogramColumnHop();
    auto fftSize = spectrogramStft.getFftSize();
    auto pitchSize = pitchDetector.getWindowSize();
    auto spectrumSize = spectrumStft.getAnalysisLength();

    /*  Pitch and averaged spectrum keep the Analyzer Settings frame rate. The long-term loop below
        runs on its own, far denser clock, so folding the two together would feed the averager four
        steps where it was prepared for one and smear the 200 ms window. */
    while (totalAppended >= nextFrameSample)
    {
        auto available = historyFill - static_cast<int> (totalAppended - nextFrameSample);

        if (available >= pitchSize)
        {
            auto* frameEnd = history.data() + available;
            const auto pitch = pitchDetector.process (frameEnd - pitchSize);
            pendingPitches.push_back ({ nextFrameSample,
                                        pitch.valid ? static_cast<float> (pitch.frequencyHz) : 0.0f });

            if (! toFile && available >= spectrumSize)
            {
                std::vector<float> spectrumD (static_cast<size_t> (spectrumStft.getNumBins()));
                spectrumStft.process (frameEnd - spectrumSize, spectrumD.data());

                std::vector<float> rows (static_cast<size_t> (analysisRows));
                spectrumRows.apply (spectrumD.data(), rows.data());

                std::vector<float> averaged (static_cast<size_t> (analysisRows));
                spectrumAverager.process (rows.data(), averaged.data(), analysisRows);

                publishFrame (averaged.data(), pitch);

                /*  Remembers where the capture was last being used, so a recording that stops can
                    open the spectrum pane on a phonation instead of on the room noise at its tail. */
                if (*std::max_element (averaged.begin(), averaged.end()) > voicedFramePeakDb)
                    lastVoicedSample.store (nextFrameSample);
            }
        }

        nextFrameSample += hop;
    }

    /*  Window of a column that has not filled its length yet, reused across the handful of columns
        at the head of a stream. */
    std::vector<float> headWindow;

    while (totalAppended >= nextColumnSample)
    {
        auto windowEnd = nextColumnSample;
        auto available = historyFill - static_cast<int> (totalAppended - windowEnd);

        /*  The first columns of a file reach left of sample zero, where there is no audio at all.
            Padding that with silence is what puts colour on the left edge: waiting for a whole
            window instead pushed the trace in by one FFT length. A short window that is *not* at the
            start means samples fell out of the history, and inventing silence there would paint a
            fake gap, so those columns stay dropped. */
        auto atHeadOfStream = available < fftSize && totalAppended <= historyFill;

        if (available < fftSize && ! atHeadOfStream)
        {
            nextColumnSample += columnHop;
            continue;
        }

        const float* windowSamples = nullptr;

        if (atHeadOfStream)
        {
            auto real = juce::jlimit (0, fftSize, available);

            headWindow.assign (static_cast<size_t> (fftSize), 0.0f);
            std::copy (history.begin(), history.begin() + real,
                       headWindow.begin() + (fftSize - real));

            windowSamples = headWindow.data();
        }
        else
        {
            windowSamples = history.data() + available - fftSize;
        }

        std::vector<float> dB (static_cast<size_t> (spectrogramStft.getNumBins()));
        spectrogramStft.process (windowSamples, dB.data());
        spectrogramRows.apply (dB.data(), columnRows.data());

        /*  The column takes the newest reading that is not later than its own moment, so the trace
            can lag the picture by at most one frame instead of running ahead of it by a chunk. */
        while (! pendingPitches.empty() && pendingPitches.front().first <= windowEnd)
        {
            lastPitchHz = pendingPitches.front().second;
            pendingPitches.erase (pendingPitches.begin());
        }

        {
            const juce::ScopedLock sl (dataLock);
            auto& target = toFile ? fileData : liveData;
            target.append (columnRows.data(), static_cast<double> (windowEnd) / a.sampleRate, lastPitchHz);
        }

        nextColumnSample += columnHop;
    }
}

void AnalysisEngine::publishFrame (const float* spectrumRowsIn, const PitchResult& pitch)
{
    /*  Peak hold with a fixed sink rate: every row keeps whichever is louder, the new frame or the
        one before it faded by this much. Measured here, phonation peaks near -12 dB while the room
        falls back to about -58, so without the hold a pause empties the pane in a single frame, and
        without the fade it would sit frozen on the last vowel. 120 dB/s drains the whole displayed
        range in half a second and still settles onto the live noise floor, so the trace fades out
        rather than switching off. */
    constexpr float peakHoldDecayDbPerSecond = 120.0f;
    auto decayPerFrame = peakHoldDecayDbPerSecond
                           / static_cast<float> (jmax (1, getUpdatesPerSecond (effectiveAnalyzer())));

    const juce::ScopedLock sl (frameLock);

    if (currentSpectrum.size() != analysisRows)
    {
        currentSpectrum.clear();
        currentSpectrum.insertMultiple (0, -120.0f, analysisRows);
    }

    for (int row = 0; row < analysisRows; ++row)
        currentSpectrum.set (row, juce::jmax (currentSpectrum.getUnchecked (row) - decayPerFrame,
                                              spectrumRowsIn[row]));

    if (pitch.valid || pitch.frequencyHz > 0.0)
        currentPitch = pitch;
}

//==============================================================================
void AnalysisEngine::processLiveSamples()
{
    if (! liveActive.load())
    {
        liveFifo.reset (1 << 16);
        liveFifoRight.reset (1 << 16);
        return;
    }

    if (captureResetPending.exchange (false))
    {
        captureResampler.reset();
        captureResamplerRight.reset();
        captureCarry.clear();
        captureCarryRight.clear();
    }

    auto hop = effectiveAnalyzer().getSpectrogramHop();
    auto got = 0;
    auto cap = static_cast<size_t> (maxLiveRecordingSeconds * jmax (1.0, liveRecordingRate.load()));
    auto added = liveAppendedSamples.load();

    const auto ratio = jmax (1.0, deviceSampleRate.load()) / jmax (1.0, liveRecordingRate.load());
    const auto storingRight = takeChannels.load() == 2;

    while ((got = liveFifo.pop (popBuffer.data(), static_cast<int> (popBuffer.size()))) > 0)
    {
        const float* samples = popBuffer.data();
        auto count = got;

        /*  The second channel is asked for exactly what the first one gave up: both are pushed the
            same number of frames every block, so asking for anything else would leave the two
            buffers a block apart and the saved file would have its channels out of step. */
        const auto gotRight = storingRight
            ? liveFifoRight.pop (popBufferRight.data(), got) : 0;

        const float* samplesRight = popBufferRight.data();
        auto countRight = gotRight;

        if (std::abs (ratio - 1.0) > 1.0e-9)
        {
            /*  What the device gives is converted here rather than the device being asked to open
                at 录音采样率: in shared mode WASAPI advertises only its own mix format, and the
                device manager snaps a request for anything else to that list before it opens. */
            captureCarry.insert (captureCarry.end(), popBuffer.data(), popBuffer.data() + got);

            /*  Both carries are filled before the block is given up on: a block too short to make
                a single output frame is kept for the next round, and if only the first channel
                were kept the two would come out of the conversion a frame apart forever. */
            if (storingRight)
                captureCarryRight.insert (captureCarryRight.end(), popBufferRight.data(),
                                          popBufferRight.data() + gotRight);

            const auto produced = static_cast<int> (static_cast<double> (captureCarry.size()) / ratio);

            if (produced <= 0)
                continue;

            captureOut.resize (static_cast<size_t> (produced));
            const auto used = captureResampler.process (ratio, captureCarry.data(),
                                                        captureOut.data(), produced);
            captureCarry.erase (captureCarry.begin(), captureCarry.begin() + used);

            samples = captureOut.data();
            count = produced;

            if (storingRight)
            {
                /*  The same length for the same reason: the two carries are handed the same
                    samples, so the same number of frames comes out of each. */
                captureOutRight.resize (static_cast<size_t> (produced));
                const auto usedRight = captureResamplerRight.process (ratio, captureCarryRight.data(),
                                                                      captureOutRight.data(), produced);
                captureCarryRight.erase (captureCarryRight.begin(),
                                         captureCarryRight.begin() + usedRight);

                samplesRight = captureOutRight.data();
                countRight = produced;
            }
        }

        appendHistory (samples, count);

        /*  The ceiling is on what the microphone may add, not on what the document may hold: audio
            that came from a file the user chose to record onto is already in memory and is not what
            this guard is about, and counting it would swallow every take on a long file without a
            word. */
        if (added < cap)
        {
            const juce::ScopedLock sl (recordingLock);
            auto keep = std::min (cap - added, static_cast<size_t> (count));
            liveRecording.insert (liveRecording.end(), samples, samples + keep);

            if (storingRight)
            {
                const auto keepRight = std::min (keep, static_cast<size_t> (countRight));
                liveRecordingRight.insert (liveRecordingRight.end(), samplesRight,
                                           samplesRight + keepRight);
            }

            added += keep;
        }

        emitPendingColumns (false);
    }

    liveAppendedSamples.store (added);

    cursorSeconds.store (static_cast<double> (totalAppended) / effectiveAnalyzer().sampleRate);
    fileDuration.store (cursorSeconds.load());

    if (hop > 0 && totalAppended > 0 && historyFill >= pitchDetector.getWindowSize())
    {
        auto result = pitchDetector.process (history.data() + historyFill - pitchDetector.getWindowSize());
        const juce::ScopedLock sl (frameLock);
        currentPitch = result;
    }
}

void AnalysisEngine::runAnalysisThread()
{
    while (! workerStop.load())
    {
        if (rebuildPending.exchange (false))
            rebuildTakePicture();
        else if (offlinePending.exchange (false))
            runOfflineJob();
        else
            processLiveSamples();

        std::this_thread::sleep_for (std::chrono::milliseconds (4));
    }
}

//==============================================================================
//==============================================================================
/*  Splitting the long-term pass.

    Measured on the 245 s reference file, 86% of a pass is the column transform and nothing else: a
    file that needs an external decode spends 0.17 s there, reading the samples costs 0.48 s, the
    pitch frames 0.98 s and everything else is milliseconds. So only the columns are split -- and they
    split cleanly because a column is a function of its own sample window and of nothing that came
    before it. Two things still reach backwards from a window: the samples it covers, and the newest
    frame reading at or before its moment. A chunk therefore reads a little audio ahead of its first
    column and computes the frames from there, which is what makes its columns agree with the serial
    pass digit for digit rather than merely look the same. */
int AnalysisEngine::analysisChunksFor (const double durationSeconds) const
{
    /*  The setting is already a real number of threads -- resolved at startup from the machine this
        copy of the program is running on -- so the pass only has to keep the chunks big enough that
        the overlap each one re-reads stays a rounding error. */
    return juce::jlimit (1, jmax (1, appSettings.analysisThreadLimit),
                         static_cast<int> (durationSeconds / minSecondsPerChunk));
}

void AnalysisEngine::runFilePassChunk (const juce::File& file, const AnalyzerSettings& settings,
                                       const RowMap& rowMap, const PassGrid& grid,
                                       const int64 totalSamples, PassChunk& chunk,
                                       std::atomic<int64>& columnsDone,
                                       const std::atomic<int>& generation, const int myGeneration)
{
    const auto numColumns = static_cast<size_t> (chunk.lastIndex - chunk.firstIndex + 1);

    chunk.rows.resize (numColumns * static_cast<size_t> (analysisRows));
    chunk.times.assign (numColumns, 0.0);
    chunk.pitches.assign (numColumns, 0.0f);

    std::unique_ptr<juce::AudioFormatReader> reader (formatManager.createReaderFor (file));

    if (reader == nullptr)
    {
        chunk.aborted = true;
        return;
    }

    /*  Both of these keep scratch buffers of their own and refill them on every call, so a chunk
        works with its own pair instead of sharing the objects the microphone path is driving. */
    STFT stft;
    stft.prepare (settings.sampleRate, grid.fftSize, settings.windowFunction);

    PitchDetector pitch;
    pitch.configure (settings);

    const auto windowEndOfFirst = chunk.firstIndex * grid.columnHop;
    const auto windowEndOfLast  = std::min (chunk.lastIndex * grid.columnHop,
                                            (totalSamples / grid.columnHop) * grid.columnHop);
    const auto overlap = static_cast<int64> (grid.fftSize + grid.pitchSize) + grid.frameHop;
    const auto readFrom = std::max (static_cast<int64> (0), windowEndOfFirst - overlap);
    const auto readTo   = std::min (totalSamples, windowEndOfLast);

    if (readTo <= readFrom)
    {
        chunk.aborted = true;
        return;
    }

    juce::AudioBuffer<float> audio (1, static_cast<int> (readTo - readFrom));

    if (! reader->read (&audio, 0, audio.getNumSamples(), readFrom, true, false))
    {
        chunk.aborted = true;
        return;
    }

    const float* const samples = audio.getReadPointer (0);
    const auto indexOf = [readFrom] (const int64 sample) { return static_cast<int> (sample - readFrom); };

    /*  The last frame at or before this chunk's first window end is the reading the serial pass would
        already have been carrying into it, so the frame grid is entered there rather than at the
        chunk's own start. */
    const auto backToFirstFrame = std::max (static_cast<int64> (0), windowEndOfFirst - grid.frameOffset)
                                    / grid.frameHop * grid.frameHop;
    std::vector<std::pair<int64, float>> frames;

    for (auto f = grid.frameOffset + backToFirstFrame; f <= windowEndOfLast; f += grid.frameHop)
    {
        if (generation.load() != myGeneration || workerStop.load())
        {
            chunk.aborted = true;
            return;
        }

        const auto result = pitch.process (samples + indexOf (f - grid.pitchSize));
        frames.push_back ({ f, result.valid ? static_cast<float> (result.frequencyHz) : 0.0f });
    }

    std::vector<float> dB (static_cast<size_t> (stft.getNumBins()));
    std::vector<float> rows (static_cast<size_t> (analysisRows));
    std::vector<float> headWindow;

    size_t nextFrame = 0;
    float lastPitchHz = 0.0f;

    for (size_t i = 0; i < numColumns; ++i)
    {
        if (generation.load() != myGeneration || workerStop.load())
        {
            chunk.aborted = true;
            return;
        }

        const auto windowEnd = (chunk.firstIndex + static_cast<int64> (i)) * grid.columnHop;

        while (nextFrame < frames.size() && frames[nextFrame].first <= windowEnd)
        {
            lastPitchHz = frames[nextFrame].second;
            ++nextFrame;
        }

        const auto windowStart = windowEnd - grid.fftSize;
        const float* window = nullptr;

        if (windowStart >= readFrom)
        {
            window = samples + indexOf (windowStart);
        }
        else if (windowStart < 0 && readFrom == 0)
        {
            /*  Only the head of the very first chunk can ask for samples before zero, and there the
                serial pass pads with silence rather than dropping the column: the same right-aligned
                copy of what exists. */
            const auto real = std::min (static_cast<int64> (grid.fftSize), windowEnd);

            headWindow.assign (static_cast<size_t> (grid.fftSize), 0.0f);
            std::copy (samples, samples + real, headWindow.begin() + (grid.fftSize - real));
            window = headWindow.data();
        }
        else
        {
            continue;   // a window whose samples are not here; the serial pass drops these too
        }

        stft.process (window, dB.data());
        rowMap.apply (dB.data(), rows.data());
        std::copy (rows.begin(), rows.end(), chunk.rows.begin() + static_cast<ptrdiff_t> (i * analysisRows));

        chunk.times[i] = static_cast<double> (windowEnd) / settings.sampleRate;
        chunk.pitches[i] = lastPitchHz;

        columnsDone.fetch_add (1);
    }
}

bool AnalysisEngine::runSplitFilePass (const juce::File& file, const AnalyzerSettings& settings,
                                       const int64 totalSamples, const int chunks)
{
    const PassGrid grid { settings.getSpectrogramColumnHop(),
                          settings.getSpectrogramHop(),
                          std::max (spectrumStft.getAnalysisLength(), pitchDetector.getWindowSize()),
                          spectrogramStft.getFftSize(),
                          pitchDetector.getWindowSize() };

    const auto totalColumns = totalSamples / grid.columnHop;

    if (totalColumns < chunks)
        return false;

    std::vector<PassChunk> results (static_cast<size_t> (chunks));
    std::vector<std::thread> workers;
    std::atomic<int64> columnsDone { 0 };
    const auto generation = offlineGeneration.load();

    for (int i = 0; i < chunks; ++i)
    {
        auto& chunk = results[static_cast<size_t> (i)];

        chunk.firstIndex = 1 + totalColumns * i / chunks;
        chunk.lastIndex  = 1 + totalColumns * (i + 1) / chunks - 1;

        workers.push_back (std::thread ([this, &file, &settings, &grid, totalSamples, &chunk,
                                         &columnsDone, generation]
        {
            runFilePassChunk (file, settings, spectrogramRows, grid, totalSamples, chunk,
                              columnsDone, offlineGeneration, generation);
        }));
    }

    /*  Counting finished columns is also how the wait reports itself: the 载入中 bar reads
        analysisProgress, and this is the thread that owns it while the chunks run. */
    while (columnsDone.load() < totalColumns && offlineGeneration.load() == generation && ! workerStop.load())
    {
        analysisProgress.store (static_cast<double> (columnsDone.load()) / static_cast<double> (totalColumns));
        std::this_thread::sleep_for (std::chrono::milliseconds (100));
    }

    for (auto& worker : workers)
        worker.join();

    if (offlineGeneration.load() != generation || workerStop.load())
        return false;

    for (const auto& chunk : results)
        if (chunk.aborted)
            return false;

    analysisProgress.store (1.0);

    /*  Appended in chunk order, so the buffer ends up oldest-first exactly as a single reader walking
        the file would have left it -- the pitch smoothing below depends on that order. */
    const juce::ScopedLock sl (dataLock);

    for (const auto& chunk : results)
    {
        for (size_t i = 0; i < chunk.times.size(); ++i)
        {
            fileData.append (chunk.rows.data() + static_cast<ptrdiff_t> (i * analysisRows),
                             chunk.times[i], chunk.pitches[i]);
        }
    }

    return true;
}

void AnalysisEngine::runOfflineJob()
{
    auto file = offlineFile;
    auto generation = offlineGeneration.load();

    std::unique_ptr<juce::AudioFormatReader> analysisReader (formatManager.createReaderFor (file));

    if (analysisReader == nullptr)
    {
        analysisRunning.store (false);
        loadingFile.store (false);
        return;
    }

    auto sr = analysisReader->sampleRate > 0.0 ? analysisReader->sampleRate
                                               : appSettings.analyzer.sampleRate;

    // FFT sizes, hop and time base all follow the file's own rate: analysing a 44.1 kHz file on a
    // 48 kHz device would otherwise put every harmonic and every pitch reading 8% too high.
    // loadFile already rebuilt the processors for this rate on the message thread.
    fileSampleRate = sr;

    const auto a = effectiveAnalyzer();
    auto total = analysisReader->lengthInSamples;
    auto duration = static_cast<double> (total) / sr;
    auto columnsPerSecond = a.getSpectrogramColumnsPerSecond();

    {
        const juce::ScopedLock sl (dataLock);
        fileData.prepare (spectrogramRows, jmax (16, roundToInt (duration * columnsPerSecond) + 16));
        fileData.clear();
    }

    {
        const juce::ScopedLock sl (frameLock);
        currentPitch = {};
    }

    resetStreamCounters();
    lastPitchHz = 0.0f;

    spectrumAverager.reset();
    analysisProgress.store (0.0);
    analysisRunning.store (true);

    /*  Long files hand their columns to the split pass; a short one, or a split that could not be
        read at all, walks the file the way it always has -- which is also the result the split is
        checked against. */
    const auto chunks = analysisChunksFor (duration);
    const bool columnsFromSplit = chunks > 1 && runSplitFilePass (file, a, total, chunks);

    if (! columnsFromSplit)
    {
        /*  One read per turn of the loop, and never more than the history can hold behind a full FFT
            window: appendHistory throws away what falls out of the ring, so a chunk bigger than that
            budget discarded samples no column had been taken from yet -- which is both the black head
            and, on a 4 s file, roughly half of its columns. */
        auto readSize = jmax (spectrogramStft.getFftSize(),
                              static_cast<int> (history.size()) - spectrogramStft.getFftSize());
        juce::AudioBuffer<float> chunk (1, readSize);

        int64 position = 0;

        while (position < total && ! workerStop.load() && offlineGeneration.load() == generation)
        {
            auto toRead = static_cast<int> (std::min (static_cast<int64> (readSize), total - position));
            chunk.clear();

            if (! analysisReader->read (&chunk, 0, toRead, position, true, false))
                break;

            appendHistory (chunk.getReadPointer (0), toRead);
            emitPendingColumns (true);

            position += toRead;
            analysisProgress.store (static_cast<double> (position) / static_cast<double> (jmax ((int64) 1, total)));
        }
    }

    /*  Somebody closed the file, or replaced it, while this pass was reading it. It keeps no say
        over what the panes show or which sample rate the analyzer ends up using, but the settings
        change it made it postpone still has to land. */
    if (offlineGeneration.load() != generation)
    {
        analysisRunning.store (false);
        loadingFile.store (false);

        if (reconfigurePending.exchange (false))
            juce::MessageManager::callAsync ([this] { applyDeferredReconfigure(); });

        return;
    }

    {
        const juce::ScopedLock sl (scrubLock);
        scrubReader.reset (formatManager.createReaderFor (file));
    }

    analysisProgress.store (1.0);
    fileLoaded.store (true);
    fileSampleRate = sr;
    fileDuration.store (duration);
    mode.store (Mode::file);

    {
        const juce::ScopedLock sl (dataLock);
        smoothTracedOctaves();
    }

    // The spectrum panel and the pitch read-out have to show something before the first seek.
    refreshFrameFromFile (cursorSeconds.load());

    analysisRunning.store (false);
    loadingFile.store (false);   // the wait the 载入中 notice covers is over

    if (reconfigurePending.exchange (false))
        juce::MessageManager::callAsync ([this] { applyDeferredReconfigure(); });

    stateChanged.sendChangeMessage();
}

//==============================================================================
/*  Handing the document being replaced over to the cache.

    Only a pass that ran to the end is kept: a half-read file would come back as a picture with the
    tail missing, and nothing on screen would say so. What is left behind keeps the shape the
    columns were cut to and loses the columns themselves -- so the next configureProcessors does not
    cut a second buffer for a picture that is about to be handed back, and nothing can read a column
    that is no longer there. */
void AnalysisEngine::storePassFor (const juce::File& file)
{
    if (! fileLoaded.load() || file == juce::File{})
        return;

    CachedPass pass;
    pass.duration = fileDuration.load();
    pass.sampleRate = fileSampleRate;
    pass.cursor = cursorSeconds.load();
    pass.modified = file.getLastModificationTime();
    pass.analyzer = effectiveAnalyzer();
    pass.scale = appSettings.frequencyScale;

    pass.data = std::move (fileData);
    fileData.releaseColumns();

    passedFiles[file.getFullPathName()] = std::move (pass);
}

void AnalysisEngine::openWithReader (const juce::File& requested, const juce::File& decoded,
                                     std::unique_ptr<juce::AudioFormatReader> probe)
{
    /*  The document being replaced hands its finished pass to the cache first -- see storePassFor.
        This happens before anything below touches currentFilePath, fileSampleRate or mode, because
        those three are what the stored pass is stamped with. */
    storePassFor (currentFilePath);

    /*  The markers belong to the document that is going away. A selection laid on one file means
        nothing on another, and carrying it across shades a stretch of audio it was never put on. */
    clearMarkers();

    /*  A recording and a file are competing sources and the file wins, so the capture goes first --
        before stopLive, which would otherwise spend its way out of the recording reopening the
        spectrum pane on audio that has just stopped being the source. The same reasoning retires a
        pass over the previous file. */
    recordingLoaded.store (false);
    ++offlineGeneration;

    {
        const juce::ScopedLock sl (recordingLock);
        liveRecording.clear();
        liveRecordingRight.clear();
    }

    liveAppendedSamples.store (0);   // nothing the microphone added is left for the ceiling to count

    /*  A file replaces the document outright: the recording's long-term columns belong to the take
        that is going away. Leaving them behind used to resurrect the discarded recording's picture
        once the last opened file was closed and the active view fell back to liveData. */
    {
        const juce::ScopedLock sl (dataLock);
        liveData.clear();
    }

    /*  The file is the document now, and an opened file is the one thing this program never
        records onto. */
    recordingSession.store (false);
    documentEditable.store (false);
    savedRecordingFrames.store (0);
    recordingFile = juce::File{};
    takeOriginFile = juce::File{};

    stopLive();
    transport.stop();

    currentFilePath = requested;
    analysisFilePath = decoded;
    fileDuration.store (static_cast<double> (probe->lengthInSamples) / jmax (1.0, probe->sampleRate));
    cursorSeconds.store (0.0);
    mode.store (Mode::file);
    fileLoaded.store (false);

    {
        const juce::ScopedLock sl (scrubLock);
        scrubReader.reset();
    }

    auto sourceRate = probe->sampleRate > 0.0 ? probe->sampleRate : appSettings.analyzer.sampleRate;
    fileSampleRate = sourceRate;

    /*  A pass over this very file, still in the cache from when it was last on screen, is handed
        back instead of recomputed -- provided it was made by the same analysis over the same bytes.
        The swap goes before configureProcessors on purpose: that call cuts a fresh column buffer
        whenever the stored shape does not match, and a cached picture already matches it. */
    const auto cached = passedFiles.find (requested.getFullPathName());
    const auto reuse = cached != passedFiles.end()
                        && cached->second.modified == requested.getLastModificationTime()
                        && cached->second.analyzer == effectiveAnalyzer()
                        && cached->second.scale == appSettings.frequencyScale
                        && cached->second.data.getNumRows() == analysisRows;

    if (reuse)
    {
        const juce::ScopedLock sl (dataLock);
        fileData = std::move (cached->second.data);
    }

    configureProcessors();

    /*  The transport keeps its own reader so the audio callback never touches the analysis reader.
        Detaching it comes first: AudioTransportSource::setSource hands the chain it is replacing to
        releaseResources(), so a reader source already deleted there turns the next open into a
        use-after-free. closeFile does the same two steps in the same order. */
    transport.setSource (nullptr);
    recordingSource.reset();
    recordingSourceAttached.store (false);
    readerSource.reset (new juce::AudioFormatReaderSource (probe.release(), true));
    transport.setSource (readerSource.get(), 65536, &readAhead, sourceRate, 2);

    if (reuse)
    {
        /*  The entry is taken out rather than left behind: the document on screen is the one that
            holds those columns now, and keeping a second copy would cost exactly the memory this
            cache is meant to save. Where the playhead was comes back with the picture, so switching
            tabs returns to the moment the user left rather than to the top of the file. */
        fileDuration.store (cached->second.duration);
        cursorSeconds.store (cached->second.cursor);
        passedFiles.erase (cached);

        fileLoaded.store (true);
        loadingFile.store (false);
        analysisProgress.store (1.0);

        /*  The instantaneous pane reads its frame from the audio, and nothing else is going to ask
            it for one: a cached picture with an empty spectrum pane would look like a failure.
            That read goes through the scrub reader, which only the finished offline pass ever
            opens -- and this branch by design skips that pass, so the reader has to come back with
            the columns, or the left half paints from the cache over a right half that stayed empty
            until the next seek happened to build one. */
        {
            const juce::ScopedLock sl (scrubLock);
            scrubReader.reset (formatManager.createReaderFor (decoded));
        }

        refreshFrameFromFile (cursorSeconds.load());
    }
    else
    {
        /*  A fresh pass needs its own column buffer, and the cache handover left the shape without
            the columns, so configureProcessors above did not cut one. */
        {
            const juce::ScopedLock sl (dataLock);
            fileData.prepare (spectrogramRows,
                              jmax (16, roundToInt (fileDuration.load()
                                                    * effectiveAnalyzer().getSpectrogramColumnsPerSecond()) + 16));
        }

        offlineFile = decoded;
        offlinePending.store (true);
        analysisRunning.store (true);
    }

    stateChanged.sendChangeMessage();
}

void AnalysisEngine::startExternalDecode (const juce::File& requestedFile)
{
    const auto requestId = ++loadRequestId;
    auto guard = lifetime;

    decodePool.addJob ([this, guard, requestedFile, requestId]
    {
        juce::String primaryError, secondaryError;
        juce::File decoded;

       #if JUCE_ANDROID
        decoded = decodeWithAndroidMediaCodec (requestedFile, primaryError, decodeCancel);
       #else
        decoded = decodeWithMediaFoundation (requestedFile, primaryError, decodeCancel);

        if (! decoded.existsAsFile())
            decoded = decodeWithFFmpeg (requestedFile, secondaryError, decodeCancel);
       #endif

        juce::MessageManager::callAsync ([this, guard, requestedFile, decoded,
                                          primaryError, secondaryError, requestId]
        {
            // Dropped when the engine has gone or a newer open took the slot.
            if (! guard->alive.load() || requestId != loadRequestId.load())
                return;

            std::unique_ptr<juce::AudioFormatReader> probe (decoded.existsAsFile()
                                                              ? formatManager.createReaderFor (decoded)
                                                              : nullptr);

            if (probe == nullptr)
            {
                if (fileLoadFailed)
                {
                   #if JUCE_ANDROID
                    juce::String message = "解不开这个文件：\n"_u8 + requestedFile.getFileName();

                    if (primaryError.isNotEmpty())
                        message += "\n"_u8 + primaryError;
                   #else
                    juce::String message = "这台电脑解不开这个文件：\n"_u8 + requestedFile.getFileName();

                    if (primaryError.isNotEmpty())
                        message += "\nMedia Foundation："_u8 + primaryError;

                    if (secondaryError.isNotEmpty())
                        message += "\nffmpeg："_u8 + secondaryError;
                   #endif

                    if (decoded.existsAsFile())
                        message += "\n解码出来的临时文件仍然读不出来。"_u8;

                    loadingFile.store (false);   // the wait is over, and it ended in the answer
                    fileLoadFailed (requestedFile, message);
                }

                return;
            }

            openWithReader (requestedFile, decoded, std::move (probe));
        });
    });

    /*  The decode is the slow half for these formats and it runs before the analysis has even
        started, so the wait has to be said out loud from here rather than from the pass. */
    stateChanged.sendChangeMessage();
}

bool AnalysisEngine::loadFile (const juce::File& requestedFile, juce::String& error)
{
    if (! requestedFile.existsAsFile())
    {
        error = "找不到这个文件：\n"_u8 + requestedFile.getFullPathName();
        return false;
    }

    /*  The document already on screen asked for again is not a new open: going through the motions
        would retire the pass that produced what is showing and run the identical analysis over it
        a second time. The recent-files list, a file dialog that lands on the same take, and a click
        on the tab already active all do this by accident. A close clears currentFilePath, so
        re-opening a file whose tab was closed is still a real open. */
    if (requestedFile == currentFilePath && (fileLoaded.load() || loadingFile.load()))
        return true;

    loadingFile.store (true);

    std::unique_ptr<juce::AudioFormatReader> probe (formatManager.createReaderFor (requestedFile));

    /*  A staged provider file may have no usable name, so it arrives as .bin; let the
        registered readers look at the bytes instead of trusting the extension. */
    if (probe == nullptr && requestedFile.getFileExtension().equalsIgnoreCase (".bin"))
    {
        if (auto in = requestedFile.createInputStream())
            probe.reset (formatManager.createReaderFor (std::move (in)));
    }

    if (probe != nullptr)
    {
        openWithReader (requestedFile, requestedFile, std::move (probe));
        return true;
    }

    // Whatever JUCE could not open is handed to Media Foundation and then to ffmpeg, so a file
    // is only ever refused once both of them have actually answered.
    startExternalDecode (requestedFile);
    return true;
}

void AnalysisEngine::closeFile()
{
    /*  Closing a tab is not forgetting the work: the finished pass goes to the cache here too, so
        opening the file again from the recent list or a re-clicked tab does not read it twice. */
    storePassFor (currentFilePath);

    /*  A pass over this file is worthless from here on: it would keep the analysis thread busy
        with audio that just went away, then declare the closed file the source again -- which, for
        anyone who closes a file in order to record, is the recording losing its display. */
    offlinePending.store (false);
    ++offlineGeneration;

    transport.stop();
    transport.setSource (nullptr);
    readerSource.reset();
    recordingSource.reset();
    recordingSourceAttached.store (false);

    {
        const juce::ScopedLock sl (scrubLock);
        scrubReader.reset();
    }

    {
        const juce::ScopedLock sl (dataLock);
        fileData.clear();
    }

    /*  The instantaneous spectrum, the pitch and the playhead all belong to the file that is
        going away; leaving them behind keeps drawing the closed file until something seeks. */
    {
        const juce::ScopedLock sl (frameLock);
        currentSpectrum.clear();
        currentSpectrum.insertMultiple (0, -120.0f, analysisRows);
        currentPitch = {};
    }

    cursorSeconds.store (0.0);
    fileDuration.store (0.0);
    levelDb.store (-120.0);

    /*  Nothing is left on screen for a region to point at. */
    clearMarkers();

    currentFilePath = juce::File{};
    analysisFilePath = juce::File{};
    fileLoaded.store (false);
    loadingFile.store (false);
    recordingSession.store (false);   // no document is left for the microphone to write on
    documentEditable.store (false);
    takeOriginFile = juce::File{};
    mode.store (liveActive.load() ? Mode::live : Mode::idle);
    stateChanged.sendChangeMessage();
}

juce::File AnalysisEngine::getCurrentFile() const  { return currentFilePath; }

double AnalysisEngine::rememberedCursorFor (const juce::File& file) const
{
    if (file == currentFilePath)
        return cursorSeconds.load();

    const auto found = passedFiles.find (file.getFullPathName());
    return found != passedFiles.end() ? found->second.cursor : 0.0;
}

/*  A stopped take is a document like any other -- it has columns, a duration and a playhead -- but
    it has no file behind it, so the transport has to be handed the samples themselves. They are
    stored at the rate the capture ran at, in as many channels as the take was made with, and the
    buffer is always the two channels every other source has: a 单声道 take therefore puts its one
    channel in both halves, which is what it did before there was a choice. The transport is told
    the source rate, which is what keeps a 48 kHz take at the right pitch on a 44.1 kHz stream. */
void AnalysisEngine::attachRecordingSource()
{
    std::vector<float> samples, right;
    auto rate = liveRecordingRate.load();
    const auto channels = takeChannels.load();

    {
        const juce::ScopedLock sl (recordingLock);
        samples = liveRecording;
        right = liveRecordingRight;
    }

    detachRecordingSource();

    if (rate <= 0.0 || samples.empty())
        return;

    recordingBuffer.setSize (2, static_cast<int> (samples.size()), false, false, false);

    memcpy (recordingBuffer.getWritePointer (0), samples.data(),
            samples.size() * sizeof (float));
    memcpy (recordingBuffer.getWritePointer (1),
            channels == 2 && right.size() == samples.size() ? right.data() : samples.data(),
            samples.size() * sizeof (float));

    recordingSource = std::make_unique<juce::MemoryAudioSource> (recordingBuffer, false, false);
    transport.setSource (recordingSource.get(), 0, nullptr, rate, 2);
    transport.setPosition (cursorSeconds.load());
    recordingSourceAttached.store (true);
}

void AnalysisEngine::detachRecordingSource()
{
    /*  Same order the file reader uses: the transport lets go of the chain it was given before the
        memory under it is taken away, and MemoryAudioSource points straight at recordingBuffer. */
    transport.setSource (nullptr);
    recordingSource.reset();
    recordingSourceAttached.store (false);
}

void AnalysisEngine::play()
{
    if (mode.load() == Mode::live)
    {
        return;
    }

    if (mode.load() == Mode::file && fileLoaded.load())
    {
        transport.start();
        stateChanged.sendChangeMessage();
        return;
    }

    if (recordingLoaded.load())
    {
        attachRecordingSource();

        if (! recordingSourceAttached.load())
            return;

        transport.start();
        stateChanged.sendChangeMessage();
    }
}

void AnalysisEngine::stopPlayback()
{
    /*  Nothing played, so nothing has a position worth keeping: a transport that never ran answers
        zero, and writing that over the cursor jumped the playhead to the top of the file and re-read
        the silence there -- which is how pressing stop after a recording left the spectrum pane
        empty. */
    if (! transport.isPlaying ())
    {
        transport.stop();
        return;
    }

    /*  The transport stops but the playhead must not teleport back to the last seek: once
        isPlaying() is false, getPositionSeconds() reads cursorSeconds again. */
    auto stoppedAt = transport.getCurrentPosition();
    transport.stop();
    wasPlayingLastTick = false;   // an asked stop must not look like a finished stream to the loop
    cursorSeconds.store (stoppedAt);

    if (recordingSourceAttached.load())
        readFrameFromRecording (stoppedAt);
    else
        refreshFrameFromFile (stoppedAt);

    stateChanged.sendChangeMessage();
}

void AnalysisEngine::togglePlayback()
{
    if (transport.isPlaying())
        stopPlayback();
    else
        play();
}

bool AnalysisEngine::isTransportPlaying() const  { return transport.isPlaying(); }

void AnalysisEngine::seekTo (double seconds)
{
    seconds = juce::jlimit (0.0, jmax (0.0, fileDuration.load()), seconds);
    cursorSeconds.store (seconds);

    /*  The transport is only worth moving when it is the thing being read from: a file always has
        its reader attached, a take only once Play has put one there. */
    const auto playedFromTransport = (mode.load() == Mode::file && fileLoaded.load())
                                     || recordingSourceAttached.load();

    if (playedFromTransport)
    {
        // AudioTransportSource counts in seconds, not milliseconds.
        transport.setPosition (seconds);
        filterReset.store (true);   // the band's history belongs to where the audio just was
    }

    if (mode.load() == Mode::file && fileLoaded.load())
        refreshFrameFromFile (seconds);
    else if (! fileLoaded.load() && recordingLoaded.load())
        readFrameFromRecording (seconds);

    stateChanged.sendChangeMessage();
}

double AnalysisEngine::getPositionSeconds() const
{
    if (transport.isPlaying ()
        && (mode.load() == Mode::file || recordingSourceAttached.load()))
        return transport.getCurrentPosition ();

    return cursorSeconds.load();
}

double AnalysisEngine::getDurationSeconds() const { return fileDuration.load(); }


/*  Back to the top of the document, and running again. The start() matters: JUCE's
    AudioTransportSource notices the stream has run out inside getNextAudioBlock, on the audio
    thread, and clears its own playing flag -- so by the time this thread sees the end, the
    transport is usually already stopped rather than about to stop. */
void AnalysisEngine::rewindForLoop()
{
    transport.setPosition (0.0);
    filterReset.store (true);
    cursorSeconds.store (0.0);
    transport.start();

    if (recordingSourceAttached.load())
        readFrameFromRecording (0.0, false);
    else
        refreshFrameFromFile (0.0, false);

    stateChanged.sendChangeMessage();
}

void AnalysisEngine::followPlayhead()
{
    /*  A file and a stopped take are followed the same way; only the place the frame is read from
        differs. The microphone is not followed at all -- there the cursor is written by the capture. */
    const bool playedFromTransport = mode.load() == Mode::file || recordingSourceAttached.load();
    const auto playing = transport.isPlaying ();

    if (! playedFromTransport)
    {
        wasPlayingLastTick = false;
        return;
    }

    if (! playing)
    {
        /*  Only a run that was going a moment ago and is gone now has finished by itself; a press of
            the stop button clears this flag in stopPlayback, so looping never resurrects a playback
            the user asked to end. */
        if (loopPlayback.load() && wasPlayingLastTick)
        {
            rewindForLoop();
        }

        wasPlayingLastTick = false;
        return;
    }

    auto position = transport.getCurrentPosition ();

    if (position >= fileDuration.load() - 0.005)
    {
        if (loopPlayback.load())
            rewindForLoop();
        else
        {
            stopPlayback();
            wasPlayingLastTick = false;
            return;
        }
    }
    else
    {
        cursorSeconds.store (position);

        if (recordingSourceAttached.load())
            readFrameFromRecording (position, false);
        else
            refreshFrameFromFile (position, false);
    }

    wasPlayingLastTick = true;
}

//==============================================================================
void AnalysisEngine::playReferencePitch (int midiNote)
{
    /*  Rendered at the device rate so the note sounds at the pitch the keyboard claims,
        and away from the lock: a second of audio is far too long to build in the callback. */
    auto fresh = std::make_unique<juce::AudioBuffer<float>>();
    renderPianoTone (midiNote, deviceSampleRate.load(), *fresh);

    const juce::ScopedLock sl (pianoLock);
    pianoBuffer = std::move (fresh);
    pianoReadPos = 0;
}

//==============================================================================
void AnalysisEngine::startLive()
{
    /*  VoceVista never records onto an opened file, and a recording has to be created before the
        microphone has somewhere to go. The toolbar keeps the button off for the same reason, but
        this is the half that actually holds. */
    if (! canStartLive())
    {
        return;
    }

    /*  An opened file the user has declared modifiable becomes the take first: what the microphone
        writes on is the file's own audio, so a take that starts at the playhead replaces what
        follows it and leaves what comes before it alone. The file on disk is never touched. */
    if (fileLoaded.load() && ! convertFileToRecordingSession())
        return;

    /*  A take that has never been written on takes the layout the toolbar asks for here -- the last
        moment it can, and the same moment 录音采样率 is taken. A take that already has microphone
        audio keeps what it was made with: changing the number of stored channels under it would
        leave half of the take describing nothing, or nothing describing the second half. */
    if (! takeLayoutLatched.load())
    {
        takeChannels.store (requestedTakeChannels.load());
        takeLayoutLatched.store (true);
    }

    /*  The live clock takes cursorSeconds and fileDuration over from here on, so the file's own
        position has to be kept aside for stopLive to put back. */
    fileCursorBeforeLive = cursorSeconds.load();
    fileDurationBeforeLive = fileDuration.load();

    /*  A take starts where the green line is, VoceVista's rule: what lies before it belongs to the
        document and stays, what lies after it is dropped because the microphone is about to write
        over it. The capture is indexed in samples of the clock it is stored at -- 录音采样率, which
        is what the microphone's audio is converted to -- so a take laid at another rate leaves
        nothing that could be continued, and the document starts over. */
    auto rate = takeRate();
    auto captureRate = liveRecordingRate.load();
    int64 startSample = 0;

    {
        const juce::ScopedLock sl (recordingLock);
        auto stored = static_cast<int64> (liveRecording.size());

        if (stored > 0 && std::abs (captureRate - rate) > 0.5)
            stored = 0;

        startSample = juce::jlimit (static_cast<int64> (0), stored,
                                    static_cast<int64> (cursorSeconds.load() * jmax (1.0, rate)));
        liveRecording.resize (static_cast<size_t> (startSample));
        liveRecordingRight.resize (static_cast<size_t> (startSample));
    }

    liveRecordingRate.store (rate);
    recordingLoaded.store (false);
    captureResetPending.store (true);

    /*  The microphone is the source from here, so the take the transport may have been playing has
        to be handed back before the new capture starts writing into the same buffer. */
    transport.stop();
    detachRecordingSource();

    lastVoicedSample.store (-1);
    liveStreamStartSample.store (startSample);

    {
        const juce::ScopedLock sl (dataLock);

        /*  Recording onto a file inherits a buffer cut to that file's length, so the ceiling the
            microphone may add has to be room made for it first -- otherwise the picture loses its
            head to the ring long before the take is full. */
        const auto columnsPerSecond = effectiveAnalyzer().getSpectrogramColumnsPerSecond();
        const auto wanted = roundToInt ((static_cast<double> (startSample) / jmax (1.0, rate)
                                         + maxLiveRecordingSeconds) * columnsPerSecond) + 16;

        liveData.reserve (jmax (wanted, liveData.getCapacity()));
        liveData.truncateAfter (static_cast<double> (startSample) / jmax (1.0, rate));
    }

    liveFifo.reset (1 << 16);
    liveFifoRight.reset (1 << 16);
    spectrumAverager.reset();
    liveActive.store (true);
    mode.store (Mode::live);
    configureProcessors();
    stateChanged.sendChangeMessage();
}

void AnalysisEngine::stopLive()
{
    /*  Only a recording has anything to hand back. openWithReader and the stop button both call
        through here, and reconfiguring when nothing was live rebuilds processors that are already
        right -- and blanks the analysed frame on the way, which is what emptied the spectrum pane
        after a recording. */
    auto wasLive = mode.load() == Mode::live;
    liveActive.store (false);

    if (! wasLive)
    {
        return;
    }

    mode.store (fileLoaded.load() ? Mode::file : Mode::idle);

    if (fileLoaded.load())
    {
        /*  The recording clock had the cursor and the duration to itself while it ran; a frame read
            at that position belongs to the file, and past its end the reader answers silence -- so
            the instantaneous spectrum would be blank for a reason that has nothing to do with the
            file. Give the file its own numbers back first. */
        fileDuration.store (fileDurationBeforeLive);
        auto position = juce::jlimit (0.0, jmax (0.0, fileDurationBeforeLive), fileCursorBeforeLive);
        cursorSeconds.store (position);

        /*  A take that was being played has to let go of the transport before the file's own
            position is put back, or setPosition moves the take and the file stays where it was. */
        detachRecordingSource();
        transport.setPosition (position);

        configureProcessors();

        /*  configureProcessors blanks the analysed frame; without putting the cursor's audio back
            into it the spectrum pane stays empty until something seeks, which a stopped recording
            never does on its own. */
        if (! analysisRunning.load())
            refreshFrameFromFile (position);
    }
    else
    {
        /*  The recording is all there is now, so it has to be the source the pane reads. Left to
            itself, the frame the peak hold last published is a fraction of a second of room noise
            that had already drained most of the way down -- which is what makes a stopped recording
            look as though it never showed anything. Open it on the last frame that carried
            phonation, and keep the capture readable so clicking the recorded trace later pulls a
            spectrum out of that spot. */
        int64 stored = 0;

        {
            const juce::ScopedLock sl (recordingLock);
            stored = static_cast<int64> (liveRecording.size());
        }

        auto rate = liveRecordingRate.load();

        if (stored > 0 && rate > 0.0)
        {
            recordingLoaded.store (true);
            configureProcessors();

            auto voiced = lastVoicedSample.load();
            auto openAt = voiced > 0 ? std::min (voiced, stored) : stored;
            cursorSeconds.store (static_cast<double> (openAt) / rate);

            if (! analysisRunning.load())
                readFrameFromRecording (cursorSeconds.load());
        }
        else
        {
        }
    }

    stateChanged.sendChangeMessage();
}

//==============================================================================
void AnalysisEngine::setDocumentEditable (bool editable)
{
    if (documentEditable.load() == editable)
        return;

    documentEditable.store (editable);
    stateChanged.sendChangeMessage();
}

bool AnalysisEngine::canStartLive() const
{
    if (! documentEditable.load())
        return false;

    if (recordingSession.load())
        return true;

    /*  An opened file only takes a take at the rate the microphone's audio is stored at: startLive
        drops everything behind the playhead when the two differ, and quietly losing the audio the
        user just opened is not a thing this program does. So the rule is fixed rather than
        resampled -- the picture stays the one the analysis made. */
    return fileLoaded.load() && std::abs (fileSampleRate - takeRate()) < 0.5;
}

/*  The opened file, turned into a document the microphone may write on.

    Nothing about the file on disk changes: what the user gets is the file's own audio held in
    memory as a take, which is why the take starts out holding all of it and 保存录音为… is what
    eventually writes the result out under a name of the user's choosing.

    Returns false without touching anything when the audio cannot be read back, so a failed
    conversion can never leave a half-converted document behind. */
bool AnalysisEngine::convertFileToRecordingSession()
{
    const auto source = analysisFilePath.existsAsFile() ? analysisFilePath : currentFilePath;
    std::unique_ptr<juce::AudioFormatReader> reader (formatManager.createReaderFor (source));

    if (reader == nullptr || reader->lengthInSamples <= 0)
        return false;

    const auto rate = reader->sampleRate > 0.0 ? reader->sampleRate : appSettings.analyzer.sampleRate;
    const auto total = reader->lengthInSamples;
    const auto wantedChannels = requestedTakeChannels.load();

    /*  Left channel first, because that is the channel the analysis reads and the one every picture
        here is cut from. The second is kept only for a 立体声 take, and only when the file actually
        has a second channel -- a mono file becomes the two identical channels VoceVista's own
        stereo files are, rather than a channel of silence nobody asked for. Read in blocks so a
        long file costs one block of scratch rather than a second copy of itself. */
    const auto fileChannels = jmin (2, static_cast<int> (reader->numChannels));
    const auto keepingRight = wantedChannels == 2;

    std::vector<float> samples (static_cast<size_t> (total));
    std::vector<float> rightSamples;

    if (keepingRight)
        rightSamples.resize (static_cast<size_t> (total));

    juce::AudioBuffer<float> block (2, 8192);
    int64 done = 0;

    while (done < total)
    {
        const auto chunk = static_cast<int> (jmin (static_cast<int64> (8192), total - done));

        if (! reader->read (&block, 0, chunk, done, true, false))
            return false;

        std::copy (block.getReadPointer (0), block.getReadPointer (0) + chunk,
                   samples.begin() + static_cast<std::ptrdiff_t> (done));

        if (keepingRight)
            std::copy (block.getReadPointer (fileChannels > 1 ? 1 : 0),
                       block.getReadPointer (fileChannels > 1 ? 1 : 0) + chunk,
                       rightSamples.begin() + static_cast<std::ptrdiff_t> (done));

        done += chunk;
    }

    /*  The file side goes before the take takes over: the transport's source is detached before the
        reader it points at, and the scrub reader is what the panes ask for a frame, so both have to
        be gone first. */
    transport.stop();
    transport.setSource (nullptr);
    readerSource.reset();
    recordingSource.reset();
    recordingSourceAttached.store (false);

    {
        const juce::ScopedLock sl (scrubLock);
        scrubReader.reset();
    }

    /*  The picture is handed over rather than recomputed: those columns were cut by the same
        analysis the live path uses, and configureProcessors only re-cuts a buffer whose row count
        moved. The file's own buffer is left as a fresh one so the next open prepares it properly. */
    {
        const juce::ScopedLock sl (dataLock);
        liveData = std::move (fileData);
        fileData = SpectrogramData{};
    }

    {
        const juce::ScopedLock sl (recordingLock);
        liveRecording = std::move (samples);
        liveRecordingRight = std::move (rightSamples);
    }

    takeChannels.store (wantedChannels);
    takeLayoutLatched.store (true);

    /*  The audio the file brought in was never the microphone's, so the ceiling starts from nothing
        here too. */
    liveAppendedSamples.store (0);
    liveRecordingRate.store (rate);
    recordingLoaded.store (false);
    /*  Nothing has been written out as a take yet, so nothing counts as saved -- and the source
        file's length is deliberately not the baseline: recording from here on can leave the document
        longer or shorter than the file was, so "unsaved" has to mean "not what the last save wrote",
        never "not as long as the file it came from". */
    savedRecordingFrames.store (0);
    recordingFile = juce::File{};
    /*  The document is still the file it was made out of, and the strip says so by keeping that
        file's tab rather than adding a nameless recording beside it. The file the user opened is
        the one to name here: source may be the copy the analysis decoded into, which is a temp file
        nobody would recognise and certainly not the one a save should write back to. */
    takeOriginFile = currentFilePath.existsAsFile() ? currentFilePath : source;
    lastVoicedSample.store (-1);

    /*  The playhead stays where it was: that is where the take starts. */
    fileDuration.store (static_cast<double> (total) / jmax (1.0, rate));
    currentFilePath = juce::File{};
    analysisFilePath = juce::File{};
    fileLoaded.store (false);
    loadingFile.store (false);
    recordingSession.store (true);
    mode.store (Mode::idle);

    /*  Nothing may still be writing into the buffer that just changed hands. */
    ++offlineGeneration;
    offlinePending.store (false);

    return true;
}

//==============================================================================
void AnalysisEngine::setRequestedTakeChannels (int channels)
{
    requestedTakeChannels.store (channels == 2 ? 2 : 1);
}

void AnalysisEngine::createNewRecording()
{
    /*  A fresh document starts empty, and empty means there is nothing for stopLive to hand back,
        so the capture goes before it is asked -- otherwise the last recording would open as this
        one's and the record button would appear to have added nothing. */
    recordingSession.store (false);
    savedRecordingFrames.store (0);
    recordingFile = juce::File{};
    takeOriginFile = juce::File{};
    recordingLoaded.store (false);
    detachRecordingSource();

    {
        const juce::ScopedLock sl (recordingLock);
        liveRecording.clear();
        liveRecordingRight.clear();
    }

    liveAppendedSamples.store (0);   // nothing the microphone added is left for the ceiling to count

    stopLive();
    closeFile();   // also retires an analysis pass over whatever file was on screen

    lastVoicedSample.store (-1);
    liveRecordingRate.store (takeRate());
    /*  Nothing has been recorded onto this take yet, so the 立体声 / 单声道 choice is still open:
        it is taken the first time the microphone writes, below. */
    takeLayoutLatched.store (false);
    cursorSeconds.store (0.0);
    fileDuration.store (0.0);
    mode.store (Mode::idle);

    {
        const juce::ScopedLock sl (dataLock);
        liveData.clear();
    }

    configureProcessors();
    recordingSession.store (true);
    documentEditable.store (true);   // a take the user made is theirs to write on from the start
    stateChanged.sendChangeMessage();
}

void AnalysisEngine::setMarkerStartAtCursor()
{
    markerStartSeconds.store (cursorSeconds.load());
    stateChanged.sendChangeMessage();
}

void AnalysisEngine::setMarkerEndAtCursor()
{
    markerEndSeconds.store (cursorSeconds.load());
    stateChanged.sendChangeMessage();
}

void AnalysisEngine::clearMarkers()
{
    markerStartSeconds.store (noMarker);
    markerEndSeconds.store (noMarker);
    stateChanged.sendChangeMessage();
}

/*  The marked span, written out beside its source and handed back for the caller to open.

    It is the left channel that goes over, because that is the channel the analysis reads and the
    one every writer here produces -- putting the right half in would make a file whose spectrum
    pane and its own audio disagree.

    The name carries the span it came from, because a tab that reads like the take it was cut from
    is the only place this file says what it is; and the name is stepped past anything already
    there, since the usual way to use this is to cut several regions out of one take. */
juce::File AnalysisEngine::copyRegionToNewFile (juce::String& error)
{
    error = {};

    if (! hasRegion())
    {
        error = "还没有完整的区域：先放好区域开始和区域结束两个标记。"_u8;
        return {};
    }

    if (! fileLoaded.load())
    {
        error = "区域标记只对着打开的文件有意义：屏幕上现在没有可以复制的文件。"_u8;
        return {};
    }

    const auto source = analysisFilePath.existsAsFile() ? analysisFilePath : currentFilePath;
    std::unique_ptr<juce::AudioFormatReader> reader (formatManager.createReaderFor (source));

    if (reader == nullptr)
    {
        error = "这份文件重新打开时读不出来了。"_u8;
        return {};
    }

    const auto rate = reader->sampleRate;
    const auto first = juce::jlimit (static_cast<int64> (0), reader->lengthInSamples,
                                     static_cast<int64> (getMarkerStart() * rate));
    const auto last = juce::jlimit (first + 1, reader->lengthInSamples,
                                    static_cast<int64> (getMarkerEnd() * rate));
    const auto count = static_cast<int> (last - first);

    juce::AudioBuffer<float> block (2, count);

    if (! reader->read (&block, 0, count, first, true, false))
    {
        error = "这一段读不出来：文件可能在别处被改动过了。"_u8;
        return {};
    }

    std::vector<float> samples (static_cast<size_t> (count));
    std::copy (block.getReadPointer (0), block.getReadPointer (0) + count, samples.begin());

    /*  The name says where the copy came from, because a tab that reads like the take it was cut
        from is the only place this file says what it is. "区域" goes through the tables like every
        other word on screen -- the spaces around it are added here rather than put in the key, so
        the key is a plain word the mapping file can hold. */
    const auto stem = currentFilePath.getFileNameWithoutExtension()
                        + " " + "区域"_u8 + " "
                        + juce::String (getMarkerStart(), 2) + "-"
                        + juce::String (getMarkerEnd(), 2) + "s";

    auto folder = currentFilePath.getParentDirectory().isDirectory() ? currentFilePath.getParentDirectory()
                                                                     : source.getParentDirectory();
    auto dest = folder.getChildFile (stem + ".wav");

    for (int n = 2; dest.exists(); ++n)
        dest = folder.getChildFile (stem + " (" + juce::String (n) + ").wav");

    /*  A copied region is one channel: it was read from the channel the picture is cut from, and
        the new file is a slice of that, not a remix of the document it came out of. */
    const float* oneChannel[] = { samples.data() };

    if (auto writeError = writeRecording (oneChannel, 1, count, rate, dest, formatManager);
        ! writeError.isEmpty())
    {
        error = writeError;
        return {};
    }

    /*  The region is spent once it has been copied: leaving the marks on would shade the new file
        from end to end and invite a copy of a copy. */
    clearMarkers();

    return dest;
}

//==============================================================================
void AnalysisEngine::selectRange (double startSeconds, double endSeconds)
{
    const auto duration = jmax (0.0, getDurationSeconds());
    const auto first = juce::jlimit (0.0, duration, startSeconds);
    const auto last  = juce::jlimit (first, duration, endSeconds);

    markerStartSeconds.store (first);
    markerEndSeconds.store (last);
    stateChanged.sendChangeMessage();
}

void AnalysisEngine::selectAll()
{
    selectRange (0.0, getDurationSeconds());
}

bool AnalysisEngine::canEditAudio() const
{
    if (! documentEditable.load() || mode.load() == Mode::live)
        return false;

    return recordingSession.load() || fileLoaded.load();
}

bool AnalysisEngine::canCopyRegion() const
{
    return hasRegion() && getDurationSeconds() > 0.0
           && (recordingSession.load() || fileLoaded.load());
}

/*  The span, read from wherever the document's audio actually lives.

    A take answers out of memory and an opened file out of its reader, and neither is written to --
    which is what lets 复制 work on a read-only document. */
bool AnalysisEngine::readRegion (double startSeconds, double endSeconds,
                                 std::vector<float>& out, double& rate)
{
    out.clear();
    rate = 0.0;

    if (recordingSession.load())
    {
        const juce::ScopedLock sl (recordingLock);
        const auto r = liveRecordingRate.load();

        if (r <= 0.0 || liveRecording.empty())
            return false;

        const auto stored = static_cast<int64> (liveRecording.size());
        const auto first  = juce::jlimit (static_cast<int64> (0), stored, static_cast<int64> (startSeconds * r));
        const auto last   = juce::jlimit (first, stored, static_cast<int64> (endSeconds * r));

        if (last <= first)
            return false;

        out.assign (liveRecording.begin() + static_cast<std::ptrdiff_t> (first),
                    liveRecording.begin() + static_cast<std::ptrdiff_t> (last));
        rate = r;
        return true;
    }

    if (! fileLoaded.load())
        return false;

    const auto source = analysisFilePath.existsAsFile() ? analysisFilePath : currentFilePath;
    std::unique_ptr<juce::AudioFormatReader> reader (formatManager.createReaderFor (source));

    if (reader == nullptr || reader->lengthInSamples <= 0)
        return false;

    const auto r = reader->sampleRate;
    const auto first = juce::jlimit (static_cast<int64> (0), reader->lengthInSamples,
                                     static_cast<int64> (startSeconds * r));
    const auto last  = juce::jlimit (first, reader->lengthInSamples,
                                     static_cast<int64> (endSeconds * r));
    const auto count = static_cast<int> (last - first);

    if (count <= 0)
        return false;

    juce::AudioBuffer<float> block (2, count);

    if (! reader->read (&block, 0, count, first, true, false))
        return false;

    out.assign (block.getReadPointer (0), block.getReadPointer (0) + count);
    rate = r;
    return true;
}

bool AnalysisEngine::ensureEditableTake()
{
    if (mode.load() == Mode::live)
        return false;

    if (recordingSession.load())
        return true;

    if (! fileLoaded.load())
        return false;

    return convertFileToRecordingSession();
}

/*  What every edit leaves behind.

    The transport was handed a copy of the take when Play was pressed and that copy is now the wrong
    length, so it has to go; the markers were laid on a timeline that no longer exists; and the
    columns on screen were cut from audio that is not there any more, so they are asked for again
    rather than patched -- an edit can shorten, lengthen or shift everything after it. */
void AnalysisEngine::finishEdit()
{
    transport.stop();
    detachRecordingSource();

    const auto rate = jmax (1.0, liveRecordingRate.load());
    int64 stored = 0;

    {
        const juce::ScopedLock sl (recordingLock);
        stored = static_cast<int64> (liveRecording.size());
    }

    fileDuration.store (static_cast<double> (stored) / rate);
    cursorSeconds.store (juce::jlimit (0.0, fileDuration.load(), cursorSeconds.load()));
    lastVoicedSample.store (-1);

    clearMarkers();

    rebuildPending.store (true);
    stateChanged.sendChangeMessage();
}

/*  The edited take, cut into columns again.

    It runs on the analysis thread because it costs what a pass over the same audio costs, and the
    microphone is not running while an edit is in the user's hands -- liveActive is off, so the
    worker has nothing else to be doing. */
void AnalysisEngine::rebuildTakePicture()
{
    std::vector<float> snapshot;

    {
        const juce::ScopedLock sl (recordingLock);
        snapshot = liveRecording;
    }

    const auto rate = liveRecordingRate.load();

    if (rate <= 0.0)
        return;

    /*  recordingLoaded is what makes effectiveAnalyzer() answer the take's own rate, and the
        columns have to be cut at the rate their samples were captured at. */
    recordingLoaded.store (true);
    configureProcessors();

    {
        const juce::ScopedLock sl (dataLock);

        /*  The buffer may have come from an opened file, where it was cut to that file's own length.
            A take that has grown past it -- 粘贴 is exactly that -- would have its oldest columns
            overwritten and the head of the picture would go black while the audio stayed there. */
        const auto columnsPerSecond = effectiveAnalyzer().getSpectrogramColumnsPerSecond();
        const auto wanted = roundToInt (static_cast<double> (snapshot.size()) / rate * columnsPerSecond) + 16;

        liveData.reserve (jmax (wanted, liveData.getCapacity()));
        liveData.clear();
    }

    resetStreamCounters (0);

    /*  Never more than the history can hold behind a full FFT window: appendHistory throws away
        what falls out of the ring, so a block bigger than that budget discarded samples no column
        had been taken from yet -- which is what blacked out the head of an edited take. */
    const auto chunk = static_cast<size_t> (jmax (spectrogramStft.getFftSize(),
                                                  static_cast<int> (history.size()) - spectrogramStft.getFftSize()));

    for (size_t done = 0; done < snapshot.size(); done += chunk)
    {
        const auto n = static_cast<int> (std::min (chunk, snapshot.size() - done));
        appendHistory (snapshot.data() + done, n);
        emitPendingColumns (false);
    }

    if (! analysisRunning.load())
        readFrameFromRecording (cursorSeconds.load());

    stateChanged.sendChangeMessage();
}

juce::String AnalysisEngine::copySelection()
{
    if (! hasRegion())
        return "还没有完整的区域：先放好区域开始和区域结束两个标记。"_u8;

    std::vector<float> samples;
    double rate = 0.0;

    if (! readRegion (getMarkerStart(), getMarkerEnd(), samples, rate))
        return "这一段读不出来：文件可能在别处被改动过了。"_u8;

    clipboardSamples = std::move (samples);
    clipboardRate.store (rate);
    stateChanged.sendChangeMessage();

    return {};
}

juce::String AnalysisEngine::cutSelection()
{
    if (auto error = copySelection(); ! error.isEmpty())
        return error;

    return deleteSelection();
}

juce::String AnalysisEngine::pasteAtCursor()
{
    if (clipboardSamples.empty())
        return "剪贴板里没有音频：先复制或剪切一段。"_u8;

    if (! canEditAudio())
        return "这份文档现在是只读的：先在编辑与标记菜单里把它改成可修改。"_u8;

    if (! ensureEditableTake())
        return "这份文件读不回内存，改不了。"_u8;

    const auto rate = liveRecordingRate.load();

    /*  Fixed rule rather than a resample: a paste that quietly changed the rate would leave the
        document sounding right and its picture cut at the wrong spacing. */
    if (std::abs (clipboardRate.load() - rate) > 0.5)
        return "剪贴板里的音频采样率与这份文档不同，不能直接粘贴。"_u8;

    {
        const juce::ScopedLock sl (recordingLock);
        const auto stored = static_cast<int64> (liveRecording.size());
        const auto at = juce::jlimit (static_cast<int64> (0), stored,
                                      static_cast<int64> (cursorSeconds.load() * rate));

        liveRecording.insert (liveRecording.begin() + static_cast<std::ptrdiff_t> (at),
                              clipboardSamples.begin(), clipboardSamples.end());

        /*  The clipboard holds one channel -- 复制 reads the first channel, which is the one the
            picture is cut from -- so a 立体声 take gets the same audio in both halves. The
            alternative, leaving the second channel alone, would put the two out of step by the
            length of the paste, and a file whose channels are different lengths is not a file. */
        if (takeChannels.load() == 2)
            liveRecordingRight.insert (liveRecordingRight.begin() + static_cast<std::ptrdiff_t> (at),
                                       clipboardSamples.begin(), clipboardSamples.end());

        cursorSeconds.store (static_cast<double> (at) / jmax (1.0, rate));
    }

    finishEdit();
    return {};
}

juce::String AnalysisEngine::deleteSelection()
{
    if (! hasRegion())
        return "还没有完整的区域：先放好区域开始和区域结束两个标记。"_u8;

    if (! canEditAudio())
        return "这份文档现在是只读的：先在编辑与标记菜单里把它改成可修改。"_u8;

    if (! ensureEditableTake())
        return "这份文件读不回内存，改不了。"_u8;

    const auto rate = liveRecordingRate.load();

    {
        const juce::ScopedLock sl (recordingLock);
        const auto stored = static_cast<int64> (liveRecording.size());
        const auto first  = juce::jlimit (static_cast<int64> (0), stored,
                                          static_cast<int64> (getMarkerStart() * rate));
        const auto last   = juce::jlimit (first, stored,
                                          static_cast<int64> (getMarkerEnd() * rate));

        if (last > first)
        {
            /*  A cut in time is the same cut in every channel of the take. */
            const auto from = static_cast<std::ptrdiff_t> (first);
            const auto to   = static_cast<std::ptrdiff_t> (last);

            liveRecording.erase (liveRecording.begin() + from, liveRecording.begin() + to);

            if (takeChannels.load() == 2)
                liveRecordingRight.erase (liveRecordingRight.begin() + from,
                                          liveRecordingRight.begin() + to);
        }

        cursorSeconds.store (static_cast<double> (first) / jmax (1.0, rate));
    }

    finishEdit();
    return {};
}

juce::String AnalysisEngine::deleteAllAudio()
{
    if (! canEditAudio())
        return "这份文档现在是只读的：先在编辑与标记菜单里把它改成可修改。"_u8;

    if (! ensureEditableTake())
        return "这份文件读不回内存，改不了。"_u8;

    {
        const juce::ScopedLock sl (recordingLock);
        liveRecording.clear();
        liveRecordingRight.clear();
    }

    cursorSeconds.store (0.0);
    finishEdit();
    return {};
}

juce::String AnalysisEngine::cropToSelection()
{
    if (! hasRegion())
        return "还没有完整的区域：先放好区域开始和区域结束两个标记。"_u8;

    if (! canEditAudio())
        return "这份文档现在是只读的：先在编辑与标记菜单里把它改成可修改。"_u8;

    if (! ensureEditableTake())
        return "这份文件读不回内存，改不了。"_u8;

    const auto rate = liveRecordingRate.load();

    {
        const juce::ScopedLock sl (recordingLock);
        const auto stored = static_cast<int64> (liveRecording.size());
        const auto first  = juce::jlimit (static_cast<int64> (0), stored,
                                          static_cast<int64> (getMarkerStart() * rate));
        const auto last   = juce::jlimit (first, stored,
                                          static_cast<int64> (getMarkerEnd() * rate));

        std::vector<float> kept (liveRecording.begin() + static_cast<std::ptrdiff_t> (first),
                                 liveRecording.begin() + static_cast<std::ptrdiff_t> (last));
        liveRecording.swap (kept);

        if (takeChannels.load() == 2)
        {
            std::vector<float> keptRight (liveRecordingRight.begin() + static_cast<std::ptrdiff_t> (first),
                                          liveRecordingRight.begin() + static_cast<std::ptrdiff_t> (last));
            liveRecordingRight.swap (keptRight);
        }
    }

    cursorSeconds.store (0.0);
    finishEdit();
    return {};
}

bool AnalysisEngine::hasRecordingAudio() const{
    const juce::ScopedLock sl (recordingLock);
    return recordingSession.load() && ! liveRecording.empty();
}

double AnalysisEngine::getRecordingSeconds() const
{
    const juce::ScopedLock sl (recordingLock);
    auto rate = liveRecordingRate.load();

    return rate > 0.0 ? static_cast<double> (liveRecording.size()) / rate : 0.0;
}

bool AnalysisEngine::hasUnsavedRecording() const
{
    const juce::ScopedLock sl (recordingLock);
    return recordingSession.load() && liveRecording.size() != savedRecordingFrames.load();
}

void AnalysisEngine::closeRecording()
{
    /*  stopLive keeps a stopped capture so the spectrum pane still has audio to read; closing the
        document asks for the opposite, so the capture goes as soon as the microphone has stopped
        feeding it -- and closeFile leaves nothing that the record button could point at. */
    stopLive();

    recordingSession.store (false);
    recordingLoaded.store (false);
    savedRecordingFrames.store (0);
    lastVoicedSample.store (-1);
    liveRecordingRate.store (0.0);
    recordingFile = juce::File{};
    takeOriginFile = juce::File{};

    {
        const juce::ScopedLock sl (recordingLock);
        liveRecording.clear();
        liveRecordingRight.clear();
    }

    liveAppendedSamples.store (0);   // nothing the microphone added is left for the ceiling to count

    /*  A recording's columns are the live ones, and closeFile only puts away the file's, so without
        this the long-time picture of the recording that just closed keeps painting. */
    {
        const juce::ScopedLock sl (dataLock);
        liveData.clear();
    }

    closeFile();
}

bool AnalysisEngine::stashRecordingSession()
{
    if (! recordingSession.load())
        return false;

    if (liveActive.load())
        stopLive();

    auto stash = std::make_unique<StashedRecording>();

    {
        const juce::ScopedLock sl (recordingLock);
        stash->samples = std::move (liveRecording);
        stash->right = std::move (liveRecordingRight);
        liveRecording.clear();
        liveRecordingRight.clear();
    }

    {
        const juce::ScopedLock sl (dataLock);
        stash->data = std::move (liveData);
        liveData = SpectrogramData{};
    }

    stash->rate = liveRecordingRate.load();
    stash->cursor = cursorSeconds.load();
    stash->duration = fileDuration.load();
    stash->markerStart = markerStartSeconds.load();
    stash->markerEnd = markerEndSeconds.load();
    stash->channels = takeChannels.load();
    stash->layoutLatched = takeLayoutLatched.load();
    stash->savedFrames = savedRecordingFrames.load();
    stash->appendedSamples = liveAppendedSamples.load();
    stash->lastVoiced = lastVoicedSample.load();
    stash->streamStart = liveStreamStartSample.load();
    stash->recordingFile = recordingFile;
    stash->takeOriginFile = takeOriginFile;
    stash->editable = documentEditable.load();

    liveActive.store (false);
    recordingSession.store (false);
    recordingLoaded.store (false);
    recordingFile = juce::File{};
    takeOriginFile = juce::File{};
    savedRecordingFrames.store (0);
    liveAppendedSamples.store (0);
    lastVoicedSample.store (-1);
    liveRecordingRate.store (0.0);
    documentEditable.store (false);
    fileLoaded.store (false);
    loadingFile.store (false);
    currentFilePath = juce::File{};
    analysisFilePath = juce::File{};
    mode.store (Mode::idle);
    transport.stop();
    transport.setSource (nullptr);
    readerSource.reset();
    recordingSource.reset();
    recordingSourceAttached.store (false);

    {
        const juce::ScopedLock sl (scrubLock);
        scrubReader.reset();
    }

    {
        const juce::ScopedLock sl (frameLock);
        currentSpectrum.clear();
        currentSpectrum.insertMultiple (0, -120.0f, analysisRows);
        currentPitch = {};
    }

    cursorSeconds.store (0.0);
    fileDuration.store (0.0);
    clearMarkers();

    stashedRecording = std::move (stash);
    stateChanged.sendChangeMessage();
    return true;
}

bool AnalysisEngine::restoreStashedRecording()
{
    if (stashedRecording == nullptr)
        return false;

    auto stash = std::move (stashedRecording);

    storePassFor (currentFilePath);
    offlinePending.store (false);
    ++offlineGeneration;

    transport.stop();
    transport.setSource (nullptr);
    readerSource.reset();
    recordingSource.reset();
    recordingSourceAttached.store (false);

    {
        const juce::ScopedLock sl (scrubLock);
        scrubReader.reset();
    }

    {
        const juce::ScopedLock sl (dataLock);
        fileData.clear();
        liveData = std::move (stash->data);
    }

    {
        const juce::ScopedLock sl (recordingLock);
        liveRecording = std::move (stash->samples);
        liveRecordingRight = std::move (stash->right);
    }

    liveRecordingRate.store (stash->rate);
    takeChannels.store (stash->channels);
    takeLayoutLatched.store (stash->layoutLatched);
    savedRecordingFrames.store (stash->savedFrames);
    liveAppendedSamples.store (stash->appendedSamples);
    lastVoicedSample.store (stash->lastVoiced);
    liveStreamStartSample.store (stash->streamStart);
    recordingFile = stash->recordingFile;
    takeOriginFile = stash->takeOriginFile;
    documentEditable.store (stash->editable);
    recordingSession.store (true);
    recordingLoaded.store (true);
    liveActive.store (false);
    currentFilePath = juce::File{};
    analysisFilePath = juce::File{};
    fileLoaded.store (false);
    loadingFile.store (false);
    cursorSeconds.store (stash->cursor);
    fileDuration.store (stash->duration);
    markerStartSeconds.store (stash->markerStart);
    markerEndSeconds.store (stash->markerEnd);
    mode.store (Mode::idle);
    configureProcessors();

    if (! stash->samples.empty())
        readFrameFromRecording (stash->cursor);

    stateChanged.sendChangeMessage();
    return true;
}

void AnalysisEngine::discardStashedRecording()
{
    if (stashedRecording == nullptr)
        return;

    stashedRecording.reset();
    stateChanged.sendChangeMessage();
}

bool AnalysisEngine::hasUnsavedStashedRecording() const
{
    return stashedRecording != nullptr
        && stashedRecording->samples.size() != stashedRecording->savedFrames;
}

double AnalysisEngine::getStashedRecordingSeconds() const
{
    if (stashedRecording == nullptr || ! (stashedRecording->rate > 0.0))
        return 0.0;

    return static_cast<double> (stashedRecording->samples.size()) / stashedRecording->rate;
}

juce::String AnalysisEngine::saveRecordingTo (const juce::File& dest)
{
    std::vector<float> snapshot, right;
    auto rate = liveRecordingRate.load();
    const auto channels = takeChannels.load();

    {
        const juce::ScopedLock sl (recordingLock);

        if (! recordingSession.load() || liveRecording.empty())
            return "没有可保存的录音：先在 File 菜单里新建录音文件，按下录音，说几句，再停止。"_u8;

        /*  A recording that is still running keeps growing behind this lock, so the file gets the
            copy of what the microphone had handed over up to the moment save was asked for. */
        snapshot = liveRecording;
        right = liveRecordingRight;
    }

    if (! (rate > 0.0))
        rate = deviceSampleRate.load();

    /*  The second channel only goes into the file if it is the length it should be; a take that
        somehow lost its other half is written as that one channel twice rather than as a file whose
        two channels end at different times. */
    const float* channelData[] = { snapshot.data(),
                                   channels == 2 && right.size() == snapshot.size()
                                       ? right.data() : snapshot.data() };

    juce::MouseCursor::showWaitCursor();
    auto error = writeRecording (channelData, channels == 2 ? 2 : 1,
                                 static_cast<int> (snapshot.size()), rate, dest, formatManager);
    juce::MouseCursor::hideWaitCursor();

    if (error.isEmpty())
    {
        savedRecordingFrames.store (snapshot.size());
        recordingFile = dest;
        stateChanged.sendChangeMessage();
    }

    return error;
}

juce::File AnalysisEngine::getDocumentFile() const
{
    if (recordingFile.existsAsFile())
        return recordingFile;

    if (takeOriginFile.existsAsFile())
        return takeOriginFile;

    return currentFilePath;
}

juce::String AnalysisEngine::saveCopyTo (const juce::File& dest)
{
    if (recordingSession.load())
        return saveRecordingTo (dest);

    if (! fileLoaded.load())
        return "屏幕上没有可以另存为的音频：先打开一个文件，或者新建录音文件。"_u8;

    /*  The decoded copy is what the panes are drawn from, and it is the one thing guaranteed to be
        readable by the writers here: an m4a that came through Media Foundation lives in it as PCM. */
    const auto source = analysisFilePath.existsAsFile() ? analysisFilePath : currentFilePath;

    juce::MouseCursor::showWaitCursor();
    const auto error = writeMonoCopy (source, dest, formatManager);
    juce::MouseCursor::hideWaitCursor();

    return error;
}

//==============================================================================
void AnalysisEngine::refreshFrameFromFile (double seconds, bool restartAveraging)
{
    const juce::ScopedLock sl (scrubLock);

    if (scrubReader == nullptr || scrubReader->sampleRate <= 0.0)
        return;

    auto needed = spectrumStft.getAnalysisLength();
    auto endSample = static_cast<int64> (seconds * scrubReader->sampleRate);
    auto start = std::max (static_cast<int64> (0), endSample - needed);
    auto toRead = std::min (static_cast<int64> (needed), endSample > 0 ? endSample : needed);

    if (toRead <= 0)
        return;

    juce::AudioBuffer<float> window (1, needed);

    if (! readAudibleWindow (*scrubReader, window, static_cast<int> (start), static_cast<int> (toRead)))
        return;

    auto pitchSize = pitchDetector.getWindowSize();
    juce::AudioBuffer<float> pitchBuf (1, pitchSize);

    auto pitchStart = std::max (static_cast<int64> (0), endSample - pitchSize);
    auto pitchRead = std::min (static_cast<int64> (pitchSize), endSample > 0 ? endSample : pitchSize);

    const float* pitchWindow = nullptr;

    if (pitchRead > 0 && readAudibleWindow (*scrubReader, pitchBuf, static_cast<int> (pitchStart),
                                            static_cast<int> (pitchRead)))
        pitchWindow = pitchBuf.getReadPointer (0);

    publishStoredFrame (window.getReadPointer (0), pitchWindow, restartAveraging);
}

void AnalysisEngine::publishStoredFrame (const float* spectrumWindow, const float* pitchWindow,
                                         bool restartAveraging)
{
    std::vector<float> dB (static_cast<size_t> (spectrumStft.getNumBins()));
    spectrumStft.process (spectrumWindow, dB.data());

    std::vector<float> rows (static_cast<size_t> (analysisRows));
    spectrumRows.apply (dB.data(), rows.data());

    std::vector<float> averaged (static_cast<size_t> (analysisRows));

    // A cursor jump is a re-read, not a new moment in time: without the reset the running
    // average keeps blending the previous position in, so clicking twice shows a spectrum
    // louder than the audio at either spot. Continuous playback does blend, which is the
    // averaging the settings ask for.
    if (restartAveraging)
        spectrumAverager.reset();

    spectrumAverager.process (rows.data(), averaged.data(), analysisRows);

    PitchResult pitch;

    if (pitchWindow != nullptr)
        pitch = pitchDetector.process (pitchWindow);

    const juce::ScopedLock fl (frameLock);
    currentSpectrum.clear();
    currentSpectrum.insertMultiple (0, 0.0f, analysisRows);
    std::copy (averaged.data(), averaged.data() + analysisRows, currentSpectrum.data());
    currentPitch = pitch;
}

void AnalysisEngine::readFrameFromRecording (double seconds, bool restartAveraging)
{
    const juce::ScopedLock sl (recordingLock);

    if (! recordingLoaded.load() || liveRecordingRate.load() <= 0.0 || liveRecording.empty())
        return;

    auto* stored = liveRecording.data();
    auto numStored = static_cast<int64> (liveRecording.size());
    auto endSample = juce::jlimit (static_cast<int64> (1), numStored,
                                   static_cast<int64> (seconds * liveRecordingRate.load()));

    /*  The window ends at the cursor, so the first frames of a capture reach left of sample zero and
        are padded there -- the same placement the stored columns use, which keeps this pane and the
        long-term trace reading the same audio at the same time. */
    auto place = [stored, numStored, endSample] (juce::AudioBuffer<float>& dest)
    {
        auto needed = dest.getNumSamples();
        auto start = std::max (static_cast<int64> (0), endSample - needed);
        auto toCopy = static_cast<size_t> (endSample - start);

        std::memcpy (dest.getWritePointer (0) + (needed - static_cast<int64> (toCopy)),
                     stored + start, sizeof (float) * toCopy);
    };

    juce::AudioBuffer<float> window (1, spectrumStft.getAnalysisLength());
    window.clear();
    place (window);

    juce::AudioBuffer<float> pitchBuf (1, pitchDetector.getWindowSize());
    pitchBuf.clear();
    place (pitchBuf);

    publishStoredFrame (window.getReadPointer (0), pitchBuf.getReadPointer (0), restartAveraging);
}

//==============================================================================
std::vector<AnalysisEngine::InputDeviceInfo> AnalysisEngine::getInputDevices()
{
    std::vector<InputDeviceInfo> devices;

   #if JUCE_ANDROID
    /*  Android 的 AudioManager.getDevices(INPUTS) 会把通话、remote submix、FM tuner 这些
        不是麦克风的 source 也列出来，内置麦克风还可能同名出现两条（不同 device id）。手机上只
        留真正的采集设备并按名字去重；蓝牙 telephony 耳机本身是可用麦克风，不能按 " telephony" 后缀误杀。 */
    const auto isNotAMicrophone = [] (const juce::String& name)
    {
        static const char* const unwanted[] =
        {
            " remote submix", " echo reference", " FM tuner", " TV tuner",
            " BLE broadcast", " BLE speaker", " built-in speaker", " built-in speaker safe",
            " built-in earphone speaker", " wired headphones", " HDMI",
            " HDMI audio return channel", " HDMI eARC", " DOCK", " FM"
        };

        for (auto* suffix : unwanted)
            if (name.endsWithIgnoreCase (juce::String::fromUTF8 (suffix)))
                return true;

        return name.endsWithIgnoreCase (" telephony")
                 && ! name.containsIgnoreCase ("Bluetooth device typically used for telephony");
    };

    juce::StringArray seen;
   #endif

    for (auto* type : deviceManager.getAvailableDeviceTypes())
    {
        for (const auto& name : type->getDeviceNames (true))
        {
           #if JUCE_ANDROID
            if (isNotAMicrophone (name) || seen.contains (name))
                continue;

            seen.add (name);
           #endif

            devices.push_back ({ name, type->getTypeName(), type->getTypeName() + " – "_u8 + name });
        }
    }

    return devices;
}

AnalysisEngine::InputDeviceInfo AnalysisEngine::getCurrentInputDevice()
{
    juce::AudioDeviceManager::AudioDeviceSetup setup;
    deviceManager.getAudioDeviceSetup (setup);

   #if JUCE_ANDROID
    const auto inputOpen = deviceManager.getCurrentAudioDevice() != nullptr
                            && deviceManager.getCurrentAudioDevice()->getActiveInputChannels().countNumberOfSetBits() > 0;

    if (! inputOpen && preferredInputDeviceName.isNotEmpty())
        return { preferredInputDeviceName,
                 preferredInputDeviceType.isNotEmpty() ? preferredInputDeviceType
                                                       : deviceManager.getCurrentAudioDeviceType(),
                 {} };
   #endif

    return { setup.inputDeviceName, deviceManager.getCurrentAudioDeviceType(), {} };
}

juce::String AnalysisEngine::setInputDevice (const juce::String& typeName, const juce::String& deviceName)
{
   #if JUCE_ANDROID
    preferredInputDeviceType = typeName;
    preferredInputDeviceName = deviceName;

    /*  Before the microphone permission is granted the device is opened output-only; remember the
        choice and let enableInputDevice() apply it when the input is opened. */
    if (auto* device = deviceManager.getCurrentAudioDevice())
        if (device->getActiveInputChannels().countNumberOfSetBits() == 0)
            return {};
   #endif

    /*  Names are only unique inside one device type, so a capture device that lives under WASAPI
        while the speakers run on DirectSound needs the type moved first. The type switch reopens
        with that type's own defaults, which is why the output name is carried over afterwards. */
    auto outputName = deviceManager.getAudioDeviceSetup().outputDeviceName;

    if (deviceManager.getCurrentAudioDeviceType() != typeName)
        deviceManager.setCurrentAudioDeviceType (typeName, true);

    juce::AudioDeviceManager::AudioDeviceSetup setup;
    deviceManager.getAudioDeviceSetup (setup);
    setup.inputDeviceName = deviceName;

    if (auto* type = deviceManager.getCurrentDeviceTypeObject();
        type != nullptr && type->getDeviceNames (false).contains (outputName))
        setup.outputDeviceName = outputName;

    return deviceManager.setAudioDeviceSetup (setup, true);
}

void AnalysisEngine::setPlaybackGain (double gain)
{
    transport.setGain (static_cast<float> (juce::jlimit (0.0, 2.0, gain)));
    appSettings.playbackGain = gain;
}

double AnalysisEngine::getPlaybackGain() const  { return transport.getGain(); }

//==============================================================================
double AnalysisEngine::getFilterLowHz (int index) const
{
    return index >= 0 && index < filterCount.load() ? filterLowHz[index].load() : 0.0;
}

double AnalysisEngine::getFilterHighHz (int index) const
{
    return index >= 0 && index < filterCount.load() ? filterHighHz[index].load() : 0.0;
}

bool AnalysisEngine::isFilterOn (int index) const
{
    return index >= 0 && index < filterCount.load() && filterOn[index].load();
}

void AnalysisEngine::addFilter (double lowHz, double highHz)
{
    const auto index = filterCount.load();

    if (index >= maxPlaybackFilters)
        return;

    filterLowHz[index].store (lowHz);
    filterHighHz[index].store (highHz);
    filterOn[index].store (true);
    filterCount.store (index + 1);
    filterRebuild.store (true);

    /*  A band appearing or disappearing changes what the two panes veil, and only the long-term view
        repaints itself while the pointer is on it -- so the change is announced. Dragging an edge is
        deliberately not: that runs sixty times a second and the panes already keep up. */
    stateChanged.sendChangeMessage();
}

void AnalysisEngine::setFilterRange (int index, double lowHz, double highHz)
{
    if (index < 0 || index >= filterCount.load())
        return;

    filterLowHz[index].store (lowHz);
    filterHighHz[index].store (highHz);
    filterRebuild.store (true);
}

void AnalysisEngine::setFilterOn (int index, bool on)
{
    if (index < 0 || index >= filterCount.load())
        return;

    filterOn[index].store (on);
    filterReset.store (true);   // a band that comes back starts from silence, not from last time's
    stateChanged.sendChangeMessage();
}

/*  The count comes down before the vacated slot is emptied, because the callback only ever walks
    as far as the count: done the other way it would meet a band of no width for a block and mute the
    whole playback for that one block. */
void AnalysisEngine::removeFilter (int index)
{
    const auto count = filterCount.load();

    if (index < 0 || index >= count)
        return;

    for (int i = index; i < count - 1; ++i)
    {
        filterLowHz[i].store (filterLowHz[i + 1].load());
        filterHighHz[i].store (filterHighHz[i + 1].load());
        filterOn[i].store (filterOn[i + 1].load());
    }

    filterCount.store (count - 1);

    filterLowHz[count - 1].store (0.0);
    filterHighHz[count - 1].store (0.0);
    filterOn[count - 1].store (false);

    filterRebuild.store (true);
    filterReset.store (true);
    stateChanged.sendChangeMessage();
}

void AnalysisEngine::clearFilters()
{
    filterCount.store (0);

    for (int i = 0; i < maxPlaybackFilters; ++i)
    {
        filterLowHz[i].store (0.0);
        filterHighHz[i].store (0.0);
        filterOn[i].store (false);
    }

    filterReset.store (true);
    stateChanged.sendChangeMessage();
}

/*  Answered on the axis's own 0..1 scale rather than in hertz, because the two panes this feeds lay
    their frequency axis out differently -- the long-term view runs it upward, the spectrum pane
    sideways -- and both already know how to turn that into pixels. Edges are clamped to the display
    range: a band reaching above what the axis shows simply has nothing to veil up there. */
juce::Array<juce::Range<float>> AnalysisEngine::passingFrequencyBands() const
{
    juce::Array<juce::Range<float>> bands;

    for (int i = 0; i < filterCount.load(); ++i)
    {
        if (! filterOn[i].load())
            continue;

        const auto low  = juce::jlimit (0.0, 1.0, frequencyScale.frequencyToNormalised (filterLowHz[i].load()));
        const auto high = juce::jlimit (0.0, 1.0, frequencyScale.frequencyToNormalised (filterHighHz[i].load()));

        if (high > low)
            bands.add ({ static_cast<float> (low), static_cast<float> (high) });
    }

    std::sort (bands.begin(), bands.end(), [] (const juce::Range<float>& a, const juce::Range<float>& b)
                { return a.getStart() < b.getStart(); });

    /*  Two bands that touch or overlap would otherwise have the sliver between them veiled twice,
        which reads as a darker stripe in the middle of what is being passed -- so they are joined
        here, once and for all, rather than in each pane. */
    for (int i = bands.size() - 1; i > 0; --i)
    {
        if (bands[i].getStart() <= bands[i - 1].getEnd())
        {
            bands[i - 1] = { bands[i - 1].getStart(), juce::jmax (bands[i - 1].getEnd(), bands[i].getEnd()) };
            bands.remove (i);
        }
    }

    return bands;
}

/*  The edges are read from the atomics and the biquads are touched only here, on the callback
    thread: the message thread asks for new coefficients with a flag rather than building them where
    the pointer was dragged. Two biquads at each edge make a fourth-order band -- steep enough to
    pull one formant cluster out of a take, gentle enough not to ring.

    Each band is filtered from its own copy of the block and added back, so two bands are heard
    together and what lies between them is gone. With none switched on the audio stays exactly
    as the transport made it -- filters off means the whole take, not silence.

    The bands are taken in the MERGED form the two panes veil with, and that is not cosmetic: two
    bands sharing a sliver used to pass that sliver twice, which measured +3.8 dB on a tone inside
    the overlap and +9.5 dB when three bands coincided -- 400,000 samples of a 1M-sample run left
    the ±1.0 the device can carry, and the clipping is what sounded like added noise. Merged, every
    frequency is filtered exactly once, so the sum cannot exceed the take it came from. */
/*  One set of four biquads per band PER CHANNEL. An IIRFilter carries its own history, so a single
    set shared by both channels handed the second one the samples the first ended on: feeding both
    channels the same signal came out differing by 12 dB, which is a step at every block boundary in
    one ear -- the buzz that was being heard as noise the filters had added. */
juce::IIRFilter* AnalysisEngine::playbackSection (int band, int section, int channel)
{
    return &filterSections[(static_cast<size_t> (band) * 4 + section) * filterSectionChannels + channel];
}

void AnalysisEngine::applyPlaybackFilter (juce::AudioBuffer<float>& audio)
{
    const auto bands = passingFrequencyBands();
    const auto sampleRate = deviceSampleRate.load();

    if (bands.isEmpty() || sampleRate <= 0.0)
        return;

    if (filterSource.getNumChannels() != audio.getNumChannels()
          || filterSource.getNumSamples() != audio.getNumSamples())
    {
        filterSource.setSize (audio.getNumChannels(), audio.getNumSamples());
        filterWork.setSize (audio.getNumChannels(), audio.getNumSamples());
        filterReset.store (true);
    }

    if (filterSectionChannels != audio.getNumChannels())
    {
        filterSectionChannels = audio.getNumChannels();
        filterSections.resize (static_cast<size_t> (maxPlaybackFilters) * 4 * filterSectionChannels);
        filterRebuild.store (true);
    }

    if (filterRebuild.exchange (false) || std::abs (filterBuiltAtRate - sampleRate) > 0.5)
    {
        for (int i = 0; i < bands.size(); ++i)
        {
            /*  Clamped here rather than where they are typed or dragged: half the device rate is
                the wall the coefficients cannot go past, and an edge the user set while the device
                ran at another rate would otherwise ask for a filter above it. */
            auto low  = juce::jlimit (20.0, sampleRate * 0.45,
                                      frequencyScale.normalisedToFrequency (bands[i].getStart()));
            auto high = juce::jlimit (low * 1.05, sampleRate * 0.45,
                                      frequencyScale.normalisedToFrequency (bands[i].getEnd()));

            /*  Two biquads at each edge carrying the fourth-order Butterworth's own pole pair,
                rather than two copies of the same one: identical stages put the edge 6 dB down and
                hollow out everything between two close edges -- which is exactly where the band the
                user just dragged is sitting. */
            static const double butterworthQ[2] = { 0.5412, 1.3066 };

            for (int s = 0; s < 2; ++s)
            {
                auto highPass = juce::IIRCoefficients::makeHighPass (sampleRate, low, butterworthQ[s]);
                auto lowPass  = juce::IIRCoefficients::makeLowPass (sampleRate, high, butterworthQ[s]);

                for (int ch = 0; ch < filterSectionChannels; ++ch)
                {
                    playbackSection (i, s, ch)->setCoefficients (highPass);
                    playbackSection (i, s + 2, ch)->setCoefficients (lowPass);
                }
            }
        }

        filterBuiltAtRate = sampleRate;
        filterReset.store (true);
    }

    if (filterReset.exchange (false))
    {
        for (auto& section : filterSections)
            section.reset();
    }

    filterSource.makeCopyOf (audio);
    audio.clear();

    for (int i = 0; i < bands.size(); ++i)
    {
        filterWork.makeCopyOf (filterSource);

        for (int ch = 0; ch < filterWork.getNumChannels(); ++ch)
        {
            auto* data = filterWork.getWritePointer (ch);

            for (int s = 0; s < 4; ++s)
                playbackSection (i, s, ch)->processSamples (data, filterWork.getNumSamples());
        }

        for (int ch = 0; ch < audio.getNumChannels(); ++ch)
            audio.addFrom (ch, 0, filterWork, ch, 0, filterWork.getNumSamples());
    }
}

//==============================================================================
void AnalysisEngine::copyCurrentSpectrum (juce::Array<float>& out) const
{
    const juce::ScopedLock sl (frameLock);
    out = currentSpectrum;
}

PitchResult AnalysisEngine::getPitchResult() const
{
    const juce::ScopedLock sl (frameLock);
    return currentPitch;
}

//==============================================================================
void AnalysisEngine::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    if (device == nullptr)
        return;

    auto sr = device->getCurrentSampleRate();
    auto blockSize = device->getCurrentBufferSizeSamples();

    auto previousRate = deviceSampleRate.exchange (sr > 0.0 ? sr : 44100.0);

    mixScratch.resize (static_cast<size_t> (jmax (blockSize, 4096)));

    /*  Only the microphone follows the device rate; a file keeps its own, so reconfiguring here
        would rebuild the FFTs out from under an offline pass that is still running. */
    if (mode.load() == Mode::live && std::abs (sr - previousRate) > 0.5)
    {
        /*  The take keeps the rate it started at, so what changed is only the rate the capture has
            to be converted from. Nothing stored is invalidated; the conversion simply starts over
            on the analysis thread. */
        captureResetPending.store (true);
    }

    transport.prepareToPlay (blockSize, sr);
}

void AnalysisEngine::audioDeviceStopped()
{
    transport.releaseResources();
}

void AnalysisEngine::audioDeviceIOCallbackWithContext (const float* const* inputChannelData, int numInputChannels,
                                                       float* const* outputChannelData, int numOutputChannels,
                                                       int numSamples, const juce::AudioIODeviceCallbackContext&)
{
    if (numSamples <= 0 || numOutputChannels <= 0)
        return;

    juce::AudioBuffer<float> output (outputChannelData, numOutputChannels, numSamples);
    output.clear();

    juce::AudioSourceChannelInfo info (&output, 0, numSamples);

    /*  The file reader or the stored take, and never while the microphone is open: with a take
        attached but stopped, the transport answers silence, which is what keeps the filters and the
        gain on the playback path rather than on the capture. */
    if (mode.load() == Mode::file || recordingSourceAttached.load())
    {
        transport.getNextAudioBlock (info);

        /*  The filter belongs to the playback alone: the keyboard's own tones are mixed in below,
            and the analysis has to keep seeing the whole signal or the picture would move with what
            is only a listening aid. */
        applyPlaybackFilter (output);
    }

    {
        const juce::ScopedLock sl (pianoLock);

        if (pianoBuffer != nullptr && pianoReadPos < pianoBuffer->getNumSamples())
        {
            auto toMix = juce::jmin (numSamples, pianoBuffer->getNumSamples() - pianoReadPos);
            const auto* source = pianoBuffer->getReadPointer (0, pianoReadPos);

            for (int c = 0; c < numOutputChannels; ++c)
            {
                auto* dest = output.getWritePointer (c);

                for (int i = 0; i < toMix; ++i)
                    dest[i] += source[i];
            }

            pianoReadPos += toMix;
        }

        if (pianoBuffer != nullptr && pianoReadPos >= pianoBuffer->getNumSamples())
            pianoBuffer.reset();
    }


    auto monitoring = liveActive.load() && appSettings.inputMonitoringEnabled;

    if (liveActive.load() && numInputChannels > 0)
    {
        auto gain = static_cast<float> (appSettings.micGain);
        auto stereo = takeChannels.load() == 2;

        /*  The first input is what everything else is cut from -- the picture, the pitch, the meter
            -- so it is no longer the average of whatever channels the device opened with. That
            averaging was invisible on a one-channel microphone and wrong on a two-channel one: it
            folded the other input into the analysis, and it did not match what an opened stereo
            file gives, which is read from its first channel. The second stored channel is the
            device's own second input, or the first one again when there is nothing else to put
            there -- which is what VoceVista's own stereo recordings are. */
        const auto* left = inputChannelData[0];
        const auto* right = stereo && numInputChannels > 1 ? inputChannelData[1] : nullptr;
        double energy = 0.0;

        for (int i = 0; i < numSamples; ++i)
        {
            const float mono = (left != nullptr ? left[i] : 0.0f) * gain;
            const float other = (right != nullptr ? right[i] : (left != nullptr ? left[i] : 0.0f)) * gain;

            mixScratch[static_cast<size_t> (i)] = mono;
            rightScratch[static_cast<size_t> (i)] = other;
            energy += static_cast<double> (mono) * static_cast<double> (mono);

            if (monitoring)
            {
                output.addSample (0, i, mono);

                if (numOutputChannels > 1)
                    output.addSample (1, i, other);
            }
        }

        liveFifo.push (mixScratch.data(), numSamples);

        if (stereo)
            liveFifoRight.push (rightScratch.data(), numSamples);

        levelDb.store (20.0 * std::log10 (jmax (1.0e-9, std::sqrt (energy / numSamples))));
    }
    else
    {
        levelDb.store (-120.0);
    }
}

} // namespace vs
