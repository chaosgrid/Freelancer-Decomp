// GotoBehavior: the AI behavior that flies to a point, and the intermediate base of
// FreeFlightBehavior.
//
// Holds a MoveIdea, a FaceIdea, a SplineMoveIdea, a proximity watcher (ProximityWatcher) and a
// DirectiveGotoOp. The RTTI, constructor and destructor notes are below the proximity watcher.
//
// Retail: Common.dll, class GotoBehavior.

#pragma once

#include "../../../include/common_exports.h"
#include "../common_behavior.h"  // Behavior
#include "../../../include/common_pubai.h"       // pub::AI::DirectiveGotoOp
#include "../../../include/common_aisteer.h"   // ICRSplineSegment
#include "../../../include/common_goods.h"     // BaseWatcher
#include "../Ideas/common_idea.h"      // MoveIdea, FaceIdea, SplineMoveIdea

#include <cstddef>

// The 0x1c-byte proximity watcher that FUN_062c29b0 builds and FUN_062c29f0 / FUN_062c2af0 /
// FUN_062c2c70 / FUN_062c2d90 operate on (ECX = GotoBehavior+0x370, DockBehavior+0x450). A
// BaseWatcher (ctor zeroes it, dtor clears it) followed by two distances, a speed ratio and
// two flag dwords. The near/far thresholds are multiplied by cruiseSpeedRatio exactly while
// the watched object reports IObjInspect::is_cruise_active.
struct ProximityWatcher
{
    BaseWatcher watcher;    // +0x00 (Watchable* + chain link)
    float nearDistance;     // +0x08 near threshold. Ctor zeroes as a raw dword.
    float farDistance;      // +0x0c far threshold. Ctor zeroes as a raw dword.
    float cruiseSpeedRatio; // +0x10 cruise multiplier. Not ctor-zeroed.
    unsigned zoneFlags;     // +0x14 ProxWatcherZone bits, recomputed by ProxWatcherRecomputeZoneFlags (FUN_062c2af0)
    unsigned savedFlags18;  // +0x18 previous-tick snapshot of ZoneFlags
};
static_assert(offsetof(ProximityWatcher, nearDistance) == 0x08, "FProximityWatcher::NearDistance offset");
static_assert(offsetof(ProximityWatcher, farDistance) == 0x0c, "FProximityWatcher::FarDistance offset");
static_assert(offsetof(ProximityWatcher, cruiseSpeedRatio) == 0x10, "FProximityWatcher::CruiseSpeedRatio offset");
static_assert(offsetof(ProximityWatcher, zoneFlags) == 0x14, "FProximityWatcher::ZoneFlags offset");
static_assert(offsetof(ProximityWatcher, savedFlags18) == 0x18, "FProximityWatcher::SavedFlags18 offset");
static_assert(sizeof(ProximityWatcher) == 0x1c, "FProximityWatcher size");

// ============================================================================
// GotoBehavior -- AI "fly to a point" state machine, intermediate base of
// FreeFlightBehavior (Behavior family)
// ============================================================================
//
// RTTI: TypeDescriptor .data:0x063ebe3c ".?AVGotoBehavior@@", the middle entry of
// FreeFlightBehavior's BaseClassArray (0x063a8d54): FreeFlightBehavior : GotoBehavior :
// Behavior. Own vtable .rdata:0x063a2284; FreeFlightBehavior's (0x0639f5dc) differs only in
// slots 0/3/4/6/10/15.
//
// Constructor FUN_062fd620: FUN_062d2020, then
//   +0x2c  FUN_062d4e60  MoveIdea       (0x78 bytes)
//   +0xa4  FUN_062d6750  FaceIdea       (0xc0 bytes)
//   +0x164 FUN_062d9bf0  SplineMoveIdea (0x174 bytes, ends +0x2d8)
// then zeroes m_Watcher310, builds the ICRSplineSegment at +0x318, the proximity watcher at
// +0x370 (FUN_062c29b0, zeroes 4 dwords) and the DirectiveGotoOp at +0x38c (ends +0x3fc,
// operator_new(0x3fc) at every allocation site), installs the vptr (PTR_FUN_063a2284) and
// sets the own fields +0x2d8..+0x36c. The `CMP [this+0x310],0` that follows is always taken
// (dead, as in LootBehavior).
//
// Destructor FUN_062fd7a0 (called by the thunk FUN_062fd780; FreeFlightBehavior's
// FUN_062c6df0 is a copy): set_pointer(nullptr) on +0x370, +0x310, +0x204
// (m_SplineMove.Face.Watcher), +0x18c (m_SplineMove.Move.Watcher), +0xb8 (Face.Watcher),
// +0x40 (Move.Watcher), then FUN_062d2080.
// ============================================================================

class CGotoBehavior : public CBehavior  // retail: GotoBehavior
{
public:
    // Retail's ctor argument is the behavior type id (2, "Goto"), forwarded to Behavior's ctor.
    explicit CGotoBehavior(int inTypeID);
    ~CGotoBehavior() override;

    // ------------------------------------------------------------------
    // Vtable (.rdata:0x063a2284, 27 slots, COL [-4] 063a2280 -> 063a9f94). Own slots versus
    // Behavior::`vftable' 063a02c4: 0, 1, 3, 4, 5, 6, 7, 10, 11, 12, 13, 14, 18, 21, 24 (the
    // rest are Behavior's ICF-folded entries):
    //   0 ~GotoBehavior (062fd780 / 062fd7a0)   1 SetContext 062fd890   3 OnEngage 062fd920
    //   4 OnDisengage 062fd9c0   5 OnEvaluateReadiness 062fda20   6 evaluate 062fda60   7 OnUpdate -> Update 062fdb80
    //  10 OnApplyDirective 062fe670  11 AllowUserSteering 0627a710  12 SetDirection 062fe970
    //  13 set_throttle 062feae0  14 SetCruise 062feb00  18 BrakeReverse 062feb60
    //  21 OnObjectLeftSystem 062c6d30  24 get_target 062c6db0
    // FreeFlightBehavior (0639f5dc) replaces 0/3/4/6/10 and adds 15; see its header.
    // ------------------------------------------------------------------

public:
    // ------------------------------------------------------------------
    // Fields, ascending offset; retail size exactly 0x3fc.
    // ------------------------------------------------------------------

    CMoveIdea m_Move;               // +0x2c, ends +0xa4 (watcher at +0x40)
    CFaceIdea m_Face;               // +0xa4, ends +0x164 (watcher at +0xb8)
    CSplineMoveIdea m_SplineMove;        // +0x164, ends +0x2d8 (watchers at +0x18c / +0x204)

    // +0x2d8..+0x2e0: the steering triple SetDirection (FUN_062fe970) writes -- -Dir.y and
    // -Dir.x scaled by 1/turn-sensitivity and clamped to [-1,1], then -Dir.z
    // (FSTP dword at .text:062fe9cb/062fe9de/062feaca).
    Vector m_SteerAxis;             // +0x2d8. Zeroed by ctor.
    // +0x2e4: a throttle. set_throttle (LAB_062feae0) stores its float argument here and
    // SetCruise / OnEngage copy m_MaxThrottle into it.
    float m_UserThrottle;                // +0x2e4. Zeroed by ctor.
    unsigned char m_UserCruise;      // +0x2e8. SetCruise() state (FreeFlight OnEngage: owner's is_cruise_active);
                                    // player cruises only while set
    unsigned char m_UserEngineOn;     // +0x2e9. Ctor 1. EngageEngine() state; a player goto with it clear switches the
                                     // engine off
    unsigned char m_SteerAxisSet;      // +0x2ea. SetDirection() set path: Update faces m_SteerAxis and moves along the
                                      // own heading
    unsigned char m_Flag2eb;             // +0x2eb. Ctor 0, set_throttle() and FreeFlightBehavior's ctor set 1; no reader
    unsigned char m_BrakeReverse;        // +0x2ec. BrakeReverse() state (FreeFlight OnEngage: owner throttle < 0);
                                        // player goto then reverses
    unsigned char Pad2ed[0x2f0 - 0x2ed]; // unconfirmed span
    float m_Field2f0;               // +0x2f0. Set to 1.5f by ctor (0x3fc00000); no reader
    int m_GotoKind;                  // +0x2f4. Set to 3 by ctor. OnApplyDirective mirrors m_GotoOp's
                                   // m_GotoKind (0/1/2) into it.
    // +0x2f8: lead point. OnApplyDirective's spline case copies Spline.m_P2 here (.text:062fe750-062fe763);
    // Update mirrors other points into it. Not written by the ctor (value-initialised here).
    Vector m_ActiveTargetPos;
    // +0x304..+0x30c: the goto destination point. OnApplyDirective's case 1 copies m_GotoOp.Destination
    // here (.text:062fe76b-062fe783); FreeFlightBehavior::OnEngage sets all three to 1e6f.
    // The ctor zeroes them.
    Vector m_Destination;
    BaseWatcher m_Watcher310;      // +0x310 (8 bytes, ends +0x318). Zeroed by ctor;
                                  // unwatched via set(nullptr) by the real destructor.
    ICRSplineSegment m_Spline;    // +0x318 (ends +0x358). Real, already-ported type
                                  // (common_aisteer.h).
    float m_ArrivalRange;             // +0x358. Set to 200.0f by ctor (retail: 0x43480000).
    float m_MaxSpeed;               // +0x35c. Set to -1.0f by ctor (retail: 0xbf800000); OnApplyDirective: m_GotoOp.m_MaxSpeed.
    float m_MaxThrottle;                // +0x360. Set to 1.0f by ctor (retail: 0x3f800000).
    // +0x364: Update()'s "far enough to cruise" byte -- written only at .text:062fe237 as
    // (clearance > 1750.0f) while m_CruiseRangePending is set, read at 062fe26e / 062fe27a. Not written by
    // retail's ctor (value-initialised here).
    unsigned char m_FarEnoughToCruise; // +0x364. Update: (clearance > 1750.0f) taken once per goto; the cruise wish when
                                      // not forced
    unsigned char m_CruiseRangePending; // +0x365. Ctor/OnEngage 1: Update takes the 1750.0f cruise-range test once, then
                                       // clears it
    unsigned char m_FlyThrough;          // +0x366. Zeroed by ctor. OnApplyDirective: m_GotoOp.m_FlyThrough.
    unsigned char m_Flag367;          // +0x367. SetContext 1, OnApplyDirective m_GotoOp.m_Field59; only forwarded to
                                    // MoveIdea::m_Field58 (no reader)
    unsigned char m_Cruising;       // +0x368. Move runs in cruise mode; Update switches MoveIdea mode when bCruise
                                   // differs
    unsigned char m_Flag369;          // +0x369. Zeroed by ctor and OnEngage; no reader
    unsigned char m_GotoCruise;     // +0x36a. Zeroed by ctor; m_GotoOp.m_GotoCruise, forces cruise on.
    unsigned char m_GotoNoCruise;   // +0x36b. Zeroed by ctor; m_GotoOp.m_GotoNoCruise, forces cruise off.
    unsigned char m_WaitForFace;         // +0x36c. Ctor/OnEngage 1; DockBehavior clears it on its pilot. While clear the
                                        // face counts as done
    unsigned char Pad36d[0x370 - 0x36d]; // unconfirmed span

    // +0x370 (ends +0x38c): the same 0x1c-byte proximity watcher DockBehavior embeds at +0x450
    // (ProximityWatcher): built by the shared FUN_062c29b0, and Update calls
    // FUN_062c2af0 / FUN_062c2c70 / FUN_062c2d90 on this+0x370 (.text:062fe0dd ...).
    // TODO: these six members are an ProximityWatcher laid out member by member; make them one.
    BaseWatcher m_Watcher370;        // +0x370 (ends +0x378). Struct-relative +0x00.
    float m_ProxNearDistance;        // +0x378. Struct +0x08. Zeroed by the shared ctor; near
                                   // threshold.
    float m_ProxFarDistance;         // +0x37c. Struct +0x0c. Zeroed by the shared ctor; far
                                   // threshold.
    float m_ProxCruiseSpeedRatio;    // +0x380. Struct +0x10. Written by ProxWatcherInit
                                   // (FUN_062c29f0); not zeroed by the shared ctor.
    unsigned m_ProxZoneFlags;        // +0x384. Struct +0x14: ProxWatcherZone bits recomputed by FUN_062c2af0;
                                   // PROX_ZONE_NEAR gates arrival
    unsigned m_SavedFlags388;        // +0x388. Struct +0x18. Previous-tick snapshot of m_ProxZoneFlags.
    pub::AI::CDirectiveGotoOp m_GotoOp; // +0x38c (ends +0x3fc).

    // ------------------------------------------------------------------
    // Methods
    // ------------------------------------------------------------------

    // Slot 7 body, .text:062fdb80 (796 instructions). Returns the tri-state result (1/2/3)
    // also stored in m_UpdateResult. See common_gotobehavior.cpp.
    int Update();

    // Slot 7: IBehaviorManager::UpdateBehaviorTick dispatches through vtable +0x1c.
    int OnUpdate() override { return Update(); }

    // ---- Retail's own slots of .rdata:063a2284 (bodies in common_gotobehavior.cpp).
    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys) override;   //  1 LAB_062fd890 (RET 0xc)
    void OnEngage() override;                                             //  3 FUN_062fd920
    void OnDisengage() override;                                             //  4 FUN_062fd9c0
    int OnEvaluateReadiness(float value) override;                                   //  5 LAB_062fda20 (RET 4)
    EvaluateResult Evaluate(unsigned int context) override;            //  6 LAB_062fda60 (RET 4)
    // 10 LAB_062fe670 (RET 4): applies a pub::AI::DirectiveGotoOp (0x70 bytes, copied into
    // m_GotoOp) and dispatches on its m_GotoKind.
    bool OnApplyDirective(void* directiveOp) override;
    // FUN_062fe940 (thiscall, RET 4), not virtual: `REP MOVSD` of 0x1c dwords from m_GotoOp into
    // *Out, then `(StateFlags >> 1) & 1`. Sole caller FleeBehavior's perform (.text:062c748f).
    bool CopyGotoOp(pub::AI::CDirectiveGotoOp* out) const;
    bool AllowUserSteering() override { return true; }                            // 11 0627a710 `MOV AL,1; RET`
    void SetDirection(Vector const& dir) override;                    // 12 FUN_062fe970 (RET 4)
    void SetThrottle(float throttle) override;                        // 13 LAB_062feae0 (RET 4)
    void SetCruise(bool on) override;                                // 14 LAB_062feb00 (RET 4)
    void BrakeReverse(bool on) override;                             // 18 LAB_062feb60 (RET 4)
    void OnObjectLeftSystem(void* arg) override;                                   // 21 FUN_062c6d30 (RET 4)
    IObjRW const* GetTarget() override;                               // 24 LAB_062c6db0
};

static_assert(offsetof(CGotoBehavior, m_Move) == 0x2c, "CGotoBehavior::Move offset");
static_assert(offsetof(CGotoBehavior, m_Face) == 0xa4, "CGotoBehavior::Face offset");
static_assert(offsetof(CGotoBehavior, m_SplineMove) == 0x164, "CGotoBehavior::SplineMove offset");
static_assert(offsetof(CGotoBehavior, m_SteerAxis) == 0x2d8, "CGotoBehavior::SteerAxis offset");
static_assert(offsetof(CGotoBehavior, m_UserThrottle) == 0x2e4, "CGotoBehavior::UserThrottle offset");
static_assert(offsetof(CGotoBehavior, m_UserCruise) == 0x2e8, "CGotoBehavior::bUserCruise offset");
static_assert(offsetof(CGotoBehavior, m_UserEngineOn) == 0x2e9, "CGotoBehavior::bUserEngineOn offset");
static_assert(offsetof(CGotoBehavior, m_SteerAxisSet) == 0x2ea, "CGotoBehavior::bSteerAxisSet offset");
static_assert(offsetof(CGotoBehavior, m_Flag2eb) == 0x2eb, "CGotoBehavior::Flag2eb offset");
static_assert(offsetof(CGotoBehavior, m_BrakeReverse) == 0x2ec, "CGotoBehavior::bBrakeReverse offset");
static_assert(offsetof(CGotoBehavior, m_Field2f0) == 0x2f0, "CGotoBehavior::Field2f0 offset");
static_assert(offsetof(CGotoBehavior, m_GotoKind) == 0x2f4, "CGotoBehavior::GotoKind offset");
static_assert(offsetof(CGotoBehavior, m_ActiveTargetPos) == 0x2f8, "CGotoBehavior::ActiveTargetPos offset");
static_assert(offsetof(CGotoBehavior, m_Destination) == 0x304, "CGotoBehavior::Destination offset");
static_assert(offsetof(CGotoBehavior, m_Flag367) == 0x367, "CGotoBehavior::Flag367 offset");
static_assert(offsetof(CGotoBehavior, m_Watcher310) == 0x310, "CGotoBehavior::Watcher310 offset");
static_assert(offsetof(CGotoBehavior, m_Spline) == 0x318, "CGotoBehavior::Spline offset");
static_assert(offsetof(CGotoBehavior, m_ArrivalRange) == 0x358, "CGotoBehavior::ArrivalRange offset");
static_assert(offsetof(CGotoBehavior, m_MaxSpeed) == 0x35c, "CGotoBehavior::MaxSpeed offset");
static_assert(offsetof(CGotoBehavior, m_MaxThrottle) == 0x360, "CGotoBehavior::MaxThrottle offset");
static_assert(offsetof(CGotoBehavior, m_FarEnoughToCruise) == 0x364, "CGotoBehavior::bFarEnoughToCruise offset");
static_assert(offsetof(CGotoBehavior, m_CruiseRangePending) == 0x365, "CGotoBehavior::bCruiseRangePending offset");
static_assert(offsetof(CGotoBehavior, m_FlyThrough) == 0x366, "CGotoBehavior::bFlyThrough offset");
static_assert(offsetof(CGotoBehavior, m_Cruising) == 0x368, "CGotoBehavior::bCruising offset");
static_assert(offsetof(CGotoBehavior, m_Flag369) == 0x369, "CGotoBehavior::Flag369 offset");
static_assert(offsetof(CGotoBehavior, m_GotoCruise) == 0x36a, "CGotoBehavior::bGotoCruise offset");
static_assert(offsetof(CGotoBehavior, m_GotoNoCruise) == 0x36b, "CGotoBehavior::bGotoNoCruise offset");
static_assert(offsetof(CGotoBehavior, m_WaitForFace) == 0x36c, "CGotoBehavior::bWaitForFace offset");
static_assert(offsetof(CGotoBehavior, m_Watcher370) == 0x370, "CGotoBehavior::Watcher370 offset");
static_assert(offsetof(CGotoBehavior, m_ProxNearDistance) == 0x378, "CGotoBehavior::ProxNearDistance offset");
static_assert(offsetof(CGotoBehavior, m_ProxFarDistance) == 0x37c, "CGotoBehavior::ProxFarDistance offset");
static_assert(offsetof(CGotoBehavior, m_ProxCruiseSpeedRatio) == 0x380, "CGotoBehavior::ProxCruiseSpeedRatio offset");
static_assert(offsetof(CGotoBehavior, m_ProxZoneFlags) == 0x384, "CGotoBehavior::ProxZoneFlags offset (== Watcher370 + 0x14, the DockProximityWatcher::Flags14 slot read at .text:062fe1c4)");
static_assert(offsetof(CGotoBehavior, m_SavedFlags388) == 0x388, "CGotoBehavior::SavedFlags388 offset");
static_assert(offsetof(CGotoBehavior, m_GotoOp) == 0x38c, "CGotoBehavior::GotoOp offset");
static_assert(sizeof(CGotoBehavior) == 0x3fc, "CGotoBehavior size == retail operator_new(0x3fc)");

// ============================================================================
// The shared 0x1c-byte proximity watcher's methods (ProximityWatcher), called on both
// GotoBehavior+0x370 and DockBehavior+0x450.
// TODO: make these member functions.
// ============================================================================

// The proximity watcher's zone flags (struct +0x14, ProximityWatcher::ZoneFlags; +0x18 holds
// last tick's copy), set by ProxWatcherRecomputeZoneFlags (FUN_062c2af0).
enum ProxWatcherZone
{
    PROX_ZONE_OVERLAP = 0x1,   // the intercept clearance of the reference point exceeds its distance to the watched object
    PROX_ZONE_NEAR = 0x2,      // intercept clearance within the near limit (minus the 50.0f hysteresis band)
    PROX_ZONE_FAR = 0x4,       // intercept clearance within the far limit; its entry / exit raise tether events 2 / 3
};

// FUN_062c29f0 (RET 0x14). Re-arms the watcher:
// +0x08 = Near, +0x0c = Far, watch Target (Target+8, deduplicated), clear +0x14/+0x18; then,
// when something is watched, +0x10 = CruiseRatio if it is > 0.0, else own ship's
// get_speed(1.0f, cruise) / Target's get_speed(1.0f, engine), clamped up to 1.0f.
// `SysMgr` is the SystemManager whose +0x08 Watcher names the own ship. GotoBehavior's
// OnApplyDirective calls it; DockBehavior::OnApplyDirective inlines the same sequence.
void ProxWatcherInit(ProximityWatcher* watcher, SystemManager* sysMgr, void* target, float nearValue, float farValue,
                     float cruiseRatio);

// FUN_062c2af0. Recomputes the +0x14 zone flags for this tick. `SysMgr` is the Behavior
// family's SysMgr; retail only ever uses `SysMgr + 0x14FC`, the
// AI steering element common_aisteer.h's GetSignedRadialClearanceToPoint /
// GetInterceptClearanceOfIface operate on. `RefPoint` is the world point the
// zones are measured against (GotoBehavior passes &this->m_ActiveTargetPos).
void ProxWatcherRecomputeZoneFlags(ProximityWatcher* watcher, SystemManager* sysMgr, Vector const& refPoint);

// FUN_062c2c70. Returns a
// speed cap: the lesser of the zone-derived speed and the owner's own
// IObjInspect::get_speed(SelectorValue-or-1.0f, Selector). `OwnerContext` is
// the Behavior family's OwnerContext, `SysMgr` its SysMgr.
// Retail returns 0.0f when nothing is watched. The result is left unrounded in ST0
// (DockBehavior::AdvancePreamble FCOMPs it directly at .text:062c489d), hence double.
double ProxWatcherComputeSpeedCap(ProximityWatcher* watcher, IObjRW* ownerContext, SystemManager* sysMgr,
                                  int selector, float selectorValue);

// FUN_062c2d90. Compares
// this tick's +0x14 flags against the +0x18 snapshot and, on one of three
// recognised transitions, raises notification code 1/2/3 through the behavior
// manager's own dispatcher (FUN_062d2a10). Does nothing otherwise.
void ProxWatcherNotifyZoneChange(ProximityWatcher* watcher, SystemManager* sysMgr, IBehaviorManager* behaviorMgr,
                                            Vector const& refPoint);

// ============================================================================
// The formation-follower envelope, filled by FUN_062ebf50 (RET 4):
//   `bool __thiscall FUN_062ebf50(This, Envelope* Out)`
// Ghidra's unaff_retaddr is the Out argument. Callers .text:062c4839, 062d9d5e, 062fe2eb.
// `This` is the SystemManager+0x1364 block (FormationLeaderState): +0x08 is the owning
// SystemManager, +0x1C..+0x9C its 32-entry IObjRW* follower array, +0x9C/+0xA0 the two angle
// thresholds (0.1f / 0.2f).
//
// The out-struct's fields:
//   +0x00 Speed            -- get_speed(...) directly on the fallback path
//   +0x04 Throttle         -- get_projected_throttle(Speed, Type) (slot 0xD4)
//   +0x08 angularSpeed     -- folded from get_angular_speed_XY (slot 0xF0)
//   +0x0C angularThrottle  -- get_projected_axis_throttle_XY(...) (slot 0xF8)
//   +0x10 cruiseAllowed   -- one byte. Retail sets it to 1 up front, and on the
//                             non-cruise path rewrites it to
//                             `MaxProjection < 20.0f && MinAlignCos > 0.99`; its
//                             only reader, GotoBehavior::Update, drops cruise on 0.
// Callers zero only the first four dwords before the call and let the callee
// write the byte; GotoBehavior::Update reads +0x04/+0x08/+0x10, FUN_062c47f0
// reads +0x00/+0x08, SplineMoveIdea::Update (LAB_062d9d00) reads +0x04 twice.
// TODO: its natural home is common_systemmanager.h, next to FormationLeaderState.
// ============================================================================
struct FormationFollowerEnvelope
{
    float speed;                 // +0x00
    float throttle;              // +0x04
    float angularSpeed;          // +0x08
    float angularThrottle;       // +0x0c
    unsigned char cruiseAllowed; // +0x10  FUN_062ebf50 writes it, GotoBehavior::Update reads it
};

static_assert(offsetof(FormationFollowerEnvelope, speed) == 0x00, "FormationFollowerEnvelope::Speed offset");
static_assert(offsetof(FormationFollowerEnvelope, throttle) == 0x04, "FormationFollowerEnvelope::Throttle offset");
static_assert(offsetof(FormationFollowerEnvelope, angularSpeed) == 0x08, "FormationFollowerEnvelope::AngularSpeed offset");
static_assert(offsetof(FormationFollowerEnvelope, angularThrottle) == 0x0c, "FormationFollowerEnvelope::AngularThrottle offset");
static_assert(offsetof(FormationFollowerEnvelope, cruiseAllowed) == 0x10, "FormationFollowerEnvelope::bCruiseAllowed offset");
static_assert(sizeof(FormationFollowerEnvelope) == 0x14, "FormationFollowerEnvelope is four floats plus a byte, 4-aligned");

// The envelope's producer, FUN_062ebf50, is
// FormationLeaderState::ComputeFormationFollowerEnvelope (common_systemmanager.h);
// its definition stays in common_gotobehavior.cpp next to its file-local helpers.
