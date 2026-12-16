#include <Forms/TESWeather.h>
#include <Functions/Core.h>
#include <Interface/GFxArray.h>
#include <Interface/Menus/SleepWaitMenu.h>
#include <Interface/UI.h>
#include <Play/Runtime.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <Sky/Sky.h>
#include <TES.h>
#include <TestHarness/Play/Time.h>
#include <TimeManager.h>
#include <VersionDb.h>
#include <game/Game.h>
#include <nlohmann/json.hpp>

namespace TestHarness
{
float ClockSpeed()
{
    POINTER_SKYRIMSE(float, current, 388442);
    return current.Get() ? *current : 1.f;
}

void ReadTime(nlohmann::json& aGame)
{
    const auto* clock = TimeData::Get();
    if (clock && clock->GameHour && clock->GameYear && clock->GameMonth && clock->GameDay && clock->GameDaysPassed &&
        clock->TimeScale)
        aGame["time"] = {{"hour", clock->GameHour->f},
                         {"day", clock->GameDay->f},
                         {"month", clock->GameMonth->f},
                         {"year", clock->GameYear->f},
                         {"days_passed", clock->GameDaysPassed->f},
                         {"raw_days", clock->rawDaysPassed},
                         {"scale", clock->TimeScale->f}};

    // Pair this frame's active effects with the local process clock, including on the guest.
    if (auto* lists = Coop::Runtime::Ready() ? ProcessLists::Get() : nullptr)
    {
        ENGINE_FUNCTION(readClock, 41337);
        aGame["process_seconds"] = readClock(lists);
    }

    auto* ui = UI::Get();
    if (!ui || ui->closingAllMenus)
        return;
    if (const auto menus = ui->TryMenus())
    {
        aGame["pauses"] = ui->numPausesGame;
        aGame["pausing_menus"] = ui->PausingMenus();
    }
    if (const auto* player = PlayerCharacter::Get())
        aGame["sleep_seconds"] = player->sleepSeconds;
    if (!ui->GetMenuOpen("Sleep/Wait Menu"))
        return;
    const auto* menu = static_cast<SleepWaitMenu*>(ui->FindMenuByName("Sleep/Wait Menu"));
    if (!menu || !menu->uiMovie)
        return;
    aGame["sleeping"] = menu->sleeping;
    GFxValue hours{};
    if (menu->uiMovie->GetVariable(&hours, "_root.SleepWaitMenu_mc.HoursSlider.value") &&
        (hours.type & GFxValue::kTypeMask) == GFxValue::kNumber)
        aGame["wait_hours"] = hours.value.number;
    GFxArray::Release(hours);
}

nlohmann::json ReadSky(uint32_t aRegion)
{
    auto* sky = Sky::Get();
    if (!sky)
        return {{"ok", false}, {"error", "No sky"}};
    const auto id = [](const TESForm* apForm) { return apForm ? apForm->formID : 0u; };
    const auto* local = Sky::PlayerWeatherRegion();
    const auto* region = aRegion ? Cast<TESRegion>(TESForm::GetById(aRegion)) : local;
    auto* port = Coop::Runtime::Ports().time;
    return {{"ok", true},
            {"weather", id(sky->pCurrentWeather)},
            {"last", id(sky->pLastWeather)},
            {"pct", sky->currentWeatherPct},
            {"override", id(sky->pOverrideWeather)},
            {"default", id(sky->pDefaultWeather)},
            {"set", port ? port->ReadTime().sky.set : 0u},
            {"region", id(local)},
            {"allowed", local && sky->pCurrentWeather && local->HasWeather(sky->pCurrentWeather)},
            {"region_weather", region ? id(region->pCurrentWeather) : 0u}};
}
} // namespace TestHarness
