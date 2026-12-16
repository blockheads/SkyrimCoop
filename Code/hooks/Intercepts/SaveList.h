#pragma once

struct CharacterRows;
struct GFxMovie;
struct UISaveLoadManager;

namespace Hooks
{
struct SaveListCallbacks
{
    bool (*saves)(UISaveLoadManager*, GFxMovie**);
    void (*characters)(CharacterRows*);
};
void SetSaveListCallbacks(SaveListCallbacks aCallbacks);
} // namespace Hooks
