// MoveIdea: flies the ship to a position, along a direction or toward a watched object, setting
// the throttle for the approach and for the stop at the end.
//
// The class is declared in common_idea.h; most Behaviors embed one. This file has the
// constructor, the setters and Update.
//
// Retail: Common.dll, class MoveIdea.

#include "AI/Ideas/common_idea.h"
#include "Port/BitCast.h"
#include "AI/Ideas/common_idea_internal.h"
#include "Common/AISteer.h"   // BearingAngleToPoint, GetIfacePositionOrZero
#include "AI/common_behavior.h"
#include "Common/Equip.h"    // ThrustEquipType (IObjInspect::get_speed's 2nd argument)
#include "Common/Csys.h"      // Matrix / Transform
#include "Common/IObjInspectImpl.h"     // IObjInspect / IObjRW / IBehaviorManager / ObjRwFromWatchable
#include "Common/PathfindManager.h"  // PathfindManager (IBehaviorManager::Pathfind)
#include "Common/SystemManager.h" // SystemManager / ThrustManager (BaseIdea::Handle)
#include "X86Math/X86Math.h"          // CI3DMathEngine::TransformMatrix

#include <cmath>
#include <cstring>
#include "AI/AISteerInternal.h"  // the free AI geometry functions

using namespace CmnIdea;

namespace
{
    // Retail's normalize-in-place tail, shared by FUN_062d5890 and FUN_062d58f0:
    // reciprocal of the length (1.0f is DAT_0639a1d0) kept in double, each component
    // rounded once. No zero-length guard in retail, and none added here.
    void NormalizeInPlace(Vector& v)
    {
        double const len = std::sqrt(((double)v.x * v.x + (double)v.y * v.y) +
                                     (double)v.z * v.z);
        double const invLen = 1.0 / len;
        v.x = (float)(invLen * v.x);
        v.y = (float)(invLen * v.y);
        v.z = (float)(invLen * v.z);
    }

    // MoveIdea::Update's inline speed of a get_velocity() result: sum order x, z, y,
    // unrounded.
    double VelocityMagnitude(Vector const& v)
    {
        return std::sqrt(((double)v.x * v.x + (double)v.z * v.z)
                         + (double)v.y * v.y);
    }
}

// ----------------------------------------------------------------------------
// MoveIdea
// ----------------------------------------------------------------------------

// FUN_062d4e60 (no Ghidra decompile). Field citations are in common_idea.h.
CMoveIdea::CMoveIdea()
    : CBaseIdea()
    , m_Watcher()
    , m_Position{}
    , m_Direction{}
    , m_Mode(0)
    , m_MaxThrustBearing(3.14159274f)      // 0x40490fdb
    , m_ArrivalRange(200.0f)
    , m_Throttle(1.0f)
    , m_StopStyle(MOVE_STOP_THROTTLE_CUT)
    , m_TargetKind48(MOVE_TARGET_NONE)
    , m_Offset4c{}
    , m_Field58(0)
    , m_KillEngineOffBearing(1)
    , m_MaxSpeed5c(0.0f)
    , m_MaxAngularSpeedXY60(0.0f)
    , m_EmbeddedStop()
{
}

// Own vtable slot 0 override -- LAB_062d4f20 (RET 0xc, no Ghidra decompile).
bool CMoveIdea::SetContext(IObjRW* inObject, SystemManager* inHandle, IBehaviorManager* inContext)
{
    if (inObject == nullptr || inHandle == nullptr)
    {
        return false;
    }

    m_Handle = inHandle;
    m_Object = inObject;
    m_Context = inContext;
    m_Attached = 1;

    // Slot 0xf0, get_angular_speed_XY(Speed = 0, m_MaxSpeed = 1.0f): the opposite push
    // order from the slot-0xd8 call below.
    IObjInspect const* const inspect = inObject;
    m_MaxAngularSpeedXY60 = inspect->GetAngularSpeedXY(0.0f, 1.0f);

    // Slot 0xd8, get_speed(1.0f, THRUST_EQUIP_ENGINE).
    m_MaxSpeed5c = inspect->GetSpeed(1.0f, THRUST_EQUIP_ENGINE);

    // Retail reloads the three pointers from this object's fields, not the args.
    m_EmbeddedStop.SetContext(m_Object, m_Handle, m_Context);

    return true;
}

// Own vtable slot 1 override -- LAB_062d4fa0 (RET 4, no Ghidra decompile).
// Returns 3 (no Object), 1 (arrived, after Commit()), 2 (the cruise gate refused)
// or 0. Retail pins EBP to the literal 2 at .text:062d51dc and uses it both as an
// immediate argument and as that return value.
int CMoveIdea::Update(float deltaTime)
{
    if (m_Object == nullptr)
    {
        return 3;
    }

    // Retail's result slot only ever holds 0 (the store at 062d5676 is dead).
    int const result = 0;

    float bestDistSq = BitCast<float>(0x7effffffu);

    // AITarget::RefreshPos, inlined by retail. Neither Handle nor the +0x84 owner
    // interface is tested.
    AITarget* const nav = &m_Handle->m_SelfTarget;
    nav->RefreshPos();

    // Rotate m_Offset4c out of the owner's frame with the 3DMathEngine singleton
    // (DAT_063fc974, never tested; slot 0x2c TransformMatrix), then add the cached
    // nav centre.
    Transform const& xform = m_Handle->m_SelfTarget.m_Iface->GetTransform();
    Vector rotated;
    Acquire3DMathEngine()->TransformMatrix(rotated, xform.rotation, m_Offset4c);

    Vector const& navCentre = nav->m_CachedPos;
    Vector lead;
    lead.x = rotated.x + navCentre.x;
    lead.y = rotated.y + navCentre.y;
    lead.z = rotated.z + navCentre.z;

    // Only target kinds 1 and 2 produce a distance; kinds 0 and 3 leave the
    // 0x7effffff sentinel. Retail spells the watcher downcast out twice; hoisted.
    CWatchable const* const rawBlock = m_Watcher.Target();
    IObjRW const* const watchedOuter = ObjRwFromWatchable(rawBlock);

    if (m_TargetKind48 == MOVE_TARGET_OBJECT)
    {
        // FUN_062e4bb0; the unrounded clearance squared, rounded once.
        double const clearance = NavInterceptClearanceOfIface(nav, watchedOuter);
        bestDistSq = (float)(clearance * clearance);
    }
    else if (m_TargetKind48 == MOVE_TARGET_POINT)
    {
        // (dz*dz + dy*dy) + dx*dx in double; rounded once.
        double const dx = (double)lead.x - m_Position.x;
        double const dy = (double)lead.y - m_Position.y;
        double const dz = (double)lead.z - m_Position.z;
        bestDistSq = (float)((dz * dz + dy * dy) + dx * dx);
    }

    // Commit only on strictly-less (unordered continues); Range*Range is unrounded.
    float const range = m_ArrivalRange;
    if (bestDistSq < (double)range * range)
    {
        Commit();
        return 1;
    }

    // The steering body. Context->Pathfind is never tested. Retail addresses the avoidance
    // record (PathfindManager +0x214..+0x243) through a pointer to its start.
    unsigned char* const slotBlock = reinterpret_cast<unsigned char*>(&m_Context->m_Pathfind->m_AvoidRecordKind);

    bool const slotOverride = ((*reinterpret_cast<unsigned int const*>(slotBlock) >> 1) & 1) != 0;

    Vector goal{ 0.0f, 0.0f, 0.0f };
    if (slotOverride)
    {
        goal = *reinterpret_cast<Vector const*>(slotBlock + 0x18);
    }
    else if (m_TargetKind48 == MOVE_TARGET_OBJECT)
    {
        GetIfacePositionOrZero(&goal, watchedOuter);
    }
    else if (m_TargetKind48 == MOVE_TARGET_POINT)
    {
        goal = m_Position;
    }
    else if (m_TargetKind48 == MOVE_TARGET_DIRECTION)
    {
        // A point 10 km (DAT_0639f7a4 == 10000.0f) down the requested direction.
        // z's product is rounded to float first; x's and y's stay unrounded until
        // the Lead add.
        double const farValue = 10000.0;
        float const farZ = (float)((double)m_Direction.z * farValue);
        goal.x = (float)((double)m_Direction.x * farValue + lead.x);
        goal.y = (float)((double)m_Direction.y * farValue + lead.y);
        goal.z = (float)((double)farZ + lead.z);
    }

    // Leaving cruise: threshold 3.0f (DAT_063a0408) * 300.0 (DAT_063a0470), squared,
    // against BestDistSq.
    if (m_Mode == MOVE_MODE_CRUISE && m_StopStyle != MOVE_STOP_FLY_THROUGH)
    {
        double const threshold = 3.0 * 300.0;
        if (threshold * threshold > (double)bestDistSq)
        {
            m_Mode = MOVE_MODE_ENGINE;
        }
    }

    // m_StopStyle selects the stopping-speed query; m_StopStyle >= 2 leaves 0.0f
    // (DAT_06399408).
    float speed = 0.0f;
    if (m_StopStyle == MOVE_STOP_THROTTLE_CUT || m_StopStyle == MOVE_STOP_IDEA)
    {
        Vector const velocity = m_Handle->m_SelfTarget.m_Iface->GetVelocity();
        float const magnitude = (float)VelocityMagnitude(velocity);

        if (m_StopStyle == MOVE_STOP_THROTTLE_CUT)
        {
            speed = Behavior_GetCoastDistance(m_Object, magnitude);   // FUN_062e5ab0
        }
        else
        {
            // FUN_062e58f0(Object, -1.0f, Magnitude, 0.0f, Type).
            ThrustEquipType const type = (m_Mode == MOVE_MODE_TRADELANE) ? THRUST_EQUIP_TRADELANE : THRUST_EQUIP_ENGINE;
            speed = Behavior_GetDistanceTravelled(m_Object, -1.0f, magnitude, 0.0f, type);
        }
    }

    // DAT_063a0468 == 0.8f; the product is never stored.
    double const scaledSpeed = (double)speed * 0.8f;

    // Read after the possible `Mode = 0` above; the slot override can force 0.
    int modeEff = m_Mode;
    if (slotOverride)
    {
        if (*reinterpret_cast<int const*>(slotBlock + 0x2c) == 1)
        {
            modeEff = 0;
        }
        else if (*reinterpret_cast<float const*>(slotBlock + 0x28) < 1.0f)
        {
            modeEff = 0;
        }
    }

    // Gate and its square unrounded; unordered counts as not-close.
    double const gate = scaledSpeed + m_ArrivalRange;
    bool const close = ((double)bestDistSq < gate * gate);

    // Each ModeEff arm makes its own get_velocity() call, as retail does. Every
    // Thrust receiver is `[this+8] + 0x18`, recomputed per call and never tested.
    if (modeEff == 2)
    {
        if (close)
        {
            Vector const velocity = m_Handle->m_SelfTarget.m_Iface->GetVelocity();
            // Against the double 0.1 (DAT_063a0460); unordered skips.
            if (VelocityMagnitude(velocity) > 0.1)
            {
                m_Handle->m_Thrust.EngageCruise(false);

                if (m_StopStyle == MOVE_STOP_THROTTLE_CUT)
                {
                    m_Handle->m_Thrust.SetThrottle(0.0f, THROTTLE_MODE_CRUISE);
                }
                else if (m_StopStyle == MOVE_STOP_IDEA)
                {
                    m_EmbeddedStop.Update(deltaTime);
                }
                return result;
            }
        }

        // Unordered counts as outside the bearing.
        double const bearing = BearingAngleToPoint(m_Object, goal);
        if (bearing < m_MaxThrustBearing)
        {
            m_Handle->m_Thrust.SetThrottle(m_Throttle, THROTTLE_MODE_CRUISE);
        }
        else
        {
            m_Handle->m_Thrust.EngageCruise(false);
        }
        return result;
    }

    if (modeEff == 1)
    {
        if (close)
        {
            Vector const velocity = m_Handle->m_SelfTarget.m_Iface->GetVelocity();
            if (VelocityMagnitude(velocity) > 0.1)                   // double 0.1
            {
                Vector const zeroVector{ 0.0f, 0.0f, 0.0f };
                m_Handle->m_Thrust.SetNudgeDirection(zeroVector);
                return result;
            }
        }

        // Nudge along (Goal - Lead), normalized and scaled; each step rounds.
        Vector const diff{ goal.x - lead.x, goal.y - lead.y, goal.z - lead.z };
        Vector dir;
        VecNormalize3(&diff, &dir);
        Vector const scaledDir{ dir.x * m_Throttle,
                                dir.y * m_Throttle,
                                dir.z * m_Throttle };
        m_Handle->m_Thrust.SetNudgeDirection(scaledDir);
        return result;
    }

    if (modeEff != 0)
    {
        return result;
    }

    if (close)
    {
        Vector const velocity = m_Handle->m_SelfTarget.m_Iface->GetVelocity();
        // This arm compares against the float 0.1f (DAT_0639d20c), not the double
        // the other two arms use.
        if (VelocityMagnitude(velocity) > (double)0.1f)
        {
            if (m_StopStyle == MOVE_STOP_THROTTLE_CUT)
            {
                m_Handle->m_Thrust.SetThrottle(0.0f, THROTTLE_MODE_ENGINE);
                m_Handle->m_Thrust.SetEngineActive(true);
            }
            else if (m_StopStyle == MOVE_STOP_IDEA)
            {
                m_EmbeddedStop.Update(deltaTime);
            }
            return result;
        }
    }

    // Only strictly-less proceeds to the speed path; unordered counts as off-bearing.
    double const bearing = BearingAngleToPoint(m_Object, goal);
    if (!(bearing < m_MaxThrustBearing))
    {
        m_Handle->m_Thrust.SetThrottle(0.0f, THROTTLE_MODE_ENGINE);
        m_Handle->m_Thrust.SetEngineActive(m_KillEngineOffBearing == 0);
        return result;
    }

    // The smaller of Throttle and one candidate, chosen by the slot block's whole
    // first dword (not the bit-1 test above).
    float speed2 = m_Throttle;
    if (*reinterpret_cast<int const*>(slotBlock) != 0)
    {
        float const slotValue = *reinterpret_cast<float const*>(slotBlock + 0x28);
        if (slotValue < speed2)
        {
            speed2 = slotValue;
        }
    }
    else
    {
        // FUN_062e5c00; the unrounded result is compared before it is stored.
        double const cost = EstimateTurnCircleApproachCost(
            m_Object, goal,
            m_MaxAngularSpeedXY60, m_MaxSpeed5c);
        if (cost < (double)speed2)
        {
            speed2 = (float)cost;
        }
    }

    // The one call whose result retail tests: false (the gate refused) returns 2.
    if (m_Handle->m_Thrust.SetThrottle(speed2, THROTTLE_MODE_ENGINE))
    {
        return result;
    }
    return 2;
}

// Own vtable slot 4 override -- LAB_062d56b0. No null test on Handle or Context.
void CMoveIdea::Commit()
{
    Vector const zeroVector{ 0.0f, 0.0f, 0.0f };
    m_Handle->m_Thrust.SetNudgeDirection(zeroVector);

    // Signed range test on m_StopStyle.
    if (m_Mode != MOVE_MODE_TRADELANE && m_StopStyle >= MOVE_STOP_THROTTLE_CUT && m_StopStyle <= MOVE_STOP_IDEA)
    {
        m_Handle->m_Thrust.SetThrottle(0.0f, THROTTLE_MODE_ENGINE);
        m_Handle->m_Thrust.SetThrottle(0.0f, THROTTLE_MODE_CRUISE);
    }

    // Unconditional: zero Pathfind's +0x64 dword and +0x200..+0x208 Vector,
    // re-reading Context->+0xc each time.
    m_Context->m_Pathfind->m_AvoidExcludeID = 0;
    Vector* const dest = &m_Context->m_Pathfind->m_CachedTargetPosition;
    dest->x = 0.0f;
    dest->y = 0.0f;
    dest->z = 0.0f;
}

// ---------------------------------------------------------------------------
// MoveIdea's non-virtual setter family. Most share their address with a
// byte-identical method of an unrelated class -- see common_idea.h's "/OPT:ICF
// trap" section for the fold table and the evidence that these are MoveIdea's.
// ---------------------------------------------------------------------------

// FUN_062d5840, RET 4.
void CMoveIdea::SetPosition(Vector const& pos)
{
    m_TargetKind48 = MOVE_TARGET_POINT;
    m_Position = pos;

    // Mirror into Pathfind+0x200, re-read from Position (not Pos).
    PathfindManager* const pathfind = m_Context->m_Pathfind;
    Vector* const dest = &pathfind->m_CachedTargetPosition;
    dest->x = m_Position.x;
    dest->y = m_Position.y;
    dest->z = m_Position.z;
}

// FUN_062d5890, RET 4.
void CMoveIdea::SetDirection(Vector const& dir)
{
    m_TargetKind48 = MOVE_TARGET_DIRECTION;
    m_Direction = dir;
    NormalizeInPlace(m_Direction);
}

// FUN_062d58f0, RET 4. Direction = -(Src's +0x08/+0x14/+0x20), i.e. minus column 2
// of a 3x3 basis.
void CMoveIdea::SetDirectionFrom(Matrix const* src)
{

    m_TargetKind48 = MOVE_TARGET_DIRECTION;

    // All three loads happen before any store (matters only if Src aliased
    // Direction).
    float const srcX = src->e[0][2];
    float const srcY = src->e[1][2];
    float const srcZ = src->e[2][2];
    m_Direction.x = -srcX;
    m_Direction.y = -srcY;
    m_Direction.z = -srcZ;

    NormalizeInPlace(m_Direction);
}

// FUN_062d5760, RET 4 (Ghidra's decompile is corrupt; ported from the listing).
void CMoveIdea::SetWatchObject(void const* object2)
{
    // Retail captures the PathfindManager pointer before the null test.
    PathfindManager* const pathfind = m_Context->m_Pathfind;

    if (object2 == nullptr)
    {
        m_TargetKind48 = MOVE_TARGET_NONE;
        m_Watcher.Set(nullptr);
        m_Context->m_Pathfind->m_AvoidExcludeID = 0;
        Vector* const dest = &pathfind->m_CachedTargetPosition;
        dest->x = 0.0f;
        dest->y = 0.0f;
        dest->z = 0.0f;
        return;
    }

    // IObjRW -> Watchable adjustment.
    m_TargetKind48 = MOVE_TARGET_OBJECT;
    m_Watcher.Set(reinterpret_cast<CWatchable const*>(
        static_cast<unsigned char const*>(object2) + 8));

    // Both mirrors re-read the watcher (not Object2), untested. The id goes through
    // a fresh Context->+0xc, the position through the captured one.
    IObjRW* const outer = WatchedObject(m_Watcher);
    m_Context->m_Pathfind->m_AvoidExcludeID = (int)outer->GetID();
    IObjRW* const outerAgain = WatchedObject(m_Watcher);
    Vector const& pos = outerAgain->GetPosition();
    Vector* const posDest = &pathfind->m_CachedTargetPosition;
    posDest->x = pos.x;
    posDest->y = pos.y;
    posDest->z = pos.z;
}

// FUN_062d5980, RET 4. Handle + 0x18 is never tested.
void CMoveIdea::SetMode(int newMode)
{
    int const old = m_Mode;
    if (old != newMode)
    {
        ThrustManager* const thrust = &m_Handle->m_Thrust;

        if (old == MOVE_MODE_CRUISE)
        {
            thrust->SetThrottle(0.0f, THROTTLE_MODE_CRUISE);
            m_Mode = newMode;
            return;
        }

        if (old == MOVE_MODE_ENGINE && newMode != MOVE_MODE_CRUISE)
        {
            thrust->SetThrottle(0.0f, THROTTLE_MODE_ENGINE);
            m_Mode = newMode;
            return;
        }

        // Only Old == 1 reaches the zero nudge, then falls through to the tail.
        if (old == MOVE_MODE_TRADELANE)
        {
            Vector const zeroVector{ 0.0f, 0.0f, 0.0f };
            thrust->SetNudgeDirection(zeroVector);
        }
    }

    m_Mode = newMode;
}

// Folded at .text:063275f0, whose other (real, correctly-named) owner is
// TextRenderContext::set_origin_h -- `MOV EAX,[ESP+4]; MOV [ECX+0x38],EAX;
// RET 4`.
void CMoveIdea::SetAngle38(float value)
{
    m_MaxThrustBearing = value;
}

// Folded at .text:062a66b0, shared with DeviceTRC::bind_to_dc AND
// CAsteroidField::set_system -- `MOV [ECX+0x3c],EAX; RET 4`.
void CMoveIdea::SetRange3c(float value)
{
    m_ArrivalRange = value;
}

// Folded at .text:062a33e0, shared with CmnAsteroid::CAsteroidCube::set_state
// -- `MOV [ECX+0x40],EAX; RET 4`.
void CMoveIdea::SetScale40(float value)
{
    m_Throttle = value;
}

// FUN_062d5a20: Throttle = FUN_062e5b70(Object, Value, Type), Type chosen by Mode.
// Retail quirk: the default arm forwards Value's raw float bit pattern as the
// ThrustEquipType. Kept, since Mode is not provably limited to 0..2 (LaunchBehavior
// passes SetMode a variable).
void CMoveIdea::SetThrottleScale(float value)
{
    ThrustEquipType type;
    switch (m_Mode)
    {
    case MOVE_MODE_ENGINE:     type = THRUST_EQUIP_ENGINE;    break;
    case MOVE_MODE_TRADELANE:  type = THRUST_EQUIP_TRADELANE; break;
    case MOVE_MODE_CRUISE:     type = THRUST_EQUIP_CRUISE;    break;
    default:
    {
        int const valueBits = BitCast<int>(value);
        type = (ThrustEquipType)valueBits;
        break;
    }
    }

    m_Throttle = Behavior_GetProjectedThrottle(m_Object, value, type);
}

// Folded at .text:062d88b0 -- `MOV [ECX+0x44],EAX; RET 4`. Takes an int: every
// observed argument is 0 or 2 and Commit() reads the field back as a signed int.
void CMoveIdea::SetField44(int value)
{
    m_StopStyle = value;
}

// Folded at .text:062d5a10 (shared with FormationMoveFx::SetEnabled; nothing reads m_Field58) --
// `MOV byte [ECX+0x58],AL; RET 4`.
void CMoveIdea::SetField58(unsigned char value)
{
    m_Field58 = value;
}

// .text:062d5a70 -- `MOV byte [ECX+0x59],AL; RET 4`. Single call site
// .text:062c43f4, receiver DockBehavior+0x30.
void CMoveIdea::SetField59(unsigned char value)
{
    m_KillEngineOffBearing = value;
}
