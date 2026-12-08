
#include <BSRandom/BSRandom.h>
#include <HookSwitch.h>
#include <Hooks/Initializer.h>
#include <VersionDb.h>

namespace BSRandom
{
namespace
{
void* (*GetGenerator)();
uint32_t (*Real_UnsignedInt)(void*, uint32_t);

Hooks::Initializer s_randomInit(
    []
    {
        const HookGate cGate(__FILE__);
        const VersionDbPtr<void> unsignedInt(68276);
        Real_UnsignedInt = reinterpret_cast<decltype(Real_UnsignedInt)>(unsignedInt.GetPtr());

        const VersionDbPtr<void> getGenerator(14774);
        GetGenerator = reinterpret_cast<decltype(GetGenerator)>(getGenerator.GetPtr());
    });
} // namespace

} // namespace BSRandom
