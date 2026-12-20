#pragma once
#include <NetImmerse/NiPointer.h>
#include <atomic>
#include <map>
#include <string>
#include <string_view>
#include <time/TimePort.h>

struct BSTimer;
struct TimeData;
struct Sky;
struct TESWeather;
struct FxDelegateArgs;
struct SleepWaitMenu;
struct UIMessage;
struct IMenu;
struct NiNode;
class UI;

namespace Coop::Native
{
struct TimeCalls
{
    void (*advance)(TimeData*, float);
    void (*rate)(BSTimer*, float, bool);
    void (*weather)(Sky*, TESWeather*, bool, bool);
    void (*start)(const FxDelegateArgs&);
    float (*own)(float);
    float (*limit)(float, float);
    RateAnswer (*answer)(float, bool, float);
    uint32_t (*flags)(std::string_view, uint32_t, bool, bool);
    bool (*menus)();
    bool (*sliders)(bool, bool, bool);
};

class Time final : public TimePort
{
  public:
    explicit Time(TimeCalls aCalls) : m_calls(aCalls)
    {
    }
    void Enable(bool aGuest) override;
    void Release(bool aReplaced) override;
    [[nodiscard]] LocalTime ReadTime() override;
    void SetClock(const TimeModel& aTime) override;
    void Advance(float aHours) override;
    void LimitRate(float aOtherPlayers) override;
    [[nodiscard]] uint32_t RegionWeather(uint32_t aRegion, uint32_t aShown) override;
    void ChangeWeather(const WeatherSpell& aSpell) override;
    void HoldWeather(uint32_t aWeather) override;
    void OpenRest(bool aSleep) override;
    [[nodiscard]] bool RestReady() override;
    [[nodiscard]] bool BeginRest(RestChoice aChoice, bool aDrive) override;
    [[nodiscard]] std::optional<RestCounter> Remaining() override;
    [[nodiscard]] uint32_t StepRest() override;
    void Follow(uint32_t aRemaining) override;
    void EndRest() override;
    [[nodiscard]] std::optional<MenuTarget> Target(ItemWindow aWindow) override;
    void Close(ItemWindow aWindow) override;

    [[nodiscard]] bool Active() const
    {
        return m_enabled;
    }
    void Detach();
    void FinishMenus();
    [[nodiscard]] bool Skip(const TimeData& aTime, float aSeconds) const;
    [[nodiscard]] float Requested(float aRate, bool aPlaying);
    void Weather(const TESWeather* apWeather, bool aOverride);
    void Updating(Sky& aSky);

    [[nodiscard]] bool Request();
    [[nodiscard]] bool Resting() const;
    [[nodiscard]] bool SuppressUpdate() const;
    static void Key(SleepWaitMenu& aMenu, UIMessage& aMessage);
    void Opening(UI& aUi, IMenu& aMenu);
    [[nodiscard]] bool MapOpen() const;
    [[nodiscard]] bool FillingSliders() const
    {
        return m_fillingSliders;
    }
    void PlayerModel(bool aHide);

  private:
    [[nodiscard]] float Own(float aRequested);
    void Menus(bool aPlaying);
    void ManualPause(UI& aUi);
    void RestoreMenus(UI& aUi);
    enum class Wait
    {
        Idle,
        Requested,
        Opening,
        Driving,
        Manual,
        Following,
        Closing
    };

    TimeCalls m_calls;
    std::atomic<bool> m_enabled;
    std::atomic<bool> m_guest;
    std::atomic<float> m_wanted{1.f};
    std::atomic<float> m_limit{1.f};
    std::atomic<bool> m_warned;
    std::atomic<uint32_t> m_set;
    std::atomic<uint32_t> m_held;
    std::atomic<Wait> m_wait;
    bool m_withoutMenu{};
    bool m_addedPause{};
    NiPointer<NiNode> m_hidden{};
    bool m_wasHidden{};
    struct ChangedMenu
    {
        uintptr_t instance{};
        uint32_t flags{};
    };
    bool m_restorePending{};
    std::atomic<bool> m_fillingSliders;
    std::map<std::string, ChangedMenu, std::less<>> m_changed;
};
} // namespace Coop::Native
