#include "Diagnostics/Export.h"
#include "Diagnostics/Retention.h"
#include "Diagnostics/Zip.h"
#include <format>

namespace Diagnostics
{
namespace
{
bool Newer(const std::filesystem::path& acFile, std::optional<std::filesystem::file_time_type> aSince) noexcept
{
    std::error_code error;
    const auto cTime = std::filesystem::last_write_time(acFile, error);
    return !error && (!aSince || cTime > *aSince);
}

// The folder's files whose name matches, as <aPrefix>/<file name>.
void AddMatching(std::vector<ExportFile>& aFiles, const std::filesystem::path& acFolder, std::string_view aStart, std::string_view aEnd,
                 const std::string& acPrefix, std::optional<std::filesystem::file_time_type> aSince)
{
    std::error_code error;
    if (!Retention::Directory(acFolder))
        return;
    for (const auto& cEntry : std::filesystem::directory_iterator(acFolder, error))
    {
        const std::string cName = cEntry.path().filename().string();
        if (cName.starts_with(aStart) && cName.ends_with(aEnd) && Retention::File(cEntry.path()) &&
            Newer(cEntry.path(), aSince))
            aFiles.emplace_back(cEntry.path(), std::format("{}/{}", acPrefix, cName));
    }
}
} // namespace

std::vector<ExportFile> ExportFiles(const ExportSources& acSources, std::optional<std::filesystem::file_time_type> aSince)
{
    std::vector<ExportFile> files;
    std::error_code error;
    if (Retention::Directory(acSources.Reports))
    {
        for (std::filesystem::recursive_directory_iterator it(acSources.Reports, error), end; !error && it != end;
             it.increment(error))
        {
            const auto& path = it->path();
            if (Retention::Directory(path))
                continue;
            it.disable_recursion_pending();
            if (path.filename() != Retention::kMarker && path.filename() != Retention::kGroup &&
                Retention::File(path) && Newer(path, aSince))
                files.emplace_back(path, "reports/" + path.lexically_relative(acSources.Reports).generic_string());
        }
    }
    AddMatching(files, acSources.PluginLogs, "tp_client", ".log", "logs", aSince);
    AddMatching(files, acSources.CrashLogs, "crash-", ".log", "crash", aSince);
    AddMatching(files, acSources.Dumps, "crash_", ".dmp", "crash", aSince);
    return files;
}

bool WriteExport(const std::filesystem::path& acZip, const std::vector<ExportFile>& acFiles, const std::string& acInfo) noexcept
{
    std::error_code error;
    std::filesystem::create_directories(acZip.parent_path(), error);
    ZipWriter zip(acZip);
    if (!zip.IsOpen())
        return false;
    zip.AddBytes("info.txt", acInfo);
    for (const auto& [cFile, cName] : acFiles)
        zip.AddFile(cName, cFile); // a log still being written may be missing a line, never the zip
    return zip.Finish();
}
} // namespace Diagnostics
