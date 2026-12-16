#pragma once
#include <Values/Screen.h>
#include <core/ActorTypes.h>
#include <map>
#include <scripts/ScriptTypes.h>

namespace Coop
{
enum class MessageRoute : uint8_t
{
    Local,
    Relay,
    Ignore
};

enum class PlayerPart : uint8_t
{
    Original, // Non-player reference
    Local,
    Party,
    Guest,
    Ignore
};

// The calling script's object identifies a hold across waits and separate fragments.
// It is meaningful only on the VM that made the call.
struct SceneSource
{
    ScriptCause cause;
    uint64_t owner{};
    [[nodiscard]] PlayerPart Part(const ScriptView& aView, uint32_t aForm, bool aMove = false) const;
    [[nodiscard]] static bool Announce(PlayerPart aPart, bool aCompleted, bool aActive, bool aIdle,
                                        std::optional<bool> aReturn);
    [[nodiscard]] MessageRoute Message(const ScriptView& aView) const;
    [[nodiscard]] std::optional<ScreenEffect> Follow(const ScriptView& aView, uint32_t aForm) const;
};

// Local identities only. Never dereference a remembered address or put it on the wire.
// This assumes Skyrim cannot reuse all four values together between successive frame observations.
struct PackageSlot
{
    uint32_t form{};
    uintptr_t process{}, data{};
    uint32_t started{};
    bool operator==(const PackageSlot&) const = default;
};

enum class MenuInput : uint8_t
{
    Free,
    Taken,
    Unavailable
};

struct ScenePlayer
{
    SubjectId cell{}, attachedExterior{};
    PackageSlot running;
    bool idle{}, driven{}, dead{}, mounted{}, paired{}, knocked{}, travelling{};
    MenuInput menu{};
};

struct ImageTime
{
    float elapsed{};
    std::optional<float> duration; // An unanimated modifier stays until removed.
    bool excluded{};               // Skyrim omits this instance from a save.
};
using ScreenImages = std::map<uint32_t, ImageTime>;

struct ScreenView
{
    uint32_t enabled{};
    bool first{}, driven{};
    uint32_t target{};
};

// The five ControlMap groups, plus the two independent camera locks, activation and the journal.
namespace Control
{
inline constexpr uint32_t move = 0x401, fight = 0x40, look = 2, sneak = 0x80, menus = 0x100, scriptPov = 0x1000,
                          beastPov = 0x2000, activate = 0x4000, journal = 0x8000;
inline constexpr uint32_t all = move | fight | look | sneak | menus | scriptPov | beastPov | activate | journal;
} // namespace Control

struct ScreenCall
{
    SceneSource source;
    ScreenEffect effect;
    std::optional<ScriptBox> box;
    WaitingStack stack;
};

// No offered button was selected. Papyrus uses -1 for Message.Show with no modal result.
// Only retirement of the chooser or session can abandon an accepted latent question.
inline constexpr int32_t kNoSelection = -1;

struct ScreenReply
{
    WaitingStack stack;
    int32_t button{kNoSelection};
};

enum class CameraSubject : uint8_t { Unavailable, Actor, Player };
struct SceneTarget
{
    std::optional<ActorKey> copy;
    std::optional<ActorSource> source;
    uint32_t restore{};
    bool operator==(const SceneTarget&) const = default;
    [[nodiscard]] CameraSubject Subject(bool aActor, bool aDrawn) const;
};

struct TakenScreen
{
    uint32_t controls{};
    std::optional<bool> first;
    bool driven{};
};

using ScreenLayers = std::vector<ScreenChange>;

enum class ImageWrite : uint8_t { Reject, Existing, Apply };
struct ImageStart
{
    ImageWrite write{};
    std::optional<float> time;
    [[nodiscard]] static ImageStart Decide(std::optional<float> aResume, bool aAnimated, float aDuration,
                                           std::optional<float> aClock, float aNotStarted, bool aSaved);
};
struct ScreenPrompt
{
    ScreenQuestion question;
    std::optional<ScreenAnswer> result;
    bool opened{}, sent{};
};
using SceneHolders = std::map<std::pair<PlayerId, uint64_t>, ScreenLayers>;

} // namespace Coop
