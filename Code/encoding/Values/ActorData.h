#pragma once


#include <Values/ActorValues.h>

struct ActorData
{

    bool operator==(const ActorData&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(InitialActorValues, IsDead); }

    ActorValues InitialActorValues;
    bool IsDead{};
};
