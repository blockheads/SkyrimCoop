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
    bool placed{};   // a move mark on the reference this frame (ReferencePlaced decides whether it was a placement)
    bool followed{}; // every mark came from the reference following its own node (19826)
    float followApart{}; // how far the reference ended from its node after following it
    std::vector<BodyId> contacts;
    char axis{}; // A single coordinate setter. A whole transform has no axis.
};

// A keyframed loose item's place and its parts' node places, as one game reads them.
struct KeyframedPose
{
    ObjectPose place;
    std::vector<PartPlace> parts;
    bool operator==(const KeyframedPose&) const = default;
};

struct ModelSetting
{
    BodySetting value;
    uint64_t model{};
    bool operator==(const ModelSetting&) const = default;
};

// A loose item Skyrim keyframed in its fall because the cell below was not in memory (19826).
struct StrandedItem
{
    uint32_t motion{};   // its motion type before
    ObjectPose lies;     // where its body hangs
    ObjectPose stood;    // where 19826 left its reference, at its plugin's angle: the fall turned its own
    std::optional<bool> gridLoaded; // the outdoor cell it fell into, none indoors
    bool cellLoaded{};              // its own
};
enum class StrandedStep : uint8_t
{
    Stay,
    Return,
    Free
};

// What a new 3D, or none, makes of a script's setting.
enum class SettingStep : uint8_t
{
    Hold,   // the new 3D is keyframed too
    Wait,   // no 3D, or its body cannot be read yet
    Free,   // the new 3D is dynamic
    End
};

struct BodyScene
{
    bool observed{}; // A gated frame provides no evidence of a model unloading.
    std::map<BodyId, BodyRead> reads;
    std::vector<ModelSetting> settings;
    std::map<SubjectId, StrandedItem> stranded;
    std::vector<BodyId> unread; // moved with nobody to read it: during a load, or before its new 3D is up
    std::optional<BodyId> grabbedActor; // The springs can outlive the observed ragdoll.
};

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
// A copy lies because its owner fell. Skyrim's knock update may not raise it until the owner rises.
struct Fall
{
    bool seen{};     // The owner's lying body has arrived. Before that only its graph's event told of the fall.
    uint64_t told{}; // When it did. The owner may have risen without an event (a load), so this alone has an end.
    bool operator==(const Fall&) const = default;
};
struct FallFacts
{
    bool copy{}, dead{};
    uint8_t knock{}; // ActorState's: 1 to 4 lying or on its way down, 5 and 6 getting up.
    bool read{};     // This frame read its ragdoll, so a step of None is an answer.
    KnockStep step{};
    bool event{}; // Its owner's Ragdoll graph event knocked it this frame.
    uint64_t now{};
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
