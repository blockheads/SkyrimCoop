#pragma once
#include <Values/WorldSave.h>
#include <cstdint>
#include <optional>

namespace Coop
{
enum class TravelerUse : uint8_t
{
    Host,
    Import
};

struct TravelerIdentity
{
    CharacterId id{};
    StoryId story{};
    bool newStory{}; // A solo import without a verified origin needs its own story.
};

[[nodiscard]] bool OwnsTraveler(uint64_t aAccount, const Character& aCharacter) noexcept;
// A zero ID requests a fresh character. A missing result refuses the operation.
[[nodiscard]] std::optional<TravelerIdentity> DecideTraveler(TravelerUse aUse, uint64_t aAccount,
                                                             const WorldSave* apRecords);
[[nodiscard]] bool CanWritePortable(const Character& aCharacter);
enum class ProgressRead : uint8_t { Unavailable, Full, Sheet };
[[nodiscard]] ProgressRead ProgressProjection(bool aHosting, bool aRaceMenu, bool aReadingItems);
} // namespace Coop
