#include "Diagnostics/CrashReports.h"
#include "Diagnostics/ReportPaths.h"
#include "Diagnostics/Retention.h"

#include <Files.h>
#include <format>
#include <fstream>

namespace Diagnostics::CrashReports
{
namespace
{
std::optional<std::filesystem::file_time_type> TimeOf(const std::filesystem::path& acFile) noexcept
{
    std::error_code error;
    const auto cTime = std::filesystem::last_write_time(acFile, error);
    return error ? std::nullopt : std::optional(cTime);
}

// The newest file in acFolder named <aStart>...<aEnd>, written after aSince.
std::optional<std::filesystem::path> NewestAfter(const std::filesystem::path& acFolder, std::string_view aStart, std::string_view aEnd,
                                                 std::filesystem::file_time_type aSince) noexcept
{
    std::optional<std::filesystem::path> newest;
    std::filesystem::file_time_type newestTime = aSince;
    for (const auto& file : Retention::Matching(acFolder, aStart, aEnd))
        if (const auto cTime = TimeOf(file); cTime && *cTime > newestTime)
        {
            newest = file;
            newestTime = *cTime;
        }
    return newest;
}

// CrashLoggerSSE's crash-*.log.
std::optional<std::filesystem::path> CrashLogAfter(const std::filesystem::path& acCrashLogs, std::filesystem::file_time_type aSince) noexcept
{
    return NewestAfter(acCrashLogs, "crash-", ".log", aSince);
}

// Our crash handler's crash_*.dmp, written when CrashLoggerSSE is not installed.
std::optional<std::filesystem::path> DumpAfter(const std::filesystem::path& acDumps, std::filesystem::file_time_type aSince) noexcept
{
    return NewestAfter(acDumps, "crash_", ".dmp", aSince);
}
} // namespace

bool LastRunEndedBadly(const Marks& acMarks, const ExportSources& acSources) noexcept
{
    const auto cStarted = TimeOf(acMarks.Folder / "last_run");
    if (!cStarted || Coop::ReadText(acMarks.Folder / "last_run") == std::to_string(acMarks.Process))
        return false;
    const auto cClean = TimeOf(acMarks.Folder / "clean_exit");
    return !cClean || *cClean < *cStarted || CrashLogAfter(acSources.CrashLogs, *cStarted) || DumpAfter(acSources.Dumps, *cStarted);
}

std::optional<std::filesystem::path> CollectLastRun(const Marks& acMarks, const ExportSources& acSources, std::string_view aInstance) noexcept
{
    const auto cLastRun = TimeOf(acMarks.Folder / "last_run");
    if (!cLastRun || !LastRunEndedBadly(acMarks, acSources))
        return std::nullopt;
    const auto cStarted = *cLastRun;
    auto folder = acSources.Reports / (NewReportId() + "-crash");
    std::error_code error;
    if (!Retention::Directory(acSources.Reports, true) || !std::filesystem::create_directory(folder, error))
        return {};
    const auto copy = [&](const std::filesystem::path& aSource) {
        std::error_code ignored;
        std::filesystem::copy_file(aSource, folder / aSource.filename(), ignored);
    };
    const auto cCrashLog = CrashLogAfter(acSources.CrashLogs, cStarted);
    const auto cDump = DumpAfter(acSources.Dumps, cStarted);
    if (cCrashLog)
        copy(*cCrashLog);
    // This game's plugin logs, the rotated ones too (tp_client<instance>.log, .1.log, ...).
    for (const auto& log : Retention::Matching(acSources.PluginLogs, std::format("tp_client{}.", aInstance), ".log"))
        copy(log);
    // The dump stays in the game's folder: the export zips it beside the report.
    const auto note = std::format(
        "kind: {}\ncrash_log: {}\ndump: {}\n",
        cCrashLog || cDump ? "crash" : "ended (no crash log or dump: a freeze ended by the player, or the game was closed)",
        cCrashLog ? Retention::EntryName(cCrashLog->filename()) : "none",
        cDump ? Retention::EntryName(cDump->filename()) : "none");
    if (!Retention::WriteNew(folder / "note.txt", note))
        return {};
    return folder;
}

void MarkRunning(const Marks& acMarks) noexcept
{
    std::error_code error;
    std::filesystem::create_directories(acMarks.Folder, error);
    std::ofstream(acMarks.Folder / "last_run", std::ios::binary | std::ios::trunc) << acMarks.Process;
}

void MarkCleanExit(const Marks& acMarks) noexcept
{
    std::ofstream(acMarks.Folder / "clean_exit", std::ios::binary | std::ios::trunc) << acMarks.Process;
}
} // namespace Diagnostics::CrashReports
