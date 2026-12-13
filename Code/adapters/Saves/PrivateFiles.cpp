#include <adapters/Saves/PrivateFiles.h>
#include <format>
#include <join/TransferTypes.h>
#include <optional>
#include <utility>
#include <windows.h>

namespace Coop::Native
{
namespace
{
constexpr size_t kMaxFile = SaveTransfer::kMaxSave;
constexpr auto kCaptureFolder = "SkyrimCoop";

enum class Removal
{
    Absent,
    Removed,
    Different,
    Busy
};

bool Gone(Removal aResult)
{
    return aResult == Removal::Absent || aResult == Removal::Removed;
}

struct File
{
    std::filesystem::path path;
    std::optional<BY_HANDLE_FILE_INFORMATION> identity;
    bool stamped{}; // The writer has closed and the size and times are final.

    // A load can span frames. Read and remove only the file we saw at creation.
    bool Identify(HANDLE aFile, BY_HANDLE_FILE_INFORMATION& aInfo)
    {
        if (!GetFileInformationByHandle(aFile, &aInfo))
            return false;
        if ((aInfo.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) || aInfo.nNumberOfLinks != 1 ||
            (identity && !Matches(aInfo)))
        {
            identity.reset();
            return false;
        }
        identity = aInfo;
        return true;
    }

    bool Matches(const BY_HANDLE_FILE_INFORMATION& aInfo) const
    {
        if (identity->dwVolumeSerialNumber != aInfo.dwVolumeSerialNumber ||
            identity->nFileIndexHigh != aInfo.nFileIndexHigh || identity->nFileIndexLow != aInfo.nFileIndexLow)
            return false;
        return !stamped ||
               (!identity->nFileSizeHigh && !aInfo.nFileSizeHigh && identity->nFileSizeLow == aInfo.nFileSizeLow &&
                CompareFileTime(&identity->ftCreationTime, &aInfo.ftCreationTime) == 0 &&
                CompareFileTime(&identity->ftLastWriteTime, &aInfo.ftLastWriteTime) == 0);
    }

    bool Read(std::string& aBytes)
    {
        const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                        FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            return false;
        BY_HANDLE_FILE_INFORMATION info{};
        bool ok = Identify(file, info) && !info.nFileSizeHigh && info.nFileSizeLow && info.nFileSizeLow <= kMaxFile;
        if (ok)
        {
            aBytes.resize(info.nFileSizeLow);
            DWORD count{};
            ok = ReadFile(file, aBytes.data(), info.nFileSizeLow, &count, nullptr) && count == info.nFileSizeLow;
        }
        return CloseHandle(file) && ok;
    }

    bool Write(std::string_view aBytes)
    {
        const HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE | FILE_READ_ATTRIBUTES, 0, nullptr, CREATE_NEW,
                                        FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            return false;
        BY_HANDLE_FILE_INFORMATION info{};
        const bool created = Identify(file, info);
        DWORD count{};
        const bool ok = created && WriteFile(file, aBytes.data(), static_cast<DWORD>(aBytes.size()), &count, nullptr) &&
                        count == aBytes.size() && FlushFileBuffers(file);
        return CloseHandle(file) && ok;
    }

    Removal Remove(bool aRecovering = false)
    {
        if (!identity)
            return Removal::Absent;
        const HANDLE file = CreateFileW(path.c_str(), DELETE | FILE_READ_ATTRIBUTES,
                                        aRecovering ? 0 : FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                                        FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (file == INVALID_HANDLE_VALUE)
        {
            const auto error = GetLastError();
            if (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND)
                return Removal::Busy;
            identity.reset();
            return Removal::Absent;
        }
        BY_HANDLE_FILE_INFORMATION info{};
        if (!Identify(file, info))
        {
            CloseHandle(file);
            return identity ? Removal::Busy : Removal::Different;
        }
        FILE_DISPOSITION_INFO remove{TRUE};
        const bool removed = SetFileInformationByHandle(file, FileDispositionInfo, &remove, sizeof(remove));
        CloseHandle(file);
        if (!removed)
            return Removal::Busy;
        identity.reset();
        return Removal::Removed;
    }
};

// The two files can outlive the process if Skyrim crashes during a private transfer. Record their
// exact identities after closing both writers. Never recover from a save's name or contents alone.
struct TransferReceipt
{
    static constexpr DWORD kVersion = 0x53434C01;
    DWORD version{kVersion};
    BY_HANDLE_FILE_INFORMATION game{}, coSave{};
};

bool Stamp(File& aFile, BY_HANDLE_FILE_INFORMATION& aInfo)
{
    const HANDLE file = CreateFileW(aFile.path.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                    FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    const bool verified = aFile.Identify(file, aInfo) && (aInfo.nFileIndexLow || aInfo.nFileIndexHigh) &&
                          !aInfo.nFileSizeHigh && aInfo.nFileSizeLow && aInfo.nFileSizeLow <= kMaxFile;
    if (!CloseHandle(file) || !verified)
        return false;
    aFile.stamped = true;
    return true;
}

bool Publish(File& aSource, File& aDestination)
{
    // Continue sees .ess immediately. Never replace a save created since we reserved the name.
    if (!MoveFileExW(aSource.path.c_str(), aDestination.path.c_str(), MOVEFILE_WRITE_THROUGH))
        return false;
    aDestination.identity = std::exchange(aSource.identity, std::nullopt);
    aDestination.stamped = true;
    BY_HANDLE_FILE_INFORMATION info{};
    return Stamp(aDestination, info);
}

bool RecoverPair(std::filesystem::path aMarker)
{
    const HANDLE marker = CreateFileW(aMarker.c_str(), GENERIC_READ | DELETE, 0, nullptr, OPEN_EXISTING,
                                      FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (marker == INVALID_HANDLE_VALUE)
        return false; // A live load holds this handle exclusively.
    BY_HANDLE_FILE_INFORMATION info{};
    TransferReceipt receipt;
    DWORD read{};
    bool changed = false;
    if (GetFileInformationByHandle(marker, &info) && info.nNumberOfLinks == 1 &&
        !(info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && !info.nFileSizeHigh &&
        info.nFileSizeLow == sizeof(receipt) && ReadFile(marker, &receipt, sizeof(receipt), &read, nullptr) &&
        read == sizeof(receipt) && receipt.version == TransferReceipt::kVersion &&
        (receipt.game.nFileIndexHigh || receipt.game.nFileIndexLow) &&
        (receipt.coSave.nFileIndexHigh || receipt.coSave.nFileIndexLow))
    {
        // A guest can exit on either side of the rename. The same identity covers both names.
        File game{aMarker.replace_extension(".ess"), receipt.game, true};
        File coSave{aMarker.replace_extension(".skse"), receipt.coSave, true};
        File staging{aMarker.replace_extension(".ess.tmp"), receipt.game, true};
        auto world = game.Remove(true);
        if (world == Removal::Absent)
            world = staging.Remove(true);
        changed = world == Removal::Removed;
        if (Gone(world) && Gone(coSave.Remove(true)))
        {
            FILE_DISPOSITION_INFO remove{TRUE};
            SetFileInformationByHandle(marker, FileDispositionInfo, &remove, sizeof(remove));
        }
    }
    CloseHandle(marker);
    return changed;
}

bool PrivateStem(std::wstring_view aName)
{
    return aName.size() == 26 && aName.starts_with(L"SkyrimCoop") &&
           aName.substr(10).find_first_not_of(L"0123456789abcdef") == std::wstring_view::npos;
}

bool RecoverIn(const std::filesystem::path& aDirectory)
{
    const auto pattern = aDirectory / "SkyrimCoop????????????????.slot";
    WIN32_FIND_DATAW entry{};
    const HANDLE search = FindFirstFileW(pattern.c_str(), &entry);
    if (search == INVALID_HANDLE_VALUE)
        return false;
    bool changed = false;
    do
    {
        const std::wstring_view leaf(entry.cFileName);
        if (leaf.ends_with(L".slot") && PrivateStem(leaf.substr(0, leaf.size() - 5)) &&
            RecoverPair(aDirectory / leaf))
            changed = true;
    } while (FindNextFileW(search, &entry));
    FindClose(search);
    return changed;
}
} // namespace

struct PrivateFiles::Slot
{
    std::string name;
    PrivateUse use{};
    File game;
    File coSave;
    File temporary;

    HANDLE receipt{INVALID_HANDLE_VALUE};

    Slot() = default;
    NO_COPY_MOVE(Slot);

    ~Slot()
    {
        if (receipt != INVALID_HANDLE_VALUE)
            CloseHandle(receipt);
    }

    bool Remember(File& aWorld)
    {
        TransferReceipt ids;
        if (!Stamp(aWorld, ids.game) || !Stamp(coSave, ids.coSave))
            return false;
        // Flush the writers and the receipt before publication, including for an abrupt power loss.
        DWORD written{};
        return WriteFile(receipt, &ids, sizeof(ids), &written, nullptr) && written == sizeof(ids) &&
               FlushFileBuffers(receipt);
    }
};

PrivateFiles::PrivateFiles() = default;
PrivateFiles::~PrivateFiles() = default;

const char* PrivateFiles::Name() const
{
    return m_slot ? m_slot->name.c_str() : "";
}

bool PrivateFiles::Reserve(const std::filesystem::path& aDirectory, uint64_t aToken, PrivateUse aUse)
{
    if (m_slot || !aDirectory.is_absolute())
        return false;
    // Skyrim publishes captures itself. Keep them outside the top-level *.ess scan even if it never returns.
    const auto stem = std::format("SkyrimCoop{:016x}", aToken);
    auto slot = std::make_unique<Slot>();
    slot->use = aUse;
    slot->name = aUse == PrivateUse::Capture ? std::format("{}\\{}", kCaptureFolder, stem) : stem;
    const auto game = aDirectory / (slot->name + ".ess");
    if (game.string().size() + 4 >= MAX_PATH)
        return false;
    const auto directory = game.parent_path();
    std::error_code error;
    std::filesystem::create_directories(directory, error);
    if (error || (aUse == PrivateUse::Capture && (GetFileAttributesW(directory.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT)))
        return false;
    // 35773 rotates .ess.bak files and SKSE replaces .skse. Require an unused stem.
    WIN32_FIND_DATAW entry{};
    const auto pattern = directory / (stem + ".*");
    const HANDLE match = FindFirstFileW(pattern.c_str(), &entry);
    if (match != INVALID_HANDLE_VALUE)
    {
        FindClose(match);
        return false;
    }
    if (GetLastError() != ERROR_FILE_NOT_FOUND)
        return false;
    // The scan protects existing saves and backups. Only CREATE_NEW can win a race with another transfer.
    auto reservation = game;
    reservation.replace_extension(".slot");
    slot->receipt =
        CreateFileW(reservation.c_str(), GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (slot->receipt == INVALID_HANDLE_VALUE)
        return false;
    slot->game.path = game;
    slot->coSave.path = game;
    slot->coSave.path.replace_extension(".skse");
    slot->temporary.path = game;
    slot->temporary.path += ".tmp";
    m_slot = std::move(slot);
    return true;
}

bool PrivateFiles::Recover(const std::filesystem::path& aDirectory)
{
    const auto captures = aDirectory / kCaptureFolder;
    const bool recovered = !(GetFileAttributesW(captures.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT) && RecoverIn(captures);
    return RecoverIn(aDirectory) || recovered;
}

bool PrivateFiles::ReadCapture(std::string& aGame, std::string& aCoSave)
{
    // 35773 already renamed the completed save. Do not claim any later .tmp at that stem.
    return m_slot && m_slot->use == PrivateUse::Capture && m_slot->Remember(m_slot->game) &&
           m_slot->game.Read(aGame) && m_slot->coSave.Read(aCoSave);
}

bool PrivateFiles::StageLoad(std::string_view aGame, std::string_view aCoSave)
{
    return m_slot && m_slot->use == PrivateUse::Load && m_slot->coSave.Write(aCoSave) &&
           m_slot->temporary.Write(aGame) && m_slot->Remember(m_slot->temporary) &&
           Publish(m_slot->temporary, m_slot->game);
}

bool PrivateFiles::Clear()
{
    if (!m_slot)
        return true;
    // Only an inaccessible file needs another attempt. A different file belongs to someone else.
    const auto world = m_slot->game.Remove();
    const auto coSave = m_slot->coSave.Remove();
    const auto staging = m_slot->temporary.Remove();
    if (world == Removal::Busy || coSave == Removal::Busy || staging == Removal::Busy)
        return false;
    FILE_DISPOSITION_INFO remove{TRUE};
    if (!SetFileInformationByHandle(m_slot->receipt, FileDispositionInfo, &remove, sizeof(remove)))
        return false;
    m_slot.reset();
    return true;
}

} // namespace Coop::Native
