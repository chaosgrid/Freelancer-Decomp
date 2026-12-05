// Behavior: the base class of the AI behavior family of Common.dll, with the state flags and the
// update results the behaviors share and the IObjInspect helpers they call.
//
// One Behavior is the active state of a ship's AI (idle, goto, dock, follow, ...); the
// IBehaviorManager (Common/IBehaviorManager.h) switches between them. Each subclass has its own
// header in Behaviors/. The RTTI-derived hierarchy and the layout notes are below the includes.
//
// Retail: Common.dll, class Behavior.

#pragma once

#include "Common/Exports.h"
#include "Common/INIReader.h"    // Vector
#include "Common/IObjInspectImpl.h"  // IBehaviorManager
#include "Common/PubAI.h"    // pub::AI::DirectiveGotoOp

#include <cstddef>

struct IObjDB; // IObjDB.h -- Behavior::ObjectDb (pointer-only use here)
class SystemManager; // SystemManager.h -- Behavior::m_SysMgr (pointer-only use here)

// Common.dll AI behavior family (Behavior and its subclasses), from the RTTI at each
// vtable's [-4] slot:
// Behavior (root, RTTI_Type_Descriptor @ .data:063ebdec)
// +-- BaseFollowerBehavior   RTTI_Type_Descriptor @ .data:063ebf30, base of the two below
// +-- FormationBehavior      COL @ 063a8fb8, vtable .rdata:0639fb64, ctor
// |                          FUN_062cbfe0, size 0x2b8 (factory .text:062d1b67).
// |                          Mostly approach/rejoin/break-off maneuvering relative
// |                          to the leader.
// +-- FollowBehavior         COL @ 063a9004, vtable .rdata:0639fbe4, ctor
//                            FUN_062ccaf0 (FollowBehavior.h).
//
// IdleBehavior (COL @ 063a904c, vtable .rdata:0639fc5c, ctor FUN_062cd530) is not a
// BaseFollowerBehavior subclass: its ClassHierarchyDescriptor has numBaseClasses=2
// (self + Behavior). It still shares the +0x08..+0x29 field shape and the FUN_062d2090
// context initializer -- a family layout convention, not a shared base
// (IdleBehavior.h).
//
// FormationBehavior/FollowBehavior share one ~29-slot vtable shape and both ctors call
// the FUN_062cb2b0 base ctor. FUN_062c4900 / FUN_062c3d10 belong to DockBehavior
// (size 0x470, factory .text:062d1a07), not FormationBehavior; see DockBehavior.h.

// FormationMoveFx (ctor FUN_062d5aa0, vtable .rdata:063a047c) is retail's
// MatchThrottle2Idea (MatchThrottle2Idea.h).

// ============================================================================
// Null-guarded IObjInspect vtable trampolines (0x062e5850-0x062e6010), used by
// MatchThrottle2Idea::Update and the behaviors. Each returns 0.0f on a null Obj.
// ============================================================================

// FUN_062e5b70. Returns Obj->get_projected_throttle(Value, Type) (slot 0xd4), or
// DAT_06399408 (0.0f) on null Obj. Retail pushes the ThrustEquipType as an integer (4 or 1).
// Callers: FUN_062d5a20 and MatchThrottle2Idea::Update.
float Behavior_GetProjectedThrottle(IObjInspect const* obj, float value, ThrustEquipType type);

// FUN_062d21c0: `Target->StateFlags = (Target->StateFlags & ~0x02) | 0x01`.
//
// The receiver is the pointed-to object, not the behavior: at all five retail call sites
// ECX is a pointer field's value ([ESI+0x2f0] DockBehavior's navPilotPtr at 062c393d /
// 062c3d3f, [ESI+0x40] at 062c7695, [ESI+0x60] / [ESI+0x64] at 062cf4ff / 062cf513),
// each preceded by that pointer's OnDisengage (vtable +0x10). So the target is a
// Behavior-family object and +0x28 the StateFlags byte FormationBehavior::OnApplyDirective
// (LAB_062cd630) sets bit 0x2 of.
class CBehavior;

// FUN_062e5af0. Same shape as Behavior_GetProjectedThrottle on slot 0xd8,
// IObjInspect::get_speed(float, ThrustEquipType).
float Behavior_GetSpeed(IObjInspect const* obj, float value, ThrustEquipType type);

// FUN_062e5950, cdecl. Null Obj -> 0.0f;
// MaxSpeed < 0 or == 0 -> 0.0f (`TEST AH,0x41; JP` lets only > and NaN through);
// Dt < 0.001 (double DAT_0639c9f0) -> Dt = 0; then tail-returns
// Obj->get_angular_distance_travelled(From, To, Dt, MaxSpeed) (slot 59, +0xec).
float Behavior_GetAngularDistanceTravelled(IObjInspect const* obj, float from, float to, float dt,
                                           float maxSpeed);

// FUN_062e6010. No null check (all callers pre-validate). Returns the larger of
// Iface->get_physical_radius (slot 0x2c, V1 initialised 1.0f) and
// get_atmosphere_range (slot 0x140, V2 initialised 0.0f): `(V2 > V1) ? V2 : V1`, so V1
// on a tie or unordered compare. Slot 0x2c's second out-param is a 12-byte Vector.
float Behavior_GetIfaceMaxScalarAttribute(IObjInspect const* iface);

// FUN_062e5850. Slot 0xcc, IObjInspect::get_time_to_accelerate; the parameters are named after
// CShip's implementation (FUN_062b37f0: Throttle, FromSpeed, ToSpeed). FromSpeed and ToSpeed
// are clamped to >= 0.0 (NaN clamps too); if FromSpeed and Throttle are both exactly 0.0,
// returns 0.0f without the call. Otherwise FromSpeed below 0.001 (DAT_0639c9f0) snaps to 0.0
// before the call. Type is pushed as an integer.
float Behavior_GetTimeToAccelerate(IObjInspect const* obj, float throttle, float fromSpeed, float toSpeed,
                                   ThrustEquipType type);

// FUN_062e58f0. Slot 0xd0, IObjInspect::get_distance_travelled (CShip FUN_062b3900: Throttle,
// FromSpeed, Time). One gate only: Time < 0.0 returns 0.0f without the call (no
// clamp-and-continue; NaN continues). Otherwise FromSpeed below 0.001 snaps to 0.0 before the
// call. MatchThrottle2Idea chains it after Behavior_GetTimeToAccelerate, passing that result
// as Time.
float Behavior_GetDistanceTravelled(IObjInspect const* obj, float throttle, float fromSpeed, float time,
                                    ThrustEquipType type);

// FUN_062e59b0. Chains Behavior_GetSpeed with the GetTimeToAccelerate /
// GetDistanceTravelled pair (DAT_06399410 = 1.0, DAT_0639c430 = 0.0, DAT_0639c9f0 = 0.001).
// Radius is read from the stack at entry ESP+8.
float Behavior_QueryChainedRadiusEffect(IObjInspect const* obj, float radius, int selector);

// FUN_062e5ab0. Null-guards Obj, returns 0.0f if Speed < 0.001f (DAT_0639e6c8); otherwise
// get_distance_travelled(0.0f, Speed, 1000.0f (DAT_063a0760), engine): the distance the ship
// coasts from Speed (SplineMoveIdea's m_CoastDistance, PathfindManager's coast distances).
float Behavior_GetCoastDistance(IObjInspect const* obj, float speed);

// FUN_062e5bc0. Null-guards Obj, returns 0.0f if Value is exactly 0.0f, else
// Obj->get_initial_speed_to_coast_distance(Value, true) (slot 0xdc).
float Behavior_GetInitialSpeedToCoastDistance(IObjInspect const* obj, float value);

// FUN_062e5b20. Null Obj -> DAT_06399408 (0.0f), else
// Obj->get_angular_speed_XY(Speed, MaxSpeed) (slot +0xf0).
float Behavior_GetAngularSpeedXY(IObjInspect const* obj, float speed, float maxSpeed);

// FUN_062e5b50: null Obj -> 0.0f, else Obj->get_angular_speed_Z(Speed) (slot +0xf4).
// Sole caller FaceIdea::SetContext (.text:062d6881), which discards the result.
float Behavior_GetAngularSpeedZ(IObjInspect const* obj, float speed);

// FUN_062e5ba0: null Obj -> 0.0f, else Obj->get_projected_axis_throttle_XY(Value)
// (slot +0xf8). Callers: FaceIdea's ctor / SetThrottleScale, ComputeFormationFollowerEnvelope.
float Behavior_GetProjectedAxisThrottleXY(IObjInspect const* obj, float value);

// ============================================================================
// FUN_062e89a0 / 062e8c20 / 062e8ce0 / 062e8e60 / 062e9030 / 062e9120 / 062e91d0 are
// ThrustManager members (every retail caller passes SystemManager + 0x18;
// SystemManager.h, ThrustManager.cpp).
// ============================================================================

// FUN_062e61f0. Tail-thunk `Node->get_transform()` (IObjInspect slot 0xc), no null test.
// Sole caller ThrustManager::SetNudgeDirection (FUN_062e8ce0).
Transform const* Behavior_GetTransform(IObjInspect const* node);

// FUN_062ecb20 (FollowerDirectiveGateA), FUN_062ecc60 / FUN_062ecce0 (NotifyFormationLeader1 /
// 2) and FUN_062ecc50 (SetFlagC3) are thiscall on the 0xC8-byte block at SystemManager+0x1364:
// FormationLeaderState members (SystemManager.h, SystemManagerFormationLeader.cpp).
// Notify callers: EvadeBehavior::OnUpdate (.text:062c7e80/062c7ebc, 062c7e98/062c7ed4) and
// BuzzBehavior::Update (.text:062c64ec/062c67be, 062c6506/062c67d4); SetFlagC3's:
// IBehaviorManager::QueueNotification cases 1 / 2 (.text:062d4949 / 062d496c).

// The SystemManagerTimerTable (SystemManager+0x34) byte getters FUN_062e8810..8860 are
// SystemManagerTimerTable::IsTimer0Active..IsTimer5Active (SystemManager.h,
// SystemManagerTimerTable.cpp).

// FUN_062e8910 / FUN_062e8940 / FUN_062e8970 (.text:062e8910-062e899e, RET 0 each), three
// byte-identical bodies on the SystemManagerTimerTable (SystemManager+0x34) differing only in
// the threshold: m_BestValueSoFar (+0xf4) > 0.0f (`TEST AH,0x41; JNZ false`) and m_BestValueSoFar
// <= Owner->m_PersonalityData.MissileReaction.EvadeBreak / EvadeSlide / EvadeAfterburn
// MissileReactionTime (Sys+0x17b4 /
// +0x17b8 / +0x17bc; `TEST AH,0x41; JP false`, so equality is true). Owner (+4) is
// dereferenced unconditionally. Only caller: EvadeBehavior::OnUpdate mode 4. Retail names
// unknown.
struct SystemManagerTimerTable;
   // FUN_062e8910
   // FUN_062e8940
   // FUN_062e8970

// ============================================================================
// Behavior::StateFlags (+0x28) bits.
enum BehaviorStateFlags
{
    // Set by Behavior::ReleaseDirectiveTarget (FUN_062d21c0) and by the behaviors' own
    // disengage paths (`StateFlags |= 1; OnDisengage(); StateFlags &= ~2`); cleared by OnEngage
    // (FUN_062d20d0). A behavior that sees it on its next OnUpdate finishes with result 2.
    BEHAVIOR_FLAG_DISENGAGE_REQUESTED = 0x1,
    // Set by the slot-10 (OnApplyDirective) overrides that accept a directive; cleared by
    // CancelNotify (LAB_062c2f50) and when a behavior finishes.
    BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED = 0x2,
};

// Behavior::m_UpdateResult (+0x10), the value OnUpdate stores and returns and GetStatus
// (slot 9) reports. IBehaviorManager::UpdateBehaviorTick reads it as the active behavior's
// status: 0 forbids a re-evaluation of the current behavior, 2 and 3 force one (and on the
// player's own ship drop back to m_DefaultBehaviorIndex), anything else leaves its verdict alone.
enum BehaviorUpdateResult
{
    BEHAVIOR_UPDATE_BUSY = 0,      // mid-maneuver: no re-evaluation
    BEHAVIOR_UPDATE_RUNNING = 1,   // the ctor / OnEngage value; the normal running result
    BEHAVIOR_UPDATE_FINISHED = 2,  // directive completed (arrived, disengaged, ...)
    BEHAVIOR_UPDATE_ABORTED = 3,   // cannot run: no owner, target gone, timeout
};

// The Mask argument of Behavior::SetAvoidanceAllowed / PathfindManager::SetAvoidanceAllowed
// (FUN_062d21d0 / FUN_062dd3d0): which of the pathfinder's two latches the Value is stored in.
// Every caller passes both.
enum AvoidanceMask
{
    AVOIDANCE_OBSTACLE_NUDGE = 0x1,   // PathfindManager::m_ObstacleNudgeAllowed
    AVOIDANCE_POINT = 0x2,           // PathfindManager::m_AvoidPointAllowed
};

// ============================================================================
// Behavior -- root of the family.
// ============================================================================
// The interface IBehaviorManager fans its per-tick ship commands out over. Every slot is
// __thiscall -- retail loads the behavior into ECX and tail-jumps into it, so the behavior
// inherits the manager method's own stack frame (e.g. allow_head_tracking at 062d43e0:
// `MOV ECX,[this + EAX*0x4 + 0x174]; MOV EAX,[ECX]; JMP [EAX + 0x4c]`). Signatures of the
// manager-driven slots come from the exported manager methods' mangled names.
//
// Vtable .rdata:063a02c4 (COL at [vtable-4] = 063a98e8, ClassHierarchyDescriptor
// numBases = 1). Slot 0 LAB_062d2060 is the scalar-deleting destructor around
// FUN_062d2080, the plain `~Behavior()` (vptr reset only). FUN_062d2020 is
// `Behavior::Behavior(int)`, which every derived behavior constructor calls first.
//
// FUN_062d2020 writes +0x04..+0x29, so all of that block belongs to Behavior itself (even
// TrailBehavior, whose BaseClassArray is [TrailBehavior, Behavior], has it).
//
// The table is 27 slots (.rdata:063a02c4..063a032c = 0x6c bytes). The next dword,
// DAT_063a0330 = 0xBF19999A (-0.6f), is not a COL pointer; NullBehavior's table
// (PTR_FUN_063a0244) has the same 0x6c extent.
//
// "folds" = how many vtable slots DLL-wide point at that address; anything in the double
// digits is /OPT:ICF collapsing a trivial body, so the address's symbol names some class
// that shares the code, never the receiver.
//
//  #  off   target                              retail body                                RET n  folds
//  0  0x00  LAB_062d2060                        scalar-deleting dtor                       RET 4      1
//  1  0x04  LAB_06391fb0 = _purecall            PURE VIRTUAL                                  --    268
//  2  0x08  0629afd0 "CEquip::ConnectServerEquip" MOV EAX,[ESP+4]; MOV [ECX+0x18],EAX       RET 4     23
//  3  0x0c  FUN_062d20d0                        +0xc=1; +0x10=1; +0x28&=~1; +0x1c=0         RET 0      1
//  4  0x10  FUN_062d20f0                        t=[[ECX+0x20]+0xc]; if(t)[t+0x64]=0;
//                                               [ECX+0x29]=0                                RET 0      1
//  5  0x14  LAB_06391fb0 = _purecall            PURE VIRTUAL                                  --    268
//  6  0x18  LAB_062cf5e0                        MOV EAX,2                                   RET 4     14
//  7  0x1c  LAB_06391fb0 = _purecall            PURE VIRTUAL                                  --    268
//  8  0x20  062a8920 "Exclusion::AsteroidExclusionZone..."  bare RET                        RET 0     50
//  9  0x24  06263a70 "IObjInspectImpl::cobject" MOV EAX,[ECX+0x10]                          RET 0     25
// 10  0x28  LAB_062c2f40                        MOV AL,1                                    RET 4     21
// 11  0x2c  0629ba00 "CEquip::DisableController" XOR AL,AL                                  RET 0    130
// 12  0x30  062ed730 "MetaList<GoodDesc>::op"   empty                                       RET 4    214
// 13  0x34  062ed730                            empty                                       RET 4    214
// 14  0x38  062ed730                            empty                                       RET 4    214
// 15  0x3c  062ed730                            empty                                       RET 4    214
// 16  0x40  FUN_062d2110                        real body; slot-0x5c query on [+0x24]-8,
//                                               then FUN_062e9120                           RET 4     18
// 17  0x44  FUN_062d21b0 -> FUN_062e9030        real body on [+0x24]+0x18                   RET 4     19
// 18  0x48  062ed730                            empty                                       RET 4    214
// 19  0x4c  0627a710 "Archetype::AttachedEquipment::i..." MOV AL,1                          RET 0     36
// 20  0x50  LAB_062c2f40                        MOV AL,1                                    RET 4     21
// 21  0x54  062ed730                            empty                                       RET 4    214
// 22  0x58  062ed730                            empty                                       RET 4    214
// 23  0x5c  LAB_062c2f50                        AND byte [ECX+0x28],0xfd                    RET 0     21
// 24  0x60  06325390 "RDLNode::operator..."     XOR EAX,EAX                                 RET 0    374
// 25  0x64  0629ba10 "CEShield::GetEquipDesc"   XOR AL,AL                                   RET 4     25
// 26  0x68  06325390 "RDLNode::operator..."     XOR EAX,EAX                                 RET 0    374
//
// Only slots 0, 3, 4 (fold count 1) are Behavior's alone; 16/17 are shared inside the
// behavior family. The rest are ICF folds named by position and `RET n`. Slots 2, 9, 10 and
// 23 are still Behavior's semantics by the field they touch: slot 2 writes +0x18, slot 9
// reads +0x10, slots 10/23 set and clear bit 0x2 of +0x28.
//
// Slots 1, 5, 7 are _purecall (LAB_06391fb0), so retail's Behavior is abstract. NullBehavior's
// overrides give their shapes: slot 1 LAB_062d76a0 `MOV AL,1; RET 0xc`, slot 5 LAB_062d1730
// `MOV EAX,1; RET 4`, slot 7 LAB_062d1740 `MOV EAX,2; RET 0`.
//
// Slots 8, 9, 11, 21, 22, 25 keep port-chosen names (retail gives no name evidence); their
// signatures come from `RET n` and the return register.
class CBehavior  // retail: Behavior
{
public:
    // 0 +0x00. LAB_062d2060, the scalar-deleting destructor around FUN_062d2080 -- the pair
    // MSVC emits for `virtual ~Behavior() {}`.
    virtual ~CBehavior() {}
    // 1 +0x04. _purecall in retail. The one caller is IBehaviorManager's ctor (.text:062d2220),
    // which runs it on each of the 21 CREATE_BEHAVIOR results with (owner IObjRW*, the
    // manager, its SystemManager). Every retail override starts with the binder FUN_062d2090
    // (BindContext) and returns its result, except NullBehavior's LAB_062d76a0
    // (`MOV AL,1; RET 0xc`).
    virtual bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys) = 0;
    // 2 +0x08. `MOV [ECX+0x18],EAX; RET 4` (0x0629afd0, ICF fold labelled
    // CEquip::ConnectServerEquip): setter for +0x18, the behavior's IObjDB. Sole caller
    // IBehaviorManager::ConnectObjectDB (FUN_062d2830) hands every dispatch-table entry the
    // manager's IObjDB. No subclass overrides it.
    virtual void SetObjectDB(IObjDB* objectDB);
    // 3 +0x0c. FUN_062d20d0: `+0xc = 1; +0x10 = 1; +0x28 &= 0xfe; +0x1c = 0` (the ctor leaves
    // +0xc = 2). Derived slot-3 bodies that begin with `CALL FUN_062d20d0`
    // call it as Behavior::OnEngage().
    virtual void OnEngage();
    // 4 +0x10. FUN_062d20f0: `P = [[this+0x20]+0xc]; if (P) [P+0x64] = 0; byte [this+0x29] = 0`
    // -- this+0x20 is the IBehaviorManager, +0x0C its PathfindManager, whose m_AvoidExcludeID is
    // cleared. Derived slot-4 bodies that end in `CALL/JMP FUN_062d20f0` call it as
    // Behavior::OnDisengage().
    virtual void OnDisengage();
    // 5 +0x14. _purecall in retail. The argument is a float: both callers in
    // IBehaviorManager::UpdateBehaviorTick (.text:062d2e7f, .text:062d31b8) push the
    // manager's float accumulator at +0xdc (FADD/FSTP at .text:062d2df2) as a plain dword.
    virtual int OnEvaluateReadiness(float value) = 0;
    // 6 +0x18 -- ?external_player_evaluate@IBehaviorManager@@QAE?AW4EvaluateResult@@H@Z
    // tail-jumps here. Retail's base body is LAB_062cf5e0 `MOV EAX,2; RET 4` (EVAL_SKIP == 2).
    virtual EvaluateResult Evaluate(unsigned int context) { (void)context; return EVAL_SKIP; }
    // 7 +0x1c. _purecall in retail; every concrete subclass overrides it.
    virtual int OnUpdate() = 0;
    // 8 +0x20. Bare `RET` -- a real, empty, zero-argument base implementation.
    virtual void PostUpdate() {}
    // 9 +0x24. `MOV EAX,[ECX+0x10]; RET` (ICF fold labelled IObjInspectImpl::cobject):
    // getter for +0x10, m_UpdateResult.
    virtual int GetStatus();
    // 10 +0x28. `MOV AL,1; RET 4`. The base body ignores the argument, but callers pass a
    // directive op: IBehaviorManager::SetCurrentBehavior skips the call when it is null
    // (.text:062d3560) and consumes the bool; BaseFollowerBehavior::OnUpdate passes a
    // pub::AI::DirectiveGotoOp (.text:062cba08) or DirectiveDockOp (.text:062cbc28), and
    // FollowBehavior's override (FUN_062cd3d0) reads a DirectiveFollowOp. Each subclass reads
    // the op as its own type derived from CBaseOp.
    virtual bool OnApplyDirective(pub::AI::CBaseOp const* directiveOp) { (void)directiveOp; return true; }
    // 11 +0x2c. `XOR AL,AL; RET` -- returns false, no arguments.
    virtual bool AllowUserSteering() { return false; }
    virtual void SetDirection(Vector const& dir) { (void)dir; }             // 12 +0x30
    virtual void SetThrottle(float throttle) { (void)throttle; }            // 13 +0x34
    virtual void SetCruise(bool on) { (void)on; }                        // 14 +0x38
    virtual void EngageEngine(bool on) { (void)on; }                     // 15 +0x3C
    // 16 +0x40. FUN_062d2110. Driven by IBehaviorManager::update_current_behavior_set_afterburner.
    // Queries IObjInspect::is_cruise_active (slot 0x5c) on the m_SysMgr's owner
    // (`[this+0x24] + 0x8` -> list head - 8), then calls FUN_062e9120 on m_SysMgr+0x18.
    // See Behavior.cpp.
    virtual void SetAfterburner(bool on);                                 // 16 +0x40
    // 17 +0x44. FUN_062d21b0: `MOV ECX,[ECX+0x24]; ADD ECX,0x18; JMP FUN_062e9030` --
    // forwards to the m_SysMgr's ThrustManager. The player's strafe burst reaches it via
    // IBehaviorManager::update_current_behavior_slide_strafe_burst.
    virtual void SlideStrafeBurst(StrafeDir dir);                         // 17 +0x44
    virtual void BrakeReverse(bool on) { (void)on; }                     // 18 +0x48
    // 19 +0x4C. Retail's base body is `MOV AL,1; RET` (true). The manager's own
    // no-current-behavior path returning false is a separate null guard.
    virtual bool AllowHeadTracking() { return true; }
    // 20 +0x50. 062d43c0 tail-jumps here with the manager's CancelRequestType. Base body
    // LAB_062c2f40, `MOV AL,1; RET 4`.
    virtual bool CancelBehavior(CancelRequestType request) { (void)request; return true; }
    // 21 +0x54, 22 +0x58. Empty `RET 4` bodies, one dword argument each: the id of the object
    // leaving the system (IBehaviorManager::OnEvent's loop over every entry) and the manager's
    // event, handed on unchanged.
    virtual void OnObjectLeftSystem(unsigned int leftID) { (void)leftID; }
    virtual void OnEvent(BehaviorManagerEvent const* event) { (void)event; }
    // 23 +0x5C. LAB_062c2f50, `AND byte ptr [ECX+0x28],0xfd; RET` -- clears the +0x28 bit
    // slot 10's derived override sets. All 21 Behavior vtables point here; no subclass
    // overrides it.
    virtual void CancelNotify();
    virtual IObjRW const* GetTarget() { return nullptr; }                   // 24 +0x60
    // 25 +0x64. Retail body 0629ba10, `XOR AL,AL; RET 4`: returns false, pops one dword.
    virtual bool Slot25(void* arg) { (void)arg; return false; }
    // 26 +0x68. Retail body 06325390, `XOR EAX,EAX; RET` (the same ICF body as slot 24, so
    // typed after it).
    virtual IObjRW* GetDockTarget() { return nullptr; }

    // FUN_062d2020 (RET 4), `Behavior::Behavior(int)`, which every derived constructor calls
    // first: the stores listed with the data block below, in retail order.
    explicit CBehavior(int inTypeID);

    CBehavior(CBehavior const&) = delete;
    CBehavior& operator=(CBehavior const&) = delete;

    // FUN_062d2090, non-virtual, thiscall, RET 0xc, called by the slot-1 SetContext
    // overrides: Owner && Sys required, else false; then m_OwnerContext = Owner,
    // OwnerId = Owner->get_id(), m_SysMgr = Sys, m_BehaviorMgr = Manager, true.
    bool BindContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys);

    // FUN_062d21d0, non-virtual, thiscall: forwards both stack arguments to the manager's
    // PathfindManager::SetAvoidanceAllowed (FUN_062dd3d0) via [[this+0x20]+0xc]: Value (low byte)
    // goes to the pathfinder's two obstacle-avoidance latches selected by Mask (bit 0
    // m_ObstacleNudgeAllowed, bit 1 m_AvoidPointAllowed). FreeFlightBehavior passes the thrust
    // manager's m_AutoAvoidance, GotoBehavior `m_DisableAvoidance == 0`.
    void SetAvoidanceAllowed(int value, int mask);

    // ---- Behavior's own data block, +0x04..+0x29 ------------------------------------------
    // FUN_062d2020 writes +0x04 = its argument, +0x08/+0x14/+0x24/+0x18/+0x1c = 0,
    // +0x29 = 0, +0x28 &= 0xfc, the vptr (.rdata:063a02c4), +0x0c = 2, +0x10 = 1; the binder
    // FUN_062d2090 writes +0x08, +0x14, +0x20, +0x24.

    // +0x04: the behavior type id. The twenty-one factory bodies (.text:062d16d0..062d1f90)
    // pass the CBehaviorTypeDesc's Id (+0x04) to each constructor, which forwards it here.
    // Nothing in Common.dll reads it back.
    int m_TypeID;                     // +0x04
    unsigned m_OwnerID;               // +0x08, the binder's Owner->get_id()
    // +0x0c: OnEvaluateReadiness's result, stored and returned by every slot-5 override;
    // the ctor leaves 2, OnEngage 1.
    int m_Readiness;                  // +0x0c
    int m_UpdateResult;               // +0x10, OnUpdate's result; slot 9 (GetStatus) returns it
    IObjRW* m_OwnerContext;           // +0x14, the owner (binder's first argument)
    IObjDB* m_ObjectDB;               // +0x18, slot 2 (SetObjectDB)
    // +0x1c: the per-tick delta. IBehaviorManager::UpdateBehaviorTick stores its float
    // accumulator (+0xd4) here right before OnUpdate (.text:062d335d); OnEngage zeroes it.
    float m_DeltaTime;                // +0x1c
    IBehaviorManager* m_BehaviorMgr;  // +0x20, the owning manager (binder); not written by the ctor
    SystemManager* m_SysMgr;          // +0x24, the owner's SystemManager (binder)
    // +0x28: bit 0x1 is cleared by OnEngage and set by Behavior::ReleaseDirectiveTarget; bit 0x2
    // is set by the slot-10 overrides that accept a directive and cleared by CancelNotify.
    unsigned char m_StateFlags;       // +0x28 BehaviorStateFlags bits: 0x1 disengage requested, 0x2 directive accepted
    unsigned char m_Disabled;        // +0x29, only ever zeroed (ctor, OnDisengage) in retail; every slot 5 answers 3
                                    // (ineligible) while set

    void ReleaseDirectiveTarget();
};
static_assert(offsetof(CBehavior, m_TypeID) == 0x04, "Behavior::TypeId offset");
static_assert(offsetof(CBehavior, m_OwnerID) == 0x08, "Behavior::OwnerId offset");
static_assert(offsetof(CBehavior, m_Readiness) == 0x0c, "Behavior::Readiness offset");
static_assert(offsetof(CBehavior, m_UpdateResult) == 0x10, "Behavior::UpdateResult offset");
static_assert(offsetof(CBehavior, m_OwnerContext) == 0x14, "Behavior::OwnerContext offset");
static_assert(offsetof(CBehavior, m_ObjectDB) == 0x18, "Behavior::ObjectDb offset");
static_assert(offsetof(CBehavior, m_DeltaTime) == 0x1c, "Behavior::DeltaTime offset");
static_assert(offsetof(CBehavior, m_BehaviorMgr) == 0x20, "Behavior::BehaviorMgr offset");
static_assert(offsetof(CBehavior, m_SysMgr) == 0x24, "Behavior::SysMgr offset");
static_assert(offsetof(CBehavior, m_StateFlags) == 0x28, "Behavior::StateFlags offset");
static_assert(offsetof(CBehavior, m_Disabled) == 0x29, "Behavior::bDisabled offset");
static_assert(sizeof(CBehavior) == 0x2c, "Behavior size (CCruiseBehavior, which adds nothing, is 0x2c)");

// ============================================================================
// FUN_062ec520 ("is WantedId among the owner's 32 formation-follower ids") is
// FormationLeaderState::IsIDAmongOwnerFormationFollowers (SystemManager.h,
// SystemManagerFormationLeader.cpp): both callers (GotoBehavior::Update, GuideBehavior::Update)
// pass m_SysMgr+0x1364 as the receiver.
// ============================================================================
