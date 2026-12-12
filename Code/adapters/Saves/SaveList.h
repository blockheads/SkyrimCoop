#pragma once

struct CharacterRows;
struct GFxMovie;
struct UISaveLoadManager;

namespace Coop::Native
{
// Publish the session's decision without reading session state from the menu.
void SetSaveRowsHidden(bool aHidden) noexcept;
bool ShowEmptySaveList(UISaveLoadManager* apManager, GFxMovie** apMovie) noexcept;
void CharacterRowsBuilt(CharacterRows* apRows) noexcept;
} // namespace Coop::Native
