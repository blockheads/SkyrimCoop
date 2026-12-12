#pragma once
#include <Play/Character.h>
#include <Play/CoSave.h>
#include <adapters/Saves/Scratch.h>
#include <join/SavePort.h>
#include <join/rules/LoadProof.h>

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

    void Pump(Game* apGame);
    [[nodiscard]] bool Transferring() const
    {
        return m_transfer.has_value();
    }
    [[nodiscard]] bool Idle() const;

  private:
    struct Transfer
    {
        SaveKey key;
        std::string expected;
        uint64_t started{};
        LoadProof proof;
        LoadResult last{LoadResult::Pending};
        bool detached{};
    };
    PlayerState m_player;
    Native::Scratch m_files;
    std::optional<FilePickup> m_pickup;
    std::optional<Transfer> m_transfer;
};

[[nodiscard]] Storage& Saves();
[[nodiscard]] CoSave::Callbacks Serialization();
void WatchStorage();
void ObservedWorld();
} // namespace Runtime
} // namespace Coop
