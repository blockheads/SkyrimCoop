#pragma once

#include <Messages/CharacterMessages.h>

struct WaitingFor3D
{
    explicit WaitingFor3D(const NotifyCharacterSpawn& aSpawnRequest)
        : SpawnRequest(aSpawnRequest)
    {
    }

    NotifyCharacterSpawn SpawnRequest{};
};
