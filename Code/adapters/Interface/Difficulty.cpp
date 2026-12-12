#include <PlayerCharacter.h>
#include <References.h>
#include <TES.h>
#include <adapters/Interface/Difficulty.h>

namespace Coop::Native
{
uint32_t DifficultyPreference() noexcept
{
    return static_cast<uint32_t>(*Settings::GetDifficulty());
}

uint32_t PlayerDifficulty() noexcept
{
    const auto* player = PlayerCharacter::Get();
    return player ? static_cast<uint32_t>(player->difficulty) : DifficultyPreference();
}

void SetDifficultyPreference(uint32_t aChoice) noexcept
{
    *Settings::GetDifficulty() = static_cast<int32_t>(aChoice);
}

void ApplyDifficulty(uint32_t aChoice) noexcept
{
    // Our helper writes both fields directly, bypassing the native setter hook.
    if (auto* player = PlayerCharacter::Get())
        player->SetDifficulty(static_cast<int32_t>(aChoice));
    else
        SetDifficultyPreference(aChoice);
}

bool CopyDifficultySetting(const Setting& aSetting, Setting& aCopy, uint32_t aChoice) noexcept
{
    // 381472 addresses the integer inside the registered setting. 75940 reads its low 32 bits.
    if (static_cast<const void*>(&aSetting.data) != Settings::GetDifficulty())
        return false;
    aCopy = aSetting;
    aCopy.data = aChoice;
    return true;
}
} // namespace Coop::Native
