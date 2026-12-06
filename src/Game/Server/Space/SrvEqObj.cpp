// EqObj, the server wrapper for objects that carry equipment (ships and solars): firing, tractor
// beams, equipment and shield use, the dock queue, fuses, and destruction with loot drops. The
// damage slots are in SrvEqObjDamage.cpp.
//
// The class is declared in SrvGameObject.h.
//
// Retail: Server.dll, Server\Space\EqObj.cpp, class EqObj.

#include "SrvGameObject.h"
#include "Common/Hierarchy.h"
#include "Server/GroupChat.h"
#include "Common/Timing.h"  // Timing::read
#include "Server/StarSystem.h"   // StarSystem::OnObjectDestroyed (GameObject::destroy)
#include "Server/Controller.h"
#include "Server/PlayerDB.h"
#include "Common/CmnMisc.h"    // SUBOBJ_ID_NONE (Ship::AllocateEquipID)
#include "Common/Equip.h"  // CEquip / EquipTraverser (UseShieldBatteries / RebuildServerEquip)
#include "Common/Loot.h"
#include "Common/Solar.h"
#include "Common/ELauncher.h"
#include <cmath>
#include <windows.h>
#include "Common/INIReader.h"              // StringAlloc (EqObj::*_by_name / DumpCargo)
#include "Server/Pub.h"           // Players, Server_BroadcastGroupControl (EqObj::destroy)
#include "Server/PlayerData.h"  // PlayerData::GetShipObjectID / GetTradeOffer (PlayerOfShip / DecayCargo)
#include "Server/IServerTypes.h"     // ServerStats (EqObj::destroy)
#include "RPC/IClientArgs.h"        // ServerBurnFuseInfo (EqObj::LightFuse)
#include <map>                                  // ServerFuseDB::Get (EqObj::LightFuse)
#include <cstring>
#include "Server/Pub.h"
#include "Common/PhySys.h"
#include "Common/FLIDMaker.h"
#include "Server/PlayerData.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "X86Math/X86Math.h" // CI3DMathEngine
#include "Common/Universe.h"
#include "Server/StarSystem.h"
#include "SrvGameObject.h" // GameObject's +0x154..+0x160 slots (StarSystem::RemovePlayer/unload)
#include "DALib/DALib.h"          // DALib::g_Data (SrvAsteroid's GetFileSysPath calls)
#include "EngBase/EngBase.h"
#include "Server/CreateInfo.h"
#include "RPC/IClient.h"
#include <cstdlib>
#include <cstring>
#include <vector>
#include <list>
#include <map>
#include "../ServerInternal.h"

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
// EqObj helpers for the damage slots (SrvEqObjDamage.cpp) and the firing / tractor slots below.
// ---------------------------------------------------------------------------

// The "is this object a connected player's CURRENT ship" test retail inlines at
// every difficulty-scale site (DamageHull / _equip / _shield / _group /
// _power): get_id() first, then CSimple+0xb4 through the (m_ObjectClass & 3) guard
// (its null dereferenced, as in retail), PlayerDB::is_valid inlined, then
// PlayerData+0x3e4 against the id. Null when any of them fails.
PlayerData* CSrvEqObj::PlayerOfShip() const
{
    unsigned int const id = GetID();
    unsigned int const owner = Csimple()->GetOwnerPlayer();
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

// Helpers local to this file.
namespace
{
    // The ServerEquip listening to Equip (inlined walk of ServerEquips in retail).
    // End of list -> nullptr and the "not found" flag; retail tells the two apart
    // only by the jump taken.
    bool EqObj_FindServerEquip(std::list<CServerEquip*>& serverEquips, CEquip const* equip,
                               CServerEquip*& out)
    {
        for (std::list<CServerEquip*>::iterator it = serverEquips.begin(); it != serverEquips.end(); ++it)
        {
            if ((*it)->GetEquip() == equip)
            {
                out = *it;
                return true;
            }
        }
        out = nullptr;
        return false;
    }
} // namespace

// IObjAffect slot 13 (+0x34) -- FUN_06ce68a0.
// Every requested equip is looked up and handed to its ServerEquip, which retail
// calls as a SrvLauncher through slots 3/4/5 whatever it really is. Unguided
// guns that fired are collected and announced in one NotifyFireWeapon.
int CSrvEqObj::FireWeapons(unsigned short const* equipIDs, unsigned count, Vector const* targetPos,
                   int sourceClient)
{
    if (GetOwnerSystem() == nullptr)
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
        CEquip* const found = Ceqobj()->GetMutableEquipManager().FindByID(equipIDs[index]);

        CServerEquip* listener = nullptr;
        if (!EqObj_FindServerEquip(m_ServerEquips, found, listener) || listener == nullptr)
        {
            result = -2;
            continue;
        }

        CEquip* const equip = listener->GetEquip();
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
                !cast->ProjectileArch()->m_ForceGunOri)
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

        fired.insert(fired.end(), 1, gun->GetID());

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
        Transform const targetXform = lockTarget->GetTransform();
        Vector local;
        Server_MathEngine()->InverseTransform(local, targetXform, *targetPos);
        aim = local;
    }

    unsigned int const objID = GetID();
    GetOwnerSystem()->NotifyFireWeapon(objID, fired, aim, sourceClient);   // FUN_06d0e2e0

    return result;
}

// Helpers local to this file.
namespace
{
    // IObjRW::cobject() under the (m_ObjectClass & 0x803) == 0x803 test -- the loot
    // narrowing both tractor slots inline. Null when it is not loot.
    CLoot* EqObj_LootOf(IObjRW* obj)
    {
        CObject const* const raw = obj->Cobject();
        if (raw == nullptr)
            return nullptr;
        if (!IsObjectClass(raw, CObject::CLASS_LOOT))
            return nullptr;
        return const_cast<CLoot*>(static_cast<CLoot const*>(raw));
    }
} // namespace

// IObjAffect slot 16 (+0x40) -- FUN_06ce6ba0.
int CSrvEqObj::TractorSingle(unsigned short const* equipID, IObjRW* target, int sourceClient)
{
    if (GetOwnerSystem() == nullptr)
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
        CEquip* const found = Ceqobj()->GetMutableEquipManager().FindByID(*equipID);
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
    GetOwnerSystem()->SendTractorObjects(skipPlayerID, info);   // FUN_06d0e7a0

    return result;
}

// IObjAffect slot 15 (+0x3c) -- FUN_06ce6d80.
int CSrvEqObj::TractorAll(unsigned short const* equipID, std::vector<IObjRW*> const& targets,
                   int sourceClient)
{
    if (GetOwnerSystem() == nullptr)
        return -5;
    if (IsDestroyed())
        return -5;

    int result = 0;
    if (sourceClient == -1)
        sourceClient = 0;

    if (!SinglePlayer() || sourceClient == 0)
    {
        CETractor* const tractor = CETractor::Cast(Ceqobj()->GetMutableEquipManager().FindByID(*equipID));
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
    GetOwnerSystem()->SendTractorObjects(skipPlayerID, info);

    return result;
}

// IObjAffect slot 17 (+0x44) -- LAB_06ce6f60.
int CSrvEqObj::SetGunTarget(unsigned short const* equipID, IObjRW* target, unsigned short subTarget,
                   int sourceClient)
{
    if (GetOwnerSystem() == nullptr)
        return -5;
    if (IsDestroyed())
        return -5;

    int result = 0;
    if (sourceClient == -1)
        sourceClient = 0;

    bool changed = false;
    if (!SinglePlayer() || sourceClient == 0)
    {
        CEquip* const found = Ceqobj()->GetMutableEquipManager().FindByID(*equipID);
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
    GetOwnerSystem()->NotifySetTarget(objID, *equipID, target, subTarget, sourceClient);   // FUN_06d0e670
    return result;
}

// IObjAffect slot 19 (+0x4c) -- LAB_06ce70b0.
int CSrvEqObj::ToggleItem(unsigned short const* equipID, bool activate, int sourceClient)
{
    if (GetOwnerSystem() == nullptr)
        return -5;
    if (IsDestroyed())
        return -5;

    int result = 0;
    if (sourceClient == -1)
        sourceClient = 0;

    bool changed = false;
    if (!SinglePlayer() || sourceClient == 0)
    {
        CEquip* const found = Ceqobj()->GetMutableEquipManager().FindByID(*equipID);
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
            if (!activate && found->GetType() == EQUIP_TYPE_ENGINE)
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
    GetOwnerSystem()->NotifyActivateEquip(objID, *equipID, activate, sourceClient);   // FUN_06d0e500
    return result;
}

// IObjAffect slot 22 (+0x58) -- LAB_06ce7210. SourceClient is not read.
int CSrvEqObj::UseItem(unsigned short equipID, unsigned count, int sourceClient)
{
    (void)sourceClient;

    if (GetOwnerSystem() == nullptr)
        return -5;
    if (IsDestroyed())
        return -5;

    // The answer for an item that is neither kind.
    int result = -5;

    CECargo* const cargo = CECargo::Cast(Ceqobj()->GetMutableEquipManager().FindByID(equipID));
    if (cargo == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", "E:\\FL\\Scratch\\Source\\Server\\Space\\EqObj.cpp",
              0x18c, "EqObj::use_item() couldn't find target item on Client request.");
        return -2;
    }

    // At most the stack's own count (unsigned).
    unsigned used = count;
    if (cargo->GetCount() < used)
        used = cargo->GetCount();

    // Repair kits and shield batteries each answer how many they used; only a
    // positive number is success.
    int const classType = (int)cargo->EquipArch()->GetClassType();
    int taken;
    if (classType == Archetype::A_CLASS_REPAIR_KIT)
    {
        taken = UseRepairKits(equipID, static_cast<Archetype::CRepairKitArchetype const*>(cargo->EquipArch()),
                                (int)used);
    }
    else if (classType == Archetype::A_CLASS_SHIELD_BATTERY)
    {
        taken = UseShieldBatteries(equipID,
                                     static_cast<Archetype::CShieldBatteryArchetype const*>(cargo->EquipArch()),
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
    GetOwnerSystem()->UseItem(this, equipID, taken);   // FUN_06d0efe0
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
    damage.m_InflictorOwner = Csimple()->GetOwnerPlayer();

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
        CEquip* const equip = Ceqobj()->GetMutableEquipManager().Traverse(walk);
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
    damage.m_InflictorOwner = Csimple()->GetOwnerPlayer();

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
    damage.AddDamageEntry(weakest->GetID(), newHitPts, DamageEntry::SubObjFate::NONE);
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

    GetOwnerSystem()->AddDockingSolar(this);   // FUN_06d0c6d0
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

        GetOwnerSystem()->RemoveDockingSolar(this);   // FUN_06d0c730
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
        CSrvGameObject* const shipObj = GetOwnerSystem()->FindObject(it->shipID, OBJ_SHIP_MASK);   // FUN_06d0c8d0
        if (shipObj == nullptr)
        {
            // The ship is gone.
            it = m_DockQueue.erase(it);
            GetOwnerSystem()->RemoveDockingSolar(this);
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
            GetOwnerSystem()->CompleteDock(shipObj, this);   // FUN_06d0c970
        }
        else if ((bits & OBJ_JUMP_HOLE) != 0)
        {
            GetOwnerSystem()->CompleteDock(shipObj, this);
        }
        else
        {
            // Mooring points 3/4/5 are not a landing (FUN_06d0d370). The CEqObj
            // is re-narrowed from the raw Object here.
            bool land = true;
            if (sphere.type == TERM_MOOR_SMALL || sphere.type == TERM_MOOR_MEDIUM || sphere.type == TERM_MOOR_LARGE)
                land = false;
            CEqObj* const bay = Ceqobj();
            GetOwnerSystem()->QueueDock(shipObj, this, &bay->GetDockTarget(), &land);
        }

        it = m_DockQueue.erase(it);
        GetOwnerSystem()->RemoveDockingSolar(this);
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
        GetOwnerSystem()->RemoveDockingSolar(this);

    // Unless a player's object in single player.
    if (!(SinglePlayer() && Csimple()->GetOwnerPlayer() != 0))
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
    ArchGroupManager& groups = ce->GetMutableArchGroups();
    for (ArchGroup* group = groups.Traverse(walk); group != nullptr; group = groups.Traverse(walk))
    {
        std::vector<Archetype::GroupFuse> const& groupFuses = *group->FuseIgnitions().items;
        for (std::vector<Archetype::GroupFuse>::const_iterator it = groupFuses.begin();
             it != groupFuses.end(); ++it)
        {
            if (group->GetHitPoints() > it->value2)
                continue;
            LightFuse(0, it->fuse, group->GetID(), it->value1, -1.0f);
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
    if (Ceqobj()->GetWeaponsOffline())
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
            CEquip* const equip = (*it)->GetEquip();
            if (CELauncher::Cast(equip) == nullptr)
                continue;
            if (!equip->IsDisabled())
                continue;
            double const since = now - static_cast<CSrvLauncher*>(*it)->GetLastDamageTime();
            if (!(since > 60.0))
                continue;
            repair.AddDamageEntry(equip->GetID(), equip->GetMaxHitPoints(), DamageEntry::SubObjFate::NONE);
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

        if (Csimple()->GetOwnerPlayer() == 0)
        {
            // An AI object killed outright (kind 1) first gets its death fuse,
            // if the controller hands out a lifetime.
            if (kind == DESTROY_FUSE)
            {
                // Controller event 0x38.
                DeathFuseLitMessage ev;
                ev.systemID = 0;
                ev.objID = 0;
                ev.objType = 0;
                ev.lifetime = 0.0f;
                ev.systemID = GetOwnerSystem()->GetSystemInfo()->m_NicknameID;     // FUN_06d06cd0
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
                        GetOwnerSystem()->RemoveDockingSolar(this);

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
            Server_BroadcastGroupControl(BaseGroupMessage::PLAYER_DIED, OwnerPlayer());
            ++g_ServerStats.playerDeathCount;
        }
    }

    Csimple()->SetHitPts(0.0f);

    // Controller event 0x39.
    ObjectDestroyedMessage ev;
    ev.objID = GetID();
    ev.killerID = objID;
    ev.systemID = GetOwnerSystem()->GetSystemInfo()->m_NicknameID;
    ev.ownerPlayer = Csimple()->GetOwnerPlayer();
    ev.kind = kind;
    ev.position = GetPosition();                                  // vt +0x00
    if (kind == DESTROY_FUSE)
        CollectDroppableEquip(ev.droppedEquip);                  // vt +0x1f4
    Server_ControllerDispatch(0, pub::Controller::Message::OBJECT_DESTROYED, &ev);

    GetOwnerSystem()->OnObjectDestroyed(this, kind);                  // FUN_06d0b160
    DestroyNotify();                                              // vt +0x15c

    if (kind == DESTROY_FUSE)
    {
        Explode();                                                 // vt +0x1f0
        if (SinglePlayer() || Csimple()->GetOwnerPlayer() == 0)
            DropLoot(ev.droppedEquip);                            // vt +0x1f8
    }
    return true;
}

// FUN_06ce83c0 (only caller EqObj::destroy): CSimple+0xb4 through the
// (m_ObjectClass & 3) guard; retail dereferences the null the guard produces.
unsigned int CSrvEqObj::OwnerPlayer() const
{
    return Csimple()->GetOwnerPlayer();
}

// +0x1f0 -- .text:06ce8400.
void CSrvEqObj::Explode()
{
    IDString const& explosionArch = Ceqobj()->GetArchetype()->m_ExplosionArch;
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

    GetOwnerSystem()->Explode(event);   // FUN_06d0b260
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
        CEquip* const equip = Ceqobj()->GetMutableEquipManager().Traverse(walk);
        if (equip == nullptr)
            break;
        if (equip->IsDestroyed())
            continue;
        if (equip->GetType() == EQUIP_TYPE_CARGO_POD)                                  // cargo pods stay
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
        GetOwnerSystem()->CreateLoot(GetID(), 2, loot.data(), (int)loot.size());
}

// +0x1dc -- .text:06ce88d0.
void CSrvEqObj::RebuildServerEquip()
{
    ClearServerEquip();                                          // vt +0x1e0
    EquipTraverser walk;
    for (;;)
    {
        // ceqobj() re-narrowed every iteration.
        CEquip* const equip = Ceqobj()->GetMutableEquipManager().Traverse(walk);
        if (equip == nullptr)
            break;
        CreateServerEquip(equip->GetID());                            // FUN_06ce8990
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
    CEquip* const equip = Ceqobj()->GetMutableEquipManager().FindByID(equipID);

    // One wrapper per type, pushed at the end of +0x70 (retail inlines the
    // constructors here).
    switch (equip->GetType())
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
        CEquip* const equip = Ceqobj()->GetMutableEquipManager().FindByID(desc.m_ID);
        if (equip != nullptr)
        {
            CExternalEquip const* mounted = nullptr;
            if (equip->GetType() == EQUIP_TYPE_CARGO)
                mounted = static_cast<CExternalEquip const*>(static_cast<CECargo*>(equip)->GetContainer());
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
    out.arch = equip->EquipArch();
    float const hitPts = equip->GetHitPoints();
    out.hitPts = hitPts;

    if (equip->GetType() == EQUIP_TYPE_CARGO_POD)
    {
        // A cargo pod carries its stack.
        CECargo* const cargo = CECargoPod::Cast(equip)->GetCargo();
        out.contentsArch = cargo->EquipArch();
        out.contentsHitPts = cargo->GetHitPoints();
        out.count = (int)cargo->GetCount();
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
                DeathFuseLitMessage ev;
                ev.systemID = 0;
                ev.objID = 0;
                ev.objType = 0;
                ev.lifetime = 0.0f;
                ev.systemID = GetOwnerSystem()->GetSystemInfo()->m_NicknameID;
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
    if (GetOwnerSystem() != nullptr && ignited)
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
        GetOwnerSystem()->BroadcastFuse(info);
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
        if (GetOwnerSystem() == nullptr)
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
        GetOwnerSystem()->BroadcastFuse(info);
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
    if (!(ce->GetEquipManager().GetDecayingCargoCount() > 0))
        decayFlag = false;

    // A valid owning player with an open trade (PlayerData+0x3cc) freezes the
    // decay.
    unsigned int const owner = Csimple()->GetOwnerPlayer();
    if (g_Players.IsValid(owner) && g_Players[owner].GetTradeOffer() != nullptr)
        return;
    if (!decayFlag)
        return;

    // Every cargo stack (non-const traversal).
    EquipTraverser walk(EQUIP_TYPE_CARGO);
    for (CEquip* equip = ce->GetMutableEquipManager().Traverse(walk); equip != nullptr; equip = ce->GetMutableEquipManager().Traverse(walk))
    {
        CECargo* const cargo = static_cast<CECargo*>(equip);
        if (cargo->GetCount() == 0)                                     // unsigned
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
                decay.AddDamageEntry(cargo->GetID(), newHitPts, DamageEntry::SubObjFate::NONE);
                continue;
            }
        }

        // A spent single item is destroyed; a spent stack only records 0.
        if (cargo->GetCount() == 1)
            decay.AddDamageEntry(cargo->GetID(), newHitPts, DamageEntry::SubObjFate::DESTROYED);
        else
            decay.AddDamageEntry(cargo->GetID(), newHitPts, DamageEntry::SubObjFate::NONE);
    }

    if (decay.m_Count != 0)
        ApplyDamageList(decay);
}
