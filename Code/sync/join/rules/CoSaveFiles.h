#pragma once
#include <cstdint>
#include <join/TransferTypes.h>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace Coop
{
// SKSE takes numeric tags. Their little-endian bytes in a .skse file are PCKS and DLRW.
inline constexpr uint32_t kCoSavePluginId = 0x534b4350;  // SKCP
inline constexpr uint32_t kWorldRecordType = 0x57524c44; // WRLD
inline constexpr uint32_t kWorldRecordVersion = 1;
inline constexpr uint32_t kInterruptedWorldVersion = 0; // An incomplete save must never look like a new solo world.
inline constexpr uint32_t kMaxCoSaveRecordSize = SaveTransfer::kMaxSave; // Bound SKSE reads by the session limit.

enum class LoadStatus : uint8_t
{
    Missing,
    Invalid,
    Present
};

// Solo saves can preserve a complete WRLD of an unfamiliar version. Duplicate records and
// incomplete reads have no unambiguous byte sequence to preserve.
struct WorldRecord
{
    std::shared_ptr<const std::string> bytes;
    uint32_t version{kWorldRecordVersion};
    bool damaged{};

    [[nodiscard]] static WorldRecord Interrupted()
    {
        return {std::make_shared<const std::string>("Interrupted SkyrimCoop save"), kInterruptedWorldVersion};
    }

    [[nodiscard]] LoadStatus Status() const
    {
        if (damaged || version != kWorldRecordVersion)
            return LoadStatus::Invalid;
        return bytes ? LoadStatus::Present : LoadStatus::Missing;
    }
};

// Preserve SKSE and the other plugins byte for byte. No player's records belong in the shared image.
[[nodiscard]] std::optional<std::string> WithoutParty(std::string_view aContainer);

// Replace all of SKCP, including legacy records, or append it if the co-save predates our plugin.
[[nodiscard]] std::optional<std::string> ProjectCoSave(std::string_view aContainer, std::string_view aRecords);

// The nonempty WRLD payload borrows aContainer. Other plugins are opaque. ReadRecords validates the world.
[[nodiscard]] std::optional<std::string_view> ReadCoSave(std::string_view aContainer);
} // namespace Coop
