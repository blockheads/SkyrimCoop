#pragma once
#include <Values/Arrival.h>
#include <array>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace Coop
{
enum class EquipmentAccess : uint8_t
{
    Busy,
    Unavailable,
    Observed,
    Issued
};

struct EquipmentRead
{
    EquipmentAccess access{};
    Bag bag;
    Bag aliases; // Ordinary-looking copies that carry an alias without the quest-object flag.
};

using CharacterRoster = std::map<PlayerId, Character>;

// The previous roster is borrowed while selecting who follows a completed host load.
struct ReloadContext
{
    bool wiped{};
    const CharacterRoster* waiting{};
};

using PoolDamage = std::array<float, 3>;

struct GuestSample
{
    CharacterId id{};
    uint64_t account{};
    ActorLife body;
    std::optional<Location> place;
    float playedSeconds{}; // Since this guest's last full sheet. Never part of the wire or co-save.
    std::optional<PoolDamage> damage;
    std::optional<Pose> heldDrop; // A guest can carry a drop before the host loads its cell.
};

using GuestSamples = std::vector<GuestSample>;

// The transfer limit applies to the complete pair, including the SKSE container, and is
// smaller than SKSE's per-record limit. SaveTransfer::kMaxSave controls transfer admission.
struct NativeSave
{
    std::string game;
    std::string coSave; // Complete .skse file, including the other plugins.
    bool operator==(const NativeSave&) const = default;
};

// Skyrim files a character by this local catalogue pair. It never comes from a guest image.
struct SaveIdentity
{
    uint32_t id{};
    bool modded{};
    bool operator==(const SaveIdentity&) const = default;
};

struct SaveCatalogue
{
    SaveIdentity current;
    bool gameModded{};
};

enum class LoadResult : uint8_t
{
    Playing,
    Requested,
    Pending,
    Reverting,
    Refused,
    Loaded,
    Failed
};
struct FilePickup
{
    SaveKey key;
    std::optional<NativeSave> files;
};
struct LoadObservation
{
    SaveKey key;
    LoadResult result{};
};
struct SaveBoundary
{
    bool unrecordedInventory{};
    bool nativeChanges{};
    bool available{};
};
enum class SaveStep : uint8_t
{
    Wait,
    Capture,
    Expire
};
enum class CharacterSource : uint8_t
{
    Joining,
    Carried
};
enum class LoadStep : uint8_t
{
    Ignore,
    Wait,
    Resume,
    Replace,
    Stop
};
struct EquipmentPair
{
    const Quantity& carried;
    const Quantity& worn;
    [[nodiscard]] bool Matches() const;
    [[nodiscard]] bool CanEquip(bool aAmmo) const;
};
} // namespace Coop
