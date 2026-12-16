#include <Messages/TimeMessages.h>
#include <algorithm>
#include <time/PartyTime.h>
#include <time/rules/Clock.h>
#include <time/rules/Menus.h>
#include <time/rules/Rest.h>

namespace Coop
{
void PartyTime::CastWeather(const WeatherSpell& aSpell)
{
    if (m_port && RequestWeather(m_guest, m_session.AcceptingInput()))
        m_session.Send(MessageFrom<RequestSpellWeather>(aSpell));
}

void PartyTime::Choose(RestChoice aChoice)
{
    if (!m_port || !StartRestChoice(m_session.AcceptingInput(), m_pending, m_rest, aChoice))
        return;
    m_pending = ++m_next;
    m_session.Send(MessageFrom<WaitRequest>({RestAction::Start, m_pending, aChoice.hours, aChoice.sleep}));
}

void PartyTime::Cancel()
{
    if (const auto request = CancelChoice(m_rest, m_pending))
        m_session.Send(MessageFrom<WaitRequest>(*request));
}

void PartyTime::OnNotice(GameLoop, const NotifyMessage& aNotice, uint64_t aNow)
{
    if (!m_port)
        return;
    if (const auto* rest = MessageAs<NotifyWaitState>(aNotice))
        m_reports.emplace_back(static_cast<const RestState&>(*rest));
    if (const auto* rate = MessageAs<NotifyTimeScale>(aNotice); rate && ValidRate(rate->Multiplier))
        m_limit = rate->Multiplier;
    if (const auto* clock = MessageAs<NotifyTimeSettings>(aNotice); clock && ReceiveCalendar(m_guest, clock->timeModel))
        m_reports.emplace_back(ClockAnchor{clock->timeModel, aNow});
    if (const auto* sky = MessageAs<NotifyWeatherChange>(aNotice);
        sky && ReceiveWeather(m_guest, m_region, sky->region, sky->weather))
        m_weather = sky->weather;
}

void PartyTime::Observe(const LocalTime& aLocal)
{
    const auto changes = ObserveClock(aLocal, m_reported, m_combat, m_guest, m_region);
    if (changes.report)
    {
        m_reported = changes.rate;
        m_combat = aLocal.combat;
        m_session.Send(MessageFrom<TimeScaleRequest>({changes.rate, m_combat}));
    }
    if (changes.region)
    {
        m_weather = 0;
        m_region = aLocal.sky.region;
        m_session.Send(MessageFrom<WeatherRegionRequest>({*m_region}));
    }
}

void PartyTime::Apply(const RestState& aNotice, uint64_t aNow, std::optional<ActionId>& aCompleted)
{
    if (!AcceptRest(m_rest ? &*m_rest : nullptr, aNotice))
        return;
    m_rest = aNotice;
    if (aNotice.phase == RestPhase::Opening)
    {
        m_pending = 0;
        m_started = m_ready = false;
        m_remaining = aNotice.remaining;
        aCompleted = ActionId{};
        m_port->OpenRest(aNotice.sleep);
    }
    if (m_guest)
    {
        m_anchor = ClockAnchor{aNotice.calendar, aNow};
        m_port->SetClock(aNotice.calendar);
    }
    auto step = PlayRest(aNotice, m_remaining, m_guest, m_started);
    if (step.begin)
    {
        const auto began = m_port->BeginRest({aNotice.hours, aNotice.sleep}, !m_guest);
        step = PlayRest(aNotice, m_remaining, m_guest, m_started, began);
        m_started = began;
    }
    if (step.cancel)
        Cancel();
    if (step.follow)
    {
        m_port->Follow(aNotice.remaining);
        m_remaining = aNotice.remaining;
    }
    if (aNotice.phase == RestPhase::Finished)
    {
        m_port->EndRest();
        aCompleted = aNotice.id;
        m_rest.reset();
    }
}

void PartyTime::Watch(ItemWindow aWindow, std::optional<MenuWatch>& aWatch)
{
    const auto target = m_port->Target(aWindow);
    if (!target)
        return aWatch.reset();
    if (!aWatch)
        aWatch = MenuWatch{*target, target->distance};
    if (CloseWindow(*aWatch, *target))
    {
        m_port->Close(aWindow);
        aWatch.reset();
        return;
    }
    aWatch->closest = std::min(aWatch->closest, target->distance);
}

std::optional<ActionId> PartyTime::BetweenFrames(GameLoop, uint64_t aNow)
{
    if (!m_port || !m_session.AcceptingInput())
        return {};
    std::optional<ActionId> completed;
    m_port->Enable(m_guest);
    const auto local = m_port->ReadTime();
    Observe(local);
    m_port->LimitRate(m_limit);
    Watch(ItemWindow::Container, m_container);
    Watch(ItemWindow::Barter, m_barter);
    std::optional<uint64_t> refused;
    // A later date can arrive in the same frame as the last few steps of a wait.
    for (const auto& entry : m_reports)
    {
        if (const auto* clock = std::get_if<ClockAnchor>(&entry))
        {
            m_anchor = *clock;
            continue;
        }
        const auto& report = std::get<RestState>(entry);
        const auto step = RestReport(report, m_pending, m_session.Local());
        if (step == RestReportStep::Apply)
            Apply(report, aNow, completed);
        else if (step == RestReportStep::Refused)
            refused = report.choice;
    }
    const auto plan = UpdateGuestClock(m_guest, local, m_rest, m_anchor, !m_reports.empty(), aNow, m_reported, m_limit,
                                       m_weather);
    if (plan.restore)
        m_port->SetClock(*plan.restore);
    m_reports.clear();
    // A competing choice may have won in this same batch. Do not hide its newly shared menu.
    if (CloseRefusal(refused, m_pending))
    {
        m_pending = 0;
        m_port->EndRest();
    }
    if (m_rest && !m_ready && m_port->RestReady())
    {
        m_ready = true;
        m_session.Send(MessageFrom<WaitRequest>({RestAction::Ready, static_cast<uint64_t>(m_rest->id)}));
    }
    if (plan.rebase)
        m_anchor = plan.rebase;
    if (plan.project)
        m_port->SetClock(*plan.project);
    if (plan.fade)
        m_port->HoldWeather(m_weather);
    return completed;
}
} // namespace Coop
