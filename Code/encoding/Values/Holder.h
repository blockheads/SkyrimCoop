#pragma once
#include <Values/Holdings.h>

namespace Coop
{
// A placed container has no life. An NPC, including a corpse, has the life of its current registration.
struct HolderId
{
    SubjectId object{};
    LifeId life{};
    ActionId birth{}; // Host allocation of a runtime-created container, never a local FF number.
    template <class T> void Fields(T& a) noexcept
    {
        a(object, life, birth);
    }
    // A container the game's data placed, not a body or one created while playing.
    [[nodiscard]] bool Placed() const
    {
        return life == LifeId{} && birth == ActionId{};
    }
    auto operator<=>(const HolderId&) const = default;
};

// Direction and Skyrim's removal reason are independent. Never infer one from the other.
enum class HolderReason : uint8_t
{
    Remove = 0,
    Steal = 1,
    Sale = 2,
    Container = 4,
    Teammate = 5
};

struct HolderAction
{
    bool store{};
    HolderReason reason{};
    bool gift{};
    template <class T> void Fields(T& a) noexcept
    {
        a(store, reason, gift);
    }
    bool operator==(const HolderAction&) const = default;
};

namespace HolderActions
{
inline constexpr HolderAction Take{false, HolderReason::Remove};
inline constexpr HolderAction Steal{false, HolderReason::Steal};
inline constexpr HolderAction Store{true, HolderReason::Container};
inline constexpr HolderAction Give{true, HolderReason::Container, true};
inline constexpr HolderAction Receive{false, HolderReason::Container, true};
} // namespace HolderActions

struct HolderMove
{
    HolderAction action{};
    Quantity stack;
    template <class T> void Fields(T& a) noexcept
    {
        a(action, stack);
    }
    bool operator==(const HolderMove&) const = default;
};

// Receipt for a single native transfer. The holder can be an actor or its vendor chest.
struct HolderBinding
{
    HolderId holder;
    HolderMove move;
    template <class T> void Fields(T& a) noexcept
    {
        a(holder, move);
    }
    bool operator==(const HolderBinding&) const = default;
};

// The price is the player's own Speech/perk result. The host owns what is available.
struct BarterPrice
{
    ActionId revision{};
    int32_t unit{};
    int32_t till{};
    SubjectId goods{}; // a loose item on the shop floor, none for the merchant's own stock
    template <class T> void Fields(T& a) noexcept
    {
        a(revision, unit, till, goods);
    }
    bool operator==(const BarterPrice&) const = default;
};

struct ShopStock
{
    HolderId merchant;
    ActionId revision{};
    Bag carried;
    uint32_t chest{};
    Bag stored;
    template <class T> void Fields(T& a) noexcept
    {
        a(merchant, revision, Wire::List(carried, 65536), chest, Wire::List(stored, 65536));
    }
    bool operator==(const ShopStock&) const = default;
};

struct ShopView
{
    uint64_t opening{};
    ShopStock stock;
    template <class T> void Fields(T& a) noexcept
    {
        a(opening, stock);
    }
    bool operator==(const ShopView&) const = default;
};

struct BarterResult
{
    uint64_t press{};
    std::optional<Reason> refusal;
    template <class T> void Fields(T& a) noexcept
    {
        a(press, refusal);
    }
    bool operator==(const BarterResult&) const = default;
};

// The host keeps the Papyrus stack. The picker only needs the two bodies and the native menu arguments.
struct GiftOffer
{
    uint64_t ticket{};
    ActorLife picker;
    ActorLife provider;
    uint32_t filter{};
    bool giving{};
    bool showStolen{};
    bool useFavorPoints{};
    bool cancelled{};
    template <class T> void Fields(T& a) noexcept
    {
        a(ticket, picker, provider, filter, giving, showStolen, useFavorPoints, cancelled);
    }
    bool operator==(const GiftOffer&) const = default;
};

struct HolderRequest
{
    ActorLife actor;
    HolderId holder;
    uint64_t press{};
    std::optional<HolderMove> move;    // absent on open, empty holder on close
    std::optional<BarterPrice> barter; // present even on a shop open
    uint64_t gift{};                   // ticket on a selection or its ordered close (no move)
    template <class T> void Fields(T& a) noexcept
    {
        a(actor, holder, press, move, barter, gift);
    }
    bool operator==(const HolderRequest&) const = default;
};

struct HolderContents
{
    HolderId holder;
    ActionId revision{};
    Bag items;
    template <class T> void Fields(T& a) noexcept
    {
        a(holder, revision, Wire::List(items, 65536));
    }
    bool operator==(const HolderContents&) const = default;
};

// Sent only to the viewer, after the contents that answered this opening.
struct HolderOpened
{
    uint64_t opening{};
    ActionId revision{};
    template <class T> void Fields(T& a) noexcept
    {
        a(opening, revision);
    }
    bool operator==(const HolderOpened&) const = default;
};
} // namespace Coop
