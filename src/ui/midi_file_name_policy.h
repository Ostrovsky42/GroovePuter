#pragma once

#include <cctype>
#include <cstddef>
#include <cstring>
#include <initializer_list>

namespace GroovePuterUi {

inline bool midiAsciiEqualIgnoreCase(char a, char b) {
    return std::tolower(static_cast<unsigned char>(a)) ==
           std::tolower(static_cast<unsigned char>(b));
}

// Characters of a trailing .mid or .midi, or 0 when there is none.
inline std::size_t midiExtensionLength(const char* name) {
    if (!name) return 0;
    const std::size_t length = std::strlen(name);
    for (const char* extension : {".midi", ".mid"}) {
        const std::size_t size = std::strlen(extension);
        if (length < size) continue;
        std::size_t i = 0;
        while (i < size &&
               midiAsciiEqualIgnoreCase(name[length - size + i], extension[i])) ++i;
        if (i == size) return size;
    }
    return 0;
}

inline bool midiEndsWithExtension(const char* name) {
    return midiExtensionLength(name) != 0;
}

inline bool midiFilenameIsVisibleAndSupported(const char* name) {
    return name != nullptr && name[0] != '\0' && name[0] != '.' &&
           midiEndsWithExtension(name);
}

inline bool midiRenameCharacterAllowed(char ch) {
    const unsigned char value = static_cast<unsigned char>(ch);
    return std::isalnum(value) || ch == ' ' || ch == '-' || ch == '_' ||
           ch == '(' || ch == ')';
}

inline bool buildMidiFilenameFromStem(const char* input,
                                      char* output,
                                      std::size_t outputSize) {
    if (!input || !output || outputSize < 6) return false;
    output[0] = '\0';

    const char* begin = input;
    while (*begin == ' ') ++begin;
    const char* end = begin + std::strlen(begin);
    while (end > begin && end[-1] == ' ') --end;
    if (end == begin) return false;

    for (const std::size_t size : {std::size_t{5}, std::size_t{4}}) {
        if (static_cast<std::size_t>(end - begin) < size) continue;
        char tail[6]{};
        std::memcpy(tail, end - size, size);
        if (midiExtensionLength(tail) != size) continue;
        end -= size;
        while (end > begin && end[-1] == ' ') --end;
        break;
    }
    if (end == begin) return false;

    const std::size_t stemLength = static_cast<std::size_t>(end - begin);
    if (stemLength + 5 > outputSize) return false;
    for (std::size_t i = 0; i < stemLength; ++i) {
        if (!midiRenameCharacterAllowed(begin[i])) return false;
        output[i] = begin[i];
    }
    output[stemLength] = '.';
    output[stemLength + 1] = 'm';
    output[stemLength + 2] = 'i';
    output[stemLength + 3] = 'd';
    output[stemLength + 4] = '\0';
    return true;
}

}  // namespace GroovePuterUi
