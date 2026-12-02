// EqObj, the server wrapper for objects that carry equipment (ships and solars): firing, tractor
// beams, equipment and shield use, the dock queue, fuses, damage to hull, groups, equipment and
// shields (munition and explosion hits), and destruction with loot drops.
//
// The class is declared in server_gameobject.h.
//
// Retail: Server.dll, class EqObj.

#include "../../include/server_gameobject.h"
#include "../../include/server_chat.h"
#include "../../include/common_timing.h"  // Timing::read
#include "../../include/server_sysdb.h"   // StarSystem::OnObjectDestroyed (GameObject::destroy)
#include "../../include/common_misc.h"    // SUBOBJ_ID_NONE (Ship::AllocateEquipID)
#include "../../include/common_cequip.h"  // CEquipTraverser / CEquip (GetDamageList)
#include "../../include/common_goods.h"   // FindHardpoint / JETTISONED_CARGO_VELOCITY / EquipDesc (Ship::TickJettison)
#include <cmath>
#include <windows.h>
#include "../../include/common_ini.h"              // StringAlloc (EqObj::*_by_name / DumpCargo)
#include "../../include/server_pub.h"           // Players, Server_BroadcastGroupControl (EqObj::destroy)
#include "../../include/server_playerdata.h"  // PlayerData::ShouldQueueVisit / PlayerData::QueueVisit
#include "../../include/server_types.h"     // ServerStats (EqObj::destroy)
#include "../../include/rpc_iclient_args.h"        // ServerBurnFuseInfo (EqObj::LightFuse)
#include <map>                                  // ServerFuseDB::Get (EqObj::LightFuse)
#include <cstring>
#include "../../include/server_pub.h"
#include "../../include/common_physys.h"
#include "../../include/common_id.h"
#include "../../include/server_playerdata.h"
#include "../../include/common_ini.h"
#include "../../include/common_misc.h"
#include "../../include/x86math.h" // CI3DMathEngine
#include "../../include/common_universe.h"
#include "../../include/server_sysdb.h"
#include "../../include/server_gameobject.h" // GameObject's +0x154..+0x160 slots (StarSystem::RemovePlayer/unload)
#include "../../include/DALib.h"          // DALib::g_Data (SrvAsteroid's GetFileSysPath calls)
#include "../../include/server_createinfo.h"
#include "../../include/rpc_iclient.h"
#include <cstdlib>
#include <cstring>
#include <vector>
#include <list>
#include <map>
#include "../server_internal.h"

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
        CEquip* const equip = owner->m_EquipManager.Traverse(walk);
        if (equip == nullptr)
            break;

        if (equip->IsDestroyed()) {
            // The pushed 0 is a float bit pattern (the other arm FSTPs into the
            // same slot). SubObjFate(3) is HEALTH_PROXY.
            out.AddDamageEntry(equip->m_ID, 0.0f,
                                 DamageEntry::SubObjFate::HEALTH_PROXY);
            continue;
        }

        // Compared unrounded (ST0 vs the float ceiling).
        if (!(equip->GetRelativeHealth() < statusCeiling))
            continue;

        // The id (word at CEquip+0x08) is read before the call.
        out.AddDamageEntry(equip->m_ID, equip->GetHitPoints(),
                             DamageEntry::SubObjFate::NONE);
    }

    // Same pass over the arch groups at CEqObj+0x144.
    ArchGrpTraverser groups;
    for (;;) {
        ArchGroup* const group = owner->m_ArchGroups.Traverse(groups);
        if (group == nullptr)
            break;

        if (!(group->GetRelativeHealth() < statusCeiling))
            continue;

        out.AddDamageEntry(group->GetID(), group->GetHitPoints(),
                             DamageEntry::SubObjFate::NONE);
    }
}

// ---------------------------------------------------------------------------
// EqObj -- .text:06ce6620
// ---------------------------------------------------------------------------

// .text:06ce6620. List heads +0x60 m_DockQueue, +0x70 ServerEquips, +0x7c Fuses
// (node sizes 0x10 / 0xc / 0x44); +0x6c m_CargoDecayTimer, +0x88 m_DeathFuseLit.
// Vtables .rdata:06d65244 / 06d651c4 / 06d651b8.
CSrvEqObj::CSrvEqObj()
    : m_CargoDecayTimer(0.0f)
    , m_DeathFuseLit(0)
{
}

// .text:06ce6710 (behind the deleting dtor .text:06ce66e0). EqObj's vtables go
// back in first, so ClearServerEquip is EqObj's own. Members (Fuses,
// ServerEquips, m_DockQueue) are then destroyed in reverse declaration order.
CSrvEqObj::~CSrvEqObj()
{
    m_DockQueue.clear();
    ClearServerEquip();
}

// Retail FUN_06ce6870 (RET 0), the (& 0x103) narrowing both cargo paths use.
CEqObj* CSrvGameObject::Ceqobj() const
{
    CObject* obj = Cobj();
    if (obj == nullptr)
        return nullptr;
    // Retail's own narrowing test on this family is the m_ObjectClass mask, not
    // RTTI: Ship::create checks (m_ObjectClass & 0x503) == 0x503, Loot::create
    // (m_ObjectClass & 0x803) == 0x803. Everything CEqObj-derived carries 0x103.
    if (!IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
        return nullptr;
    return static_cast<CEqObj*>(obj);
}

// ---------------------------------------------------------------------------
// EqObj helpers shared by the damage / loot slots below.
// ---------------------------------------------------------------------------

// The "is this object a connected player's CURRENT ship" test retail inlines at
// every difficulty-scale site (DamageHull / _equip / _shield / _group /
// _power): get_id() first, then CSimple+0xb4 through the (m_ObjectClass & 3) guard
// (its null dereferenced, as in retail), PlayerDB::is_valid inlined, then
// PlayerData+0x3e4 against the id. Null when any of them fails.
PlayerData* CSrvEqObj::PlayerOfShip() const
{
    unsigned int const id = GetID();
    unsigned int const owner = Csimple()->m_OwnerPlayer;
    if (!g_Players.IsValid(owner))
        return nullptr;
    PlayerData& data = g_Players[owner];
    if (data.GetShipObjectID() != id)
        return nullptr;
    return &data;
}

// Retail's inlined CSolar narrowing ((m_ObjectClass & 0x303) == 0x303) at the
// loot-visit sites. Null for everything that is not a solar.
CSolar* CSrvEqObj::AsSolar() const
{
    CObject* const raw = Cobj();
    if (raw == nullptr)
        return nullptr;
    if (!IsObjectClass(raw, CObject::CLASS_SOLAR))
        return nullptr;
    return static_cast<CSolar*>(raw);
}

// The ServerEquip listening to Equip (inlined walk of ServerEquips in retail).
// End of list -> nullptr and the "not found" flag; retail tells the two apart
// only by the jump taken.
static bool EqObj_FindServerEquip(std::list<CServerEquip*>& serverEquips, CEquip const* equip,
                                  CServerEquip*& out)
{
    for (std::list<CServerEquip*>::iterator it = serverEquips.begin(); it != serverEquips.end(); ++it)
    {
        if ((*it)->m_Equip == equip)
        {
            out = *it;
            return true;
        }
    }
    out = nullptr;
    return false;
}

// IObjAffect slot 13 (+0x34) -- FUN_06ce68a0.
// Every requested equip is looked up and handed to its ServerEquip, which retail
// calls as a SrvLauncher through slots 3/4/5 whatever it really is. Unguided
// guns that fired are collected and announced in one NotifyFireWeapon.
int CSrvEqObj::FireWeapons(unsigned short const* equipIDs, unsigned count, Vector const* targetPos,
                   int sourceClient)
{
    if (m_OwnerSystem == nullptr)
        return -5;
    if (IsDestroyed())
        return -5;

    std::vector<unsigned short> fired;
    int result = 0;
    CSimple* lockTarget = nullptr;
    unsigned short lockSubID = SUBOBJ_ID_NONE;

    for (unsigned index = 0; index < count; ++index)
    {
        // No null test on ceqobj().
        CEquip* const found = Ceqobj()->m_EquipManager.FindByID(equipIDs[index]);

        CServerEquip* listener = nullptr;
        if (!EqObj_FindServerEquip(m_ServerEquips, found, listener) || listener == nullptr)
        {
            result = -2;
            continue;
        }

        CEquip* const equip = listener->m_Equip;
        if (equip == nullptr)
            continue;
        // Retail (06ce6ad0) calls the listener's slot 5 as a SrvLauncher whatever it is; a
        // tractor, thruster or repair droid has no such slot. The port answers a non-launcher
        // like an id it does not find.
        if (CELauncher::Cast(equip) == nullptr)
        {
            result = -2;
            continue;
        }

        CSrvLauncher* const launcher = static_cast<CSrvLauncher*>(listener);
        bool firedFlag;
        if (sourceClient != -1 && sourceClient != 0)
        {
            // A client's shot.
            firedFlag = launcher->FireUnchecked(*targetPos);
        }
        else
        {
            // CELauncher::cast is not null-tested. With an aim point and a
            // projectile without ForceGunOri (+0x79), fire at it.
            CELauncher* const cast = CELauncher::Cast(equip);
            if (targetPos != nullptr &&
                !static_cast<Archetype::CProjectileArchetype const*>(cast->m_Projectile)->m_ForceGunOri)
            {
                firedFlag = launcher->Fire(*targetPos);
            }
            else
            {
                // Its answer is not read.
                launcher->FireForward(sourceClient);
                continue;
            }
        }

        // Only a gun that fired an unguided munition is collected.
        if (!firedFlag)
            continue;
        CEGun* const gun = CEGun::Cast(equip);
        if (gun == nullptr)
            continue;
        if (gun->MunitionArch()->m_Seeker != Archetype::CMunitionArchetype::SEEKER_NONE)
            continue;

        fired.insert(fired.end(), 1, gun->m_ID);

        // The first gun with a target supplies it.
        if (lockTarget == nullptr)
            gun->GetTarget(lockTarget, lockSubID);
    }

    if (fired.empty())
        return result;

    // Read without a null test.
    Vector aim = *targetPos;

    // Outside single player with a lock target, the aim point goes into the
    // target's frame (InverseTransform).
    if (!SinglePlayer() && lockTarget != nullptr)
    {
        Transform const targetXform = *reinterpret_cast<Transform const*>(&lockTarget->m_Orientation);
        Vector local;
        Server_MathEngine()->InverseTransform(local, targetXform, *targetPos);
        aim = local;
    }

    unsigned int const objID = GetID();
    m_OwnerSystem->NotifyFireWeapon(objID, fired, aim, sourceClient);   // FUN_06d0e2e0

    return result;
}

// IObjRW::cobject() under the (m_ObjectClass & 0x803) == 0x803 test -- the loot
// narrowing both tractor slots inline. Null when it is not loot.
static CLoot* EqObj_LootOf(IObjRW* obj)
{
    CObject const* const raw = obj->Cobject();
    if (raw == nullptr)
        return nullptr;
    if (!IsObjectClass(raw, CObject::CLASS_LOOT))
        return nullptr;
    return const_cast<CLoot*>(static_cast<CLoot const*>(raw));
}

// IObjAffect slot 16 (+0x40) -- FUN_06ce6ba0.
int CSrvEqObj::TractorSingle(unsigned short const* equipID, IObjRW* target, int sourceClient)
{
    if (m_OwnerSystem == nullptr)
        return -5;
    if (IsDestroyed())
        return -5;

    if (target == nullptr)
        return -4;

    // An AI request (-1) is treated as the server's own (0).
    int result = 0;
    if (sourceClient == -1)
        sourceClient = 0;

    // Single player lets a client's request straight through to the broadcast;
    // otherwise the tractor is driven here.
    if (!SinglePlayer() || sourceClient == 0)
    {
        CEquip* const found = Ceqobj()->m_EquipManager.FindByID(*equipID);
        if (found == nullptr)
        {
            result = -2;
        }
        else
        {
            // Retail does not cast the equip to CETractor; any refusal is -5.
            if (static_cast<CETractor*>(found)->AddTarget(EqObj_LootOf(target)) != TRACTOR_OK)
                result = -5;
        }

        // The server's own request stops here unless the tractor took.
        if (sourceClient == 0 && result != 0)
            return result;
    }

    TractorObjectsInfo info;
    info.objectID = GetID();
    info.tractorEquipID = *equipID;
    info.targetIDs.insert(info.targetIDs.end(), 1, target->GetID());

    unsigned int const skipPlayerID = (unsigned int)sourceClient;
    m_OwnerSystem->SendTractorObjects(skipPlayerID, info);   // FUN_06d0e7a0

    return result;
}

// IObjAffect slot 15 (+0x3c) -- FUN_06ce6d80.
int CSrvEqObj::TractorAll(unsigned short const* equipID, std::vector<IObjRW*> const& targets,
                   int sourceClient)
{
    if (m_OwnerSystem == nullptr)
        return -5;
    if (IsDestroyed())
        return -5;

    int result = 0;
    if (sourceClient == -1)
        sourceClient = 0;

    if (!SinglePlayer() || sourceClient == 0)
    {
        CETractor* const tractor = CETractor::Cast(Ceqobj()->m_EquipManager.FindByID(*equipID));
        if (tractor == nullptr)
        {
            result = -2;
        }
        else
        {
            // Every non-null target through AddTarget; none taken: -4.
            int took = 0;
            for (std::vector<IObjRW*>::const_iterator it = targets.begin(); it != targets.end(); ++it)
            {
                if (*it == nullptr)
                    continue;
                if (tractor->AddTarget(EqObj_LootOf(*it)) == TRACTOR_OK)
                    ++took;
            }
            if (took == 0)
                result = -4;
        }

        if (sourceClient == 0 && result != 0)
            return result;
    }

    // Here without a null test on the targets.
    TractorObjectsInfo info;
    info.objectID = GetID();
    info.tractorEquipID = *equipID;
    for (std::vector<IObjRW*>::const_iterator it = targets.begin(); it != targets.end(); ++it)
        info.targetIDs.insert(info.targetIDs.end(), 1, (*it)->GetID());

    unsigned int const skipPlayerID = (unsigned int)sourceClient;
    m_OwnerSystem->SendTractorObjects(skipPlayerID, info);

    return result;
}

// IObjAffect slot 17 (+0x44) -- LAB_06ce6f60.
int CSrvEqObj::SetGunTarget(unsigned short const* equipID, IObjRW* target, unsigned short subTarget,
                   int sourceClient)
{
    if (m_OwnerSystem == nullptr)
        return -5;
    if (IsDestroyed())
        return -5;

    int result = 0;
    if (sourceClient == -1)
        sourceClient = 0;

    bool changed = false;
    if (!SinglePlayer() || sourceClient == 0)
    {
        CEquip* const found = Ceqobj()->m_EquipManager.FindByID(*equipID);
        if (found == nullptr || found->IsDestroyed())
        {
            result = -2;
        }
        else
        {
            CEGun* const gun = CEGun::Cast(found);
            if (gun == nullptr)
            {
                result = -4;
            }
            else
            {
                CSimple* simple = nullptr;
                if (target != nullptr)
                {
                    CObject const* const raw = target->Cobject();
                    if (raw != nullptr && IsObjectClass(raw, CObject::CLASS_SIMPLE))
                        simple = const_cast<CSimple*>(static_cast<CSimple const*>(raw));
                }
                changed = gun->SetTarget(simple, subTarget);
            }
        }

        // The server's own request is only told when the target really
        // changed and nothing failed.
        if (sourceClient == 0 && (!changed || result != 0))
            return result;
    }

    unsigned int const objID = GetID();
    m_OwnerSystem->NotifySetTarget(objID, *equipID, target, subTarget, sourceClient);   // FUN_06d0e670
    return result;
}

// IObjAffect slot 19 (+0x4c) -- LAB_06ce70b0.
int CSrvEqObj::ToggleItem(unsigned short const* equipID, bool activate, int sourceClient)
{
    if (m_OwnerSystem == nullptr)
        return -5;
    if (IsDestroyed())
        return -5;

    int result = 0;
    if (sourceClient == -1)
        sourceClient = 0;

    bool changed = false;
    if (!SinglePlayer() || sourceClient == 0)
    {
        CEquip* const found = Ceqobj()->m_EquipManager.FindByID(*equipID);
        if (found == nullptr || found->IsDestroyed())
        {
            result = -2;
        }
        else
        {
            bool refused = false;
            // Switching an engine (type 0x20000) off is refused (-5) while the
            // ship strafes or has a thruster on; the CShip narrowing is used
            // without a null test.
            if (!activate && found->m_Type == EQUIP_TYPE_ENGINE)
            {
                CObject* const raw = Cobj();
                CShip* ship = ObjectCast<CShip>(raw, CObject::CLASS_SHIP);
                if (ship->GetStrafeDir() != 0 || ship->AnyThrustersOn())
                {
                    result = -5;
                    refused = true;
                }
            }

            if (!refused && found->IsActive() != activate)
            {
                found->Activate(activate);
                changed = true;
            }
        }

        if (sourceClient == 0 && (!changed || result != 0))
            return result;
    }

    unsigned int const objID = GetID();
    m_OwnerSystem->NotifyActivateEquip(objID, *equipID, activate, sourceClient);   // FUN_06d0e500
    return result;
}

// IObjAffect slot 22 (+0x58) -- LAB_06ce7210. SourceClient is not read.
int CSrvEqObj::UseItem(unsigned short equipID, unsigned count, int sourceClient)
{
    (void)sourceClient;

    if (m_OwnerSystem == nullptr)
        return -5;
    if (IsDestroyed())
        return -5;

    // The answer for an item that is neither kind.
    int result = -5;

    CECargo* const cargo = CECargo::Cast(Ceqobj()->m_EquipManager.FindByID(equipID));
    if (cargo == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", "E:\\FL\\Scratch\\Source\\Server\\Space\\EqObj.cpp",
              0x18c, "EqObj::use_item() couldn't find target item on Client request.");
        return -2;
    }

    // At most the stack's own count (unsigned).
    unsigned used = count;
    if (cargo->m_Count < used)
        used = cargo->m_Count;

    // Repair kits and shield batteries each answer how many they used; only a
    // positive number is success.
    int const classType = (int)cargo->m_Arch->GetClassType();
    int taken;
    if (classType == Archetype::A_CLASS_REPAIR_KIT)
    {
        taken = UseRepairKits(equipID, static_cast<Archetype::CRepairKitArchetype const*>(cargo->m_Arch),
                                (int)used);
    }
    else if (classType == Archetype::A_CLASS_SHIELD_BATTERY)
    {
        taken = UseShieldBatteries(equipID,
                                     static_cast<Archetype::CShieldBatteryArchetype const*>(cargo->m_Arch),
                                     (int)used);
    }
    else
    {
        return result;
    }
    result = taken > 0 ? 0 : -5;
    if (result != 0)
        return result;

    cargo->RemoveFromStack((unsigned)taken);
    m_OwnerSystem->UseItem(this, equipID, taken);   // FUN_06d0efe0
    return result;
}

// FUN_06ce7350.
int CSrvEqObj::UseRepairKits(unsigned short equipID, Archetype::CRepairKitArchetype const* kit, int count)
{
    (void)equipID;

    // Retail builds a DamageList (cause 0x12) that nothing ever fills and only
    // destroys on the way out.
    DamageList unused;
    unused.m_Count = 0;
    unused.m_Destroyed = false;
    unused.m_Cause = DamageCause::REPAIR_KIT;
    unused.m_InflictorID = 0;
    unused.m_InflictorOwner = 0;
    (void)unused;

    int taken = 0;

    // Only a hull below full health is mended.
    unsigned short subID = SUBOBJ_ID_NONE;
    if (Ceqobj()->GetRelativeHealth() < 1.0f)
        subID = SUBOBJ_ID_ROOT;
    if (subID == SUBOBJ_ID_NONE)
        return taken;

    // The list that is applied: cause 0x12, this object as inflictor, its
    // OwnerPlayer (guarded CSimple, no null test) as the owner.
    DamageList damage;
    damage.m_Count = 0;
    damage.m_Destroyed = false;
    damage.m_Cause = DamageCause::REPAIR_KIT;
    damage.m_InflictorID = GetID();
    damage.m_InflictorOwner = Csimple()->m_OwnerPlayer;

    // The hull's own points through CSimple, any other sub-object through
    // CEqObj vt +0xe4 / +0xec.
    float hitPts;
    float maxHitPts;
    if (subID == SUBOBJ_ID_ROOT)
    {
        hitPts = Ceqobj()->GetHitPts();
        maxHitPts = Ceqobj()->GetMaxHitPts();
    }
    else
    {
        Ceqobj()->GetSubObjHitPts(subID, hitPts);
        Ceqobj()->GetSubObjMaxHitPts(subID, maxHitPts);
    }

    // Kits needed = (max - hp) / Kit->HitPts on the x87 stack, truncated by
    // _ftol, rounded up when the remainder is above 0.05f.
    double const needed = ((double)maxHitPts - hitPts) / kit->m_HitPts;
    taken = (int)needed;
    if (needed - (double)taken > 0.05f)
        ++taken;

    // No more than asked (signed).
    if (count < taken)
        taken = count;

    if (taken <= 0)
        return taken;

    // Capped at the max (>= and unordered take the max).
    double const mended = (double)taken * kit->m_HitPts + hitPts;
    float newHitPts;
    if (mended < (double)maxHitPts)
        newHitPts = (float)mended;
    else
        newHitPts = maxHitPts;
    damage.AddDamageEntry(subID, newHitPts, DamageEntry::SubObjFate::NONE);
    ApplyDamageList(damage);

    return taken;
}

// FUN_06ce7630.
int CSrvEqObj::UseShieldBatteries(unsigned short equipID, Archetype::CShieldBatteryArchetype const* battery,
                                int count)
{
    (void)equipID;

    // Over the shields (type 0x100): the one with the lowest relative health
    // strictly below 1.0f whose max hit points are above 0.0f.
    EquipTraverser walk(EQUIP_TYPE_SHIELD);
    float lowest = 1.0f;
    CEquip* weakest = nullptr;
    for (;;)
    {
        CEquip* const equip = Ceqobj()->m_EquipManager.Traverse(walk);
        if (equip == nullptr)
            break;
        // Retail keeps a rounded copy but compares the unrounded ST0.
        double const relativeExact = equip->GetRelativeHealth();
        float const relative = (float)relativeExact;
        if (!(relativeExact < lowest))
            continue;
        if (!(equip->GetMaxHitPoints() > 0.0f))
            continue;
        lowest = relative;
        weakest = equip;
    }

    if (weakest == nullptr)
        return 0;

    // Cause 0x13, this object as inflictor, its OwnerPlayer (no null test) as
    // the owner.
    DamageList damage;
    damage.m_Count = 0;
    damage.m_Destroyed = false;
    damage.m_Cause = DamageCause::SHIELD_BATTERY;
    damage.m_InflictorID = GetID();
    damage.m_InflictorOwner = Csimple()->m_OwnerPlayer;

    float const hitPts = weakest->GetHitPoints();
    float const maxHitPts = weakest->GetMaxHitPoints();

    // The same count as the repair kits'.
    double const needed = ((double)maxHitPts - hitPts) / battery->m_HitPts;
    int taken = (int)needed;
    if (needed - (double)taken > 0.05f)
        ++taken;

    if (count < taken)
        taken = count;

    if (taken <= 0)
        return taken;

    // Charge the shield by its own id.
    double const charged = (double)taken * battery->m_HitPts + hitPts;
    float newHitPts;
    if (charged < (double)maxHitPts)
        newHitPts = (float)charged;
    else
        newHitPts = maxHitPts;
    damage.AddDamageEntry(weakest->m_ID, newHitPts, DamageEntry::SubObjFate::NONE);
    ApplyDamageList(damage);

    return taken;
}

// FUN_06ce7850: a tail jump to CEqObj vt +0xb4 through the (& 0x103)
// narrowing, no null test.
ObjActivateResult CSrvEqObj::Activate(bool on, unsigned int dockIndex)
{
    return Ceqobj()->Activate(on, dockIndex);
}

// FUN_06ce7880.
void CSrvEqObj::QueueDockRequest(int port, unsigned int shipID)
{
    DockRequest request;
    request.port = port;
    request.shipID = shipID;
    m_DockQueue.push_back(request);

    m_OwnerSystem->AddDockingSolar(this);   // FUN_06d0c6d0
}

// FUN_06ce78d0. Port < 0 (signed test) matches any port.
bool CSrvEqObj::DequeueDockRequest(int port, unsigned int shipID)
{
    for (std::list<DockRequest>::iterator it = m_DockQueue.begin(); it != m_DockQueue.end(); ++it)
    {
        if (it->shipID != shipID)
            continue;
        if (port >= 0 && it->port != port)
            continue;

        m_DockQueue.erase(it);

        m_OwnerSystem->RemoveDockingSolar(this);   // FUN_06d0c730
        return true;
    }

    // No match: the system is not told.
    return false;
}

// FUN_06ce7930 (Dt is not read). The dock-bay tick: every queued {port, ship}
// whose ship has reached the bay's docking sphere is handed on to the system,
// the rest wait.
void CSrvEqObj::ProcessDockQueue(float dt)
{
    (void)dt;

    // ceqobj() once, kept for the whole walk.
    CEqObj* const ce = Ceqobj();

    std::list<DockRequest>::iterator it = m_DockQueue.begin();
    while (it != m_DockQueue.end())
    {
        CSrvGameObject* const shipObj = m_OwnerSystem->FindObject(it->shipID, OBJ_SHIP_MASK);   // FUN_06d0c8d0
        if (shipObj == nullptr)
        {
            // The ship is gone.
            it = m_DockQueue.erase(it);
            m_OwnerSystem->RemoveDockingSolar(this);
            continue;
        }

        // Archetype::EqObj +0x88 array, 0x10-byte entries: Radius +0, Type +0xc.
        int const port = it->port;
        Archetype::CEqObjArchetype::DockingSphere const& sphere = ce->Eqobjarch()->m_DockingSpheres[port];

        Vector launchPos;
        Matrix launchOrient;
        ce->LaunchPos(launchPos, launchOrient, port);

        // The ship's "hpmount" hardpoint in object space, on its engine index.
        long hpHandle = 0;
        HardpointInfo hp;
        FindHardpointOS(shipObj->GetIndex(), "hpmount", hpHandle, hp);
        Transform hpXform;
        hpXform.rotation = hp.orient;
        hpXform.translation = hp.position;

        Transform const* const shipXform = DALib::g_Engine->GetInstanceTransform(shipObj->GetIndex());

        Transform mounted;
        Server_MathEngine()->MulTransform(mounted, *shipXform, hpXform);
        // FUN_06ce7c30, a 12-dword copy.
        Transform const copy = mounted;

        // The mount point relative to the launch position.
        Vector const delta = { copy.translation.x - launchPos.x,
                               copy.translation.y - launchPos.y,
                               copy.translation.z - launchPos.z };

        // Both sides stay on the x87 stack, so both are doubles here; <= and
        // unordered keep the ship queued.
        double const distSq = ((double)delta.y * delta.y + (double)delta.z * delta.z) +
                              (double)delta.x * delta.x;
        if (!((double)sphere.radius * sphere.radius > distSq))
        {
            ++it;
            continue;
        }

        // This bay's own type bits.
        unsigned int const bits = GetTypeBits();
        if (bits == (bits & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE)))
        {
            m_OwnerSystem->CompleteDock(shipObj, this);   // FUN_06d0c970
        }
        else if ((bits & OBJ_JUMP_HOLE) != 0)
        {
            m_OwnerSystem->CompleteDock(shipObj, this);
        }
        else
        {
            // Mooring points 3/4/5 are not a landing (FUN_06d0d370). The CEqObj
            // is re-narrowed from the raw Object here.
            bool land = true;
            if (sphere.type == TERM_MOOR_SMALL || sphere.type == TERM_MOOR_MEDIUM || sphere.type == TERM_MOOR_LARGE)
                land = false;
            CEqObj* const bay = Ceqobj();
            m_OwnerSystem->QueueDock(shipObj, this, &bay->m_DockingPointBaseID, &land);
        }

        it = m_DockQueue.erase(it);
        m_OwnerSystem->RemoveDockingSolar(this);
    }
}

// FUN_06ce7c50.
bool CSrvEqObj::IsShipQueued(unsigned int shipID) const
{
    for (std::list<DockRequest>::const_iterator it = m_DockQueue.begin(); it != m_DockQueue.end(); ++it)
    {
        if (it->shipID == shipID)
            return true;
    }
    return false;
}

// +0x15c -- .text:06ce7c80.
void CSrvEqObj::DestroyNotify()
{
    // StarSystem FUN_06d0c730(this), once per m_DockQueue entry.
    for (std::list<DockRequest>::iterator it = m_DockQueue.begin(); it != m_DockQueue.end(); ++it)
        m_OwnerSystem->RemoveDockingSolar(this);

    // Unless a player's object in single player.
    if (!(SinglePlayer() && Csimple()->m_OwnerPlayer != 0))
        Ceqobj()->Disconnect(static_cast<IObjRW*>(this));

    CSrvGameObject::DestroyNotify();
}

// +0x1bc -- .text:06ce7d00.
void CSrvEqObj::CheckFuses()
{
    RebuildServerEquip();                                        // vt +0x1dc

    // The archetype's fuse list (Archetype::EqObj +0x74): hull hit points <=
    // value2 (unordered skips) lights the fuse at Value1.
    CEqObj* const ce = Ceqobj();
    std::vector<Archetype::GroupFuse> const& archFuses = *ce->Eqobjarch()->m_Fuses;
    for (std::vector<Archetype::GroupFuse>::const_iterator it = archFuses.begin();
         it != archFuses.end(); ++it)
    {
        if (ce->GetHitPts() > it->value2)
            continue;
        LightFuse(0, it->fuse, SUBOBJ_ID_ROOT, it->value1, -1.0f); // vt +0x1e4
    }

    // Every arch group's own FuseIgnitions, same test on the group's hit
    // points, sub-object = the group's id.
    ArchGrpTraverser walk;
    ArchGroupManager& groups = ce->m_ArchGroups;
    for (ArchGroup* group = groups.Traverse(walk); group != nullptr; group = groups.Traverse(walk))
    {
        std::vector<Archetype::GroupFuse> const& groupFuses = *group->FuseIgnitions().items;
        for (std::vector<Archetype::GroupFuse>::const_iterator it = groupFuses.begin();
             it != groupFuses.end(); ++it)
        {
            if (group->GetHitPoints() > it->value2)
                continue;
            LightFuse(0, it->fuse, group->m_Arch->id, it->value1, -1.0f);
        }
    }
}

// FUN_06ce7e20.
bool CSrvEqObj::Update(float dt)
{
    // Direct call to GameObject's gate (FUN_06cee9e0).
    if (!CSrvGameObject::Update(dt))
        return false;

    // Weapons-offline repair pass, only while CEqObj+0x15c is set (ceqobj() is
    // dereferenced without a null test).
    if (Ceqobj()->m_WeaponsOffline)
    {
        double const now = Timing::Read();
        DamageList repair;
        repair.m_Cause = DamageCause::WEAPON_RECOVERY;

        // Relative health <= 0 (unordered skips) and more than 60 s
        // (DAT_06d65530, double) since the last damage: root back to max.
        if (!(Ceqobj()->GetRelativeHealth() > 0.0) &&
            (now - m_LastDamageTime) > 60.0)
        {
            repair.AddDamageEntry(SUBOBJ_ID_ROOT, Ceqobj()->GetMaxHitPts(),
                                    DamageEntry::SubObjFate::NONE);
        }

        // Every disabled launcher not hit for more than 60 s gets its max hit
        // points back.
        for (std::list<CServerEquip*>::iterator it = m_ServerEquips.begin();
             it != m_ServerEquips.end(); ++it)
        {
            CEquip* const equip = (*it)->m_Equip;
            if (CELauncher::Cast(equip) == nullptr)
                continue;
            if (!equip->IsDisabled())
                continue;
            double const since = now - static_cast<CSrvLauncher*>(*it)->m_LastDamageTime;
            if (!(since > 60.0))
                continue;
            repair.AddDamageEntry(equip->m_ID, equip->GetMaxHitPoints(), DamageEntry::SubObjFate::NONE);
        }

        if (repair.m_Count != 0)
            ApplyDamageList(repair);
    }

    ProcessDockQueue(dt);                               // FUN_06ce7930

    for (std::list<CServerEquip*>::iterator it = m_ServerEquips.begin();
         it != m_ServerEquips.end(); ++it)
        (*it)->Update(dt);

    // 1.0f is DAT_06d651a4.
    m_CargoDecayTimer = dt + m_CargoDecayTimer;
    if (m_CargoDecayTimer > 1.0f)
    {
        DecayCargo(m_CargoDecayTimer);                     // vt +0x24c
        m_CargoDecayTimer = 0.0f;
    }

    for (std::list<CServerFuse>::iterator it = m_Fuses.begin(); it != m_Fuses.end(); ++it)
        it->Burn(dt);

    return !IsDestroyed();
}

// +0x158 -- .text:06ce8080.
bool CSrvEqObj::Destroy(int kind, unsigned int objID)
{
    // The first destroy only: latch +0x88.
    if (!m_DeathFuseLit)
    {
        m_DeathFuseLit = 1;

        if (Csimple()->m_OwnerPlayer == 0)
        {
            // An AI object killed outright (kind 1) first gets its death fuse,
            // if the controller hands out a lifetime.
            if (kind == DESTROY_FUSE)
            {
                // Controller event 0x38.
                DeathFuseEvent ev;
                ev.systemID = 0;
                ev.objID = 0;
                ev.objType = 0;
                ev.lifetime = 0.0f;
                ev.systemID = m_OwnerSystem->m_SystemInfo->m_NicknameID;     // FUN_06d06cd0
                ev.objID = GetID();                                    // vt +0x20
                GetType(ev.objType);                                   // vt +0x88
                Server_ControllerDispatch(0, pub::Controller::Message::DEATH_FUSE_LIT, &ev);

                if (ev.lifetime > 0.0f && LightFuse(objID, g_DeathCommFuse, SUBOBJ_ID_NONE, 0.0f, ev.lifetime))
                {
                    // Behavior manager event 7 with the own id (no null test
                    // on ceqobj()).
                    IBehaviorManager* const behavior = Ceqobj()->GetBehaviorInterface();
                    if (behavior != nullptr)
                    {
                        unsigned int selfID = GetID();
                        BehaviorManagerEvent event;
                        event.type = BehaviorManagerEvent::EVENT_OBJECT_DYING;
                        event.data = &selfID;
                        behavior->OnEvent(&event);
                    }

                    // Once per m_DockQueue entry.
                    for (std::list<DockRequest>::iterator it = m_DockQueue.begin();
                         it != m_DockQueue.end(); ++it)
                        m_OwnerSystem->RemoveDockingSolar(this);

                    Ceqobj()->Disconnect(static_cast<IObjRW*>(this));
                    // Not destroyed yet: the fuse will do it.
                    return false;
                }
            }
        }
        else if (!SinglePlayer() && kind == DESTROY_FUSE && IsPlayer())
        {
            // A player's ship died in multiplayer: control message 0x14 with the
            // player's id to every active player (FUN_06d19110), counted in
            // ServerStats+0x10.
            Server_BroadcastGroupControl(GROUP_MSG_PLAYER_DIED, OwnerPlayer());
            ++g_ServerStats.playerDeathCount;
        }
    }

    Csimple()->SetHitPts(0.0f);

    // Controller event 0x39.
    ObjectDestroyedEvent ev;
    ev.objID = GetID();
    ev.killerID = objID;
    ev.systemID = m_OwnerSystem->m_SystemInfo->m_NicknameID;
    ev.ownerPlayer = Csimple()->m_OwnerPlayer;
    ev.kind = kind;
    ev.position = GetPosition();                                  // vt +0x00
    if (kind == DESTROY_FUSE)
        CollectDroppableEquip(ev.droppedEquip);                  // vt +0x1f4
    Server_ControllerDispatch(0, pub::Controller::Message::OBJECT_DESTROYED, &ev);

    m_OwnerSystem->OnObjectDestroyed(this, kind);                  // FUN_06d0b160
    DestroyNotify();                                              // vt +0x15c

    if (kind == DESTROY_FUSE)
    {
        Explode();                                                 // vt +0x1f0
        if (SinglePlayer() || Csimple()->m_OwnerPlayer == 0)
            DropLoot(ev.droppedEquip);                            // vt +0x1f8
    }
    return true;
}

// FUN_06ce83c0 (only caller EqObj::destroy): CSimple+0xb4 through the
// (m_ObjectClass & 3) guard; retail dereferences the null the guard produces.
unsigned int CSrvEqObj::OwnerPlayer() const
{
    return Csimple()->m_OwnerPlayer;
}

// +0x1f0 -- .text:06ce8400.
void CSrvEqObj::Explode()
{
    IDString const& explosionArch = Ceqobj()->m_Archetype->m_ExplosionArch;
    if (explosionArch.IsEmpty())
        return;

    Archetype::Explosion const* const blast = Archetype::GetExplosion(explosionArch);
    if (blast == nullptr)
        return;

    // Every test is against DOUBLE 0.0001 (DAT_06d65190): the radius must
    // exceed it, and so must one of impulse / hull damage / energy damage.
    if (!((double)blast->m_Radius > 0.0001))
        return;
    if (!((double)blast->m_Impulse > 0.0001) &&
        !((double)blast->m_HullDamage > 0.0001) &&
        !((double)blast->m_EnergyDamage > 0.0001))
        return;

    ExplosionDamageEvent event;
    event.explodingObjID = 0;
    event.inflictorID = 0;
    event.cause = DamageCause::EXPLOSION;
    event.explosion = nullptr;
    event.skipCollisionGroup = nullptr;
    event.explodingObjID = GetID();
    event.inflictorID = GetID();
    event.cause = DamageCause::EXPLOSION;
    event.position = GetPosition();
    event.explosion = blast;
    event.skipCollisionGroup = PhySys::GetCollisionGroup(m_Object);

    m_OwnerSystem->Explode(event);   // FUN_06d0b260
}

// +0x1f4 -- .text:06ce8510.
void CSrvEqObj::CollectDroppableEquip(std::vector<EquipDesc>& out)
{
    // One EquipDesc for the whole walk (GetEquipDesc refills it).
    EquipDesc desc;
    EquipTraverser walk;
    for (;;)
    {
        // ceqobj() re-narrowed every iteration.
        CEquip* const equip = Ceqobj()->m_EquipManager.Traverse(walk);
        if (equip == nullptr)
            break;
        if (equip->IsDestroyed())
            continue;
        if (equip->m_Type == EQUIP_TYPE_CARGO_POD)                                  // cargo pods stay
            continue;
        if (!equip->IsLootable())
            continue;
        if (!equip->GetEquipDesc(desc))
            continue;
        out.push_back(desc);
    }
}

// +0x1f8 -- .text:06ce8760.
void CSrvEqObj::DropLoot(std::vector<EquipDesc> const& descs)
{
    std::vector<FLootRecord> loot;
    if (!descs.empty())
        loot.reserve(descs.size());

    // BuildLoot (vt +0x244) per desc while fewer than six records' worth were
    // produced.
    int total = 0;
    for (std::vector<EquipDesc>::const_iterator it = descs.begin(); it != descs.end(); ++it)
    {
        if (total >= 6)
            break;
        total += BuildLoot(*it, loot);
    }

    // StarSystem FUN_06d08a40, mode 2.
    if (!loot.empty())
        m_OwnerSystem->CreateLoot(GetID(), 2, loot.data(), (int)loot.size());
}

// +0x1dc -- .text:06ce88d0.
void CSrvEqObj::RebuildServerEquip()
{
    ClearServerEquip();                                          // vt +0x1e0
    EquipTraverser walk;
    for (;;)
    {
        // ceqobj() re-narrowed every iteration.
        CEquip* const equip = Ceqobj()->m_EquipManager.Traverse(walk);
        if (equip == nullptr)
            break;
        CreateServerEquip(equip->m_ID);                            // FUN_06ce8990
    }
}

// +0x1e0 -- .text:06ce8930.
void CSrvEqObj::ClearServerEquip()
{
    for (std::list<CServerEquip*>::iterator it = m_ServerEquips.begin(); it != m_ServerEquips.end(); ++it)
    {
        if (*it != nullptr)
            delete *it;
        *it = nullptr;
    }
    m_ServerEquips.clear();
}

// FUN_06ce8990.
void CSrvEqObj::CreateServerEquip(unsigned short equipID)
{
    // No null test on the equip.
    CEquip* const equip = Ceqobj()->m_EquipManager.FindByID(equipID);

    // One wrapper per type, pushed at the end of +0x70 (retail inlines the
    // constructors here).
    switch (equip->m_Type)
    {
    case EQUIP_TYPE_GUN:       // new(0x18), vt .rdata:06d655ac
        m_ServerEquips.push_back(new CSrvGun(equip, this));
        break;
    case EQUIP_TYPE_CM_DROPPER:       // new(0x18), vt .rdata:06d65590
        m_ServerEquips.push_back(new CSrvCounterMeasureDropper(equip, this));
        break;
    case EQUIP_TYPE_MINE_DROPPER:       // new(0x18), vt .rdata:06d65574
        m_ServerEquips.push_back(new CSrvMineDropper(equip, this));
        break;
    case EQUIP_TYPE_THRUSTER:      // new(0x0c), vt .rdata:06d65564
        m_ServerEquips.push_back(new CSrvThruster(equip, this));
        break;
    case EQUIP_TYPE_REPAIR_DROID:   // new(0x14)
        m_ServerEquips.push_back(new CSrvRepairDroid(equip, this));
        break;
    case EQUIP_TYPE_TRACTOR:   // new(0x0c), vt .rdata:06d65544
        m_ServerEquips.push_back(new CSrvTractor(equip, this));
        break;
    default:         // no wrapper
        break;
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
    ArchGroup* const group = Ceqobj()->m_ArchGroups.FindByName(name);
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
    ArchGroup* const group = Ceqobj()->m_ArchGroups.FindByName(name);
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
    CExternalEquip* const equip = ce->m_EquipManager.FindByHardpoint(name);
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
    CExternalEquip* const equip = ce->m_EquipManager.FindByHardpoint(name);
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
        CEquip* const equip = Ceqobj()->m_EquipManager.Traverse(walk);
        if (equip == nullptr)
            break;

        // A stack already held in a pod (CECargo+0x20) stays.
        if (static_cast<CECargo*>(equip)->m_CargoPod != nullptr)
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
            if (!g_Players[inflictor].ShouldQueueVisit(solar->m_ID, solar->GetVisitValue()))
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
            m_OwnerSystem->CreateLoot(GetID(), 2, loot.data(), (int)loot.size());

        // The stack itself is destroyed.
        out.AddDamageEntry(equip->m_ID, 0.0f, DamageEntry::SubObjFate::DESTROYED);

        // The visit is recorded (FUN_06d4b270), with the owner re-read.
        CSolar* const solarAgain = AsSolar();
        unsigned int const inflictorAgain = out.m_InflictorOwner;
        if (solarAgain != nullptr && g_Players.IsValid(inflictorAgain))
            g_Players[inflictorAgain].QueueVisit(solarAgain->m_ID, solarAgain->GetVisitValue());
    }
    return dumped;
}

// +0x1d8 -- .text:06ce91e0.
bool CSrvEqObj::DrainShields(DamageList& out)
{
    EquipTraverser walk(EQUIP_TYPE_SHIELD);
    for (;;)
    {
        CEquip* const equip = Ceqobj()->m_EquipManager.Traverse(walk);   // re-narrowed each pass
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
        ArchGroup* const group = Ceqobj()->m_ArchGroups.FindByID(hit.subObjID);
        if (group != nullptr)
            DamageGroup(group, hit.damage, damage);               // vt +0x218
        return;
    }

    if (!SubObjectID::IsEquipID(hit.subObjID))
        return;

    CEquip* const equip = Ceqobj()->m_EquipManager.FindByID(hit.subObjID);
    if (equip == nullptr)
        return;
    if (equip->m_Type == EQUIP_TYPE_SHIELD)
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
        ArchGroup* const group = ce->m_ArchGroups.FindByID(hit.subObjID);
        if (group == nullptr)
            return;
        DamageGroup(group, munition->m_HullDamage, damage);         // vt +0x218
    }
    else if (SubObjectID::IsEquipID(hit.subObjID))
    {
        CEquip* const equip = ce->m_EquipManager.FindByID(hit.subObjID);
        if (equip == nullptr)
            return;
        if (equip->m_Type == EQUIP_TYPE_SHIELD)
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

// The distance bands the four explosion passes share (each inlines it):
// R^2 = (float)(Radius * Radius), Inner = R^2 * 1/9 (DAT_06d655d0), Middle =
// R^2 * 4/9 (DAT_06d655d4). D (squared centre distance less the target's
// squared radius) is floored at 0, then D < Inner -> 3, D < Middle -> 2,
// D < R^2 -> 1, else 0 (out of reach). Retail keeps D on the x87 stack and
// never stores it, so it is a double here; each damage amount is likewise
// rounded to float once.
static int EqObj_ExplosionBand(double distance, float radiusSq, float middle, float inner)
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
    EquipManager const& equipment = ce->m_EquipManager;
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
    ArchGroupManager const& groupManager = ce->m_ArchGroups;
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
    if (ce->m_MaxPower < 0.0f)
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
    EquipManager const& equipment = ce->m_EquipManager;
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
    CECargo* const cargo = static_cast<CECargoPod*>(equip)->m_Cargo;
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
                out.AddDamageEntry(cargo->m_ID, 0.0f, DamageEntry::SubObjFate::DESTROYED);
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
                if (!g_Players[inflictor].ShouldQueueVisit(solar->m_ID, solar->GetVisitValue()))
                    refused = true;
            }

            if (!refused)
            {
                // Fate 4 asks the controller (event 0x13) and takes the desc it
                // hands back; fate 5 reads it.
                EquipDesc desc;
                if (fate == DamageEntry::SubObjFate::LOOT)
                {
                    EquipLootEvent event;
                    event.systemID = 0;
                    event.inflictorID = 0;
                    event.objID = 0;
                    event.cause = DamageCause::UNKNOWN;
                    event.systemID = m_OwnerSystem->m_SystemInfo->m_NicknameID;   // FUN_06d06cd0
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
                        m_OwnerSystem->CreateLoot(GetID(), mode, &record, 1);

                        // The visit recorded (FUN_06d4b270), owner re-read.
                        CSolar* const solarAgain = AsSolar();
                        unsigned int const inflictorAgain = out.m_InflictorOwner;
                        if (solarAgain != nullptr && g_Players.IsValid(inflictorAgain))
                            g_Players[inflictorAgain].QueueVisit(solarAgain->m_ID,
                                                                solarAgain->GetVisitValue());
                    }
                }
            }

            // The stack is always gone.
            out.AddDamageEntry(cargo->m_ID, 0.0f, DamageEntry::SubObjFate::DESTROYED);
        }
    }

    // The pod's own entry with the (possibly rewritten) fate.
    out.AddDamageEntry(equip->m_ID, 0.0f, fate);
}

// +0x224 -- .text:06ce9f70.
void CSrvEqObj::DestroyEquip(CEquip* equip, DamageEntry::SubObjFate fate, DamageList& out)
{
    if (equip->IsDestroyed())
        return;

    // A cargo pod goes through DestroyCargo.
    if (equip->m_Type == EQUIP_TYPE_CARGO_POD)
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
                if (!g_Players[inflictor].ShouldQueueVisit(solar->m_ID, solar->GetVisitValue()))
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
                    EquipLootEvent event;
                    event.systemID = 0;
                    event.inflictorID = 0;
                    event.objID = 0;
                    event.cause = DamageCause::UNKNOWN;
                    event.systemID = m_OwnerSystem->m_SystemInfo->m_NicknameID;   // FUN_06d06cd0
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
                            m_OwnerSystem->CreateLoot(GetID(), mode, &record, 1);
                        }
                    }
                    else
                    {
                        // Internal equipment becomes BuildLoot's records
                        // (mode 2).
                        std::vector<FLootRecord> loot;
                        if (BuildLoot(desc, loot) != 0)                   // vt +0x244
                            m_OwnerSystem->CreateLoot(GetID(), 2, loot.data(),
                                                     (int)loot.size());
                    }

                    // On both paths, whether or not a record was built, the
                    // visit is recorded.
                    CSolar* const solarAgain = AsSolar();
                    unsigned int const inflictorAgain = out.m_InflictorOwner;
                    if (solarAgain != nullptr && g_Players.IsValid(inflictorAgain))
                        g_Players[inflictorAgain].QueueVisit(solarAgain->m_ID,
                                                            solarAgain->GetVisitValue());
                }
            }
        }
    }

    out.AddDamageEntry(equip->m_ID, 0.0f, fate);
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
        CEquip* const armor = Ceqobj()->m_EquipManager.FindFirst(EQUIP_TYPE_ARMOR);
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
    float current = out.GetHitPtsLeft(equip->m_ID);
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
        if (CAttachedEquip::Cast(equip) != nullptr && Csimple()->m_OwnerPlayer != 0)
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
        out.AddDamageEntry(equip->m_ID, newHitPts, DamageEntry::SubObjFate::NONE);
        return false;
    }

    // Destroyed: separated, except a launcher of a weapons-offline object
    // (CEqObj+0x15c) outside single player, which keeps fate 0.
    DamageEntry::SubObjFate deathFate = DamageEntry::SubObjFate::SEPARATED;
    if (!SinglePlayer() && Ceqobj()->m_WeaponsOffline && CELauncher::Cast(equip) != nullptr)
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

    float current = out.GetHitPtsLeft(shield->m_ID);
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

    out.AddDamageEntry(shield->m_ID, newHitPts, DamageEntry::SubObjFate::NONE);

    // True when the change crosses the shield's m_OfflineThreshold (+0x74): from
    // above to strictly below, or from at/below (or unordered) to strictly
    // above. The new side is New / Max (0 for a zero Max).
    float const maximum = shield->GetMaxHitPoints();
    float const relNew = (maximum != 0.0f) ? newHitPts / maximum : 0.0f;
    float const threshold = shield->m_OfflineThreshold;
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
    if (group->m_State == ArchGroup::STATE_KILLED || group->m_State == ArchGroup::STATE_DESTROYED)
        return;

    // A group with hit points left (or unordered) is destroyed regardless; an
    // empty one only when the fate changes.
    float const hitPts = group->GetHitPoints();
    if (!(hitPts > 0.0f) && !(hitPts != hitPts) && group->m_Fate == (int)fate)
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

    out.AddDamageEntry(group->m_Arch->id, 0.0f, fate);
}

// +0x218 -- .text:06ceaa80.
bool CSrvEqObj::DamageGroup(ArchGroup* group, float damage, DamageList& out)
{
    if (damage == 0.0f)
        return false;
    // Killed (2) or destroyed (3) groups are done.
    if (group->m_State == ArchGroup::STATE_KILLED || group->m_State == ArchGroup::STATE_DESTROYED)
        return false;
    // Only a group with hit points above 0 (or unordered) takes damage.
    if (!(group->GetHitPoints() > 0.0f) && !(group->GetHitPoints() != group->GetHitPoints()))
        return false;

    unsigned short const groupID = group->m_Arch->id;
    float current = out.GetHitPtsLeft(groupID);
    if (current < 0.0f)
        current = group->GetHitPoints();
    float newHitPts = current;

    if (damage > 0.0f)
    {
        // Armour's hit_pts_scale (Arch+0x70) divides first; the quotient stays
        // on the FPU unrounded.
        double scaled = damage;
        CEquip* const armor = Ceqobj()->m_EquipManager.FindFirst(EQUIP_TYPE_ARMOR);
        if (armor != nullptr)
            scaled = (double)damage / static_cast<CEArmor*>(armor)->ArmorArch()->m_HitPtsScale;

        // An OWNED object's group then divides by
        // PLAYER_COLLISION_GROUP_HIT_PTS_SCALE (the only rounding to float) and,
        // on the owner's current ship, takes the difficulty scale. An unowned
        // object subtracts the unrounded quotient directly.
        double applied = scaled;
        if (Csimple()->m_OwnerPlayer != 0)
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
    EquipManager const& equipment = Ceqobj()->m_EquipManager;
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
    EquipManager const& equipment = ce->m_EquipManager;
    for (CEquip const* equip = equipment.Traverse(walk); equip != nullptr; equip = equipment.Traverse(walk))
    {
        // vt +0x64: CExternalEquip::GetParentConnector(false).
        long const parent = static_cast<CExternalEquip const*>(equip)->GetParentConnector(false);
        if (!group->IsInstInGroup(parent))
            continue;
        if (equip->m_Type == EQUIP_TYPE_LIGHT || equip->m_Type == EQUIP_TYPE_ATTACHED_FX)
            continue;
        DestroyEquip(const_cast<CEquip*>(equip), DamageEntry::SubObjFate::DESTROYED, out);   // vt +0x224
    }

    // Every OTHER group whose root instance lies in this one is destroyed too
    // (fate 1, without its own contents).
    ArchGrpTraverser groups;
    ArchGroupManager const& groupManager = ce->m_ArchGroups;
    for (ArchGroup const* child = groupManager.Traverse(groups); child != nullptr;
         child = groupManager.Traverse(groups))
    {
        if (group->m_Arch->id == child->m_Arch->id)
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
    if (ce->m_MaxPower <= 0.0f)
        return false;

    float current = out.GetHitPtsLeft(SUBOBJ_ID_POWER);
    if (current < 0.0f)
        current = ce->m_Power;                                       // +0x198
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
        float const maximum = ce->m_MaxPower;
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
            ce->m_EquipManager.CleanUp();
        }

        m_OwnerSystem->DamageObject(this, &damage);      // FUN_06d0b800
    }

    // A burning death fuse holds off causes below 0x10.
    if (damage.m_Destroyed &&
        !IsDamageBlocked(damage) &&                              // vt +0x1b8
        !(IsDeathFuseBurning() && (int)damage.m_Cause < 0x10) &&
        !IsDestroyed() &&                                         // vt +0x160
        !Ceqobj()->m_WeaponsOffline)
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

// The behavior-manager half of the four apply_*_entry slots: the controller
// event 0xd record, re-ordered, as behavior event 0. EquipType and
// CollisionGroupType are passed in because each site writes one of them from
// the event and zeroes the other with an immediate.
static void EqObj_NotifyBehaviorOfDamage(IBehaviorManager* behavior, SubObjDamageEvent const& ev,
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

// +0x234 -- .text:06ceb550.
void CSrvEqObj::ApplyRootEntry(DamageList const& damage, DamageEntry const& entry)
{
    CEqObj* const ce = Ceqobj();

    // Controller event 0xd.
    SubObjDamageEvent ev;
    ev.objID = 0;
    ev.systemID = 0;
    ev.inflictorID = 0;
    ev.equipType = EQUIP_TYPE_NONE;
    ev.collisionGroupType = Archetype::CollisionGroup::GROUP_TYPE_NONE;
    ev.cause = DamageCause::UNKNOWN;
    ev.damage = 0.0f;
    ev.relativeDamage = 0.0f;
    ev.relativeHealth = 0.0f;
    ev.systemID = m_OwnerSystem->m_SystemInfo->m_NicknameID;
    ev.inflictorID = damage.m_InflictorID;
    ev.objID = GetID();
    ev.cause = damage.m_Cause;
    ev.damage = ce->GetHitPts() - entry.m_HitPts;
    // Root::HitPts (+0x1c), no zero test.
    ev.relativeDamage = ev.damage / ce->m_Archetype->m_HitPts;
    ev.relativeHealth = entry.m_HitPts / ce->m_Archetype->m_HitPts;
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

    CEquip* const equip = ce->m_EquipManager.FindByID(entry.m_SubObjID);
    if (equip == nullptr || equip->IsDestroyed())
        return;

    // A live launcher stamps the time on its ServerEquip, found by a second
    // FindByID and a walk of the +0x70 list.
    if (equip->GetRelativeHealth() > 0.0 && CELauncher::Cast(equip) != nullptr)
    {
        CEquip* const again = Ceqobj()->m_EquipManager.FindByID(entry.m_SubObjID);
        for (std::list<CServerEquip*>::iterator it = m_ServerEquips.begin();
             it != m_ServerEquips.end(); ++it)
        {
            if ((*it)->m_Equip != again)
                continue;
            CSrvLauncher* const launcher = static_cast<CSrvLauncher*>(*it);
            if (launcher != nullptr)
                launcher->m_LastDamageTime = Timing::Read();
            break;
        }
    }

    // Controller event 0xd.
    SubObjDamageEvent ev;
    ev.objID = 0;
    ev.systemID = 0;
    ev.inflictorID = 0;
    ev.equipType = EQUIP_TYPE_NONE;
    ev.collisionGroupType = Archetype::CollisionGroup::GROUP_TYPE_NONE;
    ev.cause = DamageCause::UNKNOWN;
    ev.damage = 0.0f;
    ev.relativeDamage = 0.0f;
    ev.relativeHealth = 0.0f;
    ev.systemID = m_OwnerSystem->m_SystemInfo->m_NicknameID;
    ev.inflictorID = damage.m_InflictorID;
    ev.objID = GetID();
    ev.cause = damage.m_Cause;
    ev.equipType = (EquipType)equip->m_Type;   // CEquip::Type is unsigned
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
    if (equip->m_Type == EQUIP_TYPE_CARGO && static_cast<CECargo*>(equip)->m_Count > 1)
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
    ArchGroup* const group = ce->m_ArchGroups.FindByID(entry.m_SubObjID);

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
    SubObjDamageEvent ev;
    ev.objID = 0;
    ev.systemID = 0;
    ev.inflictorID = 0;
    ev.equipType = EQUIP_TYPE_NONE;
    ev.collisionGroupType = Archetype::CollisionGroup::GROUP_TYPE_NONE;
    ev.cause = DamageCause::UNKNOWN;
    ev.damage = 0.0f;
    ev.relativeDamage = 0.0f;
    ev.relativeHealth = 0.0f;
    ev.systemID = m_OwnerSystem->m_SystemInfo->m_NicknameID;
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
                    entry.m_HitPts, group->m_Arch->id, damage.m_InflictorID);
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
    SubObjDamageEvent ev;
    ev.objID = 0;
    ev.systemID = 0;
    ev.inflictorID = 0;
    ev.equipType = EQUIP_TYPE_NONE;
    ev.collisionGroupType = Archetype::CollisionGroup::GROUP_TYPE_NONE;
    ev.cause = DamageCause::UNKNOWN;
    ev.damage = 0.0f;
    ev.relativeDamage = 0.0f;
    ev.relativeHealth = 0.0f;
    ev.systemID = m_OwnerSystem->m_SystemInfo->m_NicknameID;
    ev.inflictorID = damage.m_InflictorID;
    ev.objID = GetID();
    ev.equipType = EQUIP_TYPE_POWER;
    ev.cause = damage.m_Cause;
    ev.damage = ce->m_Power - entry.m_HitPts;
    ev.relativeDamage = ev.damage / ce->m_MaxPower;
    ev.relativeHealth = entry.m_HitPts / ce->m_MaxPower;
    Server_ControllerDispatch(0, pub::Controller::Message::OBJECT_DAMAGED, &ev);

    EqObj_NotifyBehaviorOfDamage(ce->GetBehaviorInterface(), ev, ev.equipType,
                                 Archetype::CollisionGroup::GROUP_TYPE_NONE);

    ce->m_Power = entry.m_HitPts;
}

// +0x244 -- .text:06cebe80. The loot records one EquipDesc becomes; returns
// how many were appended.
int CSrvEqObj::BuildLoot(EquipDesc const& desc, std::vector<FLootRecord>& out)
{
    int built = 0;

    Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(desc.m_ArchID);
    if (arch == nullptr)
        return 0;

    // The contents are the equip itself at Health * its hit points; the loot
    // object is get_loot_appearance (Equipment slot 7) at ITS hit points.
    FLootRecord record;
    record.id = 0;
    record.arch = nullptr;
    record.hitPts = 0.0f;
    record.count = 0;
    record.markForPlayer = 0;
    record.nameID = 0;
    record.canAITractor = 1;
    record.mission = 0;
    record.contentsArch = arch;
    record.contentsHitPts = desc.m_Health * arch->m_HitPts;
    Archetype::CEquipmentArchetype* const appearance = arch->GetLootAppearance();
    record.arch = appearance;
    record.hitPts = appearance->m_HitPts;
    record.mission = desc.m_Mission ? 1 : 0;

    record.orientation = GetTransform().rotation;
    record.position = GetPosition();

    // Mounted equipment starts at its own centre: a cargo stack at its pod's
    // (CECargo+0x20), anything external at its own. Otherwise (not found, or
    // neither) the desc's hardpoint on this object.
    if (!desc.IsInternal())
    {
        bool placed = false;
        CEquip* const equip = Ceqobj()->m_EquipManager.FindByID(desc.m_ID);
        if (equip != nullptr)
        {
            CExternalEquip const* mounted = nullptr;
            if (equip->m_Type == EQUIP_TYPE_CARGO)
                mounted = static_cast<CExternalEquip const*>(static_cast<CECargo*>(equip)->m_CargoPod);
            else
                mounted = CExternalEquip::Cast(equip);
            if (mounted != nullptr)
            {
                mounted->GetCenterOfMass(record.position);
                placed = true;
            }
        }
        if (!placed)
            HardpointPosition(GetIndex(), desc.m_Hardpoint, &record.position, nullptr);
    }

    // Equipment+0x64 units_per_container.
    FLIDMaker* const maker = FLIDMaker::GetInstance();
    int remaining = desc.m_Count;
    int const perContainer = arch->m_UnitsPerContainer;
    if (remaining <= 0)
        return built;

    do
    {
        // At most six records unless it is a mission item.
        if (!desc.m_Mission && built > 5)
            return built;

        // AllocateObjectID is inlined in retail. min(remaining, per container)
        // is compared UNSIGNED.
        record.id = maker->AllocateObjectID();
        record.count = ((unsigned)remaining > (unsigned)perContainer)
                           ? perContainer
                           : remaining;

        record.velocity = GetVelocity();

        // A random push: Scale = rand() / 32768 (DAT_06d656b8, kept as a
        // double), a random unit vector times 2 * Scale (each component rounded
        // to float), times 15 (DAT_06d651a8), added.
        double const scale = (double)rand() * 3.0517578125e-05;
        Vector const direction = RandomOnUnitSphere();
        Vector const push = { (float)((scale + scale) * direction.x),
                              (float)((scale + scale) * direction.y),
                              (float)((scale + scale) * direction.z) };
        Vector const kick = { push.x * 15.0f, push.y * 15.0f, push.z * 15.0f };
        record.velocity.x = kick.x + record.velocity.x;
        record.velocity.y = record.velocity.y + kick.y;
        record.velocity.z = record.velocity.z + kick.z;

        // A random spin about the orientation's first and third columns:
        // A, B = rand() / 32768 * 0.8 - 0.4 (doubles DAT_06d656b0 / DAT_06d656a8,
        // each rounded to float); AngularVelocity = col0 * A + col2 * B.
        float const spinA = (float)((double)rand() * 3.0517578125e-05 *
                                               0.800000011920929 - 0.4000000059604645);
        float const col0X = record.orientation.e[0][0] * spinA;
        float const col0Y = record.orientation.e[1][0] * spinA;
        float const col0Z = record.orientation.e[2][0] * spinA;
        float const spinB = (float)((double)rand() * 3.0517578125e-05 *
                                               0.800000011920929 - 0.4000000059604645);
        // The x and y products stay on the x87 stack before the add; only z's
        // product is stored as float first.
        float const col2Z = record.orientation.e[2][2] * spinB;
        record.angularVelocity.x =
            (float)((double)record.orientation.e[0][2] * spinB + col0X);
        record.angularVelocity.y =
            (float)((double)record.orientation.e[1][2] * spinB + col0Y);
        record.angularVelocity.z = col2Z + col0Z;

        out.push_back(record);

        ++built;
        remaining -= record.count;
    } while (remaining > 0);

    return built;
}

// +0x248 -- .text:06cec260. One attached equip -> one loot record.
bool CSrvEqObj::BuildEquipLoot(CAttachedEquip const* equip, FLootRecord& out)
{
    out.id = FLIDMaker::GetInstance()->AllocateObjectID();
    out.arch = equip->m_Arch;
    float const hitPts = equip->GetHitPoints();
    out.hitPts = hitPts;

    if (equip->m_Type == EQUIP_TYPE_CARGO_POD)
    {
        // A cargo pod carries its stack.
        CECargo* const cargo = CECargoPod::Cast(equip)->m_Cargo;
        out.contentsArch = cargo->m_Arch;
        out.contentsHitPts = cargo->GetHitPoints();
        out.count = (int)cargo->m_Count;
    }
    else
    {
        out.contentsHitPts = hitPts;
        out.contentsArch = out.arch;
        out.count = 1;
    }

    // Retail then overwrites this with the engine's instance position.
    equip->GetCenterOfMass(out.position);

    // IEngine slots 36 (position) and 38 (orientation) on the root instance.
    long const instance = equip->GetRootIndex();
    Vector const* const position = DALib::g_Engine->GetInstancePosition(instance);
    out.position = *position;
    Matrix const* const orientation = DALib::g_Engine->GetInstanceOrientation(instance);
    out.orientation = *orientation;

    // Only the second out vector is used.
    Vector unused1;
    Vector impulse;
    Vector unused2;
    ComputeExplosiveImpulses(instance, unused1, impulse, unused2);

    // Scaled by child_impulse / mass (Attached +0x78 / Root +0x20).
    Archetype::CAttachedEquipmentArchetype const* const arch = equip->AttachedEquipArch();
    // The quotient stays on the x87 stack; each component is rounded once.
    double const impulseScale = (double)arch->m_ChildImpulse / equip->AttachedEquipArch()->m_Mass;
    impulse.x = (float)(impulse.x * impulseScale);
    impulse.y = (float)(impulse.y * impulseScale);
    impulse.z = (float)(impulse.z * impulseScale);

    // Doubles DAT_06d656d8 / DAT_06d656d0.
    double const jitter = (double)rand() * 3.0517578125e-05 * 0.5 + 0.75;
    impulse.x = (float)(jitter * impulse.x);
    impulse.y = (float)(jitter * impulse.y);
    impulse.z = (float)(jitter * impulse.z);

    equip->GetVelocity(out.velocity);
    out.velocity.x = impulse.x + out.velocity.x;
    out.velocity.y = impulse.y + out.velocity.y;
    out.velocity.z = impulse.z + out.velocity.z;

    // rand() order: the FIRST value goes to y, the second to x, the third to z.
    float const spinY = (float)rand() * 3.0517578125e-05f;
    float const spinX = (float)rand() * 3.0517578125e-05f;
    float const spinZ = (float)rand() * 3.0517578125e-05f;
    out.angularVelocity = {spinX, spinY, spinZ};

    // Normalised and scaled to rand() / 32768 * 3 + 2 (doubles DAT_06d656c8 /
    // DAT_06d656c0); one rounding of the factor.
    double const spin = (double)rand() * 3.0517578125e-05 * 3.0 + 2.0;
    double const length = sqrt((double)spinX * spinX +
                               (double)spinY * spinY +
                               (double)spinZ * spinZ);
    float const factor = (float)(spin / length);
    out.angularVelocity.x = factor * out.angularVelocity.x;
    out.angularVelocity.y = factor * out.angularVelocity.y;
    out.angularVelocity.z = factor * out.angularVelocity.z;

    // Record +0x69.
    out.mission = equip->IsTemporary() ? 1 : 0;
    return true;
}

// +0x1e4 -- .text:06cec4d0.
bool CSrvEqObj::LightFuse(unsigned int sourceID, IDString const& fuseID, unsigned short subObjID,
                       float atT, float lifetime)
{
    bool foundFlag = false;
    bool ignited = false;

    // A copy of this fuse is already burning: re-ignite it. Lifetime is not
    // applied here; retail only rewrites it to -1.0f (DAT_06d6572c), and that
    // is what the broadcast below carries.
    for (std::list<CServerFuse>::iterator it = m_Fuses.begin(); it != m_Fuses.end() && !foundFlag; ++it)
    {
        if (it->Name().m_ID != fuseID.m_ID)
            continue;
        foundFlag = true;
        ignited = it->IgniteAt(sourceID, subObjID, atT);
        if (lifetime != -1.0f)
            lifetime = -1.0f;
    }

    if (!foundFlag)
    {
        // The prototype from ServerFuseDB (FUN_06cfd390 / FUN_06d15d10).
        // Deviation: retail reads the value slot of whatever node find()
        // returns (the head on a miss) and tests it for null; the port reads it
        // only for a real node.
        std::map<unsigned, CServerFuse*>& db = ServerFuseDB::Get();
        std::map<unsigned, CServerFuse*>::iterator found = db.find(fuseID.m_ID);
        CServerFuse* const proto = (found != db.end()) ? found->second : nullptr;
        if (proto == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Fuse(%s) not found in FuseDB. Aborting.",
                  "E:\\FL\\Scratch\\Source\\Server\\Space\\EqObj.cpp", 0xc73, fuseID.GetString());
        }
        else
        {
            foundFlag = true;
            ignited = true;

            // A stack copy is inserted at end() (FUN_06cecdf0) and destroyed.
            {
                CServerFuse copy(*proto);
                m_Fuses.push_back(copy);
            }
            CServerFuse& lit = m_Fuses.back();

            lit.SetOwner(this);                                    // FUN_06cfd1e0
            lit.RandomizeActions();

            if (!m_DeathFuseLit && lit.m_HasDestroyRoot)
            {
                // The first fuse that destroys the root: controller event 0x38.
                m_DeathFuseLit = 1;
                DeathFuseEvent ev;
                ev.systemID = 0;
                ev.objID = 0;
                ev.objType = 0;
                ev.lifetime = 0.0f;
                ev.systemID = m_OwnerSystem->m_SystemInfo->m_NicknameID;
                ev.objID = GetID();
                GetType(ev.objType);
                Server_ControllerDispatch(0, pub::Controller::Message::DEATH_FUSE_LIT, &ev);

                // The fuse's own lifetime below the controller's: take the
                // controller's, which replaces the Lifetime argument as well.
                if (lit.Lifetime() < ev.lifetime)
                {
                    lifetime = ev.lifetime;
                    lit.OverrideLifetime(ev.lifetime);
                }
            }
            else if (lifetime != -1.0f)
            {
                lit.OverrideLifetime(lifetime);
            }

            // The result is not kept.
            lit.IgniteAt(sourceID, subObjID, atT);
        }
    }

    // Tell the system (FUN_06d0e750).
    if (m_OwnerSystem != nullptr && ignited)
    {
        ServerBurnFuseInfo info;
        info.sourceID = sourceID;
        info.objectID = GetID();
        info.fuseID = fuseID.m_ID;
        info.subObjID = subObjID;
        info.Pad_0x0e = 0;
        info.atT = atT;
        info.lifetime = lifetime;
        info.lit = 1;
        info.Pad_0x19[0] = 0;
        info.Pad_0x19[1] = 0;
        info.Pad_0x19[2] = 0;
        m_OwnerSystem->BroadcastFuse(info);
    }
    return foundFlag;
}

// +0x1e8 -- .text:06cec7f0.
bool CSrvEqObj::UnlightFuse(IDString const& fuseID, unsigned short subObjID, float atT)
{
    // The first burning copy of FuseId only.
    bool found = false;
    for (std::list<CServerFuse>::iterator it = m_Fuses.begin(); it != m_Fuses.end() && !found; ++it)
    {
        if (it->Name().m_ID != fuseID.m_ID)
            continue;
        found = true;
        if (!it->UnBurn(subObjID, atT))
            continue;
        if (m_OwnerSystem == nullptr)
            continue;

        ServerBurnFuseInfo info;
        info.sourceID = 0;
        info.objectID = GetID();
        info.fuseID = fuseID.m_ID;
        info.subObjID = subObjID;
        info.Pad_0x0e = 0;
        info.atT = atT;
        info.lifetime = -1.0f;
        info.lit = 0;
        info.Pad_0x19[0] = 0;
        info.Pad_0x19[1] = 0;
        info.Pad_0x19[2] = 0;
        m_OwnerSystem->BroadcastFuse(info);
    }
    return found;
}

// +0x1ec -- .text:06cec8d0: a death fuse (Fuse+0x0c) that is not spent.
// IObjInspect slot 14 (+0x38) -- .text:06ce6890, a tail jump through vt +0x1ec.
// Retail's slot is not const-qualified; the const_cast only bridges the port's
// const IObjInspect declaration.
bool CSrvEqObj::IsDying() const
{
    return const_cast<CSrvEqObj*>(this)->IsDeathFuseBurning();
}

// +0x24c -- .text:06cec910.
void CSrvEqObj::DecayCargo(float elapsed)
{
    DamageList decay;
    decay.m_Cause = DamageCause::LOOT_DECAY;

    // Not a solar (0x303), and the equipment manager has decaying cargo
    // (CEquipManager+0x1c > 0, signed). The CEqObj null is dereferenced as in
    // retail.
    CEqObj* const ce = Ceqobj();
    bool decayFlag = true;
    if (ce != nullptr && IsObjectClass(ce, CObject::CLASS_SOLAR))
        decayFlag = false;
    if (!(ce->m_EquipManager.m_DecayingCargoCount > 0))
        decayFlag = false;

    // A valid owning player with an open trade (PlayerData+0x3cc) freezes the
    // decay.
    unsigned int const owner = Csimple()->m_OwnerPlayer;
    if (g_Players.IsValid(owner) && g_Players[owner].GetTradeOffer() != nullptr)
        return;
    if (!decayFlag)
        return;

    // Every cargo stack (non-const traversal).
    EquipTraverser walk(EQUIP_TYPE_CARGO);
    for (CEquip* equip = ce->m_EquipManager.Traverse(walk); equip != nullptr; equip = ce->m_EquipManager.Traverse(walk))
    {
        CECargo* const cargo = static_cast<CECargo*>(equip);
        if (cargo->m_Count == 0)                                     // unsigned
            continue;

        float const amount = cargo->GetDecayDamagePerSecond() * elapsed;
        if (!(amount > 0.0f))
            continue;

        float newHitPts = 0.0f;
        if (cargo->GetHitPoints() - amount > 0.0f)
        {
            // Hit points re-read; a non-zero result is a plain entry.
            newHitPts = cargo->GetHitPoints() - amount;
            if (newHitPts != 0.0f)
            {
                decay.AddDamageEntry(cargo->m_ID, newHitPts, DamageEntry::SubObjFate::NONE);
                continue;
            }
        }

        // A spent single item is destroyed; a spent stack only records 0.
        if (cargo->m_Count == 1)
            decay.AddDamageEntry(cargo->m_ID, newHitPts, DamageEntry::SubObjFate::DESTROYED);
        else
            decay.AddDamageEntry(cargo->m_ID, newHitPts, DamageEntry::SubObjFate::NONE);
    }

    if (decay.m_Count != 0)
        ApplyDamageList(decay);
}
