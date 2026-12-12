#include <Intercepts/Creation.h>
#include <Play/NewCharacter.h>
#include <adapters/Saves/Exit.h>
#include <atomic>
#include <chrono>

namespace Coop::Runtime
{
namespace
{
// The UI callback never borrows the coordinator or the menu. WatchName binds the actual menu on open.
constinit std::atomic<uintptr_t> s_namedMenu{};

void ChangedName(uintptr_t aMenu, bool aNonempty)
{
    if (aNonempty)
        s_namedMenu.store(aMenu);
}

uint64_t Now()
{
    using namespace std::chrono;
    return static_cast<uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}
} // namespace

void NewCharacter::Install()
{
    Hooks::SetCreationCallback(&ChangedName);
    m_installed = true;
}

bool NewCharacter::Start()
{
    return m_installed && m_run.Start(Now());
}

CreationFacts NewCharacter::Observe()
{
    using enum CreationStep;
    const auto step = m_run.Step();
    CreationFacts facts{.mainMenu = Native::Creation::MainMenu(), .loading = Native::Creation::Loading()};
    if (facts.loading)
        return facts;
    if (step == Begin || step == ReturnToMenu)
        facts.available = Native::Creation::Available();
    if (step == EnterRoom || step == Dress || step == Finalize || step == AddRaceSpells)
        facts.inRoom = m_creation.InRoom();
    if (step == Dress && facts.inRoom)
        facts.dressed = m_creation.Dressed();
    if (step == OpenMenu || step == Customize || step == Finalize)
        facts.raceMenu = Native::Creation::RaceMenu();
    if (step == Customize || step == Finalize)
        facts.naming = Native::Creation::Naming();
    if (step == Customize)
    {
        if (const auto menu = s_namedMenu.exchange(0); menu && !m_creation.Named())
            m_creation.ChangedName(menu, true);
        facts.named = m_creation.Named();
    }
    if (step == AddRaceSpells)
        facts.spellsGiven = m_creation.SpellsGiven();
    return facts;
}

bool NewCharacter::Perform(CreationStep aStep)
{
    using enum CreationStep;
    switch (aStep)
    {
    case ReturnToMenu:
        return Native::RequestMainMenu();
    case EnterRoom:
        return m_creation.EnterRoom();
    case Dress:
        return m_creation.Dress();
    case OpenMenu:
        s_namedMenu.store(0);
        return m_creation.OpenMenu();
    case Customize:
        return m_creation.WatchName();
    case Finalize:
        return true; // Let the menu finish closing before calling Papyrus.
    case AddRaceSpells:
        return m_creation.AddRaceSpells();
    case Complete:
    case Failed:
        m_creation.End();
        return true;
    case Begin:
        return false;
    }
    return false;
}

NewCharacter::State NewCharacter::Pump()
{
    if (m_run.Status() != State::Creating)
        return m_run.Status();
    const auto facts = Observe();
    if (m_run.Advance(Now(), facts) && !Perform(m_run.Step()))
        Cancel();
    return m_run.Status();
}

void NewCharacter::Cancel()
{
    if (m_run.Cancel())
        m_creation.End();
}

void NewCharacter::Shutdown()
{
    Hooks::SetCreationCallback(nullptr);
    m_installed = false;
    Cancel();
}
} // namespace Coop::Runtime
