#pragma once
#include <kill_moves/PairTypes.h>
#include <optional>

namespace Coop
{
// The latest selection an attacker's wind-up belongs to.
struct SwingMark
{
    uint64_t id{};
    ActorKey target;
    bool admitted{};
    bool hit{};
};

[[nodiscard]] bool AdmitsSwing(const SwingMark& aMark, const Attack& aAttack, bool aTargetPresent);
[[nodiscard]] bool SwingStillOpen(const SwingMark& aMark, uint64_t aSwing);

struct PairBody
{
    bool dead{};
    bool knockedDown{};
    bool ragdoll{};
    bool paired{};
    bool killMove{};
};

[[nodiscard]] bool CanEnterPair(const PairBody& aBody);

struct PairCamera
{
    bool sameTarget{};
    bool firstPerson{};
    bool thirdPerson{};
};

// Changes a pair made to one actor, in the order they are undone.
enum class RestoreStep : uint8_t
{
    Clip,
    Random,
    KillMove,
    Killer,
    Camera,
    Position
};
struct RestoreFacts
{
    bool prepared{}; // the pair's native start was reached
    bool seeded{};
    bool scene{};
    bool inClip{};
    bool killedBefore{};
    bool killMove{};
    bool dead{};
    bool killerAssigned{};
    bool player{};
    bool firstPersonBefore{};
    PairCamera camera;
    bool failed{};
    bool sameCell{};

    [[nodiscard]] bool Inspect(RestoreStep aStep) const;
};

[[nodiscard]] bool LeavesFirstPerson(const PairCamera& aCamera);
[[nodiscard]] bool Undoes(RestoreStep aStep, const RestoreFacts& aFacts);

enum class HoldRelease : uint8_t
{
    None,
    End,
    Drop
};
struct DeathHold
{
    bool copy{};
    bool prepared{};
    bool heldBefore{};
    bool killMove{};
    bool active{};
    uint32_t count{};
};

// A native kill about to be queued, with the pair its victim and killer are in.
struct KillQuery
{
    std::optional<Origin> origin;
    bool clipDeath{};
    bool ended{};
    bool finishing{};
    bool together{}; // both actors belong to the same world's publication
    bool guarded{};
    ActorKey victim;
    ActorKey killer;
    std::optional<NativeInstance> victimPair;
    std::optional<NativeInstance> killerPair;
};
enum class KillQueueStep : uint8_t
{
    Native,
    Refuse,
    Track
};

[[nodiscard]] KillQueueStep DecideQueuedKill(const KillQuery& aKill);
[[nodiscard]] HoldRelease DecideHoldRelease(const DeathHold& aHold);
} // namespace Coop
