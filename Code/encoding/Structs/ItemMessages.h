#pragma once

#include <Wire/Message.h>
#include <Structs/WorldMessages.h>
#include <Structs/ActorWhereabouts.h>
#include <Structs/BodyFrame.h>
#include <Structs/GameId.h>
#include <Structs/GraphOps.h>
#include <Structs/Inventory.h>
#include <Structs/Perks.h>
#include <Structs/Recipe.h>
#include <Structs/RecordPart.h>
#include <Structs/ScriptValue.h>
#include <Wire/Archive.h>
#include <Wire/Buffer.h>
#include <Wire/Serialization.h>
#include <algorithm>
#include <array>
#include <optional>

namespace Payloads
{
// The party's income (inventory-changes.md, "Gold"): another player gained Added of Gold001 (0xF); this game's player
// gains it too, and its HUD shows it. A host script's spend on this game's player comes as a negative Added.
struct PartyGold
{
    static inline const GameId kGold{0, 0xF};

    bool operator==(const PartyGold&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Wire::As<uint32_t>(Added)); }

    int32_t Added{};
};

// A party item (inventory-changes.md, "Party items"): every player carries Item.Count of that stack ("[Q] <name>", its
// extra data), 0 for none.
struct PartyItem
{
    bool operator==(const PartyItem&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Item, Wire::As<uint32_t>(Shown), Wire::As<uint32_t>(Converted), Wear); }

    Inventory::Entry Item{};
    // The change for this game's HUD to show ("Iron Sword removed"); 0 on the game whose engine showed it.
    int32_t Shown{};
    // To the player who found it: how many of its own plain stack to rename to the tag (the host decided it is the party's).
    int32_t Converted{};
    // The story put it on its player (RequestInventoryChanges::Wear): each game's player wears its copy.
    bool Wear{};
};

// A key or the story's gift another player got: this game's player gets its own plain copy (a key: one, if it has none).
struct ItemGift
{
    bool operator==(const ItemGift&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Item, TopUp, Wear); }

    Inventory::Entry Item{};
    bool TopUp{}; // a key: one, only for a player carrying none
    bool Wear{};  // the story put it on its player: this one wears its copy too
};

// Every party item (a join): every player carries these stacks, and no other "[Q] " stack.
struct PartyItems
{
    bool operator==(const PartyItems&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Wire::List(Items, kMaxItems)); }

    std::vector<Inventory::Entry> Items;
    static constexpr uint64_t kMaxItems = 4096; // generous: the quest items a party holds
};

// Player-made potions' recipes (Recipe): before its first message naming one, a game not yet told gets it, a guest's
// to the host and the host's to each guest (docs/design/crafted-potions.md).
struct Recipes
{
    bool operator==(const Recipes&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Wire::List(Known, 0xFFFF)); }

    std::vector<Recipe> Known;
};
} // namespace Payloads

struct NotifyPartyGold final : MessageOf<Payloads::PartyGold, kNotifyPartyGold> {};
struct NotifyPartyItem final : MessageOf<Payloads::PartyItem, kNotifyPartyItem> {};
struct NotifyPartyItems final : MessageOf<Payloads::PartyItems, kNotifyPartyItems> {};
struct NotifyItemGift final : MessageOf<Payloads::ItemGift, kNotifyItemGift> {};
struct RecipesRequest final : MessageOf<Payloads::Recipes, kRecipesRequest> {};
struct NotifyRecipes final : MessageOf<Payloads::Recipes, kNotifyRecipes> {};

namespace Payloads
{
// Positive Item.Count takes from the container; negative stores in it. Actors use their session id.
struct ContainerTransfer
{
    GameId Container{};
    uint32_t ContainerActorId{};
    Inventory::Entry Item;
    bool Steal{};
    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        aArchive(Container, ContainerActorId, Item, Steal);
    }
    bool operator==(const ContainerTransfer&) const noexcept = default;
};
} // namespace Payloads
struct ContainerTransferRequest final : MessageOf<Payloads::ContainerTransfer, kContainerTransferRequest> {};

// Dropped items (docs/design/dropped-items.md): a guest's drop and pickups go through the host's game, which makes
// and deletes the one reference the party sees.

namespace Payloads
{
// A guest's player dropped an item: its game made Tag (its own reference's form id) with Item's count and extra data
// at Placement; the host's game makes the party's.
struct DropItem
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Tag, Item, Placement); }
    bool operator==(const DropItem&) const noexcept = default;

    uint32_t Tag{};
    Inventory::Entry Item{};
    ObjectChange::Placement Placement{};
};
} // namespace Payloads
struct DropItemRequest final : MessageOf<Payloads::DropItem, kDropItemRequest> {};

namespace Payloads
{
// To the dropper: the host's game made its drop Tag as Object (a created id), whose twin its own reference is; an empty
// Object: the host's game cannot make it (not in its game), it stays the dropper's own.
struct ItemDropped
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Tag, Object); }
    bool operator==(const ItemDropped&) const noexcept = default;

    uint32_t Tag{};
    GameId Object{};
};
} // namespace Payloads
struct NotifyItemDropped final : MessageOf<Payloads::ItemDropped, kNotifyItemDropped> {};

namespace Payloads
{
// A guest's player picks up the party's item Object, or its own drop Tag the host has not answered yet.
struct PickUpRequest
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Object, Tag); }
    bool operator==(const PickUpRequest&) const noexcept = default;

    GameId Object{};
    uint32_t Tag{};
};
} // namespace Payloads
struct PickUpRequest final : MessageOf<Payloads::PickUpRequest, kPickUpRequest> {};

namespace Payloads
{
// To the picker: it was first, the item is its own (Item: what the host's reference held); gone from the world.
struct PickUp
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Object, Tag, Item); }
    bool operator==(const PickUp&) const noexcept = default;

    GameId Object{};
    uint32_t Tag{};
    Inventory::Entry Item{};
};
} // namespace Payloads
struct NotifyPickUp final : MessageOf<Payloads::PickUp, kNotifyPickUp> {};

namespace Payloads
{
struct InventoryChanges
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(SessionId, Item, Drop); }
    bool operator==(const InventoryChanges&) const noexcept = default;

    uint32_t SessionId{};
    Inventory::Entry Item{};
    bool Drop = false;
};
} // namespace Payloads
struct NotifyInventoryChanges final : MessageOf<Payloads::InventoryChanges, kNotifyInventoryChanges> {};

namespace Payloads
{
struct InventoryChangesRequest
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        aArchive(SessionId, Item, Drop, UpdateClients, NewPartyItem, StoryGiven, AliasHeld, Wear, MovedWithActor);
    }
    bool operator==(const InventoryChangesRequest&) const noexcept = default;

    uint32_t SessionId{};
    Inventory::Entry Item{};
    bool Drop = false;
    bool UpdateClients = true;
    // A party item arriving, decided by the host's game (shared-items.md): its stack renamed in place; the story gave it.
    bool NewPartyItem = false;
    bool StoryGiven = false;
    // A guest's arrival: its stack a quest alias holds (the host decides whether it is the party's).
    bool AliasHeld = false;
    // The story put it on (a quest's script's EquipItem): every player wears its party copy.
    bool Wear = false;
    // The actor a party stack moved to (a removal: a sale's merchant) or came from (an arrival: a purchase's), its
    // session id; a world container reports its own change.
    uint32_t MovedWithActor{};
};
} // namespace Payloads
struct RequestInventoryChanges final : MessageOf<Payloads::InventoryChangesRequest, kRequestInventoryChanges> {};
