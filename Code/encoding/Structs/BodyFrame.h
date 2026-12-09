#pragma once

#include <Structs/GameId.h>
#include <Wire/Quantize.h>

#include <algorithm>

#include <glm/gtc/quaternion.hpp>
#include <glm/vec3.hpp>

#include <compare>
#include <cstdint>

// A physics body, the same on every game (docs/design/physics-sync.md, "Body keys"): a reference's (Object, its
// GameId; a created one by ObjectChange::kCreatedModId) or an actor's ragdoll's (Actor, its session id), and its
// place there (the 3D's depth-first collision objects, or the ragdoll's bodies in order).
struct BodyKey
{
    GameId Object;
    uint32_t Actor{};
    uint8_t Index{};

    bool operator==(const BodyKey&) const noexcept = default;
    auto operator<=>(const BodyKey& acRhs) const noexcept
    {
        return std::tie(Object.ModId, Object.BaseId, Actor, Index) <=> std::tie(acRhs.Object.ModId, acRhs.Object.BaseId, acRhs.Actor, acRhs.Index);
    }
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Object, Actor, Wire::Bits<8>(Index)); }
};

// Where a body is and how it moves, in game units (positions, units/s) and radians; Gravity: it is falling freely,
// so a guess adds the world's gravity (else it goes on as it moves). Knocked: an actor's ragdoll whose owner lives,
// knocked down (its copies go down with it; a dead one's wait for its death).
struct BodyFrame
{
    BodyKey Key{};
    glm::vec3 Position{};
    glm::quat Rotation{1.f, 0.f, 0.f, 0.f};
    glm::vec3 LinearVelocity{};
    glm::vec3 AngularVelocity{};
    bool Gravity{};
    bool Knocked{};

    // On the wire (what its receiver gets: Wire::Quantized), about kWireBytes: positions in 1/32 unit over 24 bits
    // (±262144: every worldspace), velocities in 1/4 unit/s and angular ones in 1/512 rad/s over 16 bits, its rotation
    // the smallest three.
    static constexpr float kPositionScale = 32.f;
    static constexpr float kVelocityScale = 4.f;
    static constexpr float kAngularScale = 512.f;
    static constexpr size_t kWireBytes = 32;

    bool operator==(const BodyFrame& acRhs) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        aArchive(Key, Wire::Fixed<24>(Position, kPositionScale), Wire::Rotation(Rotation), Wire::Fixed<16>(LinearVelocity, kVelocityScale),
                 Wire::Fixed<16>(AngularVelocity, kAngularScale), Gravity);
        if (Key.Actor)
            aArchive(Knocked);
    }
};

// Where a body is, with full precision: a rest (where it stays), or where a guest drives it.
struct BodyPose
{
    BodyKey Key{};
    glm::vec3 Position{};
    glm::quat Rotation{1.f, 0.f, 0.f, 0.f};
    bool Knocked{}; // a living owner still down: keep steering here until its movement says it gets up

    bool operator==(const BodyPose& acRhs) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        aArchive(Key, Position.x, Position.y, Position.z, Rotation.x, Rotation.y, Rotation.z, Rotation.w);
        if (Key.Actor)
            aArchive(Knocked);
    }
};

// Who simulates a body, as the game receiving its state hears it (docs/design/physics-authority-plan.md).
enum class BodyAuthor : uint8_t
{
    kNone,  // nobody's: the host's game simulates it
    kYou,   // the receiving game's player
    kOther, // another player
};

// Sequence numbers wrap at 16 bits: a is newer than b when it is less than half the range ahead.
[[nodiscard]] constexpr bool SeqAfter(uint16_t aA, uint16_t aB) noexcept
{
    return aA != aB && static_cast<uint16_t>(aA - aB) < 0x8000;
}

// A body's state on the stream (Fiedler's scheme): its authority and two sequence numbers, held or at rest, and its
// frame. At rest its pose goes exact and still; moving, quantized as a BodyFrame (what its receiver gets: Wire::Quantized).
struct BodyState
{
    BodyFrame Frame{};
    BodyAuthor Author{};
    uint16_t AuthSeq{}; // +1 at each take of authority and at each rest
    uint16_t GrabSeq{}; // +1 at each grab; a newer one beats any AuthSeq
    bool Grabbed{};
    bool AtRest{};
    bool Placed{};      // at rest where the host's game put it (a script, the console): held there asleep, never woken
    bool ConfirmOnly{}; // host clears or confirms a retired/superseded claim without applying a pose to playback
    bool Rejected{};    // with ConfirmOnly: host refused a superseded claim, not a confirmed own rest

    bool operator==(const BodyState& acRhs) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        aArchive(Frame.Key, Wire::Bits<2>(Author), Wire::Bits<16>(AuthSeq), Wire::Bits<16>(GrabSeq), Grabbed, AtRest);
        if constexpr (TArchive::kReading)
            Author = std::min(Author, BodyAuthor::kOther);
        if (AtRest)
        {
            aArchive(Placed, ConfirmOnly);
            if (ConfirmOnly)
                aArchive(Rejected);
            aArchive(Frame.Position.x, Frame.Position.y, Frame.Position.z, Frame.Rotation.x, Frame.Rotation.y, Frame.Rotation.z, Frame.Rotation.w);
        }
        else
            aArchive(Wire::Fixed<24>(Frame.Position, BodyFrame::kPositionScale), Wire::Rotation(Frame.Rotation),
                     Wire::Fixed<16>(Frame.LinearVelocity, BodyFrame::kVelocityScale), Wire::Fixed<16>(Frame.AngularVelocity, BodyFrame::kAngularScale),
                     Frame.Gravity);
        if (Frame.Key.Actor)
            aArchive(Frame.Knocked);
    }
};
