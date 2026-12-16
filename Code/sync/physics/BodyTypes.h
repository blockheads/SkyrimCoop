#pragma once
#include <Values/BodyMotion.h>
#include <map>
#include <optional>

namespace Coop
{
struct BodyRead
{
    BodySample sample;
    uint64_t model{};
    bool awake{};
    bool touched{};
    bool held{};
    bool changed{};
    bool nodeBehind{};
    bool placed{};
    std::vector<BodyId> contacts;
    char axis{}; // A single coordinate setter. A whole transform has no axis.
};

struct ModelSetting
{
    BodySetting value;
    uint64_t model{};
    bool operator==(const ModelSetting&) const = default;
};

struct BodyScene
{
    bool observed{}; // A gated frame provides no evidence of a model unloading.
    std::map<BodyId, BodyRead> reads;
    std::vector<ModelSetting> settings;
    std::optional<BodyId> grabbedActor; // The springs can outlive the observed ragdoll.
};

struct RagdollSeen
{
    bool dead{}, knocked{}, paired{}, held{};
    bool watched{}; // Playback asked for this life.
    bool settled{}; // Playback asked only to hear it wake.
};
enum class RagdollUse : uint8_t
{
    Skip,
    Read,
    ReadAwake
};
[[nodiscard]] RagdollUse DecideRagdollRead(const RagdollSeen& aSeen);

enum class BodyGroup : uint8_t
{
    Original,
    Moving,
    Played
};
enum class BodyWrite : uint8_t
{
    None,
    Steer,
    Place,
    Sleep,
    PlaceAsleep
};
enum class KnockStep : uint8_t
{
    None,
    Knock,
    Hold,
    Rise
};
struct BodyCommand
{
    BodyId id;
    BodyGroup group{};
    KnockStep knock{};
    bool release{};
    bool followNode{};
    bool supported{};
    BodyWrite write{};
    Location root;
    std::vector<RigidPose> parts;
};
} // namespace Coop
