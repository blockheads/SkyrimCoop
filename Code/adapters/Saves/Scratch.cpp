#include <Camera/PlayerCamera.h>
#include <Camera/VATS.h>
#include <Functions/SaveLoad.h>
#include <Interface/UI.h>
#include <Misc/GameVM.h>
#include <SaveLoad.h>
#include <SaveLoadManager.h>
#include <ScopedSet.h>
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

SaveIdentity CurrentIdentity(const BGSSaveLoadManager& aManager)
{
    return {aManager.currentCharacterId, aManager.currentCharacterModded != 0};
}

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

std::optional<SaveCatalogue> Scratch::ReadCatalogue() const
{
    const auto* manager = BGSSaveLoadManager::Get();
    if (!manager || !ModManager::Get())
        return {};
    return SaveCatalogue{CurrentIdentity(*manager), BGSSaveLoadManager::IsGameModded()};
}

bool Scratch::SelectIdentity(SaveIdentity aExpected, SaveIdentity aIdentity)
{
    auto* manager = BGSSaveLoadManager::Get();
    const auto* game = BGSSaveLoadGame::Get();
    if (!manager || !game || game->IsSavingOrLoading() || m_submitting || CurrentIdentity(*manager) != aExpected)
        return false;
    // 35751 selects both the current character and the Journal's display pair.
    manager->SetCurrentCharacter(aIdentity.id, aIdentity.modded);
    return CurrentIdentity(*manager) == aIdentity;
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
    const auto character = manager->currentCharacterId;
    const auto modded = manager->currentCharacterModded;
    NativeSave files;
    bool saved{};
    {
        const ScopedSet submitting(m_submitting, true);
        saved = manager->Save(m_files.Name()) && m_files.ReadCapture(files.game, files.coSave);
        if (manager->currentCharacterId != character || manager->currentCharacterModded != modded)
            manager->SetCurrentCharacter(character, modded != 0);
    }
    if (!Clear() || !saved || !HasHeaders(files.game, files.coSave))
        return {};
    return files;
}

bool Scratch::Load(std::string_view aGame, std::string_view aCoSave)
{
    auto* manager = BGSSaveLoadManager::Get();
    const auto* game = BGSSaveLoadGame::Get();
    const bool busy = game && game->IsSavingOrLoading();
    if (m_files.Active() || !manager || busy || !HasHeaders(aGame, aCoSave))
    {
        spdlog::warn("Private load refused: slot in use {}, manager {}, saving or loading {}, headers {}",
                     m_files.Active(), manager != nullptr, busy, HasHeaders(aGame, aCoSave));
        return false;
    }
    if (!ReserveSlot(m_files, PrivateUse::Load))
    {
        spdlog::warn("Private load refused: no free slot");
        return false;
    }
    bool staged{}, submitted{};
    {
        const ScopedSet submitting(m_submitting, true);
        ENGINE_FUNCTION(load, 35728);
        staged = m_files.StageLoad(aGame, aCoSave);
        submitted = staged && load(manager, m_files.Name(), -1, 0, true);
    }
    if (!submitted)
    {
        spdlog::warn("Private load refused: staged {}, then the engine refused the load", staged);
        static_cast<void>(Clear());
    }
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
