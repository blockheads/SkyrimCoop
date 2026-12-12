#pragma once
#include <join/SaveTypes.h>

namespace Coop
{
// One observation at the main loop, after consuming the native load callbacks.
struct PlayFrame
{
    uint64_t now{};
    LoadResult ordinary{};
    bool ready{};
    bool mainMenu{};
    bool readingItems{};
    bool idleStorage{};
    bool changingWorld{};
    bool transferring{};
    bool invalidRecords{};
    bool displaced{};
    bool backup{};
};

struct HostPlayer
{
    WorldId world{};
    std::optional<Character> player;
    std::string problem;
};
} // namespace Coop
