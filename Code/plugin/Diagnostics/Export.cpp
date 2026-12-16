#include "Diagnostics/Export.h"
#include "Diagnostics/Retention.h"
#include "Diagnostics/Zip.h"
#include <format>
#include <fstream>
#include <set>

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
    for (std::filesystem::directory_iterator it(acFolder, error), end; !error && it != end; it.increment(error))
    {
        const auto& cEntry = *it;
        const std::string cName = Retention::EntryName(cEntry.path().filename());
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
        // A new part can reuse a pair from an earlier export. Only match names we saw in the store.
        std::set<std::string> wanted;
        std::vector<ExportFile> saves;
        constexpr auto skip = std::filesystem::directory_options::skip_permission_denied;
        for (std::filesystem::recursive_directory_iterator it(acSources.Reports, skip, error), end; !error && it != end;
             it.increment(error))
        {
            const auto& path = it->path();
            if (Retention::Directory(path))
                continue;
            it.disable_recursion_pending();
            if (!Retention::File(path) || path.filename() == ".skyrimcoop-files" ||
                path.filename() == ".skyrimcoop-report")
                continue;
            const auto name = Retention::EntryName(path.lexically_relative(acSources.Reports));
            if (name.empty())
                continue;
            if (name.starts_with("saves/"))
            {
                if (path.extension() == ".ess")
                    saves.emplace_back(path, name);
                continue;
            }
            // The other game may have started this part before our last export and published it afterwards.
            if (!Newer(path, aSince))
            {
                const auto note = path.parent_path() / "note.txt";
                if (!Retention::File(note) || !Newer(note, aSince))
                    continue;
            }
            files.emplace_back(path, "reports/" + name);
            if (path.filename() == "save.txt")
            {
                char line[160]{};
                if (std::ifstream(path).getline(line, sizeof(line)))
                    wanted.emplace(line);
            }
        }
        for (const auto& [path, name] : saves)
        {
            if (!wanted.contains(name))
                continue;
            const auto sidecar = std::filesystem::path(path).replace_extension(".skse");
            if (Retention::File(sidecar))
            {
                files.emplace_back(path, "reports/" + name);
                files.emplace_back(sidecar, "reports/" + Retention::EntryName(sidecar.lexically_relative(acSources.Reports)));
            }
        }
    }
    AddMatching(files, acSources.PluginLogs, "tp_client", ".log", "logs", aSince);
    AddMatching(files, acSources.CrashLogs, "crash-", ".log", "crash", aSince);
    AddMatching(files, acSources.Dumps, "crash_", ".dmp", "crash", aSince);
    return files;
}

ExportResult WriteExport(const std::filesystem::path& acZip, const std::vector<ExportFile>& acFiles,
                         const std::string& acInfo) noexcept
{
    if (!Retention::Directory(acZip.parent_path(), true) || !Retention::WriteNew(acZip, ""))
        return {};
    ZipWriter zip(acZip);
    if (!zip.IsOpen())
        return {};
    std::string_view notice;
    for (const auto& [file, name] : acFiles)
    {
        if (!Retention::Directory(file.parent_path()) || !Retention::File(file))
            continue;
        if (notice.empty() && file.filename() == "note.txt")
            notice = Retention::Notice(file);
        zip.AddFile(name, file);
    }
    zip.AddBytes("info.txt", notice.empty() ? acInfo : std::format("{}\n{}", notice, acInfo));
    return zip.Finish() ? ExportResult{acZip, notice} : ExportResult{};
}
} // namespace Diagnostics
