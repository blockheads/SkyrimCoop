#include <Intercepts/Creation.h>
#include <Play/NewCharacter.h>
#include <chrono>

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

uint64_t Now()
{
    using namespace std::chrono;
    return static_cast<uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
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
    return s_creation == &m_creation && m_run.Start(Now());
}

NewCharacter::State NewCharacter::Pump()
{
    return m_run.Pump(Now());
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
