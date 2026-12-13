#pragma once
#include <Values/ActorMotion.h>
#include <Values/ActorPresentation.h>
#include <Values/BodyMotion.h>
#include <Values/CharacterSheet.h>
#include <Values/GraphPlayback.h>
#include <Values/Holdings.h>
#include <Values/StoryReward.h>
#include <map>
#include <optional>
#include <vector>

namespace Coop
{
enum class CharacterId : uint64_t
{
};
enum class StoryId : uint64_t
{
};
struct SaveKey
{
    WorldId world{};
    ActionId action{};
    template <class T> void Fields(T& a) noexcept
    {
        a(world, action);
    }
    bool operator==(const SaveKey&) const = default;
};
struct Gift
{
    ItemId item{};
    int32_t count{};
    bool key{};
    std::optional<StoryReward> change;
    bool dress{};
    template <class T> void Fields(T& a) noexcept
    {
        a(item, count, key, change, dress);
    }
    bool operator==(const Gift&) const = default;
};

struct ScriptFieldUpdate
{
    CharacterId id{};
    ActorLife body{};
    ScriptUpdates quests;

    template <class T> void Fields(T& a) noexcept
    {
        a(id, body, Wire::List(quests, kMaxPersonalQuests));
    }
    bool operator==(const ScriptFieldUpdate&) const = default;
};

struct Character
{
    CharacterId id{};
    ActorLife body{};
    Bag bag;
    StoryId lastWorld{};
    uint64_t receivedThrough{};
    bool alive{true};
    uint64_t account{};
    std::optional<CharacterSheet> sheet;
    // Only a world save carries the destination. Portable profiles keep no place in another world.
    std::optional<Location> position;
    template <class T> void Fields(T& a) noexcept
    {
        a(id, body, Wire::List(bag, 65536), lastWorld, receivedThrough, alive, account, sheet);
    }
    bool operator==(const Character&) const = default;
};

// Host references in this save only. A character survives a seat change, death and a temporary absence.
struct SavedCompanion
{
    uint32_t form{};
    uint32_t base{};
    CharacterId character{};
    template <class T> void Fields(T& a) noexcept
    {
        a(form, base, character);
    }
    bool operator==(const SavedCompanion&) const = default;
};

struct SavedStock
{
    SubjectId merchant{};
    ItemId item{};
    uint64_t revision{};
    int32_t count{};
    int32_t till{};
    template <class T> void Fields(T& a) noexcept
    {
        a(merchant, item, revision, count, till);
    }
    bool operator==(const SavedStock&) const = default;
};

struct SavedInventory
{
    std::vector<LooseItem> objects;
    // Co-save v23 reserves both lists. Validate older records on read and write empty lists.
    // Live bindings travel on their stacks. Merchant stock belongs to the native save.
    std::vector<AliasStack> legacyAliases;
    std::vector<SavedStock> legacyStock;
    template <class T> void Fields(T& a) noexcept
    {
        a(Wire::List(objects, 1000000), Wire::List(legacyAliases, 65536), Wire::List(legacyStock, 65536));
    }
    bool operator==(const SavedInventory&) const = default;
};

// The co-op section of the co-save. Only the selected character travels with a guest's image.
struct WorldSave
{
    static constexpr uint32_t kVersion = 23;
    uint32_t version{kVersion};
    SaveKey key;
    StoryId story{};
    CharacterId player{}; // The character at this keyboard, independent of connection and roster order.
    std::vector<Gift> rewards;
    std::vector<Character> characters;
    SavedInventory inventory;
    std::vector<ActorRecord> actors;
    std::vector<MotionState> motion;
    std::vector<GraphPoint> graphs;
    std::vector<BodySample> bodies;
    std::vector<SavedCompanion> followers;
    std::vector<SavedCompanion> horses;
    template <class T> void Fields(T& a) noexcept
    {
        a(version);
        if constexpr (T::kReading)
            if (version != kVersion)
                return;
        const auto saved = [](auto& aFields, Character& aCharacter) { aFields(aCharacter, aCharacter.position); };
        a(key, story, player, Wire::List(rewards, 1000000), Wire::List(characters, 65536, saved), inventory,
          Wire::List(actors, 65536), Wire::List(motion, 65536), Wire::List(graphs, 65536), Wire::List(bodies, 65536),
          Wire::List(followers, 65536), Wire::List(horses, 65536));
    }
    bool operator==(const WorldSave&) const = default;
};
} // namespace Coop
