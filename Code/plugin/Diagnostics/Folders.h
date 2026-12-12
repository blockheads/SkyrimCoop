#pragma once

#include "Diagnostics/CrashReports.h"
#include "Diagnostics/Export.h"

#include <filesystem>
#include <string>
#include <string_view>

// Where this game keeps what it reports, and the zip a player sends (Diagnostics/README.md).
namespace Diagnostics::Folders
{
// Documents/My Games/Skyrim Special Edition/SkyrimCoop
std::filesystem::path Coop() noexcept;
std::filesystem::path Reports() noexcept;
ExportSources Sources() noexcept;
CrashReports::Marks RunMarks() noexcept;
// The desktop path on the first line and any attachment warning on the second.
std::string ForPlayer(const std::filesystem::path& acPath) noexcept;
std::string ForPlayer(const ExportResult& aResult) noexcept;
// Copy only the desktop path. Wine passes it to the desktop clipboard.
void CopyToClipboard(const std::string& acText) noexcept;
// Everything since the last export into Coop()/SkyrimCoop-<player>-<date>.zip; that zip, empty if it failed.
ExportResult ExportNow(std::string_view aPlayer) noexcept;
} // namespace Diagnostics::Folders
