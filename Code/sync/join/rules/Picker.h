#pragma once
#include <join/AdmissionTypes.h>
#include <span>

namespace Coop
{
struct CatalogueEntry
{
    std::optional<CharacterLabel> label;
    bool full{};
};
[[nodiscard]] CatalogueEntry ListCharacter(size_t aCount, std::optional<CharacterLabel> aLabel);
[[nodiscard]] std::optional<CharacterLabel> DescribeCharacter(const Character& aRecord);
[[nodiscard]] std::vector<PickRow> Choices(const Catalogue& aOffer, std::span<const Character> aLocal,
                                           const Character* apCurrent, const Character* apCreated);
[[nodiscard]] std::optional<Selection> Pick(const PickRow& aRow, const Catalogue& aOffer,
                                            std::span<const Character> aLocal, const Character* apCurrent,
                                            const Character* apCreated);
[[nodiscard]] std::optional<Character> Identify(const Selection& aPick, uint64_t aAccount, ActorLife aBody,
                                                std::span<const Character> aSaved);
enum class PickStep : uint8_t
{
    Enter,
    Refresh,
    Unavailable,
    Occupied
};
[[nodiscard]] PickStep DecidePick(const Catalogue& aOffered, const Selection& aPick,
                                  const std::optional<Character>& aRecord, const std::optional<Character>& aPreview);
} // namespace Coop
