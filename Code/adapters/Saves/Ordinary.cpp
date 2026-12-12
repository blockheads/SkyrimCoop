#include <SaveLoadManager.h>
#include <adapters/Saves/Ordinary.h>
#include <join/TransferTypes.h>
#include <windows.h>

namespace Coop::Native
{
namespace
{
// Do not hold up a rename, overwrite or delete. Reject any change during the read instead.
HANDLE Open(const std::filesystem::path& aPath, DWORD aAccess)
{
    return CreateFileW(aPath.c_str(), aAccess, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                       OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
}

uint64_t Join(uint32_t aHigh, uint32_t aLow)
{
    return (uint64_t{aHigh} << 32) | aLow;
}

std::optional<SaveStamp> Identify(HANDLE aFile)
{
    BY_HANDLE_FILE_INFORMATION info{};
    if (GetFileType(aFile) != FILE_TYPE_DISK || !GetFileInformationByHandle(aFile, &info) ||
        (info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) ||
        info.nNumberOfLinks != 1 || info.nFileSizeHigh)
        return {};
    return SaveStamp{info.dwVolumeSerialNumber, Join(info.nFileIndexHigh, info.nFileIndexLow),
                     Join(info.ftCreationTime.dwHighDateTime, info.ftCreationTime.dwLowDateTime),
                     Join(info.ftLastWriteTime.dwHighDateTime, info.ftLastWriteTime.dwLowDateTime), info.nFileSizeLow};
}

std::optional<SaveStamp> Stat(const std::filesystem::path& aPath)
{
    const auto file = Open(aPath, FILE_READ_ATTRIBUTES);
    if (file == INVALID_HANDLE_VALUE)
    {
        if (GetLastError() == ERROR_FILE_NOT_FOUND)
            return SaveStamp{};
        return {};
    }
    const auto stamp = Identify(file);
    CloseHandle(file);
    return stamp;
}

bool ReadFileBytes(const std::filesystem::path& aPath, const SaveStamp& aStamp, std::string& aBytes)
{
    aBytes.resize(aStamp.size);
    const auto file = Open(aPath, GENERIC_READ);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    DWORD count{};
    const bool read = Identify(file) == aStamp && ReadFile(file, aBytes.data(), aStamp.size, &count, nullptr) &&
                      count == aStamp.size && Identify(file) == aStamp;
    return CloseHandle(file) && read;
}
} // namespace

std::optional<Ordinary> Ordinary::Locate(std::string_view aStem)
{
    if (aStem.empty())
        return {};
    const std::string name(aStem);
    const auto path = BGSSaveLoadManager::SaveFilePath(name.c_str());
    if (!path.is_absolute() || path.filename() != name + ".ess" || path.native().size() + 4 >= MAX_PATH)
        return {};
    Ordinary files{path, path};
    files.side.replace_extension(".skse");
    const auto seen = files.Inspect();
    if (!seen)
        return {};
    files.stamp = *seen;
    return files;
}

std::optional<PairStamp> Ordinary::Inspect() const
{
    const auto ess = Stat(game);
    const auto skse = Stat(side);
    if (!ess || !skse)
        return {};
    return PairStamp{*ess, *skse};
}

bool Ordinary::Unchanged() const
{
    return Inspect() == stamp;
}

std::optional<NativeSave> Ordinary::Read() const
{
    NativeSave files;
    if (uint64_t{stamp.game.size} + stamp.side.size > SaveTransfer::kMaxSave ||
        !ReadFileBytes(side, stamp.side, files.coSave) || !ReadFileBytes(game, stamp.game, files.game) || !Unchanged())
        return {};
    return files;
}
} // namespace Coop::Native
