#pragma once
#include <Wire/Message.h>
#include <Values/Quests.h>
#include <Values/WorldState.h>
#include <cstdint>
#include <vector>

namespace Payloads
{
// The host's global variables that changed; a joining player gets all of them.
struct Globals
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Wire::List(Values, kMaxGlobals)); }
    bool operator==(const Globals&) const noexcept = default;

    static constexpr uint64_t kMaxGlobals = 0x10000; // Skyrim has about 1100
    std::vector<GlobalValue> Values;
};

using Quests = Coop::JournalPage;
} // namespace Payloads
struct NotifyGlobals final : MessageOf<Payloads::Globals, kNotifyGlobals> {};
struct NotifyQuests final : MessageOf<Payloads::Quests, kNotifyQuests> {};
