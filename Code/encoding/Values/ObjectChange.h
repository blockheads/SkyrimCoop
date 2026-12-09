#pragma once

#include <Values/GameId.h>
#include <Values/Inventory.h>
#include <Wire/Archive.h>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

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
        kMove,      // Data: position and angle (Wire::ToBytes of 6 floats)
        kScale,     // Value: percent
        kOwner,     // Item: the owner, none for no owner
        kContents,  // Data: every item a container holds (Wire::ToBytes of Contents), the host's leveled roll;
                    // Stacks: those with extra data
        kBase,      // Item: its base, the host's pick for one placed with a leveled base
        kCreate,    // the host's game made Object (kCreatedModId): Item its base, Data where (Wire::ToBytes of a
                    // Placement); an item's count and extra data in Stacks (one)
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

    // A container's item and how many it holds.
    struct ItemCount
    {
        GameId Item;
        int32_t Count{};

        bool operator==(const ItemCount&) const noexcept = default;
        template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Item, Count); }
    };

    // kContents' Data: every item a container holds.
    struct Contents
    {
        std::vector<ItemCount> Items;

        bool operator==(const Contents&) const noexcept = default;
        template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Wire::List(Items, kMaxStacks)); }
    };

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
