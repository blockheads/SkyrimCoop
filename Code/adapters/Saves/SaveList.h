#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

struct BGSSaveLoadManager;
struct CharacterRows;
struct GFxMovie;
struct UISaveLoadManager;

namespace Coop::Native
{
// No result if the catalogue changed and the selected row is gone.
[[nodiscard]] std::optional<bool> OverwriteSave(BGSSaveLoadManager* apManager, std::string_view aName, uint64_t aTime);

// Bind the same published restriction as the save/load requests. The reader must be thread-safe.
// A null source or a false result leaves Skyrim in charge of both lists.
using HideSaveRows = bool (*)() noexcept;
void SetSaveRowSource(HideSaveRows aHidden) noexcept;
bool ShowEmptySaveList(UISaveLoadManager* apManager, GFxMovie** apMovie) noexcept;
void CharacterRowsBuilt(CharacterRows* apRows) noexcept;
} // namespace Coop::Native
