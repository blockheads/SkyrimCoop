#pragma once
#include <Play/Character.h>
#include <Play/CoSave.h>
#include <adapters/Saves/Scratch.h>
#include <join/SaveObservations.h>
#include <vector>

namespace Coop
{
class Game;
namespace Runtime
{
// Only Pump, Save and Load touch the temporary files. SKSE and engine callbacks post observations.
class Storage final : public SavePort
{
  public:
    [[nodiscard]] bool CanSave() const override;
    [[nodiscard]] bool Save(SaveKey aKey, const std::string& aRecords) override;
    [[nodiscard]] LoadResult Load(SaveKey aKey, const NativeSave& aFiles) override;
    [[nodiscard]] CharacterPort& Player() override
    {
        return m_player;
    }
    [[nodiscard]] EquipmentRead Equipment() override;
    [[nodiscard]] EquipmentAccess Unequip(const Quantity& aWorn) override;
    [[nodiscard]] EquipmentAccess Supply(const Quantity& aCarried, const Quantity& aWorn) override;
    [[nodiscard]] EquipmentAccess Equip(const Quantity& aCarried, const Quantity& aWorn) override;
    void ClearFade() override;

    LoadResult Pump(Game* apGame);
    [[nodiscard]] bool ChangingWorld() const;
    [[nodiscard]] bool InvalidRecords() const
    {
        return m_loads.InvalidRecords();
    }
    [[nodiscard]] PartyArchive& Archive()
    {
        return m_loads.Archive();
    }
    [[nodiscard]] std::optional<Character> TakeGuest();
    [[nodiscard]] bool Displaced() const
    {
        return m_loads.Displaced();
    }
    void EndVisit();
    // The local solo image stays private through installation, host reloads and departure.
    [[nodiscard]] bool BackUp();
    [[nodiscard]] bool HasBackup() const
    {
        return m_loads.HasBackup();
    }
    [[nodiscard]] LoadResult RestoreBackup();
    void ForgetBackup();
    [[nodiscard]] std::vector<SoloBackup> TakeRecovery()
    {
        return m_loads.TakeRecovery();
    }

    [[nodiscard]] bool Transferring() const
    {
        return m_loads.Transferring();
    }
    [[nodiscard]] bool Idle() const;

  private:
    SaveObservations m_loads;
    PlayerState m_player;
    Native::Scratch m_files;
    std::optional<FilePickup> m_pickup;
};

[[nodiscard]] Storage& Saves();
[[nodiscard]] CoSave::Callbacks Serialization();
void WatchStorage();
void ObservedWorld();
} // namespace Runtime
} // namespace Coop
