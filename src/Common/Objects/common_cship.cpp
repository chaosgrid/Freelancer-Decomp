// CShip: the ship game object, with AnimScriptRef and the helpers only ships use.
//
// init builds the ship from its archetype; update runs targeting and following, and launch
// starts a ship from a dock.
//
// Retail: Common.dll, Common\CShip.cpp.

#include "common_cobject.h"
#include "Objects/common_cobject_internal.h" // CmnCobject::RotateWorldToObjectSpace, GetObjectDBSystemID
#include "bit_cast.h"  // BitCast
#include "x86math.h"
#include "x87_trig.h"   // retail's inline FSIN / FCOS (CShip::generate_follow_offset)

#include "common_cobjdb.h"
#include "common_goods.h"
#include "common_physys.h"
#include "common_spatial.h" // ISpatialPartition, SpatialQueryResult (CShip::update)
#include "common_net.h"
#include "common_animdb.h"  // AnimDB::Add/Rem (common_animdb.cpp)
#include "common_iface.h"
#include "common_universe.h"

#include "DALib.h"

#include <cmath>
#include <cstdint>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

using CmnCobject::GetObjectDBSystemID;
using CmnCobject::RotateWorldToObjectSpace;

namespace
{
    const char g_CShipSource[] = "E:\\FL\\Scratch\\Source\\Common\\CShip.cpp";

    // 0x1ff0000: CInternalEquip's family (EQUIP_TYPE_CARGO..EQUIP_TYPE_ARMOR).
    const int INTERNAL_EQUIP_MASK = EQUIP_TYPE_CARGO | EQUIP_TYPE_ENGINE | EQUIP_TYPE_POWER |
                                   EQUIP_TYPE_SCANNER | EQUIP_TYPE_TRACTOR | EQUIP_TYPE_REPAIR_DROID |
                                   EQUIP_TYPE_INTERNAL_FX | EQUIP_TYPE_TRADE_LANE | EQUIP_TYPE_ARMOR;
    static_assert(INTERNAL_EQUIP_MASK == 0x1ff0000, "the 0x1ff0000 traverser mask");
}


CShip::CShip()
    : CEqObj(CLASS_SHIP)
    , PhySys::CController()
{
    // FUN_062b0670. The PhySys::CController base is +0x1a4; m_FormationLeader (retail +0x1b8),
    // m_FollowLeader (retail +0x1e0) and m_Target (retail +0x220) default-construct to zero.
    m_GroupID = 0;
    m_FormationSpeed = 0.0f;
    m_JumpedOut = 0;
    m_AtmosphereSolar = nullptr;
    // Deviation: the original leaves m_GroupNameID (retail +0x21c) unwritten.
    m_GroupNameID = 0;
    m_SubTargetIndex = SUBOBJ_ID_NONE;
    m_FormationOffset.x = 0.0f;
    m_FormationOffset.y = 0.0f;
    m_FormationOffset.z = 0.0f;
    m_FollowOffset.x = 0.0f;
    m_FollowOffset.y = 0.0f;
    m_FollowOffset.z = 0.0f;
    m_Steering.SetOwner(this);          // CNudgeEngine::SetOwner by ICF
    m_NudgeEngine.SetOwner(this);
    m_StrafeEngine.SetOwner(this);      // inlined in retail: retail +0x294 = this
    m_Throttle = 0.0f;                  // retail +0x29c..retail +0x2b8
    m_ThrustPower = 0.0f;
    m_MaxThrustPower = 0.0f;
    m_BayDoorCounter = 0;
    m_BayState = BAY_CLOSED;
    m_TradelaneSpeed = 0.0f;
    m_UsingTradelane = 0;
    m_IsPlayer = 0;
    m_AngularDragFactor = 1.0f;
    // m_GunStats (retail +0x2c8) is zeroed by its own member ctor.
    m_GunStatsDirty = 1;

    // Retail reserves inline for the two IObjRW-watcher vectors and through FUN_062b5100 for
    // the CSimple-watcher vector.
    m_FormationFollowers.reserve(16);
    m_FollowFollowers.reserve(16);
    m_Targeters.reserve(16);
}

AnimScriptRef::~AnimScriptRef()
{
    // FUN_0629abd0; inlined in ~CShip.
    Release();
}

void AnimScriptRef::Release()
{
    if (m_Index != -1)
    {
        DALib::g_Anim->StopPlayback(m_Index);                          // slot 0x38
        DALib::g_Anim->DestroyScript(reinterpret_cast<void*>(m_Index));                  // slot 0x28
        m_Index = -1;
    }
}

// FUN_06287bb0. No callers in Common.dll, Server.dll or freelancer.exe (exported only because
// the class is). Retail has CSimple's, CEqObj's and PhySys::Controller's copy constructors
// inlined here; the port calls them, then copies the CShip fields. The
// watcher vectors are copied exact-size with the Watcher copy ctor, as std::vector does.
CShip::CShip(CShip const& other)
    : CEqObj(other)
    , PhySys::CController(other)
    // The CSteering/CNudgeEngine/CStrafeEngine copy ctors match retail, including not
    // retargeting OwnerShip to `this`. ActionDB's implicit copy is retail's two-dword copy.
    // m_FormationLeader re-watches the other ship's leader (null when W is 0 or 8).
    , m_FormationLeader(other.m_FormationLeader)
    , m_FormationFollowers(other.m_FormationFollowers)
    , m_FollowLeader(other.m_FollowLeader)
    , m_FollowFollowers(other.m_FollowFollowers)
    , m_Targeters(other.m_Targeters)
    , m_Target(other.m_Target)
    , m_BayAnim(other.m_BayAnim)
    , m_Steering(other.m_Steering)
    , m_NudgeEngine(other.m_NudgeEngine)
    , m_StrafeEngine(other.m_StrafeEngine)
    , m_Actions(other.m_Actions)
{
    m_GroupID = other.m_GroupID;
    m_FormationOffset = other.m_FormationOffset;
    m_FormationSpeed = other.m_FormationSpeed;
    m_FollowOffset = other.m_FollowOffset;
    m_JumpedOut = other.m_JumpedOut;
    m_AtmosphereSolar = other.m_AtmosphereSolar;
    m_GroupNameID = other.m_GroupNameID;
    m_SubTargetIndex = other.m_SubTargetIndex;

    m_Throttle = other.m_Throttle;
    m_ThrustPower = other.m_ThrustPower;
    m_MaxThrustPower = other.m_MaxThrustPower;
    m_BayDoorCounter = other.m_BayDoorCounter;
    m_BayState = other.m_BayState;
    m_TradelaneSpeed = other.m_TradelaneSpeed;
    m_UsingTradelane = other.m_UsingTradelane;
    m_IsPlayer = other.m_IsPlayer;
    m_AngularDragFactor = other.m_AngularDragFactor;
    m_GunStatsDirty = other.m_GunStatsDirty;
    m_GunStats = other.m_GunStats;
}

CShip::~CShip()
{
    // FUN_062b09b0. flush_animations is inlined (called by name, no virtual dispatch); the rest
    // is member destruction in reverse declaration order.
    m_Actions.Free();
    CShip::FlushAnimations();
}

void CShip::InitPhysics(Vector const& velocity, Vector const& angularVelocity)
{
    // FUN_062b2850. Default dampings kept (unlike CGuided); enableCollisions is written 1 then
    // 0; Name = _itoa(Id, radix 24); no null test on the archetype. The bytes retail leaves
    // unwritten are zero here.
    PhySys::CreateParms phy;
    memset(&phy, 0, sizeof(phy));
    phy.linearDamping = PhySys::g_DefaultLinearDamping;
    phy.angularDamping.x = PhySys::g_DefaultAngularDamping.x;
    phy.angularDamping.y = PhySys::g_DefaultAngularDamping.y;
    phy.angularDamping.z = PhySys::g_DefaultAngularDamping.z;
    phy.type = PhySys::ANIM_TECHNIQUE_MERGED;
    _itoa((int)m_ID, phy.name, 0x18);
    phy.mass = m_Archetype->m_Mass;
    phy.systemID = GetObjectDBSystemID(m_ObjectDB);
    phy.enableCollisions = 0;
    if (m_Archetype->m_HasRotationInertia)
    {
        phy.hasInertia = 1;
        phy.inertia.x = m_Archetype->m_RotationInertiaX;
        phy.inertia.y = m_Archetype->m_RotationInertiaY;
        phy.inertia.z = m_Archetype->m_RotationInertiaZ;
    }

    PhySys::BuildIVPReal(this, phy);

    if (m_BodyPtr == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: CShip::init_physics(): Failed to create ivp_real for %s. Expect a crash.",
              "E:\\FL\\Scratch\\Source\\Common\\CShip.cpp", 0x5c7, m_Archetype->m_DAArchetype.m_Value);
        return;
    }

    PhySys::AddToVelocity(this, velocity);
    PhySys::AddToAngularVelocityOS(this, RotateWorldToObjectSpace(m_Orientation, angularVelocity));
}

void CShip::Init(CreateParms const& parms)
{
    // FUN_062b2690
    CEqObj::Init(parms);

    m_GroupNameID = parms.groupNameID;                                  // Parms +0xec
    m_UsingTradelane = parms.usingTradelane;                          // Parms +0xf4

    // The base this ship sits in learns the current system (IBase slot 0x58).
    Universe::IBase* const base = Universe::GetBase(m_DockingBaseID);
    if (base != nullptr)
    {
        Universe::ISystem const* const system = m_ObjectDB->GetZoneDB();
        base->SetSystem(system->GetID());
    }

    EnableControllers();                                             // vtable +0x60

    // Bay door animation (+0xdc; only its first byte is tested). No null test on Anim.
    Archetype::CShipArchetype const* const shipArch = Shiparch();
    if (shipArch->m_BayDoorAnim.m_Value[0] != '\0')
    {
        unsigned long const playID = DALib::g_Anim->PlayScript(AsOpaqueDword(m_Archetype->m_AnimIndex),
                                                             m_EngineInstanceID,
                                                             shipArch->m_BayDoorAnim.m_Value,
                                                             nullptr, nullptr);
        m_BayAnim.m_Index = (int)playID;
    }

    // Guns that need no ammo start active. The walk ends at the first entry CEGun::cast
    // rejects; no null test on the projectile.
    EquipTraverser gunWalk(EQUIP_TYPE_GUN);
    for (CEGun* gun = CEGun::Cast(m_EquipManager.Traverse(gunWalk)); gun != nullptr;
         gun = CEGun::Cast(m_EquipManager.Traverse(gunWalk)))
    {
        Archetype::CProjectileArchetype const* const proj =
            static_cast<Archetype::CProjectileArchetype const*>(gun->m_Projectile);
        if (!proj->m_RequiresAmmo)
            gun->Activate(true);
    }

    // m_MaxThrustPower (retail +0x2a4) is not reset here; one float rounding per add.
    EquipTraverser powerWalk(EQUIP_TYPE_POWER);
    for (CEquip* power = m_EquipManager.Traverse(powerWalk); power != nullptr;
         power = m_EquipManager.Traverse(powerWalk))
    {
        float const capacity = power->IsDestroyed()
            ? 0.0f : static_cast<Archetype::CPowerArchetype const*>(power->m_Arch)->m_ThrustCapacity;
        m_MaxThrustPower = (float)((double)capacity + m_MaxThrustPower);
    }
    m_ThrustPower = m_MaxThrustPower;

    m_Steering.Activate(true);                                          // CNudgeEngine::Activate by ICF
    m_NudgeEngine.Activate(true);

    // +0x160 = Parms +0x5c.
    m_DockingBaseID = parms.dockingBaseID;
    InitDockingPoints(parms.dockingBaseID);

    Reputation::Vibe::SetRank(m_VibeID, parms.rank);                    // Parms +0xf0

    m_IsPlayer = (m_OwnerPlayer != 0) ? 1 : 0;
}

CEquip* CShip::AllocEquip(unsigned short equipID, Archetype::CEquipmentArchetype* arch,
                           bool missionFlag)
{
    // FUN_062b0c40. Sizes: engine 0x58, thruster 0x64, tractor 0x60. No null test on Arch;
    // retail also falls back to CEqObj::alloc_equip on a null allocation.
    int const classType = (int)arch->GetClassType();
    if (classType == Archetype::A_CLASS_ENGINE)
        return new CEEngine(this, equipID, static_cast<Archetype::CEngineArchetype const*>(arch), missionFlag);
    if (classType == Archetype::A_CLASS_THRUSTER)
        return new CEThruster(this, equipID, static_cast<Archetype::CThrusterArchetype const*>(arch), missionFlag);
    if (classType == Archetype::A_CLASS_TRACTOR)
        return new CETractor(this, equipID, static_cast<Archetype::CTractorArchetype const*>(arch), missionFlag);
    return CEqObj::AllocEquip(equipID, arch, missionFlag);
}

bool CShip::IsCruiseActive() const
{
    CEquip* equip = const_cast<CEquip*>(m_EquipManager.FindFirst(EQUIP_TYPE_ENGINE));
    CEEngine* engine = CEEngine::Cast(equip);
    if (engine == nullptr)
        return false;
    return engine->m_CruiseActive != 0;
}

bool CShip::IsUsingTradelane() const
{
    return m_UsingTradelane != 0;
}

unsigned CShip::GetName() const
{
    // FUN_062b5f70 (ICF-shared with CSimple). No null test.
    return (unsigned)m_Archetype->m_IDsName;
}

bool CShip::AnyThrustersOn() const
{
    // FUN_062b1660
    EquipTraverser walk(EQUIP_TYPE_THRUSTER);
    CEquip* equip = const_cast<EquipManager&>(m_EquipManager).Traverse(walk);
    while (equip != nullptr)
    {
        if (equip->IsActive())
            return true;
        equip = const_cast<EquipManager&>(m_EquipManager).Traverse(walk);
    }
    return false;
}

bool CShip::GetTgtLeadFirePos(Vector& outPos) const
{
    // FUN_062b1480. Target is retail +0x220.
    IObjRW* const targetObj = m_Target.Get();
    if (targetObj != nullptr)
    {
        IObjInspect const* const targetInspect = targetObj;
        return GetTgtLeadFirePos(targetInspect, outPos);
    }
    return GetTgtLeadFirePos(nullptr, outPos);
}

unsigned short CShip::GetSubTarget() const
{
    // FUN_062b2300 (retail +0x228)
    return m_SubTargetIndex;
}

IObjRW* CShip::GetTarget() const
{
    // FUN_062b23c0
    return m_Target.Get();
}

void CShip::SetTarget(IObjRW* newTarget)
{
    // FUN_062b23e0. Old and new target ships are told about this targeter.
    if (m_Target.Get() == newTarget)
        return;

    IObjRW* const oldTarget = m_Target.Get();
    if (oldTarget != nullptr)
    {
        CObject* const oldObj = const_cast<CObject*>(oldTarget->Cobject()); // slot +0x150
        if (oldObj != nullptr && IsObjectClass(oldObj, CObject::CLASS_SHIP))
            static_cast<CShip*>(oldObj)->NotifySetTarget(this, false);
    }

    if (newTarget != nullptr)
    {
        CObject* const newObj = const_cast<CObject*>(newTarget->Cobject());
        if (newObj != nullptr && IsObjectClass(newObj, CObject::CLASS_SHIP))
            static_cast<CShip*>(newObj)->NotifySetTarget(this, true);
    }

    m_Target.Watch(newTarget);
}

Vector CShip::GetNudgeVec() const
{
    // FUN_062b1700 (m_NudgeEngine retail +0x258, vector at retail +0x274)
    return m_NudgeEngine.GetNudgeVec();
}

StrafeDir CShip::GetStrafeDir() const
{
    // FUN_062b1740 (m_StrafeEngine retail +0x280, dword at retail +0x298)
    return (StrafeDir)m_StrafeEngine.GetStrafe();
}

ShipGunStats const& CShip::GetGunStats() const
{
    // FUN_062b14f0. Rebuilds the cache when m_GunStatsDirty (retail +0x2c4) is set.
    if (m_GunStatsDirty != 0)
    {
        m_GunStatsDirty = 0;
        m_GunStats.m_ActiveGunCount = 0;
        m_GunStats.m_AvgMuzzleVelocity = 0.0f;
        m_GunStats.m_MaxMunitionRange = 0.0f;
        m_GunStats.m_ActiveMissileCount = 0;
        m_GunStats.m_MaxActiveMissileRange = 0.0f;

        bool const playerShip = m_IsPlayer != 0;
        EquipTraverser walk(EQUIP_TYPE_GUN);
        CEquip* equip = const_cast<EquipManager&>(m_EquipManager).Traverse(walk);
        while (equip != nullptr)
        {
            // AI ships skip their auto-turret guns.
            if (equip->IsFunctioning())
            {
                Archetype::CGunArchetype const* gunArch = static_cast<Archetype::CGunArchetype const*>(equip->EquipArch());
                if (playerShip || !gunArch->m_AutoTurret)
                {
                    CEGun* const gun = static_cast<CEGun*>(equip);
                    // The munition's Seeker (+0x90) tells missiles from guns.
                    if (gun->MunitionArch()->m_Seeker == 0)
                    {
                        ++m_GunStats.m_ActiveGunCount;
                        float const range = gun->GetMunitionRange();
                        if (m_GunStats.m_MaxMunitionRange < range)
                            m_GunStats.m_MaxMunitionRange = range;
                        m_GunStats.m_AvgMuzzleVelocity += gunArch->m_MuzzleVelocity;
                    }
                    else
                    {
                        ++m_GunStats.m_ActiveMissileCount;
                        float const range = gun->GetMunitionRange();
                        if (m_GunStats.m_MaxActiveMissileRange < range)
                            m_GunStats.m_MaxActiveMissileRange = range;
                    }
                }
            }
            equip = const_cast<EquipManager&>(m_EquipManager).Traverse(walk);
        }

        if (m_GunStats.m_ActiveGunCount != 0)
            m_GunStats.m_AvgMuzzleVelocity /= (float)(m_GunStats.m_ActiveGunCount);
        else
            m_GunStats.m_AvgMuzzleVelocity = 0.0f;
    }

    return m_GunStats;
}

bool CShip::GetFarthestActiveGunRange(float& outRange) const
{
    // FUN_062b14b0. Guns first, then missiles.
    ShipGunStats const& stats = GetGunStats();
    if (stats.m_ActiveGunCount != 0)
    {
        outRange = stats.m_MaxMunitionRange;
        return true;
    }
    if (stats.m_ActiveMissileCount != 0)
    {
        outRange = stats.m_MaxActiveMissileRange;
        return true;
    }
    outRange = 0.0f;
    return false;
}

double CShip::GetCargoHoldRemaining() const
{
    // FUN_062b3040. Cargo counts are widened as unsigned; one float rounding
    // per add. m_HoldSize (+0x100, no null test); over-full or unordered gives 0, otherwise the
    // remainder unrounded in ST0.
    float used = 0.0f;
    EquipTraverser walk(INTERNAL_EQUIP_MASK);
    for (CEquip* equip = const_cast<EquipManager&>(m_EquipManager).Traverse(walk); equip != nullptr;
         equip = const_cast<EquipManager&>(m_EquipManager).Traverse(walk))
    {
        if (equip->m_Type == EQUIP_TYPE_CARGO)
            used = (float)((double)(static_cast<CECargo const*>(equip)->m_Count) *
                                      equip->m_Arch->m_Volume + used);
        else
            used = (float)((double)(used) + equip->m_Arch->m_Volume);
    }

    float const hold = Shiparch()->m_HoldSize;
    if (used <= hold)
        return (double)hold - used;
    return 0.0f;
}

int CShip::GetRepairKitCapacityRemaining() const
{
    // FUN_062b30f0. m_NanobotLimit +0x140 (no null test); -1 means unlimited. Only the first
    // repair-kit stack counts.
    Archetype::CShipArchetype const* const shipArch = Shiparch();
    int const limit = shipArch->m_NanobotLimit;
    if (limit == -1)
        return limit;

    EquipTraverser walk(EQUIP_TYPE_CARGO);
    CEquip* equip = const_cast<EquipManager&>(m_EquipManager).Traverse(walk);
    while (equip != nullptr)
    {
        if (equip->m_Arch->GetClassType() == Archetype::A_CLASS_REPAIR_KIT)
        {
            int const count = (int)(static_cast<CECargo*>(equip))->m_Count;
            if (count > limit)
                return 0;
            return limit - count;
        }
        equip = const_cast<EquipManager&>(m_EquipManager).Traverse(walk);
    }
    return limit;
}

int CShip::GetShieldBatteryCapacityRemaining() const
{
    // FUN_062b3180. As get_repair_kit_capacity_remaining with m_ShieldBatteryLimit (+0x144).
    Archetype::CShipArchetype const* const shipArch = Shiparch();
    int const limit = shipArch->m_ShieldBatteryLimit;
    if (limit == -1)
        return limit;

    EquipTraverser walk(EQUIP_TYPE_CARGO);
    CEquip* equip = const_cast<EquipManager&>(m_EquipManager).Traverse(walk);
    while (equip != nullptr)
    {
        if (equip->m_Arch->GetClassType() == Archetype::A_CLASS_SHIELD_BATTERY)
        {
            int const count = (int)(static_cast<CECargo*>(equip))->m_Count;
            if (count > limit)
                return 0;
            return limit - count;
        }
        equip = const_cast<EquipManager&>(m_EquipManager).Traverse(walk);
    }
    return limit;
}

int CShip::GetAmmoCapacityRemaining(Archetype::CEquipmentArchetype const* arch) const
{
    // FUN_062b3210
    return GetAmmoCapacityRemaining(arch->GetID());
}

int CShip::GetAmmoCapacityRemaining(unsigned equipArchID) const
{
    // FUN_062b3220. The limit is MAX_PLAYER_AMMO (DAT_063ed1d4, read from the constants INI).
    // Only the first cargo stack with that id counts; a non-ammo class gives -1.
    int const limit = g_MaxPlayerAmmo;
    if (equipArchID == 0)
        return -1;

    EquipTraverser walk(EQUIP_TYPE_CARGO);
    for (CEquip* equip = const_cast<EquipManager&>(m_EquipManager).Traverse(walk); equip != nullptr;
         equip = const_cast<EquipManager&>(m_EquipManager).Traverse(walk))
    {
        if (equip->m_Arch->m_Nickname.m_ID != equipArchID)
            continue;

        Archetype::AClassType const classType = equip->m_Arch->GetClassType();
        if (classType != Archetype::A_CLASS_MUNITION &&
            classType != Archetype::A_CLASS_MINE &&
            classType != Archetype::A_CLASS_COUNTER_MEASURE)
            return -1;

        int const count = (int)(static_cast<CECargo const*>(equip))->m_Count;
        if (count > limit)
            return 0;
        return limit - count;
    }
    return limit;
}

int CShip::GetSpaceForCargoType(Archetype::CEquipmentArchetype const* cargoArch) const
{
    // FUN_062b32e0. No null test on CargoArch or the archetype. A non-positive or unordered
    // Volume skips the hold step; the class limits still apply.
    int spaceForType = 0x7fffffff;
    float const itemVolume = cargoArch->m_Volume;
    if (itemVolume > 0.0f)
    {
        // As get_cargo_hold_remaining, inlined.
        float used = 0.0f;
        EquipTraverser walk(INTERNAL_EQUIP_MASK);
        for (CEquip* equip = const_cast<EquipManager&>(m_EquipManager).Traverse(walk); equip != nullptr;
             equip = const_cast<EquipManager&>(m_EquipManager).Traverse(walk))
        {
            if (equip->m_Type == EQUIP_TYPE_CARGO)
                used = (float)((double)(static_cast<CECargo const*>(equip)->m_Count) *
                                          equip->m_Arch->m_Volume + used);
            else
                used = (float)((double)(used) + equip->m_Arch->m_Volume);
        }

        double const hold = Shiparch()->m_HoldSize;
        double const remaining = (used <= hold) ? (hold - used) : 0.0;
        spaceForType = (int)std::floor(remaining / itemVolume);
    }

    // The smaller of the hold space and the class limit; retail recomputes the limit for the
    // return.
    switch (cargoArch->GetClassType())
    {
    case Archetype::A_CLASS_REPAIR_KIT:
    {
        int const kitRemaining = GetRepairKitCapacityRemaining();
        if (spaceForType < kitRemaining)
            return spaceForType;
        return GetRepairKitCapacityRemaining();
    }
    case Archetype::A_CLASS_SHIELD_BATTERY:
    {
        int const batteryRemaining = GetShieldBatteryCapacityRemaining();
        if (spaceForType < batteryRemaining)
            return spaceForType;
        return GetShieldBatteryCapacityRemaining();
    }
    case Archetype::A_CLASS_MUNITION:
    case Archetype::A_CLASS_MINE:
    case Archetype::A_CLASS_COUNTER_MEASURE:
        if (spaceForType >= GetAmmoCapacityRemaining(cargoArch->m_Nickname.m_ID))
            spaceForType = GetAmmoCapacityRemaining(cargoArch->m_Nickname.m_ID);
        return spaceForType;
    default:
        return spaceForType;
    }
}

wchar_t const* CShip::GetPilotName() const
{
    // FUN_062b3630. GetName's result is ignored; null when the lookup fails.
    wchar_t const* wideName = nullptr;
    FmtStr fmt1;
    FmtStr fmt2;
    Reputation::Vibe::GetName(this->m_VibeID, fmt1, fmt2, wideName);
    return wideName;
}

bool CShip::IsLaunching() const
{
    // FUN_062b1a00
    return m_Actions.Find("Launch") != nullptr;
}

bool CShip::IsJumping() const
{
    // FUN_062b1a20
    return m_Actions.Find("JumpIn") != nullptr;
}

bool CShip::IsEnemy(IObjInspect* otherInspect)
{
    // OtherInspect is not null-tested (freelancer.exe 00544a70 filters nulls).
    CObject const* const delegate = otherInspect->Cobject();
    if (delegate == nullptr)
        return false;
    if (!IsObjectClass(delegate, CObject::CLASS_EQ_OBJ))
        return false;

    // Directional: the other's attitude towards this ship.
    int const thisVibeID = m_VibeID;
    int const otherVibeID = static_cast<CEqObj const*>(delegate)->m_VibeID;
    float attitude;
    int const result = Reputation::Vibe::AttitudeTowards(otherVibeID, thisVibeID, attitude);
    if (result != 0)
        return false;

    // Unordered is not an enemy.
    return attitude <= -0.6f;
}

unsigned CShip::GetGroupName() const
{
    // FUN_062b2640
    if (m_GroupNameID != 0)
        return m_GroupNameID;
    unsigned affiliation = 0;
    int result = Reputation::Vibe::GetAffiliation(m_VibeID, affiliation, false);
    if (result == 0)
        return Reputation::GetName(affiliation);
    return 0;
}

int CShip::GetTargetedEnemyCount()
{
    // FUN_062b24a0
    int count = 0;
    for (std::vector<SimpleWatcher>::const_iterator it = m_Targeters.begin(); it != m_Targeters.end(); ++it)
    {
        if (it->Get() != nullptr)
            ++count;
    }
    return count;
}

IObjRW* CShip::GetFollowLeader()
{
    // FUN_062b4ee0
    return m_FollowLeader.Get();
}

int CShip::GetFormationFollowerCount()
{
    // FUN_062b4a90
    int count = 0;
    for (std::vector<ObjRWWatcher>::const_iterator it = m_FormationFollowers.begin();
         it != m_FormationFollowers.end(); ++it)
    {
        if (it->Get() != nullptr)
            ++count;
    }
    return count;
}

int CShip::GetFormationFollowers(IObjRW** const outFollowers, unsigned int maxCount)
{
    // FUN_062b4ac0. Counts every live follower but stores only the first MaxCount. No null
    // test on OutFollowers.
    unsigned count = 0;
    for (std::vector<ObjRWWatcher>::const_iterator it = m_FormationFollowers.begin();
         it != m_FormationFollowers.end(); ++it)
    {
        IObjRW* const follower = it->Get();
        if (follower != nullptr)
        {
            if (count < maxCount)
                outFollowers[count] = follower;
            ++count;
        }
    }
    return (int)count;
}

FormationRtype CShip::AddFormationFollower(IObjRW* follower)
{
    // FUN_062b4810. Only a ship that is its own formation leader (retail +0x1b8 watcher, compared by
    // get_id, vtable +0x20) accepts followers.
    IObjRW* const leader = m_FormationLeader.Get();
    if (leader == nullptr)
    {
        return FORMATION_RTYPE_NOT_LEADER;
    }
    if (leader->GetID() != m_ID)
    {
        return FORMATION_RTYPE_NOT_LEADER;
    }

    // The first cleared slot takes the follower; a live slot with the same get_id() means it
    // is already there. A null Follower skips the walk and is appended as an empty watcher.
    bool placed = false;
    if (follower != nullptr)
    {
        for (std::vector<ObjRWWatcher>::iterator it = m_FormationFollowers.begin();
             it != m_FormationFollowers.end(); ++it)
        {
            IObjRW* const existing = it->Get();
            if (existing == nullptr)
            {
                it->Watch(follower);
                placed = true;
                break;
            }
            if (existing->GetID() == follower->GetID())
            {
                placed = true;
                break;
            }
        }
    }

    if (!placed)
    {
        // Vector insert FUN_062b5200.
        ObjRWWatcher const temp(follower);
        m_FormationFollowers.push_back(temp);
    }

    // Inlined in retail.
    RecalculateFormationSpeed();
    return FORMATION_RTYPE_OK;
}

FormationRtype CShip::AddFollowFollower(IObjRW* follower)
{
    // FUN_062b4d10. No null test on Follower. Same slot reuse as add_formation_follower.
    if (follower->GetID() == m_ID)
        return FORMATION_RTYPE_SELF;

    for (std::vector<ObjRWWatcher>::iterator it = m_FollowFollowers.begin();
         it != m_FollowFollowers.end(); ++it)
    {
        IObjRW* const existing = it->Get();
        if (existing == nullptr)
        {
            it->Watch(follower);
            return FORMATION_RTYPE_OK;
        }
        if (existing->GetID() == follower->GetID())
            return FORMATION_RTYPE_OK;
    }

    ObjRWWatcher const temp(follower);
    m_FollowFollowers.push_back(temp);
    return FORMATION_RTYPE_OK;
}

bool CShip::GenerateFollowOffset(IObjInspect const* inspect, Transform& outOffset) const
{
    // FUN_062b4f10
    if (inspect == nullptr)
        return false;

    // Retail calls get_id() once up front and drops the result.
    (void)inspect->GetID();

    // Index counts every slot, cleared ones included, from 1.
    int index = 1;
    std::vector<ObjRWWatcher>::const_iterator it = m_FollowFollowers.begin();
    for (; it != m_FollowFollowers.end(); ++it)
    {
        IObjRW* const existing = it->Get();
        if (existing != nullptr && existing->GetID() == inspect->GetID())
            break;
        ++index;
    }
    if (it == m_FollowFollowers.end())
        return false;

    // Signed C division.
    int const slot = index - 1;
    int const ring = slot / 4 + 1;
    int const quad = slot % 4;

    // Each product rounded once.
    Vector offset;
    offset.x = (float)((double)(50.0f) * ring);  // DAT_0639e6d4 = 50.0f
    offset.y = (float)((double)(0.0f) * ring);   // DAT_06399408 = 0.0f
    offset.z = (float)(ring * (double)(20.0f));  // DAT_0639b21c = 20.0f

    // A = Quad * pi (float, DAT_0639d208) * 0.5 (double, DAT_0639df88). x87 quirk: FCOS runs on
    // the unrounded A, FSIN on the rounded one.
    double const angle = (double)(quad) * (double)(3.1415927f) * 0.5;
    float const angleRounded = (float)(angle);
    float const cos = X87CosF(angle);
    float const sin = X87SinF((double)(angleRounded));
    Matrix spin;
    spin.e[0][0] = cos;
    spin.e[0][1] = -sin;
    spin.e[0][2] = 0.0f;
    spin.e[1][0] = sin;
    spin.e[1][1] = cos;
    spin.e[1][2] = 0.0f;
    spin.e[2][0] = 0.0f;
    spin.e[2][1] = 0.0f;
    spin.e[2][2] = 1.0f;

    Vector rotated;
    Acquire3DMathEngine()->TransformMatrix(rotated, spin, offset);
    outOffset.translation = rotated;

    // vtable +0x64; only the centre is used.
    Vector center;
    (void)GetPhysicalRadiusR(center);

    Matrix const orient = m_Orientation;
    Acquire3DMathEngine()->TransformMatrix(rotated, orient, outOffset.translation);

    outOffset.translation.x = (float)((double)(rotated.x) + center.x);
    outOffset.translation.y = (float)((double)(rotated.y) + center.y);
    outOffset.translation.z = (float)((double)(rotated.z) + center.z);
    outOffset.rotation = orient;
    return true;
}

unsigned CShip::GetTradelaneEntranceRing()
{
    // FUN_062b1810, tail jump to FUN_062c2320. No lane action, no ring. The original repeats
    // the null test after the base adjustment from IAction to LaneAction; ActionDB::Find
    // returns null or a live action, so one test is enough.
    IAction* const action = m_Actions.Find("LaneAction");
    if (action == nullptr)
        return 0;
    CLaneAction const* const lane = static_cast<CLaneAction const*>(action);
    if (lane->m_EntranceRing == nullptr)
        return 0;
    return lane->m_EntranceRing->GetID();
}

unsigned CShip::GetTradelaneExitRing()
{
    // FUN_062b1840, tail jump to FUN_062c2330: CLaneAction +0x24 (m_LegStartXform.ring), the
    // ring the current leg starts at, not m_ExitRing (+0x20). Once under way this is the last
    // ring passed; before the first hop it is the entrance ring.
    IAction* const action = m_Actions.Find("LaneAction");
    if (action == nullptr)
        return 0;
    CLaneAction const* const lane = static_cast<CLaneAction const*>(action);
    if (lane->m_LegStartXform.ring == nullptr)
        return 0;
    return lane->m_LegStartXform.ring->GetID();
}

float CShip::GetTradelaneSpeed()
{
    // FUN_062b17c0 (retail +0x2bc, retail +0x2b8)
    if (m_UsingTradelane != 0)
        return m_TradelaneSpeed;
    return 0.0f;
}

int CShip::GoTradelane(IObjInspect const* entranceRing, IObjInspect const* exitRing,
                        IObjRW* tradelaneObj, bool fastExit, float speed)
{
    // FUN_062b1960. operator_new (retail size 0xfc), ctor 062c1220; the IAction base (+0x0c)
    // goes to ActionDB::add with no null test.
    m_UsingTradelane = 1;
    m_Actions.Add(new CLaneAction(entranceRing, exitRing, tradelaneObj, fastExit, speed));
    return 0;
}

void CShip::AirlockIn(Vector const& pos, Matrix const& orient)
{
    // FUN_062b2ff0. The last call is vtable +0x7c, beam_object (PhySys::BeamR), which also
    // moves every attached child.
    m_Throttle = 1.0f;
    CEquip* engineEquip = const_cast<CEquip*>(m_EquipManager.FindFirst(EQUIP_TYPE_ENGINE));
    if (engineEquip != nullptr)
    {
        if (!engineEquip->IsActive())
        {
            engineEquip->Activate(true);
        }
    }
    BeamObject(pos, orient, false);
}

float CShip::CloseBay()
{
    // FUN_062b2c10. Bay states: 0 closed, 1 closing, 2 open, 3 opening.
    m_BayDoorCounter -= 1;
    if (m_BayDoorCounter != 0)
    {
        // Other open requests remain: the stored duration, unrounded. No Anim / handle test.
        return DALib::g_Anim->GetStoredDuration(m_BayAnim.m_Index);
    }

    if (m_BayState != BAY_OPENING && m_BayState != BAY_OPEN)
        return 0.0f;
    if (m_BayAnim.m_Index == -1)
    {
        m_BayState = BAY_CLOSED;
        return 0.0f;
    }

    m_BayState = BAY_CLOSING;
    DALib::g_Anim->EvalPlayback(m_BayAnim.m_Index, 1, -2.0f, 1.0f, nullptr, AsOpaqueDword(1.0f),
                              AsOpaqueDword(1.0f), nullptr);   // slot 0x2c
    AnimDB::Add(m_BayAnim.m_Index);
    float const result = DALib::g_Anim->GetStoredDuration(m_BayAnim.m_Index);   // slot 0x40

    if (m_Notify != nullptr)
    {
        unsigned char open = 0;
        Notify(INotify::BAY_STATE_CHANGED, &open);
    }

    // Shields come back on when the bay closes.
    EquipTraverser walk(EQUIP_TYPE_SHIELD);
    for (CEquip* equip = m_EquipManager.Traverse(walk); equip != nullptr;
         equip = m_EquipManager.Traverse(walk))
    {
        equip->Activate(true);
    }
    return result;
}

void CShip::JumpIn(IObjRW* jumpObj, Vector const& pos, Matrix const& orient, float duration)
{
    // FUN_062b2d40. operator_new(0x68) with the CJumpInAction ctor inlined; no null test.
    m_Actions.Add(new CJumpInAction(jumpObj, pos, orient, duration));

}

void CShip::CollectForceComponents(float throttleVal, ThrustEquipType thrustType,
                                     float& outForceX, float& outForceY) const
{
    // FUN_062b4540. Every accumulation is rounded to float.
    Archetype::CShipArchetype const* const shipArch = Shiparch();
    outForceX = 0.0f;
    outForceY = 0.0f;

    if (thrustType == THRUST_EQUIP_ENGINE)
    {
        CEEngine* const engine = CEEngine::Cast(const_cast<CEquip*>(m_EquipManager.FindFirst(EQUIP_TYPE_ENGINE)));
        if (engine != nullptr)
        {
            outForceX = (float)((double)(engine->GetThrust(throttleVal)) + outForceX);
            outForceY = (float)((double)(engine->GetLinearDrag()) + outForceY);
        }
    }
    else if (thrustType == THRUST_EQUIP_THRUSTER)
    {
        // The thruster walk stops at the first entry CEThruster::cast rejects.
        CEEngine* const engine = CEEngine::Cast(const_cast<CEquip*>(m_EquipManager.FindFirst(EQUIP_TYPE_ENGINE)));
        if (engine != nullptr)
        {
            outForceX = (float)((double)(engine->GetThrust(throttleVal)) + outForceX);
            outForceY = (float)((double)(engine->GetLinearDrag()) + outForceY);
        }

        EquipTraverser trav(EQUIP_TYPE_THRUSTER);
        for (CEThruster* thruster = CEThruster::Cast(const_cast<EquipManager&>(m_EquipManager).Traverse(trav));
             thruster != nullptr;
             thruster = CEThruster::Cast(const_cast<EquipManager&>(m_EquipManager).Traverse(trav)))
        {
            outForceX = (float)((double)(thruster->GetThrust()) + outForceX);
        }
    }
    else if (thrustType == THRUST_EQUIP_CRUISE)
    {
        CEEngine* const engine = CEEngine::Cast(const_cast<CEquip*>(m_EquipManager.FindFirst(EQUIP_TYPE_ENGINE)));
        if (engine != nullptr)
        {
            outForceX = (float)((double)(engine->GetCruiseThrust(throttleVal)) + outForceX);
            outForceY = (float)((double)(engine->GetCruiseDrag()) + outForceY);
        }
    }
    else if (thrustType == THRUST_EQUIP_TRADELANE)
    {
        // m_NudgeForce +0x120.
        outForceX = (float)((double)(throttleVal) * shipArch->m_NudgeForce + outForceX);
        CEEngine* const engine = CEEngine::Cast(const_cast<CEquip*>(m_EquipManager.FindFirst(EQUIP_TYPE_ENGINE)));
        if (engine != nullptr)
            outForceY = (float)((double)(engine->GetLinearDrag()) + outForceY);
    }

    // LinearDrag +0x104; zone (+0xa4) slot +0x58 times m_ZoneImmersion (+0xa8).
    outForceY = (float)((double)(shipArch->m_LinearDrag) + outForceY);
    float const baseDrag = outForceY;
    if (m_CurrentZone != nullptr)
        outForceY = (float)((double)(m_CurrentZone->GetDragModifier()) * m_ZoneImmersion * baseDrag +
                                       outForceY);   // ZONE 0633ad70
}

void CShip::CollectAngularForceComponents(unsigned axis, float throttleVal,
                                             float& outTorqueX, float& outTorqueY) const
{
    // FUN_062b4700. m_AngularDragFactor retail +0x2c0; no null test on the archetype. Any other axis
    // leaves OutTorqueY untouched.
    outTorqueX = m_Steering.GetAxisSteeringTorque(axis, throttleVal);
    Archetype::CShipArchetype const* const shipArch = Shiparch();
    float const dragX = m_AngularDragFactor * shipArch->m_AngularDragX;
    float const dragY = m_AngularDragFactor * shipArch->m_AngularDragY;
    float const dragZ = m_AngularDragFactor * shipArch->m_AngularDragZ;
    if (axis == 0)
        outTorqueY = dragX;
    else if (axis == 1)
        outTorqueY = dragY;
    else if (axis == 2)
        outTorqueY = dragZ;
}

double CShip::GetLinearDrag() const
{
    // FUN_062b3730. No null test on the archetype. Returns double: the zone-scaled drag is left
    // unrounded in ST0 and the three CEEngine callers keep it on the FPU.
    Archetype::CShipArchetype const* const shipArch = Shiparch();
    float totalDrag = shipArch->m_LinearDrag;

    CEEngine* const engine = CEEngine::Cast(const_cast<CEquip*>(m_EquipManager.FindFirst(EQUIP_TYPE_ENGINE)));
    if (engine != nullptr && engine->IsActive())
    {
        if (engine->m_CruiseActive != 0)
            totalDrag = (float)((double)(engine->GetCruiseDrag()) + totalDrag);
        else
            totalDrag = (float)((double)(engine->GetLinearDrag()) + totalDrag);
    }

    if (m_CurrentZone != nullptr)
        return (double)m_CurrentZone->GetDragModifier() * totalDrag;   // ZONE 0633ad70

    return totalDrag;
}

Vector CShip::GetAngularDrag() const
{
    // FUN_062b37b0. AngularDrag +0x108/+0x10c/+0x110; no null test on the archetype.
    Vector outDrag;
    Archetype::CShipArchetype const* const shipArch = Shiparch();
    outDrag.x = m_AngularDragFactor * shipArch->m_AngularDragX;
    outDrag.y = m_AngularDragFactor * shipArch->m_AngularDragY;
    outDrag.z = m_AngularDragFactor * shipArch->m_AngularDragZ;
    return outDrag;
}

float CShip::GetTimeToAccelerate(float forceOverMass, float mass, float drag,
                                    float fromSpeed, float toSpeed) const
{
    // FUN_062b42f0 (double stands for the unrounded x87 value). Only an ordered "less than"
    // returns 0; NaN goes on.
    if ((double)(fromSpeed) * toSpeed < 0.0)
        return 0.0f;
    if (fromSpeed < 0.0f)
        return 0.0f;
    if (toSpeed < 0.0f)
        return 0.0f;

    float const force = forceOverMass * mass;

    // No zero test on Force.
    if (drag == 0.0f)
        return (float)(((double)(toSpeed) - fromSpeed) *
                                  ((double)(mass) / force));

    // ToSpeed is capped at 0.99 of terminal speed; with a non-positive terminal it is raised to
    // 0.01 (double 0639e6b0).
    double const terminal = (double)(force) / drag;
    float const terminalF = (float)(terminal);
    if (terminal > 0.0)
    {
        double const cap = (double)(terminalF) * 0.99f;
        if (toSpeed > cap)
            toSpeed = (float)(cap);
    }
    else if (terminalF <= 0.0f)
    {
        if (toSpeed < 0.01)
            toSpeed = 0.01f;
    }

    // The gap is tested unrounded and used rounded.
    double const gap = (double)(fromSpeed) - terminalF;
    if (gap == 0.0)
        return 0.0f;
    float const gapF = (float)(gap);

    double const ratio = ((double)(toSpeed) - terminalF) / gapF;
    if (!(ratio > 0.0))
        return 0.0f;
    return (float)(-(std::log(ratio) * mass / drag));
}

float CShip::GetDistanceTravelled(float forceOverMass, float mass, float drag,
                                    float fromSpeed, float time) const
{
    // FUN_062b4440. NaN passes every test. All on the x87 stack.
    if (time < 0.0f)
        return 0.0f;
    if (drag < 0.01f)
        return 0.0f;
    if (fromSpeed < 0.0f)
        fromSpeed = 0.0f;
    if (time > 1000.0f)
        time = 1000.0f;

    double const terminal = (double)(mass) / drag * forceOverMass;
    double const decay = std::exp(-1.0 / mass * drag * time);
    return (float)(terminal * time + ((1.0 - decay) * ((fromSpeed - terminal) * mass)) / drag);
}

float CShip::GetInitialSpeedToCoastDistance(float a, float b, float c) const
{
    // FUN_062b44f0. NaN passes.
    if (a <= 0.0f)
        return 0.0f;
    if (c < 0.01f)
        return 0.0f;
    if (b < 0.0f)
        return 0.0f;
    return (float)((double)(a) / b * c);
}

void CShip::do_simulation_controller(IVP_Event_Sim* eventSim, IVP_U_Vector<IVP_Core>* coreList)
{
    // FUN_0628f050, an empty body.
    (void)eventSim;
    (void)coreList;
}

namespace
{
// Inlined at the head of every CShip angular query (CObject::get_moment_of_inertia).
Vector ShipMomentOfInertia(CShip const* ship)
{
    if (ship->m_BodyPtr != nullptr)
        return PhySys::GetMomentOfInertia(ship);
    Vector zero;
    zero.x = 0.0f;
    zero.y = 0.0f;
    zero.z = 0.0f;
    return zero;
}
}

float CShip::GetTimeToAccelerate(float throttle, float fromSpeed, float toSpeed,
                                    ThrustEquipType thrustType) const
{
    // FUN_062b37f0. NaN passes the clamps. get_mass is vtable +0x6c.
    if (fromSpeed < 0.0f)
        fromSpeed = 0.0f;
    if (toSpeed < 0.0f)
        toSpeed = 0.0f;
    if (throttle > 1.0f)
        throttle = 1.0f;
    else if (throttle < -1.0f)
        throttle = -1.0f;

    if (fromSpeed == 0.0f && throttle == 0.0f)
        return 0.0f;

    float const mass = GetMass();
    if (!(mass > 0.01))
        return 0.0f;

    float force = 0.0f;
    float drag = 0.0f;
    CollectForceComponents(throttle, thrustType, force, drag);
    return GetTimeToAccelerate(force / mass, mass, drag, fromSpeed, toSpeed);
}

float CShip::GetTimeToAccelerateAngularly(float pitchThrottle, float yawThrottle,
                                              float fromAngVel, float toAngVel) const
{
    // FUN_062b3ce0. No archetype test, no zero-inertia guard. Pitch and yaw accelerations are
    // rounded to float; the combined sums and roots stay on the x87 stack until stored.
    Vector const inertia = ShipMomentOfInertia(this);
    Archetype::CShipArchetype const* const shipArch = Shiparch();

    float const pitchAccel = m_Steering.GetAxisSteeringTorque(0, pitchThrottle) / inertia.x;
    float const yawAccel = m_Steering.GetAxisSteeringTorque(1, yawThrottle) / inertia.y;
    float const drag = m_AngularDragFactor * shipArch->m_AngularDragY;

    float const combinedInertia = (float)(
        std::sqrt((double)(inertia.y) * inertia.y + (double)(inertia.x) * inertia.x));
    float const combinedAccel = (float)(
        std::sqrt((double)(yawAccel) * yawAccel + (double)(pitchAccel) * pitchAccel));
    return GetTimeToAccelerate(combinedAccel, combinedInertia, drag, fromAngVel, toAngVel);
}

float CShip::GetTimeToAccelerateAngularly(float throttle, float fromAngVel, float toAngVel) const
{
    // FUN_062b3db0
    Vector const inertia = ShipMomentOfInertia(this);
    Archetype::CShipArchetype const* const shipArch = Shiparch();
    float const rollAccel = m_Steering.GetAxisSteeringTorque(2, throttle) / inertia.z;
    float const drag = m_AngularDragFactor * shipArch->m_AngularDragZ;
    return GetTimeToAccelerate(rollAccel, inertia.z, drag, fromAngVel, toAngVel);
}

float CShip::GetDistanceTravelled(float throttle, float fromSpeed, float time,
                                    ThrustEquipType thrustType) const
{
    // FUN_062b3900
    if (time < 0.0f)
        return 0.0f;
    if (fromSpeed < 0.0f)
        fromSpeed = 0.0f;
    if (throttle > 1.0f)
        throttle = 1.0f;
    else if (throttle < -1.0f)
        throttle = -1.0f;

    float const mass = GetMass();
    if (!(mass > 0.01))
        return 0.0f;

    float force = 0.0f;
    float drag = 0.0f;
    CollectForceComponents(throttle, thrustType, force, drag);

    // The private FUN_062b4440 inlined, but the decay exponent's factor order and the final sum
    // order differ.
    float const accel = force / mass;
    if (time < 0.0f)
        return 0.0f;
    if (drag < 0.01f)
        return 0.0f;
    float const startSpeed = (fromSpeed < 0.0f) ? 0.0f : fromSpeed;
    double const t = (time > 1000.0f) ? 1000.0 : (double)(time);

    double const terminal = (double)(mass) / drag * accel;
    double const decay = std::exp(-1.0 / mass * t * drag);
    return (float)(((1.0 - decay) * ((startSpeed - terminal) * mass)) / drag + terminal * t);
}

float CShip::GetInitialSpeedToCoastDistance(float speed, bool stop) const
{
    // FUN_062b3aa0. Not the private FUN_062b44f0: here it is (drag / mass) * speed. NaN passes.
    if (speed <= 0.0f)
        return 0.0f;

    float const mass = GetMass();
    if (!(mass > 0.01))
        return 0.0f;

    float force = 0.0f;
    float drag = 0.0f;
    CollectForceComponents(0.0f, stop ? THRUST_EQUIP_ENGINE : THRUST_EQUIP_NORMAL, force, drag);

    if (speed <= 0.0f)
        return 0.0f;
    if (drag < 0.01f)
        return 0.0f;
    if (mass < 0.0f)
        return 0.0f;
    return (float)((double)(drag) / mass * speed);
}

float CShip::GetSpeed(float throttleVal, ThrustEquipType thrustType) const
{
    // FUN_062b3c30
    if (throttleVal > 1.0f)
        throttleVal = 1.0f;
    else if (throttleVal < -1.0f)
        throttleVal = -1.0f;

    if (!(GetMass() > 0.01))
        return 0.0f;

    float force = 0.0f;
    float drag = 0.0f;
    CollectForceComponents(throttleVal, thrustType, force, drag);
    if (!(drag > 0.001f))
        return 0.0f;
    return force / drag;
}

float CShip::GetProjectedThrottle(float speed, ThrustEquipType thrustType) const
{
    // FUN_062b3b70. The 0.01f threshold is 0639e6c0; NaN returns 0 or r.
    float direction = 1.0f;
    if (!(speed > 0.0f))
        direction = -1.0f;
    float force = 0.0f;
    float drag = 0.0f;
    CollectForceComponents(direction, thrustType, force, drag);

    if (!(drag >= 0.0f))
        return 0.0f;
    if (!(std::fabs((double)(force)) > (double)(0.01f)))
        return 0.0f;
    double const result = std::fabs((double)(speed)) * drag / force;
    if (!(result > 1.0))
        return (float)(result);
    return 1.0f;
}

float CShip::GetProjectedAxisThrottleXY(float speed) const
{
    // FUN_062b40e0. No archetype test, no zero-inertia guard. Pitch is rounded to float, yaw
    // is not.
    Vector const inertia = ShipMomentOfInertia(this);
    Archetype::CShipArchetype const* const shipArch = Shiparch();
    float const pitchAccel = m_Steering.GetAxisSteeringTorque(0, 1.0f) / inertia.x;
    double const yawAccel = (double)(m_Steering.GetAxisSteeringTorque(1, 1.0f)) / inertia.y;
    float const drag = m_AngularDragFactor * shipArch->m_AngularDragY;
    double const combined = std::sqrt(yawAccel * yawAccel + (double)(pitchAccel) * pitchAccel);
    if (!(std::fabs(combined) > (double)(0.01f)))
        return 0.0f;
    return (float)((double)(drag) * speed / (combined * inertia.y));
}

float CShip::GetProjectedAxisThrottleZ(float speed) const
{
    // FUN_062b41b0. No archetype test, no zero-inertia guard; roll stays unrounded.
    Vector const inertia = ShipMomentOfInertia(this);
    Archetype::CShipArchetype const* const shipArch = Shiparch();
    double const rollAccel = (double)(m_Steering.GetAxisSteeringTorque(2, 1.0f)) / inertia.z;
    float const drag = m_AngularDragFactor * shipArch->m_AngularDragZ;
    if (!(std::fabs(rollAccel) > (double)(0.01f)))
        return 0.0f;
    return (float)((double)(drag) * speed / ((double)(inertia.z) * rollAccel));
}

float CShip::GetAngularSpeedXY(float maxRollRate, float maxPitchRate) const
{
    // FUN_062b4250. No archetype test. Pitch is rounded to float, yaw is not.
    Archetype::CShipArchetype const* const shipArch = Shiparch();
    float const pitchSpeed = (float)((double)(m_Steering.GetAxisSteeringTorque(0, maxRollRate)) /
                                                ((double)(m_AngularDragFactor) * shipArch->m_AngularDragX));
    double const yawSpeed = (double)(m_Steering.GetAxisSteeringTorque(1, maxPitchRate)) /
                            ((double)(m_AngularDragFactor) * shipArch->m_AngularDragY);
    return (float)(std::sqrt(yawSpeed * yawSpeed + (double)(pitchSpeed) * pitchSpeed));
}

float CShip::GetAngularSpeedZ(float maxYawRate) const
{
    // FUN_062b42c0. No archetype test.
    Archetype::CShipArchetype const* const shipArch = Shiparch();
    return (float)((double)(m_Steering.GetAxisSteeringTorque(2, maxYawRate)) /
                              ((double)(m_AngularDragFactor) * shipArch->m_AngularDragZ));
}

float CShip::GetAngularDistanceTravelled(float pitchThrottle, float yawThrottle,
                                            float fromAngVel, float time) const
{
    // FUN_062b3e40. No archetype test, no zero-inertia guard. Pitch is rounded to float, yaw
    // is not; NaN passes the tests.
    Vector const inertia = ShipMomentOfInertia(this);
    Archetype::CShipArchetype const* const shipArch = Shiparch();

    float const pitchAccel = m_Steering.GetAxisSteeringTorque(0, pitchThrottle) / inertia.x;
    double const yawAccel = (double)(m_Steering.GetAxisSteeringTorque(1, yawThrottle)) / inertia.y;
    float const drag = m_AngularDragFactor * shipArch->m_AngularDragY;
    float const combinedAccel = (float)(
        std::sqrt(yawAccel * yawAccel + (double)(pitchAccel) * pitchAccel));
    float const combinedInertia = (float)(
        std::sqrt((double)(inertia.y) * inertia.y + (double)(inertia.x) * inertia.x));

    if (time < 0.0f)
        return 0.0f;
    if (drag < 0.01f)
        return 0.0f;
    double const startSpeed = (fromAngVel < 0.0f) ? 0.0 : (double)(fromAngVel);
    double const t = (time > 1000.0f) ? 1000.0 : (double)(time);

    double const terminal = (double)(combinedAccel) / drag * combinedInertia;
    double const decay = std::exp(-1.0 / combinedInertia * t * drag);
    return (float)(terminal * t + ((1.0 - decay) * ((startSpeed - terminal) * combinedInertia)) / drag);
}

float CShip::GetAngularDistanceTravelled(float throttle, float fromAngVel, float time) const
{
    // FUN_062b3fb0. No archetype test, no zero-inertia guard.
    Vector const inertia = ShipMomentOfInertia(this);
    Archetype::CShipArchetype const* const shipArch = Shiparch();
    float const rollAccel = m_Steering.GetAxisSteeringTorque(2, throttle) / inertia.z;
    float const drag = m_AngularDragFactor * shipArch->m_AngularDragZ;

    if (time < 0.0f)
        return 0.0f;
    if (drag < 0.01f)
        return 0.0f;
    double const startSpeed = (fromAngVel < 0.0f) ? 0.0 : (double)(fromAngVel);
    double const t = (time > 1000.0f) ? 1000.0 : (double)(time);

    // The decay exponent's factor order differs from the 4-parameter overload.
    double const terminal = (double)(rollAccel) / drag * inertia.z;
    double const decay = std::exp(-1.0 / inertia.z * drag * t);
    return (float)(terminal * t + ((1.0 - decay) * ((startSpeed - terminal) * inertia.z)) / drag);
}

float CShip::GetThrottle() const
{
    // FUN_06287b60 (retail +0x29c)
    return m_Throttle;
}

Vector const& CShip::GetAxisThrottle() const
{
    // FUN_06287b70 (retail +0x24c, Steering+0x1c)
    return m_Steering.GetAxisThrottle();
}

float CShip::GetMaxBankAngle() const
{
    // FUN_06287ba0. No null test on the archetype.
    return Shiparch()->m_MaxBankAngle;
}

float CShip::GetThrustPower() const
{
    // FUN_06288240 (retail +0x2a0)
    return m_ThrustPower;
}

float CShip::GetMaxThrustPower() const
{
    // FUN_06288260 (retail +0x2a4)
    return m_MaxThrustPower;
}

float CShip::GetThrustPowerRatio() const
{
    // FUN_06288270
    if (m_MaxThrustPower <= 0.0f)
        return 0.0f;
    return m_ThrustPower / m_MaxThrustPower;
}

enum BayState CShip::GetBayState() const
{
    // FUN_06287b50 (retail +0x2ac). The member of the same name shadows the enum inside CShip, hence
    // the elaborated type specifier.
    return (enum BayState)m_BayState;
}

void CShip::VerifyTarget()
{
    // FUN_062b1190. Drops a sub-target that is no longer part of the target's hierarchy.
    IObjRW* const targetObj = m_Target.Get();
    if (targetObj == nullptr)
    {
        m_SubTargetIndex = SUBOBJ_ID_NONE;
        return;
    }
    if (m_SubTargetIndex == SUBOBJ_ID_NONE)
        return;

    // sub_obj_id_to_inst is vtable +0xf8. Retail fetches cobject() twice.
    long subInst = -1;
    CObject const* const obj = targetObj->Cobject();
    if (obj != nullptr && IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
    {
        CObject const* const eqObj = m_Target.Get()->Cobject();
        CEqObj const* const eq = ObjectCast<CEqObj>(eqObj, CObject::CLASS_EQ_OBJ);
        subInst = eq->SubObjIDToInst(m_SubTargetIndex);
    }

    // get_index is IObjInspect slot 0x1c.
    if (!IsDescendant(m_Target.Get()->GetIndex(), subInst))
        m_SubTargetIndex = SUBOBJ_ID_NONE;
}

bool CShip::GetTgtLeadFirePos(IObjInspect const* targetInspect, Vector& outPos) const
{
    // FUN_062b1290
    if (targetInspect == nullptr)
        return false;

    bool lead = false;
    ShipGunStats const& stats = GetGunStats();
    float rangeSq = 0.0f;

    if (stats.m_ActiveGunCount > 0)
    {
        // Aim at the sub-target's centre of mass (slot 6) when that answers 0, else the
        // object's (slot 5).
        Vector const targetVelocity = targetInspect->GetVelocity();
        Vector targetPos;
        if (targetInspect->GetSubObjCenterOfMass(m_SubTargetIndex, targetPos) != 0)
            targetPos = targetInspect->GetCenterOfMass();

        Vector relPos;
        relPos.x = (float)((double)(targetPos.x) - m_WorldPosition.x);
        relPos.y = (float)((double)(targetPos.y) - m_WorldPosition.y);
        relPos.z = (float)((double)(targetPos.z) - m_WorldPosition.z);
        Vector const shipVelocity = GetVelocity();
        Vector relVel;
        relVel.x = (float)((double)(targetVelocity.x) - shipVelocity.x);
        relVel.y = (float)((double)(targetVelocity.y) - shipVelocity.y);
        relVel.z = (float)((double)(targetVelocity.z) - shipVelocity.z);
        float time = 0.0f;

        // x87: x and y round once, z rounds the product first.
        if (CEGun::ComputeTimeToTgt(relPos, relVel, stats.m_AvgMuzzleVelocity, time))
        {
            float const leadZ = (float)((double)(relVel.z) * time);
            outPos.x = (float)((double)(relVel.x) * time + targetPos.x);
            outPos.y = (float)((double)(relVel.y) * time + targetPos.y);
            outPos.z = (float)((double)(leadZ) + targetPos.z);
            lead = true;
        }

        rangeSq = (float)((double)(stats.m_MaxMunitionRange) * stats.m_MaxMunitionRange);
    }
    else if (stats.m_ActiveMissileCount > 0)
    {
        rangeSq = (float)((double)(stats.m_MaxActiveMissileRange) * stats.m_MaxActiveMissileRange);
    }

    if (!lead)
        outPos = targetInspect->GetPosition();

    // In range only when strictly below (sum order dz, dy, dx).
    double const dx = (double)(outPos.x) - m_WorldPosition.x;
    double const dy = (double)(outPos.y) - m_WorldPosition.y;
    double const dz = (double)(outPos.z) - m_WorldPosition.z;
    double const distSq = dz * dz + dy * dy + dx * dx;
    return distSq < rangeSq;
}

bool CShip::CheckFormationFollowerStatus(float maxDistance)
{
    // FUN_062b4bf0. False when any live follower (no class test) is farther than MaxDistance
    // from its formation slot.
    for (std::vector<ObjRWWatcher>::const_iterator it = m_FormationFollowers.begin();
         it != m_FormationFollowers.end(); ++it)
    {
        IObjRW* const follower = it->Get();
        if (follower == nullptr)
            continue;

        Vector offset;   // IObjInspect slot 0xac
        offset.x = 0.0f;
        offset.y = 0.0f;
        offset.z = 0.0f;
        follower->GetFormationOffset(offset);

        // CI3DMathEngine slot 0x28, this+8 read as one Transform.
        Vector slot;
        Acquire3DMathEngine()->TransformXform(slot, GetTransform(), offset);

        Vector const& followerPos = follower->GetPosition();
        double const dx = (double)(followerPos.x) - slot.x;
        double const dy = (double)(followerPos.y) - slot.y;
        double const dz = (double)(followerPos.z) - slot.z;
        double const s = dz * dz + dy * dy + dx * dx;

        // Approximate distance: the 0x5f3759df inverse square root of S rounded to float, one
        // Newton step against the unrounded S (0.5 = DAT_0639c13c, 1.5 = DAT_0639e6d0), times S.
        float const sRounded = (float)(s);
        int bits = BitCast<int>(sRounded);
        bits = 0x5f3759df - (bits >> 1);
        float const y = BitCast<float>(bits);
        double dist = (double)(y) * y;
        dist *= s;
        dist *= (double)(0.5f);
        dist = (double)(1.5f) - dist;
        dist *= y;
        dist *= s;

        if (dist > maxDistance)
            return false;
    }
    return true;
}

void CShip::FlushAnimations()
{
    // FUN_062b0dd0. AnimDB::Rem runs even for a -1 handle.
    AnimDB::Rem(m_BayAnim.m_Index);
    if (m_BayAnim.m_Index != -1)
    {
        DALib::g_Anim->StopPlayback(m_BayAnim.m_Index);                         // slot 0x38
        DALib::g_Anim->DestroyScript(reinterpret_cast<void*>(m_BayAnim.m_Index));                 // slot 0x28
        m_BayAnim.m_Index = -1;
    }

    CEqObj::FlushAnimations();
}

void CShip::DisableControllers()
{
    // FUN_062b0d30
    CEqObj::DisableControllers();
    m_Steering.DisableController();
    m_NudgeEngine.DisableController();
    m_StrafeEngine.DisableController();
    PhySys::CController::UnRegister(this);
}

void CShip::EnableControllers()
{
    // FUN_062b0d80
    CEqObj::EnableControllers();
    m_Steering.EnableController();
    m_NudgeEngine.EnableController();
    m_StrafeEngine.EnableController();
    PhySys::CController::Register(this, this);
}

// ============================================================================
// CShip::update
// ============================================================================

int CShip::Update(float dt, unsigned flags)
{
    // FUN_062b0e30. Always returns 0; CEqObj::update's result is dropped.
    if ((flags & CObject::NO_ACTIONS) == 0)
        m_Actions.Update(dt);
    CSimple::UpdateZones(dt, flags);
    CEqObj::Update(dt, flags);

    if ((flags & CObject::NO_DYNAMICS) == 0)
    {
        PhySys::Wakeup(this);

        // No null test on the archetype.
        Archetype::CShipArchetype const* const shipArch = Shiparch();
        float drag = shipArch->m_LinearDrag;

        // GetCruiseDrag leaves its sum unrounded in ST0, so the engine drag is double.
        CEEngine* const engine =
            CEEngine::Cast(const_cast<CEquip*>(m_EquipManager.FindFirst(EQUIP_TYPE_ENGINE)));
        if (engine != nullptr && engine->IsActive())
        {
            double const engineDrag = engine->m_CruiseActive != 0 ? engine->GetCruiseDrag()
                                                                 : engine->GetLinearDrag();
            drag = (float)(engineDrag + drag);
        }

        // IZone slot +0x58.
        if (m_CurrentZone != nullptr)
            drag = (float)((double)(m_CurrentZone->GetDragModifier()) * drag);

        // No zero test on the mass.
        float const linearDamping = (float)((double)(drag) / GetMass());

        Vector angularDrag;
        angularDrag.x = (float)((double)(m_AngularDragFactor) * shipArch->m_AngularDragX);
        angularDrag.y = (float)((double)(m_AngularDragFactor) * shipArch->m_AngularDragY);
        angularDrag.z = (float)((double)(m_AngularDragFactor) * shipArch->m_AngularDragZ);

        // No zero test on the inertia.
        Vector const momentOfInertia = PhySys::GetMomentOfInertia(this);
        Vector angularDamping;
        angularDamping.x = (float)((double)(angularDrag.x) / momentOfInertia.x);
        angularDamping.y = (float)((double)(angularDrag.y) / momentOfInertia.y);
        angularDamping.z = (float)((double)(angularDrag.z) / momentOfInertia.z);
        PhySys::SetDamping(this, linearDamping, angularDamping);
    }

    // Bay door animation (slots 0x14 / 0x40): opening becomes open when the stored duration
    // reaches the script's (unordered keeps opening); closing becomes closed at <= 0. No null
    // test on Anim.
    if (m_BayState == BAY_OPENING)
    {
        float const scriptDuration =
            DALib::g_Anim->GetScriptDuration(reinterpret_cast<void*>(m_BayAnim.m_Index));
        float const storedDuration = DALib::g_Anim->GetStoredDuration(m_BayAnim.m_Index);
        if (storedDuration >= scriptDuration)
            m_BayState = BAY_OPEN;
    }
    else if (m_BayState == BAY_CLOSING)
    {
        float const storedDuration = DALib::g_Anim->GetStoredDuration(m_BayAnim.m_Index);
        if (storedDuration <= 0.0f)
            m_BayState = BAY_CLOSED;
    }

    // The atmosphere the ship is inside: IObjDB slot 0x0c bucket 0xfdff, QuerySphere (slot
    // 0x1c) with radius 14000.
    m_AtmosphereSolar = nullptr;

    if (m_ObjectDB != nullptr && PhySys::GetCollisionState(this))
    {
        ISpatialPartition* const bucket = m_ObjectDB->GetBucket(OBJ_SOLAR_NO_WAYPOINT_MASK);
        if (bucket != nullptr)
        {
            Geometry::Sphere query;
            query.center = m_WorldPosition;
            query.radius = 14000.0f;
            SpatialQueryResult found;
            found.capacity = 0x800;
            found.count = 0;
            if ((unsigned)bucket->QuerySphere(&query, &found) != 0)
            {
                for (unsigned i = 0; i < found.count; ++i)
                {
                    // No null test on the narrowed solar: bucket 0xfdff holds solars only, and
                    // a non-solar entry faults as in retail.
                    IObjRW* const candidate = (IObjRW*)found.items[i];
                    CObject const* const obj = candidate->Cobject();
                    CSolar* const solar = ObjectCast<CSolar>(const_cast<CObject*>(obj), CObject::CLASS_SOLAR);
                    if (solar->GetAtmosphereImmersion(m_WorldPosition) > 0.0f)
                    {
                        m_AtmosphereSolar = solar;
                        break;
                    }
                }
            }
        }
    }

    // A target that is no longer targetable (IObjInspect slot 0x34) is dropped.
    if (m_Target.Get() == nullptr || m_Target.Get()->IsTargetable())
        return 0;

    if (m_Target.Get() != nullptr)
    {
        CObject* const targetObj = const_cast<CObject*>(m_Target.Get()->Cobject());
        if (targetObj != nullptr && IsObjectClass(targetObj, CObject::CLASS_SHIP))
            static_cast<CShip*>(targetObj)->NotifySetTarget(this, false);
        m_Target.Set(nullptr);
    }
    m_SubTargetIndex = SUBOBJ_ID_NONE;

    return 0;
}

// ============================================================================
// CShip::open_bay
// ============================================================================

double CShip::OpenBay()
{
    // FUN_062b2aa0. Returns the time until fully open.
    int const oldCounter = m_BayDoorCounter;
    m_BayDoorCounter = oldCounter + 1;
    if (oldCounter != 0)
    {
        // Already requested: Script (slot 0x14) - Stored (slot 0x40, fetched first), returned
        // unrounded. No Anim / handle test.
        float const stored = DALib::g_Anim->GetStoredDuration(m_BayAnim.m_Index);
        float const script = DALib::g_Anim->GetScriptDuration(reinterpret_cast<void*>(m_BayAnim.m_Index));
        return (double)script - stored;
    }

    if (m_BayState != BAY_CLOSING && m_BayState != BAY_CLOSED)
        return 0.0f;
    if (m_BayAnim.m_Index == -1)
    {
        m_BayState = BAY_OPEN;
        return 0.0f;
    }

    m_BayState = BAY_OPENING;
    DALib::g_Anim->EvalPlayback(m_BayAnim.m_Index, 0, -2.0f, 1.0f, nullptr, AsOpaqueDword(1.0f),
                              AsOpaqueDword(1.0f), nullptr);   // slot 0x2c
    AnimDB::Add(m_BayAnim.m_Index);
    float const stored = DALib::g_Anim->GetStoredDuration(m_BayAnim.m_Index);
    float const script = DALib::g_Anim->GetScriptDuration(reinterpret_cast<void*>(m_BayAnim.m_Index));
    float const result = (float)((double)(script) - stored);

    if (m_Notify != nullptr)
    {
        unsigned char open = 1;
        Notify(INotify::BAY_STATE_CHANGED, &open);
    }

    // Shields go down while the bay is open.
    EquipTraverser walk(EQUIP_TYPE_SHIELD);
    for (CEquip* equip = m_EquipManager.Traverse(walk); equip != nullptr;
         equip = m_EquipManager.Traverse(walk))
    {
        equip->Activate(false);
    }
    return result;
}

// ============================================================================
// CShip::notify_set_target
// ============================================================================

void CShip::NotifySetTarget(CShip* targetShip, bool isTarget)
{
    // FUN_062b24d0. TargetShip is the ship that started or stopped targeting this one; no null
    // test.
    if ((targetShip->m_TypeBits & (OBJ_FIGHTER | OBJ_FREIGHTER)) == 0)
        return;
    unsigned const targeterID = targetShip->m_ID;

    if (isTarget)
    {
        // The first cleared slot takes the targeter. No duplicate check.
        for (std::vector<SimpleWatcher>::iterator it = m_Targeters.begin(); it != m_Targeters.end(); ++it)
        {
            if (it->Get() == nullptr)
            {
                it->Watch(targetShip);
                return;
            }
        }
        // Vector insert FUN_062b54f0.
        SimpleWatcher const temp(targetShip);
        m_Targeters.push_back(temp);
        return;
    }

    // Every slot with the targeter's Id is cleared.
    for (std::vector<SimpleWatcher>::iterator it = m_Targeters.begin(); it != m_Targeters.end(); ++it)
    {
        CSimple* const existing = it->Get();
        if (existing != nullptr && existing->m_ID == targeterID)
            it->Set(nullptr);
    }
}

// ============================================================================
// CShip::launch
// ============================================================================

void CShip::Launch(IObjRW* dockObj, CEqObj* baseObj, int dockPortIndex)
{
    // FUN_062b2a20. operator_new(0x78). The bay fields are not touched here.
    CLaunchAction* action = new CLaunchAction(dockObj, baseObj, dockPortIndex);
    m_Actions.Add(action);
    // FUN_062aff80, called unconditionally (also with a null allocation in retail).
    action->Start();
}

// FUN_0632ed40: always 0.
int CShip::GetStatus(char* p1, int p2) const
{
    (void)p1;
    (void)p2;
    return 0;
}

bool CShip::IsPlayer() const
{
    return m_IsPlayer != 0;
}

// ============================================================================
// CShip setters
// ============================================================================

void CShip::SetThrottle(float throttleValue)
{
    // FUN_062b16c0. Also activates an inactive engine.
    m_Throttle = throttleValue;

    CEquip* engineEquip = const_cast<CEquip*>(m_EquipManager.FindFirst(EQUIP_TYPE_ENGINE));
    if (engineEquip != nullptr && !engineEquip->IsActive())
    {
        engineEquip->Activate(true);
    }
}

void CShip::SetAxisThrottle(Vector const& axisThrottleValue)
{
    // Steering +0x1c (retail +0x24c)
    m_Steering.SetAxisThrottle(axisThrottleValue);
}

void CShip::SetNudgeVec(Vector const& nudgeValue)
{
    // m_NudgeEngine +0x1c (retail +0x274)
    m_NudgeEngine.SetNudgeVec(nudgeValue);
}

void CShip::SetStrafeDir(StrafeDir strafeDirValue)
{
    // m_StrafeEngine +0x18 (retail +0x298)
    m_StrafeEngine.SetStrafe((StrafeDir)strafeDirValue);
}

void CShip::SetAngularDragFactor(float factor)
{
    // FUN_06287b90 (retail +0x2c0)
    m_AngularDragFactor = factor;
}

void CShip::SetThrustPower(float power)
{
    // FUN_06288250 (retail +0x2a0)
    m_ThrustPower = power;
}

void CShip::SetSubTarget(unsigned short subTargetID)
{
    // FUN_062b22f0 (retail +0x228)
    m_SubTargetIndex = subTargetID;
}

void CShip::SetGunStatsDirty()
{
    // retail +0x2c4
    m_GunStatsDirty = 1;
}

// ============================================================================
// CShip tradelane methods
// ============================================================================

void CShip::UseTradelane(bool useTradelane)
{
    // FUN_062b17a0 (retail +0x2bc)
    m_UsingTradelane = useTradelane ? 1 : 0;
}

void CShip::StopTradelane()
{
    // FUN_062b17e0. No lane action, nothing to stop.
    IAction* lane = m_Actions.Find("LaneAction");
    if (lane == nullptr)
        return;

    // IAction is CLaneAction's second base, after the 0x0c-byte PhySys::CController.
    CLaneAction* laneAct = static_cast<CLaneAction*>(lane);
    m_UsingTradelane = 0;
    // FUN_062c2350(1): param 1 skips the behaviour dispatch (vtable slot 26) that
    // stop(0) makes on the tradelane target.
    laneAct->Stop(1);
}

void CShip::RequestExitTradelane()
{
    // FUN_062b1870. m_Actions is retail +0x2b0. No lane action, no exit request.
    IAction* const lane = m_Actions.Find("LaneAction");
    if (lane == nullptr)
        return;
    static_cast<CLaneAction*>(lane)->RequestExit();   // FUN_062c2300

    // Every follow follower with a behaviour manager gets the case-4 tradelane event (and a
    // warning is logged per follower). Payload byte +3 is never written.
    for (std::vector<ObjRWWatcher>::const_iterator it = m_FollowFollowers.begin(); it != m_FollowFollowers.end(); ++it)
    {
        IObjRW* const followerRW = it->Get();
        if (followerRW == nullptr)
            continue;
        IBehaviorManager* const behMgr = GetBehaviorManager(followerRW);
        if (behMgr == nullptr)
            continue;

        BehaviorTradelaneEvent payload;
        payload.enteringLane = 0;
        payload.exitRequested = 1;
        payload.fastExit = 0;
        payload.speed = 0.0f;
        payload.Field_0x08 = 0;
        payload.shipID = m_ID;
        payload.entranceID = 0;
        payload.exitID = 0;
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", "E:\\FL\\Scratch\\Source\\Common\\CShip.cpp", 0x3c5,
              "request_exit_tradelane");

        BehaviorManagerEvent event;
        event.type = BehaviorManagerEvent::EVENT_TRADELANE;
        event.data = &payload;
        behMgr->OnEvent(&event);
    }
}

void CShip::SetTradelaneSpeed(float speed)
{
    // retail +0x2b8
    m_TradelaneSpeed = speed;
}

Vector const& CShip::GetFollowOffset()
{
    // FUN_062b4f00 (retail +0x1e8)
    return m_FollowOffset;
}

void CShip::SetFollowOffset(Vector const& offset)
{
    // FUN_062b4ec0
    m_FollowOffset.x = offset.x;
    m_FollowOffset.y = offset.y;
    m_FollowOffset.z = offset.z;
}

// ============================================================================
// CShip formation methods
// ============================================================================

void CShip::SetFollowLeader(IObjRW* leader)
{
    // FUN_062b4e90
    m_FollowLeader.Watch(leader);
}

FormationRtype CShip::RemoveFollowFollower(IObjRW* follower)
{
    // FUN_062b4e20. The slot is cleared, never erased.
    if (follower == nullptr)
        return FORMATION_RTYPE_NOT_FOUND;

    for (std::vector<ObjRWWatcher>::iterator it = m_FollowFollowers.begin();
         it != m_FollowFollowers.end(); ++it)
    {
        IObjRW* const existing = it->Get();
        if (existing != nullptr && existing->GetID() == follower->GetID())
        {
            it->Set(nullptr);
            return FORMATION_RTYPE_OK;
        }
    }
    return FORMATION_RTYPE_NOT_FOUND;
}

FormationRtype CShip::RemoveFormationFollower(IObjRW* follower)
{
    // FUN_062b49b0, with recalculate_formation_speed inlined.
    if (follower == nullptr)
        return FORMATION_RTYPE_NOT_FOUND;

    for (std::vector<ObjRWWatcher>::iterator it = m_FormationFollowers.begin();
         it != m_FormationFollowers.end(); ++it)
    {
        IObjRW* const existing = it->Get();
        if (existing != nullptr && existing->GetID() == follower->GetID())
        {
            it->Set(nullptr);
            RecalculateFormationSpeed();
            return FORMATION_RTYPE_OK;
        }
    }
    return FORMATION_RTYPE_NOT_FOUND;
}

void CShip::RecalculateFormationSpeed()
{
    // FUN_062b4790. The slowest follower's get_speed (IObjInspect slot 0xd8, any class); an
    // unordered speed replaces the minimum.
    float minSpeed = 1.0e8f;
    for (std::vector<ObjRWWatcher>::const_iterator it = m_FormationFollowers.begin();
         it != m_FormationFollowers.end(); ++it)
    {
        IObjRW* const follower = it->Get();
        if (follower != nullptr)
        {
            float const speed = follower->GetSpeed(1.0f, IObject::THRUST_EQUIP_ENGINE);
            if (!(minSpeed < speed))
                minSpeed = speed;
        }
    }
    m_FormationSpeed = minSpeed;
}

namespace
{
    // The raw Watchable* a CEScanner::Scans entry watches.
    void* ScanEntryWatched(BaseWatcher const& entry)
    {
        return (void*)entry.Target();
    }

    // The IObjRW a scanner slot watches (Watchable is IObjRW's base at +8), or null.
    IObjRW* ScanEntryOwner(BaseWatcher const& entry)
    {
        return ObjRwFromWatchable(ScanEntryWatched(entry));
    }

    // The candidate test next_enemy / previous_enemy inline: a CEqObj whose attitude towards
    // the ship is <= -0.6f (DAT_0639e548; unordered fails).
    bool IsHostileEqObj(IObjRW* object, int myVibe)
    {
        CObject const* const obj = object->Cobject();
        if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
            return false;
        int const theirVibe = static_cast<CEqObj const*>(obj)->m_VibeID;
        int const ownVibe = myVibe;
        float attitude = 0.0f;
        if (Reputation::Vibe::AttitudeTowards(theirVibe, ownVibe, attitude) != 0)
            return false;
        return attitude <= -0.6f;
    }

    // Each difference rounded to float (FUN_0628b030), then the root of (y, z, x) unrounded.
    double RoundedDistance(Vector const& to, Vector const& from)
    {
        float const x = (float)((double)(to.x) - from.x);
        float const y = (float)((double)(to.y) - from.y);
        float const z = (float)((double)(to.z) - from.z);
        double const sum = (double)(y) * y + (double)(z) * z +
                           (double)(x) * x;
        return sqrt(sum);
    }

    // The second passes keep the differences unrounded; sum order (x, z, y).
    double UnroundedDistance(Vector const& to, Vector const& from)
    {
        double const dx = (double)(to.x) - from.x;
        double const dy = (double)(to.y) - from.y;
        double const dz = (double)(to.z) - from.z;
        return sqrt((dx * dx + dz * dz) + dy * dy);
    }
}

IObjRW* CShip::NextEnemy()
{
    // FUN_062b1bf0. Cycles to the nearest hostile scanned object farther than the current
    // target, else the nearest one at all.
    IObjRW* best = nullptr;
    float minAbove = 1.0e9f;
    float currentDist = -1.0f;

    IObjRW* const targetObj = m_Target.Get();
    if (targetObj != nullptr && IsHostileEqObj(targetObj, m_VibeID))
        currentDist = (float)(RoundedDistance(m_Target.Get()->GetPosition(), m_WorldPosition));

    // A missing scanner skips the first pass only.
    CEScanner const* const scanner =
        static_cast<CEScanner const*>(m_EquipManager.FindFirst(EQUIP_TYPE_SCANNER));

    // is_dying is slot 0x38.
    if (scanner != nullptr)
    {
        for (int i = 0; i < scanner->m_Scans.m_Count; ++i)
        {
            IObjRW* const candidate = ScanEntryOwner(scanner->m_Scans.m_Entries[i]);
            if (candidate == nullptr || !IsHostileEqObj(candidate, m_VibeID) || candidate->IsDying())
                continue;
            double const dist = RoundedDistance(candidate->GetPosition(), m_WorldPosition);
            if (dist < minAbove && dist > currentDist)
            {
                minAbove = (float)dist;
                best = candidate;
            }
        }
        if (best != nullptr)
            return best;
    }

    // Retail quirk kept: reached with a null scanner too, which then faults on its +0x824.
    float nearest = 1.0e9f;
    for (int i = 0; i < scanner->m_Scans.m_Count; ++i)
    {
        IObjRW* const candidate = ScanEntryOwner(scanner->m_Scans.m_Entries[i]);
        if (candidate == nullptr || !IsHostileEqObj(candidate, m_VibeID) || candidate->IsDying())
            continue;
        double const dist = UnroundedDistance(candidate->GetPosition(), m_WorldPosition);
        if (dist < nearest)
        {
            nearest = (float)(dist);
            best = candidate;
        }
    }
    return best;
}

IObjRW* CShip::PreviousEnemy()
{
    // FUN_062b1f70, next_enemy mirrored.
    IObjRW* best = nullptr;
    float maxBelow = -1.0f;
    float currentDist = 1.0e9f;

    IObjRW* const targetObj = m_Target.Get();
    if (targetObj != nullptr && IsHostileEqObj(targetObj, m_VibeID))
        currentDist = (float)(RoundedDistance(m_Target.Get()->GetPosition(), m_WorldPosition));

    CEScanner const* const scanner =
        static_cast<CEScanner const*>(m_EquipManager.FindFirst(EQUIP_TYPE_SCANNER));

    if (scanner != nullptr)
    {
        for (int i = 0; i < scanner->m_Scans.m_Count; ++i)
        {
            IObjRW* const candidate = ScanEntryOwner(scanner->m_Scans.m_Entries[i]);
            if (candidate == nullptr || !IsHostileEqObj(candidate, m_VibeID) || candidate->IsDying())
                continue;
            double const dist = RoundedDistance(candidate->GetPosition(), m_WorldPosition);
            if (dist > maxBelow && dist < currentDist)
            {
                maxBelow = (float)dist;
                best = candidate;
            }
        }
        if (best != nullptr)
            return best;
    }

    // Retail quirk kept: reached with a null scanner too, which then faults.
    float farthest = -1.0f;
    for (int i = 0; i < scanner->m_Scans.m_Count; ++i)
    {
        IObjRW* const candidate = ScanEntryOwner(scanner->m_Scans.m_Entries[i]);
        if (candidate == nullptr || !IsHostileEqObj(candidate, m_VibeID) || candidate->IsDying())
            continue;
        double const dist = UnroundedDistance(candidate->GetPosition(), m_WorldPosition);
        if (dist > farthest)
        {
            farthest = (float)(dist);
            best = candidate;
        }
    }
    return best;
}

IObjRW* CShip::NextTarget(bool reverse)
{
    // FUN_062b1a40. The FindFirst result is used as a CEScanner without a cast check.
    CEScanner const* const scanner =
        static_cast<CEScanner const*>(m_EquipManager.FindFirst(EQUIP_TYPE_SCANNER));
    if (scanner == nullptr)
        return nullptr;
    int const count = scanner->m_Scans.m_Count;                           // +0x824
    if (count < 1)
        return nullptr;

    int current = -1;
    if (m_Target.Get() != nullptr)
    {
        for (int i = 0; i < count; ++i)
        {
            if (m_Target.Get() == ScanEntryOwner(scanner->m_Scans.m_Entries[i]))
            {
                current = i;
                break;
            }
        }
    }

    // Count wrapping steps; skips the current slot, empty slots and objects with m_TypeBits 0
    // or 0x20000000.
    int const step = reverse ? -1 : 1;
    int index = current;
    for (int steps = 0; steps < count; ++steps)
    {
        index += step;
        if (index < 0)
            index = count - 1;
        else if (index >= count)
            index = 0;
        if (index < 0 || index >= count || index == current)
            continue;

        IObjRW* const candidate = ScanEntryOwner(scanner->m_Scans.m_Entries[index]);
        if (candidate == nullptr)
            continue;
        // m_TypeBits (+0xe0) is read with no null test: a non-CSimple object faults, as in retail.
        CObject const* const obj = candidate->Cobject();
        CSimple const* const simple = ObjectCast<CSimple>(obj, CObject::CLASS_SIMPLE);
        if (simple->m_TypeBits == 0 || simple->m_TypeBits == OBJ_ASTEROID)
            continue;
        return ScanEntryOwner(scanner->m_Scans.m_Entries[index]);
    }
    return nullptr;
}

bool CShip::LeavingSystemUpdate(unsigned& leavingObjID)
{
    // FUN_062b4b10. LeavingObjId is the object that leaves the system; every watcher slot on it
    // is cleared.

    bool found = false;

    // get_id is IObjInspect slot 0x20.
    for (std::vector<ObjRWWatcher>::iterator it = m_FormationFollowers.begin();
         it != m_FormationFollowers.end(); ++it)
    {
        IObjRW* const follower = it->Get();
        if (follower != nullptr && follower->GetID() == leavingObjID)
        {
            found = true;
            it->Set(nullptr);
        }
    }

    for (std::vector<ObjRWWatcher>::iterator it = m_FollowFollowers.begin();
         it != m_FollowFollowers.end(); ++it)
    {
        IObjRW* const follower = it->Get();
        if (follower != nullptr && follower->GetID() == leavingObjID)
        {
            it->Set(nullptr);
            found = true;
        }
    }

    // Targeters by CSimple Id (+0xb0).
    for (std::vector<SimpleWatcher>::iterator it = m_Targeters.begin(); it != m_Targeters.end(); ++it)
    {
        CSimple* const targeter = it->Get();
        if (targeter != nullptr && targeter->m_ID == leavingObjID)
        {
            it->Set(nullptr);
            found = true;
        }
    }

    return found;
}

Archetype::CShipArchetype const* CShip::Shiparch() const
{
    // FUN_06262d50 (ICF fold)
    return static_cast<Archetype::CShipArchetype const*>(m_Archetype);
}

// DAT_0639e574
float const CShip::JETTISON_CLEARANCE_TIME = 4.0f;

// ============================================================================
// CShip::get_renderable_subtarget
// ============================================================================

long CShip::GetRenderableSubtarget() const
{
    // FUN_062b2310. Retail fetches cobject() twice; sub_obj_id_to_inst is vtable +0xf8.
    IObjRW* const targetObj = m_Target.Get();
    if (targetObj == nullptr || m_SubTargetIndex == SUBOBJ_ID_NONE)
        return -1;
    CObject const* const obj = targetObj->Cobject();
    if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
        return -1;
    CObject const* const eqObj = m_Target.Get()->Cobject();
    CEqObj const* const eq = ObjectCast<CEqObj>(eqObj, CObject::CLASS_EQ_OBJ);
    return eq->SubObjIDToInst(m_SubTargetIndex);
}
