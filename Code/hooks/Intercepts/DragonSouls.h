#pragma once

#include <ScopedSet.h>

// DragonSouls' value sink (38505): a gain shows "Dragon soul absorbed" and sends DragonSoulsGained. While a
// ScopedSilence lives, this thread's writes show and send nothing: a joining character's own count is set, not gained
// (docs/design/dragonborn.md, "Joining and rejoining").
namespace DragonSouls
{
using Quiet = bool (*)();
void SetQuiet(Quiet aQuiet);

class ScopedSilence
{
  public:
    ScopedSilence() noexcept;

  private:
    ScopedSet<bool> m_set;
};
} // namespace DragonSouls
