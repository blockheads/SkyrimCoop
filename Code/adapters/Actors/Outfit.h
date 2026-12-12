#pragma once
#include <copy/CopyPort.h>

struct Actor;
struct TESForm;

namespace Coop::Native
{
[[nodiscard]] std::vector<Garment> Clothing(const Actor& aActor);
[[nodiscard]] bool BothSlots(const TESForm* apItem);
[[nodiscard]] Hands HeldItems(const Actor& aActor);
[[nodiscard]] std::vector<FactionRank> Memberships(const Actor& aActor);
[[nodiscard]] ActorCondition Condition(const Actor& aActor, bool aPlayer);
} // namespace Coop::Native
