#pragma once

#include <optional>

struct Actor;

// Proof, inside one hook call, of which side of an actor this game has: made only by Actor::AsOwned / AsCopy from
// ActorExtension's copy flag. Never stored (docs/design/ownership.md, phase 5).

// This game simulates it (with or without a session).
class OwnedRef
{
public:
    [[nodiscard]] Actor* operator->() const noexcept { return m_pActor; }

private:
    friend struct Actor;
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

private:
    friend struct Actor;
    explicit CopyRef(Actor* apActor) noexcept
        : m_pActor(apActor)
    {
    }
    Actor* m_pActor;
};
