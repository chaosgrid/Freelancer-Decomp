// CSrvEqObj, the server wrapper for objects that carry equipment (ships and solars): firing, tractor
// beams, equipment and shield use, the dock queue, fuses, and destruction with loot drops. The
// damage functions are in SrvEqObjDamage.cpp.
//
// The class is declared in SrvGameObject.h.
//
// Retail: Server.dll, Server\Space\EqObj.cpp, class EqObj.

#include "SrvGameObject.h"
#include "Common/Hierarchy.h"
#include "Server/GroupChat.h"
#include "Common/Timing.h"
#include "Server/StarSystem.h"
#include "Server/Controller.h"
#include "Server/PlayerDB.h"
#include "Common/CmnMisc.h"
#include "Common/Equip.h"
#include "Common/Loot.h"
#include "Common/Solar.h"
#include "Common/ELauncher.h"
#include <cmath>
#include <windows.h>
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Server/PlayerData.h"
#include "Server/IServerTypes.h"
#include "RPC/IClientArgs.h"
#include <map>
#include <cstring>
#include "Server/Pub.h"
#include "Common/PhySys.h"
#include "Common/FLIDMaker.h"
#include "Server/PlayerData.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "X86Math/X86Math.h"
#include "Common/Universe.h"
#include "Server/StarSystem.h"
#include "SrvGameObject.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Server/CreateInfo.h"
#include "RPC/IClient.h"
#include <cstdlib>
#include <cstring>
#include <vector>
#include <list>
#include <map>
#include "../ServerInternal.h"

// The dock queue, the server-equip list and the fuse list start empty; the cargo decay
// timer and the death-fuse latch start at zero.
// Retail: 0x06ce6620
CSrvEqObj::CSrvEqObj()
    : m_CargoDecayTimer(0.0f)
    , m_DeathFuseLit(0)
{
}

// Inside the destructor ClearServerEquip is CSrvEqObj's own. The members (m_Fuses,
// m_ServerEquips, m_DockQueue) are then destroyed in reverse declaration order.
// Retail: 0x06ce6710
CSrvEqObj::~CSrvEqObj()
{
    m_DockQueue.clear();
    ClearServerEquip();
}

// The CObject::CLASS_EQ_OBJ narrowing both cargo paths use.
// Retail: 0x06ce6870
CEqObj* CSrvGameObject::Ceqobj() const
{
    CObject* obj = Cobj();
    if (obj == nullptr)
        return nullptr;
    // The narrowing tests the ObjectClass mask; everything CEqObj-derived carries
    // CObject::CLASS_EQ_OBJ.
    if (!IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
        return nullptr;
    return static_cast<CEqObj*>(obj);
}

// ---------------------------------------------------------------------------
// CSrvEqObj helpers for the damage functions (SrvEqObjDamage.cpp) and the firing / tractor
// functions below.
// ---------------------------------------------------------------------------

// The "is this object a connected player's current ship" test of every
// difficulty-scale site (DamageHull, DamageEquip, DamageShield, DamageGroup,
// DamagePower): GetID() first, then the owner player through Csimple() (its null
// dereferenced, as in the original), PlayerDB::IsValid, then the player's
// ShipObjectID against the id. Null when any of them fails.
PlayerData* CSrvEqObj::PlayerOfShip() const
{
    unsigned int const id = GetID();
    unsigned int const owner = Csimple()->GetOwnerPlayer();
    if (!g_Players.IsValid(owner))
        return nullptr;
    PlayerData& data = g_Players[owner];
    if (data.ShipObjectID != id)
        return nullptr;
    return &data;
}

// The CSolar narrowing (CObject::CLASS_SOLAR) at the loot-visit sites. Null for everything that is not a solar.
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
    // The CServerEquip listening to equip, found by a walk of serverEquips. End of
    // list -> nullptr and the "not found" flag.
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

// Every requested equip is looked up and its CServerEquip fires as a CSrvLauncher.
// Unguided guns that fired are collected and announced in one NotifyFireWeapon.
// Retail: 0x06ce68a0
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
        // No null test on Ceqobj().
        CEquip* const found = Ceqobj()->GetEquipManager().FindByID(equipIDs[index]);

        CServerEquip* listener = nullptr;
        if (!EqObj_FindServerEquip(m_ServerEquips, found, listener) || listener == nullptr)
        {
            result = -2;
            continue;
        }

        CEquip* const equip = listener->GetEquip();
        if (equip == nullptr)
            continue;
        // The original fires any listener as a CSrvLauncher, which a tractor, thruster or
        // repair droid is not. Here a non-launcher is answered like an id that is not found.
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
            // CELauncher::Cast is not null-tested. With an aim point and a
            // projectile without ForceGunOri, fire at it.
            CELauncher* const cast = CELauncher::Cast(equip);
            if (targetPos != nullptr &&
                !cast->ProjectileArch()->ForceGunOri)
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
        if (gun->MunitionArch()->Seeker != Archetype::CMunitionArchetype::SEEKER_NONE)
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
    GetOwnerSystem()->NotifyFireWeapon(objID, fired, aim, sourceClient);

    return result;
}

// Helpers local to this file.
namespace
{
    // IObjRW::Cobject() narrowed to CLoot (CObject::CLASS_LOOT), as both tractor
    // functions use it. Null when it is not loot.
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

// Retail: 0x06ce6ba0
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
        CEquip* const found = Ceqobj()->GetEquipManager().FindByID(*equipID);
        if (found == nullptr)
        {
            result = -2;
        }
        else
        {
            // As in the original, the equip is not checked to be a CETractor; any
            // refusal is -5.
            if (static_cast<CETractor*>(found)->AddTarget(EqObj_LootOf(target)) != TRACTOR_OK)
                result = -5;
        }

        // The server's own request stops here unless the tractor took.
        if (sourceClient == 0 && result != 0)
            return result;
    }

    TractorObjectsInfo info;
    info.ObjectID = GetID();
    info.TractorEquipID = *equipID;
    info.TargetIDs.insert(info.TargetIDs.end(), 1, target->GetID());

    unsigned int const skipPlayerID = (unsigned int)sourceClient;
    GetOwnerSystem()->SendTractorObjects(skipPlayerID, info);

    return result;
}

// Retail: 0x06ce6d80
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
        CETractor* const tractor = CETractor::Cast(Ceqobj()->GetEquipManager().FindByID(*equipID));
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
    info.ObjectID = GetID();
    info.TractorEquipID = *equipID;
    for (std::vector<IObjRW*>::const_iterator it = targets.begin(); it != targets.end(); ++it)
        info.TargetIDs.insert(info.TargetIDs.end(), 1, (*it)->GetID());

    unsigned int const skipPlayerID = (unsigned int)sourceClient;
    GetOwnerSystem()->SendTractorObjects(skipPlayerID, info);

    return result;
}

// Retail: 0x06ce6f60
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
        CEquip* const found = Ceqobj()->GetEquipManager().FindByID(*equipID);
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
    GetOwnerSystem()->NotifySetTarget(objID, *equipID, target, subTarget, sourceClient);
    return result;
}

// Retail: 0x06ce70b0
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
        CEquip* const found = Ceqobj()->GetEquipManager().FindByID(*equipID);
        if (found == nullptr || found->IsDestroyed())
        {
            result = -2;
        }
        else
        {
            bool refused = false;
            // Switching an engine off is refused (-5) while the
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
    GetOwnerSystem()->NotifyActivateEquip(objID, *equipID, activate, sourceClient);
    return result;
}

// sourceClient is not read.
// Retail: 0x06ce7210
int CSrvEqObj::UseItem(unsigned short equipID, unsigned count, int sourceClient)
{
    (void)sourceClient;

    if (GetOwnerSystem() == nullptr)
        return -5;
    if (IsDestroyed())
        return -5;

    // The answer for an item that is neither kind.
    int result = -5;

    CECargo* const cargo = CECargo::Cast(Ceqobj()->GetEquipManager().FindByID(equipID));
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
    GetOwnerSystem()->UseItem(this, equipID, taken);
    return result;
}

// Retail: 0x06ce7350
int CSrvEqObj::UseRepairKits(unsigned short equipID, Archetype::CRepairKitArchetype const* kit, int count)
{
    (void)equipID;

    // As in the original, a DamageList (DamageCause::REPAIR_KIT) that nothing ever
    // fills and that is only destroyed on the way out.
    DamageList unused;
    unused.Count = 0;
    unused.Destroyed = false;
    unused.Cause = DamageCause::REPAIR_KIT;
    unused.InflictorID = 0;
    unused.InflictorOwner = 0;
    (void)unused;

    int taken = 0;

    // Only a hull below full health is mended.
    unsigned short subID = SUBOBJ_ID_NONE;
    if (Ceqobj()->GetRelativeHealth() < 1.0f)
        subID = SUBOBJ_ID_ROOT;
    if (subID == SUBOBJ_ID_NONE)
        return taken;

    // The list that is applied: DamageCause::REPAIR_KIT, this object as inflictor,
    // its owner player (through Csimple(), no null test) as the owner.
    DamageList damage;
    damage.Count = 0;
    damage.Destroyed = false;
    damage.Cause = DamageCause::REPAIR_KIT;
    damage.InflictorID = GetID();
    damage.InflictorOwner = Csimple()->GetOwnerPlayer();

    // The hull's own points through CSimple, any other sub-object through
    // GetSubObjHitPts / GetSubObjMaxHitPts.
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

    // Kits needed = (max - hp) / kit->HitPts in double on the x87 stack,
    // truncated, rounded up when the remainder is above 0.05f.
    double const needed = ((double)maxHitPts - hitPts) / kit->HitPts;
    taken = (int)needed;
    if (needed - (double)taken > 0.05f)
        ++taken;

    // No more than asked (signed).
    if (count < taken)
        taken = count;

    if (taken <= 0)
        return taken;

    // Capped at the max (>= and unordered take the max).
    double const mended = (double)taken * kit->HitPts + hitPts;
    float newHitPts;
    if (mended < (double)maxHitPts)
        newHitPts = (float)mended;
    else
        newHitPts = maxHitPts;
    damage.AddDamageEntry(subID, newHitPts, DamageEntry::SubObjFate::NONE);
    ApplyDamageList(damage);

    return taken;
}

// Retail: 0x06ce7630
int CSrvEqObj::UseShieldBatteries(unsigned short equipID, Archetype::CShieldBatteryArchetype const* battery,
                                int count)
{
    (void)equipID;

    // Over the shields: the one with the lowest relative health
    // strictly below 1.0f whose max hit points are above 0.0f.
    EquipTraverser walk(EQUIP_TYPE_SHIELD);
    float lowest = 1.0f;
    CEquip* weakest = nullptr;
    for (;;)
    {
        CEquip* const equip = Ceqobj()->GetEquipManager().Traverse(walk);
        if (equip == nullptr)
            break;
        // A rounded copy is kept, but the comparison uses the unrounded value.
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

    // DamageCause::SHIELD_BATTERY, this object as inflictor, its owner player (no
    // null test) as the owner.
    DamageList damage;
    damage.Count = 0;
    damage.Destroyed = false;
    damage.Cause = DamageCause::SHIELD_BATTERY;
    damage.InflictorID = GetID();
    damage.InflictorOwner = Csimple()->GetOwnerPlayer();

    float const hitPts = weakest->GetHitPoints();
    float const maxHitPts = weakest->GetMaxHitPoints();

    // The same count as the repair kits'.
    double const needed = ((double)maxHitPts - hitPts) / battery->HitPts;
    int taken = (int)needed;
    if (needed - (double)taken > 0.05f)
        ++taken;

    if (count < taken)
        taken = count;

    if (taken <= 0)
        return taken;

    // Charge the shield by its own id.
    double const charged = (double)taken * battery->HitPts + hitPts;
    float newHitPts;
    if (charged < (double)maxHitPts)
        newHitPts = (float)charged;
    else
        newHitPts = maxHitPts;
    damage.AddDamageEntry(weakest->GetID(), newHitPts, DamageEntry::SubObjFate::NONE);
    ApplyDamageList(damage);

    return taken;
}

// Forwards to CEqObj::Activate through Ceqobj(), no null test.
// Retail: 0x06ce7850
ObjActivateResult CSrvEqObj::Activate(bool on, unsigned int dockIndex)
{
    return Ceqobj()->Activate(on, dockIndex);
}

// Retail: 0x06ce7880
void CSrvEqObj::QueueDockRequest(int port, unsigned int shipID)
{
    DockRequest request;
    request.Port = port;
    request.ShipID = shipID;
    m_DockQueue.push_back(request);

    GetOwnerSystem()->AddDockingSolar(this);
}

// Port < 0 (signed test) matches any port.
// Retail: 0x06ce78d0
bool CSrvEqObj::DequeueDockRequest(int port, unsigned int shipID)
{
    for (std::list<DockRequest>::iterator it = m_DockQueue.begin(); it != m_DockQueue.end(); ++it)
    {
        if (it->ShipID != shipID)
            continue;
        if (port >= 0 && it->Port != port)
            continue;

        m_DockQueue.erase(it);

        GetOwnerSystem()->RemoveDockingSolar(this);
        return true;
    }

    // No match: the system is not told.
    return false;
}

// The dock-bay tick (dt is not read): every queued {port, ship} whose ship has
// reached the bay's docking sphere is handed on to the system, the rest wait.
// Retail: 0x06ce7930
void CSrvEqObj::ProcessDockQueue(float dt)
{
    (void)dt;

    // Ceqobj() once, kept for the whole walk.
    CEqObj* const ce = Ceqobj();

    std::list<DockRequest>::iterator it = m_DockQueue.begin();
    while (it != m_DockQueue.end())
    {
        CSrvGameObject* const shipObj = GetOwnerSystem()->FindObject(it->ShipID, OBJ_SHIP_MASK);
        if (shipObj == nullptr)
        {
            // The ship is gone.
            it = m_DockQueue.erase(it);
            GetOwnerSystem()->RemoveDockingSolar(this);
            continue;
        }

        int const port = it->Port;
        Archetype::CEqObjArchetype::DockingSphere const& sphere = ce->Eqobjarch()->DockingSpheres[port];

        Vector launchPos;
        Matrix launchOrient;
        ce->LaunchPos(launchPos, launchOrient, port);

        // The ship's "hpmount" hardpoint in object space, on its engine index.
        long hpHandle = 0;
        HardpointInfo hp;
        FindHardpointOS(shipObj->GetIndex(), "hpmount", hpHandle, hp);
        Transform hpXform;
        hpXform.rotation = hp.Orient;
        hpXform.translation = hp.Position;

        Transform const* const shipXform = DALib::g_Engine->GetInstanceTransform(shipObj->GetIndex());

        Transform mounted;
        Server_MathEngine()->MulTransform(mounted, *shipXform, hpXform);
        // A plain copy of the transform.
        Transform const copy = mounted;

        // The mount point relative to the launch position.
        Vector const delta = { copy.translation.x - launchPos.x,
                               copy.translation.y - launchPos.y,
                               copy.translation.z - launchPos.z };

        // Both sides stay on the x87 stack, so both are doubles here; <= and
        // unordered keep the ship queued.
        double const distSq = ((double)delta.y * delta.y + (double)delta.z * delta.z) +
                              (double)delta.x * delta.x;
        if (!((double)sphere.Radius * sphere.Radius > distSq))
        {
            ++it;
            continue;
        }

        // This bay's own type bits.
        unsigned int const bits = GetTypeBits();
        if (bits == (bits & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE)))
        {
            GetOwnerSystem()->CompleteDock(shipObj, this);
        }
        else if ((bits & OBJ_JUMP_HOLE) != 0)
        {
            GetOwnerSystem()->CompleteDock(shipObj, this);
        }
        else
        {
            // Mooring points are not a landing. The CEqObj is re-narrowed from
            // the raw object here.
            bool land = true;
            if (sphere.Type == TERM_MOOR_SMALL || sphere.Type == TERM_MOOR_MEDIUM || sphere.Type == TERM_MOOR_LARGE)
                land = false;
            CEqObj* const bay = Ceqobj();
            GetOwnerSystem()->QueueDock(shipObj, this, &bay->GetDockTarget(), &land);
        }

        it = m_DockQueue.erase(it);
        GetOwnerSystem()->RemoveDockingSolar(this);
    }
}

// Retail: 0x06ce7c50
bool CSrvEqObj::IsShipQueued(unsigned int shipID) const
{
    for (std::list<DockRequest>::const_iterator it = m_DockQueue.begin(); it != m_DockQueue.end(); ++it)
    {
        if (it->ShipID == shipID)
            return true;
    }
    return false;
}

// Retail: 0x06ce7c80
void CSrvEqObj::DestroyNotify()
{
    // RemoveDockingSolar(this), once per m_DockQueue entry.
    for (std::list<DockRequest>::iterator it = m_DockQueue.begin(); it != m_DockQueue.end(); ++it)
        GetOwnerSystem()->RemoveDockingSolar(this);

    // Unless a player's object in single player.
    if (!(SinglePlayer() && Csimple()->GetOwnerPlayer() != 0))
        Ceqobj()->Disconnect(static_cast<IObjRW*>(this));

    CSrvGameObject::DestroyNotify();
}

// Retail: 0x06ce7d00
void CSrvEqObj::CheckFuses()
{
    RebuildServerEquip();

    // The archetype's fuse list: hull hit points <=
    // HitPointThreshold (unordered skips) lights the fuse at StartOffset.
    CEqObj* const ce = Ceqobj();
    std::vector<Archetype::GroupFuse> const& archFuses = *ce->Eqobjarch()->Fuses;
    for (std::vector<Archetype::GroupFuse>::const_iterator it = archFuses.begin();
         it != archFuses.end(); ++it)
    {
        if (ce->GetHitPts() > it->HitPointThreshold)
            continue;
        LightFuse(0, it->Fuse, SUBOBJ_ID_ROOT, it->StartOffset, -1.0f);
    }

    // Every arch group's own FuseIgnitions, same test on the group's hit
    // points, sub-object = the group's id.
    ArchGrpTraverser walk;
    ArchGroupManager& groups = ce->GetArchGroups();
    for (ArchGroup* group = groups.Traverse(walk); group != nullptr; group = groups.Traverse(walk))
    {
        std::vector<Archetype::GroupFuse> const& groupFuses = *group->FuseIgnitions().Items;
        for (std::vector<Archetype::GroupFuse>::const_iterator it = groupFuses.begin();
             it != groupFuses.end(); ++it)
        {
            if (group->GetHitPoints() > it->HitPointThreshold)
                continue;
            LightFuse(0, it->Fuse, group->GetID(), it->StartOffset, -1.0f);
        }
    }
}

// Retail: 0x06ce7e20
bool CSrvEqObj::Update(float dt)
{
    // Direct call to CSrvGameObject's gate.
    if (!CSrvGameObject::Update(dt))
        return false;

    // Weapons-offline repair pass, only while GetWeaponsOffline() is set
    // (Ceqobj() is dereferenced without a null test).
    if (Ceqobj()->GetWeaponsOffline())
    {
        double const now = Timing::Read();
        DamageList repair;
        repair.Cause = DamageCause::WEAPON_RECOVERY;

        // Relative health <= 0 (unordered skips) and more than 60 s (a double)
        // since the last damage: root back to max.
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
            double const since = now - static_cast<CSrvLauncher*>(*it)->LastDamageTime;
            if (!(since > 60.0))
                continue;
            repair.AddDamageEntry(equip->GetID(), equip->GetMaxHitPoints(), DamageEntry::SubObjFate::NONE);
        }

        if (repair.Count != 0)
            ApplyDamageList(repair);
    }

    ProcessDockQueue(dt);

    for (std::list<CServerEquip*>::iterator it = m_ServerEquips.begin();
         it != m_ServerEquips.end(); ++it)
        (*it)->Update(dt);

    m_CargoDecayTimer = dt + m_CargoDecayTimer;
    if (m_CargoDecayTimer > 1.0f)
    {
        DecayCargo(m_CargoDecayTimer);
        m_CargoDecayTimer = 0.0f;
    }

    for (std::list<CServerFuse>::iterator it = m_Fuses.begin(); it != m_Fuses.end(); ++it)
        it->Burn(dt);

    return !IsDestroyed();
}

// Retail: 0x06ce8080
bool CSrvEqObj::Destroy(int kind, unsigned int objID)
{
    // The first destroy only: latch m_DeathFuseLit.
    if (!m_DeathFuseLit)
    {
        m_DeathFuseLit = 1;

        if (Csimple()->GetOwnerPlayer() == 0)
        {
            // An AI object killed outright (DESTROY_FUSE) first gets its death
            // fuse, if the controller hands out a lifetime.
            if (kind == DESTROY_FUSE)
            {
                // The controller's DEATH_FUSE_LIT event.
                DeathFuseLitMessage ev;
                ev.SystemID = 0;
                ev.ObjID = 0;
                ev.ObjType = 0;
                ev.Lifetime = 0.0f;
                ev.SystemID = GetOwnerSystem()->GetSystemInfo()->NicknameID;
                ev.ObjID = GetID();
                GetType(ev.ObjType);
                Server_ControllerDispatch(0, pub::Controller::Message::DEATH_FUSE_LIT, &ev);

                if (ev.Lifetime > 0.0f && LightFuse(objID, g_DeathCommFuse, SUBOBJ_ID_NONE, 0.0f, ev.Lifetime))
                {
                    // Behavior event EVENT_OBJECT_DYING with the own id (no
                    // null test on Ceqobj()).
                    IBehaviorManager* const behavior = Ceqobj()->GetBehaviorInterface();
                    if (behavior != nullptr)
                    {
                        unsigned int selfID = GetID();
                        BehaviorManagerEvent event;
                        event.EventType = BehaviorManagerEvent::EVENT_OBJECT_DYING;
                        event.Data = &selfID;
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
            // A player's ship died in multiplayer: PLAYER_DIED with the player's
            // id to every active player, counted in g_ServerStats.
            Server_BroadcastGroupControl(BaseGroupMessage::PLAYER_DIED, OwnerPlayer());
            ++g_ServerStats.PlayerDeathCount;
        }
    }

    Csimple()->SetHitPts(0.0f);

    // The controller's OBJECT_DESTROYED event.
    ObjectDestroyedMessage ev;
    ev.ObjID = GetID();
    ev.KillerID = objID;
    ev.SystemID = GetOwnerSystem()->GetSystemInfo()->NicknameID;
    ev.OwnerPlayer = Csimple()->GetOwnerPlayer();
    ev.Kind = kind;
    ev.Position = GetPosition();
    if (kind == DESTROY_FUSE)
        CollectDroppableEquip(ev.DroppedEquip);
    Server_ControllerDispatch(0, pub::Controller::Message::OBJECT_DESTROYED, &ev);

    GetOwnerSystem()->OnObjectDestroyed(this, kind);
    DestroyNotify();

    if (kind == DESTROY_FUSE)
    {
        Explode();
        if (SinglePlayer() || Csimple()->GetOwnerPlayer() == 0)
            DropLoot(ev.DroppedEquip);
    }
    return true;
}

// Only Destroy calls it. The owner player through Csimple(); the null Csimple()
// yields for a non-simple object is dereferenced, as in the original.
// Retail: 0x06ce83c0
unsigned int CSrvEqObj::OwnerPlayer() const
{
    return Csimple()->GetOwnerPlayer();
}

// Retail: 0x06ce8400
void CSrvEqObj::Explode()
{
    IDString const& explosionArch = Ceqobj()->GetArchetype()->ExplosionArch;
    if (explosionArch.IsEmpty())
        return;

    Archetype::Explosion const* const blast = Archetype::GetExplosion(explosionArch);
    if (blast == nullptr)
        return;

    // Every test is against the double 0.0001: the radius must
    // exceed it, and so must one of impulse / hull damage / energy damage.
    if (!((double)blast->Radius > 0.0001))
        return;
    if (!((double)blast->Impulse > 0.0001) &&
        !((double)blast->HullDamage > 0.0001) &&
        !((double)blast->EnergyDamage > 0.0001))
        return;

    ExplosionDamageEvent event;
    event.ExplodingObjID = 0;
    event.InflictorID = 0;
    event.Cause = DamageCause::EXPLOSION;
    event.ExplosionArch = nullptr;
    event.SkipCollisionGroup = nullptr;
    event.ExplodingObjID = GetID();
    event.InflictorID = GetID();
    event.Cause = DamageCause::EXPLOSION;
    event.Position = GetPosition();
    event.ExplosionArch = blast;
    event.SkipCollisionGroup = PhySys::GetCollisionGroup(m_Object);

    GetOwnerSystem()->Explode(event);
}

// Retail: 0x06ce8510
void CSrvEqObj::CollectDroppableEquip(std::vector<EquipDesc>& out)
{
    // One EquipDesc for the whole walk (GetEquipDesc refills it).
    EquipDesc desc;
    EquipTraverser walk;
    for (;;)
    {
        // Ceqobj() re-narrowed every iteration.
        CEquip* const equip = Ceqobj()->GetEquipManager().Traverse(walk);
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

// Retail: 0x06ce8760
void CSrvEqObj::DropLoot(std::vector<EquipDesc> const& descs)
{
    std::vector<FLootRecord> loot;
    if (!descs.empty())
        loot.reserve(descs.size());

    // BuildLoot per desc while fewer than six records' worth were
    // produced.
    int total = 0;
    for (std::vector<EquipDesc>::const_iterator it = descs.begin(); it != descs.end(); ++it)
    {
        if (total >= 6)
            break;
        total += BuildLoot(*it, loot);
    }

    // Loot mode 2.
    if (!loot.empty())
        GetOwnerSystem()->CreateLoot(GetID(), 2, loot.data(), (int)loot.size());
}

// Retail: 0x06ce88d0
void CSrvEqObj::RebuildServerEquip()
{
    ClearServerEquip();
    EquipTraverser walk;
    for (;;)
    {
        // Ceqobj() re-narrowed every iteration.
        CEquip* const equip = Ceqobj()->GetEquipManager().Traverse(walk);
        if (equip == nullptr)
            break;
        CreateServerEquip(equip->GetID());
    }
}

// Retail: 0x06ce8930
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

// Retail: 0x06ce8990
void CSrvEqObj::CreateServerEquip(unsigned short equipID)
{
    // No null test on the equip.
    CEquip* const equip = Ceqobj()->GetEquipManager().FindByID(equipID);

    // One wrapper per type, pushed at the end of m_ServerEquips.
    switch (equip->GetType())
    {
    case EQUIP_TYPE_GUN:
        m_ServerEquips.push_back(new CSrvGun(equip, this));
        break;
    case EQUIP_TYPE_CM_DROPPER:
        m_ServerEquips.push_back(new CSrvCounterMeasureDropper(equip, this));
        break;
    case EQUIP_TYPE_MINE_DROPPER:
        m_ServerEquips.push_back(new CSrvMineDropper(equip, this));
        break;
    case EQUIP_TYPE_THRUSTER:
        m_ServerEquips.push_back(new CSrvThruster(equip, this));
        break;
    case EQUIP_TYPE_REPAIR_DROID:
        m_ServerEquips.push_back(new CSrvRepairDroid(equip, this));
        break;
    case EQUIP_TYPE_TRACTOR:
        m_ServerEquips.push_back(new CSrvTractor(equip, this));
        break;
    default:         // no wrapper
        break;
    }
}

// The loot records one EquipDesc becomes; returns how many were appended.
// Retail: 0x06cebe80
int CSrvEqObj::BuildLoot(EquipDesc const& desc, std::vector<FLootRecord>& out)
{
    int built = 0;

    Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(desc.ArchID);
    if (arch == nullptr)
        return 0;

    // The contents are the equip itself at Health * its hit points; the loot
    // object is GetLootAppearance() at its own hit points.
    FLootRecord record;
    record.ID = 0;
    record.Arch = nullptr;
    record.HitPts = 0.0f;
    record.Count = 0;
    record.MarkForPlayer = 0;
    record.NameID = 0;
    record.CanAITractor = 1;
    record.Mission = 0;
    record.ContentsArch = arch;
    record.ContentsHitPts = desc.Health * arch->HitPts;
    Archetype::CEquipmentArchetype* const appearance = arch->GetLootAppearance();
    record.Arch = appearance;
    record.HitPts = appearance->HitPts;
    record.Mission = desc.Mission ? 1 : 0;

    record.Orientation = GetTransform().rotation;
    record.Position = GetPosition();

    // Mounted equipment starts at its own centre: a cargo stack at its pod's
    // (GetContainer()), anything external at its own. Otherwise (not found, or
    // neither) the desc's hardpoint on this object.
    if (!desc.IsInternal())
    {
        bool placed = false;
        CEquip* const equip = Ceqobj()->GetEquipManager().FindByID(desc.ID);
        if (equip != nullptr)
        {
            CExternalEquip const* mounted = nullptr;
            if (equip->GetType() == EQUIP_TYPE_CARGO)
                mounted = static_cast<CExternalEquip const*>(static_cast<CECargo*>(equip)->GetContainer());
            else
                mounted = CExternalEquip::Cast(equip);
            if (mounted != nullptr)
            {
                mounted->GetCenterOfMass(record.Position);
                placed = true;
            }
        }
        if (!placed)
            HardpointPosition(GetIndex(), desc.Hardpoint.Value, &record.Position, nullptr);
    }

    FLIDMaker* const maker = FLIDMaker::GetInstance();
    int remaining = desc.Count;
    int const perContainer = arch->UnitsPerContainer;
    if (remaining <= 0)
        return built;

    do
    {
        // At most six records unless it is a mission item.
        if (!desc.Mission && built > 5)
            return built;

        // min(remaining, per container) is compared unsigned.
        record.ID = maker->AllocateObjectID();
        record.Count = ((unsigned)remaining > (unsigned)perContainer)
                           ? perContainer
                           : remaining;

        record.Velocity = GetVelocity();

        // A random push: Scale = rand() / 32768 (kept as a double), a random
        // unit vector times 2 * Scale (each component rounded to float), times
        // 15, added.
        double const scale = (double)rand() * 3.0517578125e-05;
        Vector const direction = RandomOnUnitSphere();
        Vector const push = { (float)((scale + scale) * direction.x),
                              (float)((scale + scale) * direction.y),
                              (float)((scale + scale) * direction.z) };
        Vector const kick = { push.x * 15.0f, push.y * 15.0f, push.z * 15.0f };
        record.Velocity.x = kick.x + record.Velocity.x;
        record.Velocity.y = record.Velocity.y + kick.y;
        record.Velocity.z = record.Velocity.z + kick.z;

        // A random spin about the orientation's first and third columns:
        // A, B = rand() / 32768 * 0.8 - 0.4 (in double, each rounded to float);
        // AngularVelocity = col0 * A + col2 * B.
        float const spinA = (float)((double)rand() * 3.0517578125e-05 *
                                               0.800000011920929 - 0.4000000059604645);
        float const col0X = record.Orientation.e[0][0] * spinA;
        float const col0Y = record.Orientation.e[1][0] * spinA;
        float const col0Z = record.Orientation.e[2][0] * spinA;
        float const spinB = (float)((double)rand() * 3.0517578125e-05 *
                                               0.800000011920929 - 0.4000000059604645);
        // The x and y products stay on the x87 stack before the add; only z's
        // product is stored as float first.
        float const col2Z = record.Orientation.e[2][2] * spinB;
        record.AngularVelocity.x =
            (float)((double)record.Orientation.e[0][2] * spinB + col0X);
        record.AngularVelocity.y =
            (float)((double)record.Orientation.e[1][2] * spinB + col0Y);
        record.AngularVelocity.z = col2Z + col0Z;

        out.push_back(record);

        ++built;
        remaining -= record.Count;
    } while (remaining > 0);

    return built;
}

// One attached equip -> one loot record.
// Retail: 0x06cec260
bool CSrvEqObj::BuildEquipLoot(CAttachedEquip const* equip, FLootRecord& out)
{
    out.ID = FLIDMaker::GetInstance()->AllocateObjectID();
    out.Arch = equip->EquipArch();
    float const hitPts = equip->GetHitPoints();
    out.HitPts = hitPts;

    if (equip->GetType() == EQUIP_TYPE_CARGO_POD)
    {
        // A cargo pod carries its stack.
        CECargo* const cargo = CECargoPod::Cast(equip)->GetCargo();
        out.ContentsArch = cargo->EquipArch();
        out.ContentsHitPts = cargo->GetHitPoints();
        out.Count = (int)cargo->GetCount();
    }
    else
    {
        out.ContentsHitPts = hitPts;
        out.ContentsArch = out.Arch;
        out.Count = 1;
    }

    // As in the original, this is then overwritten with the engine's instance
    // position.
    equip->GetCenterOfMass(out.Position);

    // The engine's position and orientation of the root instance.
    long const instance = equip->GetRootIndex();
    Vector const* const position = DALib::g_Engine->GetInstancePosition(instance);
    out.Position = *position;
    Matrix const* const orientation = DALib::g_Engine->GetInstanceOrientation(instance);
    out.Orientation = *orientation;

    // Only the second out vector is used.
    Vector unused1;
    Vector impulse;
    Vector unused2;
    ComputeExplosiveImpulses(instance, unused1, impulse, unused2);

    // Scaled by ChildImpulse / Mass.
    Archetype::CAttachedEquipmentArchetype const* const arch = equip->AttachedEquipArch();
    // The quotient stays on the x87 stack; each component is rounded once.
    double const impulseScale = (double)arch->ChildImpulse / equip->AttachedEquipArch()->Mass;
    impulse.x = (float)(impulse.x * impulseScale);
    impulse.y = (float)(impulse.y * impulseScale);
    impulse.z = (float)(impulse.z * impulseScale);

    // A jitter factor in [0.75, 1.25), in double.
    double const jitter = (double)rand() * 3.0517578125e-05 * 0.5 + 0.75;
    impulse.x = (float)(jitter * impulse.x);
    impulse.y = (float)(jitter * impulse.y);
    impulse.z = (float)(jitter * impulse.z);

    equip->GetVelocity(out.Velocity);
    out.Velocity.x = impulse.x + out.Velocity.x;
    out.Velocity.y = impulse.y + out.Velocity.y;
    out.Velocity.z = impulse.z + out.Velocity.z;

    // rand() order: the FIRST value goes to y, the second to x, the third to z.
    float const spinY = (float)rand() * 3.0517578125e-05f;
    float const spinX = (float)rand() * 3.0517578125e-05f;
    float const spinZ = (float)rand() * 3.0517578125e-05f;
    out.AngularVelocity = {spinX, spinY, spinZ};

    // Normalised and scaled to rand() / 32768 * 3 + 2 (in double); one rounding
    // of the factor.
    double const spin = (double)rand() * 3.0517578125e-05 * 3.0 + 2.0;
    double const length = sqrt((double)spinX * spinX +
                               (double)spinY * spinY +
                               (double)spinZ * spinZ);
    float const factor = (float)(spin / length);
    out.AngularVelocity.x = factor * out.AngularVelocity.x;
    out.AngularVelocity.y = factor * out.AngularVelocity.y;
    out.AngularVelocity.z = factor * out.AngularVelocity.z;

    out.Mission = equip->IsTemporary() ? 1 : 0;
    return true;
}

// Retail: 0x06cec4d0
bool CSrvEqObj::LightFuse(unsigned int sourceID, IDString const& fuseID, unsigned short subObjID,
                       float atT, float lifetime)
{
    bool foundFlag = false;
    bool ignited = false;

    // A copy of this fuse is already burning: re-ignite it. Lifetime is not
    // applied here; it is only rewritten to -1.0f, and that is what the
    // broadcast below carries.
    for (std::list<CServerFuse>::iterator it = m_Fuses.begin(); it != m_Fuses.end() && !foundFlag; ++it)
    {
        if (it->Name().ID != fuseID.ID)
            continue;
        foundFlag = true;
        ignited = it->IgniteAt(sourceID, subObjID, atT);
        if (lifetime != -1.0f)
            lifetime = -1.0f;
    }

    if (!foundFlag)
    {
        // The prototype from ServerFuseDB. The original reads the value of
        // whatever node find() returns (the head on a miss) and tests it for
        // null; here it is read only for a real node.
        std::map<unsigned, CServerFuse*>& db = ServerFuseDB::Get();
        std::map<unsigned, CServerFuse*>::iterator found = db.find(fuseID.ID);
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

            // A local copy is appended and destroyed.
            {
                CServerFuse copy(*proto);
                m_Fuses.push_back(copy);
            }
            CServerFuse& lit = m_Fuses.back();

            lit.SetOwner(this);
            lit.RandomizeActions();

            if (!m_DeathFuseLit && lit.HasDestroyRoot())
            {
                // The first fuse that destroys the root: the controller's
                // DEATH_FUSE_LIT event.
                m_DeathFuseLit = 1;
                DeathFuseLitMessage ev;
                ev.SystemID = 0;
                ev.ObjID = 0;
                ev.ObjType = 0;
                ev.Lifetime = 0.0f;
                ev.SystemID = GetOwnerSystem()->GetSystemInfo()->NicknameID;
                ev.ObjID = GetID();
                GetType(ev.ObjType);
                Server_ControllerDispatch(0, pub::Controller::Message::DEATH_FUSE_LIT, &ev);

                // The fuse's own lifetime below the controller's: take the
                // controller's, which replaces the Lifetime argument as well.
                if (lit.Lifetime() < ev.Lifetime)
                {
                    lifetime = ev.Lifetime;
                    lit.OverrideLifetime(ev.Lifetime);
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

    // Tell the system.
    if (GetOwnerSystem() != nullptr && ignited)
    {
        ServerBurnFuseInfo info;
        info.SourceID = sourceID;
        info.ObjectID = GetID();
        info.FuseID = fuseID.ID;
        info.SubObjID = subObjID;
        info.Pad_0x0e = 0;
        info.AtT = atT;
        info.Lifetime = lifetime;
        info.Lit = 1;
        info.Pad_0x19[0] = 0;
        info.Pad_0x19[1] = 0;
        info.Pad_0x19[2] = 0;
        GetOwnerSystem()->BroadcastFuse(info);
    }
    return foundFlag;
}

// Retail: 0x06cec7f0
bool CSrvEqObj::UnlightFuse(IDString const& fuseID, unsigned short subObjID, float atT)
{
    // The first burning copy of fuseID only.
    bool found = false;
    for (std::list<CServerFuse>::iterator it = m_Fuses.begin(); it != m_Fuses.end() && !found; ++it)
    {
        if (it->Name().ID != fuseID.ID)
            continue;
        found = true;
        if (!it->UnBurn(subObjID, atT))
            continue;
        if (GetOwnerSystem() == nullptr)
            continue;

        ServerBurnFuseInfo info;
        info.SourceID = 0;
        info.ObjectID = GetID();
        info.FuseID = fuseID.ID;
        info.SubObjID = subObjID;
        info.Pad_0x0e = 0;
        info.AtT = atT;
        info.Lifetime = -1.0f;
        info.Lit = 0;
        info.Pad_0x19[0] = 0;
        info.Pad_0x19[1] = 0;
        info.Pad_0x19[2] = 0;
        GetOwnerSystem()->BroadcastFuse(info);
    }
    return found;
}

// Forwards to IsDeathFuseBurning, which is not const; the const_cast only bridges
// the const IObjInspect declaration.
// Retail: 0x06ce6890
bool CSrvEqObj::IsDying() const
{
    return const_cast<CSrvEqObj*>(this)->IsDeathFuseBurning();
}

// Retail: 0x06cec910
void CSrvEqObj::DecayCargo(float elapsed)
{
    DamageList decay;
    decay.Cause = DamageCause::LOOT_DECAY;

    // Not a solar, and the equipment manager has decaying cargo
    // (GetDecayingCargoCount() > 0, signed). The CEqObj null is dereferenced, as
    // in the original.
    CEqObj* const ce = Ceqobj();
    bool decayFlag = true;
    if (ce != nullptr && IsObjectClass(ce, CObject::CLASS_SOLAR))
        decayFlag = false;
    if (!(ce->GetEquipManager().GetDecayingCargoCount() > 0))
        decayFlag = false;

    // A valid owning player with an open trade (TradeOffer) freezes the decay.
    unsigned int const owner = Csimple()->GetOwnerPlayer();
    if (g_Players.IsValid(owner) && g_Players[owner].TradeOffer != nullptr)
        return;
    if (!decayFlag)
        return;

    // Every cargo stack (non-const traversal).
    EquipTraverser walk(EQUIP_TYPE_CARGO);
    for (CEquip* equip = ce->GetEquipManager().Traverse(walk); equip != nullptr; equip = ce->GetEquipManager().Traverse(walk))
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

    if (decay.Count != 0)
        ApplyDamageList(decay);
}
