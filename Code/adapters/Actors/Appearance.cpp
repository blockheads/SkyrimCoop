#include <Forms/BGSHeadPart.h>
#include <Forms/TESNPC.h>
#include <Forms/TESRace.h>
#include <IFormFactory.h>
#include <Memory.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <adapters/Actors/Appearance.h>
#include <algorithm>

namespace Coop::Native
{
namespace
{
constexpr uint32_t kPlayerBase = 7;

TESForm* Form(uint32_t aId, FormType aType)
{
    auto* form = aId ? TESForm::GetById(aId) : nullptr;
    return form && !form->IsTemporary() && form->formType == aType ? form : nullptr;
}

// HeadData has forward declarations for the two form types.
uint32_t FormId(const void* apForm)
{
    const auto* form = static_cast<const TESForm*>(apForm);
    return form && !form->IsTemporary() ? form->formID : 0;
}
} // namespace

Appearance ReadLooks(const TESNPC& aBase)
{
    Appearance result;
    // The temporary NPC built here represents the player's base on the wire.
    result.base = kPlayerBase;
    result.race = FormId(aBase.raceForm.race);
    result.female = (aBase.actorData.flags & TESActorBaseData::IS_FEMALE) != 0;
    result.weight = aBase.weight;
    if (const char* name = aBase.fullName.value.AsAscii())
        result.name = name;
    auto& face = result.face;
    face.skin = {aBase.color.red, aBase.color.green, aBase.color.blue};
    if (const auto* data = aBase.headData)
    {
        face.hairColor = FormId(data->hairColor);
        face.texture = FormId(data->headTexture);
    }
    if (const auto* morphs = aBase.faceMorphs)
    {
        std::ranges::copy(morphs->option, face.sliders.begin());
        std::ranges::copy(morphs->presets, face.presets.begin());
    }
    for (uint8_t i = 0; i < aBase.headpartsCount; ++i)
        if (const auto id = FormId(aBase.headparts[i]))
            face.parts.push_back(id);
    return result;
}

std::vector<Tints::Entry> ReadTints(const PlayerCharacter& aPlayer)
{
    std::vector<Tints::Entry> layers;
    const auto& masks = aPlayer.GetTints();
    for (uint32_t i = 0; i < masks.length; ++i)
    {
        const auto* mask = masks.data[i];
        if (!mask)
            continue;
        const char* name = mask->texture ? mask->texture->name.AsAscii() : nullptr;
        layers.push_back({name ? name : "", mask->alpha, mask->color, mask->type});
    }
    return layers;
}

namespace
{
bool InitializeBase(TESNPC& aNpc, const Appearance& aLooks)
{
    const auto& face = aLooks.face;
    auto* race = Form(aLooks.race, FormType::Race);
    auto* hair = Form(face.hairColor, FormType::Color);
    auto* texture = Form(face.texture, FormType::TextureSet);
    if (aLooks.base != kPlayerBase || !race || (face.hairColor && !hair) || (face.texture && !texture) ||
        face.parts.size() > 64)
        return false;

    std::vector<BGSHeadPart*> parts;
    for (const auto id : face.parts)
    {
        auto* part = Form(id, FormType::HeadPart);
        if (!part)
            return false;
        parts.push_back(static_cast<BGSHeadPart*>(part));
    }

    aNpc.fullName.value.Set(aLooks.name.c_str());
    aNpc.actorData.flags &= ~TESActorBaseData::IS_FEMALE;
    if (aLooks.female)
        aNpc.actorData.flags |= TESActorBaseData::IS_FEMALE;
    aNpc.raceForm.race = static_cast<TESRace*>(race);
    aNpc.overlayRace = nullptr;
    aNpc.weight = aLooks.weight;
    aNpc.color = {face.skin[0], face.skin[1], face.skin[2]};
    if (!aNpc.headData)
        aNpc.headData = Memory::New<TESNPC::HeadData>();
    aNpc.headData->hairColor = reinterpret_cast<BGSColorForm*>(hair);
    aNpc.headData->headTexture = reinterpret_cast<BGSTextureSet*>(texture);
    if (!aNpc.faceMorphs || aNpc.faceMorphs == TESNPC::SharedFaceMorphs())
        aNpc.faceMorphs = Memory::New<TESNPC::FaceMorphs>();
    std::ranges::copy(face.sliders, aNpc.faceMorphs->option);
    std::ranges::copy(face.presets, aNpc.faceMorphs->presets);
    if (!parts.empty())
    {
        auto** head = static_cast<BGSHeadPart**>(Memory::Allocate(sizeof(BGSHeadPart*) * parts.size()));
        if (!head)
            return false;
        std::ranges::copy(parts, head);
        aNpc.headparts = head;
        aNpc.headpartsCount = static_cast<uint8_t>(parts.size());
    }
    return true;
}

} // namespace

TESNPC* CreateBase(const Appearance& aLooks)
{
    auto* source = Cast<TESNPC>(PlayerCharacter::Get()->baseForm);
    if (!source)
        return nullptr;
    auto* npc = IFormFactory::Create<TESNPC>();
    if (!npc)
        return nullptr;
    // Same defaults as the original character builder. Never mutate the shared player base.
    npc->attackDataForm.attackDataMap = source->attackDataForm.attackDataMap;
    npc->npcClass = source->npcClass;
    npc->combatStyle = source->combatStyle;
    npc->spellList.Initialize();
    if (npc->IsTemporary() && InitializeBase(*npc, aLooks))
        return npc;
    npc->SetDelete(true);
    return nullptr;
}
} // namespace Coop::Native
