#include <Functions/Actor.h>
#include <Functions/Core.h>
#include <Interface/Menus/SleepWaitMenu.h>
#include <Interface/UI.h>
#include <PlayerCharacter.h>
#include <TES.h>
#include <TimeManager.h>
#include <adapters/Time/Time.h>
#include <utility>

namespace Coop::Native
{
namespace
{
constexpr auto kRest = "Sleep/Wait Menu";
constexpr auto kSlider = "_root.SleepWaitMenu_mc.HoursSlider.value";

SleepWaitMenu* Menu()
{
    auto* ui = UI::Get();
    return ui && ui->GetMenuOpen(kRest) ? static_cast<SleepWaitMenu*>(ui->FindMenuByName(kRest)) : nullptr;
}

GFxValue Slider(const SleepWaitMenu& aMenu, uint32_t aHours)
{
    GFxValue hours{};
    hours.type = GFxValue::kNumber;
    hours.value.number = aHours;
    aMenu.uiMovie->SetVariable(kSlider, hours, 0);
    aMenu.uiMovie->Invoke("_root.SleepWaitMenu_mc.sliderChange", nullptr, nullptr, 0);
    return hours;
}
} // namespace

bool Time::Request()
{
    Wait expected = Wait::Idle;
    return m_wait.compare_exchange_strong(expected, Wait::Requested);
}

bool Time::Resting() const
{
    const auto state = m_wait.load();
    return state != Wait::Idle && state != Wait::Closing;
}

bool Time::SuppressUpdate() const
{
    const auto state = m_wait.load();
    return state != Wait::Idle && state != Wait::Driving;
}

void Time::OpenRest(bool aSleep)
{
    m_wait = Wait::Opening;
    m_withoutMenu = false;
    if (auto* menu = Menu())
    {
        // An unconfirmed slider was personal. The shared countdown owns a native pause.
        if (!menu->PausesGame())
        {
            menu->uiMenuFlags |= IMenu::kPausesGame;
            ++UI::Get()->numPausesGame;
        }
        return;
    }
    if (auto* queue = UIMessageQueue::Get())
        if (auto* data = UIMessageQueue::CreateData())
        {
            data->data.b = aSleep;
            queue->AddMessage(kRest, UIMessage::kShow, data);
        }
}

bool Time::RestReady()
{
    const auto* menu = Menu();
    GFxValue hours{};
    return menu && menu->PausesGame() && menu->uiMovie && menu->uiMovie->GetVariable(&hours, kSlider) &&
           (hours.type & GFxValue::kTypeMask) == GFxValue::kNumber;
}

bool Time::BeginRest(RestChoice aChoice, bool aDrive)
{
    auto* player = PlayerCharacter::Get();
    if (!player)
        return false;
    auto* menu = Menu();
    if (menu && RestReady())
    {
        menu->sleeping = aChoice.sleep;
        const auto hours = Slider(*menu, aChoice.hours);
        GFxValue flag{};
        flag.type = GFxValue::kBoolean;
        flag.value.boolean = aChoice.sleep;
        menu->uiMovie->Invoke("_root.SleepWaitMenu_mc.SetSleeping", nullptr, &flag, 1);
        flag.value.boolean = true;
        menu->uiMovie->SetVariable("_root.SleepWaitMenu_mc.disableControls", flag, 0);
        FxDelegateArgs args{};
        args.menu = menu;
        args.movie = menu->uiMovie;
        args.args = &hours;
        args.numArgs = 1;
        m_calls.start(args);
        // OK declines if kHide is already queued. Zero is a completion only after a real start.
        if (menu->active)
        {
            m_wait = aDrive ? Wait::Driving : Wait::Following;
            return true;
        }
    }
    // No movie, or OK saw a queued hide. Start the same native rest without a movie.
    // Own one pause independently of any menu that may appear or close while we count down.
    if (auto* ui = UI::Get(); ui && !m_addedPause)
    {
        ++ui->numPausesGame;
        m_addedPause = true;
    }
    ENGINE_FUNCTION(startSleep, 40414);
    ENGINE_FUNCTION(startWait, 40415);
    m_withoutMenu = true;
    m_wait = aDrive ? Wait::Manual : Wait::Following;
    if (aChoice.sleep)
        startSleep(player, static_cast<int32_t>(aChoice.hours));
    else
        startWait(player, static_cast<int32_t>(aChoice.hours));
    return true;
}

std::optional<RestCounter> Time::Remaining()
{
    const auto wait = m_wait.load();
    if (wait == Wait::Driving || wait == Wait::Manual)
        if (const auto* player = PlayerCharacter::Get())
            return RestCounter{player->sleepSeconds, wait == Wait::Manual};
    return {};
}

uint32_t Time::StepRest()
{
    auto* player = PlayerCharacter::Get();
    if (!player || m_wait != Wait::Manual)
        return UINT32_MAX;
    ENGINE_FUNCTION(step, 40485);
    step(player);
    return player->sleepSeconds;
}

void Time::ReleasePause()
{
    if (!std::exchange(m_addedPause, false))
        return;
    auto* ui = UI::Get();
    if (!ui || !ui->numPausesGame)
        return;
    // A load may already have reset the count. Never take another menu's native pause.
    uint32_t menus{};
    if (ui->menuStack.data)
        for (const auto* menu : ui->menuStack)
            if (menu && menu->PausesGame())
                ++menus;
    if (ui->numPausesGame > menus)
        --ui->numPausesGame;
}

void Time::Follow(uint32_t aRemaining)
{
    auto* player = PlayerCharacter::Get();
    if (!player || player->sleepSeconds <= aRemaining)
        return;
    const auto elapsed = player->sleepSeconds - aRemaining;
    const auto* time = TimeData::Get();
    const auto scale = time && time->TimeScale ? time->TimeScale->f : 0.f;
    const auto delta = scale > 0 ? static_cast<float>(elapsed) / scale : 0.f;
    ENGINE_FUNCTION(readClock, 41337);
    ENGINE_FUNCTION(setClock, 41338);
    ENGINE_FUNCTION(update, 38785);
    ENGINE_FUNCTION(stop, 40417);
    player->InterruptCast(false);
    if (auto* lists = ProcessLists::Get())
        setClock(lists, readClock(lists) + delta);
    update(player, delta);
    player->sleepSeconds = aRemaining;
    if (!aRemaining)
        stop(player, true);
    if (auto* menu = Menu(); menu && menu->uiMovie)
    {
        if (aRemaining)
            Slider(*menu, (aRemaining + 3599) / 3600);
        else
            menu->active = false;
    }
}

void Time::EndRest()
{
    if (!Resting())
        return;
    const auto previous = m_wait.exchange(Wait::Closing);
    auto* menu = Menu();
    if (previous == Wait::Driving || previous == Wait::Manual || previous == Wait::Following)
    {
        auto* player = PlayerCharacter::Get();
        if (player && player->sleepSeconds)
        {
            // Same latch as native kHide. Clear active so the queued hide cannot stop it again.
            ENGINE_FUNCTION(interrupt, 40416);
            interrupt(player);
            if (menu)
                menu->active = false;
        }
    }
    if (auto* queue = UIMessageQueue::Get(); queue && (menu || previous == Wait::Opening || m_withoutMenu))
        queue->AddMessage(kRest, UIMessage::kHide, nullptr);
    m_withoutMenu = false;
    ReleasePause();
}
} // namespace Coop::Native
