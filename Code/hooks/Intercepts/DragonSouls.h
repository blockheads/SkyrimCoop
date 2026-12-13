#pragma once

#include <ScopedSet.h>

// A gain at 38505 announces "Dragon soul absorbed" and sends DragonSoulsGained.
// ScopedSilence suppresses both on this thread while restoring an existing count.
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
