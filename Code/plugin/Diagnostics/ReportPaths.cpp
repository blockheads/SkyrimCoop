#include "Diagnostics/ReportPaths.h"
#include <Diagnostics/Retention.h>
#include <Files.h>
#include <chrono>
#include <format>
#include <fstream>
#include <random>
#ifdef _WIN32
#include <windows.h>
#endif

namespace Diagnostics
{
std::string ReportId(const std::tm& acLocal, uint32_t aRandom)
{
    return std::format("{:04}-{:02}-{:02}-{:02}{:02}-{:03x}", acLocal.tm_year + 1900, acLocal.tm_mon + 1, acLocal.tm_mday, acLocal.tm_hour,
                       acLocal.tm_min, aRandom & 0xFFF);
}

std::string NewReportId()
{
    const std::time_t cNow = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &cNow);
#else
    localtime_r(&cNow, &local);
#endif
    return ReportId(local, std::random_device{}());
}

std::string SafeName(std::string_view aText, std::string_view aEmpty)
{
    std::string name;
    for (const char c : aText)
    {
        if (name.size() == 48)
            break;
        const bool cKept = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
        name += cKept ? c : '_';
    }
    if (name.find_first_not_of('_') == std::string::npos)
        return std::string(aEmpty);
    return name;
}

std::filesystem::path PartFolder(const std::filesystem::path& acRoot, std::string_view aId, bool aHost, std::string_view aPlayer)
{
    return acRoot / SafeName(aId, "report") / std::format("{}-{}", aHost ? "host" : "guest", SafeName(aPlayer));
}
} // namespace Diagnostics

namespace Diagnostics::Retention
{
namespace fs = std::filesystem;
namespace
{
bool PlainDirectory(const fs::path& aPath)
{
#ifdef _WIN32
    const auto flags = GetFileAttributesW(aPath.c_str());
    constexpr DWORD mask = FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT;
    return flags != INVALID_FILE_ATTRIBUTES && (flags & mask) == FILE_ATTRIBUTE_DIRECTORY;
#else
    std::error_code error;
    return fs::is_directory(fs::symlink_status(aPath, error));
#endif
}
} // namespace

bool Directory(const fs::path& aPath, bool aCreate)
{
    if (aPath.empty())
        return false;
    fs::path at = aPath.root_path();
    for (const auto& name : aPath.relative_path())
    {
        if (name == "..")
            return false;
        at /= name;
        if (PlainDirectory(at))
            continue;
        std::error_code error;
        if (!aCreate)
            return false;
        fs::create_directory(at, error); // The other game may have just created the same parent.
        if (error || !PlainDirectory(at))
            return false;
    }
    return true;
}

bool File(const fs::path& aPath)
{
    std::error_code error;
#ifdef _WIN32
    const auto flags = GetFileAttributesW(aPath.c_str());
    if (flags == INVALID_FILE_ATTRIBUTES || (flags & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)))
        return false;
#else
    if (!fs::is_regular_file(fs::symlink_status(aPath, error)))
        return false;
#endif
    return fs::hard_link_count(aPath, error) == 1 && !error;
}

bool WriteNew(const fs::path& aPath, std::string_view aBytes)
{
    return Directory(aPath.parent_path()) && Coop::WriteNew(aPath, aBytes);
}

std::vector<fs::path> Matching(const fs::path& aFolder, std::string_view aStart, std::string_view aEnd)
{
    std::vector<fs::path> files;
    std::error_code error;
    if (!Directory(aFolder))
        return files;
    for (fs::directory_iterator it(aFolder, error), end; !error && it != end; it.increment(error))
        if (const auto name = EntryName(it->path().filename());
            name.starts_with(aStart) && name.ends_with(aEnd) && File(it->path()))
            files.push_back(it->path());
    return files;
}

std::string EntryName(const fs::path& aPath) try
{
    const auto name = aPath.generic_u8string();
    return {name.begin(), name.end()};
}
catch (const fs::filesystem_error&)
{
    return {};
}

std::string_view Notice(const fs::path& aNote)
{
    if (!Directory(aNote.parent_path()) || !File(aNote))
        return {};
    // The first line is ours, before any player-supplied text.
    char line[160]{};
    if (std::ifstream(aNote).getline(line, sizeof(line)))
        for (const auto reason : {kFull, kUnsafe})
            if (std::string_view(line) == reason)
                return reason;
    return {};
}
} // namespace Diagnostics::Retention
