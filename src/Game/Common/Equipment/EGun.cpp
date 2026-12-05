// CEGun: the gun equipment, with its JointChannel and the turret aiming helpers.
//
// Declared in ELauncher.h; shared helpers are in EquipInternal.h (namespace
// CmnCequip).
//
// Retail: Common.dll, Common\CEGun.cpp.

#include "Common/Equip.h"
#include "Common/ELauncher.h"
#include "Common/Constants.h"
#include "Port/BitCast.h"  // BitCast
#include "X86Math/X86Math.h"

#include "Common/AnimDB.h"  // AnimDB::Add/Rem

#include "Common/Object.h"
#include "Common/Csys.h"     // Acquire3DMathEngine
#include "Common/Fuse.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/PhySys.h"
#include "Common/Spatial.h"
#include "Common/Timing.h"
#include "Common/Universe.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "Math/X87Trig.h"        // retail's inline FCOS / FPTAN / FPATAN
#include "Port/OptionalFixes.h"  // FL_FIX_TURRET_ALIGNED_TEST
#include "ivp_physics/ivp_real_object.h"
#include "ivp_physics/ivp_controller.h"

#include <cstdarg>
#include <cstdint>
#include <math.h>
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "EquipInternal.h"

using namespace CmnCequip;

// Helpers local to this file.
namespace
{
    const char g_CEGunSource[] = "E:\\FL\\Scratch\\Source\\Common\\CEGun.cpp";
    const float DEG_TO_RAD = 0.017453292f;   // DAT_0639d210
    const float GUN_PI = 3.1415927f;
    const float GUN_TWO_PI = 6.2831855f;
    const float SEE_TARGET_ANGLE = 0.05235988f;
    const float TARGET_POINT_HOLD = 2.0f;
    const float SEEKER_LEAD_SPEED = 1.0e9f;

    const unsigned WATCHABLE_OFFSET = 0x9c;   // offsetof(CSimple, m_SelfWatchable)

    // CEGun's lock watcher (+0x250) watches CSimple::m_SelfWatchable; retail recovers the CSimple
    // with `W ? W - 0x9c : 0` and then tests the result for null as well (W == 0x9c).
    CSimple* DecodeLockWatchable(CWatchable const* watch)
    {
        if (watch == nullptr)
            return nullptr;
        // The owning CSimple of its m_SelfWatchable member (container-of; no base class to cast to).
        return reinterpret_cast<CSimple*>(((char*)watch - WATCHABLE_OFFSET));
    }

    CWatchable const* EncodeLockWatchable(CSimple* target)
    {
        if (target == nullptr)
            return nullptr;
        return &target->m_SelfWatchable;
    }

    double JointAbsDelta(CEGun::CJointChannel const& joint)
    {
        // Inlined in Update, CanSeeTargetObject and FUN_06297560.
        double delta = fabs((double)(joint.m_Current) - joint.m_Desired);
#if FL_FIX_TURRET_ALIGNED_TEST
        // Retail (FSUBR pi, .text:06298611) folds an unlimited joint's delta above pi to
        // pi - delta, a negative value that every "within angle" test accepts. The port uses the
        // short-way error 2pi - delta, as JointChannel::Tick already turns.
        if (Joint.bLimited == 0 && kGunPi < Delta)
            Delta = (double)(kGunTwoPi) - Delta;
#else
        // Retail: an unlimited joint folds a delta above pi to pi - delta, not 2pi - delta
        // (FSUBR pi, .text:06298611).
        if (joint.m_Limited == 0 && GUN_PI < delta)
            delta = (double)(GUN_PI) - delta;
#endif
        return delta;
    }

    bool JointWithin(CEGun::CJointChannel const& joint, float threshold)
    {
        if (joint.m_EngineIndex == INVALID_ENGINE_INSTANCE)
            return true;
        return JointAbsDelta(joint) < threshold;
    }

    void ComputeAimAngles(CEGun const& gun, float& outYaw, float& outPitch, bool useLead,
                          Vector const& storedRel)
    {
        // Inlined three times. Uses the fixed parent connector, not the rotating gun root:
        // Local = transpose(ConnectorOrientation * m_TurretFrame) * Dir.
        Vector dir;
        if (useLead)
        {
            // Deviation: retail ignores ComputeTgtLeadPosition's result, and on false (a
            // destroyed gun) the lead is uninitialised stack. Zeroed here.
            Vector lead;
            lead.x = 0.0f;
            lead.y = 0.0f;
            lead.z = 0.0f;
            gun.ComputeTgtLeadPosition(lead);
            Vector origin = gun.GetTurretOrigin();
            dir.x = lead.x - origin.x;
            dir.y = lead.y - origin.y;
            dir.z = lead.z - origin.z;
        }
        else
        {
            dir = storedRel;
        }

        long const connector = gun.GetParentConnector(false);
        const Matrix* const ori = DALib::g_Engine->GetInstanceOrientation(
            connector);
        Matrix connectorOri(ori->e[0][0], ori->e[0][1], ori->e[0][2], ori->e[1][0], ori->e[1][1], ori->e[1][2], ori->e[2][0], ori->e[2][1], ori->e[2][2]);
        Matrix combined;
        Acquire3DMathEngine()->MulMatrix(combined, connectorOri, gun.m_TurretFrame);
        Matrix inv(combined.e[0][0], combined.e[1][0], combined.e[2][0],
                   combined.e[0][1], combined.e[1][1], combined.e[2][1],
                   combined.e[0][2], combined.e[1][2], combined.e[2][2]);
        Vector local;
        Acquire3DMathEngine()->TransformMatrix(local, inv, dir);
        // x87 FPATAN with one float rounding of each angle; the pitch keeps the zero-direction
        // NaN of y / sqrt(z*z + x*x).
        outYaw = -X87Atan2F((double)(local.x), -(double)(local.z));
        double const horiz = sqrt((double)(local.z) * local.z +
                                  (double)(local.x) * local.x);
        outPitch = X87AtanF((double)(local.y) / horiz);
    }
} // namespace

// ---------------------------------------------------------------------------
// CEGun::JointChannel (vftable .rdata:0639d200)
// ---------------------------------------------------------------------------

// Inlined in CEGun::CEGun and CEGun::LoseJoints.
CEGun::CJointChannel::CJointChannel()
    : m_Owner(nullptr)
    , m_EngineIndex(INVALID_ENGINE_INSTANCE)
    , m_Limited(1)
    , m_Desired(0.0f)
    , m_Current(0.0f)
    , m_Settled(0)
{
}

// FUN_06299080
void CEGun::CJointChannel::Bind(CEGun* newOwner, long instance)
{
    m_Owner = newOwner;
    m_EngineIndex = (int)(instance);
    // A full-rotation joint (range >= 2pi, DAT_0639c9e0) is unlimited.
    EngineJointBlock const* const rel = InstanceRelative(instance);
    if (rel != nullptr)
    {
        if (fabs((double)rel->minimum - rel->maximum) >= 6.2831854820251465)
            m_Limited = 0;
    }
    if (DALib::g_Engine->GetJointParams(m_EngineIndex, 0, &m_Current) != 0)
        return;

    // No null guards on the owner chain.
    g_Fdump(FDUMP_ERROR,
          "%s(%d) : *** ERROR: ID(0x%X) Failed to get_joint_state() for gun.  Get Scott. ARCH(%s) FILE(%s)",
          g_CEGunSource, 0x336, m_Owner->m_Owner->m_ID, m_Owner->m_Arch->m_Nickname.GetString(),
          m_Owner->m_Arch->m_DAArchetype.m_Value);
}

// FUN_06299130. Values kept on the x87 stack (Delta, the unrounded Step) are doubles here.
void CEGun::CJointChannel::Tick(float dt)
{
    double delta = (double)(m_Desired) - (double)(m_Current);
    if (m_Limited == 0)
    {
        if (delta > (double)(GUN_PI))
            delta -= (double)(GUN_TWO_PI);
        else if (delta < -(double)(GUN_PI))
            delta += (double)(GUN_TWO_PI);
    }

    float next = m_Current;
    // The step is compared unrounded but added as a float.
    float const rate =
        (m_Owner != nullptr) ? m_Owner->GunArch()->m_TurnRate : 0.0f;
    double const step = (double)(rate) * (double)(dt);
    float const stepF = (float)(step);
    // A step past the remaining delta lands exactly on Desired; NaN steps backwards.
    if (step > fabs(delta))
    {
        next = (float)((double)(next) + delta);
    }
    else if (delta > 0.0)
    {
        next = stepF + next;
    }
    else
    {
        next = next - stepF;
    }

    if (next > GUN_PI)
        next = next - GUN_TWO_PI;
    else if (next < -GUN_PI)
        next = next + GUN_TWO_PI;

    // Set, then read back into the same local; results ignored, no guards.
    DALib::g_Engine->SetJointParams(m_EngineIndex, 0, &next);
    DALib::g_Engine->GetJointParams(m_EngineIndex, 0, &next);

    // Settled when the move was below 1e-4 (DAT_0639c2b8); NaN is not settled.
    m_Settled = (fabs((double)(m_Current) - (double)(next)) < 1.0e-4) ? 1 : 0;
    m_Current = next;
}

// 0x062a66a0 (ICF-shared).
int CEGun::CJointChannel::GetID() const
{
    return m_EngineIndex;
}

CEGun::CEGun(CEqObj* ownerObj, unsigned short equipID, Archetype::CGunArchetype const* archObj,
             bool missionFlag)
    : CELauncher(EQUIP_TYPE_GUN, ownerObj, equipID, archObj, missionFlag)
    , m_LockWatcher()
    , m_LockSubID(SUBOBJ_ID_NONE)
    , m_LockElapsed(0.0f)
{
    // FUN_06296f40. m_TargetPointAge starts at FLT_MAX; +0x25a is padding, not written.
    MatrixSetIdentity(m_TurretFrame);
    m_TargetPoint.x = 0.0f;
    m_TargetPoint.y = 0.0f;
    m_TargetPoint.z = 0.0f;
    m_TargetPointAge = BitCast<float>(0x7f7fffffu);
}

CEGun::CEGun(CEGun const& other)
    : CELauncher(other)
    , m_Yaw(other.m_Yaw)
    , m_Pitch(other.m_Pitch)
    , m_TurretFrame(other.m_TurretFrame)
    , m_LockWatcher()
    , m_LockSubID(other.m_LockSubID)
    , m_TargetPoint(other.m_TargetPoint)
    , m_TargetPointAge(other.m_TargetPointAge)
    , m_LockElapsed(other.m_LockElapsed)
{
    // FUN_06296d00: the watcher starts empty and is linked into the same target's watcher
    // chain as Other's.
    CSimple* otherTarget = DecodeLockWatchable(other.m_LockWatcher.Target());
    if (otherTarget != nullptr)
        m_LockWatcher.Set(EncodeLockWatchable(otherTarget));
}

CEGun::~CEGun()
{
    // RVA 0x37070: Destroy() with CEGun's vtable still active, so its Disconnect reaches
    // CEGun::Disconnect (LoseJoints); ~CELauncher destroys again. m_LockWatcher's destructor then
    // unlinks the gun, in retail's order.
    CExternalEquip::Destroy();
}

CEGun* __cdecl CEGun::Cast(CEquip* equip)
{
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_GUN)
        return nullptr;
    return static_cast<CEGun*>(equip);
}

CEGun const* __cdecl CEGun::Cast(CEquip const* equip)
{
    // Retail folds the const overload onto the same body as the non-const one.
    return Cast(const_cast<CEquip*>(equip));
}

bool CEGun::Activate(bool on)
{
    // RVA 0x370e0: a change dirties the owning ship's gun stats.
    bool wasActive = IsActive();
    bool result = CEquip::Activate(on);
    if (wasActive != result && m_Owner != nullptr &&
        IsObjectClass(m_Owner, CObject::CLASS_SHIP))
    {
        static_cast<CShip*>(m_Owner)->SetGunStatsDirty();
    }
    return result;
}

bool CEGun::IsGuided() const
{
    // FUN_06296ce0; no null or class test.
    return MunitionArch()->m_Seeker != Archetype::CMunitionArchetype::SEEKER_NONE;
}

FireResult CEGun::Fire(Vector const& target)
{
    // FUN_062976e0
    return CELauncher::Fire(target);
}

FireResult CEGun::CanFire(Vector const& target) const
{
    // FUN_062976f0. No barrel-count or zero-length guard: a zero Delta gives a NaN dot, which
    // lands on FIRE_MUZZLE_CONE.
    FireResult result = CELauncher::CanFire(target);
    if (result != FIRE_OK)
        return result;

    // Rounded to float before the FCOS.
    float const coneAngle = g_MuzzleConeAngle * DEG_TO_RAD;
    Vector muzzle = GetBarrelPosWS(0);
    Vector delta;
    delta.x = target.x - muzzle.x;
    delta.y = target.y - muzzle.y;
    delta.z = target.z - muzzle.z;
    // Length and inverse kept on the x87 stack; each component rounded to float.
    double const len = sqrt((double)(delta.z) * delta.z + (double)(delta.y) * delta.y +
                            (double)(delta.x) * delta.x);
    double const inv = 1.0 / len;
    Vector norm;
    norm.x = (float)(delta.x * inv);
    norm.y = (float)(delta.y * inv);
    norm.z = (float)(delta.z * inv);

    Vector dir = GetBarrelDirWS(0);
    // The dot is unrounded; only cos < dot is inside the cone.
    double const dot = (double)(norm.z) * dir.z + (double)(norm.y) * dir.y +
                       (double)(norm.x) * dir.x;
    double const coneCos = X87Cos((double)(coneAngle));
    if (!(coneCos < dot))
        return FIRE_MUZZLE_CONE;

    if (m_Owner != nullptr &&
        IsObjectClass(m_Owner, CObject::CLASS_SHIP))
    {
        CShip* ship = static_cast<CShip*>(m_Owner);
        if (ship->IsCruiseActive())
            return FIRE_CRUISE;
    }
    return FIRE_OK;
}

void CEGun::ConsumeFireResources()
{
    CELauncher::ConsumeFireResources();
    m_LockElapsed = 0.0f;
}

void CEGun::ComputeLaunchInfoOneBarrel(ProjLaunchInfo& out, int barrel,
                                       Vector const& target) const
{
    // FUN_06297870. lockTarget / LockSubId keep the caller's default unless the lock block at
    // the end writes them. No null or class tests on Projectile, Owner or Arch.
    Archetype::CMunitionArchetype const* const munition = static_cast<Archetype::CMunitionArchetype const*>(m_Projectile);
    if (munition->m_Seeker == Archetype::CMunitionArchetype::SEEKER_NONE)
    {
        // Unguided: muzzle velocity plus the owner's, oriented along the total.
        Vector const ownerVel = m_Owner->GetVelocity();
        Vector dirVel;
        ComputeProjectilePosAndVelocityOneBarrel(out.pos, dirVel, barrel, target);
        out.velocity.x = dirVel.x + ownerVel.x;
        out.velocity.y = dirVel.y + ownerVel.y;
        out.velocity.z = dirVel.z + ownerVel.z;
        out.orient = LookMatrix(out.velocity);
    }
    else
    {
        CELauncher::ComputeLaunchInfoOneBarrel(out, barrel, target);
    }

    // Dispersion. Intermediates stay on the x87 stack where noted; each float cast is a store.
    float const spread = GunArch()->m_DispersionAngle;
    if (spread > 0.0f)
    {
        Vector& vel = out.velocity;
        Vector const randObject = RandomVector(1.0f);
        Vector perp;
        perp.x = (float)((double)(vel.z) * randObject.y - (double)(randObject.z) * vel.y);
        perp.y = (float)((double)(randObject.z) * vel.x - (double)(vel.z) * randObject.x);
        perp.z = (float)((double)(vel.y) * randObject.x - (double)(vel.x) * randObject.y);
        float const speed = (float)(sqrt(((double)(vel.x) * vel.x +
                                                     (double)(vel.y) * vel.y) +
                                                    (double)(vel.z) * vel.z));
        // 2^-15 is DAT_063997d0; FPTAN; no zero-length guard.
        int const randValue = rand();
        double const lean = X87Tan((double)(randValue) * (1.0 / 32768.0) * spread) * speed;
        double const scale = lean / sqrt(((double)(perp.z) * perp.z +
                                          (double)(perp.y) * perp.y) +
                                         (double)(perp.x) * perp.x);
        // x keeps its unrounded product; y and z are rounded first.
        double const leanX = perp.x * scale;
        float const leanY = (float)(perp.y * scale);
        float const leanZ = (float)(perp.z * scale);
        vel.x = (float)(leanX + vel.x);
        vel.y = leanY + vel.y;
        vel.z = leanZ + vel.z;
        // Rescale to the original speed.
        double const keep = (double)(speed) /
                            sqrt(((double)(vel.x) * vel.x + (double)(vel.y) * vel.y) +
                                 (double)(vel.z) * vel.z);
        vel.x = (float)(keep * vel.x);
        vel.y = (float)(keep * vel.y);
        vel.z = (float)(keep * vel.z);
        out.orient = LookMatrix(vel);
    }

    // A lock seeker that has finished locking (NaN does not) hands over its target.
    if (munition->m_Seeker != Archetype::CMunitionArchetype::SEEKER_LOCK)
        return;

    double const remaining = (double)(munition->m_TimeToLock) - m_LockElapsed;
    if (!(remaining <= 0.0))
        return;

    CSimple* const locked = DecodeLockWatchable(m_LockWatcher.Target());
    if (locked != nullptr)
    {
        out.lockTarget = locked;
        out.lockSubID = m_LockSubID;
    }
}

bool CEGun::SetTarget(CSimple* target, unsigned short subID)
{
    // RVA 0x381e0: re-aims the turret at once when it has joints and no fresh target point.
    CSimple* current = DecodeLockWatchable(m_LockWatcher.Target());
    if (target == current && subID == m_LockSubID)
        return false;
    m_LockElapsed = 0.0f;
    m_LockWatcher.Set(EncodeLockWatchable(target));
    m_LockSubID = subID;
    if (!((m_Yaw.m_EngineIndex != INVALID_ENGINE_INSTANCE ||
         m_Pitch.m_EngineIndex != INVALID_ENGINE_INSTANCE) &&
        DecodeLockWatchable(m_LockWatcher.Target()) != nullptr && TARGET_POINT_HOLD < m_TargetPointAge))
        return true;

    float yawRad = 0.0f;
    float pitchRad = 0.0f;
    ComputeAimAngles(*this, yawRad, pitchRad, true, m_TargetPoint);
    if (m_Yaw.m_EngineIndex != INVALID_ENGINE_INSTANCE &&
        (double)(SEE_TARGET_ANGLE) * 0.1f < fabs((double)(yawRad) - m_Yaw.m_Current))
        AnimDB::Add(&m_Yaw);
    m_Yaw.m_Desired = yawRad;
    if (m_Pitch.m_EngineIndex != INVALID_ENGINE_INSTANCE &&
        (double)(SEE_TARGET_ANGLE) * 0.1f < fabs((double)(pitchRad) - m_Pitch.m_Current))
        AnimDB::Add(&m_Pitch);
    m_Pitch.m_Desired = pitchRad;
    return true;
}

void CEGun::GetTarget(CSimple*& outTarget, unsigned short& outSubID) const
{
    // RVA 0x38440
    outTarget = DecodeLockWatchable(m_LockWatcher.Target());
    outSubID = m_LockSubID;
}

void CEGun::SetTargetPoint(Vector const& point)
{
    // RVA 0x38470: stored relative to the turret origin.
    Vector origin = GetTurretOrigin();
    m_TargetPoint.x = point.x - origin.x;
    m_TargetPoint.y = point.y - origin.y;
    m_TargetPoint.z = point.z - origin.z;
    m_TargetPointAge = 0.0f;
}

bool CEGun::Update(float dt, unsigned flags)
{
    // FUN_06297120: turret aim, then the seeker lock.
    if (!CELauncher::Update(dt, flags))
        return false;

    if (m_Yaw.m_EngineIndex != INVALID_ENGINE_INSTANCE ||
        m_Pitch.m_EngineIndex != INVALID_ENGINE_INSTANCE)
    {
        // FST stores float age, but the following comparison retains the unrounded sum.
        double const newAge = (double)(dt) + m_TargetPointAge;
        m_TargetPointAge = (float)(newAge);
        float yawRad = -0.0f;
        float pitchRad = 0.0f;
        // NaN takes the lead branch.
        if (newAge < TARGET_POINT_HOLD)
        {
            ComputeAimAngles(*this, yawRad, pitchRad, false, m_TargetPoint);
        }
        else if (DecodeLockWatchable(m_LockWatcher.Target()) != nullptr)
        {
            ComputeAimAngles(*this, yawRad, pitchRad, true, m_TargetPoint);
        }
        if (m_Yaw.m_EngineIndex != INVALID_ENGINE_INSTANCE &&
            (double)(SEE_TARGET_ANGLE) * 0.1f < fabs((double)(yawRad) - m_Yaw.m_Current))
            AnimDB::Add(&m_Yaw);
        m_Yaw.m_Desired = yawRad;
        if (m_Pitch.m_EngineIndex != INVALID_ENGINE_INSTANCE &&
            (double)(SEE_TARGET_ANGLE) * 0.1f < fabs((double)(pitchRad) - m_Pitch.m_Current))
            AnimDB::Add(&m_Pitch);
        m_Pitch.m_Desired = pitchRad;
    }

    if (DecodeLockWatchable(m_LockWatcher.Target()) == nullptr)
        return true;
    if (!(MunitionArch()->m_TimeToLock > 0.0f))
        return true;

    bool increment = false;
    if ((m_Yaw.m_EngineIndex == INVALID_ENGINE_INSTANCE &&
         m_Pitch.m_EngineIndex == INVALID_ENGINE_INSTANCE) ||
        !(TARGET_POINT_HOLD < m_TargetPointAge))
    {
        Vector lead;
        if (ComputeTgtLeadPosition(lead) && CanSeeTargetPoint(lead, SEE_TARGET_ANGLE))
            increment = true;
    }
    else
    {
        // NaN resets.
        if (!JointWithin(m_Yaw, SEE_TARGET_ANGLE))
        {
            m_LockElapsed = 0.0f;
            return true;
        }
        // FUN_06297560: an unbound pitch is within.
        if (JointWithin(m_Pitch, SEE_TARGET_ANGLE))
            increment = true;
    }

    if (increment)
        m_LockElapsed = dt + m_LockElapsed;
    else
        m_LockElapsed = 0.0f;
    return true;
}

// Helpers local to this file.
namespace
{
    // The joint walk inlined in CEGun::Connect and CEGun::LocateJoints. The root's relative block is
    // dereferenced with no null test; a revolute root is the yaw joint, and the last revolute child
    // is the pitch joint.
    void BindTurretJoints(CEGun& gun, long root)
    {
        const InstanceIndex rootInst = root;
        if (InstanceRelative(root)->type == JOINT_TYPE_REV)
            gun.m_Yaw.Bind(&gun, root);

        long child = DALib::g_Engine->GetRelatedInstance(rootInst, 1, INVALID_INSTANCE_INDEX);
        while (child != INVALID_ENGINE_INSTANCE)
        {
            EngineJointBlock const* const childRel = InstanceRelative(child);
            if (childRel != nullptr && childRel->type == JOINT_TYPE_REV)
                gun.m_Pitch.Bind(&gun, child);
            child = DALib::g_Engine->GetRelatedInstance(rootInst, 1, child);
        }
    }
} // namespace

bool CEGun::Connect(char const* hpName)
{
    // FUN_062975b0
    if (!CELauncher::Connect(hpName))
        return false;
    BindTurretJoints(*this, GetRootIndex());
    ComputeTurretFrame();
    return true;
}

void CEGun::Disconnect()
{
    // RVA 0x37670
    LoseJoints();
    CELauncher::Disconnect();
}

void CEGun::ComputeTurretFrame()
{
    // FUN_06297c70.
    // m_TurretFrame = Transpose(ConnOri) * [PitchAxisWS | YawAxisWS | PitchAxisWS x YawAxisWS],
    // i.e. the turret basis relative to the connector, not a world matrix. The two fallbacks
    // read different sources: unbound yaw uses the root's relative rest orientation, unbound
    // pitch the root's raw instance orientation. No null tests anywhere.
    long const root = GetRootIndex();
    long const conn = GetParentConnector(false);
    Matrix const connOri = *DALib::g_Engine->GetInstanceOrientation(conn);

    // Bound yaw: the root's relative axis; unbound: (0,1,0) through the rest orientation. Either
    // way it then goes through ConnOri.
    Vector localYaw;
    if (m_Yaw.m_EngineIndex != INVALID_ENGINE_INSTANCE)
    {
        localYaw = InstanceRelative(root)->axis;
    }
    else
    {
        EngineJointBlock const* const rel = InstanceRelative(root);
        Vector up;
        up.x = 0.0f;
        up.y = 1.0f;
        up.z = 0.0f;
        Acquire3DMathEngine()->TransformMatrix(localYaw, rel->orient, up);
    }
    Vector yawAxisWS;
    Acquire3DMathEngine()->TransformMatrix(yawAxisWS, connOri, localYaw);

    // Bound pitch: its relative axis through its engine parent's orientation; unbound: (1,0,0)
    // through the root's orientation.
    Vector pitchAxisWS;
    if (m_Pitch.m_EngineIndex != INVALID_ENGINE_INSTANCE)
    {
        const InstanceIndex parent = DALib::g_Engine->GetInstanceParent((long)m_Pitch.m_EngineIndex);
        Matrix const parentOri = *DALib::g_Engine->GetInstanceOrientation(parent);
        EngineJointBlock const* const rel = InstanceRelative(m_Pitch.m_EngineIndex);
        Acquire3DMathEngine()->TransformMatrix(pitchAxisWS, parentOri, rel->axis);
    }
    else
    {
        Matrix const rootOri = *DALib::g_Engine->GetInstanceOrientation(root);
        Vector right;
        right.x = 1.0f;
        right.y = 0.0f;
        right.z = 0.0f;
        Acquire3DMathEngine()->TransformMatrix(pitchAxisWS, rootOri, right);
    }

    // Each component rounded once to float.
    Vector crossAxisWS;
    crossAxisWS.x = (float)((double)(yawAxisWS.z) * pitchAxisWS.y -
                                       (double)(pitchAxisWS.z) * yawAxisWS.y);
    crossAxisWS.y = (float)((double)(pitchAxisWS.z) * yawAxisWS.x -
                                       (double)(yawAxisWS.z) * pitchAxisWS.x);
    crossAxisWS.z = (float)((double)(yawAxisWS.y) * pitchAxisWS.x -
                                       (double)(pitchAxisWS.y) * yawAxisWS.x);

    // FUN_06284f70 (the 9-float Matrix ctor) fed ConnOri transposed.
    Matrix const connOriT(connOri.e[0][0], connOri.e[1][0], connOri.e[2][0],
                          connOri.e[0][1], connOri.e[1][1], connOri.e[2][1],
                          connOri.e[0][2], connOri.e[1][2], connOri.e[2][2]);
    Matrix const basis(pitchAxisWS.x, yawAxisWS.x, crossAxisWS.x,
                       pitchAxisWS.y, yawAxisWS.y, crossAxisWS.y,
                       pitchAxisWS.z, yawAxisWS.z, crossAxisWS.z);
    Matrix frame;
    Acquire3DMathEngine()->MulMatrix(frame, connOriT, basis);
    m_TurretFrame = frame;
}

void CEGun::DecomposeJointMotion(Vector const& dir, float& outYaw, float& outPitch) const
{
    // FUN_06297fc0: Dir in the transposed (ConnOri * m_TurretFrame) frame, then yaw = atan2(x, -z)
    // and pitch = atan(y / hypot(x, z)) through x87 FPATAN (math engine DAT_063fc184). No null
    // tests.
    long conn = GetParentConnector(false);
    const Matrix* ori = DALib::g_Engine->GetInstanceOrientation(conn);
    Matrix connOri(ori->e[0][0], ori->e[0][1], ori->e[0][2], ori->e[1][0], ori->e[1][1], ori->e[1][2], ori->e[2][0], ori->e[2][1], ori->e[2][2]);

    CI3DMathEngine* math = Acquire3DMathEngine();
    Matrix combined;
    math->MulMatrix(combined, connOri, m_TurretFrame);
    Matrix inv(combined.e[0][0], combined.e[1][0], combined.e[2][0],
               combined.e[0][1], combined.e[1][1], combined.e[2][1],
               combined.e[0][2], combined.e[1][2], combined.e[2][2]);

    math = Acquire3DMathEngine();
    Vector local;
    math->TransformMatrix(local, inv, dir);

    outYaw = X87Atan2F((double)(local.x), -(double)(local.z));
    double horiz = sqrt((double)(local.z) * local.z + (double)(local.x) * local.x);
    outPitch = X87AtanF((double)(local.y) / horiz);
}

void CEGun::LocateJoints()
{
    // FUN_062980d0: Connect's joint walk without the CELauncher::Connect gate. Referenced only
    // by its export.
    BindTurretJoints(*this, GetRootIndex());
    ComputeTurretFrame();
}

Vector CEGun::GetTurretOrigin() const
{
    // FUN_06297b20. No null tests.
    if (m_Pitch.m_EngineIndex != INVALID_ENGINE_INSTANCE)
    {
        // The pitch joint's world position minus its oriented relative child position.
        const InstanceIndex pitchInst = (long)m_Pitch.m_EngineIndex;
        Matrix const pitchOri = *DALib::g_Engine->GetInstanceOrientation(pitchInst);
        Vector const pitchPos = *DALib::g_Engine->GetInstancePosition(pitchInst);
        EngineJointBlock const* const rel = InstanceRelative(m_Pitch.m_EngineIndex);
        Vector offset;
        Acquire3DMathEngine()->TransformMatrix(offset, pitchOri, rel->childPos);
        Vector origin;
        origin.x = pitchPos.x - offset.x;
        origin.y = pitchPos.y - offset.y;
        origin.z = pitchPos.z - offset.z;
        return origin;
    }
    if (m_Yaw.m_EngineIndex != INVALID_ENGINE_INSTANCE)
        return *DALib::g_Engine->GetInstancePosition((long)m_Yaw.m_EngineIndex);
    return *DALib::g_Engine->GetInstancePosition(GetRootIndex());
}

bool CEGun::IsJointInMotion() const
{
    // FUN_06297b00. Despite the export's name, this is true when both joints have settled.
    return m_Yaw.m_Settled != 0 && m_Pitch.m_Settled != 0;
}

bool CEGun::IsMovable() const
{
    // RVA 0x37c50
    return !(m_Yaw.m_EngineIndex == INVALID_ENGINE_INSTANCE && m_Pitch.m_EngineIndex == INVALID_ENGINE_INSTANCE);
}

float CEGun::GetMunitionRange() const
{
    // FUN_06298e70. No null or class tests.
    if (IsDestroyed())
        return 0.0f;
    Archetype::CMunitionArchetype const* const proj = static_cast<Archetype::CMunitionArchetype const*>(m_Projectile);
    if (proj->m_Seeker == Archetype::CMunitionArchetype::SEEKER_LOCK && proj->m_SeekerRange > 0.0f && proj->m_SeekerFovCos < 1.0f)
        return proj->m_SeekerRange;
    return GunArch()->GetMunitionRange();
}

float CEGun::GetSecondsTillLock() const
{
    // FUN_06298ee0: clamped at 0 (NaN passes through). No null or class tests.
    Archetype::CMunitionArchetype const* const proj = static_cast<Archetype::CMunitionArchetype const*>(m_Projectile);
    if (proj->m_Seeker != Archetype::CMunitionArchetype::SEEKER_LOCK)
        return 0.0f;
    double const remaining = (double)(proj->m_TimeToLock) - m_LockElapsed;
    if (0.0 > remaining)
        return 0.0f;
    return (float)(remaining);
}

bool CEGun::CanSeeTargetPoint(Vector const& point, float angle) const
{
    // FUN_062984d0. No zero-length guard: a zero Delta gives a NaN dot, which is false.
    // x and y stay unrounded; z is rounded but its unrounded value feeds one factor of z*z.
    Vector muzzle = GetBarrelPosWS(0);
    double const dx = (double)(point.x) - muzzle.x;
    double const dy = (double)(point.y) - muzzle.y;
    double const dzRetained = (double)(point.z) - muzzle.z;
    float const dz = (float)(dzRetained);
    double const len = sqrt((dzRetained * dz + dx * dx) + dy * dy);
    float const inv = (float)(1.0 / len);
    float const nx = (float)(dx * inv);
    float const ny = (float)(dy * inv);
    float const nz = (float)((double)(dz) * inv);
    // Only cos < dot is inside.
    Vector dir = GetBarrelDirWS(0);
    double const dot = (double)(dir.z) * nz + (double)(dir.y) * ny +
                       (double)(nx) * dir.x;
    double const coneCos = X87Cos((double)(angle));
    return coneCos < dot;
}

bool CEGun::CanSeeTargetObject(float angle) const
{
    // FUN_06298590
    if (DecodeLockWatchable(m_LockWatcher.Target()) == nullptr)
        return false;

    // A turret without a fresh target point answers from its joints alone (pi is DAT_0639d208).
    if ((m_Pitch.m_EngineIndex != INVALID_ENGINE_INSTANCE || m_Yaw.m_EngineIndex != INVALID_ENGINE_INSTANCE) &&
        TARGET_POINT_HOLD < m_TargetPointAge)
    {
        if (!JointWithin(m_Yaw, angle))
            return false;
        if (!JointWithin(m_Pitch, angle))
            return false;
        return true;
    }

    // CanSeeTargetPoint is inlined here in retail.
    Vector lead;
    if (!ComputeTgtLeadPosition(lead))
        return false;
    return CanSeeTargetPoint(lead, angle);
}

// Helpers local to this file.
namespace
{
    // One joint's leg of CEGun::CanPointAt (inlined twice). The window [-Angle, Angle] is widened
    // by a bound joint's limits (no null test), the low end rounded to float, then normalised by
    // steps of 2pi (DAT_0639c9e8) so Lo <= 0 <= Hi. NaN fails.
    bool JointWindowContains(int engineIndex, float angle, float negAngle, float value)
    {
        float lo = negAngle;
        double hi = (double)(angle);
        if (engineIndex != INVALID_ENGINE_INSTANCE)
        {
            EngineJointBlock const* const rel = InstanceRelative(engineIndex);
            lo = (float)((double)negAngle + rel->minimum);
            hi = (double)angle + rel->maximum;
        }
        double const twoPi = (double)(GUN_TWO_PI);
        double loX = (double)(lo);
        while (loX > 0.0)
            loX -= twoPi;
        while (hi < 0.0)
            hi += twoPi;
        if (!(loX <= (double)(value)))
            return false;
        if (!((double)(value) <= hi))
            return false;
        return true;
    }
} // namespace

bool CEGun::CanPointAt(Vector const& point, float angle) const
{
    // FUN_06298860
    if (IsDestroyed())
        return false;

    Vector origin = GetTurretOrigin();
    Vector dir;
    dir.x = point.x - origin.x;
    dir.y = point.y - origin.y;
    dir.z = point.z - origin.z;
    // DecomposeJointMotion is inlined here in retail.
    float yawRad = 0.0f;
    float pitchRad = 0.0f;
    DecomposeJointMotion(dir, yawRad, pitchRad);

    // Yaw is tested negated, pitch as is.
    float const negAngle = -angle;
    if (!JointWindowContains(m_Yaw.m_EngineIndex, angle, negAngle, -yawRad))
        return false;
    if (!JointWindowContains(m_Pitch.m_EngineIndex, angle, negAngle, pitchRad))
        return false;
    return true;
}

bool CEGun::GetTargetObjectPos(Vector& out) const
{
    // FUN_06298750. Out is untouched on false.
    CSimple* target = DecodeLockWatchable(m_LockWatcher.Target());
    if (target == nullptr)
        return false;
    if (m_LockSubID != SUBOBJ_ID_NONE &&
        IsObjectClass(target, CObject::CLASS_EQ_OBJ))
    {
        CEqObj const* eqTarget = static_cast<CEqObj const*>(target);
        if (eqTarget->GetSubObjCenterOfMass(m_LockSubID, out))
            return true;
    }
    out = target->GetCenterOfMass();
    return true;
}

bool CEGun::ComputeTimeToTgt(Vector const& relPos, Vector const& relVel, float speed,
                             float& outTime)
{
    // FUN_06298f40. Only the quadratic coefficient and the roots are rounded to float; the rest
    // stays on the x87 stack.
    double const dot = (double)(relPos.y) * relVel.y +
                       (double)(relPos.z) * relVel.z +
                       (double)(relPos.x) * relVel.x;
    float const vel2 = (float)((double)(relVel.x) * relVel.x +
                                         (double)(relVel.y) * relVel.y +
                                         (double)(relVel.z) * relVel.z -
                                         (double)(speed) * speed);
    double const pos2 = (double)(relPos.x) * relPos.x +
                        (double)(relPos.y) * relPos.y +
                        (double)(relPos.z) * relPos.z;
    double const disc = dot * dot - pos2 * vel2;
    if (!(disc >= 0.0))
        return false;
    double const root = sqrt(disc);
    double const inv = 1.0 / vel2; // retail has no zero-denominator guard
    float const t1 = (float)((root - dot) * inv);
    float const t2 = (float)((-dot - root) * inv);
    bool const firstPositive = t1 > 0.0f;
    bool const secondPositive = t2 > 0.0f;
    if (!firstPositive && !secondPositive)
        return false;
    // Both positive: the smaller, T2 on a tie or NaN.
    outTime = firstPositive && (!secondPositive || t1 < t2) ? t1 : t2;
    return true;
}

bool CEGun::ComputeTgtLeadPosition(Vector& out) const
{
    // FUN_06298b10. Out is written only on the true paths.
    CSimple* target = DecodeLockWatchable(m_LockWatcher.Target());
    if (target == nullptr)
        return false;
    if (IsDestroyed())
        return false;

    Vector tgtPos;
    Vector tgtVel;
    if (m_LockSubID != SUBOBJ_ID_NONE &&
        IsObjectClass(target, CObject::CLASS_EQ_OBJ))
    {
        CEqObj const* eqTarget = static_cast<CEqObj const*>(target);
        if (!eqTarget->GetSubObjCenterOfMass(m_LockSubID, tgtPos))
            tgtPos = target->GetCenterOfMass();
        if (!eqTarget->GetSubObjVelocity(m_LockSubID, tgtVel))
            tgtVel = target->GetVelocity();
    }
    else
    {
        tgtPos = target->GetCenterOfMass();
        tgtVel = target->GetVelocity();
    }

    // The shooter is barrel 0's object (looked up unconditionally), else the owner.
    CObject* shooter = (CObject*)(DALib::g_Engine->GetInstanceUserData(
        (long)(m_Barrels[0].engineIndex)));
    if (shooter == nullptr)
        shooter = m_Owner;
    Vector relPos;
    relPos.x = tgtPos.x - shooter->m_WorldPosition.x;
    relPos.y = tgtPos.y - shooter->m_WorldPosition.y;
    relPos.z = tgtPos.z - shooter->m_WorldPosition.z;
    Vector shootVel = shooter->GetVelocity();
    Vector relVel;
    relVel.x = tgtVel.x - shootVel.x;
    relVel.y = tgtVel.y - shootVel.y;
    relVel.z = tgtVel.z - shootVel.z;

    // A guided munition leads as if instantaneous. No class or null test.
    float speed = GunArch()->m_MuzzleVelocity;
    if (MunitionArch()->m_Seeker != Archetype::CMunitionArchetype::SEEKER_NONE)
        speed = SEEKER_LEAD_SPEED;

    float time = 0.0f;
    if (!ComputeTimeToTgt(relPos, relVel, speed, time))
    {
        out = tgtPos;
        return true;
    }
    // Retail leads with the relative velocity (target minus shooter); product unrounded.
    out.x = (float)((double)(relVel.x) * time + tgtPos.x);
    out.y = (float)((double)(relVel.y) * time + tgtPos.y);
    out.z = (float)((double)(relVel.z) * time + tgtPos.z);
    return true;
}

// Exported constant (ordinal 2046, .rdata 0x0639cedc).
float const CEGun::TARGET_POINT_VALID_TIME = 2.0f;

Archetype::CGunArchetype const* CEGun::GunArch() const
{
    return static_cast<Archetype::CGunArchetype const*>(m_Arch);
}

Archetype::CMunitionArchetype const* CEGun::MunitionArch() const
{
    // RVA 0x369c0 (ICF-shared).
    return static_cast<Archetype::CMunitionArchetype const*>(m_Projectile);
}

void CEGun::LoseJoints()
{
    // FUN_06298170: JointChannel's ctor body inlined per joint (the vftable is left alone).
    if (m_Yaw.m_EngineIndex != INVALID_ENGINE_INSTANCE)
        AnimDB::Rem(&m_Yaw);
    m_Yaw.m_Owner = nullptr;
    m_Yaw.m_EngineIndex = INVALID_ENGINE_INSTANCE;
    m_Yaw.m_Limited = 1;
    m_Yaw.m_Desired = 0.0f;
    m_Yaw.m_Current = 0.0f;
    m_Yaw.m_Settled = 0;
    if (m_Pitch.m_EngineIndex != INVALID_ENGINE_INSTANCE)
        AnimDB::Rem(&m_Pitch);
    m_Pitch.m_Owner = nullptr;
    m_Pitch.m_EngineIndex = INVALID_ENGINE_INSTANCE;
    m_Pitch.m_Desired = 0.0f;
    m_Pitch.m_Current = 0.0f;
    m_Pitch.m_Settled = 0;
    m_Pitch.m_Limited = 1;
}
