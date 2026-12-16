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
Native::Time s_time({&Hooks::AdvanceCalendar, &Hooks::SetRate, &Hooks::FadeWeather, &Hooks::BeginRest, &ClockRate,
                     &SessionFlags, &Hooks::LiveMenusInstalled});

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
    if (!queue || !s_time.WaitState().resting)
        return false;
    queue->rest.Post(std::nullopt);
    return true;
}

bool RestMessage(const SleepWaitMenu& aMenu, const UIMessage& aMessage)
{
    if (!Playing())
        return false;
    const auto step = DecideRestMessage(aMenu.active, aMessage.eType == UIMessage::kUpdate,
                                        aMessage.eType == UIMessage::kHide, aMessage.eType == UIMessage::kForceHide,
                                        s_time.WaitState());
    if (step == RestMessageStep::Cancel)
        return CancelRest();
    return step == RestMessageStep::Suppress;
}

bool MapState(MapAction aAction, bool aModel = false)
{
    const bool playing = Playing();
    if (const auto answer = DecideMapAction(aAction, playing, aModel))
        return *answer;
    return DecideMapAction(aAction, playing, aModel, s_time.MapOpen()).value_or(false);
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
        .rate = [](float aRate) { return Playing() ? s_time.Requested(aRate) : aRate; },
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
        .consume = &RestMessage,
    });
    Hooks::SetLiveMenuCallbacks({
        .menuMode = [] { return MenuModeOverride(Playing()); },
        .opening =
            [](UI& aUi, IMenu& aMenu) {
                MapOpening(aUi, aMenu);
                if (Playing())
                    s_time.Opening(aUi, aMenu);
            },
        .modelPresent = [](bool aPresent) { return MapState(MapAction::PlayerModel, aPresent); },
        .skipFreeze = [] { return MapState(MapAction::Freeze); },
        .model =
            [](bool aHide) {
                if (MapState(aHide ? MapAction::HideModel : MapAction::RestoreModel))
                    s_time.PlayerModel(aHide);
            },
        .localMap =
            [](MapMenu& aMenu) {
                if (ClearLocalMap(Playing(), aMenu.PausesGame()))
                    aMenu.ClearFlag(IMenu::kFreezeFrameBackground);
            },
        .consume =
            [](MapMenu& aMenu, const UIMessage& aMessage) {
                return ConsumeMapUpdate(Playing(), aMenu.PausesGame(), aMessage.eType == UIMessage::kUpdate,
                                         aMessage.menu == "MapMenu");
            },
    });
}
} // namespace Coop::Runtime
