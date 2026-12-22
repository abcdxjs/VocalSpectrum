#include "MacApeFormat.h"

#if JUCE_ANDROID
 #include "All.h"
 #include "MACLib.h"
#endif

namespace vs
{
#if JUCE_WINDOWS
namespace
{
/** The five entry points the SDK's "Decompress - Sample 3" resolves out of MACDll64.dll.
    Their signatures are transcribed from the SDK's Shared/MACDll.h instead of including it, because
    pulling the whole SDK tree into the build for five prototypes is the bigger risk: a wrong
    argument list here does not fail to compile, it corrupts the stack at run time. */
struct MacApi
{
    using Handle  = void*;
    using Create  = Handle (__stdcall*) (const wchar_t*, int*);
    using Destroy = void (__stdcall*) (Handle);
    using GetData = int (__stdcall*) (Handle, unsigned char*, juce::int64, juce::int64*);
    using Seek    = int (__stdcall*) (Handle, juce::int64);
    using GetInfo = juce::int64 (__stdcall*) (Handle, int, juce::int64, juce::int64);

    Create create {};
    Destroy destroy {};
    GetData getData {};
    Seek seek {};
    GetInfo getInfo {};

    enum
    {
        success = 0,

        /** A block is one sample of every channel, which is what a JUCE sample count means too.
            2002 is the decompressor's own range rather than the file's, which is what an APL
            excerpt has to be measured with. */
        totalBlocks = 2002,
        bytesPerSample = 1005,
        channelCount = 1006,
        sampleRateHz = 1003
    };

    bool isUsable() const
    {
        return create != nullptr && destroy != nullptr && getData != nullptr
                 && seek != nullptr && getInfo != nullptr;
    }
};

/** Loaded on the first APE file and never released: every reader handed out keeps calling into it,
    and a codec dll has no moment at which letting go of it would be useful. */
const MacApi& macApi()
{
    /*  The library is opened once and deliberately never closed: readers keep the entry points it
        handed back for as long as the program runs, and unloading the dll under them is a crash at
        shutdown waiting to happen. */
    static auto* library = new juce::DynamicLibrary();

    static const MacApi api = []
    {
        MacApi a;
        auto beside = juce::File::getSpecialLocation (juce::File::currentExecutableFile)
                        .getParentDirectory().getChildFile ("MACDll64.dll");

        // The exe's own folder first; then wherever else the loader is willing to look.
        if (! library->open (beside.getFullPathName()) && ! library->open ("MACDll64.dll"))
            return a;

        a.create  = reinterpret_cast<MacApi::Create>  (library->getFunction ("c_APEDecompress_CreateW"));
        a.destroy = reinterpret_cast<MacApi::Destroy> (library->getFunction ("c_APEDecompress_Destroy"));
        a.getData = reinterpret_cast<MacApi::GetData> (library->getFunction ("c_APEDecompress_GetData"));
        a.seek    = reinterpret_cast<MacApi::Seek>    (library->getFunction ("c_APEDecompress_Seek"));
        a.getInfo = reinterpret_cast<MacApi::GetInfo> (library->getFunction ("c_APEDecompress_GetInfo"));

        return a;
    }();

    return api;
}

class MacApeReader  : public juce::AudioFormatReader
{
public:
    MacApeReader (const MacApi& api, const juce::File& file)
        : juce::AudioFormatReader (nullptr, "Monkey's Audio"), mac (api)
    {
        if (! api.isUsable())
            return;

        auto path = file.getFullPathName();
        int error = 0;
        handle = mac.create (path.toWideCharPointer(), &error);

        if (handle == nullptr)
            return;

        bytesPerBlock = (int) mac.getInfo (handle, MacApi::bytesPerSample, 0, 0);

        /*  8-bit and floating point APE files exist but are rare; leaving them to ffmpeg is the
            honest answer, since this reader only converts the two depths voices come in. */
        if (bytesPerBlock != 2 && bytesPerBlock != 3)
            return;

        auto rate = (double) mac.getInfo (handle, MacApi::sampleRateHz, 0, 0);
        auto channels = mac.getInfo (handle, MacApi::channelCount, 0, 0);
        auto blocks = mac.getInfo (handle, MacApi::totalBlocks, 0, 0);

        if (rate <= 0.0 || channels <= 0 || blocks <= 0)
            return;

        sampleRate = rate;
        numChannels = (unsigned int) channels;
        lengthInSamples = blocks;
        bitsPerSample = (unsigned int) (bytesPerBlock * 8);
        opened = true;
    }

    /** The stream JUCE handed over is only good for its file name -- the codec opens the file
        itself -- but a reader that opened has to own it, which is what the base destructor does. */
    void adoptStream (juce::InputStream* stream)
    {
        if (opened)
            input = stream;
    }

    ~MacApeReader() override
    {
        if (handle != nullptr)
            mac.destroy (handle);
    }

    bool isOpened() const  { return opened; }

    bool readSamples (int* const* destChannels, int numDestChannels, int startOffsetInDestBuffer,
                      int64 startSampleInFile, int numSamples) override
    {
        if (! opened)
            return false;

        clearSamplesBeyondAvailableLength (destChannels, numDestChannels, startOffsetInDestBuffer,
                                           startSampleInFile, numSamples, lengthInSamples);

        /*  The decompressor is one position-based object: seek, then read. The analysis thread and
            the scrub reader each get their own instance, but two reads through this one would
            interleave those calls. */
        const juce::ScopedLock sl (readLock);

        if (numSamples == 0)
            return true;

        scratch.resize ((size_t) numSamples * (size_t) bytesPerBlock * numChannels);

        int64 blocksRead = 0;
        auto positionOk = mac.seek (handle, startSampleInFile) == MacApi::success
                            && mac.getData (handle, reinterpret_cast<unsigned char*> (scratch.data()),
                                            numSamples, &blocksRead) == MacApi::success;

        if (! positionOk)
            return false;

        auto* source = scratch.data();
        auto numSourceChannels = (int) numChannels;
        auto blocksGot = static_cast<int> (blocksRead);

        if (bytesPerBlock == 2)
            ReadHelper<juce::AudioData::Int32, juce::AudioData::Int16,
                        juce::AudioData::LittleEndian>::read (destChannels, startOffsetInDestBuffer,
                                                              numDestChannels, source, numSourceChannels, blocksGot);
        else
            ReadHelper<juce::AudioData::Int32, juce::AudioData::Int24,
                        juce::AudioData::LittleEndian>::read (destChannels, startOffsetInDestBuffer,
                                                              numDestChannels, source, numSourceChannels, blocksGot);

        // Whatever a short read did not fill stays silence rather than whatever the buffer held.
        for (int i = 0; i < numDestChannels; ++i)
            if (destChannels[i] != nullptr)
                zeromem (destChannels[i] + startOffsetInDestBuffer + blocksGot,
                         sizeof (int) * (size_t) (numSamples - blocksGot));

        return true;
    }

private:
    const MacApi& mac;
    void* handle {};
    int bytesPerBlock = 2;
    bool opened = false;
    std::vector<char> scratch;
    juce::CriticalSection readLock;
};
} // namespace
#elif JUCE_ANDROID
namespace
{
/** Android builds the official MACLib sources straight into the app, so there is no DLL to load:
    the same handle API is called directly. */
class MacApeAndroidReader  : public juce::AudioFormatReader
{
public:
    explicit MacApeAndroidReader (const juce::File& file)
        : juce::AudioFormatReader (nullptr, "Monkey's Audio")
    {
        int error = 0;
        const auto path = file.getFullPathName();
        decompress = CreateIAPEDecompress (path.toWideCharPointer(), &error, true, false, false);

        if (decompress == nullptr)
            return;

        bytesPerBlock = (int) decompress->GetInfo (APE::IAPEInfo::APE_INFO_BYTES_PER_SAMPLE);

        /*  8-bit and floating point APE files exist but are rare; the reader only converts the two
            depths voices come in. */
        if (bytesPerBlock != 2 && bytesPerBlock != 3)
        {
            delete decompress;
            decompress = nullptr;
            return;
        }

        const auto rate = static_cast<double> (decompress->GetInfo (APE::IAPEInfo::APE_INFO_SAMPLE_RATE));
        const auto channels = decompress->GetInfo (APE::IAPEInfo::APE_INFO_CHANNELS);
        const auto blocks = decompress->GetInfo (APE::IAPEInfo::APE_DECOMPRESS_TOTAL_BLOCKS);

        if (rate <= 0.0 || channels <= 0 || blocks <= 0)
        {
            delete decompress;
            decompress = nullptr;
            return;
        }

        sampleRate = rate;
        numChannels = static_cast<unsigned int> (channels);
        lengthInSamples = blocks;
        bitsPerSample = static_cast<unsigned int> (bytesPerBlock * 8);
        opened = true;
    }

    void adoptStream (juce::InputStream* stream)
    {
        if (opened)
            input = stream;
    }

    ~MacApeAndroidReader() override
    {
        delete decompress;
    }

    bool isOpened() const  { return opened; }

    bool readSamples (int* const* destChannels, int numDestChannels, int startOffsetInDestBuffer,
                      int64 startSampleInFile, int numSamples) override
    {
        if (! opened || decompress == nullptr)
            return false;

        clearSamplesBeyondAvailableLength (destChannels, numDestChannels, startOffsetInDestBuffer,
                                           startSampleInFile, numSamples, lengthInSamples);

        const juce::ScopedLock sl (readLock);

        if (numSamples <= 0)
            return true;

        scratch.resize ((size_t) numSamples * (size_t) bytesPerBlock * numChannels);

        APE::int64 blocksRead = 0;
        bool positionOk = false;

        try
        {
            positionOk = decompress->Seek (static_cast<APE::int64> (startSampleInFile)) == 0
                           && decompress->GetData (reinterpret_cast<unsigned char*> (scratch.data()),
                                                   numSamples, &blocksRead) == 0;
        }
        catch (...)
        {
            return false;
        }

        if (! positionOk)
            return false;

        auto* source = scratch.data();
        auto numSourceChannels = (int) numChannels;
        auto blocksGot = static_cast<int> (blocksRead);

        if (bytesPerBlock == 2)
            ReadHelper<juce::AudioData::Int32, juce::AudioData::Int16,
                        juce::AudioData::LittleEndian>::read (destChannels, startOffsetInDestBuffer,
                                                              numDestChannels, source, numSourceChannels, blocksGot);
        else
            ReadHelper<juce::AudioData::Int32, juce::AudioData::Int24,
                        juce::AudioData::LittleEndian>::read (destChannels, startOffsetInDestBuffer,
                                                              numDestChannels, source, numSourceChannels, blocksGot);

        for (int i = 0; i < numDestChannels; ++i)
            if (destChannels[i] != nullptr)
                zeromem (destChannels[i] + startOffsetInDestBuffer + blocksGot,
                         sizeof (int) * (size_t) (numSamples - blocksGot));

        return true;
    }

private:
    APE::IAPEDecompress* decompress = nullptr;
    int bytesPerBlock = 2;
    bool opened = false;
    std::vector<char> scratch;
    juce::CriticalSection readLock;
};
} // namespace
#endif

MacApeFormat::MacApeFormat()
    : juce::AudioFormat ("Monkey's Audio", juce::StringArray { "ape" })
{
}

juce::AudioFormatReader* MacApeFormat::createReaderFor (juce::InputStream* stream,
                                                        bool deleteStreamIfOpeningFails)
{
#if JUCE_WINDOWS
    std::unique_ptr<juce::InputStream> guard (deleteStreamIfOpeningFails ? stream : nullptr);

    /*  The codec opens the file by name, so the stream is only good for telling us which file it
        is; a stream that is not a file has nothing to hand over and goes to ffmpeg as it used to. */
    if (auto* file = dynamic_cast<juce::FileInputStream*> (stream))
    {
        auto* reader = new MacApeReader (macApi(), file->getFile());

        if (reader->isOpened())
        {
            reader->adoptStream (stream);
            guard.release();
            return reader;
        }

        // A reader that did not open took no stream with it, so this deletes nothing but itself.
        delete reader;
    }
#elif JUCE_ANDROID
    std::unique_ptr<juce::InputStream> guard (deleteStreamIfOpeningFails ? stream : nullptr);

    if (auto* file = dynamic_cast<juce::FileInputStream*> (stream))
    {
        auto* reader = new MacApeAndroidReader (file->getFile());

        if (reader->isOpened())
        {
            reader->adoptStream (stream);
            guard.release();
            return reader;
        }

        delete reader;
    }
#else
    if (deleteStreamIfOpeningFails)
        delete stream;

#endif
    return nullptr;
}

} // namespace vs
