#include <Functions/Interface.h>
#include <Functions/SaveLoad.h>
#include <Interface/SaveList.h>
#include <adapters/Saves/SaveList.h>
#include <atomic>

namespace Coop::Native
{
namespace
{
std::atomic<HideSaveRows> s_hidden{};

bool RowsHidden() noexcept
{
    const auto hidden = s_hidden.load(std::memory_order_acquire);
    return hidden && hidden();
}

void ClearRows(const UISaveLoadManager& aManager) noexcept
{
    // Both 52890 and 52893 clear the Scaleform array with RemoveElements(0, -1).
    ENGINE_FUNCTION(removeElements, 82280);
    constexpr uint32_t kArray = 7;
    const auto& list = aManager.entryList;
    if (list.objectInterface && (list.type & GFxValue::kTypeMask) == kArray && list.value.object)
        removeElements(list.objectInterface, list.value.object, 0, -1);
}
} // namespace

std::optional<bool> OverwriteSave(BGSSaveLoadManager* apManager, std::string_view aName, uint64_t aTime)
{
    ENGINE_FUNCTION(overwrite, 35533);
    if (!apManager)
        return {};
    const auto& rows = apManager->saveGameList;
    for (uint32_t i = 0; i < rows.length; ++i)
    {
        auto* row = rows[i];
        if (row && row->fileTime == aTime && row->fileName.data && aName == row->fileName.data)
            return overwrite(row);
    }
    return {};
}

void SetSaveRowSource(HideSaveRows aHidden) noexcept
{
    s_hidden.store(aHidden, std::memory_order_release);
}

bool ShowEmptySaveList(UISaveLoadManager* apManager, GFxMovie** apMovie) noexcept
{
    if (!RowsHidden() || !apManager || !apMovie || !*apMovie)
        return false;

    // Finish an empty batch here. The save thread's list also serves Continue.
    ENGINE_FUNCTION(complete, 52928);
    ClearRows(*apManager);
    apManager->batchPending = false;
    complete(apMovie, true, 0, 0);
    return true;
}

void CharacterRowsBuilt(CharacterRows* apRows) noexcept
{
    // 52890 has already pushed "Show all saves", even with no characters.
    if (RowsHidden() && apRows && apRows->manager)
        ClearRows(*apRows->manager);
}
} // namespace Coop::Native
