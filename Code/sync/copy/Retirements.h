#pragma once
#include <cstdint>
#include <utility>
#include <vector>

namespace Coop
{
// Fileless actors can outlive both the connection and the world they were created in.
// Keep weak identities only. The frame owner must wait for Skyrim to settle before Drain.
template <class Identity> class Retirements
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

    template <class Remove, class Warn> bool Drain(Remove aRemove, Warn aWarn)
    {
        std::erase_if(m_pending, [&](Candidate& aCandidate) {
            if (aRemove(aCandidate.identity))
                return true;
            if (--aCandidate.attempts)
                return false;
            aWarn(aCandidate.identity);
            return true;
        });
        return !Pending();
    }

  private:
    struct Candidate
    {
        Identity identity;
        uint8_t attempts{8};
    };
    std::vector<Candidate> m_pending;
};
} // namespace Coop
