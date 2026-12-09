#include <Hooks/UiCallbacks.h>

namespace
{
UiCallbacks::Callbacks s_callbacks;
} // namespace

void UiCallbacks::Set(const Callbacks& acCallbacks) noexcept
{
    s_callbacks = acCallbacks;
}

const UiCallbacks::Callbacks& UiCallbacks::Get() noexcept
{
    return s_callbacks;
}
