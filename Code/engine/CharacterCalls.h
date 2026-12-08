#pragma once

#include <Primitives.h>

struct Actor;

// Our calls making characters (future hooks/characters).
namespace CharacterCalls
{
// Allocated (our allocator hook adds the extension) and built past our constructor hook (Actor.cpp, 40245).
GamePtr<Actor> New() noexcept;
} // namespace CharacterCalls
