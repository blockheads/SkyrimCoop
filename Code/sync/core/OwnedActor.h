#pragma once

#include <cstdint>

// Proof that this game simulates an actor now: only ClaimService makes one (ClaimService::Own, Lease::Member). What
// acts for an actor takes it, so it cannot be called for a copy. Made where it is used, never kept.
class OwnedActor
{
public:
    [[nodiscard]] uint32_t FormId() const noexcept { return m_formId; }
    [[nodiscard]] uint32_t SessionId() const noexcept { return m_sessionId; }

private:
    friend struct ClaimService;
    OwnedActor(uint32_t aFormId, uint32_t aSessionId) noexcept
        : m_formId(aFormId)
        , m_sessionId(aSessionId)
    {
    }

    uint32_t m_formId;
    uint32_t m_sessionId;
};
