#pragma once
#include <cstdint>

struct BGSSaveLoadFile;
namespace Hooks
{
struct LoadCallbacks
{
    void (*started)(const BGSSaveLoadFile*);
    void (*preparing)();
    void (*finished)(bool);
};
void WatchLoads(LoadCallbacks aCallbacks);
} // namespace Hooks
