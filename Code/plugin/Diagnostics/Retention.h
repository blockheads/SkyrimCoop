#pragma once

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace Diagnostics::Retention
{
inline constexpr size_t kSaveLimit = 16;
inline constexpr std::string_view kFull =
    "Report folder full. Save not attached. Move old copies out of SkyrimCoop/reports/saves.";
inline constexpr std::string_view kUnsafe =
    "Save not attached. Check access to Saves and SkyrimCoop/reports/saves.";

// Refuse links, including Windows reparse points. Check ancestors before entering the report tree.
[[nodiscard]] bool Directory(const std::filesystem::path& aPath, bool aCreate = false);
[[nodiscard]] bool File(const std::filesystem::path& aPath);
[[nodiscard]] bool WriteNew(const std::filesystem::path& aPath, std::string_view aBytes);
// The folder's own files named <aStart>...<aEnd>.
[[nodiscard]] std::vector<std::filesystem::path> Matching(const std::filesystem::path& aFolder, std::string_view aStart,
                                                          std::string_view aEnd);
// Skip unrepresentable names in the startup crash scan and the zip.
[[nodiscard]] std::string EntryName(const std::filesystem::path& aPath);
// Only our fixed messages may be shown to the player.
[[nodiscard]] std::string_view Notice(const std::filesystem::path& aNote);
} // namespace Diagnostics::Retention
