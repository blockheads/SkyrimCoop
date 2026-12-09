#pragma once

#include <Wire/Archive.h>

#include <cstdint>
#include <string>
#include <vector>

// A face's tint layers (TESNPC's tint masks).
struct Tints
{
    struct Entry
    {
        std::string Name;
        float Alpha{};
        uint32_t Color{};
        uint32_t Type{};

        bool operator==(const Entry&) const noexcept = default;
        template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Type, Wire::Bits<32>(Color), Name, Wire::Bits<32>(Alpha)); }
    };

    std::vector<Entry> Entries;

    bool operator==(const Tints&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Wire::ClampedList(Entries, 0xFF, 8)); }
};
