#pragma once

#include <optional>
#include <variant>

struct Actor;
struct TESObjectREFR;
class OwnedRef;
class CopyRef;

// Proof, inside one hook call, of which side of an actor this game has. Never stored (docs/design/ownership.md,
// phase 5).
using ActorSide = std::variant<OwnedRef, CopyRef>;

// The tokens' only maker: the actor's copy flag, read once. None for no actor (or one with no extension).
[[nodiscard]] std::optional<ActorSide> SideOf(Actor* apActor) noexcept;
// Any reference's: none for one that is not an actor.
[[nodiscard]] std::optional<ActorSide> SideOfReference(TESObjectREFR* apReference) noexcept;

// This game simulates it (with or without a session).
class OwnedRef
{
public:
    [[nodiscard]] Actor* operator->() const noexcept { return m_pActor; }
    [[nodiscard]] Actor* Get() const noexcept { return m_pActor; }

private:
    friend std::optional<ActorSide> SideOf(Actor* apActor) noexcept;
    explicit OwnedRef(Actor* apActor) noexcept
        : m_pActor(apActor)
    {
    }
    Actor* m_pActor;
};

// Another game's: this game only shows it.
class CopyRef
{
public:
    [[nodiscard]] Actor* operator->() const noexcept { return m_pActor; }
    [[nodiscard]] Actor* Get() const noexcept { return m_pActor; }

private:
    friend std::optional<ActorSide> SideOf(Actor* apActor) noexcept;
    explicit CopyRef(Actor* apActor) noexcept
        : m_pActor(apActor)
    {
    }
    Actor* m_pActor;
};
