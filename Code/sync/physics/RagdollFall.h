#pragma once

#include <memory>
#include <utility>

// A copy's ragdoll this game drops (it killed it): its fall is this game's physics', every other game's from its
// states, and the host's again once it rests. Nothing to give back: it settles by itself.
class RagdollFall
{
public:
    RagdollFall() = default;
    explicit RagdollFall(std::shared_ptr<bool> apFalling) noexcept
        : m_pFalling(std::move(apFalling))
    {
    }
    // At rest, another game's, or never simulated here.
    [[nodiscard]] bool Settled() const noexcept { return !m_pFalling || !*m_pFalling; }

private:
    std::shared_ptr<bool> m_pFalling;
};
