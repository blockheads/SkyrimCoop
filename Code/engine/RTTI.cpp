#include "RTTI.h"
#include <VersionDb.h>

namespace internal
{
template <class T> RttiLocator<T>::RttiLocator(uint32_t aId)
{
    m_pRtti = std::make_unique<VersionDbPtr<void*>>(aId);
}

template <class T> const void* RttiLocator<T>::Get()
{
    return *m_pRtti;
}
} // namespace internal

template struct internal::RttiLocator<TESForm>;
template struct internal::RttiLocator<SpellItem>;
template struct internal::RttiLocator<AlchemyItem>;
template struct internal::RttiLocator<MagicItem>;
template struct internal::RttiLocator<TESBoundObject>;
template struct internal::RttiLocator<EffectSetting>;
template struct internal::RttiLocator<BGSPerk>;
template struct internal::RttiLocator<EnchantmentItem>;
template struct internal::RttiLocator<IngredientItem>;
template struct internal::RttiLocator<TESGlobal>;
template struct internal::RttiLocator<BSExtraData>;
template struct internal::RttiLocator<ExtraCount>;
template struct internal::RttiLocator<ExtraHealth>;
template struct internal::RttiLocator<ExtraCharge>;
template struct internal::RttiLocator<ExtraPoison>;
template struct internal::RttiLocator<ExtraFactionChanges>;
template struct internal::RttiLocator<ExtraEnchantment>;
template struct internal::RttiLocator<TESWorldSpace>;
template struct internal::RttiLocator<TESObjectCELL>;
template struct internal::RttiLocator<TESObjectREFR>;
template struct internal::RttiLocator<TESAmmo>;
template struct internal::RttiLocator<TESPackage>;
template struct internal::RttiLocator<TESTopicInfo>;
template struct internal::RttiLocator<TESTopic>;
template struct internal::RttiLocator<TESFaction>;
template struct internal::RttiLocator<TESActorBase>;
template struct internal::RttiLocator<BGSScene>;
template struct internal::RttiLocator<TESQuest>;
template struct internal::RttiLocator<BGSKeyword>;
template struct internal::RttiLocator<ExtraSoul>;
template struct internal::RttiLocator<NiAVObject>;
template struct internal::RttiLocator<NiNode>;
template struct internal::RttiLocator<Actor>;
template struct internal::RttiLocator<TESObjectWEAP>;
template struct internal::RttiLocator<TESObjectACTI>;
template struct internal::RttiLocator<TESNPC>;
template struct internal::RttiLocator<TESIdleForm>;
template struct internal::RttiLocator<TESObjectARMO>;
template struct internal::RttiLocator<TESLevItem>;
template struct internal::RttiLocator<TESRegion>;
template struct internal::RttiLocator<bhkWorldObject>;
template struct internal::RttiLocator<bhkRigidBody>;
template struct internal::RttiLocator<BSGeometry>;
template struct internal::RttiLocator<BGSLocation>;
template struct internal::RttiLocator<TESWeather>;
template struct internal::RttiLocator<MagicCaster>;
template struct internal::RttiLocator<BGSAction>;
template struct internal::RttiLocator<NiBillboardNode>;
template struct internal::RttiLocator<BSTempEffect>;
template struct internal::RttiLocator<ValueModifierEffect>;
template struct internal::RttiLocator<ActiveEffect>;
template struct internal::RttiLocator<ActorMagicCaster>;
template struct internal::RttiLocator<ModelReferenceEffect>;
template struct internal::RttiLocator<ReferenceEffect>;
template struct internal::RttiLocator<ShaderReferenceEffect>;
template struct internal::RttiLocator<Projectile>;
template struct internal::RttiLocator<PlayerCharacter>;
template struct internal::RttiLocator<bhkRigidBodyT>;
template struct internal::RttiLocator<BSShaderProperty>;
template struct internal::RttiLocator<BSLightingShaderProperty>;

namespace
{
internal::RttiLocator<TESForm> registerRtti_TESForm(392216);
internal::RttiLocator<SpellItem> registerRtti_SpellItem(392217);
internal::RttiLocator<AlchemyItem> registerRtti_AlchemyItem(392218);
internal::RttiLocator<MagicItem> registerRtti_MagicItem(392219);
internal::RttiLocator<TESBoundObject> registerRtti_TESBoundObject(392220);
internal::RttiLocator<EffectSetting> registerRtti_EffectSetting(392251);
internal::RttiLocator<BGSPerk> registerRtti_BGSPerk(392257);
internal::RttiLocator<EnchantmentItem> registerRtti_EnchantmentItem(392265);
internal::RttiLocator<IngredientItem> registerRtti_IngredientItem(392268);
internal::RttiLocator<TESGlobal> registerRtti_TESGlobal(392299);
internal::RttiLocator<BSExtraData> registerRtti_BSExtraData(392300);
internal::RttiLocator<ExtraCount> registerRtti_ExtraCount(392312);
internal::RttiLocator<ExtraHealth> registerRtti_ExtraHealth(392317);
internal::RttiLocator<ExtraCharge> registerRtti_ExtraCharge(392319);
internal::RttiLocator<ExtraPoison> registerRtti_ExtraPoison(392332);
internal::RttiLocator<ExtraFactionChanges> registerRtti_ExtraFactionChanges(392347);
internal::RttiLocator<ExtraEnchantment> registerRtti_ExtraEnchantment(392362);
internal::RttiLocator<TESWorldSpace> registerRtti_TESWorldSpace(392429);
internal::RttiLocator<TESObjectCELL> registerRtti_TESObjectCELL(392430);
internal::RttiLocator<TESObjectREFR> registerRtti_TESObjectREFR(392437);
internal::RttiLocator<TESAmmo> registerRtti_TESAmmo(392439);
internal::RttiLocator<TESPackage> registerRtti_TESPackage(392440);
internal::RttiLocator<TESTopicInfo> registerRtti_TESTopicInfo(392441);
internal::RttiLocator<TESTopic> registerRtti_TESTopic(392442);
internal::RttiLocator<TESFaction> registerRtti_TESFaction(392444);
internal::RttiLocator<TESActorBase> registerRtti_TESActorBase(392446);
internal::RttiLocator<BGSScene> registerRtti_BGSScene(392447);
internal::RttiLocator<TESQuest> registerRtti_TESQuest(392448);
internal::RttiLocator<BGSKeyword> registerRtti_BGSKeyword(392449);
internal::RttiLocator<ExtraSoul> registerRtti_ExtraSoul(392476);
internal::RttiLocator<NiAVObject> registerRtti_NiAVObject(392520);
internal::RttiLocator<NiNode> registerRtti_NiNode(392532);
internal::RttiLocator<Actor> registerRtti_Actor(392538);
internal::RttiLocator<TESObjectWEAP> registerRtti_TESObjectWEAP(392539);
internal::RttiLocator<TESObjectACTI> registerRtti_TESObjectACTI(392541);
internal::RttiLocator<TESNPC> registerRtti_TESNPC(392546);
internal::RttiLocator<TESIdleForm> registerRtti_TESIdleForm(392571);
internal::RttiLocator<TESObjectARMO> registerRtti_TESObjectARMO(392577);
internal::RttiLocator<TESLevItem> registerRtti_TESLevItem(392593);
internal::RttiLocator<TESRegion> registerRtti_TESRegion(392718);
internal::RttiLocator<bhkWorldObject> registerRtti_bhkWorldObject(392752);
internal::RttiLocator<bhkRigidBody> registerRtti_bhkRigidBody(392755);
internal::RttiLocator<BSGeometry> registerRtti_BSGeometry(392797);
internal::RttiLocator<BGSLocation> registerRtti_BGSLocation(392856);
internal::RttiLocator<TESWeather> registerRtti_TESWeather(392883);
internal::RttiLocator<MagicCaster> registerRtti_MagicCaster(393096);
internal::RttiLocator<BGSAction> registerRtti_BGSAction(393130);
internal::RttiLocator<NiBillboardNode> registerRtti_NiBillboardNode(393325);
internal::RttiLocator<BSTempEffect> registerRtti_BSTempEffect(393851);
internal::RttiLocator<ValueModifierEffect> registerRtti_ValueModifierEffect(394302);
internal::RttiLocator<ActiveEffect> registerRtti_ActiveEffect(394303);
internal::RttiLocator<ActorMagicCaster> registerRtti_ActorMagicCaster(394312);
internal::RttiLocator<ModelReferenceEffect> registerRtti_ModelReferenceEffect(394371);
internal::RttiLocator<ReferenceEffect> registerRtti_ReferenceEffect(394372);
internal::RttiLocator<ShaderReferenceEffect> registerRtti_ShaderReferenceEffect(394391);
internal::RttiLocator<Projectile> registerRtti_Projectile(394480);
internal::RttiLocator<PlayerCharacter> registerRtti_PlayerCharacter(394747);
internal::RttiLocator<bhkRigidBodyT> registerRtti_bhkRigidBodyT(398641);
internal::RttiLocator<BSShaderProperty> registerRtti_BSShaderProperty(399917);
internal::RttiLocator<BSLightingShaderProperty> registerRtti_BSLightingShaderProperty(400050);
} // namespace
