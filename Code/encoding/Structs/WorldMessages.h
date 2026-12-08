#pragma once

#include <Wire/Message.h>
#include <Structs/GameId.h>
#include <Structs/Inventory.h>
#include <Wire/Buffer.h>
#include <array>
#include <cstdint>
#include <cstring>
#include <deque>
#include <list>
#include <map>
#include <memory>
#include <queue>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Payloads
{
struct Activate
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Id, CellId, ActivatorId, NpcId); }
    bool operator==(const Activate&) const noexcept = default;

    GameId Id;
    uint32_t NpcId{};
    GameId CellId;
    uint32_t ActivatorId{};
};
} // namespace Payloads
struct ActivateRequest final : MessageOf<Payloads::Activate, kActivateRequest> {};

// A reference whose change record holds these flags (TESObjectREFR::ChangeFlags) in the sender's game.
struct ChangedReference
{
    GameId Id;
    uint32_t Flags{};

    bool operator==(const ChangedReference&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Id, Flags); }
};

namespace Payloads
{
// A guest's cell finished loading: it asks for the host's state of the references there (world-state sync, step 2).
// Changed: the ones its own game holds changes for, so those go back to the host's state too.
struct CellState
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        aArchive(Cell, Wire::List(Changed, kMaxChanged));
    }
    bool operator==(const CellState&) const noexcept = default;

    // A cell holds a few thousand references at most; more is a corrupt count.
    static constexpr uint64_t kMaxChanged = 0x4000;
    GameId Cell;
    std::vector<ChangedReference> Changed;
};
} // namespace Payloads
struct CellStateRequest final : MessageOf<Payloads::CellState, kCellStateRequest> {};

namespace Payloads
{
// A guest's world-mutating console command forwarded to the host (HostObjects).
struct ConsoleCommand
{
    static constexpr size_t kMaxLine = 512;

    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(TargetActorId, TargetObject, Line); }
    bool operator==(const ConsoleCommand&) const noexcept = default;

    uint32_t TargetActorId{0};
    GameId TargetObject;
    std::string Line;
};
} // namespace Payloads
struct ConsoleCommandRequest final : MessageOf<Payloads::ConsoleCommand, kConsoleCommandRequest> {};

namespace Payloads
{
// A guest's container changed (its player took or stored an item): a proposal, as the count it holds now and the
// stacks of them with extra data (an enchantment, tempering...).
struct ContainerChange
{
    static constexpr size_t kMaxStacks = 4096;


    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        aArchive(Container, Item, Count, Wire::List(Stacks, kMaxStacks));
    }
    bool operator==(const ContainerChange&) const noexcept = default;

    GameId Container;
    GameId Item;
    uint32_t Count{};
    std::vector<Inventory::Entry> Stacks;
};
} // namespace Payloads
struct ContainerChangeRequest final : MessageOf<Payloads::ContainerChange, kContainerChangeRequest> {};

namespace Payloads
{
struct LockChange
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Id, CellId, IsLocked, Wire::Bits<8>(LockLevel)); }
    bool operator==(const LockChange&) const noexcept = default;

    GameId Id;
    GameId CellId;
    bool IsLocked{};
    uint8_t LockLevel{};
};
} // namespace Payloads
struct LockChangeRequest final : MessageOf<Payloads::LockChange, kLockChangeRequest> {};

// World state from the host's game (docs/design/world-state-sync.md, step 4).

struct GlobalValue
{
    GameId Id;
    float Value{};

    bool operator==(const GlobalValue&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Id, Value); }
};

// A global as the host's game reads it, not sent as is.
struct HostGlobal
{
    GameId Id;
    float Value{};
    bool Clock{}; // the calendar's (GameHour, GameDaysPassed...): HostClock shares those
};

namespace Payloads
{
// The host's global variables that changed; a joining player gets all of them.
struct Globals
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Wire::List(Values, kMaxGlobals)); }
    bool operator==(const Globals&) const noexcept = default;

    static constexpr uint64_t kMaxGlobals = 0x10000; // Skyrim has about 1100
    std::vector<GlobalValue> Values;
};
} // namespace Payloads
struct NotifyGlobals final : MessageOf<Payloads::Globals, kNotifyGlobals> {};

// A quest's objective with a state other than hidden (0 hidden, 1 displayed, 2/3 completed, 4/5 failed).
struct QuestObjective
{
    uint16_t Index{};
    uint8_t State{};

    bool operator==(const QuestObjective&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Index, State); }
};

// What fills a reference alias: none, a reference (by id), or one the host's game created (Created: its id is
// that game's own, so it cannot be sent by id).
// A reference alias's fill. A reference the host's game created goes by its session id (ObjectChange::kCreatedModId)
// once it went out; one never sent is HostOnly (a guest leaves the role). A plugin's names where it lives (Cell: its
// cell, or outdoors its worldspace and grid cell) for a guest whose game has to read it from the plugin.
struct QuestAliasFill
{
    uint32_t AliasId{};
    GameId Ref;
    bool HostOnly{};
    GameId Cell;
    int16_t GridX{};
    int16_t GridY{};
    uint32_t ActorId{}; // a created actor's session id, resolved to its existing copy

    bool operator==(const QuestAliasFill&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(AliasId, Ref, HostOnly, Cell, Wire::As<uint16_t>(GridX), Wire::As<uint16_t>(GridY), ActorId); }
};

// A location alias's fill (none: cleared).
struct QuestLocationFill
{
    uint32_t AliasId{};
    GameId Location;

    bool operator==(const QuestLocationFill&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(AliasId, Location); }
};

// A quest as the host's game holds it: flags Running (0x1), Completed (0x2), Failed (0x40), StageWait (0x80), the stage, the
// stages done (ascending), objectives, and every reference alias while it runs.
struct QuestState
{
    // The TESQuest flags it carries: running (0x1), completed (0x2), failed (0x40), starting (StageWait, 0x80).
    static constexpr uint16_t kFlags = 0x1 | 0x2 | 0x40 | 0x80;

    GameId Id;
    uint16_t Flags{};
    uint16_t CurrentStage{};
    std::vector<uint16_t> DoneStages;
    std::vector<QuestObjective> Objectives;
    std::vector<QuestAliasFill> Aliases;
    std::vector<QuestLocationFill> Locations;

    // Skyrim has about 1500 quests; more than this per quest is a corrupt count.
    static constexpr uint64_t kMaxPerQuest = 0x1000;
    bool operator==(const QuestState&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        aArchive(Id, Flags, CurrentStage, Wire::List(DoneStages, kMaxPerQuest), Wire::List(Objectives, kMaxPerQuest),
                 Wire::List(Aliases, kMaxPerQuest), Wire::List(Locations, kMaxPerQuest));
    }
};

namespace Payloads
{
// The host's quests that changed; a joining player gets every quest (Join: applied as a save load does).
struct Quests
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        aArchive(Join, Wire::List(Quests, kMaxQuests));
    }
    bool operator==(const Quests&) const noexcept = default;

    static constexpr uint64_t kMaxQuests = 0x10000; // Skyrim has about 1500
    std::vector<QuestState> Quests;
    bool Join{};
};
} // namespace Payloads
struct NotifyQuests final : MessageOf<Payloads::Quests, kNotifyQuests> {};

// A world object changing on the host's game in a way no other message carries (steps 5 and 6): a script's event (a
// door it activated by a reference, `Activate(Self)`, or an animation it played), a container's count of an item, or a
// reference's state, as one value its row packs (client `engine/ReferenceStates.cpp`).
struct ObjectChange
{
    enum class Kind : uint8_t
    {
        kActivate,
        kAnimation,
        kItems, // a container holds Value of Item now, Stacks those of them with extra data
        // States, from here on: Value.
        kEnabled,
        kLock,
        kSaveData, // Value: the change flags, Data: what the reference's save holds for them (FormState)
        kOpenState, // Value: 1 open
        kMove,      // Data: position and angle, 6 floats
        kScale,     // Value: percent
        kOwner,     // Item: the owner, none for no owner
        kContents,  // Data: every item a container holds (ItemCount each, PackContents), the host's leveled roll;
                    // Stacks: those with extra data
        kBase,      // Item: its base, the host's pick for one placed with a leveled base
        kCreate,    // the host's game made Object (kCreatedModId): Item its base, Data where (PackPlacement);
                    // an item's count and extra data in Stacks (one)
        kRecord,    // Value: the row flags the host's change record holds; a guest's record is made the same
        kGraph,     // Data: its behaviour graphs' state as a save keeps it (a lever's, a claw ring's), at a cell load
        kHarvested, // Value: 1 a plant or tree picked (its form flag 0x2000)
        kMotion,    // Value: the motion type a script last gave it (ScriptMotion::Pack): a tripwire or trap keyframed
        kDestruction, // Value: a destructible's health (DestructionRow): a web cut, a barricade broken
        kCellFlags,   // Object: a cell; Value: its flags a save keeps (FormChangeRows::cCellSavedFlags): a shop opened
    };

    // The mod id of a reference the host's game created (its 0xFF id's low bits as the base id): each game makes its
    // own, mapped by the guest.
    static constexpr uint32_t kCreatedModId = 0xFFFFFFFF;

    // Where a created reference goes: its cell, or its worldspace outdoors (either may be none), position and angle.
    struct Placement
    {
        GameId Cell;
        GameId WorldSpace;
        std::array<float, 3> Position{};
        std::array<float, 3> Rotation{};

        bool operator==(const Placement&) const noexcept = default;
        template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Cell, WorldSpace, Position, Rotation); }
    };

    static std::string PackPlacement(const Placement& acPlacement) noexcept
    {
        std::string data;
        for (const uint32_t cId : {acPlacement.Cell.ModId, acPlacement.Cell.BaseId, acPlacement.WorldSpace.ModId, acPlacement.WorldSpace.BaseId})
            Append(data, cId);
        for (const float cValue : acPlacement.Position)
            Append(data, cValue);
        for (const float cValue : acPlacement.Rotation)
            Append(data, cValue);
        return data;
    }

    static bool UnpackPlacement(const std::string& acData, Placement& aPlacement) noexcept
    {
        if (acData.size() != 4 * sizeof(uint32_t) + 6 * sizeof(float))
            return false;
        aPlacement.Cell = GameId(Load<uint32_t>(acData, 0), Load<uint32_t>(acData, 4));
        aPlacement.WorldSpace = GameId(Load<uint32_t>(acData, 8), Load<uint32_t>(acData, 12));
        size_t at = 16;
        for (float& value : aPlacement.Position)
            value = Load<float>(acData, std::exchange(at, at + sizeof(float)));
        for (float& value : aPlacement.Rotation)
            value = Load<float>(acData, std::exchange(at, at + sizeof(float)));
        return true;
    }

    // A container's item and how many it holds.
    struct ItemCount
    {
        GameId Item;
        int32_t Count{};

        bool operator==(const ItemCount& acRhs) const noexcept { return Item == acRhs.Item && Count == acRhs.Count; }
    };

    // kContents' Data: mod id, base id and count, 32 bits each.
    static std::string PackContents(const std::vector<ItemCount>& acItems) noexcept
    {
        std::string data;
        for (const auto& cItem : acItems)
            for (const uint32_t cValue : {cItem.Item.ModId, cItem.Item.BaseId, static_cast<uint32_t>(cItem.Count)})
                Append(data, cValue);
        return data;
    }

    static std::vector<ItemCount> UnpackContents(const std::string& acData) noexcept
    {
        constexpr size_t cEntry = 3 * sizeof(uint32_t);
        std::vector<ItemCount> items;
        for (size_t at = 0; at + cEntry <= acData.size(); at += cEntry)
            items.push_back({GameId(Load<uint32_t>(acData, at), Load<uint32_t>(acData, at + 4)), static_cast<int32_t>(Load<uint32_t>(acData, at + 8))});
        return items;
    }

    // A value's bytes onto aData, and back from aData at aAt (the caller checked the size): little-endian, as the
    // engine and every player's machine are.
    template <class T> static void Append(std::string& aData, const T& acValue) noexcept
    {
        const auto cBytes = std::bit_cast<std::array<char, sizeof(T)>>(acValue);
        aData.insert(aData.end(), cBytes.begin(), cBytes.end());
    }
    template <class T> static T Load(std::string_view aData, size_t aAt) noexcept
    {
        std::array<char, sizeof(T)> bytes{};
        std::ranges::copy(aData.substr(aAt, sizeof(T)), bytes.begin());
        return std::bit_cast<T>(bytes);
    }

    // The kinds that carry Data, and those that carry Item.
    static bool HasData(Kind aKind) noexcept
    {
        return aKind == Kind::kSaveData || aKind == Kind::kMove || aKind == Kind::kContents || aKind == Kind::kCreate ||
               aKind == Kind::kGraph;
    }
    static bool HasItem(Kind aKind) noexcept
    {
        return aKind == Kind::kItems || aKind == Kind::kOwner || aKind == Kind::kBase || aKind == Kind::kCreate;
    }
    // The kinds that carry items' extra data (enchantment, tempering, a name...).
    static bool HasStacks(Kind aKind) noexcept
    {
        return aKind == Kind::kItems || aKind == Kind::kContents || aKind == Kind::kCreate;
    }

    Kind Type{};
    GameId Object;
    GameId Activator;              // kActivate: the reference that activated it
    uint8_t OpenState{};             // kActivate: the door's open state before
    std::string Animation; // kAnimation: PlayAnimationAndWait's, empty for PlayAnimation
    std::string Event;     // kAnimation
    GameId Item;                   // kItems: the base item; kOwner: the owner; kBase: the base
    uint32_t Value{};                // a state's; kItems: the count; kAnimation: the puller's character session id, or 0
    std::string Data;      // kSaveData, kMove, kContents
    std::vector<Inventory::Entry> Stacks; // HasStacks: items with extra data, each its count

    static constexpr uint64_t kMaxStacks = 0x1000;
    bool operator==(const ObjectChange&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        aArchive(Type, Object);
        if (Type == Kind::kActivate)
            aArchive(Activator, Wire::Bits<8>(OpenState));
        else if (Type == Kind::kAnimation)
            aArchive(Animation, Event, Value);
        else
        {
            if (HasItem(Type))
                aArchive(Item);
            aArchive(Value);
            if (HasData(Type))
                aArchive(Data);
            if (HasStacks(Type))
                aArchive(Wire::List(Stacks, kMaxStacks));
        }
    }
};

namespace Payloads
{
// The host's world objects' changes since the last, in the order its game had them; or, with Cell, the state of that
// cell's references a guest asked for when it loaded (CellStateRequest).
struct ObjectChanges
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        aArchive(Cell, Wire::List(Changes, kMaxChanges));
    }
    bool operator==(const ObjectChanges&) const noexcept = default;

    // Set: that cell's state, for a guest that has it loaded.
    GameId Cell;
    static constexpr uint64_t kMaxChanges = 0x1000;
    std::vector<ObjectChange> Changes;
};
} // namespace Payloads
struct NotifyObjectChanges final : MessageOf<Payloads::ObjectChanges, kNotifyObjectChanges> {};

namespace Payloads
{
// A guest's own change to a world object's state (its player cut a web): a proposal, as the row it reads now. The host
// takes only the kinds a guest may propose (HostObjects::OnObjectState).
struct ObjectState
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Change); }
    bool operator==(const ObjectState&) const noexcept = default;

    ObjectChange Change;
};
} // namespace Payloads
struct ObjectStateRequest final : MessageOf<Payloads::ObjectState, kObjectStateRequest> {};
