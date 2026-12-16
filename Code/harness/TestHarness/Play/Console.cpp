#include <Interface/ConsoleLines.h>
#include <Interface/UI.h>
#include <PlayerCharacter.h>
#include <TestHarness/Play/Console.h>

namespace TestHarness::EngineCalls
{
namespace
{
// SKSE's task interface AddUITask: runs a task where the UI processes its messages, which is where
// the console runs what is typed into it. Null without SKSE's interface.
void (*s_addUITask)(void*) = nullptr;

// SKSE's UIDelegate_v1: Run, then Dispose.
struct ConsoleTask
{
    explicit ConsoleTask(std::string aLine) : Line(std::move(aLine))
    {
    }
    virtual void Run()
    {
        spdlog::info("Console command (in the UI's message processing): {}", Line);
        ExecuteConsoleCommand(Line.c_str());
    }
    virtual void Dispose()
    {
        delete this;
    }
    virtual ~ConsoleTask() = default;
    std::string Line;
};

// Pauses the harness holds for console lines queued this frame (UI::numPausesGame, as the open console does).
uint32_t s_consolePauses = 0;

bool IsCellChange(std::string_view aLine) noexcept
{
    const auto cEnd = aLine.find(' ');
    std::string verb(aLine.substr(0, cEnd));
    std::transform(verb.begin(), verb.end(), verb.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return verb == "coc" || verb == "cow" || verb == "centeroncell" || verb == "centeronworld";
}
} // namespace

void EndConsolePauses() noexcept
{
    if (s_consolePauses == 0)
        return;
    if (UI* pUI = UI::Get())
        pUI->numPausesGame -= s_consolePauses;
    s_consolePauses = 0;
}

void SetUITaskQueue(void (*apAddUITask)(void*)) noexcept
{
    s_addUITask = apAddUITask;
}

bool CenterOnCell(const char* acpEditorId) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    return pPlayer && pPlayer->CenterOnCell(acpEditorId, nullptr);
}

void ExecuteConsoleCommand(const char* acpLine) noexcept
{
    ConsoleLines::Execute(acpLine);
}

void RunConsoleCommand(const std::string& acLine) noexcept
{
    static const bool s_inUI = [] {
        const char* pPhase = std::getenv("SKYRIMCOOP_CONSOLE_PHASE");
        return pPhase && std::string_view(pPhase) == "ui";
    }();
    if (s_inUI && s_addUITask)
    {
        s_addUITask(new ConsoleTask(acLine));
        return;
    }
    // A cell change runs paused, as a typed one: no combat jobs run while it unloads actors
    // (docs/re/crashes/2026-10-12-wolf-combat-coc.md). Other lines run live: an NPC's equip is lost in menu mode.
    if (IsCellChange(acLine))
    {
        if (UI* pUI = UI::Get())
        {
            ++pUI->numPausesGame;
            ++s_consolePauses;
        }
    }
    ExecuteConsoleCommand(acLine.c_str());
}

bool IsMenuOpen(const char* apMenu)
{
    const auto* ui = UI::Get();
    return ui && ui->GetMenuOpen(apMenu);
}
} // namespace TestHarness::EngineCalls
