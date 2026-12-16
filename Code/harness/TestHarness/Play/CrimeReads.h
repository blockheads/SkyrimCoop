#pragma once

#include <nlohmann/json.hpp>

struct Actor;
struct PlayerCharacter;
struct TESFaction;

namespace TestHarness::CrimeReads
{
[[nodiscard]] nlohmann::json Bounty(const PlayerCharacter& aPlayer);
[[nodiscard]] nlohmann::json State(Actor& aActor, TESFaction& aFaction, PlayerCharacter& aPlayer);
[[nodiscard]] nlohmann::json Reaction(Actor& aActor, Actor& aTarget);
[[nodiscard]] nlohmann::json Trespass(const Actor& aActor, PlayerCharacter& aPlayer);
[[nodiscard]] nlohmann::json Knowledge(const Actor& aWitness, Actor& aTarget);
[[nodiscard]] nlohmann::json Meter(Actor& aTarget);
} // namespace TestHarness::CrimeReads
