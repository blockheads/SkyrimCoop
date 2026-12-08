#pragma once

#include <Structs/CharacterMessages.h>

struct WaitingFor3D
{
    explicit WaitingFor3D(const NotifyCharacterSpawn& aSpawnRequest)
        : SpawnRequest(aSpawnRequest)
    {
    }

    NotifyCharacterSpawn SpawnRequest{};
};
