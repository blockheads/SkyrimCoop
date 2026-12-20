#include <Intercepts/LiveMenus.h>
#include <Intercepts/Time.h>
#include <Interface/Menus/MapMenu.h>
#include <Interface/Menus/SleepWaitMenu.h>
#include <Interface/UI.h>
#include <Play/Inputs.h>
#include <adapters/Time/Time.h>
#include <game/GameInput.h>
#include <time/rules/Clock.h>
#include <time/rules/Menus.h>
#include <time/rules/Rest.h>

namespace Coop::Runtime
{
namespace
{
Native::Time s_time({&Hooks::AdvanceCalendar, &Hooks::SetRate, &Hooks::FadeWeather, &Hooks::BeginRest, &OwnRate,
                     &ClockRate, &AnswerRate, &SessionFlags, &Hooks::LiveMenusInstalled, &FillSliders});

std::shared_ptr<GameInput> TimeInput()
{
    const auto queue = ActionInput();
    return queue && s_time.Active() ? queue : nullptr;
}

bool Playing()
{
    return TimeInput() != nullptr;
}

bool ChooseRest(const FxDelegateArgs& aArgs)
{
    const auto queue = TimeInput();
    if (!queue)
        return false;
    if (!queue->CanControl())
        return true;
    const auto* menu = static_cast<const SleepWaitMenu*>(aArgs.menu);
    if (menu && aArgs.numArgs && aArgs.args && (aArgs.args[0].type & GFxValue::kTypeMask) == GFxValue::kNumber)
    {
        const double hours = aArgs.args[0].value.number;
        if (ValidHours(hours) && s_time.Request())
            queue->rest.Post(RestChoice{static_cast<uint32_t>(hours), menu->sleeping});
    }
    return true;
}

bool CancelRest()
{
    const auto queue = TimeInput();
    if (!queue || !s_time.Resting())
        return false;
    queue->rest.Post(std::nullopt);
    return true;
}

RestMessage Kind(const UIMessage& aMessage)
{
    switch (aMessage.eType)
    {
    case UIMessage::kUpdate: return RestMessage::Update;
    case UIMessage::kHide:
    case UIMessage::kForceHide: return RestMessage::Hide;
    case UIMessage::kScaleformEvent: return RestMessage::Key;
    default: return RestMessage::Other;
    }
}

bool TakeRestMessage(SleepWaitMenu& aMenu, UIMessage& aMessage)
{
    if (!Playing())
        return false;
    switch (AnswerRest(Kind(aMessage), aMenu.active, s_time.SuppressUpdate()))
    {
    case RestAnswer::Drop: return true;
    case RestAnswer::Cancel: return CancelRest();
    case RestAnswer::Movie: Native::Time::Key(aMenu, aMessage); return true;
    case RestAnswer::Native: break;
    }
    return false;
}
} // namespace

TimePort& Calendar()
{
    return s_time;
}

void DetachTime()
{
    s_time.Detach();
}

void FinishMenus()
{
    s_time.FinishMenus();
}

void ConnectTime()
{
    Hooks::SetTimeCallbacks({
        .skip = [](TimeData& aTime, float aSeconds) { return Playing() && s_time.Skip(aTime, aSeconds); },
        .rate = [](float aRate) { return s_time.Requested(aRate, Playing()); },
        .weather =
            [](TESWeather* apWeather, bool aOverride) {
                if (Playing())
                    s_time.Weather(apWeather, aOverride);
            },
        .updating =
            [](Sky& aSky) {
                if (Playing())
                    s_time.Updating(aSky);
            },
        .choose = &ChooseRest,
        .cancel = &CancelRest,
        .consume = &TakeRestMessage,
    });
    Hooks::SetLiveMenuCallbacks({
        .playing = &Playing,
        .opening =
            [](UI& aUi, IMenu& aMenu) {
                MapOpening(aUi, aMenu);
                if (Playing())
                    s_time.Opening(aUi, aMenu);
            },
        .mapOpen = [] { return Playing() && s_time.MapOpen(); },
        .model =
            [](bool aHide) {
                if (Playing() && (!aHide || s_time.MapOpen()))
                    s_time.PlayerModel(aHide);
            },
        .localMap =
            [](MapMenu& aMenu) {
                if (Playing() && !aMenu.PausesGame())
                    aMenu.ClearFlag(IMenu::kFreezeFrameBackground);
            },
        .consume =
            [](MapMenu& aMenu, const UIMessage& aMessage) {
                return Playing() && !aMenu.PausesGame() && aMessage.eType == UIMessage::kUpdate &&
                       aMessage.menu != "MapMenu";
            },
        .sliders = [] { return s_time.FillingSliders(); },
    });
}
} // namespace Coop::Runtime
