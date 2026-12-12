#include "Diagnostics/ReportPaths.h"
#include <Diagnostics/Retention.h>
#include <algorithm>
#include <chrono>
#include <format>
#include <fstream>
#include <random>
#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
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

std::string StoredSaveName(std::string_view aStem, int64_t aWriteTime)
{
    return std::format("{}-{:x}", SafeName(aStem, "save"), static_cast<uint64_t>(aWriteTime));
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

// Bind the inventory to the actual files. Replacing a file, even with the same size and write time,
// must not make the replacement ours. Never reread megabytes of saves to decide what to keep.
std::string Stamp(const fs::path& aPath, bool aDirectory)
{
#ifdef _WIN32
    const HANDLE file = CreateFileW(aPath.c_str(), FILE_READ_ATTRIBUTES,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                                    FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return {};
    BY_HANDLE_FILE_INFORMATION info{};
    FILE_BASIC_INFO basic{};
    const bool read = GetFileType(file) == FILE_TYPE_DISK && GetFileInformationByHandle(file, &info) &&
                      GetFileInformationByHandleEx(file, FileBasicInfo, &basic, sizeof(basic));
    CloseHandle(file);
    if (!read || (!info.nFileIndexHigh && !info.nFileIndexLow) ||
        (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
        ((info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) != aDirectory ||
        (!aDirectory && info.nNumberOfLinks != 1))
        return {};
    auto id = std::format("{}-{}-{}", info.dwVolumeSerialNumber, info.nFileIndexHigh, info.nFileIndexLow);
    if (!aDirectory)
        id += std::format("-{}-{}-{}-{}", info.nFileSizeHigh, info.nFileSizeLow, basic.LastWriteTime.QuadPart,
                          basic.ChangeTime.QuadPart);
    return id;
#else
    struct stat info{};
    if (::lstat(aPath.c_str(), &info) != 0)
        return {};
    auto id = std::format("{}-{}", info.st_dev, info.st_ino);
    if (aDirectory && S_ISDIR(info.st_mode))
        return id;
    if (aDirectory || !S_ISREG(info.st_mode) || info.st_nlink != 1)
        return {};
    return id + std::format("-{}-{}-{}-{}-{}", info.st_size, info.st_mtim.tv_sec, info.st_mtim.tv_nsec,
                            info.st_ctim.tv_sec, info.st_ctim.tv_nsec);
#endif
}

constexpr size_t kFiles = 32;

bool Recognized(const fs::path& aFolder, const std::string& aName)
{
    if (aFolder.parent_path().filename() == "saves")
        return aName == "save.ess" || aName == "save.skse";
    if (aName == "note.txt")
        return true;
    const auto folder = aFolder.filename().string();
    if (!folder.starts_with("host-") && !folder.starts_with("guest-") && folder.ends_with("-crash"))
        return (aName.starts_with("tp_client") || aName.starts_with("crash-")) && aName.ends_with(".log");
    return aName == "snapshot.json" || aName == "log.txt" || aName == "messages.txt" || aName == "save.txt";
}

std::string Inventory(const fs::path& aFolder, Paths& aFiles)
{
    if (aFiles.empty() || aFiles.size() > kFiles || !Directory(aFolder))
        return {};
    const auto parent = Stamp(aFolder.parent_path(), true);
    const auto folder = Stamp(aFolder, true);
    if (parent.empty() || folder.empty())
        return {};
    std::string text = std::format("SkyrimCoop 1 {} {} {}\n", parent, folder, aFolder.filename().string());
    std::sort(aFiles.begin(), aFiles.end());
    for (const auto& file : aFiles)
    {
        const auto name = file.filename().string();
        if (file.parent_path() != aFolder || !Recognized(aFolder, name))
            return {};
        const auto stamp = Stamp(file, false);
        if (stamp.empty())
            return {};
        text += std::format("{} {}\n", stamp, name);
    }
    return text;
}
} // namespace

#ifdef _WIN32
Writer LockWriter()
{
    const auto release = [](void* apMutex) {
        ReleaseMutex(apMutex);
        CloseHandle(apMutex);
    };
    const HANDLE mutex = CreateMutexW(nullptr, FALSE, L"Local\\SkyrimCoop-ReportWriter");
    if (mutex)
    {
        const auto result = WaitForSingleObject(mutex, 5000);
        if (result == WAIT_OBJECT_0 || result == WAIT_ABANDONED)
            return {mutex, release};
        CloseHandle(mutex);
    }
    return {nullptr, release};
}
#endif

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
        if (!aCreate || !fs::create_directory(at, error) || !PlainDirectory(at))
            return false;
    }
    return true;
}

bool File(const fs::path& aPath)
{
    return !Stamp(aPath, false).empty();
}

bool WriteNew(const fs::path& aPath, std::string_view aBytes)
{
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

bool Seal(const fs::path& aFolder, Paths aFiles)
{
    const auto text = Inventory(aFolder, aFiles);
    return !text.empty() && WriteNew(aFolder / kMarker, text);
}

bool Verified(const fs::path& aFolder, Paths& aFiles)
{
    aFiles.clear();
    const auto marker = aFolder / kMarker;
    if (!Directory(aFolder) || !File(marker))
        return false;
    std::error_code error;
    for (fs::directory_iterator it(aFolder, error), end; !error && it != end; it.increment(error))
    {
        if (it->path() == marker)
            continue;
        if (aFiles.size() >= kFiles)
            return false;
        aFiles.push_back(it->path());
    }
    if (error)
        return false;
    const auto expected = Inventory(aFolder, aFiles);
    if (expected.empty() || fs::file_size(marker, error) != expected.size() || error)
        return false;
    std::string actual(expected.size(), '\0');
    return std::ifstream(marker, std::ios::binary).read(actual.data(), static_cast<std::streamsize>(actual.size())) &&
           actual == expected;
}
} // namespace Diagnostics::Retention
