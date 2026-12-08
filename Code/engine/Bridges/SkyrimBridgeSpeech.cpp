// SkyrimBridge: voice lines and subtitles (IActorSpeech).
#include "SkyrimBridgeInternal.h"
#include <DialogueCalls.h>

void SkyrimBridge::ActorSpeakSound(const CopyActor& acCopy, const std::string& acFilename) noexcept
{
    Breadcrumbs::Record("ActorSpeakSound", acCopy.FormId());
    Actor* pActor = GetActor(acCopy.FormId());
    if (pActor)
        DialogueCalls::SpeakSound(*pActor, acFilename.c_str());
}

void SkyrimBridge::ActorStopCurrentDialogue(const CopyActor& acCopy) noexcept
{
    Breadcrumbs::Record("ActorStopCurrentDialogue", acCopy.FormId());
    Actor* pActor = GetActor(acCopy.FormId());
    if (pActor)
        pActor->StopCurrentDialogue(true);
}

void SkyrimBridge::ActorShowSubtitle(const CopyActor& acCopy, const std::string& acText, uint32_t aTopicInfoFormId, bool aForce) noexcept
{
    Breadcrumbs::Record("ActorShowSubtitle", acCopy.FormId());
    Actor* pActor = GetActor(acCopy.FormId());
    if (pActor)
        DialogueCalls::ShowSubtitle(*SubtitleManager::Get(), pActor, acText.c_str(), Cast<TESTopicInfo>(TESForm::GetById(aTopicInfoFormId)), aForce);
}
