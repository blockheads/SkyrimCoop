#pragma once
#include <Values/Arrival.h>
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

// Borrowed only while selecting the roster before a host load.
struct ReloadContext
{
    bool wiped{};
    const CharacterRoster* waiting{};
};

struct GuestSample
{
    CharacterId id{};
    uint64_t account{};
    ActorLife body;
    std::optional<Location> place;
    float playedSeconds{}; // Since this guest's last full sheet. Never part of the wire or co-save.
};

using GuestSamples = std::vector<GuestSample>;

struct RestoredBody
{
    std::optional<ActorReport> appearance;
    std::optional<MotionState> position;
    std::optional<GraphPoint> graph;
};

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

enum class SaveResult : uint8_t
{
    Waiting,
    Busy,
    Refused,
    Writing,
    Saved,
    Failed,
    TimedOut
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
} // namespace Coop
