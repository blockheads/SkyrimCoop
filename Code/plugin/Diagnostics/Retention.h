#pragma once

#include <filesystem>
#include <memory>
#include <string_view>
#include <vector>

namespace Diagnostics::Retention
{
inline constexpr size_t kReports = 16;
inline constexpr auto kMarker = ".skyrimcoop-files";
inline constexpr auto kGroup = ".skyrimcoop-report";

#ifdef _WIN32
// Two instances can share Documents. Serialize publication, export and eviction on their workers.
using Writer = std::unique_ptr<void, void (*)(void*)>;
[[nodiscard]] Writer LockWriter();
#endif

// Refuse links, including Windows reparse points. Check ancestors before entering the report tree.
[[nodiscard]] bool Directory(const std::filesystem::path& aPath, bool aCreate = false);
[[nodiscard]] bool File(const std::filesystem::path& aPath);
[[nodiscard]] bool WriteNew(const std::filesystem::path& aPath, std::string_view aBytes);

// Only seal freshly created directories, listing exactly the files this writer created.
using Paths = std::vector<std::filesystem::path>;
[[nodiscard]] bool Seal(const std::filesystem::path& aFolder, Paths aFiles);
[[nodiscard]] bool Verified(const std::filesystem::path& aFolder, Paths& aFiles);

// Called on the diagnostics writer, never during startup or snapshot collection.
void Prune(const std::filesystem::path& aRoot, const std::filesystem::path& aCurrent = {});
} // namespace Diagnostics::Retention
