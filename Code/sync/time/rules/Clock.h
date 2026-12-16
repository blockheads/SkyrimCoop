#pragma once
#include <party/ActivityTypes.h>
#include <string>
#include <span>
#include <vector>
#include <time/TimeTypes.h>

namespace Coop
{
[[nodiscard]] float SkippedSeconds(float aGameSeconds, float aTimeScale);
[[nodiscard]] float ActorSeconds(std::optional<float> aPrevious, const LocalTime& aNow, uint32_t aRestSeconds = 0);
[[nodiscard]] bool ValidClock(const TimeModel& aTime);
[[nodiscard]] bool ValidRate(float aRate);
[[nodiscard]] float SlowestOther(const ClockParty& aPlayers, PlayerId aPlayer);
[[nodiscard]] float ClockRate(float aLocal, float aOthers);
[[nodiscard]] TimeModel ProjectClock(const ClockAnchor& aAnchor, uint64_t aNow, float aRate);
[[nodiscard]] bool SendClock(const std::optional<ClockAnchor>& aLast, const TimeModel& aCurrent, uint64_t aNow,
                             float aRate);
[[nodiscard]] float HoursUntil(float aHour, uint32_t aMinutes);
[[nodiscard]] bool AdvanceTrip(PlayerId aHost, PlayerId aLeader, uint64_t aPrevious, uint64_t aTrip, float aHours);
[[nodiscard]] bool AcceptWeatherSpell(PlayerId aSender, PlayerId aHost, const WeatherSpell& aSpell,
                                      const ActorFacts& aCaster);
[[nodiscard]] std::string DescribeTimeCommand(uint32_t aMinutes, uint32_t aWeather);
[[nodiscard]] bool StaticWeatherForm(uint32_t aForm);
[[nodiscard]] uint32_t RegionalSky(uint32_t aRegional, uint32_t aShown);
[[nodiscard]] bool FadeWeather(const SkyView& aSky, uint32_t aWanted);
[[nodiscard]] bool UseRegionWeather(const SkyView& aSky, uint32_t aRegion);

struct ClockMembership
{
    bool interrupt{}, sample{};
};
struct WeatherDelivery
{
    uint32_t region{};
    bool regional{};
};
struct ClockChanges
{
    float rate{};
    bool report{}, region{};
};
enum class CalendarStep : uint8_t { Wait, Rest, Advance, Publish };
struct CalendarPlan
{
    CalendarStep step{};
    std::vector<float> advances;
    std::optional<uint32_t> minutes;
};
struct GuestClock
{
    std::optional<TimeModel> restore, project;
    std::optional<ClockAnchor> rebase;
    bool fade{};
};
[[nodiscard]] ClockMembership ChangeClockParty(bool aJoin, const std::optional<RestState>& aRest);
[[nodiscard]] float SinceSheet(PlayerId aPlayer, PlayerId aHost, const ClockMember* apMember, double aPlayed);
[[nodiscard]] std::optional<double> TravelSheet(std::optional<double> aSheet,
                                                const std::optional<ClockAnchor>& aAnchor, float aHours);
[[nodiscard]] std::optional<WeatherDelivery> WeatherFor(const SkyView& aSky, PlayerId aPlayer, PlayerId aHost,
                                                        std::optional<uint32_t> aRegion);
[[nodiscard]] std::optional<uint32_t> WeatherChange(uint32_t aSent, uint32_t aShown, std::optional<uint32_t> aRegional);
[[nodiscard]] CalendarPlan HostCalendar(const std::optional<TimeModel>& aClock, const std::optional<RestState>& aRest,
                                          std::span<const float> aTrips, std::optional<uint32_t> aMinutes);
[[nodiscard]] std::optional<float> AdvanceTo(const std::optional<TimeModel>& aCurrent, uint32_t aMinutes);
[[nodiscard]] bool RequestWeather(bool aGuest, bool aPlaying);
[[nodiscard]] bool ReceiveCalendar(bool aGuest, const TimeModel& aTime);
[[nodiscard]] bool ReceiveWeather(bool aGuest, std::optional<uint32_t> aCurrent, uint32_t aRegion, uint32_t aWeather);
[[nodiscard]] ClockChanges ObserveClock(const LocalTime& aLocal, float aReported, bool aCombat, bool aGuest,
                                        std::optional<uint32_t> aRegion);
[[nodiscard]] GuestClock UpdateGuestClock(bool aGuest, const LocalTime& aLocal, const std::optional<RestState>& aRest,
                                          const std::optional<ClockAnchor>& aAnchor, bool aReports, uint64_t aNow,
                                          float aReported, float aLimit, uint32_t aWeather);

} // namespace Coop
