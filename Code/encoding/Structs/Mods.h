#pragma once

#include <Wire/Archive.h>

#include <cstdint>
#include <string>
#include <vector>

// A game's plugins in load order (sync/core/LoadOrder.h compares two).
struct Mods
{
    struct Entry
    {
        std::string Filename;
        uint16_t Id{};
        bool IsLite{};

        bool operator==(const Entry&) const noexcept = default;
        template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Wire::Bits<16>(Id), IsLite, Filename); }
    };

    std::vector<Entry> ModList{};

    bool operator==(const Mods&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Wire::ClampedList(ModList, 4096, 13)); }
};
