#include <HookSwitch.h>
#include <Hooks/Initializer.h>
#include <VersionDb.h>
#include <Hooks/Memory.h>

namespace
{
Hooks::Initializer s_s(
    []
    {
        const HookGate cGate(__FILE__);
        // Ignore startup movie
        // TODO: Move me later.
        const VersionDbPtr<uint8_t> MainInit(36548);
        Hooks::Put<uint8_t>(MainInit.Get() + 0xFE, 0xEB);

        // This kills the loading spinner
        // Hooks::Put<uint8_t>(0x1405D51C1, 0xEB);
        // Hooks::Nop(0x1405D51A2, 5);

        // use 8 threads by default!
        // Hooks::Put<uint8_t>(0x141E45770, 8);
    });
} // namespace
