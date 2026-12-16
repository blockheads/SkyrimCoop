#include <Forms/TESObjectCELL.h>
#include <PlayerCharacter.h>
#include <adapters/World/Loaded.h>

namespace Coop::Native
{
bool InWorld()
{
    auto* player = PlayerCharacter::Get();
    return player && player->parentCell && player->parentCell->formID && player->GetNiNode();
}
} // namespace Coop::Native
