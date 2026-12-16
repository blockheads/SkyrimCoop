#pragma once

#include <filesystem>
#include <join/OrdinaryTypes.h>
#include <join/SaveTypes.h>
#include <optional>

namespace Coop::Native
{
struct Ordinary
{
    std::filesystem::path game;
    std::filesystem::path side;
    PairStamp stamp;

    // Only Locate calls Skyrim, on the load or save stack.
    [[nodiscard]] static std::optional<Ordinary> Locate(std::string_view aStem);
    [[nodiscard]] std::optional<PairStamp> Inspect() const;
    [[nodiscard]] bool Unchanged() const;
    [[nodiscard]] std::optional<NativeSave> Read() const;
    bool operator==(const Ordinary&) const = default;
};
} // namespace Coop::Native
