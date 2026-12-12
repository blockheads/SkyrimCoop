#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace Coop
{
// SKSE takes numeric tags. Their little-endian bytes in a .skse file are PCKS and DLRW.
inline constexpr uint32_t kCoSavePluginId = 0x534b4350;  // SKCP
inline constexpr uint32_t kWorldRecordType = 0x57524c44; // WRLD
inline constexpr uint32_t kWorldRecordVersion = 1;
inline constexpr uint32_t kMaxCoSaveRecordSize = 0x7fffffff; // SKSE 2.3.1 FlushWriteChunk

// Replace all of SKCP, including legacy records, or append it if the co-save predates our plugin.
[[nodiscard]] std::optional<std::string> ProjectCoSave(std::string_view aContainer, std::string_view aRecords);

// The nonempty WRLD payload borrows aContainer. Other plugins are opaque. ReadRecords validates the world.
[[nodiscard]] std::optional<std::string_view> ReadCoSave(std::string_view aContainer);
} // namespace Coop
