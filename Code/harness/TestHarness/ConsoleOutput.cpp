#include "TestHarness/ConsoleOutput.h"
#include "TestHarness/ConsoleTickets.h"

#include <Forms/Script.h>
#include <Interface/ConsoleLog.h>
#include <TESObjectREFR.h>

#include <Hooks/Initializer.h>
#include <Intercepts/Observers.h>
#include <Intercepts/TestConsole.h>
#include <RTTI.h>
#include <ScopedSet.h>
#include <ranges>

namespace TestHarness::ConsoleOutput
{
namespace
{
// Game thread only: lines are queued, run and read there.
ConsoleTickets s_tickets;
Hooks::ConsoleLine s_compile{};
thread_local unsigned t_queueDepth{};
thread_local ConsoleTickets::Ticket* t_pCurrent = nullptr;

void Printed(ConsoleLog* apThis)
{
    std::string line(apThis->lastMessage, strnlen(apThis->lastMessage, sizeof(apThis->lastMessage)));
    while (!line.empty() && (line.back() == '\n' || line.back() == '\r'))
        line.pop_back();
    if (t_pCurrent)
        t_pCurrent->Output.push_back(std::move(line));
}

void Queue(bool aEntering)
{
    if (aEntering)
        ++t_queueDepth;
    else
        --t_queueDepth;
}

// Each queued line runs here; the first waiting ticket with its text takes what it prints.
void RunLine(Script* apThis, void* apCompiler, uint32_t aCompilerName, void* apTarget,
             Engine::SignatureOf<441582>* apReal)
{
    const auto run = [&](void* apSelected) {
        if (s_compile)
            s_compile(apThis, apCompiler, aCompilerName, apSelected, apReal);
        else
            apReal(apThis, apCompiler, aCompilerName, apSelected);
    };
    const char* pText = apThis->text ? apThis->text : "";
    auto claimed = t_queueDepth ? s_tickets.Claim(pText) : std::nullopt;
    if (!claimed)
    {
        run(apTarget);
        return;
    }
    auto& ticket = *claimed;
    void* pTarget = apTarget;
    if (ticket.Target)
        pTarget = Cast<TESObjectREFR>(TESForm::GetById(ticket.Target));
    if (!pTarget && ticket.Target)
        ticket.Output.push_back(std::format("Reference {:X} not found (harness target): not run.", ticket.Target));
    else
    {
        const ScopedSet<ConsoleTickets::Ticket*> cCurrent(t_pCurrent, &ticket);
        run(pTarget);
    }
    if (!ticket.Output.empty())
        spdlog::info("Console '{}' printed: {}", ticket.Line,
                     ticket.Output | std::views::join_with(std::string_view(" | ")) | std::ranges::to<std::string>());
    spdlog::debug("Console ticket {} ran", ticket.Id);
    s_tickets.Ran(std::move(ticket));
}

// After Runtime::ConnectHooks, before hook commit. Selected targets must still
// go through the production compiler callback, including its object tracking.
Hooks::Initializer s_capture([] { s_compile = Hooks::SetConsoleLine(&RunLine); });
} // namespace

void Connect()
{
    static constexpr Hooks::ConsoleTrace trace{&Printed, &Queue};
    Hooks::g_consoleObserver.store(&trace);
}

uint64_t Expect(const std::string& acLine, uint32_t aTargetFormId)
{
    return s_tickets.Expect(acLine, aTargetFormId);
}

std::optional<std::vector<std::string>> Result(uint64_t aTicket)
{
    auto output = s_tickets.Result(aTicket);
    if (output)
        spdlog::debug("Console ticket {} answered as ran", aTicket);
    return output;
}
} // namespace TestHarness::ConsoleOutput
