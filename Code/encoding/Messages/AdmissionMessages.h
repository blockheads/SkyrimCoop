#pragma once
#include <Values/Admission.h>
#include <Values/GameInstall.h>
#include <Values/GameVersions.h>
#include <cstdint>
#include <string>

// Admission precedes the game session. The handshake step selects the record, so the first field is the protocol.
namespace Payloads
{
struct Hello
{
    uint32_t version{Coop::kProtocol};
    Coop::LocalInstall install;
    template <class T> void Fields(T& a) noexcept
    {
        a(version, install);
    }
    bool operator==(const Hello&) const = default;
};

struct Choice
{
    uint32_t version{Coop::kProtocol};
    Coop::Selection selection;
    template <class T> void Fields(T& a) noexcept
    {
        a(version, selection);
    }
    bool operator==(const Choice&) const = default;
};

enum class Refusal : uint8_t
{
    None,
    Protocol,
    ModsDiffer,
    Unavailable,
    Occupied,
    Busy,
    TimedOut,
    WrongBuild,
    WrongGame
};

// The host can refresh a stale list, assign a seat or decline. Only labels travel in the list.
struct Answer
{
    uint32_t version{Coop::kProtocol};
    Coop::Catalogue catalogue;
    Coop::PlayerId seat{};
    Refusal reason{};
    std::string mismatch;
    template <class T> void Fields(T& a) noexcept
    {
        a(version, catalogue, seat, reason);
        // Only the installation comparison has game-specific details. Two disjoint orders can list 8192 names.
        if (reason == Refusal::WrongBuild || reason == Refusal::WrongGame || reason == Refusal::ModsDiffer)
            a(Wire::Blob(mismatch, 4ull * 1024 * 1024));
    }
    bool operator==(const Answer&) const = default;
};
} // namespace Payloads
