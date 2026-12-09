#pragma once

#include <Wire/Message.h>
#include <Values/GameId.h>
#include <Values/Inventory.h>
#include <Values/ObjectChange.h>
#include <Values/WorldState.h>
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
