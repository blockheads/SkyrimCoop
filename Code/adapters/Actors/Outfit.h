#pragma once
#include <copy/CopyPort.h>

struct Actor;

namespace Coop::Native
{
[[nodiscard]] std::vector<Garment> Clothing(const Actor& aActor);
[[nodiscard]] Hands HeldItems(const Actor& aActor);
[[nodiscard]] ActorCondition Condition(const Actor& aActor);
} // namespace Coop::Native
