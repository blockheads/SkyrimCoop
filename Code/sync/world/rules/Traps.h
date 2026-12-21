#pragma once
#include <party/ActivityTypes.h>
#include <world/ObjectTypes.h>

namespace Coop
{
enum class TrapStep : uint8_t
{
    Native,
    Drop,
    Send
};
[[nodiscard]] TrapStep ContactStep(bool aHost, bool aOwn, bool aRelayed);
[[nodiscard]] TrapStep HitStep(bool aHost, bool aOwn);
[[nodiscard]] bool HasTrapVectors(TrapTouch::Kind aKind);
[[nodiscard]] bool AcceptTouch(PlayerId aSender, const ActorFacts& aActor, const TrapTouch& aTouch);
[[nodiscard]] bool AcceptBlow(const TrapBlow& aHit);
// A script's explosion names a loaded base and one place: an interior cell or an exterior worldspace.
[[nodiscard]] bool AcceptBlast(const ScriptBlast& aBlast);
// A blast is a moment: one a game could not place within a second (loading, no frame) is not placed later.
[[nodiscard]] bool BlastFresh(uint64_t aReceived, uint64_t aNow);
} // namespace Coop
