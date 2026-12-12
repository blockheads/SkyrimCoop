#include <Functions/Actor.h>
#include <Functions/Core.h>
#include <Interface/Menus/SleepWaitMenu.h>
#include <Interface/UI.h>
#include <PlayerCharacter.h>
#include <TES.h>
#include <TimeManager.h>
#include <adapters/Time/Time.h>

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

GFxValue Slider(SleepWaitMenu& aMenu, uint32_t aHours)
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
    if (aDrive)
        return false;
    // A late follower still gets its native start and stop. It cannot drive the world.
    ENGINE_FUNCTION(startSleep, 40414);
    ENGINE_FUNCTION(startWait, 40415);
    m_withoutMenu = true;
    m_wait = Wait::Following;
    if (aChoice.sleep)
        startSleep(player, static_cast<int32_t>(aChoice.hours));
    else
        startWait(player, static_cast<int32_t>(aChoice.hours));
    return true;
}

std::optional<uint32_t> Time::Remaining()
{
    if (m_wait == Wait::Driving)
        if (const auto* player = PlayerCharacter::Get())
            return player->sleepSeconds;
    return {};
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
    if (previous == Wait::Driving || previous == Wait::Following)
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
    if (auto* queue = UIMessageQueue::Get())
        if (menu || previous == Wait::Opening || m_withoutMenu)
            queue->AddMessage(kRest, UIMessage::kHide, nullptr);
    m_withoutMenu = false;
}
} // namespace Coop::Native
