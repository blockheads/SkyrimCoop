#pragma once
#include <join/AdmissionTypes.h>
#include <span>

namespace Coop
{
[[nodiscard]] std::optional<CharacterLabel> DescribeCharacter(const Character& aRecord);
[[nodiscard]] std::vector<PickRow> Choices(const Catalogue& aOffer, std::span<const Character> aLocal,
                                           const Character* apCurrent, const Character* apCreated);
[[nodiscard]] std::optional<Selection> Pick(const PickRow& aRow, const Catalogue& aOffer,
                                            std::span<const Character> aLocal, const Character* apCurrent,
                                            const Character* apCreated);
[[nodiscard]] std::optional<Character> Identify(const Selection& aPick, uint64_t aAccount, ActorLife aBody,
                                                std::span<const Character> aSaved);
} // namespace Coop
