#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

struct BGSSaveFormBuffer;
struct BGSLoadFormBuffer;
struct TESForm;

namespace Coop::Native::FormState
{
// Player base 7 without party factions, AI or outfits. Mark these flags changed after a successful install.
inline constexpr uint32_t kBaseFlags = 0x03000e36;
inline constexpr uint32_t kMiscStats = 0, kMagicFavorites = 109, kPlayerControls = 110;
inline constexpr std::array<uint32_t, 3> kGlobals{kMiscStats, kMagicFavorites, kPlayerControls};

// Call between frames. A failed capture leaves the output alone.
[[nodiscard]] bool Save(const TESForm& aBase, std::string& aBytes);
[[nodiscard]] bool Load(TESForm& aBase, std::string_view aBytes);
[[nodiscard]] bool SaveGlobal(uint32_t aType, std::string& aBytes);
[[nodiscard]] bool LoadGlobal(uint32_t aType, std::string_view aBytes);

// Runtime supplies the portable parsers. The adapter resolves their IDs against the loaded game.
struct Checks
{
    std::optional<size_t> (*base)(std::string_view, std::vector<std::pair<uint32_t, uint8_t>>&);
    bool (*global)(uint32_t, std::string_view, std::vector<uint32_t>&);
};
void SetChecks(Checks aChecks);

// Only intercept the buffer being serialized here. An empty read result forwards to Skyrim.
[[nodiscard]] bool WriteId(BGSSaveFormBuffer* apBuffer, uint64_t aId, const TESForm* apForm);
[[nodiscard]] std::optional<bool> ReadId(BGSLoadFormBuffer* apBuffer, uint32_t& aId);
} // namespace Coop::Native::FormState
