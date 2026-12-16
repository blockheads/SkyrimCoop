#pragma once
#include <copy/CopyTypes.h>
#include <scripts/ScriptTypes.h>

namespace Coop
{
struct ScriptChange
{
    ScriptCause cause;
    ItemId item{};
    int32_t amount{};
};

struct ScriptPublication
{
    ScriptView view;
    std::vector<ScriptChange> events;
};

[[nodiscard]] std::optional<ScriptPublication> PublishScripts(const ScriptView& aOld, const CopyView& aView,
                                                              std::span<const ActorSource> aSources,
                                                              std::span<const ScriptProfile> aProfiles,
                                                              uint64_t aVersion, int64_t aGold, bool aPort);
} // namespace Coop
