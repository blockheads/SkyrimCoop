#include "TestHarness/ConsoleOutput.h"

#include <Forms/Script.h>
#include <Interface/ConsoleLog.h>
#include <TESObjectREFR.h>

#include <Hooks/Initializer.h>
#include <Intercepts/Observers.h>
#include <Intercepts/TestConsole.h>
#include <RTTI.h>
#include <ScopedSet.h>
#include <deque>
#include <map>
#include <ranges>

namespace TestHarness::ConsoleOutput
{
namespace
{
struct Ticket
{
    uint64_t Id;
    std::string Line;
    uint32_t Target;
    std::vector<std::string> Output;
};

// Game thread only: lines are queued, run and read there.
std::deque<Ticket> s_waiting;
std::map<uint64_t, std::vector<std::string>> s_ran;
uint64_t s_next = 1;
Hooks::ConsoleLine s_compile{};
thread_local unsigned t_queueDepth{};
thread_local Ticket* t_pCurrent = nullptr;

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
    const auto cTicket = t_queueDepth ? std::ranges::find_if(s_waiting, [pText](const Ticket& acTicket) {
        return _stricmp(acTicket.Line.c_str(), pText) == 0;
    }) : s_waiting.end();
    if (cTicket == s_waiting.end())
    {
        run(apTarget);
        return;
    }
    Ticket ticket = std::move(*cTicket);
    s_waiting.erase(cTicket);
    void* pTarget = apTarget;
    if (ticket.Target)
        pTarget = Cast<TESObjectREFR>(TESForm::GetById(ticket.Target));
    if (!pTarget && ticket.Target)
        ticket.Output.push_back(std::format("Reference {:X} not found (harness target): not run.", ticket.Target));
    else
    {
        const ScopedSet<Ticket*> cCurrent(t_pCurrent, &ticket);
        run(pTarget);
    }
    if (!ticket.Output.empty())
        spdlog::info("Console '{}' printed: {}", ticket.Line,
                     ticket.Output | std::views::join_with(std::string_view(" | ")) | std::ranges::to<std::string>());
    s_ran[ticket.Id] = std::move(ticket.Output);
    while (s_ran.size() > 256)
        s_ran.erase(s_ran.begin());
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
    s_waiting.push_back({s_next, acLine, aTargetFormId, {}});
    return s_next++;
}

std::optional<std::vector<std::string>> Take(uint64_t aTicket)
{
    const auto cRan = s_ran.find(aTicket);
    if (cRan == s_ran.end())
        return std::nullopt;
    auto output = std::move(cRan->second);
    s_ran.erase(cRan);
    return output;
}
} // namespace TestHarness::ConsoleOutput
