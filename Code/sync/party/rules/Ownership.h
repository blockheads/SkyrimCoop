#pragma once
#include <party/OwnershipTypes.h>
#include <span>

namespace Coop
{
[[nodiscard]] SubjectId AliasId(uint32_t aQuest, uint32_t aSlot);
[[nodiscard]] SubjectId SelectAlias(std::span<const AliasFact> aAliases);
[[nodiscard]] Grant ClassifyGrant(const GrantFacts& aFacts);
} // namespace Coop
