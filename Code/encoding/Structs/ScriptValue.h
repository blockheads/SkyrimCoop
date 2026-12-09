#pragma once

#include <Structs/GameId.h>
#include <Wire/Archive.h>

#include <optional>
#include <string>
#include <type_traits>
#include <variant>
#include <vector>

// A Papyrus value: None, a number, a bool, a string or a form (as TForm: this game's, or the session's).
template <class TForm> using ScriptValueOf = std::variant<std::monostate, int32_t, float, bool, std::string, TForm>;

// An actor in the session (its session id), else a form from the game's data (its GameId).
struct ScriptForm
{
    bool operator==(const ScriptForm&) const noexcept = default;

    uint32_t SessionId{};
    GameId Form;
};

// A value as the session carries it (Payloads::RoutedCall).
using ScriptValue = ScriptValueOf<ScriptForm>;

// A form of one game, by its id there.
struct LocalForm
{
    bool operator==(const LocalForm&) const noexcept = default;

    uint32_t FormId{};
    // "The player" of the story's party call: each game's own player, sent as the player's form (0x14), not as this
    // game's character (docs/design/dragonborn.md, the absorb).
    bool EachPlayer{};
};

// A value as one game's script has it.
using LocalValue = ScriptValueOf<LocalForm>;

// Where a script's call goes (docs/design/party-calls.md): the host's game (a guest's own world change, made there for
// that guest), the game of a guest's character's owner (a native on "the player" the host's script called for it,
// party-model.md rule 2), every other game (the party's: the screen, shows, progression; each on its own player), or
// the game of the player a menu is for (a line's barter or trade: the host's rule lets one player at a time use its
// reference, sync/dialogue/PickerMenus.h).
enum class CallTo : uint8_t
{
    kHost,
    kOwner,
    kOthers,
    kPicker,
};

// A party call on the controls: takes them, or gives back the last its game held (one-simulator.md piece 9).
enum class CallControls : uint8_t
{
    kNone,
    kTakes,
    kGivesBack,
};

// A script's call of a native, made on another game: its class and name, its object (a method's form; None for a
// global native) and its arguments, forms as TForm.
template <class TForm> struct ScriptCallOf
{
    bool operator==(const ScriptCallOf&) const noexcept = default;

    // A native takes a handful; anything past it is a corrupt message.
    static constexpr uint64_t kMaxArguments = 16;

    std::string Class;
    std::string Function;
    ScriptValueOf<TForm> Self{};
    std::vector<ScriptValueOf<TForm>> Arguments{};

    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Class, Function, Self, Wire::List(Arguments, kMaxArguments)); }
};

// A call as the session carries it, and as one game's script makes it.
using ScriptCall = ScriptCallOf<ScriptForm>;
using LocalCall = ScriptCallOf<LocalForm>;

// The codec (Wire/ScriptValueCodec.cpp): its kind's index in 8 bits, then its value (an integer zero-extended); a kind
// this build does not know fails the read.
void WriteValue(Wire::Buffer::Writer& aWriter, const ScriptValue& acValue) noexcept;
void ReadValue(Wire::Buffer::Reader& aReader, ScriptValue& aValue) noexcept;
