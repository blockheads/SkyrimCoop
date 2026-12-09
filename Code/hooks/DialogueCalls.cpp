#include <DialogueCalls.h>

#include <Misc/MenuTopicManager.h>
#include <dialogue/DialogueMenuPolicy.h>
#include <Functions/Misc.h>

bool DialogueCalls::HasOptions(MenuTopicManager& aManager) noexcept
{
    ENGINE_FUNCTION(s_firstOption, 35267);
    const MenuTopicManager::ListLock lock(aManager.criticalSection);
    // 35267 moves selectedResponseNode, where the next build takes choices from: asked here, it moves nothing.
    return DialogueMenuPolicy::AskKeepingPicked(aManager.selectedResponseNode, [&aManager] { return s_firstOption.Get()(&aManager, false); });
}
