#pragma once
#include <cstdint>
#include <join/SaveTypes.h>

namespace Coop
{
struct MenuStatus
{
    uint64_t now{};
    bool inGame{};
    bool mainMenu{};
    bool loading{};
    bool readingItems{};
    bool hasBackup{};
    bool invalidRecords{};
    bool hasGame{};
    bool hasGuests{};
    bool leaving{};
    bool stalled{};
    uint32_t unverifiedCallers{};
    EntryPhase entry{};
    LoadResult worldLoad{};
};

struct PlayerCapture
{
    std::optional<Character> player;
    std::string problem;
};

struct CreationUpdate
{
    bool running{};
    bool completed{};
    bool displaced{};
};
} // namespace Coop
