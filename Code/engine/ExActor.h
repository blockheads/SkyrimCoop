#pragma once

#include <ActorExtension.h>
#include <PlayerCharacter.h>

// What the allocator hook (Memory.cpp, 68115) places for an actor: the engine's object, our extension after it.
struct ExActor : Actor, ActorExtension
{
};

struct ExPlayerCharacter : PlayerCharacter, ActorExtension
{
};
