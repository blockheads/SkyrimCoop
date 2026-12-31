#include <Clocks.h>
#include <Intercepts/Creation.h>
#include <Play/NewCharacter.h>

namespace Coop::Runtime
{
namespace
{
// Bound before hooks start and cleared only with the hook quiescent.
Native::Creation* s_creation{};

void ChangedName(uintptr_t aMenu, bool aNonempty)
{
    s_creation->ChangedName(aMenu, aNonempty);
}
} // namespace

void NewCharacter::Install()
{
    if (s_creation)
        return;
    s_creation = &m_creation;
    Hooks::SetCreationCallback(&ChangedName);
}

bool NewCharacter::Start()
{
    return s_creation == &m_creation && m_run.Start(SteadyMs());
}

NewCharacter::State NewCharacter::Pump()
{
    return m_run.Pump(SteadyMs());
}

void NewCharacter::Cancel()
{
    m_run.Cancel();
}

bool NewCharacter::Finish()
{
    Cancel();
    return Pump() != State::Creating && Native::Creation::CallbacksIdle();
}

void NewCharacter::Uninstall()
{
    if (s_creation == &m_creation)
    {
        Hooks::SetCreationCallback(nullptr);
        s_creation = nullptr;
    }
}
} // namespace Coop::Runtime
