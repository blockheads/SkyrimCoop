#include <Functions/Graphics.h>
#include <NetImmerse/NiControllerSequence.h>

bool NiControllerSequence::Activate(uint8_t aPriority, bool aStartOver, float aWeight, float aEaseIn) noexcept
{
    ENGINE_FUNCTION(activate, 72463);
    return activate(this, aPriority, aStartOver, aWeight, aEaseIn, nullptr, false);
}

bool NiControllerSequence::Deactivate() noexcept
{
    using DeactivateSequence = bool(NiControllerSequence*, float, bool);
    return reinterpret_cast<DeactivateSequence*>(vtable[0x25])(this, 0.f, false);
}
