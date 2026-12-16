#pragma once
#include <Values/WorldSave.h>
#include <string>

namespace Coop
{
enum class EntryPhase : uint8_t
{
    Waiting,
    Transfer,
    Installed,
    Ready,
    Refused,
    Failed,
    TimedOut,
    MissingBase
};
struct EntryStatus
{
    SaveKey key;
    EntryPhase phase{};
    std::string digest;
    template <class T> void Fields(T& a) noexcept
    {
        a(key, phase, digest);
    }
    bool operator==(const EntryStatus&) const = default;
};
struct Reload
{
    WorldId world{};
    ActorLife body{};
    template <class T> void Fields(T& a) noexcept
    {
        a(world, body);
    }
    bool operator==(const Reload&) const = default;
};
} // namespace Coop
