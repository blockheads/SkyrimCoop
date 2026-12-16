#pragma once
#include <copy/CopyPort.h>

struct TESNPC;
struct PlayerCharacter;

namespace Coop::Native
{
[[nodiscard]] Appearance ReadLooks(const TESNPC& aBase);
[[nodiscard]] Appearance NpcLooks(const TESNPC& aBase);
[[nodiscard]] std::vector<Tints::Entry> ReadTints(const PlayerCharacter& aPlayer);
[[nodiscard]] TESNPC* CreateBase(const Appearance& aLooks);
} // namespace Coop::Native
