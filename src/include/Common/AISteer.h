// Declarations of the shared AI steering of Common.dll: ObstacleAvoidance and its helpers and
// TurnHelper. ICRSplineSegment has its own header, included from here; the ray / box / capsule
// tests, the intercept, clearance and heading-cone predicates on an AITarget and the
// steering-frame builders are private to Common (AI/AISteerInternal.h).
//
// The idea classes (BaseIdea and its subclasses) are in src/Common/AI/Ideas/; SystemManager,
// ThrustManager, AITarget and the timer table are in common_systemmanager.h. The definitions are
// spread over src/Common/AI/ (the list is in the comment below the includes).
//
// Retail: Common.dll (062d6000..062ee000).

#pragma once

#include "Exports.h"
#include "INIReader.h"      // Vector, OrientedBox
#include "Csys.h"     // Matrix, Transform, MatrixColumn0/1/2
#include "IObjInspectImpl.h"    // IBehaviorManager
#include "Object.h"  // CObject

#include <cstddef>

// ============================================================================
// Common.dll AI steering helpers, address range 0x062d6000-0x062ee000.
//
// This header declares the shared geometry and steering helpers the AI behaviors and
// ideas use: ObstacleAvoidance (PathfindManager+0x268), ICRSplineSegment, the ray / box /
// capsule tests, the intercept / clearance / heading-cone predicates on an AITarget,
// the steering-frame builders (BuildOrientationBasis, ComputeBankedSteeringFrame,
// TurnHelper) and GenericWeightedPick. The idea classes themselves (BaseIdea and its
// eleven subclasses) are in src/Common/AI/Ideas/; SystemManager, its ThrustManager, AITarget
// and the timer table are in common_systemmanager.h.
//
// Definitions (src/Common/AI/): common_obstacleavoidance.cpp (ObstacleAvoidance, obstacle
// candidates / heading blend, SystemManagerTimerTable::FindClosestObstacleToAvoid), common_crspline.cpp
// (ICRSplineSegment), common_aiintercept.cpp (intercept / clearance / heading cones /
// GetIfacePositionOrZero), common_aifirecontrol.cpp (SustainedThresholdTimer, weapon fire
// control, the CM-dropper watcher), common_airaycast.cpp (ray / box / capsule tests,
// bearings), common_aisteer.cpp (steering frames, TurnHelper), common_aitargetlist.cpp
// (AITarget), common_sysmgr_formationleader.cpp (the SystemManager+0x1364 block), the idea
// Update bodies in common_faceidea.cpp / common_dodgeidea.cpp / common_splinemoveidea.cpp,
// and common_idea.cpp (GenericWeightedPick). Shared file-local helpers:
// common_aisteer_internal.h.
// ============================================================================

// ----------------------------------------------------------------------------
// ObstacleAvoidance -- per-ship forward-raycast obstacle steering.
//
// PathfindManager embeds it at +0x268 (common_pathfind.h; 0x268 + 0x318 == 0x580,
// PathfindManager's size). Its ctor is inlined into PathfindManager's (FUN_062db3b0),
// which also calls AttachOwner with the owning IBehaviorManager.
// ----------------------------------------------------------------------------
struct ObstacleAvoidance
{
    // Inlined into FUN_062db3b0: the vector ctor iterator over Slots (ICF-folded
    // Watchable::Watchable) only zeroes each Slot.Timer; then m_CursorIndex = 0 and
    // ResetContact. Nothing else is written; Owner/m_NoseDistance/Breadth/ElapsedTime come
    // from AttachOwner and PathfindManager's ctor zeroes m_PhysSystemID afterwards.
    ObstacleAvoidance();

    // FUN_062de220, __thiscall, RET 4. Owner = NewOwner, ElapsedTime = 0; then the owner's
    // get_archetype_extents(Min, Max) (IObjInspect slot 10) sets m_NoseDistance = -Min.z and
    // Breadth = max(|Max.x - Min.x|, |Max.y - Min.y|).
    void AttachOwner(IBehaviorManager* newOwner);

    // FUN_062db780, called on this+0x2D4: Active, m_HasContact, m_ContactObjectID,
    // m_ContactCloseRate, m_ContactTimer = 0, in that order.
    void ResetContact();

    // One candidate deflection direction. Timer counts down to 0 every tick
    // (Update's decay loop); a slot is only overwritten once its timer has
    // expired, so a heading that was just tried and failed isn't immediately
    // retried on the very next attempt.
    struct Slot
    {
        float timer;        // +0x00  cooldown; > 0 while "reserved"
        Vector point;        // +0x04  candidate deflection point (world space)
        Vector direction;     // +0x10  candidate deflection direction (unit-ish)
    };

    static_assert(sizeof(Slot) == 0x1c, "ObstacleAvoidance::Slot stride 7 floats");

    // Update reads Owner+0xf0 (IBehaviorManager::m_WatchablePtr) and Owner+0xc
    // (IBehaviorManager::Pathfind, the PathfindManager this object is embedded in).
    IBehaviorManager* m_Owner;          // +0x00
    unsigned m_PhysSystemID;             // +0x04  PhySys system id (FindRayCollisions)
    // Both written only by AttachOwner from the owner's archetype extents. Update moves the
    // ray start from the ship's position m_NoseDistance units along -Z (the nose), sizes the
    // look-ahead from m_NoseDistance * 50 and the probe spiral radius from Breadth.
    float m_NoseDistance;                  // +0x08  -Min.z
    float m_Breadth;                       // +0x0C  max(|Max.x - Min.x|, |Max.y - Min.y|)
    float m_ElapsedTime;                   // +0x10  running dt accumulator (drives the probe spiral angle)

    Slot m_Slots[25];                        // +0x14 .. +0x2CF

    int m_CursorIndex;                         // +0x2D0  round-robin slot cursor for replacement
    unsigned char m_Active;                     // +0x2D4  true while actively steering around a contact

    // Point and Normal of the PhySys::RayHit that triggered avoidance (hit+0x04 and
    // hit+0x10; the hit's Object is not kept).
    Vector m_ContactPoint;                        // +0x2D8
    Vector m_ContactNormal;                        // +0x2E4
    unsigned m_ContactObjectID;                     // +0x2F0  hit CSimple::Id (hit.Object+0xb0)
    Vector m_AvoidDirection;                          // +0x2F4
    Vector m_AvoidPoint;                                // +0x300
    unsigned char m_HasContact;                          // +0x30C
    float m_ContactTimer;                                  // +0x310
    float m_ContactCloseRate;                                // +0x314

    // FUN_062de490, __thiscall, RET 4. Per-frame tick: ages the 25 slot timers; with a
    // physics system bound and the ship moving, casts a ray from the nose along a slowly
    // spiralling probe ahead of the ship. A close enough blocking hit sends three random
    // rays into a cone around -Z, every blocked one recording its hit point / normal into
    // a slot, and the active slots are averaged into the escape direction.
    void Update(float dt);

    // FUN_062df2d0, __thiscall, RET 0, float on the x87 stack (its one caller FSTPs it).
    // 1.0f unless Active with a watched owner; then by m_ContactCloseRate: > 5.0 -> 0.8f,
    // < 1.0 -> 0.4f, otherwise ((rate - 1.0) * 0.25)^2 * 0.4f + 0.4f.
    float GetCloseRateScale() const;

    // FUN_062df360, __thiscall, RET 8. While Active: *OutDirection = m_AvoidDirection,
    // *OutObjectId = m_ContactObjectID, true; otherwise false with both untouched.
    bool GetAvoidDirection(Vector* outDirection, unsigned* outObjectID) const;

    // FUN_062df3a0, __thiscall, RET 8. GetAvoidDirection's twin over m_AvoidPoint.
    bool GetAvoidPoint(Vector* outPoint, unsigned* outObjectID) const;
};

static_assert(offsetof(ObstacleAvoidance, m_NoseDistance) == 0x08, "ObstacleAvoidance+0x08 NoseDistance");
static_assert(offsetof(ObstacleAvoidance, m_Breadth) == 0x0c, "ObstacleAvoidance+0x0c Breadth");
static_assert(offsetof(ObstacleAvoidance, m_ElapsedTime) == 0x10, "ObstacleAvoidance+0x10 ElapsedTime");
static_assert(offsetof(ObstacleAvoidance, m_Slots) == 0x14, "ObstacleAvoidance+0x14 Slots");
static_assert(offsetof(ObstacleAvoidance, m_CursorIndex) == 0x2d0, "ObstacleAvoidance+0x2d0 CursorIndex");
static_assert(offsetof(ObstacleAvoidance, m_ContactPoint) == 0x2d8, "ObstacleAvoidance+0x2d8 ContactPoint");
static_assert(offsetof(ObstacleAvoidance, m_ContactNormal) == 0x2e4, "ObstacleAvoidance+0x2e4 ContactNormal");
static_assert(offsetof(ObstacleAvoidance, m_ContactObjectID) == 0x2f0, "ObstacleAvoidance+0x2f0 ContactObjectId");
static_assert(offsetof(ObstacleAvoidance, m_AvoidDirection) == 0x2f4, "ObstacleAvoidance+0x2f4 AvoidDirection");
static_assert(offsetof(ObstacleAvoidance, m_AvoidPoint) == 0x300, "ObstacleAvoidance+0x300 AvoidPoint");
static_assert(offsetof(ObstacleAvoidance, m_ContactTimer) == 0x310, "ObstacleAvoidance+0x310 ContactTimer");
static_assert(sizeof(ObstacleAvoidance) == 0x318, "ObstacleAvoidance sizeof 0x318");

// FUN_062de2a0, __thiscall on &Slots[0], RET 8. For every active (Timer > 0) slot,
// accumulates `2 * normalize(Ship.Translation - Slot.Point) + Slot.Direction`, then
// averages; false when no slot is active. The average is normalised unless its squared
// length is <= 1e-5, and true is returned either way. Ship is the Transform the caller
// got from the owner's get_orientation (slot 4, folded with get_transform).
bool ObstacleAvoidanceAverageActiveDirection(ObstacleAvoidance::Slot const* slots,
                                              Transform const& ship,
                                              Vector& outDirection);

// FUN_062dc440. Rotates From toward To by a fixed, caller-supplied Angle (not the angle
// between them) around the shortest-arc axis cross(From, To). Returns To unchanged when
// the two are within ~2.56 degrees (dot > 0.999), avoiding a degenerate axis. Ghidra's
// decompile of the two math-engine calls is corrupt; the real shapes are QuaternionToMatrix
// (vtable +0x54) and TransformMatrix (+0x2C). Sole caller NudgeObstaclePathPoint passes
// Angle = 0.3f.
Vector RotateTowardBySlerp(Vector const& from, Vector const& to, float angle);

// ----------------------------------------------------------------------------
// Ship heading-blend classifier pair (FUN_062dc590 / FUN_062dc840), now
// PathfindManager::UpdateHeadingBlend / ClassifyObstaclePhase. PathfindManager layout used
// by them:
//   +0x068 unsigned                   m_NextDeflectionSlot -- round-robin cursor
//   +0x06C unsigned[8]                m_RecentObstacleIDs  -- recent-candidate cache
//   +0x08C ObstacleAvoidance::Slot[8] m_DeflectionSlots (stride 0x1c, tiles exactly to +0x16C)
//   +0x16C int    State       -- 0/1 while actively deflecting, 3 = idle
//                                (this classifier's own default each tick)
//   +0x170 unsigned  m_LastObstacleTag -- cached vtable+0x20 id of whichever
//                                obstacle drove the most recent decision
//   +0x174..+0x17C Vector Heading -- current computed heading direction,
//                                read+blended by UpdateHeadingBlend
//   +0x180 bool   InReaction
//   +0x181 bool   CloseEncounterFlag
//   +0x184..+0x19F ObstacleAvoidance::Slot ActiveDeflectionSlot -- cached
//                                copy of whichever m_DeflectionSlots[] entry
//                                drove the current reaction
//   +0x1A0 float  m_BlendTimer  -- owned by UpdateHeadingBlend, not
//                                touched by ClassifyObstaclePhase
//   +0x1B0 bool   BlendEnabled
//   +0x1B4..+0x1BC Vector TargetPosition -- effective steering target, refreshed
//                                every tick from *(Owner+0xc)+0x200
//   +0x1C0 IBehaviorManager* Owner
//   +0x260 unsigned m_CachedObstacleID
//   +0x264 bool     HasCachedObstacle
// ----------------------------------------------------------------------------

// FUN_062dbfb0. Candidate is a m_DeflectionSlots[] entry with Timer reused as the clearance
// Radius (Point = segment start, Direction = segment vector); Obstacle is a Transform
// (backward = -MatrixColumn2).
//
// Algorithm: builds Midpoint = Candidate.SegStart + 0.5*Candidate.SegDir,
// then DirToObstacle = normalize(Obstacle.Translation - Midpoint) (a real
// reciprocal sqrt via FUN_06347e60, not the fast-invsqrt idiom used later); bails
// with 3 ("path irrelevant to this obstacle") if a ray from Midpoint along
// DirToObstacle doesn't even intersect the candidate's own swept-capsule volume
// (RaySegmentCapsuleFirstHit). Three more re-derived unit directions
// (ObstacleDir, PointDir, ObstacleToPointDir -- all bailing with 1, "too
// close/urgent", if their source distance is under 1 unit) feed a
// "roughly-aligned" gate (dot(ObstacleDir,PointDir) > 0.9, i.e. the obstacle
// sits within ~25.8 degrees of the straight line to Point) that returns 1
// UNLESS the caller opted into the extra orientation check (ExtraCheck) AND
// the obstacle's own -MatrixColumn2 (its "backward" direction) is more than
// ~31.8 degrees off ObstacleToPointDir (dot < 0.85) -- i.e. the obstacle is
// facing roughly away from Point, making the straight-line proximity less
// concerning. Past that gate, a fast-invsqrt-approximated-distance compare
// (RayCapsuleHitPoint-to-Midpoint * 1.2 vs Obstacle-to-Midpoint) returns 2
// ("close enough already, no reroute needed") if the capsule's own surface
// is closer than 1.2x the obstacle itself. Otherwise, if Point is already
// within a fast-invsqrt-approximated 100 units of the obstacle, *OutPoint =
// Point unchanged (0, "use Point as-is"); else RotateTowardBySlerp(From=
// ObstacleDir, To=PointDir, Angle=0.3f) computes a nudged direction, and a
// second RaySegmentCapsuleFirstHit along it produces the final *OutPoint (0
// on success, 3 if even the nudged direction misses the capsule).
int NudgeObstaclePathPoint(ObstacleAvoidance::Slot const& candidate, Vector const& point,
                                       Transform const& obstacle, Vector* outPoint, bool extraCheck);

// FUN_062dbbe0. A PathfindManager thiscall
// in retail that never reads `this`; fills a deflection slot (Timer = capsule radius,
// Point = segment start, Direction = segment vector) for an obstacle candidate:
// from get_physical_radius / get_atmosphere_range when get_archetype_extents
// reports a sphere, otherwise a capsule along the longest extent of the archetype
// box, transformed to world space. Always returns true.
bool ResolveObstacleCandidateSlot(IObjRW* candidate, ObstacleAvoidance::Slot& outSlot);

// FUN_062e74e0 is SystemManagerTimerTable::GetOwnScanList (common_systemmanager.h), defined in
// common_sysmgr_timertable.cpp. FUN_062dc840 / FUN_062dc590 are
// PathfindManager::ClassifyObstaclePhase /
// UpdateHeadingBlend (common_pathfind.h). Both are defined in
// common_obstacleavoidance.cpp.

#include "Common/ICRSplineSegment.h"

// LAB_062d68b0 and LAB_062d7950 are FaceIdea::Update and DodgeIdea::Update
// (common_faceidea.cpp / common_dodgeidea.cpp); the steering helpers they share are in
// common_aisteer.cpp (common_aisteer_internal.h).

// ----------------------------------------------------------------------------
// TurnHelper::get_angular_throttle -- retail 0x062e28f0,
// `?get_angular_throttle@TurnHelper@@YA?AVVector@@ABVMatrix@@0PAM@Z`.
// A namespace in retail, not a class: YA marks a free __cdecl function, and nothing
// else of TurnHelper is exported. Four stack dwords (hidden Vector return, A, B,
// OutAngle); Ghidra drops OutAngle.
//
// Pipeline:
//   1. TransposedA = Transpose(A)                       [Matrix ctor, retail FUN_06284f70]
//   2. RelativeMat = MulMatrix(A=B, B=TransposedA)       [Acquire3DMathEngine +0x20]
//   3. Quat(W,X,Y,Z) = MatrixToQuaternion(RelativeMat)   [+0x50]
//   4. Angle2 = 2*acos(clamp(W,-1,1))                    (candidate *OutAngle)
//   5. Axis = (asin(X),asin(Y),asin(Z)), normalized when |Axis|^2 > 1e-5f
//   6. LocalAxis = TransposeTransform(A, Axis)           [+0x38] (world->local)
//   7. dominant-plane scale: if max(|LocalAxis.x|,|LocalAxis.y|) > 0.001,
//      scale both by 1/max (FDIVR double 1.0, no square root); Z snapped to
//      +1 (z > 0) or -1 when |Z| > 0.1, otherwise kept
//   8. WorldThrottle = TransformMatrix(A, ScaledLocalAxis) [+0x2c] (local->world)
//   9. if Angle2 > +pi:      WorldThrottle = -WorldThrottle; Angle2 = 2*pi - Angle2
//      else if Angle2 < -pi: WorldThrottle = -WorldThrottle; Angle2 = Angle2 + 2*pi
//  10. if OutAngle != null: *OutAngle = Angle2 (post step-9 adjustment)
//  return WorldThrottle
//
// Constants: DAT_06399404=-1.0f, DAT_0639a1d0=1.0f, DAT_0639b984=1e-5f,
// DAT_06399410=1.0 (double), DAT_0639c9f0=0.001 (double), DAT_063a0460=0.1 (double),
// DAT_0639c430=0.0 (double), DAT_0639d208=+pi, DAT_0639d2a0=-pi, DAT_0639c9e8=2*pi (floats).
namespace TurnHelper
{
    // retail: get_angular_throttle
    COMMON_API Vector __cdecl GetAngularThrottle(Matrix const& a, Matrix const& b, float* outAngle);
}
