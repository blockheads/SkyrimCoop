#include <Camera/PlayerCamera.h>
#include <Camera/VATS.h>
#include <Functions/SaveLoad.h>
#include <Interface/UI.h>
#include <Misc/GameVM.h>
#include <SaveLoad.h>
#include <SaveLoadManager.h>
#include <TES.h>
#include <adapters/Saves/Scratch.h>
#include <adapters/World/Loaded.h>
#include <array>
#include <bcrypt.h>
#include <bit>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <join/TransferTypes.h>
#include <windows.h>

namespace Coop::Native
{
namespace
{
constexpr size_t kMaxFile = SaveTransfer::kMaxSave;

// Check the two file headers before submitting a name to Skyrim. The transfer owns the pair's digest.
bool HasHeaders(std::string_view aGame, std::string_view aCoSave)
{
    constexpr std::string_view magic = "TESV_SAVEGAME";
    constexpr size_t prefix = magic.size() + sizeof(uint32_t);
    if (aGame.size() > kMaxFile || aGame.size() < prefix || !aGame.starts_with(magic) || aCoSave.size() > kMaxFile ||
        aCoSave.size() < 5 * sizeof(uint32_t) || !aCoSave.starts_with("SKSE"))
        return false;
    uint32_t header{};
    std::memcpy(&header, aGame.data() + magic.size(), sizeof(header));
    return header > 0 && header < aGame.size() - prefix;
}

struct File
{
    std::filesystem::path path;
    bool owned{};
    std::optional<BY_HANDLE_FILE_INFORMATION> identity;

    // A load can span frames. Read and remove only the file we saw at creation.
    bool Identify(HANDLE aFile, BY_HANDLE_FILE_INFORMATION& aInfo)
    {
        if (!GetFileInformationByHandle(aFile, &aInfo))
            return false;
        if ((aInfo.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
            (identity &&
             (identity->dwVolumeSerialNumber != aInfo.dwVolumeSerialNumber ||
              identity->nFileIndexHigh != aInfo.nFileIndexHigh || identity->nFileIndexLow != aInfo.nFileIndexLow)))
        {
            owned = false;
            return false;
        }
        identity = aInfo;
        return true;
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
        owned = true;
        BY_HANDLE_FILE_INFORMATION info{};
        DWORD count{};
        const bool ok = Identify(file, info) &&
                        WriteFile(file, aBytes.data(), static_cast<DWORD>(aBytes.size()), &count, nullptr) &&
                        count == aBytes.size() && FlushFileBuffers(file);
        return CloseHandle(file) && ok;
    }

    bool Remove(bool aRecovering = false)
    {
        if (!owned)
            return true;
        const HANDLE file = CreateFileW(path.c_str(), DELETE | FILE_READ_ATTRIBUTES,
                                        aRecovering ? 0 : FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                                        FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (file == INVALID_HANDLE_VALUE)
        {
            const auto error = GetLastError();
            owned = error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND;
            return !owned;
        }
        BY_HANDLE_FILE_INFORMATION info{};
        const auto expected = identity;
        const bool identified = Identify(file, info);
        if (aRecovering && (!identified || !expected || info.nNumberOfLinks != 1 || expected->nFileSizeHigh ||
                            info.nFileSizeHigh || expected->nFileSizeLow != info.nFileSizeLow ||
                            CompareFileTime(&expected->ftCreationTime, &info.ftCreationTime) != 0 ||
                            CompareFileTime(&expected->ftLastWriteTime, &info.ftLastWriteTime) != 0))
        {
            CloseHandle(file);
            return false;
        }
        if (identified)
        {
            FILE_DISPOSITION_INFO remove{TRUE};
            owned = !SetFileInformationByHandle(file, FileDispositionInfo, &remove, sizeof(remove));
        }
        CloseHandle(file);
        return !owned;
    }
};

// The two files can outlive the process if Skyrim crashes during a private load. Record their
// exact identities after closing both writers. Never recover from a save's name or contents alone.
struct LoadReceipt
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
    const bool verified = aFile.Identify(file, aInfo);
    return CloseHandle(file) && verified;
}

bool RecoverPair(std::filesystem::path aMarker)
{
    const HANDLE marker = CreateFileW(aMarker.c_str(), GENERIC_READ | DELETE, 0, nullptr, OPEN_EXISTING,
                                      FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (marker == INVALID_HANDLE_VALUE)
        return false; // A live load holds this handle exclusively.
    BY_HANDLE_FILE_INFORMATION info{};
    LoadReceipt receipt;
    DWORD read{};
    bool changed = false;
    if (GetFileInformationByHandle(marker, &info) && info.nNumberOfLinks == 1 &&
        !(info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && !info.nFileSizeHigh &&
        info.nFileSizeLow == sizeof(receipt) && ReadFile(marker, &receipt, sizeof(receipt), &read, nullptr) &&
        read == sizeof(receipt) && receipt.version == LoadReceipt::kVersion &&
        (receipt.game.nFileIndexHigh || receipt.game.nFileIndexLow) &&
        (receipt.coSave.nFileIndexHigh || receipt.coSave.nFileIndexLow))
    {
        File game{aMarker.replace_extension(".ess"), true, receipt.game};
        File coSave{aMarker.replace_extension(".skse"), true, receipt.coSave};
        changed = game.Remove(true);
        if (changed && coSave.Remove(true))
        {
            FILE_DISPOSITION_INFO remove{TRUE};
            SetFileInformationByHandle(marker, FileDispositionInfo, &remove, sizeof(remove));
        }
    }
    CloseHandle(marker);
    return changed;
}
} // namespace

struct Scratch::Slot
{
    std::string name;
    File game;
    File coSave;
    File temporary;
    bool submitting{true}; // Synchronous callbacks can see the name while the engine still borrows it.

    HANDLE receipt{INVALID_HANDLE_VALUE};

    Slot() = default;
    NO_COPY_MOVE(Slot);

    ~Slot()
    {
        if (receipt != INVALID_HANDLE_VALUE)
            CloseHandle(receipt);
    }

    bool Remember()
    {
        LoadReceipt ids;
        if (!Stamp(game, ids.game) || !Stamp(coSave, ids.coSave))
            return false;
        auto path = game.path;
        path.replace_extension(".slot");
        receipt =
            CreateFileW(path.c_str(), GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        DWORD written{};
        return receipt != INVALID_HANDLE_VALUE && WriteFile(receipt, &ids, sizeof(ids), &written, nullptr) &&
               written == sizeof(ids) && FlushFileBuffers(receipt);
    }

    static std::unique_ptr<Slot> Create()
    {
        // 35773 rotates .ess.bak files and SKSE replaces .skse. Require the entire stem to be unused.
        std::array<unsigned char, 8> random{};
        if (BCryptGenRandom(nullptr, random.data(), static_cast<ULONG>(random.size()),
                            BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0)
            return {};
        auto slot = std::make_unique<Slot>();
        slot->name = std::format("SkyrimCoop{:016x}", std::bit_cast<uint64_t>(random));
        const auto gamePath = BGSSaveLoadManager::SaveFilePath(slot->name.c_str());
        if (!gamePath.is_absolute() || gamePath.filename() != slot->name + ".ess" ||
            gamePath.string().size() + 4 >= MAX_PATH)
            return {};
        std::error_code error;
        std::filesystem::create_directories(gamePath.parent_path(), error);
        if (error)
            return {};
        WIN32_FIND_DATAW entry{};
        const auto pattern = gamePath.parent_path() / (slot->name + ".*");
        const HANDLE match = FindFirstFileW(pattern.c_str(), &entry);
        if (match != INVALID_HANDLE_VALUE)
        {
            FindClose(match);
            return {};
        }
        if (GetLastError() != ERROR_FILE_NOT_FOUND)
            return {};
        slot->game.path = gamePath;
        slot->coSave.path = gamePath;
        slot->coSave.path.replace_extension(".skse");
        slot->temporary.path = gamePath;
        slot->temporary.path += ".tmp";
        return slot;
    }
};

Scratch::Scratch() = default;

Scratch::~Scratch() = default;

std::string_view Scratch::BaseName() const
{
    return m_slot ? std::string_view(m_slot->name) : std::string_view{};
}

BGSSaveLoadManager* Scratch::ReadyToSave() const
{
    ENGINE_FUNCTION(canSave, 35734);
    ENGINE_FUNCTION(saveUtility, 109278);
    const auto* vm = GameVM::Get();
    const auto* game = BGSSaveLoadGame::Get();
    auto* manager = BGSSaveLoadManager::Get();
    if (m_slot || !manager || !vm || !vm->virtualMachine || vm->isFrozen || !game || game->IsSavingOrLoading() ||
        !InWorld() || !UI::Get() || !PlayerCamera::Get() || !VATS::Get() || !saveUtility())
        return nullptr;
    return canSave(manager) ? manager : nullptr;
}

void Scratch::RecoverLoads()
{
    auto* manager = BGSSaveLoadManager::Get();
    const auto probe = BGSSaveLoadManager::SaveFilePath("SkyrimCoop");
    if (!manager || !probe.is_absolute() || probe.filename() != "SkyrimCoop.ess")
        return;
    const auto directory = probe.parent_path();
    const auto pattern = directory / "SkyrimCoop????????????????.slot";
    WIN32_FIND_DATAW entry{};
    const HANDLE search = FindFirstFileW(pattern.c_str(), &entry);
    if (search == INVALID_HANDLE_VALUE)
        return;
    bool changed = false;
    do
    {
        const std::wstring_view leaf(entry.cFileName);
        if (leaf.size() == 31 && leaf.starts_with(L"SkyrimCoop") && leaf.ends_with(L".slot") &&
            leaf.substr(10, 16).find_first_not_of(L"0123456789abcdef") == std::wstring_view::npos &&
            RecoverPair(directory / leaf))
            changed = true;
    } while (FindNextFileW(search, &entry));
    FindClose(search);
    if (changed)
        manager->ClearSaveList();
}

bool Scratch::PrepareHostIdentity()
{
    auto* manager = BGSSaveLoadManager::Get();
    if (!manager || !ModManager::Get())
        return false;
    // 442580 took both fields from the filename. For a nonzero id 35749 instead uses
    // today's plugins. Moving to that entry inside 35727 can invalidate lastQuicksave.
    const auto id = manager->currentCharacterId;
    if (!id)
        return true;
    const bool modded = BGSSaveLoadManager::IsGameModded();
    if ((manager->currentCharacterModded != 0) != modded)
        manager->SetCurrentCharacter(id, modded);
    return manager->currentCharacterId == id && (manager->currentCharacterModded != 0) == modded;
}

std::optional<SaveIdentity> Scratch::CurrentIdentity()
{
    const auto* manager = BGSSaveLoadManager::Get();
    if (!manager)
        return {};
    const SaveIdentity identity{manager->currentCharacterId, manager->currentCharacterModded != 0};
    // 35749 can move a nonzero character to a different catalogue entry during a save.
    if (identity.id && identity.modded != BGSSaveLoadManager::IsGameModded())
        return {};
    return identity;
}

bool Scratch::RestoreIdentity(SaveIdentity aIdentity)
{
    auto* manager = BGSSaveLoadManager::Get();
    // 442580 reads id zero from a private stem. 35751 restores both current and display pairs.
    if (!manager || manager->currentCharacterId != 0 ||
        (aIdentity.id && aIdentity.modded != BGSSaveLoadManager::IsGameModded()))
        return false;
    manager->SetCurrentCharacter(aIdentity.id, aIdentity.modded);
    return CurrentIdentity() == aIdentity;
}

bool Scratch::CanSave() const
{
    return ReadyToSave() != nullptr;
}

std::optional<NativeSave> Scratch::Take()
{
    auto* manager = ReadyToSave();
    if (!manager)
        return {};
    m_slot = Slot::Create();
    if (!m_slot)
        return {};
    m_slot->game.owned = true;
    m_slot->coSave.owned = true;
    m_slot->temporary.owned = true;
    const auto character = manager->currentCharacterId;
    const auto modded = manager->currentCharacterModded;
    const bool saved = manager->Save(m_slot->name.c_str());
    if (manager->currentCharacterId != character || manager->currentCharacterModded != modded)
        manager->SetCurrentCharacter(character, modded != 0);

    NativeSave files;
    const bool ready = saved && m_slot->game.Read(files.game) && m_slot->coSave.Read(files.coSave) &&
                       HasHeaders(files.game, files.coSave);
    m_slot->submitting = false;
    if (!Clear() || !ready)
        return {};
    return files;
}

bool Scratch::Load(std::string_view aGame, std::string_view aCoSave)
{
    auto* manager = BGSSaveLoadManager::Get();
    const auto* game = BGSSaveLoadGame::Get();
    if (m_slot || !manager || (game && game->IsSavingOrLoading()) || !HasHeaders(aGame, aCoSave))
        return false;
    m_slot = Slot::Create();
    if (!m_slot)
        return false;
    ENGINE_FUNCTION(load, 35728);
    const bool submitted = m_slot->coSave.Write(aCoSave) && m_slot->game.Write(aGame) && m_slot->Remember() &&
                           load(manager, m_slot->name.c_str(), -1, 0, true);
    m_slot->submitting = false;
    if (!submitted)
        static_cast<void>(Clear());
    return submitted;
}

bool Scratch::Clear()
{
    if (!m_slot)
        return true;
    if (m_slot->submitting)
        return false;
    const bool game = m_slot->game.Remove();
    const bool coSave = m_slot->coSave.Remove();
    const bool temporary = m_slot->temporary.Remove();
    if (auto* manager = BGSSaveLoadManager::Get())
        manager->ClearSaveList();
    if (game && coSave && temporary)
    {
        if (m_slot->receipt != INVALID_HANDLE_VALUE)
        {
            FILE_DISPOSITION_INFO remove{TRUE};
            SetFileInformationByHandle(m_slot->receipt, FileDispositionInfo, &remove, sizeof(remove));
        }
        m_slot.reset();
    }
    return !m_slot;
}

void Scratch::ClearFade()
{
    if (auto* queue = UIMessageQueue::Get())
    {
        queue->AddMessage("Fader Menu", UIMessage::kForceHide, nullptr);
        queue->AddMessage("Journal Menu", UIMessage::kForceHide, nullptr);
    }
}
} // namespace Coop::Native
