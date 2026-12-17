#pragma once
#include <copy/CopyPort.h>

struct Actor;
struct TESForm;

namespace Coop::Native
{
[[nodiscard]] std::map<ItemId, int32_t> CarriedItems(const Actor& aActor);
[[nodiscard]] std::vector<Garment> Clothing(const Actor& aActor);
[[nodiscard]] bool BothSlots(const TESForm* apItem);
[[nodiscard]] Hands HeldItems(const Actor& aActor);
[[nodiscard]] ActorCondition Condition(Actor& aActor);
} // namespace Coop::Native
