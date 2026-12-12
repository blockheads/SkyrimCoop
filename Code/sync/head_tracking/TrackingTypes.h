#pragma once
#include <copy/CopyTypes.h>

namespace Coop
{
struct GlanceCandidate
{
    ActorLife body;
    float distance{};
    bool eligible{};
};

struct HeadObservation
{
    std::array<std::optional<Gaze>, 6> slots;
    bool dead{};
    bool hidden{};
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
} // namespace Coop
