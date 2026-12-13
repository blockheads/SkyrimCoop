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
    void Start(uint64_t)
    {
        m_pending = true;
    }

    [[nodiscard]] bool Pending() const
    {
        return m_pending;
    }

    [[nodiscard]] Step Poll(uint64_t, bool aReady)
    {
        if (!m_pending)
            return Step::Idle;
        m_pending = false;
        return aReady ? Step::Swap : Step::Refuse;
    }

  private:
    bool m_pending{};
};
} // namespace CoopReload
