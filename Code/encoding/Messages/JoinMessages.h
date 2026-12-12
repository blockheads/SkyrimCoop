#pragma once
#include <Wire/Message.h>
#include <cstdint>
#include <string>
#include <vector>

namespace Payloads
{
// A guest to the host: the saves its store holds now (their ids), after one came in or was dropped.
struct SaveHeld
{
    static constexpr size_t kMaxSaves = 16;

    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Wire::List(Saves, kMaxSaves)); }
    bool operator==(const SaveHeld&) const noexcept = default;

    std::vector<std::string> Saves; // SHA-256 ids, 32 binary bytes each
};

// A piece of a save on its way (docs/design/join-flow.md, "Save sync"): the save's image encoded against Base.
struct SaveChunk
{
    static constexpr uint32_t kMaxData = 32 * 1024;

    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        aArchive(Save, Base, Size, Total, Offset, Ahead, Data);
    }
    bool operator==(const SaveChunk&) const noexcept = default;

    std::string Save;  // the image's SHA-256 id, 32 binary bytes
    std::string Base;  // the id of the image it is encoded against; empty: against none
    uint32_t Size{};   // the image's size
    uint32_t Total{};  // the encoded save's size
    uint32_t Offset{}; // this piece's offset in the encoded save
    bool Ahead{};      // sent while playing, for a later load; false: this game loads it now
    std::string Data;  // at most kMaxData bytes
};
} // namespace Payloads
struct SaveHeldRequest final : MessageOf<Payloads::SaveHeld, kSaveHeldRequest> {};
struct NotifySaveChunk final : MessageOf<Payloads::SaveChunk, kNotifySaveChunk> {};
