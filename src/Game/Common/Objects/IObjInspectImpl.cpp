// IObjInspectImpl: the CObject-backed implementation of the IObjInspect interface.
//
// Also its file-local class-mask helpers and ResolveLaneStart, the exported
// std::vector<IObjInspect*> instantiation and EquipStatus::InitBits.
//
// Retail: Common.dll, Common\IObjImpl.cpp.

#include "Common/IObjInspectImpl.h"
#include "Common/ELauncher.h"
#include "Common/Hierarchy.h"
#include "Common/Loot.h"
#include "Common/Projectile.h"
#include "Common/Solar.h"
#include "AI/Behavior.h"
#include "Common/AISteer.h"
#include "Common/IObjDB.h"
#include "Common/Csys.h"
#include "X86Math/X86Math.h"
#include "Common/GoodList.h"
#include "AI/AITargetList.h"
#include "Common/CmnMisc.h"
#include "Common/NewCharDB.h"
#include "Common/PubAI.h"
#include "Common/PathfindManager.h"
#include "Common/Universe.h" // Universe::IZone (CSimple::m_CurrentZone, get_zone_props)
#include "DACOM/DACOM.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <new>

// m_ObjectClass bitmask checks from retail code:
//   & 3 == 3         → CSimple-derived (CSimple, CEqObj, CShip, etc.)
//   & 0x103 == 0x103 → CEqObj-derived (CEqObj, CShip)
//   & 0x503 == 0x503 → CShip
//   & 0x303 == 0x303 → CSolar
//   == 0xa7          → CGuided

// ============================================================================
// IObjInspectImpl — ctor / dtor / operator=
// ============================================================================

IObjInspectImpl::IObjInspectImpl()
{
    // FUN_062befa0. The base constructors do the vtable stores and field zeroing.
}

IObjInspectImpl::IObjInspectImpl(IObjInspectImpl const& other)
{
    // FUN_062befd0 (from the listing). Copies the Watchable head (+0x08) and Object (+0x10)
    // raw. Retail's base adjustments would read through null for a null &Other; not reproduced.
    m_Head = other.m_Head;
    m_Object = other.m_Object;
}

IObjInspectImpl::~IObjInspectImpl()
{
    // FUN_062bf070: only the base destructors (~CBase, then ~Watchable, which unlinks every
    // watcher of this instance).
}

IObjInspectImpl& IObjInspectImpl::operator=(IObjInspectImpl const& other)
{
    // FUN_062bf030. As the copy ctor; no self-assignment test.
    m_Head = other.m_Head;
    m_Object = other.m_Object;
    return *this;
}

// ============================================================================
// IObjInspectImpl — helper accessors
// ============================================================================

// File-local helpers: retail inlines these class-mask tests and the gun lookup at each call
// site and exports no GetSimple/GetShip/GetEqObj on IObjInspectImpl.
// Helpers local to this file.
namespace
{
    CSimple* InspectSimple(CObject const* object)
    {
        if (object != nullptr && IsObjectClass(object, CObject::CLASS_SIMPLE)) {
            return static_cast<CSimple*>(const_cast<CObject*>(object));
        }
        return nullptr;
    }

    CShip* InspectShip(CObject const* object)
    {
        if (object != nullptr && IsObjectClass(object, CObject::CLASS_SHIP)) {
            return static_cast<CShip*>(const_cast<CObject*>(object));
        }
        return nullptr;
    }

    CEqObj* InspectEqObj(CObject const* object)
    {
        if (object != nullptr && IsObjectClass(object, CObject::CLASS_EQ_OBJ)) {
            return static_cast<CEqObj*>(const_cast<CObject*>(object));
        }
        return nullptr;
    }

    // The gun lookup of CanPointAt, IsPointingAt and GetTgtLeadFirePos: 0 with gun = the
    // equipment equipID of object when it is a live gun; -3 when object is no CEqObj or the
    // equipment is no gun; -2 when no equipment has the ID or it is destroyed. gun is written
    // only when 0 is returned.
    int FindLiveGun(CObject const* object, unsigned short const& equipID, CEGun*& gun)
    {
        CEqObj* eq = InspectEqObj(object);
        if (eq == nullptr)
            return -3;

        CEquip* found = eq->GetMutableEquipManager().FindByID(equipID);
        if (found == nullptr || found->IsDestroyed())
            return -2;
        if (found->GetType() != EQUIP_TYPE_GUN)
            return -3;
        gun = static_cast<CEGun*>(found);
        return 0;
    }
} // namespace

// ============================================================================
// IObjInspectImpl — core identity
// ============================================================================

int IObjInspectImpl::GetToughness() const
{
    // FUN_062bf160
    CEqObj* eq = InspectEqObj(m_Object);
    if (eq == nullptr)
        return 0;
    unsigned rank = 0;
    Reputation::Vibe::GetRank(eq->GetVibe(), rank);
    return (int)rank;
}

Vector const& IObjInspectImpl::GetPosition() const
{
    // FUN_062bf1a0. Object (+0x10) is not null-tested, here or in the accessors below.
    return m_Object->GetPosition();
}

Vector IObjInspectImpl::GetVelocity() const
{
    // FUN_062bf1b0 (virtual +0x54)
    return m_Object->GetVelocity();
}

Vector IObjInspectImpl::GetAngularVelocity() const
{
    // FUN_062bf1d0 (virtual +0x58)
    return m_Object->GetAngularVelocity();
}

Transform const& IObjInspectImpl::GetTransform() const
{
    // FUN_062bf1f0, ICF-folded with get_orientation: Orientation (+0x08) followed by
    // m_WorldPosition (+0x2c) is one Transform.
    return m_Object->GetTransform();
}

Matrix const& IObjInspectImpl::GetOrientation() const
{
    // FUN_062bf1f0 (shared with get_transform)
    return m_Object->GetOrientation();
}

long IObjInspectImpl::GetIndex() const
{
    // FUN_062bf200
    return m_Object->GetIndex();
}

unsigned int const IObjInspectImpl::GetID() const
{
    // FUN_062bf210. Retail reads Id (+0xb0) through the CSimple narrowing with no null test
    // (Server.dll's copy at 06ce61d0 is identical).
    return InspectSimple(m_Object)->GetID();
}

int IObjInspectImpl::GetGoodID(unsigned& outID) const
{
    // FUN_062bf230. The loot's contents archetype (+0xec, no null test), not the crate's.
    if (m_Object != nullptr && IsObjectClass(m_Object, CObject::CLASS_LOOT))
    {
        outID = Arch2Good(static_cast<CLoot const*>(m_Object)->ContentsArch()->m_Nickname.m_ID);
        return 0;
    }
    return -3;
}

int IObjInspectImpl::GetArchetypeExtents(Vector& minimum, Vector& maximum) const
{
    // FUN_062bf270 (virtual +0x70)
    if (m_Object->GetSurfaceExtents(minimum, maximum))
    {
        return 0;
    }
    memset(&minimum, 0, sizeof(minimum));
    memset(&maximum, 0, sizeof(maximum));
    return -5;
}

float IObjInspectImpl::GetMass() const
{
    // FUN_062bf2d0 (virtual +0x6c)
    return m_Object->GetMass();
}

int IObjInspectImpl::GetPhysicalRadius(float& radius, Vector& center) const
{
    // FUN_062bf2b0 (virtual +0x64)
    radius = m_Object->GetPhysicalRadiusR(center);
    return 0;
}

// ============================================================================
// IObjInspectImpl — status / health
// ============================================================================

int IObjInspectImpl::GetStatus(float& health) const
{
    // FUN_062bf2e0 (from the listing). m_TypeBits (+0xe0) and m_EquipManager (+0xe4) are read
    // through the narrowed pointers with no null test. For m_TypeBits 0x80 the health is 0 as
    // soon as one shield (mask 0x100, IsFunctioning = vtable +0xc) is down, else 1; -3 only
    // when there is none at all. Otherwise the relative health, negative clamped to 0.
    CSimple* s = InspectSimple(m_Object);
    if (s->GetType() == OBJ_TRADELANE_RING) {
        CEqObj* eq = InspectEqObj(m_Object);
        EquipTraverser walk(EQUIP_TYPE_SHIELD);
        CEquip* e = eq->GetMutableEquipManager().Traverse(walk);
        if (e == nullptr) {
            return -3;
        }
        do {
            if (!e->IsFunctioning()) {
                health = 0.0f;
                return 0;
            }
            health = 1.0f;
            e = eq->GetMutableEquipManager().Traverse(walk);
        } while (e != nullptr);
        return 0;
    }
    // The unrounded value is tested; NaN is stored as is.
    double const relative = s->GetRelativeHealth();
    health = (float)relative;
    if (relative < 0.0) {
        health = 0.0f;
    }
    return 0;
}

int IObjInspectImpl::GetStatus(float& hitPts, float& maxHitPts) const
{
    // FUN_062bf3d0
    CSimple* s = InspectSimple(m_Object);
    if (s == nullptr) {
        return -3;
    }
    hitPts = s->GetHitPts();
    maxHitPts = s->GetMaxHitPts();
    return 0;
}

int IObjInspectImpl::GetShieldStatus(float& health, bool& active) const
{
    // FUN_062bf410. The 3-argument overload is vtable +0x44.
    float curHealth = 0.0f;
    float maxHealth = 0.0f;
    int ret = GetShieldStatus(curHealth, maxHealth, active);
    if (ret != 0) {
        return ret;
    }
    if (maxHealth > 0.0f) {
        health = curHealth / maxHealth;
    } else {
        health = 0.0f;
    }
    return 0;
}

int IObjInspectImpl::GetShieldStatus(float& curHealth, float& maxHealth, bool& active) const
{
    // FUN_062bf480 (from the listing). Sums GetHitPoints (vtable +0x3c) and GetMaxHitPoints
    // (+0x38) over the shields; bActive is overwritten per shield, so it ends as the last one's
    // IsFunctioning (+0xc).
    CEqObj* eq = InspectEqObj(m_Object);
    if (eq == nullptr) {
        return -3;
    }
    curHealth = 0.0f;
    maxHealth = 0.0f;
    active = false;
    EquipTraverser walk(EQUIP_TYPE_SHIELD);
    CEquip* e = eq->GetMutableEquipManager().Traverse(walk);
    while (e != nullptr) {
        curHealth += e->GetHitPoints();
        maxHealth += e->GetMaxHitPoints();
        active = e->IsFunctioning();
        e = eq->GetMutableEquipManager().Traverse(walk);
    }
    return 0;
}

int IObjInspectImpl::GetData(void const*& outData) const
{
    // FUN_062bf540
    outData = nullptr;
    return -3;
}

// ============================================================================
// IObjInspectImpl — movement / physics queries
// ============================================================================

float IObjInspectImpl::GetTimeToAccelerate(float from, float to, float dt,
                                               ThrustEquipType type) const
{
    // FUN_062bf560. The CShip forwarders below return -1.0f (DAT_06399404) for a non-ship.
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        return sh->GetTimeToAccelerate(from, to, dt, type);
    }
    return -1.0f;
}

float IObjInspectImpl::GetDistanceTravelled(float speed, float dt, float accel,
                                               ThrustEquipType type) const
{
    // FUN_062bf5a0
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        return sh->GetDistanceTravelled(speed, dt, accel, type);
    }
    return -1.0f;
}

float IObjInspectImpl::GetInitialSpeedToCoastDistance(float speed, bool stop) const
{
    // FUN_062bf5e0
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        return sh->GetInitialSpeedToCoastDistance(speed, stop);
    }
    return -1.0f;
}

float IObjInspectImpl::GetSpeed(float throttle, ThrustEquipType type) const
{
    // FUN_062bf650
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        return sh->GetSpeed(throttle, type);
    }
    return -1.0f;
}

float IObjInspectImpl::GetProjectedThrottle(float speed, ThrustEquipType type) const
{
    // FUN_062bf620
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        return sh->GetProjectedThrottle(speed, type);
    }
    return -1.0f;
}

float IObjInspectImpl::GetTimeToAccelerateAngularly(float from, float to, float dt) const
{
    // FUN_062bf720
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        return sh->GetTimeToAccelerateAngularly(from, to, dt);
    }
    return -1.0f;
}

float IObjInspectImpl::GetTimeToAccelerateAngularly(float from, float to, float dt,
                                                         float maxSpeed) const
{
    // FUN_062bf680
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        return sh->GetTimeToAccelerateAngularly(from, to, dt, maxSpeed);
    }
    return -1.0f;
}

float IObjInspectImpl::GetAngularDistanceTravelled(float from, float to, float dt) const
{
    // FUN_062bf760
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        return sh->GetAngularDistanceTravelled(from, to, dt);
    }
    return -1.0f;
}

float IObjInspectImpl::GetAngularDistanceTravelled(float from, float to, float dt,
                                                       float maxSpeed) const
{
    // FUN_062bf6d0
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        return sh->GetAngularDistanceTravelled(from, to, dt, maxSpeed);
    }
    return -1.0f;
}

float IObjInspectImpl::GetAngularSpeedXY(float speed, float maxSpeed) const
{
    // FUN_062bf800
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        return sh->GetAngularSpeedXY(speed, maxSpeed);
    }
    return -1.0f;
}

float IObjInspectImpl::GetProjectedAxisThrottleXY(float speed) const
{
    // FUN_062bf7a0
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        return sh->GetProjectedAxisThrottleXY(speed);
    }
    return -1.0f;
}

float IObjInspectImpl::GetProjectedAxisThrottleZ(float speed) const
{
    // FUN_062bf7d0
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        return sh->GetProjectedAxisThrottleZ(speed);
    }
    return -1.0f;
}

float IObjInspectImpl::GetAngularSpeedZ(float speed) const
{
    // FUN_062bf840
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        return sh->GetAngularSpeedZ(speed);
    }
    return -1.0f;
}

float IObjInspectImpl::GetMaxBankAngle() const
{
    // FUN_062bf870
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        return sh->GetMaxBankAngle();
    }
    return 0.0f;
}

int IObjInspectImpl::GetThrottle(float& outThrottle) const
{
    // FUN_062bf8a0 (CShip retail +0x29c). The accessors below leave the output untouched on -3.
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        outThrottle = sh->GetThrottle();
        return 0;
    }
    return -3;
}

int IObjInspectImpl::GetAxisThrottle(Vector& outThrottle) const
{
    // FUN_062bf8d0 (+0x24c)
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        outThrottle = sh->GetAxisThrottle();
        return 0;
    }
    return -3;
}

int IObjInspectImpl::GetNudgeVec(Vector& outVec) const
{
    // FUN_062bf910 (+0x274)
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        outVec = sh->GetNudgeVec();
        return 0;
    }
    return -3;
}

int IObjInspectImpl::GetStrafeDir(StrafeDir& outDir) const
{
    // FUN_062bf960 (+0x298)
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        outDir = static_cast<StrafeDir>(sh->GetStrafeDir());
        return 0;
    }
    return -3;
}

// ============================================================================
// IObjInspectImpl — combat / target
// ============================================================================

int IObjInspectImpl::AreThrustersActive(bool& outActive) const
{
    // FUN_062bfa80
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        outActive = sh->AnyThrustersOn();
        return 0;
    }
    return -3;
}

int IObjInspectImpl::IsCruiseActive(bool& outActive) const
{
    // FUN_062bf9a0
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        outActive = sh->IsCruiseActive();
        return 0;
    }
    return -3;
}

int IObjInspectImpl::IsCruiseActive(bool& outCruise, bool& outCharging) const
{
    // FUN_062bf9e0 (from the listing). OutCharging (the SDK calls it a tradelane flag): cruise
    // still charging, m_CruiseChargeTime > elapsed on the first engine. Retail reads the charge time
    // through CEArmor::ArmorArch on the CEEngine (same Arch field, Archetype::Engine+0x80); the
    // port calls CEEngine::GetCruiseChargeTime.
    CShip* sh = InspectShip(m_Object);
    if (sh == nullptr) {
        return -3;
    }
    CEquip* equip = const_cast<CEquip*>(sh->GetEquipManager().FindFirst(EQUIP_TYPE_ENGINE));
    CEEngine* engine = CEEngine::Cast(equip);
    if (engine == nullptr) {
        return -3;
    }
    outCruise = engine->IsCruiseEngaged();
    if (!outCruise) {
        outCharging = false;
        return 0;
    }
    outCharging = (engine->GetCruiseChargeTime() > engine->GetCruiseChargeTimeElapsed());
    return 0;
}

int IObjInspectImpl::GetTarget(IObjRW*& outTarget) const
{
    // FUN_062bfc00. No null test on Object; the class is compared exactly, not masked.
    if (m_Object->GetObjectClass() == CObject::CLASS_GUIDED) {
        CGuided const* g = static_cast<CGuided const*>(m_Object);
        outTarget = g->GetTarget();
        return 0;
    }
    if (m_Object->GetObjectClass() != CObject::CLASS_SHIP)
        return -3;
    CShip const* sh = static_cast<CShip const*>(m_Object);
    outTarget = sh->GetTarget();
    return 0;
}

int IObjInspectImpl::GetRank(Uint& outRank) const
{
    // FUN_062bfc50. OutRank is written only on success.
    CEqObj* eq = InspectEqObj(m_Object);
    if (eq == nullptr)
        return -3;
    int vibeID = (int)eq->GetVibe();
    unsigned rank;
    if (Reputation::Vibe::GetRank(vibeID, rank) == 0) {
        outRank = rank;
        return 0;
    }
    return -2;
}

int IObjInspectImpl::GetAffiliation(Uint& outAffil) const
{
    // FUN_062bfcb0, as get_rank.
    CEqObj* eq = InspectEqObj(m_Object);
    if (eq == nullptr)
        return -3;
    int vibeID = (int)eq->GetVibe();
    unsigned affiliation;
    if (Reputation::Vibe::GetAffiliation(vibeID, affiliation, false) == 0) {
        outAffil = affiliation;
        return 0;
    }
    return -2;
}

int IObjInspectImpl::GetType(Uint& outType) const
{
    // FUN_062bfd10. OutType is zeroed even on the -3 path.
    outType = 0;
    CSimple* s = InspectSimple(m_Object);
    if (s != nullptr) {
        outType = s->GetType();
        return 0;
    }
    return -3;
}

int IObjInspectImpl::GetBase(Uint& outBase) const
{
    // FUN_062bfd50. Solars only (+0x160).
    if (m_Object != nullptr && IsObjectClass(m_Object, CObject::CLASS_SOLAR)) {
        outBase = static_cast<CEqObj const*>(m_Object)->GetBase();
        return 0;
    }
    return -3;
}

int IObjInspectImpl::GetDockTarget(Uint& outDock) const
{
    // FUN_062bfd80. Solars only, as get_base (+0x164).
    if (m_Object == nullptr || !IsObjectClass(m_Object, CObject::CLASS_SOLAR))
        return -3;
    CEqObj* eq = static_cast<CEqObj*>(const_cast<CObject*>(m_Object));
    outDock = eq->GetDockTarget();
    return 0;
}

int IObjInspectImpl::GetZoneProps(unsigned long& outProps) const
{
    // FUN_062bfdb0
    CSimple* s = InspectSimple(m_Object);
    if (s == nullptr)
        return -3;

    if (s->GetCurrentZone() != nullptr)
    {
        // Zone slot +0x1c (062a6690).
        outProps = s->GetCurrentZone()->GetProperties();
        return 0;
    }
    outProps = 0;
    return -2;
}

float IObjInspectImpl::GetScannerInterference() const
{
    // FUN_062bfe00. The zone-adjusted accessor, not the raw +0xa8 falloff.
    CSimple const* const simple = InspectSimple(m_Object);
    if (simple != nullptr)
        return simple->GetScannerInterference();
    return 0.0f;
}

int IObjInspectImpl::GetPower(float& outPower) const
{
    // FUN_062bfe20 (+0x198)
    CEqObj* eq = InspectEqObj(m_Object);
    if (eq != nullptr) {
        outPower = eq->GetPower();
        return 0;
    }
    return -3;
}

int IObjInspectImpl::GetReputation(float& outRep, Uint const& groupID) const
{
    // FUN_062bfbc0. Any Vibe error becomes -4.
    CEqObj* eq = InspectEqObj(m_Object);
    if (eq == nullptr)
        return -3;
    int vibeID = (int)eq->GetVibe();
    int result = Reputation::Vibe::GetGroupFeelingsTowards(vibeID, groupID, outRep);
    if (result != 0)
        return -4;
    return 0;
}

int IObjInspectImpl::GetAttitudeTowards(float& outAtt, IObjInspect const* other) const
{
    // FUN_062bfac0
    if (other == nullptr) {
        return -4;
    }
    CObject const* otherObj = other->Cobject();
    if (otherObj == nullptr || !IsObjectClass(otherObj, CObject::CLASS_EQ_OBJ)) {
        return -3;
    }
    CEqObj* eq = InspectEqObj(m_Object);
    if (eq == nullptr)
        return -3;
    CEqObj const* otherEq = static_cast<CEqObj const*>(otherObj);
    outAtt = eq->AttitudeTowards(otherEq);
    return 0;
}

int IObjInspectImpl::GetAttitudeTowardsSymmetrical(float& outAtt, IObjInspect const* other,
                                                       float& outReverse) const
{
    // FUN_062bfb40
    if (other == nullptr) {
        return -4;
    }
    CObject const* otherObj = other->Cobject();
    if (otherObj == nullptr || !IsObjectClass(otherObj, CObject::CLASS_EQ_OBJ)) {
        return -3;
    }
    CEqObj* eq = InspectEqObj(m_Object);
    if (eq == nullptr)
        return -3;
    CEqObj const* otherEq = static_cast<CEqObj const*>(otherObj);
    eq->AttitudeTowardsSymmetrical(outAtt, otherEq, outReverse);
    return 0;
}

bool IObjInspectImpl::IsPlayer() const
{
    // FUN_062bfe60 (+0x2bd)
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        return sh->IsPlayer();
    }
    return false;
}

int IObjInspectImpl::GetHardpoint(char const* name, Vector* pos, Matrix* orient) const
{
    // FUN_062bfe90. No null test on Object.
    bool success = HardpointPosition(m_Object->GetIndex(), name, pos, orient);
    return success ? 0 : -2;
}

int IObjInspectImpl::FindEquipment(CEquip const*& outEquip, unsigned short const& equipID) const
{
    // FUN_062bfed0. OutEquip is written even for a destroyed equip.
    CEqObj* eq = InspectEqObj(m_Object);
    if (eq == nullptr)
        return -3;

    CEquip* found = eq->GetMutableEquipManager().FindByID(equipID);
    outEquip = found;
    if (found != nullptr && !found->IsDestroyed())
    {
        return 0;
    }
    return -2;
}

int IObjInspectImpl::FindEquipment(unsigned short* const buf, Uint maxCount,
                                    Uint typeMask) const
{
    // FUN_062bff30. Always 0 for a CEqObj (retail's SBB/AND tail cannot produce anything
    // else). No null test on Buf.
    CEqObj* eq = InspectEqObj(m_Object);
    if (eq == nullptr)
        return -3;

    Uint index = 0;
    EquipTraverser walk((int)typeMask);
    for (CEquip* eqItem = eq->GetMutableEquipManager().Traverse(walk); eqItem != nullptr;
         eqItem = eq->GetMutableEquipManager().Traverse(walk))
    {
        if (index >= maxCount)
            continue;

        buf[index] = eqItem->GetID();
        ++index;
        if (maxCount == index)
            return 0;
    }
    if (index < maxCount)
    {
        // Retail reads the terminator from the .rdata SUBOBJ_ID_NONE word.
        buf[index] = 0;
    }
    return 0;
}

int IObjInspectImpl::GetEquipmentStatus(EquipStatus& outStatus,
                                           unsigned short const& id) const
{
    // FUN_062bffe0
    CEqObj* eq = InspectEqObj(m_Object);
    if (eq == nullptr)
        return -3;

    CEquip* found = eq->GetMutableEquipManager().FindByID(id);
    if (found != nullptr && !found->IsDestroyed())
    {
        // The virtual GetStatus (0629ae80) sets three flag bits in place; OutStatus is not
        // zeroed first.
        found->GetStatus(outStatus);
        return 0;
    }
    return -2;
}

int IObjInspectImpl::GetEquipmentVal(EquipmentVal& outVal, unsigned short const& id,
                                        EquipmentValType type, float param) const
{
    // FUN_062c0460 (from the listing). Writes one dword (one byte for gun types 9 / 0xa) at
    // &OutVal, nothing else.
    unsigned char* const out = reinterpret_cast<unsigned char*>(&outVal);
    int const kind = (int)type;

    if (m_Object == nullptr || !IsObjectClass(m_Object, CObject::CLASS_EQ_OBJ))
        return -3;
    CEquip* const found = static_cast<CEqObj*>(m_Object)->GetMutableEquipManager().FindByID(id);
    if (found == nullptr || found->IsDestroyed())
        return -2;

    float floatVal;
    int intVal;
    switch (found->GetType())
    {
    case EQUIP_TYPE_POWER:                                                       // 0x40000
    {
        // Type 0 -> m_ChargeRate (+0x74), type 4 -> Capacity (+0x70); 0.0f once destroyed.
        Archetype::CPowerArchetype const* const arch = static_cast<Archetype::CPowerArchetype const*>(found->EquipArch());
        if (kind == EQUIP_VAL_POWER_DRAW)
            floatVal = found->IsDestroyed() ? 0.0f : arch->m_ChargeRate;
        else if (kind == EQUIP_VAL_CAPACITY)
            floatVal = found->IsDestroyed() ? 0.0f : arch->m_Capacity;
        else
            return -3;
        std::memcpy(out, &floatVal, sizeof(floatVal));
        return 0;
    }
    case EQUIP_TYPE_ENGINE:                                                      // CEEngine
    {
        if (kind != EQUIP_VAL_POWER_DRAW)
            return -3;
        // An out-of-range Param gives -4; NaN passes the clamp but fails the equality, so -4.
        float throttle;
        if (1.0f < param)
            throttle = 1.0f;
        else if (-1.0f > param)
            throttle = -1.0f;
        else
            throttle = param;
        if (!(throttle == param))
            return -4;
        floatVal = static_cast<CEEngine*>(found)->GetPowerDraw(throttle);
        std::memcpy(out, &floatVal, sizeof(floatVal));
        return 0;
    }
    case EQUIP_TYPE_THRUSTER:                                                    // CEThruster
        if (kind != EQUIP_VAL_POWER_DRAW)
            return -3;
        floatVal = static_cast<CEThruster*>(found)->GetPowerDraw();
        std::memcpy(out, &floatVal, sizeof(floatVal));
        return 0;
    case EQUIP_TYPE_GUN:                                                         // CEGun
    {
        CEGun* const gun = static_cast<CEGun*>(found);
        // FUN_062969c0 (+0x4c) is the munition archetype, FUN_0629fb90 (+0x0c) the gun's.
        Archetype::CMunitionArchetype const* const ammo = static_cast<Archetype::CMunitionArchetype const*>(gun->ProjectileArch());
        Archetype::CGunArchetype const* const gunArch = static_cast<Archetype::CGunArchetype const*>(found->EquipArch());
        switch (kind)
        {
        case EQUIP_VAL_POWER_DRAW:                                                // vtable +0x9c
            floatVal = (float)gun->GetPowerDrawPerFire();
            std::memcpy(out, &floatVal, sizeof(floatVal));
            return 0;
        case EQUIP_VAL_HULL_DAMAGE_PER_FIRE:
        {
            // Unsigned widening; m_HullDamage +0x80.
            unsigned const perFire = gun->GetProjectilesPerFire();
            floatVal = (float)((double)perFire * ammo->m_HullDamage);
            std::memcpy(out, &floatVal, sizeof(floatVal));
            return 0;
        }
        case EQUIP_VAL_REFIRE_DELAY:
            std::memcpy(out, &gunArch->m_RefireDelay, sizeof(float));             // +0x90
            return 0;
        case EQUIP_VAL_AMMO_COUNT:                                                // vtable +0xa0
            intVal = gun->GetAmmoCount();
            std::memcpy(out, &intVal, sizeof(intVal));
            return 0;
        case EQUIP_VAL_RANGE:
            floatVal = gun->GetMunitionRange();
            std::memcpy(out, &floatVal, sizeof(floatVal));
            return 0;
        case EQUIP_VAL_MUNITION_KIND:
            // +0xac byte == 1 -> 3; HpType (+0xa8) == 0xa -> 2; else Seeker (+0x90) != 0.
            if (*reinterpret_cast<unsigned char const*>(&ammo->m_CruiseDisruptor) == 1)
                intVal = MUNITION_KIND_CRUISE_DISRUPTOR;
            else if (ammo->m_HPType == HP_TYPE_TORPEDO)
                intVal = MUNITION_KIND_TORPEDO;
            else
                intVal = ammo->m_Seeker != 0 ? MUNITION_KIND_SEEKER : MUNITION_KIND_PLAIN;
            std::memcpy(out, &intVal, sizeof(intVal));
            return 0;
        case EQUIP_VAL_MUZZLE_VELOCITY:
            std::memcpy(out, &gunArch->m_MuzzleVelocity, sizeof(float));          // +0x94
            return 0;
        case EQUIP_VAL_AUTO_TURRET:
            out[0] = (unsigned char)gunArch->m_AutoTurret;   // +0xba byte
            return 0;
        case EQUIP_VAL_SEEKER:
            out[0] = ammo->m_Seeker != 0 ? 1 : 0;                                // byte
            return 0;
        case EQUIP_VAL_TARGET_ID:
        {
            // The gun target's Id, or 0.
            CSimple* target = nullptr;
            unsigned short subID = 0;
            gun->GetTarget(target, subID);
            intVal = target != nullptr ? (int)target->GetID() : 0;
            std::memcpy(out, &intVal, sizeof(intVal));
            return 0;
        }
        default:                                                               // 4, 7, > 0xb
            return -3;
        }
    }
    case EQUIP_TYPE_SCANNER:                                                     // CEScanner
        if (kind == EQUIP_VAL_RANGE)
        {
            floatVal = static_cast<CEScanner*>(found)->GetRadarRange();
            std::memcpy(out, &floatVal, sizeof(floatVal));
            return 0;
        }
        if (kind == EQUIP_VAL_CARGO_SCAN_RANGE)
        {
            std::memcpy(out, &static_cast<Archetype::CScannerArchetype const*>(found->EquipArch())->m_CargoScanRange, sizeof(float));
            return 0;
        }
        return -3;
    case EQUIP_TYPE_TRACTOR:                                                     // CETractor
        if (kind != EQUIP_VAL_RANGE)
            return -3;
        floatVal = static_cast<CETractor*>(found)->GetRange();
        std::memcpy(out, &floatVal, sizeof(floatVal));
        return 0;
    default:
        return -3;
    }
}

int IObjInspectImpl::CanPointAt(bool& outCanPoint, unsigned short const& equipID,
                                    Vector const& point, float angle) const
{
    // FUN_062c0170
    CEGun* gun = nullptr;
    int const result = FindLiveGun(m_Object, equipID, gun);
    if (result != 0)
        return result;
    outCanPoint = gun->CanPointAt(point, angle);
    return 0;
}

int IObjInspectImpl::IsPointingAt(bool& outIsPointing, unsigned short const& equipID,
                                     float angle) const
{
    // FUN_062c00e0
    CEGun* gun = nullptr;
    int const result = FindLiveGun(m_Object, equipID, gun);
    if (result != 0)
        return result;
    outIsPointing = gun->CanSeeTargetObject(angle);
    return 0;
}

int IObjInspectImpl::GetTgtLeadFirePos(unsigned short const& equipID, Vector& outPos) const
{
    // FUN_062c0050
    CEGun* gun = nullptr;
    int const result = FindLiveGun(m_Object, equipID, gun);
    if (result != 0)
        return result;
    bool computed = gun->ComputeTgtLeadPosition(outPos);
    return computed ? 0 : -1;
}

int IObjInspectImpl::GetSubtarget(unsigned short& outSub) const
{
    // FUN_062c0200. As get_target: no null test, exact class compare.
    if (m_Object->GetObjectClass() == CObject::CLASS_GUIDED)
    {
        CGuided const* g = static_cast<CGuided const*>(m_Object);
        outSub = g->GetSubTarget();
        return 0;
    }
    if (m_Object->GetObjectClass() == CObject::CLASS_SHIP)
    {
        CShip const* s = static_cast<CShip const*>(m_Object);
        outSub = s->GetSubTarget();
        return 0;
    }
    return -3;
}

int IObjInspectImpl::GetSubtargetCenterOfMass(Vector& outCenter) const
{
    // FUN_062c0240
    CShip const* ship = InspectShip(m_Object);
    if (ship == nullptr)
        return -3;

    unsigned short subID = 0;
    if (GetSubtarget(subID) != 0)   // own vtable +0x78
        return -3;
    if (subID == SUBOBJ_ID_NONE)
        return -1;

    IObjRW* targetRW = ship->GetTarget();
    if (targetRW == nullptr)
        return -5;

    // The target's own get_sub_obj_center_of_mass (vtable +0x18).
    return targetRW->GetSubObjCenterOfMass(subID, outCenter);
}

Vector IObjInspectImpl::GetCenterOfMass() const
{
    // FUN_062c0360, a tail call to vtable +0x68 (CObject vtable 0639b66c). No null check.
    return m_Object->GetCenterOfMass();
}

int IObjInspectImpl::GetSubObjCenterOfMass(unsigned short subID, Vector& outCenter) const
{
    // FUN_062c0380. Forwards to the CEqObj virtual (vtable +0xe0).
    if (m_Object != nullptr && IsObjectClass(m_Object, CObject::CLASS_EQ_OBJ))
    {
        return static_cast<CEqObj*>(m_Object)->GetSubObjCenterOfMass(subID, outCenter)
               ? 0 : -2;
    }
    return -3;
}

bool IObjInspectImpl::IsTargetable() const
{
    // FUN_062c03c0. The virtual is_targetable (vtable +0x8c; CEqObj overrides it).
    CSimple* s = InspectSimple(m_Object);
    if (s == nullptr)
        return false;
    return s->IsTargetable();
}

int IObjInspectImpl::GetScanlist(ScanList const*& outList, Uint type, bool flag) const
{
    // FUN_062c03e0. No null test on the CEqObj narrowing, so there is no -3 path. Scans is
    // scanner +0x24.
    outList = nullptr;
    CEqObj* eq = InspectEqObj(m_Object);
    CEquip* equip = const_cast<CEquip*>(eq->GetEquipManager().FindFirst(EQUIP_TYPE_SCANNER));
    CEScanner* scanner = static_cast<CEScanner*>(equip);
    if (scanner == nullptr)
    {
        return -2;
    }
    if (!flag)
    {
        scanner->ClearCache();
    }
    scanner->ScanForTypes(type);
    outList = &scanner->GetMutableScans();
    return 0;
}

int IObjInspectImpl::GetHoldLeft(float& outHold) const
{
    // FUN_062c0330
    CShip* ship = InspectShip(m_Object);
    if (ship != nullptr)
    {
        outHold = (float)ship->GetCargoHoldRemaining();
        return 0;
    }
    return -3;
}

CObject const* IObjInspectImpl::Cobject() const
{
    // FUN_06263a70 (ICF fold), +0x10
    return m_Object;
}

// ============================================================================
// IObjInspectImpl — dock / formation
// ============================================================================

bool IObjInspectImpl::HasDockHardpoints() const
{
    // FUN_062c0870. No null test on the archetype. Dock types 1 (berth), 6 (ring/pad) and
    // 7 (jump) count.
    if (m_Object == nullptr || !IsObjectClass(m_Object, CObject::CLASS_EQ_OBJ))
        return false;

    std::vector<Archetype::CEqObjArchetype::DockingSphere> const& spheres =
        static_cast<Archetype::CEqObjArchetype const*>(m_Object->GetArchetype())->m_DockingSpheres;

    for (std::vector<Archetype::CEqObjArchetype::DockingSphere>::const_iterator it = spheres.begin();
         it != spheres.end(); ++it)
    {
        unsigned const type = it->type;
        if (type == TERM_BERTH || type == TERM_RING || type == TERM_JUMP)
            return true;
    }
    return false;
}

int IObjInspectImpl::GetDockHardpoints(int index, TerminalType* type, Transform* xformA,
                                          Transform* xformB, Transform* xformC,
                                          float* distance) const
{
    // FUN_062c08c0
    if (m_Object == nullptr || !IsObjectClass(m_Object, CObject::CLASS_EQ_OBJ))
        return -5;

    std::vector<Archetype::CEqObjArchetype::DockingSphere> const& spheres =
        static_cast<Archetype::CEqObjArchetype const*>(m_Object->GetArchetype())->m_DockingSpheres;
    if (index == -1 || spheres.data() == nullptr || (unsigned)index >= spheres.size())
        return -4;
    Archetype::CEqObjArchetype::DockingSphere const& sphere = spheres[(unsigned)index];

    if (type != nullptr)
        *type = (TerminalType)sphere.type;
    if (distance != nullptr)
        *distance = sphere.radius;

    // XformA from the mount hardpoint (get_hardpoint, vtable +0xc0). No null test on XformA.
    char const* const mountName = sphere.hardpointName.c_str();
    if (GetHardpoint(mountName, &xformA->translation, &xformA->rotation) != 0)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", "E:\\FL\\Scratch\\Source\\Common\\IObjImpl.cpp", 0x4f4,
              "station hardpoint in file must be misnamed");
        return -5;
    }

    if (std::strstr(mountName, "hpdockmount") == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", "E:\\FL\\Scratch\\Source\\Common\\IObjImpl.cpp", 0x4fc,
              "station hardpoint in file must be misnamed");
        return -5;
    }

    // The mount's last character picks "hpdockpoint<c>01" / "<c>02"; a missing point copies
    // XformA and makes the result -2.
    char const suffix = mountName[std::strlen(mountName) - 1];
    char pointName[0x40];
    int result = 0;
    std::sprintf(pointName, "%s%c01", "hpdockpoint", suffix);
    if (GetHardpoint(pointName, &xformB->translation, &xformB->rotation) != 0)
    {
        *xformB = *xformA;
        result = -2;
    }
    std::sprintf(pointName, "%s%c02", "hpdockpoint", suffix);
    if (GetHardpoint(pointName, &xformC->translation, &xformC->rotation) != 0)
    {
        result = -2;
        *xformC = *xformA;
    }
    return result;
}

int IObjInspectImpl::EnumerateSubtargets(CSubtargetEnumerator* subtargetEnumerator) const
{
    // FUN_062c0aa0. Two independent walks: equipment (mask 0x1fe0, callback slot +0x00), then
    // collision groups (slot +0x04) even if the first stopped early. Enum is not tested.
    CEqObj* eq = InspectEqObj(m_Object);
    if (eq == nullptr)
        return -3;

    EquipTraverser walk(EQUIP_TYPE_MINE_DROPPER | EQUIP_TYPE_CM_DROPPER | EQUIP_TYPE_GUN |
                         EQUIP_TYPE_SHIELD | EQUIP_TYPE_SHIELD_GEN | EQUIP_TYPE_THRUSTER |
                         EQUIP_TYPE_CARGO_POD | EQUIP_TYPE_CLOAK);
    CEquip* eqItem = eq->GetMutableEquipManager().Traverse(walk);
    while (eqItem != nullptr)
    {
        if (!subtargetEnumerator->EnumerateEquip(eqItem->GetID(), eqItem->GetType()))
            break;
        eqItem = eq->GetMutableEquipManager().Traverse(walk);
    }

    ArchGrpTraverser groupWalk;
    ArchGroup* group = eq->GetMutableArchGroups().Traverse(groupWalk);
    while (group != nullptr)
    {
        if (!subtargetEnumerator->EnumerateSubpart(group->GetID(), group->GetCollisionGroupType()))
            break;
        group = eq->GetMutableArchGroups().Traverse(groupWalk);
    }

    return 0;
}

int IObjInspectImpl::EnumerateCargo(CCargoEnumerator* cargoEnumerator) const
{
    // FUN_062c0b70. Enum is not tested; the 0x10000 traverser yields cargo only, so Count
    // (+0x28) is read without a cast check. The id is passed by reference to a copy.
    CEqObj* eq = InspectEqObj(m_Object);
    if (eq == nullptr)
        return -3;

    EquipTraverser walk(EQUIP_TYPE_CARGO);
    CEquip* e = eq->GetMutableEquipManager().Traverse(walk);
    while (e != nullptr)
    {
        unsigned short const id = e->GetID();
        if (!cargoEnumerator->Enumerate(id, e->EquipArch(), (int)static_cast<CECargo*>(e)->GetCount()))
            break;
        e = eq->GetMutableEquipManager().Traverse(walk);
    }
    return 0;
}

int IObjInspectImpl::ScanCargo(IObjRW* target, EquipDescVector& outCargo) const
{
    // FUN_062c0c00. Target is the scanned object; once ScanCargo completes, OutCargo receives
    // a copy of this ship's scanner results (CEScanner +0x82c). No null test on Target.
    CEqObj* eq = InspectEqObj(m_Object);
    if (eq == nullptr)
        return -3;

    CEquip* equip = const_cast<CEquip*>(eq->GetEquipManager().FindFirst(EQUIP_TYPE_SCANNER));
    CEScanner* sc = static_cast<CEScanner*>(equip);

    CObject const* targetObj = target->Cobject();
    CEqObj* targetEq = InspectEqObj(targetObj);

    if (sc == nullptr || targetEq == nullptr)
        return -3;

    CEScanner::ScanResult res = sc->ScanCargo(targetEq);
    if (res != CEScanner::SCAN_COMPLETE)
        return -3;

    // A non-owning view of the scanner's buffer, so operator= does retail's inlined deep copy.
    // The view drops the pointers before ~EquipDescVector (which frees Begin) runs.
    EquipDescVector scannerCargoView;
    scannerCargoView.SetBegin(sc->GetCargoVecBegin());
    scannerCargoView.SetEnd(sc->GetCargoVecEnd());
    scannerCargoView.SetCap(sc->GetCargoVecCapacityEnd());
    outCargo = scannerCargoView;
    scannerCargoView.SetBegin(nullptr);
    scannerCargoView.SetEnd(nullptr);
    scannerCargoView.SetCap(nullptr);
    return 0;
}

int IObjInspectImpl::GetFormationOffset(Vector& outOffset) const
{
    // FUN_062c02b0 (+0x1c0)
    CShip* sh = InspectShip(m_Object);
    if (sh == nullptr)
        return -3;
    outOffset = sh->GetFormationOffset();
    return 0;
}

int IObjInspectImpl::GetFormationLeader(IObjRW*& outLeader) const
{
    // FUN_062c02f0 (+0x1b8 watcher)
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        outLeader = sh->GetFormationLeader().Get();
        return 0;
    }
    return -3;
}

int IObjInspectImpl::GetFollowOffset(Vector& outOffset) const
{
    // FUN_062c10c0. Returns 0 on both paths; OutOffset is untouched without a ship.
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        outOffset = sh->GetFollowOffset();
    }
    return 0;
}

int IObjInspectImpl::GetFollowLeader(IObjRW*& outLeader) const
{
    // FUN_062c1100. Returns 0 on both paths, as get_follow_offset.
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        outLeader = sh->GetFollowLeader();
    }
    return 0;
}

bool IObjInspectImpl::GenerateFollowOffset(IObjInspect const* leader, Transform& outXform) const
{
    // FUN_062c1130
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        return sh->GenerateFollowOffset(leader, outXform);
    }
    return false;
}

int IObjInspectImpl::GetBehaviorID() const
{
    // FUN_062c1150. The manager's m_CurrentBehaviorIndex (+0xc0) when there is one, else the
    // CEqObj's own BehaviorIndex (+0x1a0).
    CEqObj* eq = InspectEqObj(m_Object);
    if (eq == nullptr)
        return -1;
    IBehaviorManager* mgr = eq->GetBehaviorInterface();
    if (mgr != nullptr) {
        return mgr->GetCurrentBehaviorIndex();
    }
    return eq->GetBehaviorIndex();
}

int IObjInspectImpl::GetFormationFollowers(IObjRW** const outFollowers, Uint maxCount) const
{
    // FUN_062c1190
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        return sh->GetFormationFollowers(outFollowers, maxCount);
    }
    return 0;
}

int IObjInspectImpl::GetAtmosphereRange(float& outRange) const
{
    // FUN_062c11b0 (CSolar +0x1ac)
    if (m_Object != nullptr && IsObjectClass(m_Object, CObject::CLASS_SOLAR)) {
        outRange = static_cast<CSolar const*>(m_Object)->GetAtmosphereRange();
        return 0;
    }
    return -3;
}

int IObjInspectImpl::IsUsingTradelane(bool* outUsing) const
{
    // FUN_062c1040. Always writes, with no null check, and returns 0.
    CShip* sh = InspectShip(m_Object);
    *outUsing = (sh != nullptr) ? sh->IsUsingTradelane() : false;
    return 0;
}

// Helpers local to this file.
namespace
{
    // FUN_062c2430 (cdecl), called only by get_lane_start. Self is the asking object, Ship the
    // lane-entering one; InOutLane, when set, is the ring already chosen.
    int ResolveLaneStart(IObjInspect const* self, IObjInspect const* ship, IObjInspect const*& inOutLane,
                         Vector& outStart, Vector& outDir, IObjDB* objectDB)
    {
        if (self == nullptr || ship == nullptr)
            return -4;

        // Retail calls get_orientation (+0x10) and drops the result.
        (void)ship->GetOrientation();

        // get_lane_direction is +0x128: from the given ring against the ship's frame, else from
        // the ship against Self's frame.
        bool forward = false;
        int status;
        if (inOutLane != nullptr)
            status = inOutLane->GetLaneDirection(ship->GetTransform(), &forward);
        else
            status = ship->GetLaneDirection(self->GetTransform(), &forward);
        if (status != 0)
            return -4;

        // traverse_rings (+0x130), ObjectDb FindByID (+0x04); none -> the other way, once.
        unsigned ringID = 0;
        ship->TraverseRings(ringID, forward);
        inOutLane = objectDB->FindByID(&ringID);
        if (inOutLane == nullptr)
        {
            forward = !forward;
            ship->TraverseRings(ringID, forward);
            inOutLane = objectDB->FindByID(&ringID);
        }

        Vector hardpointPos;
        Matrix hardpointOrient;
        if (ship->GetHardpoint(forward ? "HpRightLane" : "HpLeftLane", &hardpointPos, &hardpointOrient) != 0)
            return -5;

        // OutDir is VecNormalize3 (FUN_062e1680) of the float differences.
        outStart = hardpointPos;
        Vector const& shipPos = ship->GetPosition();
        Vector const& lanePos = inOutLane->GetPosition();
        Vector const delta{ lanePos.x - shipPos.x, lanePos.y - shipPos.y, lanePos.z - shipPos.z };
        Vector dir;
        VecNormalize3(&delta, &dir);
        outDir = dir;
        return 0;
    }
} // namespace

int IObjInspectImpl::GetLaneStart(IObjInspect const* self, IObjInspect const*& outLane,
                                     Vector& outStart, Vector& outEnd) const
{
    // FUN_062c1080. ObjectDb (+0xac) is read through the CSimple narrowing with no null test.
    CSimple const* simple = nullptr;
    if (m_Object != nullptr && ((unsigned)m_Object->GetObjectClass() & 3) == 3)
        simple = static_cast<CSimple const*>(m_Object);
    return ResolveLaneStart(this, self, outLane, outStart, outEnd, simple->GetObjectDatabase());
}

int IObjInspectImpl::GetLaneDirection(Transform const& xform, bool* outDir) const
{
    // FUN_062c0e30. Lane rings only. The ring centre is the physical-radius centre (slot
    // +0x2c), or the position when that fails. Float differences, column 2 of the ring's
    // transform; NaN writes false. No null test on OutDir.
    if (m_Object == nullptr || !IsObjectClass(m_Object, CObject::CLASS_SOLAR))
        return -4;
    if (!static_cast<CSolar const*>(m_Object)->IsLaneRing())
        return -4;

    float radius;
    Vector center;
    if (GetPhysicalRadius(radius, center) != 0)
        center = GetPosition();

    float const dx = center.x - xform.translation.x;
    float const dy = center.y - xform.translation.y;
    float const dz = center.z - xform.translation.z;
    Matrix const& rot = GetTransform().rotation;
    double const dot = ((double)dz * rot.e[2][2] + (double)rot.e[1][2] * dy) +
                       (double)rot.e[0][2] * dx;
    *outDir = (dot < 0.0);
    return 0;
}

int IObjInspectImpl::GetRingSide(Transform const& xform, bool* outSide) const
{
    // FUN_062c0f20. As get_lane_direction, but the differences stay unrounded and the sign
    // test is "greater than". No null test on OutSide.
    if (m_Object == nullptr || !IsObjectClass(m_Object, CObject::CLASS_SOLAR))
        return -4;
    if (!static_cast<CSolar const*>(m_Object)->IsLaneRing())
        return -4;

    Matrix const& rot = GetTransform().rotation;
    float const m02 = rot.e[0][2];
    float const m12 = rot.e[1][2];
    float const m22 = rot.e[2][2];
    Vector const& pos = GetPosition();
    double const dx = (double)xform.translation.x - pos.x;
    double const dy = (double)xform.translation.y - pos.y;
    double const dz = (double)xform.translation.z - pos.z;
    double const dot = (m22 * dz + dy * m12) + dx * m02;
    *outSide = (dot > 0.0);
    return 0;
}

int IObjInspectImpl::TraverseRings(Uint& outRing, bool forward) const
{
    // FUN_062c0fe0. Lane rings only. The top two bits of the ring id are masked off before the
    // zero test.
    if (m_Object == nullptr || !IsObjectClass(m_Object, CObject::CLASS_SOLAR))
        return -4;

    CSolar const* solar = static_cast<CSolar const*>(m_Object);
    if (!solar->IsLaneRing())
        return -4;

    outRing = forward ? solar->GetNextTradeRing() : solar->GetPrevTradeRing();
    return ((outRing & 0x3fffffff) != 0) ? 0 : -2;
}

bool IObjInspectImpl::IsDying() const
{
    // FUN_0629ba00 (ICF fold)
    return false;
}

// ===========================================================================
// Retail Common.dll exports all 47 members of its VC6 std::vector<IObjInspect*>; the port
// exports the modern instantiation. The importing declaration is in IObjInspectImpl.h.
// ===========================================================================
template class COMMON_API std::vector<IObjInspect*>;

// ---------------------------------------------------------------------------
// EquipStatus::InitBits -- FUN_062e8270, EquipStatus's out-of-line default constructor: clears
// the low 3 bits of the flag byte and the low 29 bits of the next dword. Inlined in
// HasReadyWeaponSlot and SetWatcherActive, where the port zero-initialises instead. No port
// caller: its one retail caller, FUN_062e7a30 (SystemManagerTimerTable::FindClosestObstacleToAvoid,
// SystemManagerTimerTable.cpp), does not call it in the port. A named member rather than a
// constructor, so EquipStatus has no user-provided constructor.
// ---------------------------------------------------------------------------
void EquipStatus::InitBits()
{
    flags = flags & 0xf8;
    equipFlags &= 0xe0000000;
}
