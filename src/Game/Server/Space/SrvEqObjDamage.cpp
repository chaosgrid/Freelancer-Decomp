// CSrvEqObj's damage functions: the damage list, damage and destruction of the hull, groups, equipment,
// cargo, shields and power (munition and explosion hits), and applying a finished damage list
// (fuses, loot drops, controller and behavior events).
//
// The class is declared in SrvGameObject.h.
//
// Retail: Server.dll, Server\Space\EqObj.cpp, class EqObj.

#include "SrvGameObject.h"
#include "Common/Constants.h"
#include "Common/Timing.h"
#include "Server/StarSystem.h"
#include "Server/Controller.h"
#include "Server/PlayerDB.h"
#include "Common/CmnMisc.h"
#include "Common/Equip.h"
#include "Common/ELauncher.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Server/PlayerData.h"
#include "Common/EShield.h"
#include "Common/Solar.h"
#include <list>
#include <vector>

namespace
{
    // The source file name this file's FDUMP lines carry.
    char const* const EQ_OBJ_SOURCE = "E:\\FL\\Scratch\\Source\\Server\\Space\\EqObj.cpp";

    // DamageCause values below this are hits from the world (COLLISION up to ZONE_DAMAGE);
    // the ones above are repairs, decay, fuses and bookkeeping. A burning death fuse holds
    // off the world hits.
    const int WORLD_DAMAGE_CAUSE_END = 0x10;
} // namespace

// The damage list of the hull, every equipment item and every arch group; ships
// and solars share this override.
//
//  1. The value compared (GetRelativeHealth) and the value recorded
//     (GetHitPoints) are different accessors.
//  2. The traverser is the two-argument EquipTraverser(int, bool) overload with
//     (-1, true): every type, destroyed items included. The manager call is the
//     non-const Traverse overload.
// Retail: 0x06ceb210
void CSrvEqObj::GetDamageList(DamageList& out, float statusCeiling) const
{
    // Direct (non-virtual) call to the base body.
    CSrvGameObject::GetDamageList(out, statusCeiling);

    // Ceqobj() yields null for an object that is not a CEqObj, and the original
    // walks its equipment anyway; no early exit here either. The wrappers
    // carrying this override always hold a CEqObj.
    CEqObj* const owner = Ceqobj();

    EquipTraverser walk(-1, true);
    for (;;) {
        CEquip* const equip = owner->GetEquipManager().Traverse(walk);
        if (equip == nullptr)
            break;

        if (equip->IsDestroyed()) {
            out.AddDamageEntry(equip->GetID(), 0.0f,
                                 DamageEntry::SubObjFate::DISAPPEAR);
            continue;
        }

        // Compared unrounded against the float ceiling.
        if (!(equip->GetRelativeHealth() < statusCeiling))
            continue;

        // The id is read before the call.
        out.AddDamageEntry(equip->GetID(), equip->GetHitPoints(),
                             DamageEntry::SubObjFate::NONE);
    }

    // Same pass over the arch groups.
    ArchGrpTraverser groups;
    for (;;) {
        ArchGroup* const group = owner->GetArchGroups().Traverse(groups);
        if (group == nullptr)
            break;

        if (!(group->GetRelativeHealth() < statusCeiling))
            continue;

        out.AddDamageEntry(group->GetID(), group->GetHitPoints(),
                             DamageEntry::SubObjFate::NONE);
    }
}

// Retail: 0x06ce8c50
void CSrvEqObj::InflictHullDamage(float damage, bool canKill, DamageList& out)
{
    if (canKill)
    {
        // < and unordered skip.
        if (damage >= 0.0f)
            DamageHull(damage, out);
        return;
    }
    // Only while the hull stays above 0.
    if (Ceqobj()->GetHitPts() - damage > 0.0f)
        DamageHull(damage, out);
}

// Retail: 0x06ce8cd0
bool CSrvEqObj::DestroyGroupByName(char const* groupName, DamageEntry::SubObjFate fate, DamageList& out)
{
    CacheString name;
    name.Value = StringAlloc(groupName, false);
    ArchGroup* const group = Ceqobj()->GetArchGroups().FindByName(name);
    if (group == nullptr)
        return false;
    DestroyGroup(group, fate, out, true);
    return true;
}

// Retail: 0x06ce8d40
bool CSrvEqObj::InflictGroupDamage(char const* groupName, float damage, bool canKill, DamageList& out)
{
    CacheString name;
    name.Value = StringAlloc(groupName, false);
    ArchGroup* const group = Ceqobj()->GetArchGroups().FindByName(name);
    if (group == nullptr)
        return false;

    if (canKill)
    {
        // < and unordered skip.
        if (damage >= 0.0f)
            DamageGroup(group, damage, out);
        return true;
    }

    // As in the original, the remainder (hit points - damage) is what is passed
    // on, and only while it stays above 0.
    float const remainder = group->GetHitPoints() - damage;
    if (remainder > 0.0f)
        DamageGroup(group, remainder, out);
    return true;
}

// Retail: 0x06ce8e10
bool CSrvEqObj::DestroyEquipByHardpoint(char const* hardpoint, DamageEntry::SubObjFate fate, DamageList& out)
{
    CEqObj* const ce = Ceqobj();                                   // before StringAlloc
    CacheString name;
    name.Value = StringAlloc(hardpoint, false);
    CExternalEquip* const equip = ce->GetEquipManager().FindByHardpoint(name);
    if (equip == nullptr)
        return false;
    DestroyEquip(equip, fate, out);
    return true;
}

// Retail: 0x06ce8e90
bool CSrvEqObj::InflictEquipDamage(char const* hardpoint, float damage, bool canKill, DamageList& out)
{
    CEqObj* const ce = Ceqobj();
    CacheString name;
    name.Value = StringAlloc(hardpoint, false);
    CExternalEquip* const equip = ce->GetEquipManager().FindByHardpoint(name);
    if (equip == nullptr)
        return false;

    if (canKill)
    {
        // No sign test on this path.
        DamageEquip(equip, damage, out);
        return true;
    }

    // As in the original and in InflictGroupDamage, the remainder (hit points - damage) is
    // what is passed on, and only while it stays above 0.
    float const remainder = equip->GetHitPoints() - damage;
    if (remainder > 0.0f)
        DamageEquip(equip, remainder, out);
    return true;
}

// Retail: 0x06ce8f50
bool CSrvEqObj::DumpCargo(char const* hardpoint, DamageList& out)
{
    bool dumped = false;
    EquipTraverser walk(EQUIP_TYPE_CARGO);
    for (;;)
    {
        // ceqobj() re-narrowed every iteration.
        CEquip* const equip = Ceqobj()->GetEquipManager().Traverse(walk);
        if (equip == nullptr)
            break;

        // A stack already held in a pod stays.
        if (static_cast<CECargo*>(equip)->GetContainer() != nullptr)
            continue;

        EquipDesc desc;
        if (!equip->GetEquipDesc(desc))
            continue;

        // Dumping at a solar for a valid inflicting player asks
        // PlayerData::ShouldQueueVisit first; a refusal skips the item.
        unsigned int const inflictor = out.InflictorOwner;
        CSolar* const solar = AsSolar();
        if (solar != nullptr && g_Players.IsValid(inflictor))
        {
            if (!g_Players[inflictor].ShouldQueueVisit(solar->GetID(), solar->GetVisitValue()))
                continue;
        }

        dumped = true;
        if (hardpoint != nullptr)
        {
            CacheString hp;
            hp.Value = StringAlloc(hardpoint, false);
            desc.SetHardpoint(hp);
        }

        std::vector<FLootRecord> loot;
        if (BuildLoot(desc, loot) != 0)
            GetOwnerSystem()->CreateLoot(GetID(), 2, loot.data(), (int)loot.size());

        // The stack itself is destroyed.
        out.AddDamageEntry(equip->GetID(), 0.0f, DamageEntry::SubObjFate::DESTROYED);

        // The visit is recorded, with the owner re-read.
        CSolar* const solarAgain = AsSolar();
        unsigned int const inflictorAgain = out.InflictorOwner;
        if (solarAgain != nullptr && g_Players.IsValid(inflictorAgain))
            g_Players[inflictorAgain].QueueVisit(solarAgain->GetID(), solarAgain->GetVisitValue());
    }
    return dumped;
}

// Retail: 0x06ce91e0
bool CSrvEqObj::DrainShields(DamageList& out)
{
    EquipTraverser walk(EQUIP_TYPE_SHIELD);
    for (;;)
    {
        CEquip* const equip = Ceqobj()->GetEquipManager().Traverse(walk);   // re-narrowed each pass
        if (equip == nullptr)
            break;
        DamageShield(static_cast<CEShield*>(equip), -1.0f, out);
    }
    return true;
}

// Retail: 0x06ce9250
void CSrvEqObj::DamageSubObj(SubObjDamage const& hit, DamageList& damage)
{
    // The base body first, directly.
    CSrvGameObject::DamageSubObj(hit, damage);

    if (hit.SubObjID == SUBOBJ_ID_ROOT)
        return;

    if (SubObjectID::IsArchGroupID(hit.SubObjID))
    {
        ArchGroup* const group = Ceqobj()->GetArchGroups().FindByID(hit.SubObjID);
        if (group != nullptr)
            DamageGroup(group, hit.Damage, damage);
        return;
    }

    if (!SubObjectID::IsEquipID(hit.SubObjID))
        return;

    CEquip* const equip = Ceqobj()->GetEquipManager().FindByID(hit.SubObjID);
    if (equip == nullptr)
        return;
    if (equip->GetType() == EQUIP_TYPE_SHIELD)
        DamageShield(static_cast<CEShield*>(equip), hit.Damage, damage);
    else
        DamageEquip(equip, hit.Damage, damage);
}

// Retail: 0x06ce9350
void CSrvEqObj::MunitionHit(MunitionImpact const& hit, DamageList& damage)
{
    // ceqobj() once, used for both lookups.
    CEqObj* const ce = Ceqobj();

    // Behavior event 1 with the caller's own record (the const_cast only fits
    // BehaviorManagerEvent::Data).
    IBehaviorManager* const behavior = ce->GetBehaviorInterface();
    if (behavior != nullptr)
    {
        BehaviorManagerEvent event;
        event.EventType = BehaviorManagerEvent::EVENT_MUNITION_HIT;
        event.Data = const_cast<MunitionImpact*>(&hit);
        behavior->OnEvent(&event);
    }

    Archetype::CMunitionArchetype const* const munition = hit.Munition;

    if (hit.SubObjID == SUBOBJ_ID_ROOT || hit.SubObjID == SUBOBJ_ID_NONE)
    {
        DamageHull(munition->HullDamage, damage);
    }
    else if (SubObjectID::IsArchGroupID(hit.SubObjID))
    {
        ArchGroup* const group = ce->GetArchGroups().FindByID(hit.SubObjID);
        if (group == nullptr)
            return;
        DamageGroup(group, munition->HullDamage, damage);
    }
    else if (SubObjectID::IsEquipID(hit.SubObjID))
    {
        CEquip* const equip = ce->GetEquipManager().FindByID(hit.SubObjID);
        if (equip == nullptr)
            return;
        if (equip->GetType() == EQUIP_TYPE_SHIELD)
        {
            // The shield takes the whole hit; no energy pass.
            MunitionHitShield(static_cast<CEShield*>(equip), munition, damage);
            return;
        }
        DamageEquip(equip, munition->HullDamage, damage);
    }
    else
    {
        return;
    }

    DamagePower(munition->EnergyDamage, damage);
}

// Retail: 0x06ce94b0
void CSrvEqObj::MunitionHitShield(CEShield* shield, Archetype::CMunitionArchetype const* munition, DamageList& out)
{
    // Hull * factor + Energy is rounded to float once; the unrounded weapon
    // modifier times the total is rounded once more.
    float const total = (float)((double)munition->HullDamage * ShieldEquipConsts::g_HullDamageFactor
                                + munition->EnergyDamage);
    DamageShield(shield, (float)(shield->GetWeaponModifier(munition->WeaponType) * total), out);
}

// Retail: 0x06ce9500
void CSrvEqObj::ExplosionHit(ExplosionDamageEvent const& blast, DamageList& damage)
{
    // The shield pass first; a functioning shield absorbs the whole blast.
    if (ExplosionHitShield(blast, damage))
        return;
    ExplosionHitHull(blast, damage);
    ExplosionHitSubobjs(blast, damage);
    ExplosionHitPower(blast, damage);
}

// Helpers local to this file.
namespace
{
    // The distance bands the four explosion passes share:
    // R^2 = (float)(Radius * Radius), Inner = R^2 * 1/9, Middle = R^2 * 4/9. D
    // (squared centre distance less the target's squared radius) is floored at
    // 0, then D < Inner -> 3, D < Middle -> 2, D < R^2 -> 1, else 0 (out of
    // reach). D stays on the x87 stack and is never stored, so it is a double
    // here; each damage amount is likewise rounded to float once.
    int EqObj_ExplosionBand(double distance, float radiusSq, float middle, float inner)
    {
        if (!(distance > 0.0))
            distance = 0.0;
        if (distance < inner)
            return 3;
        if (distance < middle)
            return 2;
        if (distance < radiusSq)
            return 1;
        return 0;
    }
} // namespace

// Retail: 0x06ce9550
void CSrvEqObj::ExplosionHitHull(ExplosionDamageEvent const& blast, DamageList& out)
{
    CEqObj* const ce = Ceqobj();

    float const radiusSq = blast.ExplosionArch->Radius * blast.ExplosionArch->Radius;
    float const middle = radiusSq * (4.0f / 9.0f);
    float const inner = radiusSq * (1.0f / 9.0f);

    float radius = 0.0f;
    Vector center;
    ce->GetExplosionDmgBoundingSphere(radius, center);

    // Summation order ((dz^2 + dx^2) + dy^2) as in the original.
    double const dx = (double)blast.Position.x - center.x;
    double const dy = (double)blast.Position.y - center.y;
    double const dz = (double)blast.Position.z - center.z;
    double const distance = ((dz * dz + dx * dx) + dy * dy) - (double)radius * radius;

    int const band = EqObj_ExplosionBand(distance, radiusSq, middle, inner);
    if (band == 0)
        return;

    // Times the archetype's ExplosionResistance.
    float const amount = (float)((double)band * (1.0f / 3.0f) *
                                            blast.ExplosionArch->HullDamage);
    DamageHull(ce->GetArchetype()->ExplosionResistance * amount, out);
}

// Retail: 0x06ce9690
void CSrvEqObj::ExplosionHitSubobjs(ExplosionDamageEvent const& blast, DamageList& out)
{
    CEqObj* const ce = Ceqobj();

    float const radiusSq = blast.ExplosionArch->Radius * blast.ExplosionArch->Radius;
    float const middle = radiusSq * (4.0f / 9.0f);
    float const inner = radiusSq * (1.0f / 9.0f);

    // The attached equipment except shields (const traversal; the manager is
    // fixed before the loop).
    EquipTraverser walk(EQUIP_MASK_ATTACHED_NO_SHIELD);
    EquipManager const& equipment = ce->GetEquipManager();
    for (CEquip const* equip = equipment.Traverse(walk); equip != nullptr; equip = equipment.Traverse(walk))
    {
        CAttachedEquip const* const attached = static_cast<CAttachedEquip const*>(equip);
        float radius = 0.0f;
        Vector center;
        attached->GetRadius(radius);
        attached->GetCenterOfMass(center);

        // Summation order differs from the hull pass: ((dz^2 + dy^2) + dx^2).
        double const dx = (double)blast.Position.x - center.x;
        double const dy = (double)blast.Position.y - center.y;
        double const dz = (double)blast.Position.z - center.z;
        double const distance = ((dz * dz + dy * dy) + dx * dx) - (double)radius * radius;

        int const band = EqObj_ExplosionBand(distance, radiusSq, middle, inner);
        if (band == 0)
            continue;
        float const amount = (float)((double)band * (1.0f / 3.0f) *
                                            blast.ExplosionArch->HullDamage);
        DamageEquip(const_cast<CEquip*>(equip),
                     attached->AttachedEquipArch()->ExplosionResistance * amount, out);
    }

    // Every arch group, the same formula.
    ArchGrpTraverser groups;
    ArchGroupManager const& groupManager = ce->GetArchGroups();
    for (ArchGroup const* group = groupManager.Traverse(groups); group != nullptr;
         group = groupManager.Traverse(groups))
    {
        float radius = 0.0f;
        Vector center;
        group->GetRadius(radius);
        group->GetCenterOfMass(center);

        double const dx = (double)blast.Position.x - center.x;
        double const dy = (double)blast.Position.y - center.y;
        double const dz = (double)blast.Position.z - center.z;
        double const distance = ((dz * dz + dy * dy) + dx * dx) - (double)radius * radius;

        int const band = EqObj_ExplosionBand(distance, radiusSq, middle, inner);
        if (band == 0)
            continue;
        float const amount = (float)((double)band * (1.0f / 3.0f) *
                                            blast.ExplosionArch->HullDamage);
        DamageGroup(const_cast<ArchGroup*>(group), group->ExplosionResistance() * amount, out);
    }
}

// Retail: 0x06ce9940
void CSrvEqObj::ExplosionHitPower(ExplosionDamageEvent const& blast, DamageList& out)
{
    CEqObj* const ce = Ceqobj();

    // Out only on a negative m_MaxPower; 0 and unordered go on.
    if (ce->GetMaxPower() < 0.0f)
        return;
    if (blast.ExplosionArch->EnergyDamage == 0.0f)
        return;

    float const radiusSq = blast.ExplosionArch->Radius * blast.ExplosionArch->Radius;
    float const middle = radiusSq * (4.0f / 9.0f);
    float const inner = radiusSq * (1.0f / 9.0f);

    Vector center;
    float const radius = ce->GetPhysicalRadiusR(center);

    double const dx = (double)blast.Position.x - center.x;
    double const dy = (double)blast.Position.y - center.y;
    double const dz = (double)blast.Position.z - center.z;
    double const distance = ((dz * dz + dx * dx) + dy * dy) - (double)radius * radius;

    int const band = EqObj_ExplosionBand(distance, radiusSq, middle, inner);
    if (band == 0)
        return;

    float const resistance = ce->GetArchetype()->ExplosionResistance;
    DamagePower((float)((double)band * (1.0f / 3.0f) *
                                    blast.ExplosionArch->EnergyDamage * resistance), out);
}

// True when any functioning shield was met.
// Retail: 0x06ce9a90
bool CSrvEqObj::ExplosionHitShield(ExplosionDamageEvent const& blast, DamageList& out)
{
    bool shielded = false;
    CEqObj* const ce = Ceqobj();

    float const radiusSq = blast.ExplosionArch->Radius * blast.ExplosionArch->Radius;
    float const middle = radiusSq * (4.0f / 9.0f);
    float const inner = radiusSq * (1.0f / 9.0f);

    EquipTraverser walk(EQUIP_TYPE_SHIELD);
    EquipManager const& equipment = ce->GetEquipManager();
    for (CEquip const* equip = equipment.Traverse(walk); equip != nullptr; equip = equipment.Traverse(walk))
    {
        if (!equip->IsFunctioning())
            continue;
        shielded = true;

        CAttachedEquip const* const attached = static_cast<CAttachedEquip const*>(equip);
        float radius = 0.0f;
        Vector center;
        attached->GetRadius(radius);
        attached->GetCenterOfMass(center);

        double const dx = (double)blast.Position.x - center.x;
        double const dy = (double)blast.Position.y - center.y;
        double const dz = (double)blast.Position.z - center.z;
        double const distance = ((dz * dz + dx * dx) + dy * dy) - (double)radius * radius;

        int const band = EqObj_ExplosionBand(distance, radiusSq, middle, inner);
        if (band == 0)
            continue;

        // Times the shield's ExplosionResistance.
        float const amount = (float)(
            ((double)blast.ExplosionArch->HullDamage * ShieldEquipConsts::g_HullDamageFactor +
             blast.ExplosionArch->EnergyDamage) *
            ((double)band * (1.0f / 3.0f)));
        DamageShield(static_cast<CEShield*>(const_cast<CEquip*>(equip)),
                      attached->AttachedEquipArch()->ExplosionResistance * amount, out);
    }
    return shielded;
}

// Retail: 0x06ce9c50
void CSrvEqObj::DestroyCargo(CEquip* equip, DamageEntry::SubObjFate fate, DamageList& out)
{
    // The stack in the pod.
    CECargo* const cargo = static_cast<CECargoPod*>(equip)->GetCargo();
    if (cargo != nullptr)
    {
        if (fate != DamageEntry::SubObjFate::LOOT && fate != DamageEntry::SubObjFate::FUSE_LOOT)
        {
            if (fate == DamageEntry::SubObjFate::SEPARATED)
            {
                // A separated pod drops its stack as loot.
                DestroyEquip(cargo, DamageEntry::SubObjFate::LOOT, out);
            }
            else
            {
                out.AddDamageEntry(cargo->GetID(), 0.0f, DamageEntry::SubObjFate::DESTROYED);
            }
        }
        else
        {
            // At a solar, a valid inflicting player that already has this visit
            // gets no loot.
            bool refused = false;
            unsigned int const inflictor = out.InflictorOwner;
            CSolar* const solar = AsSolar();
            if (solar != nullptr && g_Players.IsValid(inflictor))
            {
                if (!g_Players[inflictor].ShouldQueueVisit(solar->GetID(), solar->GetVisitValue()))
                    refused = true;
            }

            if (!refused)
            {
                // SubObjFate::LOOT asks the controller (EQUIP_DROP_LOOT) and
                // takes the desc it hands back; SubObjFate::FUSE_LOOT reads it.
                EquipDesc desc;
                if (fate == DamageEntry::SubObjFate::LOOT)
                {
                    EquipDropLootMessage event;
                    event.SystemID = 0;
                    event.InflictorID = 0;
                    event.ObjID = 0;
                    event.Cause = DamageCause::UNKNOWN;
                    event.SystemID = GetOwnerSystem()->GetSystemInfo()->NicknameID;
                    event.InflictorID = out.InflictorID;
                    event.ObjID = GetID();
                    event.Cause = out.Cause;
                    cargo->GetEquipDesc(event.Desc);
                    Server_ControllerDispatch(0, pub::Controller::Message::EQUIP_DROP_LOOT, &event);
                    desc = event.Desc;
                }
                else
                {
                    cargo->GetEquipDesc(desc);
                }

                // Nothing left: the pod is only separated.
                if (desc.Count <= 0 || !(desc.Health > 0.0f))
                {
                    fate = DamageEntry::SubObjFate::SEPARATED;
                }
                else
                {
                    // BuildEquipLoot on the pod.
                    FLootRecord record;
                    record.ID = 0;
                    record.Arch = nullptr;
                    record.HitPts = 0.0f;
                    record.ContentsArch = nullptr;
                    record.ContentsHitPts = 0.0f;
                    record.Count = 0;
                    record.MarkForPlayer = 0;
                    record.NameID = 0;
                    record.CanAITractor = 1;
                    record.Mission = 0;
                    if (BuildEquipLoot(static_cast<CAttachedEquip const*>(equip), record))
                    {
                        // CARGO_POD_JETTISON drops it in mode 1, anything else
                        // in mode 2.
                        record.ContentsHitPts = desc.Health * record.ContentsArch->HitPts;
                        record.Count = desc.Count;
                        int const mode = (out.Cause == DamageCause::CARGO_POD_JETTISON) ? 1 : 2;
                        GetOwnerSystem()->CreateLoot(GetID(), mode, &record, 1);

                        // The visit recorded, owner re-read.
                        CSolar* const solarAgain = AsSolar();
                        unsigned int const inflictorAgain = out.InflictorOwner;
                        if (solarAgain != nullptr && g_Players.IsValid(inflictorAgain))
                            g_Players[inflictorAgain].QueueVisit(solarAgain->GetID(),
                                                                solarAgain->GetVisitValue());
                    }
                }
            }

            // The stack is always gone.
            out.AddDamageEntry(cargo->GetID(), 0.0f, DamageEntry::SubObjFate::DESTROYED);
        }
    }

    // The pod's own entry with the (possibly rewritten) fate.
    out.AddDamageEntry(equip->GetID(), 0.0f, fate);
}

// Retail: 0x06ce9f70
void CSrvEqObj::DestroyEquip(CEquip* equip, DamageEntry::SubObjFate fate, DamageList& out)
{
    if (equip->IsDestroyed())
        return;

    // A cargo pod goes through DestroyCargo.
    if (equip->GetType() == EQUIP_TYPE_CARGO_POD)
    {
        DestroyCargo(equip, fate, out);
        return;
    }

    if (fate == DamageEntry::SubObjFate::LOOT || fate == DamageEntry::SubObjFate::FUSE_LOOT)
    {
        if (!equip->IsLootable() || equip->IsDisabled())
        {
            fate = DamageEntry::SubObjFate::SEPARATED;
        }
        else
        {
            // The solar visit test.
            bool refused = false;
            unsigned int const inflictor = out.InflictorOwner;
            CSolar* const solar = AsSolar();
            if (solar != nullptr && g_Players.IsValid(inflictor))
            {
                if (!g_Players[inflictor].ShouldQueueVisit(solar->GetID(), solar->GetVisitValue()))
                    refused = true;
            }

            if (refused)
            {
                fate = DamageEntry::SubObjFate::SEPARATED;
            }
            else
            {
                // EQUIP_DROP_LOOT for SubObjFate::LOOT.
                EquipDesc desc;
                if (fate == DamageEntry::SubObjFate::LOOT)
                {
                    EquipDropLootMessage event;
                    event.SystemID = 0;
                    event.InflictorID = 0;
                    event.ObjID = 0;
                    event.Cause = DamageCause::UNKNOWN;
                    event.SystemID = GetOwnerSystem()->GetSystemInfo()->NicknameID;
                    event.ObjID = GetID();
                    event.InflictorID = out.InflictorID;
                    event.Cause = out.Cause;
                    equip->GetEquipDesc(event.Desc);
                    Server_ControllerDispatch(0, pub::Controller::Message::EQUIP_DROP_LOOT, &event);
                    desc = event.Desc;
                }
                else
                {
                    equip->GetEquipDesc(desc);
                }

                if (desc.Count <= 0 || !(desc.Health > 0.0f))
                {
                    fate = DamageEntry::SubObjFate::SEPARATED;
                }
                else
                {
                    CAttachedEquip const* const attached = CAttachedEquip::Cast(equip);
                    if (attached != nullptr)
                    {
                        // One record for the attached equip itself.
                        FLootRecord record;
                        record.ID = 0;
                        record.Arch = nullptr;
                        record.HitPts = 0.0f;
                        record.ContentsArch = nullptr;
                        record.ContentsHitPts = 0.0f;
                        record.Count = 0;
                        record.MarkForPlayer = 0;
                        record.NameID = 0;
                        record.CanAITractor = 1;
                        record.Mission = 0;
                        if (BuildEquipLoot(attached, record))
                        {
                            // Both hit-point fields take Health * ContentsArch
                            // hit points.
                            float const hitPts = desc.Health * record.ContentsArch->HitPts;
                            record.ContentsHitPts = hitPts;
                            record.HitPts = hitPts;
                            int const mode = (out.Cause == DamageCause::CARGO_POD_JETTISON) ? 1 : 2;
                            GetOwnerSystem()->CreateLoot(GetID(), mode, &record, 1);
                        }
                    }
                    else
                    {
                        // Internal equipment becomes BuildLoot's records
                        // (mode 2).
                        std::vector<FLootRecord> loot;
                        if (BuildLoot(desc, loot) != 0)
                            GetOwnerSystem()->CreateLoot(GetID(), 2, loot.data(),
                                                     (int)loot.size());
                    }

                    // On both paths, whether or not a record was built, the
                    // visit is recorded.
                    CSolar* const solarAgain = AsSolar();
                    unsigned int const inflictorAgain = out.InflictorOwner;
                    if (solarAgain != nullptr && g_Players.IsValid(inflictorAgain))
                        g_Players[inflictorAgain].QueueVisit(solarAgain->GetID(),
                                                            solarAgain->GetVisitValue());
                }
            }
        }
    }

    out.AddDamageEntry(equip->GetID(), 0.0f, fate);
}

// Retail: 0x06cea3a0
bool CSrvEqObj::DamageHull(float amount, DamageList& damage)
{
    // Only a positive amount is scaled.
    if (amount > 0.0f)
    {
        // A player's current ship takes the player's difficulty scale.
        PlayerData* const player = PlayerOfShip();
        if (player != nullptr)
            amount = player->DifficultyScale * amount;

        // Armour divides by its HitPtsScale.
        CEquip* const armor = Ceqobj()->GetEquipManager().FindFirst(EQUIP_TYPE_ARMOR);
        if (armor != nullptr)
            amount = amount / static_cast<CEArmor*>(armor)->ArmorArch()->HitPtsScale;
    }

    // Direct call to the base body.
    return CSrvGameObject::DamageHull(amount, damage);
}

// Retail: 0x06cea4a0
bool CSrvEqObj::DamageEquip(CEquip* equip, float damage, DamageList& out)
{
    if (damage == 0.0f)
        return false;
    if (equip->IsDestroyed())
        return false;

    // What the list already holds for the equip, else its hit points.
    float current = out.GetHitPtsLeft(equip->GetID());
    if (current < 0.0f)
        current = equip->GetHitPoints();
    float newHitPts = current;

    if (damage > 0.0f)
    {
        // An attached equip of an OWNED object divides by
        // PLAYER_ATTACHED_EQUIP_HIT_PTS_SCALE and, on the owner's current ship,
        // takes the difficulty scale. Unowned objects and internal equipment
        // take the damage as it is.
        double applied = damage;
        if (CAttachedEquip::Cast(equip) != nullptr && Csimple()->GetOwnerPlayer() != 0)
        {
            damage = damage / g_PlayerAttachedEquipHitPtsScale;
            applied = damage;
            PlayerData* const player = PlayerOfShip();
            if (player != nullptr)
                applied = (double)player->DifficultyScale * damage;
        }
        double const left = current - applied;  // stays on the x87 stack
        newHitPts = (left > 0.0) ? (float)left : 0.0f;
    }
    else if (damage < 0.0f)
    {
        // A negative amount empties it.
        newHitPts = 0.0f;
    }

    // A blocked list leaves the equip no lower than (1 - invincible timer) of
    // its max: already below the floor keeps the current value; a new value
    // below it is raised to Max * Floor. The current ratio tests Max for zero,
    // the new one does not.
    if (IsDamageBlocked(out))
    {
        float const floor = 1.0f - GetMaxHPLoss();
        float const maximum = equip->GetMaxHitPoints();
        double const relCurrent = (maximum != 0.0f) ? (double)current / maximum : 0.0;
        if (relCurrent < floor)
        {
            newHitPts = current;
        }
        else if ((double)newHitPts / maximum < floor)
        {
            newHitPts = maximum * floor;
        }
    }

    if (newHitPts == current)
        return false;

    if (newHitPts > 0.0f)
    {
        out.AddDamageEntry(equip->GetID(), newHitPts, DamageEntry::SubObjFate::NONE);
        return false;
    }

    // Destroyed: separated, except a launcher of a weapons-offline object
    // outside single player, which keeps SubObjFate::NONE.
    DamageEntry::SubObjFate deathFate = DamageEntry::SubObjFate::SEPARATED;
    if (!SinglePlayer() && Ceqobj()->GetWeaponsOffline() && CELauncher::Cast(equip) != nullptr)
        deathFate = DamageEntry::SubObjFate::NONE;
    DestroyEquip(equip, deathFate, out);
    return true;
}

// Retail: 0x06cea740
bool CSrvEqObj::DamageShield(CEShield* shield, float damage, DamageList& out)
{
    if (damage == 0.0f)
        return false;
    if (shield->IsDestroyed())
        return false;

    float current = out.GetHitPtsLeft(shield->GetID());
    if (current < 0.0f)
        current = shield->GetHitPoints();
    float newHitPts = current;

    if (damage > 0.0f)
    {
        // Only the difficulty scale here.
        double applied = damage;
        PlayerData* const player = PlayerOfShip();
        if (player != nullptr)
            applied = (double)player->DifficultyScale * damage;
        double const left = current - applied;  // stays on the x87 stack
        newHitPts = (left > 0.0) ? (float)left : 0.0f;
    }
    else if (damage < 0.0f)
    {
        newHitPts = 0.0f;
    }

    // A blocked list: with no invincible timer left (<= 0 or unordered) the
    // shield keeps its current value; otherwise a new relative value below
    // F = 1 - GetMaxHPLoss() is either held at the current value (when that one is below
    // F too) or raised to Max * F (GetMaxHitPoints re-read). Both ratios test
    // Max for zero here.
    if (IsDamageBlocked(out))
    {
        float const maxLoss = GetMaxHPLoss();
        if (!(maxLoss > 0.0f))
        {
            newHitPts = current;
        }
        else
        {
            float const maximum = shield->GetMaxHitPoints();
            double const relNew = (maximum != 0.0f) ? (double)newHitPts / maximum : 0.0;  // kept on the x87 stack
            float const relCurrent = (maximum != 0.0f) ? current / maximum : 0.0f;  // stored as float
            float const floor = 1.0f - maxLoss;
            if (relNew < floor)
            {
                if (relCurrent < floor)
                    newHitPts = current;
                else
                    newHitPts = shield->GetMaxHitPoints() * floor;
            }
        }
    }

    if (newHitPts == current)
        return false;

    out.AddDamageEntry(shield->GetID(), newHitPts, DamageEntry::SubObjFate::NONE);

    // True when the change crosses the shield's m_OfflineThreshold: from
    // above to strictly below, or from at/below (or unordered) to strictly
    // above. The new side is New / Max (0 for a zero Max).
    float const maximum = shield->GetMaxHitPoints();
    float const relNew = (maximum != 0.0f) ? newHitPts / maximum : 0.0f;
    float const threshold = shield->GetOfflineThreshold();
    // The old ratio is compared unrounded, never stored.
    double const relOld = shield->GetRelativeHealth();
    if (relOld > threshold)
        return relNew < threshold;
    return relNew > threshold;
}

// Retail: 0x06cea9f0
void CSrvEqObj::DestroyGroup(ArchGroup* group, DamageEntry::SubObjFate fate, DamageList& out,
                          bool withChildren)
{
    if (group->GetState() == ArchGroup::STATE_KILLED || group->GetState() == ArchGroup::STATE_DESTROYED)
        return;

    // A group with hit points left (or unordered) is destroyed regardless; an
    // empty one only when the fate changes.
    float const hitPts = group->GetHitPoints();
    if (!(hitPts > 0.0f) && !(hitPts != hitPts) && group->GetFate() == fate)
        return;

    // A group that takes its parent with it only marks the list destroyed.
    if (group->DestroysParent())
    {
        out.Destroyed = true;
        return;
    }

    DamageLinkedEquipment(group, out);
    if (withChildren)
        DestroyGroupContents(group, out);

    out.AddDamageEntry(group->GetID(), 0.0f, fate);
}

// Retail: 0x06ceaa80
bool CSrvEqObj::DamageGroup(ArchGroup* group, float damage, DamageList& out)
{
    if (damage == 0.0f)
        return false;
    // Killed or destroyed groups are done.
    if (group->GetState() == ArchGroup::STATE_KILLED || group->GetState() == ArchGroup::STATE_DESTROYED)
        return false;
    // Only a group with hit points above 0 (or unordered) takes damage.
    if (!(group->GetHitPoints() > 0.0f) && !(group->GetHitPoints() != group->GetHitPoints()))
        return false;

    unsigned short const groupID = group->GetID();
    float current = out.GetHitPtsLeft(groupID);
    if (current < 0.0f)
        current = group->GetHitPoints();
    float newHitPts = current;

    if (damage > 0.0f)
    {
        // Armour's HitPtsScale divides first; the quotient stays unrounded.
        double scaled = damage;
        CEquip* const armor = Ceqobj()->GetEquipManager().FindFirst(EQUIP_TYPE_ARMOR);
        if (armor != nullptr)
            scaled = (double)damage / static_cast<CEArmor*>(armor)->ArmorArch()->HitPtsScale;

        // An OWNED object's group then divides by
        // PLAYER_COLLISION_GROUP_HIT_PTS_SCALE (the only rounding to float) and,
        // on the owner's current ship, takes the difficulty scale. An unowned
        // object subtracts the unrounded quotient directly.
        double applied = scaled;
        if (Csimple()->GetOwnerPlayer() != 0)
        {
            float const ownedScaled = (float)(scaled / g_PlayerCollisionGroupHitPtsScale);
            applied = ownedScaled;
            PlayerData* const player = PlayerOfShip();
            if (player != nullptr)
                applied = (double)player->DifficultyScale * ownedScaled;
        }
        double const left = current - applied;  // stays on the x87 stack
        newHitPts = (left > 0.0) ? (float)left : 0.0f;
    }
    else if (damage < 0.0f)
    {
        newHitPts = 0.0f;
    }

    // The invincibility floor, as DamageEquip's but with Max tested for zero
    // in both ratios.
    if (IsDamageBlocked(out))
    {
        float const floor = 1.0f - GetMaxHPLoss();
        // The first zero test sees the unrounded GetMaxHitPoints, the divisions
        // and the second zero test the stored float.
        double const maxExact = group->GetMaxHitPoints();
        float const maximum = (float)maxExact;
        double const relCurrent = (maxExact != 0.0) ? (double)current / maximum : 0.0;
        if (relCurrent < floor)
        {
            newHitPts = current;
        }
        else
        {
            double const relNew = (maximum != 0.0f) ? (double)newHitPts / maximum : 0.0;
            if (relNew < floor)
                newHitPts = maximum * floor;
        }
    }

    bool destroyed = false;
    if (newHitPts != current)
    {
        // A burning death fuse keeps world damage from destroying the group outright.
        bool const fuseHolds = IsDeathFuseBurning() && (int)out.Cause < WORLD_DAMAGE_CAUSE_END;

        // <= 0 AND unordered go to the destroy unless the fuse holds.
        if (!(newHitPts > 0.0f) && !fuseHolds)
        {
            DestroyGroup(group, DamageEntry::SubObjFate::SEPARATED, out, true);
            destroyed = true;
        }
        else
        {
            // > and unordered are not "destroyed" here.
            out.AddDamageEntry(groupID, newHitPts, DamageEntry::SubObjFate::NONE);
            destroyed = (newHitPts <= 0.0f);
        }
    }

    // A root-health-proxy group passes the ORIGINAL damage on to the hull; its
    // result counts as well.
    if (group->IsRootHealthProxy() && DamageHull(damage, out))
        return true;
    return destroyed;
}

// Retail: 0x06ceadc0
void CSrvEqObj::DamageLinkedEquipment(ArchGroup* group, DamageList& out)
{
    unsigned int const linkedType = group->LinkedEquipmentType();
    if (linkedType == 0)
        return;

    if (linkedType == EQUIP_TYPE_SHIELD)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              EQ_OBJ_SOURCE, 0x91b,
              "Implement me!  Linked shield damage!");
        return;
    }

    // Every equip of that type takes LinkedEquipmentDamage * its max hit
    // points (const traversal; the manager is fixed before the loop).
    EquipTraverser walk((int)linkedType);
    EquipManager const& equipment = Ceqobj()->GetEquipManager();
    for (CEquip const* equip = equipment.Traverse(walk); equip != nullptr; equip = equipment.Traverse(walk))
    {
        float const maximum = equip->GetMaxHitPoints();
        DamageEquip(const_cast<CEquip*>(equip), group->LinkedEquipmentDamage() * maximum, out);
    }
}

// Retail: 0x06ceaea0
void CSrvEqObj::DestroyGroupContents(ArchGroup* group, DamageList& out)
{
    CEqObj* const ce = Ceqobj();

    // External equipment mounted under the group's instance, except lights and
    // attached effects, is destroyed (SubObjFate::DESTROYED).
    EquipTraverser walk(EQUIP_MASK_EXTERNAL);
    EquipManager const& equipment = ce->GetEquipManager();
    for (CEquip const* equip = equipment.Traverse(walk); equip != nullptr; equip = equipment.Traverse(walk))
    {
        long const parent = static_cast<CExternalEquip const*>(equip)->GetParentConnector(false);
        if (!group->IsInstInGroup(parent))
            continue;
        if (equip->GetType() == EQUIP_TYPE_LIGHT || equip->GetType() == EQUIP_TYPE_ATTACHED_FX)
            continue;
        DestroyEquip(const_cast<CEquip*>(equip), DamageEntry::SubObjFate::DESTROYED, out);
    }

    // Every OTHER group whose root instance lies in this one is destroyed too
    // (SubObjFate::DESTROYED, without its own contents).
    ArchGrpTraverser groups;
    ArchGroupManager const& groupManager = ce->GetArchGroups();
    for (ArchGroup const* child = groupManager.Traverse(groups); child != nullptr;
         child = groupManager.Traverse(groups))
    {
        if (group->GetID() == child->GetID())
            continue;
        if (!group->IsInstInGroup(child->GetRootIndex()))
            continue;
        DestroyGroup(const_cast<ArchGroup*>(child), DamageEntry::SubObjFate::DESTROYED, out, false);
    }
}

// Retail: 0x06ceafc0
bool CSrvEqObj::DamagePower(float damage, DamageList& out)
{
    if (damage == 0.0f)
        return false;

    // No power plant (m_MaxPower <= 0) takes no energy damage.
    CEqObj* const ce = Ceqobj();
    if (ce->GetMaxPower() <= 0.0f)
        return false;

    float current = out.GetHitPtsLeft(SUBOBJ_ID_POWER);
    if (current < 0.0f)
        current = ce->GetPower();
    float newHitPts = current;

    if (damage > 0.0f)
    {
        double applied = damage;
        PlayerData* const player = PlayerOfShip();
        if (player != nullptr)
            applied = (double)player->DifficultyScale * damage;
        double const left = current - applied;  // stays on the x87 stack
        newHitPts = (left > 0.0) ? (float)left : 0.0f;
    }
    else if (damage < 0.0f)
    {
        newHitPts = 0.0f;
    }

    // The invincibility floor over m_MaxPower, through its reciprocal (no zero
    // test).
    if (IsDamageBlocked(out))
    {
        float const maximum = ce->GetMaxPower();
        float const floor = 1.0f - GetMaxHPLoss();
        double const inverse = 1.0 / maximum;  // never stored
        if (current * inverse < floor)
            newHitPts = current;
        else if (newHitPts * inverse < floor)
            newHitPts = floor * maximum;
    }

    if (newHitPts == current)
        return false;

    out.AddDamageEntry(SUBOBJ_ID_POWER, newHitPts, DamageEntry::SubObjFate::NONE);
    // > and unordered answer false.
    return newHitPts <= 0.0f;
}

// A death fuse that is not spent.
// Retail: 0x06cec8d0
bool CSrvEqObj::IsDeathFuseBurning()
{
    for (std::list<CServerFuse>::iterator it = m_Fuses.begin(); it != m_Fuses.end(); ++it)
    {
        if (it->IsDeathFuse() && !it->IsSpent())
            return true;
    }
    return false;
}

// Retail: 0x06ceb330
void CSrvEqObj::ApplyDamageList(DamageList& damage)
{
    // Re-entry is reported, not refused.
    if (IsInDamageCallback())
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: ID(0x%X) Arch(%s): Tried to apply damage of type %s within another damage callback.",
              EQ_OBJ_SOURCE, 0x9d7,
              GetID(), m_Object->GetArchetype()->Nickname.GetString(),
              DamageList::DmgCauseToString(damage.Cause));
    }

    SetInDamageCallback(true);

    // Time of the last damage, while the hull is still above 0.0.
    if (Ceqobj()->GetRelativeHealth() > 0.0)
        m_LastDamageTime = Timing::Read();

    if (damage.Count != 0)
    {
        for (std::list<DamageEntry>::iterator it = damage.Entries.begin();
             it != damage.Entries.end(); ++it)
        {
            unsigned short const id = it->SubObjID;
            if (id == SUBOBJ_ID_ROOT)
                ApplyRootEntry(damage, *it);
            else if (id == SUBOBJ_ID_POWER)
                ApplyPowerEntry(damage, *it);
            else if (SubObjectID::IsArchGroupID(id))
                ApplyGroupEntry(damage, *it);
            else if (SubObjectID::IsEquipID(id))
                ApplyEquipEntry(damage, *it);
        }

        // Outside single player the dead sub-objects go at once.
        if (!SinglePlayer())
        {
            CEqObj* const ce = Ceqobj();
            ce->DestroySubObjs(damage, false);
            ce->GetEquipManager().CleanUp();
        }

        GetOwnerSystem()->DamageObject(this, &damage);
    }

    // A burning death fuse holds off world damage.
    if (damage.Destroyed &&
        !IsDamageBlocked(damage) &&
        !(IsDeathFuseBurning() && (int)damage.Cause < WORLD_DAMAGE_CAUSE_END) &&
        !IsDestroyed() &&
        !Ceqobj()->GetWeaponsOffline())
    {
        Destroy(DESTROY_FUSE, damage.InflictorID);
    }

    SetInDamageCallback(false);
}

// The light/unlight pass ApplyRootEntry and ApplyGroupEntry share (both
// inline it): damage (hit points dropping from Before to After) lights every
// fuse whose HitPointThreshold lies in [After, Before); healing unlights every
// fuse whose threshold lies in [Before, After). Before is re-read for every
// node (LightFuse / UnlightFuse may change it).
template <typename FReadHitPtsType>
void CSrvEqObj::SweepFuses(std::vector<Archetype::GroupFuse> const& list, FReadHitPtsType readHitPts,
                        float after, unsigned short subObjID, unsigned int inflictorID)
{
    for (std::vector<Archetype::GroupFuse>::const_iterator it = list.begin(); it != list.end(); ++it)
    {
        if (readHitPts() > after)
        {
            if (!(readHitPts() > it->HitPointThreshold))
                continue;
            // Skips "less" and unordered alike.
            if (!(it->HitPointThreshold >= after))
                continue;
            LightFuse(inflictorID, it->Fuse, subObjID, it->StartOffset, -1.0f);
        }
        else
        {
            if (!(it->HitPointThreshold < after))
                continue;
            // Skips "greater" and unordered alike.
            if (!(readHitPts() <= it->HitPointThreshold))
                continue;
            UnlightFuse(it->Fuse, subObjID, it->StartOffset);
        }
    }
}

// Helpers local to this file.
namespace
{
    // The behavior-manager half of the four Apply*Entry functions: the
    // OBJECT_DAMAGED record, re-ordered, as EVENT_DAMAGE_TAKEN. equipType and
    // collisionGroupType are passed in because each caller takes one of them
    // from the event and passes the empty value for the other.
    void EqObj_NotifyBehaviorOfDamage(IBehaviorManager* behavior, ObjectDamagedMessage const& ev,
                                      EquipType equipType,
                                      Archetype::CollisionGroup::GroupType collisionGroupType)
    {
        if (behavior == nullptr)
            return;
        BehaviorDamageEvent record;
        record.SystemID = ev.SystemID;
        record.InflictorID = ev.InflictorID;
        record.ObjID = ev.ObjID;
        record.DamagedEquipType = equipType;
        record.CollisionGroupType = collisionGroupType;
        record.Cause = (int)ev.Cause;
        record.Damage = ev.Damage;
        record.RelativeDamage = ev.RelativeDamage;
        record.RelativeHealth = ev.RelativeHealth;
        BehaviorManagerEvent event;
        event.EventType = BehaviorManagerEvent::EVENT_DAMAGE_TAKEN;
        event.Data = &record;
        behavior->OnEvent(&event);
    }
} // namespace

// Retail: 0x06ceb550
void CSrvEqObj::ApplyRootEntry(DamageList const& damage, DamageEntry const& entry)
{
    CEqObj* const ce = Ceqobj();

    // The controller's OBJECT_DAMAGED event.
    ObjectDamagedMessage ev;
    ev.ObjID = 0;
    ev.SystemID = 0;
    ev.InflictorID = 0;
    ev.DamagedEquipType = EQUIP_TYPE_NONE;
    ev.CollisionGroupType = Archetype::CollisionGroup::GROUP_TYPE_NONE;
    ev.Cause = DamageCause::UNKNOWN;
    ev.Damage = 0.0f;
    ev.RelativeDamage = 0.0f;
    ev.RelativeHealth = 0.0f;
    ev.SystemID = GetOwnerSystem()->GetSystemInfo()->NicknameID;
    ev.InflictorID = damage.InflictorID;
    ev.ObjID = GetID();
    ev.Cause = damage.Cause;
    ev.Damage = ce->GetHitPts() - entry.HitPts;
    // The archetype's HitPts, no zero test.
    ev.RelativeDamage = ev.Damage / ce->GetArchetype()->HitPts;
    ev.RelativeHealth = entry.HitPts / ce->GetArchetype()->HitPts;
    Server_ControllerDispatch(0, pub::Controller::Message::OBJECT_DAMAGED, &ev);

    EqObj_NotifyBehaviorOfDamage(ce->GetBehaviorInterface(), ev, EQUIP_TYPE_NONE,
                                 Archetype::CollisionGroup::GROUP_TYPE_NONE);

    // The archetype's fuses, when the hull's hit points change.
    if (ce->GetHitPts() != entry.HitPts)
    {
        SweepFuses(*Ceqobj()->Eqobjarch()->Fuses,
                    [ce]() { return ce->GetHitPts(); },
                    entry.HitPts, SUBOBJ_ID_ROOT, damage.InflictorID);
    }

    // Direct call to the base version, not a virtual call.
    CSrvGameObject::ApplyRootDamage(entry);
}

// Retail: 0x06ceb7b0
void CSrvEqObj::ApplyEquipEntry(DamageList const& damage, DamageEntry const& entry)
{
    CEqObj* const ce = Ceqobj();

    CEquip* const equip = ce->GetEquipManager().FindByID(entry.SubObjID);
    if (equip == nullptr || equip->IsDestroyed())
        return;

    // A live launcher stamps the time on its CServerEquip, found by a second
    // FindByID and a walk of m_ServerEquips.
    if (equip->GetRelativeHealth() > 0.0 && CELauncher::Cast(equip) != nullptr)
    {
        CEquip* const again = Ceqobj()->GetEquipManager().FindByID(entry.SubObjID);
        for (std::list<CServerEquip*>::iterator it = m_ServerEquips.begin();
             it != m_ServerEquips.end(); ++it)
        {
            if ((*it)->GetEquip() != again)
                continue;
            CSrvLauncher* const launcher = static_cast<CSrvLauncher*>(*it);
            if (launcher != nullptr)
                launcher->LastDamageTime = Timing::Read();
            break;
        }
    }

    // The controller's OBJECT_DAMAGED event.
    ObjectDamagedMessage ev;
    ev.ObjID = 0;
    ev.SystemID = 0;
    ev.InflictorID = 0;
    ev.DamagedEquipType = EQUIP_TYPE_NONE;
    ev.CollisionGroupType = Archetype::CollisionGroup::GROUP_TYPE_NONE;
    ev.Cause = DamageCause::UNKNOWN;
    ev.Damage = 0.0f;
    ev.RelativeDamage = 0.0f;
    ev.RelativeHealth = 0.0f;
    ev.SystemID = GetOwnerSystem()->GetSystemInfo()->NicknameID;
    ev.InflictorID = damage.InflictorID;
    ev.ObjID = GetID();
    ev.Cause = damage.Cause;
    ev.DamagedEquipType = (EquipType)equip->GetType();   // CEquip::Type is unsigned
    ev.Damage = equip->GetHitPoints() - entry.HitPts;
    float const maximum = equip->GetMaxHitPoints();
    // A zero max gives 0 for both ratios.
    if (maximum != 0.0f)
        ev.RelativeDamage = ev.Damage / maximum;
    else
        ev.RelativeDamage = 0.0f;
    if (maximum != 0.0f)
        ev.RelativeHealth = entry.HitPts / maximum;
    else
        ev.RelativeHealth = 0.0f;
    Server_ControllerDispatch(0, pub::Controller::Message::OBJECT_DAMAGED, &ev);

    EqObj_NotifyBehaviorOfDamage(ce->GetBehaviorInterface(), ev, ev.DamagedEquipType,
                                 Archetype::CollisionGroup::GROUP_TYPE_NONE);

    // A shield-battery list boosts the shield instead of setting its hit
    // points.
    if (damage.Cause == DamageCause::SHIELD_BATTERY)
    {
        static_cast<CEShield*>(equip)->ShieldBatteryBoost(entry.HitPts);
        return;
    }

    // A cargo stack with a count above 1 (unsigned) loses one unit when its
    // entry reaches 0, otherwise takes the hit points.
    if (equip->GetType() == EQUIP_TYPE_CARGO && static_cast<CECargo*>(equip)->GetCount() > 1)
    {
        if (entry.HitPts == 0.0f)
        {
            static_cast<CECargo*>(equip)->RemoveFromStack(1);
            return;
        }
        equip->SetHitPoints(entry.HitPts);
        return;
    }

    equip->SetHitPoints(entry.HitPts);
}

// Retail: 0x06ceba40
void CSrvEqObj::ApplyGroupEntry(DamageList const& damage, DamageEntry& entry)
{
    CEqObj* const ce = Ceqobj();

    ArchGroup* const group = ce->GetArchGroups().FindByID(entry.SubObjID);

    // A group that dies empties the dock queue; a persistent fate is reported.
    if (entry.Fate != DamageEntry::SubObjFate::NONE)
    {
        if (Ceqobj() != nullptr)
            m_DockQueue.clear();
        if (entry.Fate == DamageEntry::SubObjFate::LOOT)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
                  EQ_OBJ_SOURCE, 0xaf5,
                  "Persistent CArchGroups not supported.");
        }
    }

    // The group can be gone: a damage list applied from inside this one (an OBJECT_DAMAGED
    // handler that damages the object again) destroys the dead groups and deletes the live
    // groups below them. Its entry is skipped.
    if (group == nullptr)
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Object 0x%08x (archetype %s) no longer has collision group %u "
              "for its damage entry; the entry is skipped\n",
              EQ_OBJ_SOURCE, __LINE__, GetID(), ce->GetArchetype()->Nickname.GetString(),
              (unsigned int)entry.SubObjID);
        return;
    }

    // The controller's OBJECT_DAMAGED event.
    ObjectDamagedMessage ev;
    ev.ObjID = 0;
    ev.SystemID = 0;
    ev.InflictorID = 0;
    ev.DamagedEquipType = EQUIP_TYPE_NONE;
    ev.CollisionGroupType = Archetype::CollisionGroup::GROUP_TYPE_NONE;
    ev.Cause = DamageCause::UNKNOWN;
    ev.Damage = 0.0f;
    ev.RelativeDamage = 0.0f;
    ev.RelativeHealth = 0.0f;
    ev.SystemID = GetOwnerSystem()->GetSystemInfo()->NicknameID;
    ev.InflictorID = damage.InflictorID;
    ev.ObjID = GetID();
    // The getter returns unsigned.
    ev.CollisionGroupType = (Archetype::CollisionGroup::GroupType)group->GetCollisionGroupType();
    ev.Cause = damage.Cause;
    ev.Damage = group->GetHitPoints() - entry.HitPts;
    // GetMaxHitPoints stays unrounded on the x87 stack for both zero tests and
    // both divisions; only the two quotients are rounded to float.
    double const maximum = group->GetMaxHitPoints();
    if (maximum != 0.0)
        ev.RelativeDamage = (float)(ev.Damage / maximum);
    else
        ev.RelativeDamage = 0.0f;
    if (maximum != 0.0)
        ev.RelativeHealth = (float)(entry.HitPts / maximum);
    else
        ev.RelativeHealth = 0.0f;
    Server_ControllerDispatch(0, pub::Controller::Message::OBJECT_DAMAGED, &ev);

    EqObj_NotifyBehaviorOfDamage(ce->GetBehaviorInterface(), ev, EQUIP_TYPE_NONE, ev.CollisionGroupType);

    // The group's fuses when its hit points change.
    if (group->GetHitPoints() != entry.HitPts)
    {
        SweepFuses(*group->FuseIgnitions().Items,
                    [group]() { return group->GetHitPoints(); },
                    entry.HitPts, group->GetID(), damage.InflictorID);
    }

    // A burning death fuse keeps groups hit by world damage attached: the entry's fate
    // is cleared.
    if (IsDeathFuseBurning() && (int)damage.Cause < WORLD_DAMAGE_CAUSE_END)
        entry.Fate = DamageEntry::SubObjFate::NONE;

    group->SetHitPoints(entry.HitPts);
}

// Retail: 0x06cebd40
void CSrvEqObj::ApplyPowerEntry(DamageList const& damage, DamageEntry const& entry)
{
    CEqObj* const ce = Ceqobj();

    // The controller's OBJECT_DAMAGED event; EQUIP_TYPE_POWER, the ratios over
    // CEqObj::m_MaxPower with no zero test.
    ObjectDamagedMessage ev;
    ev.ObjID = 0;
    ev.SystemID = 0;
    ev.InflictorID = 0;
    ev.DamagedEquipType = EQUIP_TYPE_NONE;
    ev.CollisionGroupType = Archetype::CollisionGroup::GROUP_TYPE_NONE;
    ev.Cause = DamageCause::UNKNOWN;
    ev.Damage = 0.0f;
    ev.RelativeDamage = 0.0f;
    ev.RelativeHealth = 0.0f;
    ev.SystemID = GetOwnerSystem()->GetSystemInfo()->NicknameID;
    ev.InflictorID = damage.InflictorID;
    ev.ObjID = GetID();
    ev.DamagedEquipType = EQUIP_TYPE_POWER;
    ev.Cause = damage.Cause;
    ev.Damage = ce->GetPower() - entry.HitPts;
    ev.RelativeDamage = ev.Damage / ce->GetMaxPower();
    ev.RelativeHealth = entry.HitPts / ce->GetMaxPower();
    Server_ControllerDispatch(0, pub::Controller::Message::OBJECT_DAMAGED, &ev);

    EqObj_NotifyBehaviorOfDamage(ce->GetBehaviorInterface(), ev, ev.DamagedEquipType,
                                 Archetype::CollisionGroup::GROUP_TYPE_NONE);

    ce->SetPower(entry.HitPts);
}
