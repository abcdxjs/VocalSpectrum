#pragma once

#include "../AppSettings.h"

namespace vs
{
/** Monkey's Audio, opened through the MACDll64.dll that ships beside the executable, so an .ape no
    longer needs an ffmpeg on PATH. The codec is Monkey's own: this class is only the glue that turns
    its handle-and-block interface into a JUCE reader. When the DLL is missing, or the file is a bit
    depth the reader does not convert, it declines and the ffmpeg fallback answers as before. */
class MacApeFormat  : public juce::AudioFormat
{
public:
    MacApeFormat();

    juce::AudioFormatReader* createReaderFor (juce::InputStream* stream,
                                              bool deleteStreamIfOpeningFails) override;

    juce::Array<int> getPossibleSampleRates() override   { return {}; }
    juce::Array<int> getPossibleBitDepths() override     { return {}; }
    bool canDoStereo() override   { return false; }
    bool canDoMono() override     { return false; }
    bool isCompressed() override  { return true; }

    std::unique_ptr<juce::AudioFormatWriter>
        createWriterFor (std::unique_ptr<juce::OutputStream>&,
                         const juce::AudioFormatWriterOptions&) override   { return {}; }
};

} // namespace vs
