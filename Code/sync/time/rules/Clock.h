#pragma once
#include <party/ActivityTypes.h>
#include <string>
#include <time/TimeTypes.h>

namespace Coop
{
[[nodiscard]] float SkippedSeconds(float aGameSeconds, float aTimeScale);
[[nodiscard]] float ActorSeconds(std::optional<float> aPrevious, const LocalTime& aNow, uint32_t aRestSeconds = 0);
[[nodiscard]] bool ValidClock(const TimeModel& aTime);
[[nodiscard]] bool ValidRate(float aRate);
[[nodiscard]] float SlowestOther(const ClockParty& aPlayers, PlayerId aPlayer);
[[nodiscard]] float OwnRate(float aRequested);
[[nodiscard]] float ClockRate(float aLocal, float aOthers);
// A load asks too, with input closed. The other players' slowdown holds only while playing.
// What the clock runs at when Skyrim asks for a rate (68245).
[[nodiscard]] float AnswerRate(float aRequested, bool aPlaying, float aOthers);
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
} // namespace Coop
