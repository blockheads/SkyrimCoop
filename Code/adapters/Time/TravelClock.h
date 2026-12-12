#pragma once
#include <ScopedSet.h>

namespace Coop::Native
{
// The travel owner scopes this around the leader's 40445. Only suppressed guest advances contribute.
class TravelClock
{
  public:
    TravelClock();
    [[nodiscard]] float Hours() const
    {
        return m_hours;
    }
    static void Skipped(float aHours);

  private:
    ScopedSet<TravelClock*> m_scope;
    float m_hours{};
};
} // namespace Coop::Native
