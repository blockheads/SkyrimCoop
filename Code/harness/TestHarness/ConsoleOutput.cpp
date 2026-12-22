#include "TestHarness/ConsoleOutput.h"

#include <Forms/Script.h>
#include <Interface/ConsoleLines.h>
#include <Interface/ConsoleLog.h>
#include <TESObjectREFR.h>

#include <Hooks/Initializer.h>
#include <Intercepts/Frames.h>
#include <Intercepts/Observers.h>
#include <Intercepts/TestConsole.h>
#include <RTTI.h>
#include <ScopedSet.h>
#include <ranges>

namespace TestHarness::ConsoleOutput
{
namespace
{
// A cell change evaluates conditions inside its command, and every one prints its answer.
constexpr size_t kPrints = 200;

struct Line
{
    TESObjectREFR* target{};
    std::vector<std::string> output;
};

Hooks::ConsoleLine s_compile{};
// The line this thread runs. Others print meanwhile.
thread_local Line* t_line{};

void Printed(ConsoleLog* apThis)
{
    if (!t_line || t_line->output.size() > kPrints)
        return;
    if (t_line->output.size() == kPrints)
    {
        t_line->output.emplace_back("(more, not kept)");
        return;
    }
    std::string line(apThis->lastMessage, strnlen(apThis->lastMessage, sizeof(apThis->lastMessage)));
    while (!line.empty() && (line.back() == '\n' || line.back() == '\r'))
        line.pop_back();
    t_line->output.push_back(std::move(line));
}

void Compile(Script* apThis, void* apCompiler, uint32_t aCompilerName, void* apTarget,
             Engine::SignatureOf<441582>* apReal)
{
    s_compile(apThis, apCompiler, aCompilerName, t_line && t_line->target ? t_line->target : apTarget, apReal);
}

// After Runtime::ConnectHooks, before hook commit. A line on a target still goes through the production callback,
// which follows the objects it changes.
Hooks::Initializer s_capture([] { s_compile = Hooks::SetConsoleLine(&Compile); });
} // namespace

void Connect()
{
    Hooks::g_consoleObserver.store(&Printed);
}

std::vector<std::string> Run(const std::string& acLine, uint32_t aTargetFormId)
{
    Line line{.target = Cast<TESObjectREFR>(TESForm::GetById(aTargetFormId))};
    if (aTargetFormId && !line.target)
        return {std::format("Reference {:X} not found (harness target): not run.", aTargetFormId)};
    ConsoleLines::Execute(acLine.c_str());
    {
        const ScopedSet<Line*> running(t_line, &line);
        Hooks::RunConsoleLines();
    }
    if (!line.output.empty())
        spdlog::info("Console '{}' printed: {}", acLine,
                     line.output | std::views::join_with(std::string_view(" | ")) | std::ranges::to<std::string>());
    return std::move(line.output);
}
} // namespace TestHarness::ConsoleOutput
