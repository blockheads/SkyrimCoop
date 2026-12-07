#pragma once

#include <Wire/Message.h>
#include <Structs/ReferenceUpdate.h>
#include <Wire/Buffer.h>

namespace Payloads
{
struct ReferencesMove
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        aArchive(Tick, Wire::List(Updates, ReferenceUpdate::kMaxPerMessage));
    }
    bool operator==(const ReferencesMove&) const noexcept = default;

    uint64_t Tick{};
    std::map<uint32_t, ReferenceUpdate> Updates{};
};
} // namespace Payloads
struct NotifyReferencesMove final : MessageOf<Payloads::ReferencesMove, kNotifyReferencesMove> {};

struct ReferencesMoveRequest final : MessageOf<Payloads::ReferencesMove, kReferencesMoveRequest> {};
