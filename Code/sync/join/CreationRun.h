#pragma once
#include <cstdint>
#include <join/rules/Arrival.h>
#include <join/rules/Creation.h>

namespace Coop
{
// One transition per frame. Only a change of step authorizes a native call.
class CreationRun
{
  public:
    enum class State : uint8_t
    {
        Creating,
        Completed,
        Failed
    };

    [[nodiscard]] State Status() const
    {
        if (m_step == CreationStep::Complete)
            return State::Completed;
        return m_step == CreationStep::Failed ? State::Failed : State::Creating;
    }

    [[nodiscard]] CreationStep Step() const
    {
        return m_step;
    }

    [[nodiscard]] bool Start(uint64_t aNow)
    {
        if (Status() == State::Creating)
            return false;
        m_step = CreationStep::Begin;
        m_since = aNow;
        return true;
    }

    [[nodiscard]] bool Advance(uint64_t aNow, CreationFacts aFacts)
    {
        aFacts.expired = Expired(m_since, aNow);
        const auto next = DecideCreation(m_step, aFacts);
        if (next == m_step)
            return false;
        m_step = next;
        m_since = aNow;
        return true;
    }

    [[nodiscard]] bool Cancel()
    {
        return Advance(m_since, {.refused = true});
    }

  private:
    CreationStep m_step{CreationStep::Failed};
    uint64_t m_since{};
};
} // namespace Coop
