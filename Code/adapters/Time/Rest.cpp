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
    auto expected = m_wait.load();
    return RestMenu::Read(expected).request && m_wait.compare_exchange_strong(expected, Wait::Requested);
}

RestMenu Time::WaitState() const
{
    return RestMenu::Read(m_wait);
}

void Time::OpenRest(bool aSleep)
{
    m_wait = Wait::Opening;
    m_withoutMenu = false;
    if (Menu())
        return Menus(true);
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
    bool active{};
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
        active = menu->active;
    }
    const auto plan = RestStart::Decide(aDrive, active);
    if (!plan.manual)
    {
        m_wait = plan.mode;
        return true;
    }
    // No movie, or OK saw a queued hide. Start the same native rest without a movie.
    m_withoutMenu = true;
    Menus(true);
    ENGINE_FUNCTION(startSleep, 40414);
    ENGINE_FUNCTION(startWait, 40415);
    m_wait = plan.mode;
    if (aChoice.sleep)
        startSleep(player, static_cast<int32_t>(aChoice.hours));
    else
        startWait(player, static_cast<int32_t>(aChoice.hours));
    return true;
}

std::optional<RestCounter> Time::Remaining()
{
    const auto wait = WaitState();
    if (wait.count)
        if (const auto* player = PlayerCharacter::Get())
            return RestCounter{player->sleepSeconds, wait.manual};
    return {};
}

uint32_t Time::StepRest()
{
    auto* player = PlayerCharacter::Get();
    if (!player || !WaitState().manual)
        return UINT32_MAX;
    ENGINE_FUNCTION(step, 40485);
    step(player);
    return player->sleepSeconds;
}

void Time::Follow(uint32_t aRemaining)
{
    auto* player = PlayerCharacter::Get();
    if (!player)
        return;
    const auto* time = TimeData::Get();
    const auto scale = time && time->TimeScale ? time->TimeScale->f : 0.f;
    const auto plan = RestProgress::Decide(player->sleepSeconds, aRemaining, scale);
    if (!plan)
        return;
    const auto delta = plan->delta;
    ENGINE_FUNCTION(readClock, 41337);
    ENGINE_FUNCTION(setClock, 41338);
    ENGINE_FUNCTION(update, 38785);
    ENGINE_FUNCTION(stop, 40417);
    player->InterruptCast(false);
    if (auto* lists = ProcessLists::Get())
        setClock(lists, readClock(lists) + delta);
    update(player, delta);
    player->sleepSeconds = aRemaining;
    if (plan->stop)
        stop(player, true);
    if (auto* menu = Menu(); menu && menu->uiMovie)
    {
        if (!plan->stop)
            Slider(*menu, plan->hours);
        else
            menu->active = false;
    }
}

void Time::EndRest()
{
    if (!WaitState().resting)
        return;
    const auto previous = m_wait.exchange(Wait::Closing);
    auto* menu = Menu();
    auto* player = PlayerCharacter::Get();
    const auto plan = RestEnd::Decide(previous, player ? player->sleepSeconds : 0, menu != nullptr, m_withoutMenu);
    if (plan.interrupt)
    {
        // Same latch as native kHide. Clear active so the queued hide cannot stop it again.
        ENGINE_FUNCTION(interrupt, 40416);
        interrupt(player);
        if (menu)
            menu->active = false;
    }
    if (auto* queue = UIMessageQueue::Get(); queue && plan.hide)
        queue->AddMessage(kRest, UIMessage::kHide, nullptr);
    m_withoutMenu = false;
    Menus(m_enabled);
}
} // namespace Coop::Native
