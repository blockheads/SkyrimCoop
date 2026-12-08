#include "TestHarness/ConsoleOutput.h"

#include <Forms/Script.h>
#include <Interface/ConsoleLog.h>
#include <TESObjectREFR.h>

#include <deque>
#include <map>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <RTTI.h>
#include <VersionDb.h>
#include <ranges>
#include <Functions/Core.h>
#include <Functions/Forms.h>
#include <Functions/Interface.h>
#include <ScopedSet.h>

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
bool s_running = false;
thread_local Ticket* t_pCurrent = nullptr;

struct VPrint : Hooks::Detour<51110>
{
    static void Hook(ConsoleLog* apThis, const char* apFormat, va_list aArguments)
    {
        Real(apThis, apFormat, aArguments);
        std::string line(apThis->lastMessage, strnlen(apThis->lastMessage, sizeof(apThis->lastMessage)));
        while (!line.empty() && (line.back() == '\n' || line.back() == '\r'))
            line.pop_back();
        if (t_pCurrent)
            t_pCurrent->Output.push_back(std::move(line));
    }
};

struct RunQueued : Hooks::Detour<442673>
{
    static void Hook()
    {
        s_running = true;
        Real();
        s_running = false;
    }
};

// Each queued line runs here; the first waiting ticket with its text takes what it prints.
struct CompileAndRun : Hooks::Detour<441582>
{
    static void Hook(Script* apThis, void* apCompiler, uint32_t aCompilerName, void* apTarget)
    {
        const char* pText = apThis->text ? apThis->text : "";
        const auto cTicket = s_running ? std::ranges::find_if(s_waiting, [pText](const Ticket& acTicket) { return _stricmp(acTicket.Line.c_str(), pText) == 0; })
                                       : s_waiting.end();
        if (cTicket == s_waiting.end())
        {
            Real(apThis, apCompiler, aCompilerName, apTarget);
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
            Real(apThis, apCompiler, aCompilerName, pTarget);
        }
        if (!ticket.Output.empty())
            spdlog::info("Console '{}' printed: {}", ticket.Line,
                         ticket.Output | std::views::join_with(std::string_view(" | ")) | std::ranges::to<std::string>());
        s_ran[ticket.Id] = std::move(ticket.Output);
        while (s_ran.size() > 256)
            s_ran.erase(s_ran.begin());
    }
};

Hooks::Initializer s_consoleOutputHooks(
    []
    {
        Hooks::Install<VPrint>(); // ConsoleLog::VPrint
        Hooks::Install<RunQueued>(); // Console::RunQueuedCommands
        Hooks::Install<CompileAndRun>(); // Script::CompileAndRun_Impl
    });
} // namespace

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
