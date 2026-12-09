#pragma once

#include <JuceHeader.h>

namespace vs
{

/*  juce::String builds itself from a plain narrow literal as ISO-8859-1, so every byte of a UTF-8
    literal becomes its own character and Chinese text renders as mojibake. Only operator+= and the
    right-hand side of operator+ decode UTF-8, which is easy to get wrong by accident, so literals
    carry this suffix instead.

    The suffix is also what makes a literal translatable: it runs through juce::translate, which
    looks the text up in the mapping file loaded at start-up (i18n/zh.txt, i18n/en.txt) and hands
    back the literal unchanged when no mapping is loaded or the text is not listed. Every string
    the app shows therefore goes through here, and a string it does not show -- a file-dialog
    pattern, a separator -- costs one failed lookup. */
inline juce::String operator"" _u8 (const char* text, std::size_t)
{
    return juce::translate (juce::CharPointer_UTF8 (text));
}

} // namespace vs
