#pragma once

#include <cstdint>

struct IActorIdentity;

// Proof of which side of an actor this game has now: only the bridge makes one (IActorIdentity::Own, Copy). What acts
// on an actor takes it, so it cannot be called for the wrong side. Made where it is used, never kept
// (docs/design/ownership.md).

// This game simulates it (with or without a session).
class OwnedActor
{
public:
    [[nodiscard]] uint32_t FormId() const noexcept { return m_formId; }

private:
    friend struct IActorIdentity;
    explicit OwnedActor(uint32_t aFormId) noexcept
        : m_formId(aFormId)
    {
    }
    uint32_t m_formId;
};

// Another game's: this game only shows it.
class CopyActor
{
public:
    [[nodiscard]] uint32_t FormId() const noexcept { return m_formId; }

private:
    friend struct IActorIdentity;
    explicit CopyActor(uint32_t aFormId) noexcept
        : m_formId(aFormId)
    {
    }
    uint32_t m_formId;
};
