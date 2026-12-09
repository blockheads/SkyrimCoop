#pragma once

#include <Messages/WorldMessages.h>
#include <world/DestructionRow.h>
#include <world/EnabledRow.h>

#include <spdlog/spdlog.h>

#include <algorithm>
#include <array>
#include <bit>
#include <format>
#include <string>
#include <string_view>
#include <vector>

// World-state messages as one log line each (host sends, guest applies or proposes): what a scenario's failure
// digest shows of them.
namespace WorldStateLog
{
inline std::string Describe(const ObjectChange& acChange)
{
    const auto cObject = acChange.Object.LogFormat();
    switch (acChange.Type)
    {
    case ObjectChange::Kind::kActivate: return std::format("activate {:X} by {:X} (open state {})", cObject, acChange.Activator.LogFormat(), acChange.OpenState);
    case ObjectChange::Kind::kAnimation: return std::format("animation {:X} '{}' '{}'", cObject, acChange.Animation, acChange.Event);
    case ObjectChange::Kind::kItems: return std::format("items {:X} holds {} of {:X}", cObject, acChange.Value, acChange.Item.LogFormat());
    case ObjectChange::Kind::kEnabled:
    {
        const EnabledRow::State cState = EnabledRow::Unpack(acChange.Value);
        return std::format("{} {:X}{}", cState.Deleted ? "delete" : cState.Enabled ? "enable" : "disable", cObject, cState.Destroyed ? " destroyed" : "");
    }
    // ReferenceStates' packing: the level in the low byte, locked at 0x100.
    case ObjectChange::Kind::kLock:
        return std::format("lock {:X} {} at {}", cObject, (acChange.Value & 0x100) ? "locked" : "unlocked", acChange.Value & 0xFF);
    case ObjectChange::Kind::kOpenState: return std::format("{} {:X}", acChange.Value ? "open" : "close", cObject);
    case ObjectChange::Kind::kMove:
        if (acChange.Data.size() == 6 * sizeof(float))
        {
            std::array<char, 6 * sizeof(float)> bytes{};
            std::ranges::copy(acChange.Data, bytes.begin());
            const auto values = std::bit_cast<std::array<float, 6>>(bytes);
            return std::format("move {:X} to ({:.0f}, {:.0f}, {:.0f}) angle ({:.2f}, {:.2f}, {:.2f})", cObject, values[0], values[1], values[2], values[3], values[4], values[5]);
        }
        return std::format("move {:X}", cObject);
    case ObjectChange::Kind::kScale: return std::format("scale {:X} {}%", cObject, acChange.Value);
    case ObjectChange::Kind::kMotion: return std::format("motion {:X} {}", cObject, acChange.Value & 0xFF);
    case ObjectChange::Kind::kDestruction: return std::format("destruction {:X} health {:g}", cObject, DestructionRow::Unpack(acChange.Value));
    case ObjectChange::Kind::kCellFlags: return std::format("cell flags {:X} {:X}", cObject, acChange.Value);
    case ObjectChange::Kind::kOwner: return std::format("owner {:X} {:X}", cObject, acChange.Item.LogFormat());
    case ObjectChange::Kind::kCreate: return std::format("create {:X} of {:X}", cObject, acChange.Item.LogFormat());
    case ObjectChange::Kind::kRecord: return std::format("record {:X} {:X}", cObject, acChange.Value);
    case ObjectChange::Kind::kGraph: return std::format("graph {:X}: {} bytes", cObject, acChange.Data.size());
    case ObjectChange::Kind::kHarvested: return std::format("{} {:X}", acChange.Value ? "harvested" : "unharvested", cObject);
    case ObjectChange::Kind::kBase: return std::format("base {:X} {:X}", cObject, acChange.Item.LogFormat());
    case ObjectChange::Kind::kContents:
        return std::format("contents {:X}: {} items", cObject, ObjectChange::UnpackContents(acChange.Data).size());
    case ObjectChange::Kind::kSaveData: return std::format("save data {:X} flags {:X} ({} bytes)", cObject, acChange.Value, acChange.Data.size());
    }
    return std::format("kind {} {:X}", static_cast<int>(acChange.Type), cObject);
}

// The first few, then how many more.
template <class T, class F> std::string List(const std::vector<T>& acItems, F aDescribe, size_t aMax = 8)
{
    std::string text;
    for (size_t i = 0; i < acItems.size() && i < aMax; ++i)
        text += (i ? "; " : "") + aDescribe(acItems[i]);
    if (acItems.size() > aMax)
        text += std::format("; and {} more", acItems.size() - aMax);
    return text;
}

// Live object changes: a script's TranslateTo moves its reference every frame (18898), so moves go at debug.
inline void LogLive(std::string_view aWhat, const std::vector<ObjectChange>& acChanges)
{
    std::vector<const ObjectChange*> others, moves;
    for (const auto& cChange : acChanges)
        (cChange.Type == ObjectChange::Kind::kMove ? moves : others).push_back(&cChange);
    const auto cDescribe = [](const ObjectChange* apChange) { return Describe(*apChange); };
    if (!others.empty())
        spdlog::info("{} {} object changes: {}", aWhat, others.size(), List(others, cDescribe, 16));
    if (!moves.empty())
        spdlog::debug("{} {} moves: {}", aWhat, moves.size(), List(moves, cDescribe, 16));
}
} // namespace WorldStateLog
