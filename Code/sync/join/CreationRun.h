#pragma once
#include <NoCopyMove.h>
#include <join/CreationPort.h>
#include <join/rules/Creation.h>

namespace Coop
{
// One attempt at a time. Pump between frames, including after cancellation, until cleanup finishes.
class CreationRun final
{
  public:
    enum class State : uint8_t
    {
        Creating,
        Completed,
        Failed
    };

    explicit CreationRun(CreationPort& aPort) : m_port(aPort)
    {
    }
    ~CreationRun() = default;
    NO_COPY_MOVE(CreationRun);

    [[nodiscard]] bool Start(uint64_t aNow);
    [[nodiscard]] State Pump(uint64_t aNow);
    void Cancel();
    [[nodiscard]] State Status() const;
    // A fade or room start was accepted. Keep the original game for recovery until the visit ends.
    [[nodiscard]] bool Displaced() const
    {
        return m_displaced;
    }

  private:
    [[nodiscard]] CreationFacts Observe(uint64_t aNow);
    [[nodiscard]] bool Perform(CreationStep aStep);

    CreationPort& m_port;
    CreationStep m_step{CreationStep::Failed};
    uint64_t m_since{};
    StartupProgress m_startup;
    uint64_t m_lastChange{};
    bool m_cancelled{};
    bool m_displaced{};
    bool m_wasLoading{};
};
} // namespace Coop
