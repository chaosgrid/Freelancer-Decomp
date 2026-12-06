// EqObj's damage slots: the damage list, damage and destruction of the hull, groups, equipment,
// cargo, shields and power (munition and explosion hits), and applying a finished damage list
// (fuses, loot drops, controller and behavior events).
//
// The class is declared in SrvGameObject.h.
//
// Retail: Server.dll, Server\Space\EqObj.cpp, class EqObj (06ce8c50..06cebe7f).

#include "SrvGameObject.h"
#include "Common/Constants.h"
#include "Common/Timing.h"  // Timing::Read (ApplyDamageList / ApplyEquipEntry)
#include "Server/StarSystem.h"   // StarSystem::CreateLoot / m_SystemInfo (loot drops, Apply*Entry)
#include "Server/Controller.h"    // Server_ControllerDispatch
#include "Server/PlayerDB.h"      // g_Players
#include "Common/CmnMisc.h"    // SUBOBJ_ID_ROOT / SUBOBJ_ID_POWER, SinglePlayer
#include "Common/Equip.h"  // CEquipTraverser / CEquip (GetDamageList)
#include "Common/ELauncher.h"
#include "Common/INIReader.h"              // StringAlloc (by-name / by-hardpoint slots, DumpCargo)
#include "Server/Pub.h"
#include "Server/PlayerData.h"  // PlayerData::ShouldQueueVisit / QueueVisit / GetDifficultyScale
#include "Common/EShield.h"
#include "Common/Solar.h"
#include <list>
#include <vector>

// ---------------------------------------------------------------------------
// EqObj::GetDamageList -- .text:06ceb210.
//
// Only EqObj's, Ship's and Solar's vtables (+0x1a8) hold it; declaring it on
// EqObj reproduces exactly that set.
//
//  1. The value compared (CEquip vt +0x44, GetRelativeHealth) and the value
//     recorded (vt +0x3c, GetHitPoints) are different accessors.
//  2. The traverser is the two-argument CEquipTraverser(int, bool) overload
//     with (-1, true): every type, destroyed items included -- not the
//     one-argument import the create builders use. The manager call is the
//     non-const Traverse overload (FUN_06d07690 uses the const one).
// ---------------------------------------------------------------------------
void CSrvEqObj::GetDamageList(DamageList& out, float statusCeiling) const
{
    // Direct (non-virtual) call to the base body FUN_06ceee20.
    CSrvGameObject::GetDamageList(out, statusCeiling);

    // The inlined accessor yields null unless (m_ObjectClass & 0x103) == 0x103, and
    // retail calls Traverse on null+0xe4 anyway; no early exit here either. The
    // wrappers carrying this override always hold a CEqObj.
    CEqObj* const owner = Ceqobj();

    EquipTraverser walk(-1, true);
    for (;;) {
        CEquip* const equip = owner->GetMutableEquipManager().Traverse(walk);
        if (equip == nullptr)
            break;

        if (equip->IsDestroyed()) {
            // The pushed 0 is a float bit pattern (the other arm FSTPs into the
            // same slot). SubObjFate(3) is HEALTH_PROXY.
            out.AddDamageEntry(equip->GetID(), 0.0f,
                                 DamageEntry::SubObjFate::HEALTH_PROXY);
            continue;
        }

        // Compared unrounded (ST0 vs the float ceiling).
        if (!(equip->GetRelativeHealth() < statusCeiling))
            continue;

        // The id (word at CEquip+0x08) is read before the call.
        out.AddDamageEntry(equip->GetID(), equip->GetHitPoints(),
                             DamageEntry::SubObjFate::NONE);
    }

    // Same pass over the arch groups at CEqObj+0x144.
    ArchGrpTraverser groups;
    for (;;) {
        ArchGroup* const group = owner->GetMutableArchGroups().Traverse(groups);
        if (group == nullptr)
            break;

        if (!(group->GetRelativeHealth() < statusCeiling))
            continue;

        out.AddDamageEntry(group->GetID(), group->GetHitPoints(),
                             DamageEntry::SubObjFate::NONE);
    }
}

// +0x1c0 -- .text:06ce8c50.
void CSrvEqObj::InflictHullDamage(float damage, bool canKill, DamageList& out)
{
    if (canKill)
    {
        // < and unordered skip.
        if (damage >= 0.0f)
            DamageHull(damage, out);                              // vt +0x1b0
        return;
    }
    // Only while the hull stays above 0.
    if (Ceqobj()->GetHitPts() - damage > 0.0f)
        DamageHull(damage, out);
}

// +0x1c8 -- .text:06ce8cd0.
bool CSrvEqObj::DestroyGroupByName(char const* groupName, DamageEntry::SubObjFate fate, DamageList& out)
{
    CacheString name;
    name.m_Value = StringAlloc(groupName, false);
    ArchGroup* const group = Ceqobj()->GetMutableArchGroups().FindByName(name);
    if (group == nullptr)
        return false;
    DestroyGroup(group, fate, out, true);                         // vt +0x220
    return true;
}

// +0x1c4 -- .text:06ce8d40.
bool CSrvEqObj::InflictGroupDamage(char const* groupName, float damage, bool canKill, DamageList& out)
{
    CacheString name;
    name.m_Value = StringAlloc(groupName, false);
    ArchGroup* const group = Ceqobj()->GetMutableArchGroups().FindByName(name);
    if (group == nullptr)
        return false;

    if (canKill)
    {
        // < and unordered skip.
        if (damage >= 0.0f)
            DamageGroup(group, damage, out);                      // vt +0x218
        return true;
    }

    // Retail quirk: the REMAINDER (hit points - Damage) is what is passed on,
    // and only while it stays above 0.
    float const remainder = group->GetHitPoints() - damage;
    if (remainder > 0.0f)
        DamageGroup(group, remainder, out);
    return true;
}

// +0x1d0 -- .text:06ce8e10.
bool CSrvEqObj::DestroyEquipByHardpoint(char const* hardpoint, DamageEntry::SubObjFate fate, DamageList& out)
{
    CEqObj* const ce = Ceqobj();                                   // before StringAlloc
    CacheString name;
    name.m_Value = StringAlloc(hardpoint, false);
    CExternalEquip* const equip = ce->GetMutableEquipManager().FindByHardpoint(name);
    if (equip == nullptr)
        return false;
    DestroyEquip(equip, fate, out);                               // vt +0x224
    return true;
}

// +0x1cc -- .text:06ce8e90.
bool CSrvEqObj::InflictEquipDamage(char const* hardpoint, float damage, bool canKill, DamageList& out)
{
    CEqObj* const ce = Ceqobj();
    CacheString name;
    name.m_Value = StringAlloc(hardpoint, false);
    CExternalEquip* const equip = ce->GetMutableEquipManager().FindByHardpoint(name);
    if (equip == nullptr)
        return false;

    if (canKill)
    {
        // No sign test on this path.
        DamageEquip(equip, damage, out);                          // vt +0x210
        return true;
    }

    // The remainder, only while above 0.
    float const remainder = equip->GetHitPoints() - damage;
    if (remainder > 0.0f)
        DamageEquip(equip, remainder, out);
    return true;
}

// +0x1d4 -- .text:06ce8f50.
bool CSrvEqObj::DumpCargo(char const* hardpoint, DamageList& out)
{
    bool dumped = false;
    EquipTraverser walk(EQUIP_TYPE_CARGO);
    for (;;)
    {
        // ceqobj() re-narrowed every iteration.
        CEquip* const equip = Ceqobj()->GetMutableEquipManager().Traverse(walk);
        if (equip == nullptr)
            break;

        // A stack already held in a pod (CECargo+0x20) stays.
        if (static_cast<CECargo*>(equip)->GetContainer() != nullptr)
            continue;

        EquipDesc desc;
        if (!equip->GetEquipDesc(desc))
            continue;

        // Dumping at a solar for a valid inflicting player asks PlayerData
        // FUN_06d4b200 first; a refusal skips the item.
        unsigned int const inflictor = out.m_InflictorOwner;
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
            hp.m_Value = StringAlloc(hardpoint, false);
            desc.SetHardpoint(hp);
        }

        std::vector<FLootRecord> loot;
        if (BuildLoot(desc, loot) != 0)
            GetOwnerSystem()->CreateLoot(GetID(), 2, loot.data(), (int)loot.size());

        // The stack itself is destroyed.
        out.AddDamageEntry(equip->GetID(), 0.0f, DamageEntry::SubObjFate::DESTROYED);

        // The visit is recorded (FUN_06d4b270), with the owner re-read.
        CSolar* const solarAgain = AsSolar();
        unsigned int const inflictorAgain = out.m_InflictorOwner;
        if (solarAgain != nullptr && g_Players.IsValid(inflictorAgain))
            g_Players[inflictorAgain].QueueVisit(solarAgain->GetID(), solarAgain->GetVisitValue());
    }
    return dumped;
}

// +0x1d8 -- .text:06ce91e0.
bool CSrvEqObj::DrainShields(DamageList& out)
{
    EquipTraverser walk(EQUIP_TYPE_SHIELD);
    for (;;)
    {
        CEquip* const equip = Ceqobj()->GetMutableEquipManager().Traverse(walk);   // re-narrowed each pass
        if (equip == nullptr)
            break;
        DamageShield(static_cast<CEShield*>(equip), -1.0f, out);  // vt +0x214
    }
    return true;
}

// +0x17c -- .text:06ce9250.
void CSrvEqObj::DamageSubObj(SubObjDamage const& hit, DamageList& damage)
{
    // The base body (FUN_06ceeb00) first, directly.
    CSrvGameObject::DamageSubObj(hit, damage);

    if (hit.subObjID == SUBOBJ_ID_ROOT)
        return;

    if (SubObjectID::IsArchGroupID(hit.subObjID))
    {
        ArchGroup* const group = Ceqobj()->GetMutableArchGroups().FindByID(hit.subObjID);
        if (group != nullptr)
            DamageGroup(group, hit.damage, damage);               // vt +0x218
        return;
    }

    if (!SubObjectID::IsEquipID(hit.subObjID))
        return;

    CEquip* const equip = Ceqobj()->GetMutableEquipManager().FindByID(hit.subObjID);
    if (equip == nullptr)
        return;
    if (equip->GetType() == EQUIP_TYPE_SHIELD)
        DamageShield(static_cast<CEShield*>(equip), hit.damage, damage);   // vt +0x214
    else
        DamageEquip(equip, hit.damage, damage);               // vt +0x210
}

// +0x180 -- .text:06ce9350.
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
        event.type = BehaviorManagerEvent::EVENT_MUNITION_HIT;
        event.data = const_cast<MunitionImpact*>(&hit);
        behavior->OnEvent(&event);
    }

    Archetype::CMunitionArchetype const* const munition = hit.munition;

    if (hit.subObjID == SUBOBJ_ID_ROOT || hit.subObjID == SUBOBJ_ID_NONE)
    {
        DamageHull(munition->m_HullDamage, damage);                 // vt +0x1b0
    }
    else if (SubObjectID::IsArchGroupID(hit.subObjID))
    {
        ArchGroup* const group = ce->GetMutableArchGroups().FindByID(hit.subObjID);
        if (group == nullptr)
            return;
        DamageGroup(group, munition->m_HullDamage, damage);         // vt +0x218
    }
    else if (SubObjectID::IsEquipID(hit.subObjID))
    {
        CEquip* const equip = ce->GetMutableEquipManager().FindByID(hit.subObjID);
        if (equip == nullptr)
            return;
        if (equip->GetType() == EQUIP_TYPE_SHIELD)
        {
            // The shield takes the whole hit; no energy pass.
            MunitionHitShield(static_cast<CEShield*>(equip), munition, damage);   // vt +0x20c
            return;
        }
        DamageEquip(equip, munition->m_HullDamage, damage);         // vt +0x210
    }
    else
    {
        return;
    }

    // Munition+0x84.
    DamagePower(munition->m_EnergyDamage, damage);                  // vt +0x21c
}

// +0x20c -- .text:06ce94b0.
void CSrvEqObj::MunitionHitShield(CEShield* shield, Archetype::CMunitionArchetype const* munition, DamageList& out)
{
    // Hull * factor + Energy is rounded to float once; the unrounded weapon
    // modifier (Munition+0x88) times Total is rounded once more.
    float const total = (float)((double)munition->m_HullDamage * ShieldEquipConsts::g_HullDamageFactor
                                + munition->m_EnergyDamage);
    DamageShield(shield, (float)(shield->GetWeaponModifier(munition->m_WeaponType) * total), out);   // vt +0x214
}

// +0x184 -- .text:06ce9500.
void CSrvEqObj::ExplosionHit(ExplosionDamageEvent const& blast, DamageList& damage)
{
    // The shield pass first; a functioning shield absorbs the whole blast.
    if (ExplosionHitShield(blast, damage))                       // vt +0x204
        return;
    ExplosionHitHull(blast, damage);                             // vt +0x1fc
    ExplosionHitSubobjs(blast, damage);                          // vt +0x200
    ExplosionHitPower(blast, damage);                            // vt +0x208
}

// Helpers local to this file.
namespace
{
    // The distance bands the four explosion passes share (each inlines it):
    // R^2 = (float)(Radius * Radius), Inner = R^2 * 1/9 (DAT_06d655d0), Middle =
    // R^2 * 4/9 (DAT_06d655d4). D (squared centre distance less the target's
    // squared radius) is floored at 0, then D < Inner -> 3, D < Middle -> 2,
    // D < R^2 -> 1, else 0 (out of reach). Retail keeps D on the x87 stack and
    // never stores it, so it is a double here; each damage amount is likewise
    // rounded to float once.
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

// +0x1fc -- .text:06ce9550.
void CSrvEqObj::ExplosionHitHull(ExplosionDamageEvent const& blast, DamageList& out)
{
    CEqObj* const ce = Ceqobj();

    float const radiusSq = blast.explosion->m_Radius * blast.explosion->m_Radius;
    float const middle = radiusSq * (4.0f / 9.0f);
    float const inner = radiusSq * (1.0f / 9.0f);

    float radius = 0.0f;
    Vector center;
    ce->GetExplosionDmgBoundingSphere(radius, center);

    // Summation order ((dz^2 + dx^2) + dy^2) as retail.
    double const dx = (double)blast.position.x - center.x;
    double const dy = (double)blast.position.y - center.y;
    double const dz = (double)blast.position.z - center.z;
    double const distance = ((dz * dz + dx * dx) + dy * dy) - (double)radius * radius;

    int const band = EqObj_ExplosionBand(distance, radiusSq, middle, inner);
    if (band == 0)
        return;

    // Times the archetype's explosion_resistance (Root+0x28).
    float const amount = (float)((double)band * (1.0f / 3.0f) *
                                            blast.explosion->m_HullDamage);
    DamageHull(ce->GetArchetype()->m_ExplosionResistance * amount, out);   // vt +0x1b0
}

// +0x200 -- .text:06ce9690.
void CSrvEqObj::ExplosionHitSubobjs(ExplosionDamageEvent const& blast, DamageList& out)
{
    CEqObj* const ce = Ceqobj();

    float const radiusSq = blast.explosion->m_Radius * blast.explosion->m_Radius;
    float const middle = radiusSq * (4.0f / 9.0f);
    float const inner = radiusSq * (1.0f / 9.0f);

    // The attached equipment (const traversal, mask 0x1ee0; the manager is
    // fixed before the loop).
    EquipTraverser walk(EQUIP_MASK_ATTACHED_NO_SHIELD);
    EquipManager const& equipment = ce->GetEquipManager();
    for (CEquip const* equip = equipment.Traverse(walk); equip != nullptr; equip = equipment.Traverse(walk))
    {
        CAttachedEquip const* const attached = static_cast<CAttachedEquip const*>(equip);
        float radius = 0.0f;
        Vector center;
        attached->GetRadius(radius);                               // vt +0x7c
        attached->GetCenterOfMass(center);                         // vt +0x70

        // Summation order differs from the hull pass: ((dz^2 + dy^2) + dx^2).
        double const dx = (double)blast.position.x - center.x;
        double const dy = (double)blast.position.y - center.y;
        double const dz = (double)blast.position.z - center.z;
        double const distance = ((dz * dz + dy * dy) + dx * dx) - (double)radius * radius;

        int const band = EqObj_ExplosionBand(distance, radiusSq, middle, inner);
        if (band == 0)
            continue;
        float const amount = (float)((double)band * (1.0f / 3.0f) *
                                            blast.explosion->m_HullDamage);
        DamageEquip(const_cast<CEquip*>(equip),
                     attached->AttachedEquipArch()->m_ExplosionResistance * amount, out);   // vt +0x210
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

        double const dx = (double)blast.position.x - center.x;
        double const dy = (double)blast.position.y - center.y;
        double const dz = (double)blast.position.z - center.z;
        double const distance = ((dz * dz + dy * dy) + dx * dx) - (double)radius * radius;

        int const band = EqObj_ExplosionBand(distance, radiusSq, middle, inner);
        if (band == 0)
            continue;
        float const amount = (float)((double)band * (1.0f / 3.0f) *
                                            blast.explosion->m_HullDamage);
        DamageGroup(const_cast<ArchGroup*>(group), group->ExplosionResistance() * amount, out);   // vt +0x218
    }
}

// +0x208 -- .text:06ce9940.
void CSrvEqObj::ExplosionHitPower(ExplosionDamageEvent const& blast, DamageList& out)
{
    CEqObj* const ce = Ceqobj();

    // Out only on a negative m_MaxPower (+0x19c); 0 and unordered go on.
    if (ce->GetMaxPower() < 0.0f)
        return;
    if (blast.explosion->m_EnergyDamage == 0.0f)
        return;

    float const radiusSq = blast.explosion->m_Radius * blast.explosion->m_Radius;
    float const middle = radiusSq * (4.0f / 9.0f);
    float const inner = radiusSq * (1.0f / 9.0f);

    Vector center;
    float const radius = ce->GetPhysicalRadiusR(center);

    double const dx = (double)blast.position.x - center.x;
    double const dy = (double)blast.position.y - center.y;
    double const dz = (double)blast.position.z - center.z;
    double const distance = ((dz * dz + dx * dx) + dy * dy) - (double)radius * radius;

    int const band = EqObj_ExplosionBand(distance, radiusSq, middle, inner);
    if (band == 0)
        return;

    float const resistance = ce->GetArchetype()->m_ExplosionResistance;
    DamagePower((float)((double)band * (1.0f / 3.0f) *
                                    blast.explosion->m_EnergyDamage * resistance), out);   // vt +0x21c
}

// +0x204 -- .text:06ce9a90. True when any functioning shield was met.
bool CSrvEqObj::ExplosionHitShield(ExplosionDamageEvent const& blast, DamageList& out)
{
    bool shielded = false;
    CEqObj* const ce = Ceqobj();

    float const radiusSq = blast.explosion->m_Radius * blast.explosion->m_Radius;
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
        attached->GetRadius(radius);                               // vt +0x7c
        attached->GetCenterOfMass(center);                         // vt +0x70

        double const dx = (double)blast.position.x - center.x;
        double const dy = (double)blast.position.y - center.y;
        double const dz = (double)blast.position.z - center.z;
        double const distance = ((dz * dz + dx * dx) + dy * dy) - (double)radius * radius;

        int const band = EqObj_ExplosionBand(distance, radiusSq, middle, inner);
        if (band == 0)
            continue;

        // Times the shield's explosion_resistance.
        float const amount = (float)(
            ((double)blast.explosion->m_HullDamage * ShieldEquipConsts::g_HullDamageFactor +
             blast.explosion->m_EnergyDamage) *
            ((double)band * (1.0f / 3.0f)));
        DamageShield(static_cast<CEShield*>(const_cast<CEquip*>(equip)),
                      attached->AttachedEquipArch()->m_ExplosionResistance * amount, out);   // vt +0x214
    }
    return shielded;
}

// +0x228 -- .text:06ce9c50.
void CSrvEqObj::DestroyCargo(CEquip* equip, DamageEntry::SubObjFate fate, DamageList& out)
{
    // The stack in the pod (CECargoPod+0x4c).
    CECargo* const cargo = static_cast<CECargoPod*>(equip)->GetCargo();
    if (cargo != nullptr)
    {
        int const fateValue = (int)fate;
        if (fateValue != 4 && fateValue != 5)
        {
            if (fate == DamageEntry::SubObjFate::SEPARATED)
            {
                // A separated pod drops its stack as loot (fate 4).
                DestroyEquip(cargo, DamageEntry::SubObjFate::LOOT, out);   // vt +0x224
            }
            else
            {
                out.AddDamageEntry(cargo->GetID(), 0.0f, DamageEntry::SubObjFate::DESTROYED);
            }
        }
        else
        {
            // At a solar, a valid inflicting player (PlayerDB::is_valid is a
            // real call here) that already has this visit gets no loot.
            bool refused = false;
            unsigned int const inflictor = out.m_InflictorOwner;
            CSolar* const solar = AsSolar();
            if (solar != nullptr && g_Players.IsValid(inflictor))
            {
                if (!g_Players[inflictor].ShouldQueueVisit(solar->GetID(), solar->GetVisitValue()))
                    refused = true;
            }

            if (!refused)
            {
                // Fate 4 asks the controller (event 0x13) and takes the desc it
                // hands back; fate 5 reads it.
                EquipDesc desc;
                if (fate == DamageEntry::SubObjFate::LOOT)
                {
                    EquipDropLootMessage event;
                    event.systemID = 0;
                    event.inflictorID = 0;
                    event.objID = 0;
                    event.cause = DamageCause::UNKNOWN;
                    event.systemID = GetOwnerSystem()->GetSystemInfo()->m_NicknameID;   // FUN_06d06cd0
                    event.inflictorID = out.m_InflictorID;
                    event.objID = GetID();
                    event.cause = out.m_Cause;
                    cargo->GetEquipDesc(event.desc);                         // vt +0x28
                    Server_ControllerDispatch(0, pub::Controller::Message::EQUIP_DROP_LOOT, &event);
                    desc = event.desc;
                }
                else
                {
                    cargo->GetEquipDesc(desc);
                }

                // Nothing left: the pod is only separated.
                if (desc.m_Count <= 0 || !(desc.m_Health > 0.0f))
                {
                    fate = DamageEntry::SubObjFate::SEPARATED;
                }
                else
                {
                    // BuildEquipLoot (vt +0x248) on the pod.
                    FLootRecord record;
                    record.id = 0;
                    record.arch = nullptr;
                    record.hitPts = 0.0f;
                    record.contentsArch = nullptr;
                    record.contentsHitPts = 0.0f;
                    record.count = 0;
                    record.markForPlayer = 0;
                    record.nameID = 0;
                    record.canAITractor = 1;
                    record.mission = 0;
                    if (BuildEquipLoot(static_cast<CAttachedEquip const*>(equip), record))
                    {
                        // Cause 0x16 drops it in mode 1, anything else 2.
                        record.contentsHitPts = desc.m_Health * record.contentsArch->m_HitPts;
                        record.count = desc.m_Count;
                        int const mode = (out.m_Cause == DamageCause::CARGO_POD_JETTISON) ? 1 : 2;
                        GetOwnerSystem()->CreateLoot(GetID(), mode, &record, 1);

                        // The visit recorded (FUN_06d4b270), owner re-read.
                        CSolar* const solarAgain = AsSolar();
                        unsigned int const inflictorAgain = out.m_InflictorOwner;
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

// +0x224 -- .text:06ce9f70.
void CSrvEqObj::DestroyEquip(CEquip* equip, DamageEntry::SubObjFate fate, DamageList& out)
{
    if (equip->IsDestroyed())
        return;

    // A cargo pod goes through DestroyCargo.
    if (equip->GetType() == EQUIP_TYPE_CARGO_POD)
    {
        DestroyCargo(equip, fate, out);                           // vt +0x228
        return;
    }

    int const fateValue = (int)fate;
    if (fateValue == 4 || fateValue == 5)
    {
        if (!equip->IsLootable() || equip->IsDisabled())
        {
            fate = DamageEntry::SubObjFate::SEPARATED;
        }
        else
        {
            // The solar visit test (a real PlayerDB::is_valid call).
            bool refused = false;
            unsigned int const inflictor = out.m_InflictorOwner;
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
                // Event 0x13 for fate 4.
                EquipDesc desc;
                if (fate == DamageEntry::SubObjFate::LOOT)
                {
                    EquipDropLootMessage event;
                    event.systemID = 0;
                    event.inflictorID = 0;
                    event.objID = 0;
                    event.cause = DamageCause::UNKNOWN;
                    event.systemID = GetOwnerSystem()->GetSystemInfo()->m_NicknameID;   // FUN_06d06cd0
                    event.objID = GetID();
                    event.inflictorID = out.m_InflictorID;
                    event.cause = out.m_Cause;
                    equip->GetEquipDesc(event.desc);
                    Server_ControllerDispatch(0, pub::Controller::Message::EQUIP_DROP_LOOT, &event);
                    desc = event.desc;
                }
                else
                {
                    equip->GetEquipDesc(desc);
                }

                if (desc.m_Count <= 0 || !(desc.m_Health > 0.0f))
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
                        record.id = 0;
                        record.arch = nullptr;
                        record.hitPts = 0.0f;
                        record.contentsArch = nullptr;
                        record.contentsHitPts = 0.0f;
                        record.count = 0;
                        record.markForPlayer = 0;
                        record.nameID = 0;
                        record.canAITractor = 1;
                        record.mission = 0;
                        if (BuildEquipLoot(attached, record))            // vt +0x248
                        {
                            // Both hit-point fields take Health * ContentsArch
                            // hit points.
                            float const hitPts = desc.m_Health * record.contentsArch->m_HitPts;
                            record.contentsHitPts = hitPts;
                            record.hitPts = hitPts;
                            int const mode = (out.m_Cause == DamageCause::CARGO_POD_JETTISON) ? 1 : 2;
                            GetOwnerSystem()->CreateLoot(GetID(), mode, &record, 1);
                        }
                    }
                    else
                    {
                        // Internal equipment becomes BuildLoot's records
                        // (mode 2).
                        std::vector<FLootRecord> loot;
                        if (BuildLoot(desc, loot) != 0)                   // vt +0x244
                            GetOwnerSystem()->CreateLoot(GetID(), 2, loot.data(),
                                                     (int)loot.size());
                    }

                    // On both paths, whether or not a record was built, the
                    // visit is recorded.
                    CSolar* const solarAgain = AsSolar();
                    unsigned int const inflictorAgain = out.m_InflictorOwner;
                    if (solarAgain != nullptr && g_Players.IsValid(inflictorAgain))
                        g_Players[inflictorAgain].QueueVisit(solarAgain->GetID(),
                                                            solarAgain->GetVisitValue());
                }
            }
        }
    }

    out.AddDamageEntry(equip->GetID(), 0.0f, fate);
}

// +0x1b0 -- .text:06cea3a0.
bool CSrvEqObj::DamageHull(float amount, DamageList& damage)
{
    // Only a positive amount is scaled.
    if (amount > 0.0f)
    {
        // A player's current ship takes the player's difficulty scale
        // (PlayerData+0x3c4).
        PlayerData* const player = PlayerOfShip();
        if (player != nullptr)
            amount = player->GetDifficultyScale() * amount;

        // Armour (type 0x1000000) divides by its hit_pts_scale (Armor+0x70).
        CEquip* const armor = Ceqobj()->GetMutableEquipManager().FindFirst(EQUIP_TYPE_ARMOR);
        if (armor != nullptr)
            amount = amount / static_cast<CEArmor*>(armor)->ArmorArch()->m_HitPtsScale;
    }

    // Direct call to the base body (FUN_06ceec90).
    return CSrvGameObject::DamageHull(amount, damage);
}

// +0x210 -- .text:06cea4a0.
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
                applied = (double)player->GetDifficultyScale() * damage;
        }
        double const left = current - applied;  // adj stays on the x87 stack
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
    // (CEqObj+0x15c) outside single player, which keeps fate 0.
    DamageEntry::SubObjFate deathFate = DamageEntry::SubObjFate::SEPARATED;
    if (!SinglePlayer() && Ceqobj()->GetWeaponsOffline() && CELauncher::Cast(equip) != nullptr)
        deathFate = DamageEntry::SubObjFate::NONE;
    DestroyEquip(equip, deathFate, out);                          // vt +0x224
    return true;
}

// +0x214 -- .text:06cea740.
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
            applied = (double)player->GetDifficultyScale() * damage;
        double const left = current - applied;  // adj stays on the x87 stack
        newHitPts = (left > 0.0) ? (float)left : 0.0f;
    }
    else if (damage < 0.0f)
    {
        newHitPts = 0.0f;
    }

    // A blocked list: with no invincible timer left (<= 0 or unordered) the
    // shield keeps its current value; otherwise a new relative value below
    // F = 1 - MaxHpLoss is either held at the current value (when that one is below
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

    // True when the change crosses the shield's m_OfflineThreshold (+0x74): from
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

// +0x220 -- .text:06cea9f0.
void CSrvEqObj::DestroyGroup(ArchGroup* group, DamageEntry::SubObjFate fate, DamageList& out,
                          bool withChildren)
{
    if (group->GetState() == ArchGroup::STATE_KILLED || group->GetState() == ArchGroup::STATE_DESTROYED)
        return;

    // A group with hit points left (or unordered) is destroyed regardless; an
    // empty one only when the fate changes.
    float const hitPts = group->GetHitPoints();
    if (!(hitPts > 0.0f) && !(hitPts != hitPts) && (int)group->GetFate() == (int)fate)
        return;

    // A group that takes its parent with it only marks the list destroyed.
    if (group->DestroysParent())
    {
        out.m_Destroyed = true;
        return;
    }

    DamageLinkedEquipment(group, out);                           // vt +0x22c
    if (withChildren)
        DestroyGroupContents(group, out);                        // vt +0x230

    out.AddDamageEntry(group->GetID(), 0.0f, fate);
}

// +0x218 -- .text:06ceaa80.
bool CSrvEqObj::DamageGroup(ArchGroup* group, float damage, DamageList& out)
{
    if (damage == 0.0f)
        return false;
    // Killed (2) or destroyed (3) groups are done.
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
        // Armour's hit_pts_scale (Arch+0x70) divides first; the quotient stays
        // on the FPU unrounded.
        double scaled = damage;
        CEquip* const armor = Ceqobj()->GetMutableEquipManager().FindFirst(EQUIP_TYPE_ARMOR);
        if (armor != nullptr)
            scaled = (double)damage / static_cast<CEArmor*>(armor)->ArmorArch()->m_HitPtsScale;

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
                applied = (double)player->GetDifficultyScale() * ownedScaled;
        }
        double const left = current - applied;  // adj stays on the x87 stack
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
        // A burning death fuse keeps low-cause damage from destroying the group
        // outright.
        bool const fuseHolds = IsDeathFuseBurning() && (int)out.m_Cause < 0x10;

        // <= 0 AND unordered go to the destroy unless the fuse holds.
        if (!(newHitPts > 0.0f) && !fuseHolds)
        {
            DestroyGroup(group, DamageEntry::SubObjFate::SEPARATED, out, true);   // vt +0x220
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
    if (group->IsRootHealthProxy() && DamageHull(damage, out))   // vt +0x1b0
        return true;
    return destroyed;
}

// +0x22c -- .text:06ceadc0.
void CSrvEqObj::DamageLinkedEquipment(ArchGroup* group, DamageList& out)
{
    unsigned int const linkedType = group->LinkedEquipmentType();
    if (linkedType == 0)
        return;

    if (linkedType == EQUIP_TYPE_SHIELD)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              "E:\\FL\\Scratch\\Source\\Server\\Space\\EqObj.cpp", 0x91b,
              "Implement me!  Linked shield damage!");
        return;
    }

    // Every equip of that type takes LinkedEquipmentDamage * its max hit
    // points (const traversal; the manager is fixed before the loop).
    EquipTraverser walk((int)linkedType);
    EquipManager const& equipment = Ceqobj()->GetEquipManager();
    for (CEquip const* equip = equipment.Traverse(walk); equip != nullptr; equip = equipment.Traverse(walk))
    {
        float const maximum = equip->GetMaxHitPoints();                // vt +0x38
        DamageEquip(const_cast<CEquip*>(equip), group->LinkedEquipmentDamage() * maximum, out);   // vt +0x210
    }
}

// +0x230 -- .text:06ceaea0.
void CSrvEqObj::DestroyGroupContents(ArchGroup* group, DamageList& out)
{
    CEqObj* const ce = Ceqobj();

    // External equipment (mask 0x1fe3) mounted under the group's instance,
    // except types 1 and 2, is destroyed (fate 1).
    EquipTraverser walk(EQUIP_MASK_EXTERNAL);
    EquipManager const& equipment = ce->GetEquipManager();
    for (CEquip const* equip = equipment.Traverse(walk); equip != nullptr; equip = equipment.Traverse(walk))
    {
        // vt +0x64: CExternalEquip::GetParentConnector(false).
        long const parent = static_cast<CExternalEquip const*>(equip)->GetParentConnector(false);
        if (!group->IsInstInGroup(parent))
            continue;
        if (equip->GetType() == EQUIP_TYPE_LIGHT || equip->GetType() == EQUIP_TYPE_ATTACHED_FX)
            continue;
        DestroyEquip(const_cast<CEquip*>(equip), DamageEntry::SubObjFate::DESTROYED, out);   // vt +0x224
    }

    // Every OTHER group whose root instance lies in this one is destroyed too
    // (fate 1, without its own contents).
    ArchGrpTraverser groups;
    ArchGroupManager const& groupManager = ce->GetArchGroups();
    for (ArchGroup const* child = groupManager.Traverse(groups); child != nullptr;
         child = groupManager.Traverse(groups))
    {
        if (group->GetID() == child->GetID())
            continue;
        if (!group->IsInstInGroup(child->GetRootIndex()))
            continue;
        DestroyGroup(const_cast<ArchGroup*>(child), DamageEntry::SubObjFate::DESTROYED, out, false);   // vt +0x220
    }
}

// +0x21c -- .text:06ceafc0.
bool CSrvEqObj::DamagePower(float damage, DamageList& out)
{
    if (damage == 0.0f)
        return false;

    // No power plant (m_MaxPower <= 0, CEqObj+0x19c; tested twice in retail)
    // takes no energy damage.
    CEqObj* const ce = Ceqobj();
    if (ce->GetMaxPower() <= 0.0f)
        return false;

    float current = out.GetHitPtsLeft(SUBOBJ_ID_POWER);
    if (current < 0.0f)
        current = ce->GetPower();                                       // +0x198
    float newHitPts = current;

    if (damage > 0.0f)
    {
        double applied = damage;
        PlayerData* const player = PlayerOfShip();
        if (player != nullptr)
            applied = (double)player->GetDifficultyScale() * damage;
        double const left = current - applied;  // adj stays on the x87 stack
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

bool CSrvEqObj::IsDeathFuseBurning()
{
    for (std::list<CServerFuse>::iterator it = m_Fuses.begin(); it != m_Fuses.end(); ++it)
    {
        if (it->IsDeathFuse() && !it->IsSpent())
            return true;
    }
    return false;
}

// +0x188 -- .text:06ceb330.
void CSrvEqObj::ApplyDamageList(DamageList& damage)
{
    // Re-entry is reported, not refused.
    if (IsInDamageCallback())
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: ID(0x%X) Arch(%s): Tried to apply damage of type %s within another damage callback.",
              "E:\\FL\\Scratch\\Source\\Server\\Space\\EqObj.cpp", 0x9d7,
              GetID(), m_Object->GetArchetype()->m_Nickname.GetString(),
              DamageList::DmgCauseToString(damage.m_Cause));
    }

    SetInDamageCallback(true);                                  // vt +0x190

    // Time of the last damage, while the hull is still above 0.0 (DAT_06d65538).
    if (Ceqobj()->GetRelativeHealth() > 0.0)
        m_LastDamageTime = Timing::Read();

    if (damage.m_Count != 0)
    {
        for (std::list<DamageEntry>::iterator it = damage.m_Entries.begin();
             it != damage.m_Entries.end(); ++it)
        {
            unsigned short const id = it->m_SubObjID;
            if (id == SUBOBJ_ID_ROOT)
                ApplyRootEntry(damage, *it);                     // vt +0x234
            else if (id == SUBOBJ_ID_POWER)
                ApplyPowerEntry(damage, *it);                    // vt +0x23c
            else if (SubObjectID::IsArchGroupID(id))
                ApplyGroupEntry(damage, *it);                    // vt +0x240
            else if (SubObjectID::IsEquipID(id))
                ApplyEquipEntry(damage, *it);                    // vt +0x238
        }

        // Outside single player the dead sub-objects go at once.
        if (!SinglePlayer())
        {
            CEqObj* const ce = Ceqobj();
            ce->DestroySubObjs(damage, false);
            ce->GetMutableEquipManager().CleanUp();
        }

        GetOwnerSystem()->DamageObject(this, &damage);      // FUN_06d0b800
    }

    // A burning death fuse holds off causes below 0x10.
    if (damage.m_Destroyed &&
        !IsDamageBlocked(damage) &&                              // vt +0x1b8
        !(IsDeathFuseBurning() && (int)damage.m_Cause < 0x10) &&
        !IsDestroyed() &&                                         // vt +0x160
        !Ceqobj()->GetWeaponsOffline())
    {
        Destroy(DESTROY_FUSE, damage.m_InflictorID);                            // vt +0x158
    }

    SetInDamageCallback(false);                                 // vt +0x190
}

// The light/unlight pass ApplyRootEntry and ApplyGroupEntry share (both
// inline it): damage (hit points dropping from Before to After) lights every
// fuse whose threshold value2 lies in [After, Before); healing unlights every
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
            if (!(readHitPts() > it->value2))
                continue;
            // Skips "less" and unordered alike.
            if (!(it->value2 >= after))
                continue;
            LightFuse(inflictorID, it->fuse, subObjID, it->value1, -1.0f);
        }
        else
        {
            if (!(it->value2 < after))
                continue;
            // Skips "greater" and unordered alike.
            if (!(readHitPts() <= it->value2))
                continue;
            UnlightFuse(it->fuse, subObjID, it->value1);
        }
    }
}

// Helpers local to this file.
namespace
{
    // The behavior-manager half of the four apply_*_entry slots: the controller
    // event 0xd record, re-ordered, as behavior event 0. EquipType and
    // CollisionGroupType are passed in because each site writes one of them from
    // the event and zeroes the other with an immediate.
    void EqObj_NotifyBehaviorOfDamage(IBehaviorManager* behavior, ObjectDamagedMessage const& ev,
                                      EquipType equipType,
                                      Archetype::CollisionGroup::GroupType collisionGroupType)
    {
        if (behavior == nullptr)
            return;
        BehaviorDamageEvent record;
        record.systemID = ev.systemID;
        record.inflictorID = ev.inflictorID;
        record.objID = ev.objID;
        record.equipType = equipType;
        record.collisionGroupType = collisionGroupType;
        record.cause = (int)ev.cause;
        record.damage = ev.damage;
        record.relativeDamage = ev.relativeDamage;
        record.relativeHealth = ev.relativeHealth;
        BehaviorManagerEvent event;
        event.type = BehaviorManagerEvent::EVENT_DAMAGE_TAKEN;
        event.data = &record;
        behavior->OnEvent(&event);
    }
} // namespace

// +0x234 -- .text:06ceb550.
void CSrvEqObj::ApplyRootEntry(DamageList const& damage, DamageEntry const& entry)
{
    CEqObj* const ce = Ceqobj();

    // Controller event 0xd.
    ObjectDamagedMessage ev;
    ev.objID = 0;
    ev.systemID = 0;
    ev.inflictorID = 0;
    ev.equipType = EQUIP_TYPE_NONE;
    ev.collisionGroupType = Archetype::CollisionGroup::GROUP_TYPE_NONE;
    ev.cause = DamageCause::UNKNOWN;
    ev.damage = 0.0f;
    ev.relativeDamage = 0.0f;
    ev.relativeHealth = 0.0f;
    ev.systemID = GetOwnerSystem()->GetSystemInfo()->m_NicknameID;
    ev.inflictorID = damage.m_InflictorID;
    ev.objID = GetID();
    ev.cause = damage.m_Cause;
    ev.damage = ce->GetHitPts() - entry.m_HitPts;
    // Root::HitPts (+0x1c), no zero test.
    ev.relativeDamage = ev.damage / ce->GetArchetype()->m_HitPts;
    ev.relativeHealth = entry.m_HitPts / ce->GetArchetype()->m_HitPts;
    Server_ControllerDispatch(0, pub::Controller::Message::OBJECT_DAMAGED, &ev);

    EqObj_NotifyBehaviorOfDamage(ce->GetBehaviorInterface(), ev, EQUIP_TYPE_NONE,
                                 Archetype::CollisionGroup::GROUP_TYPE_NONE);

    // The archetype's fuses, when the hull's hit points change.
    if (ce->GetHitPts() != entry.m_HitPts)
    {
        SweepFuses(*Ceqobj()->Eqobjarch()->m_Fuses,
                    [ce]() { return ce->GetHitPts(); },
                    entry.m_HitPts, SUBOBJ_ID_ROOT, damage.m_InflictorID);
    }

    // Direct call to FUN_06ceef70, not through the vtable.
    CSrvGameObject::ApplyRootDamage(entry);
}

// +0x238 -- .text:06ceb7b0.
void CSrvEqObj::ApplyEquipEntry(DamageList const& damage, DamageEntry const& entry)
{
    CEqObj* const ce = Ceqobj();

    CEquip* const equip = ce->GetMutableEquipManager().FindByID(entry.m_SubObjID);
    if (equip == nullptr || equip->IsDestroyed())
        return;

    // A live launcher stamps the time on its ServerEquip, found by a second
    // FindByID and a walk of the +0x70 list.
    if (equip->GetRelativeHealth() > 0.0 && CELauncher::Cast(equip) != nullptr)
    {
        CEquip* const again = Ceqobj()->GetMutableEquipManager().FindByID(entry.m_SubObjID);
        for (std::list<CServerEquip*>::iterator it = m_ServerEquips.begin();
             it != m_ServerEquips.end(); ++it)
        {
            if ((*it)->GetEquip() != again)
                continue;
            CSrvLauncher* const launcher = static_cast<CSrvLauncher*>(*it);
            if (launcher != nullptr)
                launcher->SetLastDamageTime(Timing::Read());
            break;
        }
    }

    // Controller event 0xd.
    ObjectDamagedMessage ev;
    ev.objID = 0;
    ev.systemID = 0;
    ev.inflictorID = 0;
    ev.equipType = EQUIP_TYPE_NONE;
    ev.collisionGroupType = Archetype::CollisionGroup::GROUP_TYPE_NONE;
    ev.cause = DamageCause::UNKNOWN;
    ev.damage = 0.0f;
    ev.relativeDamage = 0.0f;
    ev.relativeHealth = 0.0f;
    ev.systemID = GetOwnerSystem()->GetSystemInfo()->m_NicknameID;
    ev.inflictorID = damage.m_InflictorID;
    ev.objID = GetID();
    ev.cause = damage.m_Cause;
    ev.equipType = (EquipType)equip->GetType();   // CEquip::Type is unsigned
    ev.damage = equip->GetHitPoints() - entry.m_HitPts;
    float const maximum = equip->GetMaxHitPoints();
    // A zero max gives 0 for both ratios.
    if (maximum != 0.0f)
        ev.relativeDamage = ev.damage / maximum;
    else
        ev.relativeDamage = 0.0f;
    if (maximum != 0.0f)
        ev.relativeHealth = entry.m_HitPts / maximum;
    else
        ev.relativeHealth = 0.0f;
    Server_ControllerDispatch(0, pub::Controller::Message::OBJECT_DAMAGED, &ev);

    EqObj_NotifyBehaviorOfDamage(ce->GetBehaviorInterface(), ev, ev.equipType,
                                 Archetype::CollisionGroup::GROUP_TYPE_NONE);

    // A shield-battery list (cause 0x13) boosts the shield instead of setting
    // its hit points.
    if (damage.m_Cause == DamageCause::SHIELD_BATTERY)
    {
        static_cast<CEShield*>(equip)->ShieldBatteryBoost(entry.m_HitPts);
        return;
    }

    // A cargo stack (type 0x10000, Count +0x28 > 1 unsigned) loses one unit
    // when its entry reaches 0, otherwise takes the hit points.
    if (equip->GetType() == EQUIP_TYPE_CARGO && static_cast<CECargo*>(equip)->GetCount() > 1)
    {
        if (entry.m_HitPts == 0.0f)
        {
            static_cast<CECargo*>(equip)->RemoveFromStack(1);
            return;
        }
        equip->SetHitPoints(entry.m_HitPts);
        return;
    }

    equip->SetHitPoints(entry.m_HitPts);
}

// +0x240 -- .text:06ceba40.
void CSrvEqObj::ApplyGroupEntry(DamageList const& damage, DamageEntry& entry)
{
    CEqObj* const ce = Ceqobj();

    // No null test on the group.
    ArchGroup* const group = ce->GetMutableArchGroups().FindByID(entry.m_SubObjID);

    // A group that dies empties the dock queue (FUN_06cf7720); a persistent
    // fate is reported.
    if (entry.m_Fate != DamageEntry::SubObjFate::NONE)
    {
        if (Ceqobj() != nullptr)
            m_DockQueue.clear();
        if (entry.m_Fate == DamageEntry::SubObjFate::LOOT)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
                  "E:\\FL\\Scratch\\Source\\Server\\Space\\EqObj.cpp", 0xaf5,
                  "Persistent CArchGroups not supported.");
        }
    }

    // Controller event 0xd.
    ObjectDamagedMessage ev;
    ev.objID = 0;
    ev.systemID = 0;
    ev.inflictorID = 0;
    ev.equipType = EQUIP_TYPE_NONE;
    ev.collisionGroupType = Archetype::CollisionGroup::GROUP_TYPE_NONE;
    ev.cause = DamageCause::UNKNOWN;
    ev.damage = 0.0f;
    ev.relativeDamage = 0.0f;
    ev.relativeHealth = 0.0f;
    ev.systemID = GetOwnerSystem()->GetSystemInfo()->m_NicknameID;
    ev.inflictorID = damage.m_InflictorID;
    ev.objID = GetID();
    // The exported getter returns unsigned (?GetCollisionGroupType@CArchGroup@@QBEIXZ).
    ev.collisionGroupType = (Archetype::CollisionGroup::GroupType)group->GetCollisionGroupType();
    ev.cause = damage.m_Cause;
    ev.damage = group->GetHitPoints() - entry.m_HitPts;
    // GetMaxHitPoints stays in ST0 unrounded for both zero tests and both
    // divisions; only the two quotients are rounded to float.
    double const maximum = group->GetMaxHitPoints();
    if (maximum != 0.0)
        ev.relativeDamage = (float)(ev.damage / maximum);
    else
        ev.relativeDamage = 0.0f;
    if (maximum != 0.0)
        ev.relativeHealth = (float)(entry.m_HitPts / maximum);
    else
        ev.relativeHealth = 0.0f;
    Server_ControllerDispatch(0, pub::Controller::Message::OBJECT_DAMAGED, &ev);

    EqObj_NotifyBehaviorOfDamage(ce->GetBehaviorInterface(), ev, EQUIP_TYPE_NONE, ev.collisionGroupType);

    // The group's fuses when its hit points change.
    if (group->GetHitPoints() != entry.m_HitPts)
    {
        SweepFuses(*group->FuseIgnitions().items,
                    [group]() { return group->GetHitPoints(); },
                    entry.m_HitPts, group->GetID(), damage.m_InflictorID);
    }

    // A burning death fuse keeps low-cause groups attached: the entry's fate
    // is cleared.
    if (IsDeathFuseBurning() && (int)damage.m_Cause < 0x10)
        entry.m_Fate = DamageEntry::SubObjFate::NONE;

    group->SetHitPoints(entry.m_HitPts);
}

// +0x23c -- .text:06cebd40.
void CSrvEqObj::ApplyPowerEntry(DamageList const& damage, DamageEntry const& entry)
{
    CEqObj* const ce = Ceqobj();

    // Controller event 0xd; EquipType 0x40000, the ratios over
    // CEqObj::m_MaxPower (+0x19c) with no zero test.
    ObjectDamagedMessage ev;
    ev.objID = 0;
    ev.systemID = 0;
    ev.inflictorID = 0;
    ev.equipType = EQUIP_TYPE_NONE;
    ev.collisionGroupType = Archetype::CollisionGroup::GROUP_TYPE_NONE;
    ev.cause = DamageCause::UNKNOWN;
    ev.damage = 0.0f;
    ev.relativeDamage = 0.0f;
    ev.relativeHealth = 0.0f;
    ev.systemID = GetOwnerSystem()->GetSystemInfo()->m_NicknameID;
    ev.inflictorID = damage.m_InflictorID;
    ev.objID = GetID();
    ev.equipType = EQUIP_TYPE_POWER;
    ev.cause = damage.m_Cause;
    ev.damage = ce->GetPower() - entry.m_HitPts;
    ev.relativeDamage = ev.damage / ce->GetMaxPower();
    ev.relativeHealth = entry.m_HitPts / ce->GetMaxPower();
    Server_ControllerDispatch(0, pub::Controller::Message::OBJECT_DAMAGED, &ev);

    EqObj_NotifyBehaviorOfDamage(ce->GetBehaviorInterface(), ev, ev.equipType,
                                 Archetype::CollisionGroup::GROUP_TYPE_NONE);

    ce->SetPower(entry.m_HitPts);
}
