#pragma once

struct BSTimer;
struct TimeData;
struct Sky;
struct TESWeather;
struct FxDelegateArgs;
struct SleepWaitMenu;
struct UIMessage;

namespace Hooks
{
struct TimeCallbacks
{
    bool (*skip)(TimeData&, float);
    float (*rate)(float);
    void (*weather)(TESWeather*, bool);
    void (*updating)(Sky&);
    bool (*choose)(const FxDelegateArgs&);
    bool (*cancel)();
    bool (*consume)(const SleepWaitMenu&, const UIMessage&);
};
void SetTimeCallbacks(TimeCallbacks aCallbacks);
void AdvanceCalendar(TimeData* apTime, float aSeconds);
void SetRate(BSTimer* apTimer, float aRate, bool aForce);
void FadeWeather(Sky* apSky, TESWeather* apWeather, bool aOverride, bool aAccelerate);
void BeginRest(const FxDelegateArgs& aArgs);
} // namespace Hooks
