#pragma once
#include <cstdint>
#include <join/TransferTypes.h>
#include <optional>
#include <string>
#include <string_view>

namespace Coop
{
// SKSE takes numeric tags. Their little-endian bytes in a .skse file are PCKS and DLRW.
inline constexpr uint32_t kCoSavePluginId = 0x534b4350;  // SKCP
inline constexpr uint32_t kWorldRecordType = 0x57524c44; // WRLD
inline constexpr uint32_t kWorldRecordVersion = 1;
inline constexpr uint32_t kMaxCoSaveRecordSize = SaveTransfer::kMaxSave; // Bound SKSE reads by the session limit.

// Replace all of SKCP, including legacy records, or append it if the co-save predates our plugin.
[[nodiscard]] std::optional<std::string> ProjectCoSave(std::string_view aContainer, std::string_view aRecords);

// The nonempty WRLD payload borrows aContainer. Other plugins are opaque. ReadRecords validates the world.
[[nodiscard]] std::optional<std::string_view> ReadCoSave(std::string_view aContainer);
} // namespace Coop
