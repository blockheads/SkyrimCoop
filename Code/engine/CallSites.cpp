#include <CallSites.h>
#include <DirectCall.h>
#include <RuntimeVersion.h>
#include <VersionDb.h>
#include <spdlog/spdlog.h>

namespace Engine
{
const void* CallReturn(uint32_t aCaller, ptrdiff_t aOffset, uint32_t aTarget)
{
    const VersionDbPtr<uint8_t> caller(aCaller), target(aTarget);
    const auto* result = DirectCall::Return(caller.Get(), aOffset, reinterpret_cast<uintptr_t>(target.Get()));
    if (!result)
        spdlog::warn("Skyrim {}: unverified call to {} returning to {}+{:#x}. Caller recognition disabled.",
                     SkyrimRuntime::Name, aTarget, aCaller, aOffset);
    return result;
}

const void* VirtualReturn(uint32_t aCaller, ptrdiff_t aOffset, std::span<const uint8_t> aInstruction)
{
    const VersionDbPtr<uint8_t> caller(aCaller);
    const auto* result = DirectCall::VirtualReturn(caller.Get(), aOffset, aInstruction);
    if (!result)
        spdlog::warn("Skyrim {}: unverified virtual call returning to {}+{:#x}. Caller recognition disabled.",
                     SkyrimRuntime::Name, aCaller, aOffset);
    return result;
}
} // namespace Engine
