#include <Camera/PlayerCamera.h>
#include <Camera/VATS.h>
#include <Functions/SaveLoad.h>
#include <Interface/UI.h>
#include <Misc/GameVM.h>
#include <SaveLoad.h>
#include <SaveLoadManager.h>
#include <TES.h>
#include <adapters/Saves/Profile.h>
#include <adapters/Saves/Scratch.h>
#include <adapters/World/Loaded.h>
#include <array>
#include <bcrypt.h>
#include <bit>
#include <cstdint>
#include <cstring>
#include <filesystem>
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

bool ReserveSlot(PrivateFiles& aFiles, PrivateUse aUse)
{
    std::array<unsigned char, 8> random{};
    if (BCryptGenRandom(nullptr, random.data(), static_cast<ULONG>(random.size()), BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0)
        return false;
    const auto directory = SaveDirectory();
    if (!aFiles.Reserve(directory, std::bit_cast<uint64_t>(random), aUse))
        return false;
    const auto expected = directory / (std::string(aFiles.Name()) + ".ess");
    if (BGSSaveLoadManager::SaveFilePath(aFiles.Name()) == expected)
        return true;
    static_cast<void>(aFiles.Clear());
    return false;
}
} // namespace

Scratch::Scratch() = default;

Scratch::~Scratch() = default;

std::string_view Scratch::BaseName() const
{
    return m_files.Name();
}

BGSSaveLoadManager* Scratch::ReadyToSave() const
{
    ENGINE_FUNCTION(canSave, 35734);
    ENGINE_FUNCTION(saveUtility, 109278);
    const auto* vm = GameVM::Get();
    const auto* game = BGSSaveLoadGame::Get();
    auto* manager = BGSSaveLoadManager::Get();
    if (m_files.Active() || !manager || !vm || !vm->virtualMachine || vm->isFrozen || !game ||
        game->IsSavingOrLoading() || !InWorld() || !UI::Get() || !PlayerCamera::Get() || !VATS::Get() || !saveUtility())
        return nullptr;
    return canSave(manager) ? manager : nullptr;
}

void Scratch::RecoverLoads()
{
    auto* manager = BGSSaveLoadManager::Get();
    const auto directory = SaveDirectory();
    if (manager && !directory.empty() && PrivateFiles::Recover(directory))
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
    if (!manager || !ReserveSlot(m_files, PrivateUse::Capture))
        return {};
    m_submitting = true;
    const auto character = manager->currentCharacterId;
    const auto modded = manager->currentCharacterModded;
    NativeSave files;
    const bool saved = manager->Save(m_files.Name()) && m_files.ReadCapture(files.game, files.coSave);
    if (manager->currentCharacterId != character || manager->currentCharacterModded != modded)
        manager->SetCurrentCharacter(character, modded != 0);

    const bool ready = saved && HasHeaders(files.game, files.coSave);
    m_submitting = false;
    if (!Clear() || !ready)
        return {};
    return files;
}

bool Scratch::Load(std::string_view aGame, std::string_view aCoSave)
{
    auto* manager = BGSSaveLoadManager::Get();
    const auto* game = BGSSaveLoadGame::Get();
    if (m_files.Active() || !manager || (game && game->IsSavingOrLoading()) || !HasHeaders(aGame, aCoSave))
        return false;
    if (!ReserveSlot(m_files, PrivateUse::Load))
        return false;
    m_submitting = true;
    ENGINE_FUNCTION(load, 35728);
    const bool submitted = m_files.StageLoad(aGame, aCoSave) && load(manager, m_files.Name(), -1, 0, true);
    m_submitting = false;
    if (!submitted)
        static_cast<void>(Clear());
    return submitted;
}

bool Scratch::Clear()
{
    if (m_submitting)
        return false;
    if (!m_files.Active())
        return true;
    const bool cleared = m_files.Clear();
    if (auto* manager = BGSSaveLoadManager::Get())
        manager->ClearSaveList();
    return cleared;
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
