#pragma once

#include <cstdint>
#include <map>
#include <string>

namespace Coop::Tests
{
using namespace std::string_literals;

inline std::string Word(uint32_t aValue)
{
    return {static_cast<char>(aValue), static_cast<char>(aValue >> 8), static_cast<char>(aValue >> 16),
            static_cast<char>(aValue >> 24)};
}

// Version 78, the player base sections seen in 1.7.104 saves, with inline little-endian IDs.
inline std::string BaseStart()
{
    const auto stats = "\x30\0\0\0\x32\0\x32\0\x01\0\0\0\x64\0\x64\0\0\0\0\0\x32\0\0\0"s;
    const auto spells = "\x04"s + Word(0x12fcd) + "\x04"s + Word(0xfeabc801) + "\x04"s + Word(0x13e07);
    return stats + spells + "\x08\0Prisoner"s;
}

inline std::string BaseBody()
{
    return BaseStart() + std::string(52, '\0') + Word(0x2f202) + Word(0x13746) + Word(0);
}

// Head data: hair color A042C, a skipped word, face texture 3B521, one head part, then 19 sliders and 4 morphs.
inline std::string HeadData()
{
    return "\x01"s + Word(0xa042c) + Word(0xa8b0c6) + Word(0x3b521) + "\x04"s + Word(0xfe017923);
}

inline std::string FaceData()
{
    return "\x01"s + Word(19) + std::string(size_t{19} * 4, '\0') + Word(4) + std::string(size_t{4} * 4, '\xff');
}

// A customised character's base, as a guest's own save holds it.
inline std::string CustomBase()
{
    return BaseBody() + HeadData() + FaceData() + "\x01";
}

// Skyrim's form types for CustomBase's references (CommonLibSSE-NG FormTypes.h; CLFM is 0x85 in 1.7.104).
inline std::map<uint32_t, uint8_t> CustomBaseForms()
{
    return {{0x12fcd, 22}, {0xfeabc801, 82}, {0x13e07, 119}, {0x2f202, 10},
            {0x13746, 14}, {0xa042c, 133},   {0x3b521, 7},   {0xfe017923, 12}};
}
} // namespace Coop::Tests
