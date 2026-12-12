#pragma once

namespace Coop::Native
{
// The travel owner scopes this around the leader's 40445. Only suppressed guest advances contribute.
class TravelClock
{
  public:
    TravelClock();
    ~TravelClock();
    TravelClock(const TravelClock&) = delete;
    TravelClock& operator=(const TravelClock&) = delete;
    [[nodiscard]] float Hours() const
    {
        return m_hours;
    }
    static void Skipped(float aHours);

  private:
    TravelClock* m_previous;
    float m_hours{};
};
} // namespace Coop::Native
