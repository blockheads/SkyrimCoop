#include <ExtraData/ExtraMagicCaster.h>
#include <Forms/BGSProjectile.h>
#include <Forms/MagicItem.h>
#include <Forms/TESAmmo.h>
#include <Forms/TESObjectWEAP.h>
#include <Forms/TESWorldSpace.h>
#include <RTTI.h>
#include <ScopedSet.h>
#include <TES.h>
#include <adapters/Actors/Reference.h>
#if COOP_TEST_HARNESS
#include <adapters/Diagnostics/Outcomes.h>
#endif
#include <adapters/Magic/ScriptCast.h>
#include <adapters/Magic/Spells.h>
#include <cmath>

namespace Coop::Native
{
namespace
{
thread_local Projectile::LaunchData* s_replay{};
uint32_t Id(const TESForm* apForm)
{
    return apForm && apForm->formID < 0xff000000 ? apForm->formID : 0;
}
uint32_t Blame(const Projectile::LaunchData& d)
{
    if (!d.pShooter || !d.pSpell || d.pFromWeapon || d.pFromAmmo)
        return 0;
    // GetMagicCaster would allocate an extra if absent. Read only the active one.
    const auto& list = d.pShooter->extraData;
    const BSReadLockGuard guard(list.lock);
    const auto* extra = static_cast<const ExtraMagicCaster*>(list.GetByTypeUnlocked(ExtraDataType::MagicCaster));
    return extra && extra->source == d.pShooter && extra->caster.pCurrentSpell == d.pSpell ? extra->blame : 0;
}
TESObjectCELL* Cell(const SpellFlight& aShot)
{
    auto* world = TES::Get();
    if (!world)
        return nullptr;
    for (auto* cell : world->AttachedCells())
    {
        if (!cell || !cell->IsValid() || Id(cell->worldspace) != aShot.world)
            continue;
        if (aShot.cell && Id(cell) == aShot.cell)
            return cell;
        int32_t x{}, y{};
        if (!aShot.cell && aShot.world && cell->GetGrid(x, y) &&
            std::floor(aShot.origin[0] / 4096.f) == static_cast<float>(x) &&
            std::floor(aShot.origin[1] / 4096.f) == static_cast<float>(y))
            return cell;
    }
    return nullptr;
}
// GetSmartPointer pins even a projectile being retired. A deferred launch may have no pointer yet.
bool Power(const BSPointerHandle<Projectile>* apResult, float& aPower, bool aReplay)
{
    if (!apResult || !apResult->handle.iBits)
        return false;
    ENGINE_FUNCTION(resolve, 17201);
    TESObjectREFR* ref{};
    auto handle = apResult->handle.iBits;
    resolve(handle, ref);
    if (!ref)
        return false;
    auto* shot = ::Cast<Projectile>(ref);
    if (shot)
    {
        if (aReplay)
            shot->fPower = aPower;
        else
            aPower = shot->fPower;
    }
    ref->handleRefObject.DecRefHandle();
    return shot != nullptr;
}
} // namespace
BSPointerHandle<Projectile>* Spells::Fire(BSPointerHandle<Projectile>* apResult, Projectile::LaunchData& d,
                                          bool aCanSuppress, Engine::SignatureOf<44108>* apReal) const
{
    if (s_replay == &d)
        return apReal(apResult, d);
    const auto view = Read();
    if (!view || !m_canAct())
        return apReal(apResult, d);
    const auto* shooter = ::Cast<Actor>(d.pShooter);
    const auto blame = shooter ? 0 : Blame(d);
    std::optional<Reference> cause;
    if (blame)
        cause.emplace(blame);
    const auto* actor = cause ? cause->Get() : shooter;
    const bool remote = !shooter && actor;
    const bool scripted = view->guest && !actor && !d.pFromWeapon && !d.pFromAmmo &&
                          ScriptCast::Matches(d.pShooter, d.pSpell);
    const auto step = MagicCallbacks::Shot(Side(*view, actor), Channel(d.pSpell), view->guest, remote, scripted);
    if (step == ShotStep::Suppress && aCanSuppress && apResult)
    {
        apResult->handle.iBits = 0;
        return apResult;
    }
    const auto* body = view->actors->Find(actor);
    if ((step != ShotStep::Send && step != ShotStep::Visual) || (actor && !body) || !d.pParentCell)
        return apReal(apResult, d);
    SpellFlight shot{};
    if (step == ShotStep::Visual)
        shot.scripted = true;
    else if (body)
        shot.shooter = body->life;
    else
        shot.object = Id(d.pShooter);
    shot.remote = remote;
    shot.projectile = Id(d.pProjectileBase);
    shot.cell = Id(d.pParentCell);
    shot.world = Id(d.pParentCell->worldspace);
    shot.weapon = Id(d.pFromWeapon);
    shot.ammo = Id(d.pFromAmmo);
    shot.spell = Id(d.pSpell);
    shot.origin = {d.Origin.x, d.Origin.y, d.Origin.z};
    shot.angles = {d.fXAngle, d.fYAngle, d.fZAngle};
    shot.hand = static_cast<uint8_t>(d.eCastingSource);
    shot.area = d.iArea;
    shot.power = d.fPower;
    shot.scale = d.fScale;
    shot.alwaysHit = d.bAlwaysHit;
    shot.noDamageOutsideCombat = d.bNoDamageOutsideCombat;
    shot.autoAim = d.bAutoAim;
    shot.cone = d.bForceConeOfFire;
    shot.flag1 = d.bUnkBool1;
    shot.flag2 = d.bUnkBool2;
    auto* result = apReal(apResult, d);
    if (Power(result, shot.power, false))
    {
#if COOP_TEST_HARNESS
        if (const auto* observe = g_outcomeObserver.load())
            observe->projectile(shot.projectile, false);
#endif
        if (m_canAct())
            view->input->Post(shot);
    }
    return result;
}
SpellResult Spells::Launch(const SpellFlight& s)
{
    const auto view = Read();
    if (!view || !m_canAct())
        return SpellResult::Refused;
    Projectile::LaunchData d{};
    d.pProjectileBase = TESForm::GetById(s.projectile);
    if (!d.pProjectileBase || d.pProjectileBase->formType != FormType::Projectile)
        return SpellResult::Refused;
    d.pParentCell = Cell(s);
    if (!d.pParentCell)
        return SpellResult::Missing;
    const auto shooter = view->actors->Resolve(s.shooter);
    d.pShooter = shooter.Get();
    if (s.shooter != ActorLife{} && !d.pShooter)
        return SpellResult::Missing;
    if (s.object)
    {
        d.pShooter = ::Cast<TESObjectREFR>(TESForm::GetById(s.object));
        if (!d.pShooter || d.pShooter->IsDeleted() || d.pShooter->formType == Actor::Type)
            return SpellResult::Refused;
    }
    if (s.weapon)
        d.pFromWeapon = ::Cast<TESObjectWEAP>(TESForm::GetById(s.weapon));
    if (s.ammo)
        d.pFromAmmo = ::Cast<TESAmmo>(TESForm::GetById(s.ammo));
    if (s.spell)
        d.pSpell = ::Cast<MagicItem>(TESForm::GetById(s.spell));
    const auto* base = static_cast<const BGSProjectile*>(d.pProjectileBase);
    if ((s.weapon && !d.pFromWeapon) || (s.ammo && !d.pFromAmmo) || (s.spell && !d.pSpell) ||
        !MagicCallbacks::CanLaunch(s, Channel(d.pSpell), base->explosionType != nullptr))
        return SpellResult::Refused;
    d.Origin.x = s.origin[0];
    d.Origin.y = s.origin[1];
    d.Origin.z = s.origin[2];
    d.fXAngle = s.angles[0];
    d.fYAngle = s.angles[1];
    d.fZAngle = s.angles[2];
    d.eCastingSource = static_cast<MagicSystem::CastingSource>(s.hand);
    d.iArea = s.area;
    d.fPower = s.power;
    d.fScale = s.scale;
    d.bAlwaysHit = s.alwaysHit;
    d.bNoDamageOutsideCombat = s.noDamageOutsideCombat;
    d.bAutoAim = s.autoAim;
    d.bForceConeOfFire = s.cone;
    d.bUseOrigin = true;
    d.bUnkBool1 = s.flag1;
    d.bUnkBool2 = s.flag2;
    BSPointerHandle<Projectile> result{};
    const ScopedSet scope(s_replay, &d);
    ENGINE_FUNCTION(launch, 44108);
    if (!Power(launch(&result, d), d.fPower, true))
        return SpellResult::Refused;
#if COOP_TEST_HARNESS
    if (const auto* observe = g_outcomeObserver.load())
        observe->projectile(s.projectile, true);
#endif
    return SpellResult::Applied;
}
} // namespace Coop::Native
