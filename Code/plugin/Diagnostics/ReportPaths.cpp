#include "Diagnostics/ReportPaths.h"
#include <Diagnostics/Retention.h>
#include <chrono>
#include <format>
#include <fstream>
#include <random>
#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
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
    if (!Directory(aPath.parent_path()))
        return false;
    // The plugin CRT cannot use ios::noreplace.
#ifdef _WIN32
    const HANDLE file = CreateFileW(aPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    DWORD count{};
    const bool written = WriteFile(file, aBytes.data(), static_cast<DWORD>(aBytes.size()), &count, nullptr) &&
                         count == aBytes.size();
    return CloseHandle(file) && written;
#else
    const int file = ::open(aPath.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (file < 0)
        return false;
    const bool written = ::write(file, aBytes.data(), aBytes.size()) == static_cast<ssize_t>(aBytes.size());
    return ::close(file) == 0 && written;
#endif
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
