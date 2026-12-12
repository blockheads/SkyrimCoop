#pragma once

namespace Hooks
{
struct DeveloperCallbacks
{
    bool (*attack)(void*, void*, bool);
    bool (*lastHostile)(bool);
};

void SetDeveloperCallbacks(DeveloperCallbacks aCallbacks);
} // namespace Hooks
