#pragma once
#include <cstdint>

namespace CoopReload
{
enum class Step : uint8_t
{
    Idle,
    Wait,
    Swap,
    Refuse
};

// The console request and the outermost loader hook run on the same game thread.
class Request
{
  public:
    void Start(uint64_t aNowMs)
    {
        // Leave time for the harness to see a precise refusal before its 30 s wait expires.
        if (!Pending())
            m_deadline = aNowMs + 20'000;
    }

    [[nodiscard]] bool Pending() const
    {
        return m_deadline != 0;
    }

    [[nodiscard]] Step Poll(uint64_t aNowMs, bool aReady)
    {
        if (!Pending())
            return Step::Idle;
        if (!aReady && aNowMs < m_deadline)
            return Step::Wait;
        m_deadline = 0;
        return aReady ? Step::Swap : Step::Refuse;
    }

  private:
    uint64_t m_deadline{};
};
} // namespace CoopReload
