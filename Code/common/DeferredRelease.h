#pragma once
#include <cstdint>
#include <utility>
#include <vector>

namespace Coop
{
// Keep weak identities until the frame owner can safely recheck and release them.
// Retry each refused release separately, in elapsed time rather than render frames.
template <class Identity> class DeferredRelease
{
  public:
    void Defer(Identity aIdentity)
    {
        m_pending.push_back({std::move(aIdentity)});
    }

    [[nodiscard]] bool Pending() const
    {
        return !m_pending.empty();
    }

    template <class Remove, class Warn> bool Drain(uint64_t aNowMs, Remove aRemove, Warn aWarn)
    {
        for (auto& candidate : m_pending)
        {
            if (aNowMs < candidate.nextMs)
                continue;
            if (aRemove(candidate.identity))
                candidate.attempts = 0;
            else if (--candidate.attempts)
                candidate.nextMs = aNowMs + 500;
            else
                aWarn(candidate.identity);
        }
        std::erase_if(m_pending, [](const Candidate& aCandidate) { return !aCandidate.attempts; });
        return !Pending();
    }

  private:
    struct Candidate
    {
        Identity identity;
        uint8_t attempts{8};
        uint64_t nextMs{};
    };
    std::vector<Candidate> m_pending;
};
} // namespace Coop
