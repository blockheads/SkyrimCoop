#pragma once
#include <Values/WorldObject.h>

namespace Coop
{
// The origin is always the authenticated guest's current character.
struct ScriptPlacement
{
    uint32_t base{};
    uint32_t count{1};
    bool persistent{}, disabled{};
    bool actor{}; // PlaceActorAtMe supplies a level modifier instead of count and flags.
    uint32_t level{4};
    template <class T> void Fields(T& a) noexcept
    {
        a(base, count, persistent, disabled, actor, level);
    }
    bool operator==(const ScriptPlacement&) const = default;
};

struct ScriptPlace
{
    ActorLife player;
    uint64_t ticket{};
    ScriptPlacement what;
    bool disable{}; // Only a ticket returned for a temporary static can be consumed this way.
    template <class T> void Fields(T& a) noexcept
    {
        a(player, ticket, disable);
        if (!disable)
            a(what);
    }
    bool operator==(const ScriptPlace&) const = default;
};

// Neither identity means None. Local forms, handles and VM stack ids never serve as reply keys.
struct ScriptPlaced
{
    ActorLife player;
    uint64_t ticket{};
    ActorLife actor;
    ObjectId object;
    bool marker{};
    template <class T> void Fields(T& a) noexcept
    {
        a(player, ticket, actor, object, marker);
    }
    bool operator==(const ScriptPlaced&) const = default;
};
} // namespace Coop
