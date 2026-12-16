#pragma once
#include <copy/CopyTypes.h>

namespace Coop
{
struct GlanceCandidate
{
    ActorLife body;
    float distance{};
    bool detected{};
    bool dead{};
    bool disabled{};
    bool blocked{}; // 37919 says the NPC cannot look there.
};

struct HeadObservation
{
    std::array<std::optional<Gaze>, 6> slots;
    bool dead{};
    bool down{};
    bool disabled{};
    bool choseDefault{};
    bool firstPerson{};
    bool distant{};
    bool canPick{};
    bool lostTarget{};
};

struct ProjectedLook
{
    ActorLife body;
    Gaze gaze;
    uint64_t next{};
};

// Where a projected glance comes from this time.
enum class GlanceStep : uint8_t
{
    Drop,
    Hold,
    AskNative,
    AskParty
};

// What replaces 38012's own idle pick.
enum class AmbientStep : uint8_t
{
    Native,
    None,
    Party
};
} // namespace Coop
