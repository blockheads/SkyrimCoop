#pragma once
#include <Values/Justice.h>
#include <crime/CrimeTypes.h>

namespace Coop
{
[[nodiscard]] bool LosesProgress(const ServedTime& aServed);

[[nodiscard]] std::vector<Quantity> CollectEvidence(PlayerId aHost, PlayerId aPlayer, ActorLife aBody,
                                                    const Confiscation& aOrder, const Bag& aBag);
struct ReturnProgress
{
    int32_t left{};
    bool failed{};
};
[[nodiscard]] ReturnProgress CountReturned(int32_t aRequested, int32_t aMoved);
} // namespace Coop
