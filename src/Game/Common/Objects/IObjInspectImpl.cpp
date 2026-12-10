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
#include "Common/Universe.h" // Universe::IZone (GetZoneProps)
#include "DACOM/DACOM.h"
#include "Common/FLIDMaker.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <new>

// Object class tests used in this file: IsObjectClass with CLASS_SIMPLE (everything derived
// from CSimple), CLASS_EQ_OBJ (CEqObj and CShip), CLASS_SHIP and CLASS_SOLAR; CLASS_GUIDED is
// compared exactly.

// ============================================================================
// IObjInspectImpl — ctor / dtor / operator=
// ============================================================================

// Retail: 0x062befa0
IObjInspectImpl::IObjInspectImpl()
{
    // The base constructors do all the work.
}

// Retail: 0x062befd0
IObjInspectImpl::IObjInspectImpl(IObjInspectImpl const& other)
{
    // Copies the watcher-list head and the object pointer as they are.
    Head = other.Head;
    m_Object = other.m_Object;
}

// Retail: 0x062bf070
IObjInspectImpl::~IObjInspectImpl()
{
    // Only the base destructors (~CBase, then ~CWatchable, which unlinks every watcher of this
    // instance).
}

// Retail: 0x062bf030
IObjInspectImpl& IObjInspectImpl::operator=(IObjInspectImpl const& other)
{
    // As the copy constructor; no self-assignment test.
    Head = other.Head;
    m_Object = other.m_Object;
    return *this;
}

// ============================================================================
// IObjInspectImpl — helper accessors
// ============================================================================

// File-local helpers for the class tests and the gun lookup; IObjInspectImpl exports no such
// members.
// Helpers local to this file.
namespace
{
    // File-local shorthand for FLIDMaker::ID_VALUE_MASK, the value bits of an id.
    constexpr unsigned ID_VALUE_MASK = FLIDMaker::ID_VALUE_MASK;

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

        CEquip* found = eq->GetEquipManager().FindByID(equipID);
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

// Retail: 0x062bf160
int IObjInspectImpl::GetToughness() const
{
    CEqObj* eq = InspectEqObj(m_Object);
    if (eq == nullptr)
        return 0;
    unsigned rank = 0;
    Reputation::Vibe::GetRank(eq->GetVibe(), rank);
    return (int)rank;
}

// Retail: 0x062bf1a0
Vector const& IObjInspectImpl::GetPosition() const
{
    // The object is not null-tested, here or in the accessors below.
    return m_Object->GetPosition();
}

// Retail: 0x062bf1b0
Vector IObjInspectImpl::GetVelocity() const
{
    return m_Object->GetVelocity();
}

// Retail: 0x062bf1d0
Vector IObjInspectImpl::GetAngularVelocity() const
{
    return m_Object->GetAngularVelocity();
}

// One body with GetOrientation in the original: the orientation followed by the world
// position is one Transform.
// Retail: 0x062bf1f0
Transform const& IObjInspectImpl::GetTransform() const
{
    return m_Object->GetTransform();
}

// Retail: 0x062bf1f0
Matrix const& IObjInspectImpl::GetOrientation() const
{
    return m_Object->GetOrientation();
}

// Retail: 0x062bf200
long IObjInspectImpl::GetIndex() const
{
    return m_Object->GetIndex();
}

// Retail: 0x062bf210
unsigned int const IObjInspectImpl::GetID() const
{
    // Reads the ID through the CSimple narrowing with no null test (Server.dll's copy is
    // identical).
    return InspectSimple(m_Object)->GetID();
}

// Retail: 0x062bf230
int IObjInspectImpl::GetGoodID(unsigned& outID) const
{
    // The loot's contents archetype (no null test), not the crate's.
    if (m_Object != nullptr && IsObjectClass(m_Object, CObject::CLASS_LOOT))
    {
        outID = Arch2Good(static_cast<CLoot const*>(m_Object)->ContentsArch()->Nickname.ID);
        return 0;
    }
    return -3;
}

// Retail: 0x062bf270
int IObjInspectImpl::GetArchetypeExtents(Vector& minimum, Vector& maximum) const
{
    if (m_Object->GetSurfaceExtents(minimum, maximum))
    {
        return 0;
    }
    memset(&minimum, 0, sizeof(minimum));
    memset(&maximum, 0, sizeof(maximum));
    return -5;
}

// Retail: 0x062bf2d0
float IObjInspectImpl::GetMass() const
{
    return m_Object->GetMass();
}

// Retail: 0x062bf2b0
int IObjInspectImpl::GetPhysicalRadius(float& radius, Vector& center) const
{
    radius = m_Object->GetPhysicalRadiusR(center);
    return 0;
}

// ============================================================================
// IObjInspectImpl — status / health
// ============================================================================

// Retail: 0x062bf2e0
int IObjInspectImpl::GetStatus(float& health) const
{
    // The type and the equipment manager are read through the narrowed pointers with no null
    // test. For a trade lane ring the health is 0 as soon as one shield is not functioning,
    // else 1; -3 only when there is none at all. Otherwise the relative health, negative
    // clamped to 0.
    CSimple* s = InspectSimple(m_Object);
    if (s->GetType() == OBJ_TRADELANE_RING) {
        CEqObj* eq = InspectEqObj(m_Object);
        EquipTraverser walk(EQUIP_TYPE_SHIELD);
        CEquip* e = eq->GetEquipManager().Traverse(walk);
        if (e == nullptr) {
            return -3;
        }
        do {
            if (!e->IsFunctioning()) {
                health = 0.0f;
                return 0;
            }
            health = 1.0f;
            e = eq->GetEquipManager().Traverse(walk);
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

// Retail: 0x062bf3d0
int IObjInspectImpl::GetStatus(float& hitPts, float& maxHitPts) const
{
    CSimple* s = InspectSimple(m_Object);
    if (s == nullptr) {
        return -3;
    }
    hitPts = s->GetHitPts();
    maxHitPts = s->GetMaxHitPts();
    return 0;
}

// Retail: 0x062bf410
int IObjInspectImpl::GetShieldStatus(float& health, bool& active) const
{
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

// Retail: 0x062bf480
int IObjInspectImpl::GetShieldStatus(float& curHealth, float& maxHealth, bool& active) const
{
    // Sums GetHitPoints and GetMaxHitPoints over the shields; active is overwritten per
    // shield, so it ends as the last one's IsFunctioning.
    CEqObj* eq = InspectEqObj(m_Object);
    if (eq == nullptr) {
        return -3;
    }
    curHealth = 0.0f;
    maxHealth = 0.0f;
    active = false;
    EquipTraverser walk(EQUIP_TYPE_SHIELD);
    CEquip* e = eq->GetEquipManager().Traverse(walk);
    while (e != nullptr) {
        curHealth += e->GetHitPoints();
        maxHealth += e->GetMaxHitPoints();
        active = e->IsFunctioning();
        e = eq->GetEquipManager().Traverse(walk);
    }
    return 0;
}

// Retail: 0x062bf540
int IObjInspectImpl::GetData(void const*& outData) const
{
    outData = nullptr;
    return -3;
}

// ============================================================================
// IObjInspectImpl — movement / physics queries
// ============================================================================

// Retail: 0x062bf560
float IObjInspectImpl::GetTimeToAccelerate(float from, float to, float dt,
                                               ThrustEquipType type) const
{
    // The CShip forwarders below return -1.0f for a non-ship.
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        return sh->GetTimeToAccelerate(from, to, dt, type);
    }
    return -1.0f;
}

// Retail: 0x062bf5a0
float IObjInspectImpl::GetDistanceTravelled(float speed, float dt, float accel,
                                               ThrustEquipType type) const
{
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        return sh->GetDistanceTravelled(speed, dt, accel, type);
    }
    return -1.0f;
}

// Retail: 0x062bf5e0
float IObjInspectImpl::GetInitialSpeedToCoastDistance(float speed, bool stop) const
{
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        return sh->GetInitialSpeedToCoastDistance(speed, stop);
    }
    return -1.0f;
}

// Retail: 0x062bf650
float IObjInspectImpl::GetSpeed(float throttle, ThrustEquipType type) const
{
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        return sh->GetSpeed(throttle, type);
    }
    return -1.0f;
}

// Retail: 0x062bf620
float IObjInspectImpl::GetProjectedThrottle(float speed, ThrustEquipType type) const
{
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        return sh->GetProjectedThrottle(speed, type);
    }
    return -1.0f;
}

// Retail: 0x062bf720
float IObjInspectImpl::GetTimeToAccelerateAngularly(float from, float to, float dt) const
{
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        return sh->GetTimeToAccelerateAngularly(from, to, dt);
    }
    return -1.0f;
}

// Retail: 0x062bf680
float IObjInspectImpl::GetTimeToAccelerateAngularly(float from, float to, float dt,
                                                         float maxSpeed) const
{
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        return sh->GetTimeToAccelerateAngularly(from, to, dt, maxSpeed);
    }
    return -1.0f;
}

// Retail: 0x062bf760
float IObjInspectImpl::GetAngularDistanceTravelled(float from, float to, float dt) const
{
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        return sh->GetAngularDistanceTravelled(from, to, dt);
    }
    return -1.0f;
}

// Retail: 0x062bf6d0
float IObjInspectImpl::GetAngularDistanceTravelled(float from, float to, float dt,
                                                       float maxSpeed) const
{
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        return sh->GetAngularDistanceTravelled(from, to, dt, maxSpeed);
    }
    return -1.0f;
}

// Retail: 0x062bf800
float IObjInspectImpl::GetAngularSpeedXY(float speed, float maxSpeed) const
{
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        return sh->GetAngularSpeedXY(speed, maxSpeed);
    }
    return -1.0f;
}

// Retail: 0x062bf7a0
float IObjInspectImpl::GetProjectedAxisThrottleXY(float speed) const
{
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        return sh->GetProjectedAxisThrottleXY(speed);
    }
    return -1.0f;
}

// Retail: 0x062bf7d0
float IObjInspectImpl::GetProjectedAxisThrottleZ(float speed) const
{
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        return sh->GetProjectedAxisThrottleZ(speed);
    }
    return -1.0f;
}

// Retail: 0x062bf840
float IObjInspectImpl::GetAngularSpeedZ(float speed) const
{
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        return sh->GetAngularSpeedZ(speed);
    }
    return -1.0f;
}

// Retail: 0x062bf870
float IObjInspectImpl::GetMaxBankAngle() const
{
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        return sh->GetMaxBankAngle();
    }
    return 0.0f;
}

// Retail: 0x062bf8a0
int IObjInspectImpl::GetThrottle(float& outThrottle) const
{
    // The accessors below leave the output untouched on -3.
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        outThrottle = sh->GetThrottle();
        return 0;
    }
    return -3;
}

// Retail: 0x062bf8d0
int IObjInspectImpl::GetAxisThrottle(Vector& outThrottle) const
{
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        outThrottle = sh->GetAxisThrottle();
        return 0;
    }
    return -3;
}

// Retail: 0x062bf910
int IObjInspectImpl::GetNudgeVec(Vector& outVec) const
{
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        outVec = sh->GetNudgeVec();
        return 0;
    }
    return -3;
}

// Retail: 0x062bf960
int IObjInspectImpl::GetStrafeDir(StrafeDir& outDir) const
{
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

// Retail: 0x062bfa80
int IObjInspectImpl::AreThrustersActive(bool& outActive) const
{
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        outActive = sh->AnyThrustersOn();
        return 0;
    }
    return -3;
}

// Retail: 0x062bf9a0
int IObjInspectImpl::IsCruiseActive(bool& outActive) const
{
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        outActive = sh->IsCruiseActive();
        return 0;
    }
    return -3;
}

// Retail: 0x062bf9e0
int IObjInspectImpl::IsCruiseActive(bool& outCruise, bool& outCharging) const
{
    // outCharging (the SDK calls it a tradelane flag): cruise still charging, the cruise
    // charge time above the elapsed time on the first engine.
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

// Retail: 0x062bfc00
int IObjInspectImpl::GetTarget(IObjRW*& outTarget) const
{
    // No null test on the object; the class is compared exactly, not masked.
    if (m_Object->ObjectClass == CObject::CLASS_GUIDED) {
        CGuided const* g = static_cast<CGuided const*>(m_Object);
        outTarget = g->GetTarget();
        return 0;
    }
    if (m_Object->ObjectClass != CObject::CLASS_SHIP)
        return -3;
    CShip const* sh = static_cast<CShip const*>(m_Object);
    outTarget = sh->GetTarget();
    return 0;
}

// Retail: 0x062bfc50
int IObjInspectImpl::GetRank(Uint& outRank) const
{
    // outRank is written only on success.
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

// Retail: 0x062bfcb0
int IObjInspectImpl::GetAffiliation(Uint& outAffil) const
{
    // As GetRank.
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

// Retail: 0x062bfd10
int IObjInspectImpl::GetType(Uint& outType) const
{
    // outType is zeroed even on the -3 path.
    outType = 0;
    CSimple* s = InspectSimple(m_Object);
    if (s != nullptr) {
        outType = s->GetType();
        return 0;
    }
    return -3;
}

// Retail: 0x062bfd50
int IObjInspectImpl::GetBase(Uint& outBase) const
{
    // Solars only.
    if (m_Object != nullptr && IsObjectClass(m_Object, CObject::CLASS_SOLAR)) {
        outBase = static_cast<CEqObj const*>(m_Object)->GetBase();
        return 0;
    }
    return -3;
}

// Retail: 0x062bfd80
int IObjInspectImpl::GetDockTarget(Uint& outDock) const
{
    // Solars only, as GetBase.
    if (m_Object == nullptr || !IsObjectClass(m_Object, CObject::CLASS_SOLAR))
        return -3;
    CEqObj* eq = static_cast<CEqObj*>(const_cast<CObject*>(m_Object));
    outDock = eq->GetDockTarget();
    return 0;
}

// Retail: 0x062bfdb0
int IObjInspectImpl::GetZoneProps(unsigned long& outProps) const
{
    CSimple* s = InspectSimple(m_Object);
    if (s == nullptr)
        return -3;

    if (s->GetCurrentZone() != nullptr)
    {
        outProps = s->GetCurrentZone()->GetProperties();
        return 0;
    }
    outProps = 0;
    return -2;
}

// Retail: 0x062bfe00
float IObjInspectImpl::GetScannerInterference() const
{
    // The zone-adjusted accessor, not the raw falloff.
    CSimple const* const simple = InspectSimple(m_Object);
    if (simple != nullptr)
        return simple->GetScannerInterference();
    return 0.0f;
}

// Retail: 0x062bfe20
int IObjInspectImpl::GetPower(float& outPower) const
{
    CEqObj* eq = InspectEqObj(m_Object);
    if (eq != nullptr) {
        outPower = eq->GetPower();
        return 0;
    }
    return -3;
}

// Retail: 0x062bfbc0
int IObjInspectImpl::GetReputation(float& outRep, Uint const& groupID) const
{
    // Any Vibe error becomes -4.
    CEqObj* eq = InspectEqObj(m_Object);
    if (eq == nullptr)
        return -3;
    int vibeID = (int)eq->GetVibe();
    int result = Reputation::Vibe::GetGroupFeelingsTowards(vibeID, groupID, outRep);
    if (result != 0)
        return -4;
    return 0;
}

// Retail: 0x062bfac0
int IObjInspectImpl::GetAttitudeTowards(float& outAtt, IObjInspect const* other) const
{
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

// Retail: 0x062bfb40
int IObjInspectImpl::GetAttitudeTowardsSymmetrical(float& outAtt, IObjInspect const* other,
                                                       float& outReverse) const
{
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

// Retail: 0x062bfe60
bool IObjInspectImpl::IsPlayer() const
{
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        return sh->IsPlayer();
    }
    return false;
}

// Retail: 0x062bfe90
int IObjInspectImpl::GetHardpoint(char const* name, Vector* pos, Matrix* orient) const
{
    // No null test on the object.
    bool success = HardpointPosition(m_Object->GetIndex(), name, pos, orient);
    return success ? 0 : -2;
}

// Retail: 0x062bfed0
int IObjInspectImpl::FindEquipment(CEquip const*& outEquip, unsigned short const& equipID) const
{
    // outEquip is written even for a destroyed equip.
    CEqObj* eq = InspectEqObj(m_Object);
    if (eq == nullptr)
        return -3;

    CEquip* found = eq->GetEquipManager().FindByID(equipID);
    outEquip = found;
    if (found != nullptr && !found->IsDestroyed())
    {
        return 0;
    }
    return -2;
}

// Retail: 0x062bff30
int IObjInspectImpl::FindEquipment(unsigned short* const buf, Uint maxCount,
                                    Uint typeMask) const
{
    // Always 0 for a CEqObj. No null test on buf.
    CEqObj* eq = InspectEqObj(m_Object);
    if (eq == nullptr)
        return -3;

    Uint index = 0;
    EquipTraverser walk((int)typeMask);
    for (CEquip* eqItem = eq->GetEquipManager().Traverse(walk); eqItem != nullptr;
         eqItem = eq->GetEquipManager().Traverse(walk))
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
        // The terminator is SUBOBJ_ID_NONE.
        buf[index] = 0;
    }
    return 0;
}

// Retail: 0x062bffe0
int IObjInspectImpl::GetEquipmentStatus(EquipStatus& outStatus,
                                           unsigned short const& id) const
{
    CEqObj* eq = InspectEqObj(m_Object);
    if (eq == nullptr)
        return -3;

    CEquip* found = eq->GetEquipManager().FindByID(id);
    if (found != nullptr && !found->IsDestroyed())
    {
        // The virtual GetStatus sets three flag bits in place; outStatus is not zeroed first.
        found->GetStatus(outStatus);
        return 0;
    }
    return -2;
}

// Retail: 0x062c0460
int IObjInspectImpl::GetEquipmentVal(EquipmentVal& outVal, unsigned short const& id,
                                        EquipmentValType type, float param) const
{
    // Writes one member of outVal's union (Flag for EQUIP_VAL_AUTO_TURRET and EQUIP_VAL_SEEKER),
    // nothing else.
    int const kind = (int)type;

    if (m_Object == nullptr || !IsObjectClass(m_Object, CObject::CLASS_EQ_OBJ))
        return -3;
    CEquip* const found = static_cast<CEqObj*>(m_Object)->GetEquipManager().FindByID(id);
    if (found == nullptr || found->IsDestroyed())
        return -2;

    float floatVal;
    int intVal;
    switch (found->GetType())
    {
    case EQUIP_TYPE_POWER:
    {
        // EQUIP_VAL_POWER_DRAW -> ChargeRate, EQUIP_VAL_CAPACITY -> Capacity; 0.0f once
        // destroyed.
        Archetype::CPowerArchetype const* const arch = static_cast<Archetype::CPowerArchetype const*>(found->EquipArch());
        if (kind == EQUIP_VAL_POWER_DRAW)
            floatVal = found->IsDestroyed() ? 0.0f : arch->ChargeRate;
        else if (kind == EQUIP_VAL_CAPACITY)
            floatVal = found->IsDestroyed() ? 0.0f : arch->Capacity;
        else
            return -3;
        outVal.Value = floatVal;
        return 0;
    }
    case EQUIP_TYPE_ENGINE:                                                      // CEEngine
    {
        if (kind != EQUIP_VAL_POWER_DRAW)
            return -3;
        // An out-of-range param gives -4; NaN passes the clamp but fails the equality, so -4.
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
        outVal.Value = floatVal;
        return 0;
    }
    case EQUIP_TYPE_THRUSTER:                                                    // CEThruster
        if (kind != EQUIP_VAL_POWER_DRAW)
            return -3;
        floatVal = static_cast<CEThruster*>(found)->GetPowerDraw();
        outVal.Value = floatVal;
        return 0;
    case EQUIP_TYPE_GUN:                                                         // CEGun
    {
        CEGun* const gun = static_cast<CEGun*>(found);
        // ProjectileArch() is the munition archetype, EquipArch() the gun's.
        Archetype::CMunitionArchetype const* const ammo = static_cast<Archetype::CMunitionArchetype const*>(gun->ProjectileArch());
        Archetype::CGunArchetype const* const gunArch = static_cast<Archetype::CGunArchetype const*>(found->EquipArch());
        switch (kind)
        {
        case EQUIP_VAL_POWER_DRAW:
            floatVal = (float)gun->GetPowerDrawPerFire();
            outVal.Value = floatVal;
            return 0;
        case EQUIP_VAL_HULL_DAMAGE_PER_FIRE:
        {
            // Unsigned widening.
            unsigned const perFire = gun->GetProjectilesPerFire();
            floatVal = (float)((double)perFire * ammo->HullDamage);
            outVal.Value = floatVal;
            return 0;
        }
        case EQUIP_VAL_REFIRE_DELAY:
            outVal.Value = gunArch->RefireDelay;
            return 0;
        case EQUIP_VAL_AMMO_COUNT:
            intVal = gun->GetAmmoCount();
            outVal.IntValue = intVal;
            return 0;
        case EQUIP_VAL_RANGE:
            floatVal = gun->GetMunitionRange();
            outVal.Value = floatVal;
            return 0;
        case EQUIP_VAL_MUNITION_KIND:
            // The CruiseDisruptor byte 1 -> cruise disruptor; HP_TYPE_TORPEDO -> torpedo; else
            // by Seeker.
            if (*reinterpret_cast<unsigned char const*>(&ammo->CruiseDisruptor) == 1)
                intVal = MUNITION_KIND_CRUISE_DISRUPTOR;
            else if (ammo->HPType == HP_TYPE_TORPEDO)
                intVal = MUNITION_KIND_TORPEDO;
            else
                intVal = ammo->Seeker != 0 ? MUNITION_KIND_SEEKER : MUNITION_KIND_PLAIN;
            outVal.IntValue = intVal;
            return 0;
        case EQUIP_VAL_MUZZLE_VELOCITY:
            outVal.Value = gunArch->MuzzleVelocity;
            return 0;
        case EQUIP_VAL_AUTO_TURRET:
            outVal.Flag = (unsigned char)gunArch->AutoTurret;
            return 0;
        case EQUIP_VAL_SEEKER:
            outVal.Flag = ammo->Seeker != 0 ? 1 : 0;
            return 0;
        case EQUIP_VAL_TARGET_ID:
        {
            // The gun target's ID, or 0.
            CSimple* target = nullptr;
            unsigned short subID = 0;
            gun->GetTarget(target, subID);
            intVal = target != nullptr ? (int)target->GetID() : 0;
            outVal.IntValue = intVal;
            return 0;
        }
        default:
            return -3;
        }
    }
    case EQUIP_TYPE_SCANNER:                                                     // CEScanner
        if (kind == EQUIP_VAL_RANGE)
        {
            floatVal = static_cast<CEScanner*>(found)->GetRadarRange();
            outVal.Value = floatVal;
            return 0;
        }
        if (kind == EQUIP_VAL_CARGO_SCAN_RANGE)
        {
            outVal.Value = static_cast<Archetype::CScannerArchetype const*>(found->EquipArch())->CargoScanRange;
            return 0;
        }
        return -3;
    case EQUIP_TYPE_TRACTOR:                                                     // CETractor
        if (kind != EQUIP_VAL_RANGE)
            return -3;
        floatVal = static_cast<CETractor*>(found)->GetRange();
        outVal.Value = floatVal;
        return 0;
    default:
        return -3;
    }
}

// Retail: 0x062c0170
int IObjInspectImpl::CanPointAt(bool& outCanPoint, unsigned short const& equipID,
                                    Vector const& point, float angle) const
{
    CEGun* gun = nullptr;
    int const result = FindLiveGun(m_Object, equipID, gun);
    if (result != 0)
        return result;
    outCanPoint = gun->CanPointAt(point, angle);
    return 0;
}

// Retail: 0x062c00e0
int IObjInspectImpl::IsPointingAt(bool& outIsPointing, unsigned short const& equipID,
                                     float angle) const
{
    CEGun* gun = nullptr;
    int const result = FindLiveGun(m_Object, equipID, gun);
    if (result != 0)
        return result;
    outIsPointing = gun->CanSeeTargetObject(angle);
    return 0;
}

// Retail: 0x062c0050
int IObjInspectImpl::GetTgtLeadFirePos(unsigned short const& equipID, Vector& outPos) const
{
    CEGun* gun = nullptr;
    int const result = FindLiveGun(m_Object, equipID, gun);
    if (result != 0)
        return result;
    bool computed = gun->ComputeTgtLeadPosition(outPos);
    return computed ? 0 : -1;
}

// Retail: 0x062c0200
int IObjInspectImpl::GetSubtarget(unsigned short& outSub) const
{
    // As GetTarget: no null test, exact class compare.
    if (m_Object->ObjectClass == CObject::CLASS_GUIDED)
    {
        CGuided const* g = static_cast<CGuided const*>(m_Object);
        outSub = g->GetSubTarget();
        return 0;
    }
    if (m_Object->ObjectClass == CObject::CLASS_SHIP)
    {
        CShip const* s = static_cast<CShip const*>(m_Object);
        outSub = s->GetSubTarget();
        return 0;
    }
    return -3;
}

// Retail: 0x062c0240
int IObjInspectImpl::GetSubtargetCenterOfMass(Vector& outCenter) const
{
    CShip const* ship = InspectShip(m_Object);
    if (ship == nullptr)
        return -3;

    unsigned short subID = 0;
    if (GetSubtarget(subID) != 0)
        return -3;
    if (subID == SUBOBJ_ID_NONE)
        return -1;

    IObjRW* targetRW = ship->GetTarget();
    if (targetRW == nullptr)
        return -5;

    // The target's own GetSubObjCenterOfMass.
    return targetRW->GetSubObjCenterOfMass(subID, outCenter);
}

// Retail: 0x062c0360
Vector IObjInspectImpl::GetCenterOfMass() const
{
    // No null check.
    return m_Object->GetCenterOfMass();
}

// Retail: 0x062c0380
int IObjInspectImpl::GetSubObjCenterOfMass(unsigned short subID, Vector& outCenter) const
{
    // Forwards to the CEqObj virtual.
    if (m_Object != nullptr && IsObjectClass(m_Object, CObject::CLASS_EQ_OBJ))
    {
        return static_cast<CEqObj*>(m_Object)->GetSubObjCenterOfMass(subID, outCenter)
               ? 0 : -2;
    }
    return -3;
}

// Retail: 0x062c03c0
bool IObjInspectImpl::IsTargetable() const
{
    // The virtual IsTargetable (CEqObj overrides it).
    CSimple* s = InspectSimple(m_Object);
    if (s == nullptr)
        return false;
    return s->IsTargetable();
}

// Retail: 0x062c03e0
int IObjInspectImpl::GetScanlist(ScanList const*& outList, Uint type, bool flag) const
{
    // No null test on the CEqObj narrowing, so there is no -3 path.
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
    outList = &scanner->Scans;
    return 0;
}

// Retail: 0x062c0330
int IObjInspectImpl::GetHoldLeft(float& outHold) const
{
    CShip* ship = InspectShip(m_Object);
    if (ship != nullptr)
    {
        outHold = (float)ship->GetCargoHoldRemaining();
        return 0;
    }
    return -3;
}

// Retail: 0x06263a70
CObject const* IObjInspectImpl::Cobject() const
{
    return m_Object;
}

// ============================================================================
// IObjInspectImpl — dock / formation
// ============================================================================

// Retail: 0x062c0870
bool IObjInspectImpl::HasDockHardpoints() const
{
    // No null test on the archetype. TERM_BERTH, TERM_RING (ring or pad) and TERM_JUMP count.
    if (m_Object == nullptr || !IsObjectClass(m_Object, CObject::CLASS_EQ_OBJ))
        return false;

    std::vector<Archetype::CEqObjArchetype::DockingSphere> const& spheres =
        static_cast<Archetype::CEqObjArchetype const*>(m_Object->GetArchetype())->DockingSpheres;

    for (std::vector<Archetype::CEqObjArchetype::DockingSphere>::const_iterator it = spheres.begin();
         it != spheres.end(); ++it)
    {
        unsigned const type = it->Type;
        if (type == TERM_BERTH || type == TERM_RING || type == TERM_JUMP)
            return true;
    }
    return false;
}

// Retail: 0x062c08c0
int IObjInspectImpl::GetDockHardpoints(int index, TerminalType* type, Transform* xformA,
                                          Transform* xformB, Transform* xformC,
                                          float* distance) const
{
    if (m_Object == nullptr || !IsObjectClass(m_Object, CObject::CLASS_EQ_OBJ))
        return -5;

    std::vector<Archetype::CEqObjArchetype::DockingSphere> const& spheres =
        static_cast<Archetype::CEqObjArchetype const*>(m_Object->GetArchetype())->DockingSpheres;
    if (index == -1 || spheres.data() == nullptr || (unsigned)index >= spheres.size())
        return -4;
    Archetype::CEqObjArchetype::DockingSphere const& sphere = spheres[(unsigned)index];

    if (type != nullptr)
        *type = (TerminalType)sphere.Type;
    if (distance != nullptr)
        *distance = sphere.Radius;

    // xformA from the mount hardpoint (GetHardpoint). No null test on xformA.
    char const* const mountName = sphere.HardpointName.c_str();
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
    // xformA and makes the result -2.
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

// Retail: 0x062c0aa0
int IObjInspectImpl::EnumerateSubtargets(CSubtargetEnumerator* subtargetEnumerator) const
{
    // Two independent walks: the attached equipment through EnumerateEquip, then the
    // collision groups through EnumerateSubpart even if the first stopped early.
    // subtargetEnumerator is not tested.
    CEqObj* eq = InspectEqObj(m_Object);
    if (eq == nullptr)
        return -3;

    EquipTraverser walk(EQUIP_TYPE_MINE_DROPPER | EQUIP_TYPE_CM_DROPPER | EQUIP_TYPE_GUN |
                         EQUIP_TYPE_SHIELD | EQUIP_TYPE_SHIELD_GEN | EQUIP_TYPE_THRUSTER |
                         EQUIP_TYPE_CARGO_POD | EQUIP_TYPE_CLOAK);
    CEquip* eqItem = eq->GetEquipManager().Traverse(walk);
    while (eqItem != nullptr)
    {
        if (!subtargetEnumerator->EnumerateEquip(eqItem->GetID(), eqItem->GetType()))
            break;
        eqItem = eq->GetEquipManager().Traverse(walk);
    }

    ArchGrpTraverser groupWalk;
    ArchGroup* group = eq->GetArchGroups().Traverse(groupWalk);
    while (group != nullptr)
    {
        if (!subtargetEnumerator->EnumerateSubpart(group->GetID(), group->GetCollisionGroupType()))
            break;
        group = eq->GetArchGroups().Traverse(groupWalk);
    }

    return 0;
}

// Retail: 0x062c0b70
int IObjInspectImpl::EnumerateCargo(CCargoEnumerator* cargoEnumerator) const
{
    // cargoEnumerator is not tested; the EQUIP_TYPE_CARGO traverser yields cargo only, so the
    // count is read without a cast check. The id is passed by reference to a copy.
    CEqObj* eq = InspectEqObj(m_Object);
    if (eq == nullptr)
        return -3;

    EquipTraverser walk(EQUIP_TYPE_CARGO);
    CEquip* e = eq->GetEquipManager().Traverse(walk);
    while (e != nullptr)
    {
        unsigned short const id = e->GetID();
        if (!cargoEnumerator->Enumerate(id, e->EquipArch(), (int)static_cast<CECargo*>(e)->GetCount()))
            break;
        e = eq->GetEquipManager().Traverse(walk);
    }
    return 0;
}

// Retail: 0x062c0c00
int IObjInspectImpl::ScanCargo(IObjRW* target, EquipDescVector& outCargo) const
{
    // target is the scanned object; once ScanCargo completes, outCargo receives a copy of
    // this ship's scanner cargo results. No null test on target.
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

    // A non-owning view of the scanner's buffer, so operator= makes the deep copy.
    // The view drops the pointers before ~EquipDescVector (which frees Begin) runs.
    EquipDescVector scannerCargoView;
    scannerCargoView.Begin = sc->CargoVecBegin;
    scannerCargoView.End = sc->CargoVecEnd;
    scannerCargoView.Cap = sc->CargoVecCapacityEnd;
    outCargo = scannerCargoView;
    scannerCargoView.Begin = nullptr;
    scannerCargoView.End = nullptr;
    scannerCargoView.Cap = nullptr;
    return 0;
}

// Retail: 0x062c02b0
int IObjInspectImpl::GetFormationOffset(Vector& outOffset) const
{
    CShip* sh = InspectShip(m_Object);
    if (sh == nullptr)
        return -3;
    outOffset = sh->FormationOffset;
    return 0;
}

// Retail: 0x062c02f0
int IObjInspectImpl::GetFormationLeader(IObjRW*& outLeader) const
{
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        outLeader = sh->GetFormationLeader().Get();
        return 0;
    }
    return -3;
}

// Retail: 0x062c10c0
int IObjInspectImpl::GetFollowOffset(Vector& outOffset) const
{
    // Returns 0 on both paths; outOffset is untouched without a ship.
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        outOffset = sh->GetFollowOffset();
    }
    return 0;
}

// Retail: 0x062c1100
int IObjInspectImpl::GetFollowLeader(IObjRW*& outLeader) const
{
    // Returns 0 on both paths, as GetFollowOffset.
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        outLeader = sh->GetFollowLeader();
    }
    return 0;
}

// Retail: 0x062c1130
bool IObjInspectImpl::GenerateFollowOffset(IObjInspect const* leader, Transform& outXform) const
{
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        return sh->GenerateFollowOffset(leader, outXform);
    }
    return false;
}

// Retail: 0x062c1150
int IObjInspectImpl::GetBehaviorID() const
{
    // The manager's current behavior index when there is one, else the CEqObj's own
    // BehaviorIndex.
    CEqObj* eq = InspectEqObj(m_Object);
    if (eq == nullptr)
        return -1;
    IBehaviorManager* mgr = eq->GetBehaviorInterface();
    if (mgr != nullptr) {
        return mgr->GetCurrentBehaviorIndex();
    }
    return eq->BehaviorIndex;
}

// Retail: 0x062c1190
int IObjInspectImpl::GetFormationFollowers(IObjRW** const outFollowers, Uint maxCount) const
{
    CShip* sh = InspectShip(m_Object);
    if (sh != nullptr) {
        return sh->GetFormationFollowers(outFollowers, maxCount);
    }
    return 0;
}

// Retail: 0x062c11b0
int IObjInspectImpl::GetAtmosphereRange(float& outRange) const
{
    if (m_Object != nullptr && IsObjectClass(m_Object, CObject::CLASS_SOLAR)) {
        outRange = static_cast<CSolar const*>(m_Object)->GetAtmosphereRange();
        return 0;
    }
    return -3;
}

// Retail: 0x062c1040
int IObjInspectImpl::IsUsingTradelane(bool* outUsing) const
{
    // Always writes, with no null check, and returns 0.
    CShip* sh = InspectShip(m_Object);
    *outUsing = (sh != nullptr) ? sh->IsUsingTradelane() : false;
    return 0;
}

// Helpers local to this file.
namespace
{
    // Called only by GetLaneStart. owner is the asking ship, ring the lane ring it enters at;
    // inOutLane, when set, is the next ring already chosen.
    // Retail: 0x062c2430
    int ResolveLaneStart(IObjInspect const* owner, IObjInspect const* ring, IObjInspect const*& inOutLane,
                         Vector& outStart, Vector& outDir, IObjDB* objectDB)
    {
        if (owner == nullptr || ring == nullptr)
            return -4;

        // As in the original, GetOrientation is called and its result dropped.
        (void)ring->GetOrientation();

        // GetLaneDirection: from the given next ring against the ring's frame, else from the
        // ring against the owner's frame.
        bool forward = false;
        int status;
        if (inOutLane != nullptr)
            status = inOutLane->GetLaneDirection(ring->GetTransform(), &forward);
        else
            status = ring->GetLaneDirection(owner->GetTransform(), &forward);
        if (status != 0)
            return -4;

        // TraverseRings, then the object database's FindByID; none -> the other way, once.
        unsigned ringID = 0;
        ring->TraverseRings(ringID, forward);
        inOutLane = objectDB->FindByID(&ringID);
        if (inOutLane == nullptr)
        {
            forward = !forward;
            ring->TraverseRings(ringID, forward);
            inOutLane = objectDB->FindByID(&ringID);
        }
        if (inOutLane == nullptr)
        {
            // A ring with no existing neighbour belongs to no lane; the request is refused.
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: Tradelane ring 0x%08x has no prev_ring or next_ring that "
                  "exists; docking with it is refused\n",
                  "E:\\FL\\Scratch\\Source\\Common\\IObjImpl.cpp", __LINE__, ring->GetID());
            return -4;
        }

        // A ring whose model lacks the lane hardpoint has no lane start; the request is refused.
        char const* const laneHardpoint = forward ? "HpRightLane" : "HpLeftLane";
        Vector hardpointPos;
        Matrix hardpointOrient;
        if (ring->GetHardpoint(laneHardpoint, &hardpointPos, &hardpointOrient) != 0)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: Tradelane ring 0x%08x has no hardpoint %s; docking with it "
                  "is refused\n",
                  "E:\\FL\\Scratch\\Source\\Common\\IObjImpl.cpp", __LINE__, ring->GetID(),
                  laneHardpoint);
            return -5;
        }

        // outDir is VecNormalize3 of the float differences.
        outStart = hardpointPos;
        Vector const& ringPos = ring->GetPosition();
        Vector const& lanePos = inOutLane->GetPosition();
        Vector const delta{ lanePos.x - ringPos.x, lanePos.y - ringPos.y, lanePos.z - ringPos.z };
        Vector dir;
        VecNormalize3(&delta, &dir);
        outDir = dir;
        return 0;
    }
} // namespace

// Retail: 0x062c1080
int IObjInspectImpl::GetLaneStart(IObjInspect const* self, IObjInspect const*& outLane,
                                     Vector& outStart, Vector& outEnd) const
{
    // The object database is read through the CSimple narrowing with no null test.
    CSimple const* simple = nullptr;
    if (m_Object != nullptr && ((unsigned)m_Object->ObjectClass & 3) == 3)
        simple = static_cast<CSimple const*>(m_Object);
    return ResolveLaneStart(this, self, outLane, outStart, outEnd, simple->GetObjectDatabase());
}

// Retail: 0x062c0e30
int IObjInspectImpl::GetLaneDirection(Transform const& xform, bool* outDir) const
{
    // Lane rings only. The ring centre is the physical-radius centre, or the position when
    // that fails. Float differences, column 2 of the ring's transform; NaN writes false. No
    // null test on outDir.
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

// Retail: 0x062c0f20
int IObjInspectImpl::GetRingSide(Transform const& xform, bool* outSide) const
{
    // As GetLaneDirection, but the differences stay unrounded and the sign test is "greater
    // than". No null test on outSide.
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

// Retail: 0x062c0fe0
int IObjInspectImpl::TraverseRings(Uint& outRing, bool forward) const
{
    // Lane rings only. The ring id's value bits are tested, not the whole id.
    if (m_Object == nullptr || !IsObjectClass(m_Object, CObject::CLASS_SOLAR))
        return -4;

    CSolar const* solar = static_cast<CSolar const*>(m_Object);
    if (!solar->IsLaneRing())
        return -4;

    outRing = forward ? solar->GetNextTradeRing() : solar->GetPrevTradeRing();
    return (outRing & ID_VALUE_MASK) != 0 ? 0 : -2;
}

// Retail: 0x0629ba00
bool IObjInspectImpl::IsDying() const
{
    return false;
}

// ===========================================================================
// Retail Common.dll exports all 47 members of its VC6 std::vector<IObjInspect*>; the port
// exports the modern instantiation. The importing declaration is in IObjInspectImpl.h.
// ===========================================================================
template class COMMON_API std::vector<IObjInspect*>;

// ---------------------------------------------------------------------------
// EquipStatus::InitBits
// ---------------------------------------------------------------------------

// EquipStatus's out-of-line default constructor in the original: clears the low 3 bits of
// the flag byte and the low 29 bits of the next dword. HasReadyWeaponSlot and
// SetWatcherActive zero-initialise instead. Nothing calls it: its one caller in the
// original, SystemManagerTimerTable::FindClosestObstacleToAvoid, does not call it here. A
// named member rather than a constructor, so EquipStatus has no user-provided constructor.
// Retail: 0x062e8270
void EquipStatus::InitBits()
{
    Flags = Flags & 0xf8;
    EquipFlags &= 0xe0000000;
}
