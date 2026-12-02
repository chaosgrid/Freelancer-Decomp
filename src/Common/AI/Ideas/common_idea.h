// The AI "idea" classes of Common.dll: BaseIdea and its subclasses MoveIdea, FaceIdea, StopIdea,
// MatchThrottle2Idea, SplineMoveIdea, AfterburnerIdea, IdleIdea, DodgeIdea, BreakAwayIdea and
// DodgeMissileIdea.
//
// Every Behavior (common_behavior.h) embeds ideas as its low-level execution primitives (MoveIdea
// drives toward a point, FaceIdea orients, ...). The vtable-to-class map, the BaseIdea slots and
// the layout notes are below the includes.
//
// Retail: Common.dll, class BaseIdea and its subclasses.

#pragma once

#include "../../../include/common_exports.h"
#include "../../../include/common_csys.h"      // Matrix (FaceIdea::SetBasis's 9-dword REP MOVSD source)
#include "../../../include/common_goods.h"     // BaseWatcher
#include "../../../include/common_ini.h"       // Vector (MoveIdea::Position / MoveIdea::Direction)

#include <cstddef>

// Forward declaration only -- SplineMoveIdea::Spline is a POINTER, so the full
// definition (common_aisteer.h) is not needed here and including it would pull
// a much heavier header into every Idea consumer. COMMON_API is repeated so the
// declaration matches common_aisteer.h's own `struct COMMON_API ICRSplineSegment`
// exactly, whichever header a translation unit happens to see first.
struct COMMON_API ICRSplineSegment;
class SystemManager;    // BaseIdea::Handle (pointer only)
struct IObjRW;          // BaseIdea::Object (pointer only)
class IBehaviorManager; // BaseIdea::Context (pointer only)

// ============================================================================
// BaseIdea family -- RTTI-identified AI "Idea" decision-object hierarchy.
// ============================================================================
//
// The Idea objects every Behavior subclass embeds as its low-level execution
// primitives (MoveIdea drives toward a point, FaceIdea orients, ...). All are
// single-inheritance children of BaseIdea (mdisp 0) except DodgeIdea /
// BreakAwayIdea, which also inherit DirectionPicker (mdisp 0x14).
//
// Vtable -> class map (each table six slots, COL at [-4]):
//   .rdata:063a0410  COL 063a9970  BaseIdea           (abstract; slot 0 is the
//                                                      pure-call stub 06391fb0)
//   .rdata:063a042c  COL 063a9a00  MoveIdea           ctor FUN_062d4e60
//   .rdata:063a0448  COL 063a99b8  StopIdea           (also installed inline at
//                                                      MoveIdea+0x64)
//   .rdata:063a047c  COL 063a9a48  MatchThrottle2Idea ctor FUN_062d5aa0
//   .rdata:063a04ac  COL 063a9a90  FaceIdea           ctor FUN_062d6750
//   .rdata:063a04c8  COL 063a9af4  DodgeIdea          (+ DirectionPicker base)
//   .rdata:063a04f8  COL 063a9b40  BreakAwayIdea      (+ DirectionPicker base)
//   .rdata:063a0524  COL 063a9b88  DodgeMissileIdea
//   .rdata:063a054c  COL 063a9bd0  IdleIdea
//   .rdata:063a0568  COL 063a9c18  SplineMoveIdea     ctor FUN_062d9bf0
//   .rdata:063a0584  COL 063a9c60  AfterburnerIdea    ctor FUN_062da500
//
// BaseIdea slots (no destructor slot: Ideas are always embedded by value, so
// BaseIdea declares no virtual destructor):
//   0 SetContext(void*,void*,void*)->bool  shared default LAB_062d7920, used by
//     IdleIdea/AfterburnerIdea/DodgeIdea/BreakAwayIdea/DodgeMissileIdea;
//     StopIdea/MoveIdea/FaceIdea override it.
//   1 Update(float)->int                    always overridden.
//   2 SyncCruise(float)                     see below.
//   3 GetKind()->short                      `MOV AX,<k>; RET` (Move 6, Face 0x10, Stop 2).
//   4 Commit()                              thiscall, no args; real logic in MoveIdea
//     (LAB_062d56b0) / FaceIdea (LAB_062d74e0), ICF no-op in StopIdea.
//   5 Slot5(void*,void*)                    see below.
//
// BaseIdea's own data is +0x04..+0x10 (size 0x14): AfterburnerIdea's ctor and
// MoveIdea's embedded StopIdea stop at +0x11. The BaseWatcher at +0x14 is
// MoveIdea's / FaceIdea's own first field.
// ============================================================================

class CBaseIdea  // retail: BaseIdea
{
public:
    CBaseIdea();

    // Slot 0, LAB_062d7920: false if InObject or InHandle is null; else stores
    // Handle/Context/Object, sets Attached = 1 and returns true.
    virtual bool SetContext(IObjRW* inObject, SystemManager* inHandle, IBehaviorManager* inContext);

    // Slot 1.
    virtual int Update(float deltaTime) = 0;

    // Slot 2. Every table but MatchThrottle2Idea's (LAB_062d5bf0) holds
    // .text:062ed730, a bare `RET 4`. The one caller found, TrailBehavior slot 8
    // (.text:062caa4a), pushes the behavior's DeltaTime. Retail has no name for it.
    virtual void SyncCruise(float deltaTime) { (void)deltaTime; }

    // Slot 3. Kind tag.
    virtual short GetKind() const = 0;

    // Slot 4. No arguments.
    virtual void Commit() = 0;

    // Slot 5. All eleven tables hold .text:0632c0c0, `XOR AL,AL; RET 8`. No caller
    // found; retail has no name for it.
    virtual bool Slot5(void* arg1, void* arg2) { (void)arg1; (void)arg2; return false; }

    // FUN_062d4e50, thiscall, RET 4: `MOV EAX,[ECX+0xc];
    // MOV ECX,[EAX+0xc]; MOV [ECX+0x64],arg` -- Context is the IBehaviorManager, its +0x0C
    // the PathfindManager, whose m_AvoidExcludeID receives the id. No null tests. Called on the
    // MoveIdea members of DockBehavior (.text:062c3822/062c3834), BuzzBehavior
    // (FUN_062c6170) and StrafeBehavior (FUN_062ca310). Retail name unknown.
    void PublishTargetID(unsigned int id);

    IObjRW* m_Object;            // +0x04. SetContext()'s 1st arg (ctor-zeroed).
    SystemManager* m_Handle;      // +0x08. SetContext()'s 2nd arg (ctor-zeroed): the owner's
                                // SystemManager, the behaviors' +0x24 m_SysMgr.
    IBehaviorManager* m_Context;    // +0x0c. SetContext()'s 3rd arg. Retail's ctors leave it
                                   // uninitialized; the port zeroes it.
    unsigned char m_Attached;         // +0x10. Ctor-zeroed; SetContext() sets 1
                                     // on success.
    unsigned char Pad11[3];          // +0x11, alignment only.
};
static_assert(offsetof(CBaseIdea, m_Object) == 0x04, "CBaseIdea::Object offset");
static_assert(offsetof(CBaseIdea, m_Handle) == 0x08, "CBaseIdea::Handle offset");
static_assert(offsetof(CBaseIdea, m_Context) == 0x0c, "CBaseIdea::Context offset");
static_assert(offsetof(CBaseIdea, m_Attached) == 0x10, "CBaseIdea::Attached offset");
static_assert(sizeof(CBaseIdea) == 0x14, "CBaseIdea size (own data ends at +0x14 -- see class comment)");

// ============================================================================
// StopIdea : public BaseIdea -- Common.dll RTTI name ".?AVStopIdea@@".
// ============================================================================
// No fields beyond BaseIdea (MoveIdea embeds one at +0x64, ending at +0x78).
// Slot 0 LAB_062d76a0 `MOV AL,1; RET 0xc` (ICF-shared with NullBehavior::SetContext);
// slot 3 LAB_062da560 returns 2; slot 4 is an ICF-folded no-op.
// ============================================================================
class CStopIdea : public CBaseIdea  // retail: StopIdea
{
public:
    CStopIdea();

    // Slot 0: returns true, touches nothing.
    bool SetContext(IObjRW* inObject, SystemManager* inHandle, IBehaviorManager* inContext) override;

    // Slot 1, LAB_0632b010 (`XOR EAX,EAX; RET 4`, ICF-folded): returns 0.
    int Update(float deltaTime) override;

    short GetKind() const override { return 2; }

    void Commit() override {}
};

// ============================================================================
// AfterburnerIdea : public BaseIdea -- Common.dll RTTI name
// ".?AVAfterburnerIdea@@". Ctor FUN_062da500 zeroes BaseIdea's span only (no own
// fields); also embedded as DockBehavior::GotoDirectiveHandle::Idea.
// Slot 0 is BaseIdea's default; slot 3 (LAB_062da560) is StopIdea's, returning 2.
// ============================================================================
class CAfterburnerIdea : public CBaseIdea  // retail: AfterburnerIdea
{
public:
    CAfterburnerIdea();

    // Slot 1, FUN_062da520: Object null -> 3; else SetThrustersActive(true) and
    // SetThrottle(1.0f, 0) on Handle->Thrust; returns 0.
    int Update(float deltaTime) override;

    short GetKind() const override { return 2; }

    // Slot 4, LAB_062da570: SetThrustersActive(false). No Handle null test (retail).
    void Commit() override;
};

// ============================================================================
// IdleIdea : public BaseIdea -- RTTI COL 063a9bd0 at [vtable-4] of .rdata:063a054c
// (see the table at the head of this header). Ctor FUN_062d9b10: zeroes
// BaseIdea's +0x04/+0x08/+0x10 and installs 063a054c -- no fields of its own (0x14 bytes).
// Embedded at IdleBehavior+0x2c and DelayBehavior+0x2c (FUN_062d0a10). Vtable:
//   0 LAB_062d7920 BaseIdea::SetContext      1 LAB_062d9b30 Update (below)
//   2 062ed730 `RET 4`                        3 LAB_062d9be0 `MOV AX,0x12; RET`
//   4 062a8920 bare `RET` (Commit)           5 0632c0c0 `XOR AL,AL; RET 8`
// ============================================================================
class CIdleIdea : public CBaseIdea  // retail: IdleIdea
{
public:
    CIdleIdea();

    // LAB_062d9b30, RET 4: Object null -> 3; else on Handle+0x18 (the
    // ThrustManager): FUN_062e89a0(0, 2), FUN_062e89a0(0, 0), FUN_062e8c20(&zero),
    // FUN_062e8ce0(&zero), FUN_062e9030(0), FUN_062e9120(0); returns 0.
    int Update(float deltaTime) override;

    // Slot 3, LAB_062d9be0: `MOV AX,0x12; RET`.
    short GetKind() const override { return 0x12; }

    // Slot 4, .text:062a8920 (ICF-folded bare RET).
    void Commit() override {}
};
static_assert(sizeof(CIdleIdea) == 0x14, "CIdleIdea adds no fields to CBaseIdea");

// MoveIdea::Mode (+0x34), selected by SetMode. Picks the thrust equipment the idea throttles
// with (SetThrottleScale: THRUST_EQUIP_ENGINE / THRUST_EQUIP_TRADELANE / THRUST_EQUIP_CRUISE) and
// which ThrustManager throttle Update drives (cruise for 2, engine for the rest).
enum MoveMode
{
    MOVE_MODE_ENGINE = 0,
    MOVE_MODE_TRADELANE = 1,
    MOVE_MODE_CRUISE = 2,
};

// MoveIdea::m_TargetKind48 (+0x48), stamped by the four target setters.
enum MoveTargetKind
{
    MOVE_TARGET_NONE = 0,
    MOVE_TARGET_OBJECT = 1,      // SetWatchObject
    MOVE_TARGET_POINT = 2,       // SetPosition
    MOVE_TARGET_DIRECTION = 3,   // SetDirection / SetDirectionFrom
};

// MoveIdea::m_StopStyle (+0x44, SetField44), the stopping-speed lookahead Update uses once the
// target is within reach (see m_StopStyle below). GotoBehavior stores `m_FlyThrough ? 2 : 0`.
enum MoveStopStyle
{
    MOVE_STOP_THROTTLE_CUT = 0,   // SetThrottle(0), lookahead FUN_062e5ab0
    MOVE_STOP_IDEA = 1,          // the embedded StopIdea, lookahead FUN_062e58f0
    MOVE_STOP_FLY_THROUGH = 2,    // no lookahead, nothing stopped
};

// ============================================================================
// MoveIdea : public BaseIdea -- ".?AVMoveIdea@@", ctor FUN_062d4e60, 0x78 bytes.
// ============================================================================
// Ctor: zeroes Watcher (+0x14), Position/Direction (+0x1c/+0x28), Mode (+0x34),
// +0x44, m_TargetKind48, m_Offset4c, +0x58, +0x5c/+0x60; +0x38 = pi, +0x3c = 200.0f,
// +0x40 = 1.0f, +0x59 = 1; builds the StopIdea at +0x64 inline (vptr 063a0448,
// rel+0x0c untouched).
//
// Slot 0, LAB_062d4f20: BaseIdea's guard and stores, then
//   .text:062d4f55 Object->get_angular_speed_XY(0.0f, 1.0f) (vt+0xf0) -> +0x60
//   .text:062d4f68 Object->get_speed(1.0f, 1)              (vt+0xd8) -> +0x5c
//   .text:062d4f83 m_EmbeddedStop.SetContext(Object, Handle, Context)
//
// Slot 1, LAB_062d4fa0 (596 instructions): the mid-body `PUSH EBX` (062d50e5) /
// `POP EBX` (062d5325) shift every later [ESP+disp] by four. Handle+0x14fc is the
// AITarget block: its (radius, centre) pair is refreshed at most once per tick
// through the gate byte Handle[0x157a] (062d4fc8/062d4fed), and its +0x84 is the
// owner's IObjInspect*. Returns 0 steering, 1 arrived (Commit() called), 2 cruise
// gate refused, 3 no Object.
//
// Slot 3, LAB_062d6540 (`MOV AX,0x6; RET`), shared with MatchThrottle2Idea's slot 3.
//
// Slot 4, LAB_062d56b0:
//   Handle->Thrust.SetNudgeDirection(zero)                       (FUN_062e8ce0)
//   if (Mode != 1 && 0 <= m_StopStyle && m_StopStyle <= 1)           (signed JL/JG)
//       SetThrottle(0.0f, 0); SetThrottle(0.0f, 2);              (FUN_062e89a0)
//   then [[Context+0xc]]+0x64 = 0 and +0x200..+0x208 = {0,0,0}.
//
// ----------------------------------------------------------------------------
// Non-virtual setters and their /OPT:ICF folds. Retail calls them by address,
// and most share an address with an unrelated class's identical method, so
// Ghidra labels the call sites with the other owner's name. Ownership comes from
// the receivers: GotoBehavior+0x2c and TrailBehavior+0x148 are MoveIdeas (their
// ctors call FUN_062d4e60 on them), and TrailBehavior's block at
// .text:062cb03a-062cb068 calls five setters in a row on EBP+0x148.
//   .text:063275f0 `MOV [ECX+0x38],EAX; RET 4`  also TextRenderContext::set_origin_h
//   .text:062a66b0 `MOV [ECX+0x3c],EAX; RET 4`  also DeviceTRC::bind_to_dc,
//                                              CAsteroidField::set_system
//   .text:062a33e0 `MOV [ECX+0x40],EAX; RET 4`  also CAsteroidCube::set_state
//   .text:062d88b0 `MOV [ECX+0x44],EAX; RET 4`  21 call sites, linker glue
//   .text:062d5a10 `MOV [ECX+0x58],AL;  RET 4`
// ============================================================================
class CMoveIdea : public CBaseIdea  // retail: MoveIdea
{
public:
    CMoveIdea();

    // Slot 0, LAB_062d4f20.
    bool SetContext(IObjRW* inObject, SystemManager* inHandle, IBehaviorManager* inContext) override;

    // Slot 1, LAB_062d4fa0. Returns 0/1/2/3 (see above).
    int Update(float deltaTime) override;

    short GetKind() const override { return 6; }

    // Slot 4, LAB_062d56b0.
    void Commit() override;

    // ---- Non-virtual setters (see the fold table above). ----

    // FUN_062d5840, RET 4. m_TargetKind48 = 2, Position = Pos, then mirrors
    // Position into the owning slot array at `[[Context+0xc]]+0x200..+0x208`.
    void SetPosition(Vector const& pos);

    // FUN_062d5890, RET 4. m_TargetKind48 = 3, Direction = Dir, then renormalizes
    // Direction in place (no zero-length guard, matching retail).
    void SetDirection(Vector const& dir);

    // FUN_062d58f0, RET 4. m_TargetKind48 = 3, Direction = -(Src+0x08, Src+0x14,
    // Src+0x20) -- a foreign object's basis-vector column -- then renormalizes.
    void SetDirectionFrom(Matrix const* src);

    // FUN_062d5760, RET 4. m_TargetKind48 = 1 and Watcher.set(Object+8) when
    // Object is non-null, else m_TargetKind48 = 0 and Watcher.set(nullptr). Then
    // mirrors the watched object's id into the slot array's +0x64 and its
    // position into +0x200..+0x208 (or zeroes both when cleared).
    void SetWatchObject(void const* object);

    // FUN_062d5980, RET 4. The Mode 0/1/2 transition machine -- see the .cpp
    // for the exact branch table. Ends with Mode = NewMode on every path.
    void SetMode(int newMode);

    // Folded at .text:063275f0 (= TextRenderContext::set_origin_h).
    // m_MaxThrustBearing = Value. Most call sites pass 0x40490fdb (pi, the ctor
    // default); DockBehavior passes 0x3eb2b8c3 at .text:062c4400.
    void SetAngle38(float value);

    // Folded at .text:062a66b0 (= DeviceTRC::bind_to_dc). m_ArrivalRange =
    // Value. Retail passes a dword straight through, so callers holding the
    // value as raw bits must reinterpret rather than convert.
    void SetRange3c(float value);

    // Folded at .text:062a33e0 (= CmnAsteroid::CAsteroidCube::set_state).
    // Throttle = Value.
    void SetScale40(float value);

    // FUN_062d5a20, RET 4. Throttle = Object->get_projected_throttle(Value, T)
    // (vt+0xd4 via FUN_062e5b70), T chosen by Mode: 0 -> 1 (Engine), 1 -> 3
    // (Tradelane), 2 -> 4 (Cruise). Retail's default arm forwards Value's raw float
    // bits as the enum; reproduced (see the .cpp).
    void SetThrottleScale(float value);

    // Folded at .text:062d88b0. m_StopStyle = Value (callers pass 0 and 2).
    void SetField44(int value);

    // Folded at .text:062d5a10. m_Field58 = the raw byte (GotoBehavior::Slot10
    // passes op+0x59 unnormalised).
    void SetField58(unsigned char value);

    // .text:062d5a70: m_KillEngineOffBearing = the raw byte. One call site,
    // .text:062c43f4, on DockBehavior's MoveIdea (EDI = ESI+0x30 at .text:062c4380).
    void SetField59(unsigned char value);

    // ---- Fields. m_Field58 has no reader in MoveIdea's code (062d4e60-062d5a80). ----
    BaseWatcher m_Watcher;        // +0x14, ends +0x1c.
    Vector m_Position;              // +0x1c, ends +0x28. Written by SetPosition()
                                   // (which also stamps m_TargetKind48 = 2) and
                                   // mirrored into the owning slot array.
    Vector m_Direction;               // +0x28, ends +0x34. Written by
                                     // SetDirection()/SetDirectionFrom() (both
                                     // stamp m_TargetKind48 = 3), always kept
                                     // normalized by those setters.
    int m_Mode;                         // +0x34. Ctor-zeroed. SetMode()'s 0/1/2
                                       // transition state; Commit() compares it
                                       // against 1.
    // +0x38. Ctor default PI (0x40490fdb); SetAngle38().
    // Update() FCOMPs BearingAngleToPoint(Object, Goal) against it (062d5422,
    // 062d55fe): strictly below -> thrust toward Goal (SetThrottle at 062d543a /
    // 062d5667); otherwise cruise is dropped (062d544e) or the throttle is cut to 0
    // and the engine switched per m_KillEngineOffBearing (062d5683-062d569f).
    float m_MaxThrustBearing;
    // +0x3c. Ctor default 200.0f; SetRange3c(). Update()
    // commits and returns 1 when the squared target distance is below its square
    // (062d50b4-062d50dc), and adds it to the stopping lookahead at 062d5340.
    float m_ArrivalRange;
    // +0x40. Ctor default 1.0f; SetScale40(), and
    // SetThrottleScale() stores get_projected_throttle into it. Update() passes it as
    // ThrustManager::SetThrottle's throttle (062d5435-062d543a cruise, 062d560b the
    // cap of the engine throttle) and scales the nudge direction by it (062d5511).
    float m_Throttle;
    // +0x44. Ctor-zeroed; SetField44(). How Update() slows down
    // once the stopping lookahead reaches the target while still moving:
    // 0 = throttle cut (SetThrottle(0), lookahead FUN_062e5ab0), 1 = m_EmbeddedStop
    // (StopIdea) Update, lookahead FUN_062e58f0; 2 (any other) = no
    // lookahead, nothing done, and Mode 2 is not dropped near the target
    // (062d51e5). Commit() zeroes both throttles only for 0..1 (062d56e4).
    int m_StopStyle;
    int m_TargetKind48;                           // +0x48. Ctor-zeroed. 0 = nothing,
                                                 // 1 = watched object, 2 = fixed point,
                                                 // 3 = direction vector -- stamped by
                                                 // the four target setters above.
    Vector m_Offset4c;                              // +0x4c, ends +0x58. Ctor-zeroed.
                                                   // An offset in the owner's frame:
                                                   // Update() rotates it into world
                                                   // space (TransformMatrix Source,
                                                   // .text:062d5023) and adds it to
                                                   // the cached nav centre.
    unsigned char m_Field58;                              // +0x58. Ctor-zeroed; SetField58() (ICF fold .text:062d5a10)
                                                        // stores Goto's +0x367 here; no reader
    // +0x59. Ctor default 1; SetField59(). Read only at 062d5692:
    // when the bearing is not below m_MaxThrustBearing, Update() calls
    // ThrustManager::SetEngineActive(m_KillEngineOffBearing == 0).
    unsigned char m_KillEngineOffBearing;
    unsigned char Pad5a[0x5c - 0x5a];                       // +0x5a, alignment only.
    float m_MaxSpeed5c;                                         // +0x5c. Ctor-zeroed;
                                                               // SetContext() fills it from
                                                               // Object->get_speed(1.0f, 1).
    float m_MaxAngularSpeedXY60;                                  // +0x60. Ctor-zeroed;
                                                                 // SetContext() fills it from
                                                                 // Object->
                                                                 // get_angular_speed_XY(0,1).
    CStopIdea m_EmbeddedStop;         // +0x64, ends +0x78.
};
static_assert(offsetof(CMoveIdea, m_Watcher) == 0x14, "CMoveIdea::Watcher offset");
static_assert(offsetof(CMoveIdea, m_Position) == 0x1c, "CMoveIdea::Position offset");
static_assert(offsetof(CMoveIdea, m_Direction) == 0x28, "CMoveIdea::Direction offset");
static_assert(offsetof(CMoveIdea, m_Mode) == 0x34, "CMoveIdea::Mode offset");
static_assert(offsetof(CMoveIdea, m_MaxThrustBearing) == 0x38, "CMoveIdea::MaxThrustBearing offset");
static_assert(offsetof(CMoveIdea, m_ArrivalRange) == 0x3c, "CMoveIdea::ArrivalRange offset");
static_assert(offsetof(CMoveIdea, m_Throttle) == 0x40, "CMoveIdea::Throttle offset");
static_assert(offsetof(CMoveIdea, m_StopStyle) == 0x44, "CMoveIdea::StopStyle offset");
static_assert(offsetof(CMoveIdea, m_TargetKind48) == 0x48, "CMoveIdea::TargetKind48 offset");
static_assert(offsetof(CMoveIdea, m_Offset4c) == 0x4c, "CMoveIdea::Offset4c offset");
static_assert(offsetof(CMoveIdea, m_Field58) == 0x58, "CMoveIdea::Field58 offset");
static_assert(offsetof(CMoveIdea, m_KillEngineOffBearing) == 0x59, "CMoveIdea::bKillEngineOffBearing offset");
static_assert(offsetof(CMoveIdea, m_MaxSpeed5c) == 0x5c, "CMoveIdea::MaxSpeed5c offset");
static_assert(offsetof(CMoveIdea, m_MaxAngularSpeedXY60) == 0x60, "CMoveIdea::MaxAngularSpeedXY60 offset");
static_assert(offsetof(CMoveIdea, m_EmbeddedStop) == 0x64, "CMoveIdea::EmbeddedStop offset");
static_assert(sizeof(CMoveIdea) == 0x78, "CMoveIdea size 0x78");

// ============================================================================
// MatchThrottle2Idea : public BaseIdea -- RTTI COL 063a9a48 at [vtable-4] of
// .rdata:063a047c names ".?AVMatchThrottle2Idea@@"; its ClassHierarchyDescriptor
// (063a9a38, numBaseClasses 2) is [MatchThrottle2Idea, BaseIdea]. Ctor FUN_062d5aa0,
// sizeof 0x5c. Embedded at TrailBehavior+0x2c and at +0x34 of the FUN_062cb2b0
// family (FollowBehavior, FormationBehavior).
//
// Its layout is not MoveIdea's: the ctor never writes +0x28, stores pi/4 as a float
// at +0x34, and nothing reads +0x48. MoveIdea's setters FUN_062d5760/5840/5890/58f0/
// 5980 are not its methods (every call site's receiver is a MoveIdea).
//
// The class matches the watched ship's throttle (and optionally its cruise and
// nudge): Update measures the distance and closing speed to the watched object,
// converts them through the owner's thrust model (IObjInspect get_projected_throttle,
// get_speed, get_time_to_accelerate, get_distance_travelled) into a throttle and
// drives the ThrustManager with it.
//
// Vtable .rdata:063a047c, six slots:
//   0 LAB_062d5b50 SetContext   1 LAB_062d5ce0 Update   2 LAB_062d5bf0 Slot2
//   3 LAB_062d6540 GetKind (6, folded with MoveIdea's)  4 LAB_062d6550 Commit
//   5 .text:0632c0c0 BaseIdea::Slot5
// Non-virtual members: FUN_062d65f0 SetWatchAndPosition, FUN_062d6670
// SetWatchAndDistance, FUN_062d6700..062d6740 the five one-store setters, and
// BaseIdea::PublishTargetID (FUN_062d4e50, called on TrailBehavior+0x2c).
// ============================================================================
class CMatchThrottle2Idea : public CBaseIdea  // retail: MatchThrottle2Idea
{
public:
    // FUN_062d5aa0 (.text:062d5aa0-062d5b48).
    CMatchThrottle2Idea();

    // Slot 0, LAB_062d5b50 (RET 0xc): rejects a null Object or Handle; otherwise
    // stores the three, Attached = 1, and seeds m_Speed4c / m_Speed50 from the
    // owner's thrust model (cruise and engine).
    bool SetContext(IObjRW* inObject, SystemManager* inHandle, IBehaviorManager* inContext) override;

    // Slot 1, LAB_062d5ce0 (RET 4, 677 instructions).
    int Update(float deltaTime) override;

    // Slot 2, LAB_062d5bf0 (RET 4, argument unread): engage or drop cruise to
    // follow the watched ship.
    void SyncCruise(float deltaTime) override;

    // Slot 3, LAB_062d6540 `MOV AX,0x6; RET` -- the same address as MoveIdea's.
    short GetKind() const override { return 6; }

    // Slot 4, LAB_062d6550 (RET 0).
    void Commit() override;

    // FUN_062d65f0 (RET 8): watch Object, aim at Point, m_Distance28 = 0, and mirror
    // the watched object's position into PathfindManager::m_CachedTargetPosition.
    void SetWatchAndPosition(void const* object, Vector const& point);

    // FUN_062d6670 (RET 8): watch Object, Position = 0, m_Distance28 = Distance, and
    // the same mirror.
    void SetWatchAndDistance(void const* object, float distance);

    // FUN_062d6700 / 062d6710 / 062d6720 / 062d6730: `MOV AL,[ESP+4]; MOV
    // [ECX+0x38+n],AL; RET 4` -- the raw argument byte is stored, not normalised
    // (FollowBehavior::Slot27 passes m_KeepThrottleOnCommit's byte through at 062cd205-062cd210).
    void SetMatchCruise(unsigned char value) { m_MatchCruise = value; }
    void SetKeepThrottleOnCommit(unsigned char value) { m_KeepThrottleOnCommit = value; }
    void SetMatchNudge(unsigned char value) { m_MatchNudge = value; }
    void SetAllowAfterburner(unsigned char value) { m_AllowAfterburner = value; }

    // FUN_062d6740: `MOV EAX,[ESP+4]; MOV [ECX+0x58],EAX; RET 4`.
    void SetCatchUpRange(float range) { m_CatchUpRange58 = range; }

    // .text:063275d0 `MOV [ECX+0x34],EAX; RET 4` (ICF-folded; one call site on this
    // class, TrailBehavior::SetContext at .text:062ca5cf with pi).
    void SetMaxBearing(float angle) { m_MaxBearing34 = angle; }

    // ---- own fields (+0x14..+0x5b) ----
    BaseWatcher m_Watcher;          // +0x14  the ship being matched
    Vector m_Position;              // +0x1c  Update: the watched centre; FUN_062d65f0: the point
    float m_Distance28;             // +0x28  standoff distance; NOT written by the ctor
    float m_Speed2c;                // +0x2c  ctor 0; Update: m_Speed4c / m_Speed50 or a travel distance
    float m_ThrottleBias30;         // +0x30  ctor 0; Update's throttle correction
    float m_MaxBearing34;           // +0x34  ctor pi/4 (0x3f490fdb)
    unsigned char m_MatchCruise;   // +0x38  ctor 1: follow the watched ship's cruise (SyncCruise, Update's
                                  // is_cruise_active query)
    unsigned char m_KeepThrottleOnCommit; // +0x39  ctor 0: Commit leaves throttle and cruise alone when set
    unsigned char m_MatchNudge;    // +0x3a  ctor 0: copy the watched ship's nudge vector
    unsigned char m_AllowAfterburner; // +0x3b  ctor 0: afterburner allowed (else SetThrustersActive(false) unless
                                     // Timers[4] is active)
    unsigned char m_AllowCatchUp;  // +0x3c  ctor 1: catch up (throttle 1.2, cruise) beyond m_CatchUpRange58
    unsigned char m_CatchingUp;    // +0x3d  catching up this tick (Update writes it); SyncCruise keeps cruise while set
    unsigned char Pad3e[2];
    float m_ClosingFloor40;         // +0x40  ctor -200.0f
    float m_ClosingBias44;          // +0x44  ctor -0.5f
    float m_Field48;                // +0x48  ctor 0.05f (0x3d4ccccd); no reader in this class's code
    float m_Speed4c;                // +0x4c  SetContext: cruise-type speed + 300
    float m_Speed50;                // +0x50  SetContext: engine-type speed + 50
    float m_ClosingWindow54;        // +0x54  ctor 5.0f
    float m_CatchUpRange58;         // +0x58  ctor 500.0f; FUN_062d6740
};
static_assert(offsetof(CMatchThrottle2Idea, m_Watcher) == 0x14, "CMatchThrottle2Idea::Watcher offset");
static_assert(offsetof(CMatchThrottle2Idea, m_Position) == 0x1c, "CMatchThrottle2Idea::Position offset");
static_assert(offsetof(CMatchThrottle2Idea, m_Distance28) == 0x28, "CMatchThrottle2Idea::Distance28 offset");
static_assert(offsetof(CMatchThrottle2Idea, m_Speed2c) == 0x2c, "CMatchThrottle2Idea::Speed2c offset");
static_assert(offsetof(CMatchThrottle2Idea, m_ThrottleBias30) == 0x30, "CMatchThrottle2Idea::ThrottleBias30 offset");
static_assert(offsetof(CMatchThrottle2Idea, m_MaxBearing34) == 0x34, "CMatchThrottle2Idea::MaxBearing34 offset");
static_assert(offsetof(CMatchThrottle2Idea, m_MatchCruise) == 0x38, "CMatchThrottle2Idea::bMatchCruise offset");
static_assert(offsetof(CMatchThrottle2Idea, m_CatchingUp) == 0x3d, "CMatchThrottle2Idea::bCatchingUp offset");
static_assert(offsetof(CMatchThrottle2Idea, m_ClosingFloor40) == 0x40, "CMatchThrottle2Idea::ClosingFloor40 offset");
static_assert(offsetof(CMatchThrottle2Idea, m_Field48) == 0x48, "CMatchThrottle2Idea::Field48 offset");
static_assert(offsetof(CMatchThrottle2Idea, m_Speed4c) == 0x4c, "CMatchThrottle2Idea::Speed4c offset");
static_assert(offsetof(CMatchThrottle2Idea, m_ClosingWindow54) == 0x54, "CMatchThrottle2Idea::ClosingWindow54 offset");
static_assert(offsetof(CMatchThrottle2Idea, m_CatchUpRange58) == 0x58, "CMatchThrottle2Idea::CatchUpRange58 offset");
static_assert(sizeof(CMatchThrottle2Idea) == 0x5c, "CMatchThrottle2Idea size (operator-new-free embed; next member at +0x5c in every owner)");

// FaceIdea::m_TargetKind (+0xa0), the aim-mode tag the target setters stamp and Update switches on.
enum FaceTargetKind
{
    FACE_TARGET_NONE = 0,
    FACE_TARGET_OBJECT = 1,      // SetWatchObject
    FACE_TARGET_POINT = 2,       // SetPosition
    FACE_TARGET_DIRECTION = 3,   // SetDirection
    FACE_TARGET_BASIS = 4,       // SetBasis
    FACE_TARGET_AXIS = 5,        // SetAxis
};

// ============================================================================
// FaceIdea : public BaseIdea -- ".?AVFaceIdea@@", ctor FUN_062d6750, 0xc0 bytes.
// ============================================================================
// Ctor: zeroes Watcher, m_Direction28, m_ZeroBlock34 (REP STOSD, 9 dwords), m_Field64,
// m_TargetKind; +0x8c = 0.098175f, +0x90 = FUN_062e5ba0(Object, 1.0f) (0.0f, Object
// still null), +0x94 = 1.0f, +0x98 = 0.61f, +0x9c = pi/16, +0xa8 = pi,
// +0xbc = 0.976563f. Other bytes are left uninitialized.
//
// Slot 0 LAB_062d6820, slot 1 LAB_062d68b0 (common_faceidea.cpp), slot 3
// LAB_062d74d0 (0x10), slot 4 LAB_062d74e0: Handle->Thrust.SetAxisThrottle(zero).
//
// Setters: GotoBehavior+0xa4 and BuzzBehavior+0xa4 are FaceIdeas (FUN_062d6750 on
// them), and GotoBehavior::Update calls FUN_062d75e0/7560/7510/7610/9490 on +0xa4.
// Each tag setter writes +0xa0 (m_TargetKind, the analogue of MoveIdea::m_TargetKind48):
//   FUN_062d7510  tag 1 / 0   watch an object      (Watcher at +0x14)
//   FUN_062d7560  tag 2       face a fixed point   (Vector at +0x1c)
//   FUN_062d7590  tag 3       face a direction     (Vector at +0x28)
//   FUN_062d75c0  tag 4       face along a basis   (9 dwords at +0x34)
//   FUN_062d75e0  tag 5       face an axis         (Vector at +0x58)
//   FUN_062d7640  (no tag)    optional up-vector   (flag +0xad, Vector +0xb0)
//   FUN_062d7610  (no tag)    throttle scale       (+0x90 raw, +0x94 derived)
// .text:062d93c0 (+0x8c store) and .text:062d9490 (+0x94 store) are one-instruction
// setters DodgeIdea / BreakAwayIdea may share by ICF (their ctors write those
// offsets); the call sites at .text:062c84dd/062c84ee/062c84ff are probably
// BreakAwayIdea's. Each caller has to prove its own receiver.
// ============================================================================
class CFaceIdea : public CBaseIdea  // retail: FaceIdea
{
public:
    CFaceIdea();

    // Slot 0, LAB_062d6820: BaseIdea's binding, then m_AngleWeight98 from the
    // object's angular speed / distance (FUN_062e5b20 / FUN_062e5950), a discarded
    // FUN_062e5b50 query, m_AngleWeight9c = pi/16 and m_UpValid = 0.
    bool SetContext(IObjRW* inObject, SystemManager* inHandle, IBehaviorManager* inContext) override;

    // Slot 1, LAB_062d68b0 (common_faceidea.cpp; helpers shared with
    // DodgeIdea::Update in common_aisteer.cpp).
    int Update(float deltaTime) override;

    short GetKind() const override { return 0x10; }

    // Slot 4, LAB_062d74e0.
    void Commit() override;

    // ---- Non-virtual setters (RET 4; see the table above). ----

    // FUN_062d7510. m_TargetKind = 1 and Watcher.set(Object + 8) when Object is
    // non-null, else m_TargetKind = 0 and Watcher.set(nullptr). No slot-array mirror.
    void SetWatchObject(void const* object);

    // FUN_062d7560. m_TargetKind = 2, m_Position1c = Point.
    void SetPosition(Vector const& point);

    // FUN_062d7590. m_TargetKind = 3, m_Direction28 = Dir; not renormalized (unlike
    // MoveIdea::SetDirection).
    void SetDirection(Vector const& dir);

    // FUN_062d75c0. m_TargetKind = 4, then `MOV ECX,0x9; REP MOVSD` from Basis into
    // m_ZeroBlock34.
    void SetBasis(Matrix const& basis);

    // FUN_062d75e0. m_TargetKind = 5, m_Vector58 = Axis.
    void SetAxis(Vector const& axis);

    // FUN_062d7610. m_Field90 = Value (raw) and m_TurnThrottle =
    // Object->get_projected_axis_throttle_XY(Value) (FUN_062e5ba0) -- the reverse of
    // the ctor, which puts the derived value in +0x90 and 1.0f in +0x94 (retail).
    void SetThrottleScale(float value);

    // FUN_062d7640. If every component of Up equals 0.0f (`TEST AH,0x44; JP`),
    // m_UpValid = 0 and nothing else is written; otherwise m_UpValid = 1, m_UpB0 = Up.
    void SetUpVector(Vector const& up);

    // .text:062d93c0: m_FacingTolerance = Value. Possible ICF fold (see above).
    void SetAngleWeight8c(float value);

    // .text:062d9490: m_TurnThrottle = Value. Receiver proved FaceIdea at
    // .text:062fe34f; same fold caveat.
    void SetScale94(float value);

    // ---- Fields. ----
    BaseWatcher m_Watcher;             // +0x14, ends +0x1c.
    Vector m_Position1c;                 // +0x1c, ends +0x28. SetPosition(), tag 2.
    Vector m_Direction28;                  // +0x28, ends +0x34. Ctor-zeroed (three
                                          // dwords). SetDirection(), tag 3.
    Matrix m_ZeroBlock34;                    // +0x34..+0x57. Ctor-zeroed; SetBasis(), tag 4.
    Vector m_Vector58;                          // +0x58, ends +0x64. SetAxis(), tag 5.
    // +0x64. Ctor-zeroed byte. Update() reads it twice: case 1 aims along the
    // watched node's up only when it is set (062d6959), case 2 takes the floats at
    // +0x6c/+0x78/+0x84 as the up hint when it is set (062d6c53). No writer other
    // than the ctor was found, so the meaning stays open.
    unsigned char m_UseUpHint; // +0x64. Ctor 0, never set in retail. Update: aim with an explicit up (case 1 target's
                              // up, case 2 +0x6c/78/84)
    unsigned char m_Opaque65[0x8c - 0x65];          // +0x65, unconfirmed.
    // +0x8c. Ctor default 0.098175f (0x3dc90fdb);
    // SetAngleWeight8c(). Update() returns 1 (facing reached) when m_RemainingAngle is
    // below it, 0 otherwise (062d7483-062d7499).
    float m_FacingTolerance;
    float m_Field90;                                         // +0x90. Ctor: FSTP of
                                                            // FUN_062e5ba0(Object, 1.0f)
                                                            // (0.0f, Object is null);
                                                            // SetThrottleScale() stores its
                                                            // raw argument. Never read by
                                                            // Update (062d68b0-062d74a9).
    // +0x94. Ctor default 1.0f; SetScale94(), and
    // SetThrottleScale() stores get_projected_axis_throttle_XY into it. Update() caps
    // the length of the axis-throttle vector it hands to ThrustManager::
    // SetAxisThrottle at this value (062d7385-062d7406).
    float m_TurnThrottle;
    float m_AngleWeight98;                                       // +0x98. Ctor default 0.61f
                                                                // (0x3f1c28f6).
    float m_AngleWeight9c;                                         // +0x9c. Ctor default
                                                                  // 0.19634955f == pi/16 (0x3e490fdb).
    // +0xa0. Ctor-zeroed. The 0..5 aim-mode tag every setter
    // above stamps and Update() switches on (062d68db) -- FaceIdea's analogue of
    // MoveIdea::m_TargetKind48.
    int m_TargetKind;
    unsigned char m_OpaqueA4[0xa8 - 0xa4];                             // +0xa4, unconfirmed.
    // +0xa8. Ctor default PI (0x40490fdb). Update() passes
    // its address as TurnHelper::get_angular_throttle's OutAngle (062d7083), i.e. the
    // rotation angle still between the current orientation and the target frame.
    float m_RemainingAngle;
    unsigned char m_PadAc;                                                 // +0xac, unconfirmed.
    unsigned char m_UpValid;                                               // +0xad. SetUpVector()
                                                                           // writes 1 when Up is
                                                                           // any non-zero vector,
                                                                           // 0 otherwise. NOT
                                                                           // ctor-initialized in
                                                                           // retail.
    unsigned char m_PadAe[0xb0 - 0xae];                                       // +0xae, alignment.
    Vector m_UpB0;                                                              // +0xb0, ends +0xbc.
                                                                               // SetUpVector(), only
                                                                               // written when
                                                                               // m_UpValid is set.
    float m_ThresholdBc;                                                     // +0xbc. Ctor
                                                                            // default 0.976563f
                                                                            // (0x3f7ae148).
};
static_assert(offsetof(CFaceIdea, m_Watcher) == 0x14, "CFaceIdea::Watcher offset");
static_assert(offsetof(CFaceIdea, m_Position1c) == 0x1c, "CFaceIdea::Position1c offset");
static_assert(offsetof(CFaceIdea, m_Direction28) == 0x28, "CFaceIdea::Direction28 offset");
static_assert(offsetof(CFaceIdea, m_ZeroBlock34) == 0x34, "CFaceIdea::ZeroBlock34 offset");
static_assert(offsetof(CFaceIdea, m_Vector58) == 0x58, "CFaceIdea::Vector58 offset");
static_assert(offsetof(CFaceIdea, m_UseUpHint) == 0x64, "CFaceIdea::bUseUpHint offset");
static_assert(offsetof(CFaceIdea, m_FacingTolerance) == 0x8c, "CFaceIdea::FacingTolerance offset");
static_assert(offsetof(CFaceIdea, m_Field90) == 0x90, "CFaceIdea::Field90 offset");
static_assert(offsetof(CFaceIdea, m_TurnThrottle) == 0x94, "CFaceIdea::TurnThrottle offset");
static_assert(offsetof(CFaceIdea, m_AngleWeight98) == 0x98, "CFaceIdea::AngleWeight98 offset");
static_assert(offsetof(CFaceIdea, m_AngleWeight9c) == 0x9c, "CFaceIdea::AngleWeight9c offset");
static_assert(offsetof(CFaceIdea, m_TargetKind) == 0xa0, "CFaceIdea::TargetKind offset");
static_assert(offsetof(CFaceIdea, m_RemainingAngle) == 0xa8, "CFaceIdea::RemainingAngle offset");
static_assert(offsetof(CFaceIdea, m_UpValid) == 0xad, "CFaceIdea::bUpValid offset");
static_assert(offsetof(CFaceIdea, m_UpB0) == 0xb0, "CFaceIdea::UpB0 offset");
static_assert(offsetof(CFaceIdea, m_ThresholdBc) == 0xbc, "CFaceIdea::ThresholdBc offset");
static_assert(sizeof(CFaceIdea) == 0xc0, "CFaceIdea size 0xc0");

// ============================================================================
// SplineMoveIdea : public BaseIdea -- Common.dll RTTI name
// ".?AVSplineMoveIdea@@". Ctor FUN_062d9bf0 (vptr 063a0568 at .text:062d9c46).
// ============================================================================
// Vtable 063a0568:
//   0 FUN_062d9c80 RET 0xc  SetContext     1 LAB_062d9d00 RET 4  Update
//   3 LAB_062da300 `MOV AX,0x16; RET`      4 LAB_062da310        Commit
//   2 / 5 BaseIdea's shared stubs
//
// Ctor, in order:
//   [ESI]          = PTR_LAB_063a0410 (BaseIdea's own vtable -- the base
//                    sub-object ctor, re-stamped at the end of the body)
//   [ESI+4]/[+8]   = 0, [ESI+0x10] byte = 0        -- BaseIdea's own span
//   ECX = ESI+0x14; CALL FUN_062d4e60              -- MoveIdea Move  @ +0x14
//   ECX = ESI+0x8c; CALL FUN_062d6750              -- FaceIdea Face  @ +0x8c
//   [ESI+0x150] byte = 0
//   [ESI+0x158]      = 0
//   [ESI]          = PTR_FUN_063a0568              -- final vtable install
//   [ESI+0x168]      = 0x41200000 (10.0f)
//   [ESI+0x16c]      = 0x42480000 (50.0f)
//   [ESI+0x154]      = 0x3f800000 (1.0f)
// Size 0x174 from the embedders' gaps: GotoBehavior +0x164..+0x2d8, DockBehavior
// (FUN_062c2e60) +0x168..+0x2dc.
//
// The +0x1c/+0x20/+0x48/+0x4c/+0x54/+0x58/+0x5c offsets Update() writes are the embedded
// MoveIdea's (this+0x14+N): Move.Handle / Context / Mode / m_MaxThrustBearing (restored to
// its ctor default pi) / Throttle / m_StopStyle / m_TargetKind48.
// ============================================================================
class CSplineMoveIdea : public CBaseIdea  // retail: SplineMoveIdea
{
public:
    CSplineMoveIdea();

    // Slot 0, FUN_062d9c80, RET 0xc.
    bool SetContext(IObjRW* inObject, SystemManager* inHandle, IBehaviorManager* inContext) override;

    // Slot 1, LAB_062d9d00, RET 4. Follows the spline: steers the embedded Move to its m_P2
    // and the embedded Face to the far point (or the m_P2->m_P3 chord), and commits itself
    // once the end is reached. 3 = not ready, 0 = steering, 1 = done.
    int Update(float deltaTime) override;

    short GetKind() const override { return 0x16; }

    // FUN_062da3f0 (.text:062da3f0-062da3f6): `FLD float ptr [ECX+0x134]; RET` -- the
    // embedded FaceIdea's m_RemainingAngle (+0x8c + 0xa8). Only caller: DockBehavior's
    // approach tail at .text:062c4de2 on its SplineMoveIdea (+0x168).
    float GetFaceAngle() const { return m_Face.m_RemainingAngle; }

    // Slot 4, LAB_062da310.
    void Commit() override;

    // Folded at .text:062da4d0 (also IBehaviorManager::set_camera_mode, hence
    // Ghidra's label): `MOV [ECX+0x154],EAX; RET 4`. One call site, .text:062fe148,
    // ECX = GotoBehavior+0x164 -- a SplineMoveIdea, not the manager.
    void SetBankBlendCap(float value);

    // FUN_062da4e0, RET 4: m_BankBlendCap = Object->get_projected_throttle(Value, 1)
    // (`PUSH 0x1` at .text:062da4ea; no Mode ladder, unlike MoveIdea's). Callers
    // GotoBehavior::Update (.text:062fe190), DockBehavior::AdvancePreamble (062c48e6).
    void SetThrottleScale(float value);

    // FUN_062da410, RET 4. Sole call site .text:062fe74b (GotoBehavior+0x164).
    // m_WideMode = the raw byte, then an inlined Move.SetMode(...) (its [ESI+0x48] is
    // Move.Mode, [ESI+0x1c] Move.Handle).
    void SetWideMode(unsigned char value);

    // FUN_062da400, RET 4: m_StopStyle = Value, an integer (0 or 2). Callers
    // .text:062fe89f (GotoBehavior+0x164) and .text:062c435e (DockBehavior+0x168).
    void SetStopStyle(int value);

    // FUN_062da380, RET 4. Callers .text:062fe73a (GotoBehavior+0x164), 062c5a62.
    // FUN_062e5ab0 is Behavior_GetCoastDistance (DAT_0639e6c8 = 0.001f).
    //
    // Retail's body, in this class's own field names (its `[ESI+0x50]` is
    // 0x14+0x3c == Move.m_ArrivalRange, its `[ESI+0x58]` is 0x14+0x44 ==
    // Move.m_StopStyle and its `[ESI+0x6d]` is 0x14+0x59 == Move.m_KillEngineOffBearing):
    //   Move.m_ArrivalRange          = m_ExtrapolateBase;       // 062da387/062da397
    //   Spline                     = NewSpline;             // 062da39b
    //   Move.m_StopStyle             = 2;                     // 062da3a1
    //   Move.m_KillEngineOffBearing = 0;                     // 062da3a8
    //   m_MaxSpeed15c  = Behavior_GetSpeed(Object, 1.0f, 1);  // 062da3ac
    //   m_CoastDistance = Behavior_GetCoastDistance(Object, m_MaxSpeed15c);
    //   m_SplineLength    = Spline->get_spline_length();         // 062da3d8
    // The middle pair is a genuine chain: retail FSTs the first result to a stack
    // slot at 062da3b1, reloads it as a raw dword at 062da3b5 and pushes THAT as
    // the second call's argument, so the two are not independent queries.
    void SetSpline(ICRSplineSegment* newSpline);

    // ---- Fields ----
    CMoveIdea m_Move;               // +0x14, ends +0x8c.
    CFaceIdea m_Face;               // +0x8c, ends +0x14c.
    ICRSplineSegment* m_Spline;    // +0x14c. Not ctor-initialized in retail;
                                  // SetContext() nulls it.
    unsigned char m_WideMode;        // +0x150. Ctor-zeroed byte.
    unsigned char Pad151[0x154 - 0x151];
    float m_BankBlendCap;             // +0x154. Ctor default 1.0f.
    int m_StopStyle;                   // +0x158. Ctor-zeroed. Integer (callers push
                                      // 0 / 2).
    float m_MaxSpeed15c;               // +0x15c. Not ctor-initialized. SetSpline():
                                      // get_speed(1.0f, Engine) (.text:062da3b9),
                                      // as MoveIdea::m_MaxSpeed5c.
    float m_CoastDistance;            // +0x160. NOT ctor-initialized. SetSpline():
                                     // Behavior_GetCoastDistance(Object, m_MaxSpeed15c),
                                     // the distance coasted from full speed.
    float m_SplineLength;              // +0x164. NOT ctor-initialized. SetSpline():
                                      // ICRSplineSegment::get_spline_length().
    float m_StepNumerator;              // +0x168. Ctor default 10.0f.
    float m_ExtrapolateBase;             // +0x16c. Ctor default 50.0f.
    float m_PersistedT;                   // +0x170. NOT ctor-initialized;
                                         // SetContext()/Commit() both zero it.
};
static_assert(offsetof(CSplineMoveIdea, m_Move) == 0x14, "CSplineMoveIdea::Move offset");
static_assert(offsetof(CSplineMoveIdea, m_Face) == 0x8c, "CSplineMoveIdea::Face offset");
static_assert(offsetof(CSplineMoveIdea, m_Spline) == 0x14c, "CSplineMoveIdea::Spline offset");
static_assert(offsetof(CSplineMoveIdea, m_WideMode) == 0x150, "CSplineMoveIdea::WideMode offset");
static_assert(offsetof(CSplineMoveIdea, m_BankBlendCap) == 0x154, "CSplineMoveIdea::BankBlendCap offset");
static_assert(offsetof(CSplineMoveIdea, m_StopStyle) == 0x158, "CSplineMoveIdea::StopStyle offset");
static_assert(offsetof(CSplineMoveIdea, m_MaxSpeed15c) == 0x15c, "CSplineMoveIdea::MaxSpeed15c offset");
static_assert(offsetof(CSplineMoveIdea, m_CoastDistance) == 0x160, "CSplineMoveIdea::CoastDistance offset");
static_assert(offsetof(CSplineMoveIdea, m_SplineLength) == 0x164, "CSplineMoveIdea::SplineLength offset");
static_assert(offsetof(CSplineMoveIdea, m_StepNumerator) == 0x168, "CSplineMoveIdea::StepNumerator offset");
static_assert(offsetof(CSplineMoveIdea, m_ExtrapolateBase) == 0x16c, "CSplineMoveIdea::ExtrapolateBase offset");
static_assert(offsetof(CSplineMoveIdea, m_PersistedT) == 0x170, "CSplineMoveIdea::PersistedT offset");
static_assert(sizeof(CSplineMoveIdea) == 0x174, "CSplineMoveIdea size (0x164+0x174==0x2d8 in CGotoBehavior, 0x168+0x174==0x2dc in FUN_062c2e60)");

// The direction GenericWeightedPick (FUN_062d76d0) draws, stored in DirectionPicker::m_LastDirection:
// the tag of the weight it drew, in the order of SetWeights(Left, Right, Up, Down). 0 before the
// first draw.
enum DodgeDirection
{
    DODGE_DIR_LEFT = 1,
    DODGE_DIR_RIGHT = 2,
    DODGE_DIR_UP = 3,
    DODGE_DIR_DOWN = 4,
};

// ============================================================================
// DirectionPicker -- the second base of DodgeIdea and BreakAwayIdea.
// ============================================================================
// RTTI: DodgeIdea's CHD (.rdata:063a9ae4, numBaseClasses 3) lists
// [DodgeIdea, BaseIdea, 063a9aa4]; 063a9aa4's TypeDescriptor is DirectionPicker,
// mdisp 0x14. FaceIdea's CHD does not list it.
//
// Size from the two derived ctors, FUN_062d77d0 (DodgeIdea) and FUN_062d8970
// (BreakAwayIdea), which initialise +0x14..+0x33 inline with identical code
// except one constant:
//   [this+0x14] = 0                             062d780c / 062d89aa
//   [this+0x18] = [this+0x1c] = [this+0x20]
//             = [this+0x24] = 1.0f              062d7800-062d7806 / 062d899e-062d89a7
//   LEA ECX,[this+0x28]; two dwords zeroed;
//   then the `CMP [ECX],0` + BaseWatcher::
//   set_pointer(null) pattern every BaseWatcher
//   member in this family uses                  062d77fd-062d7860 / 062d899b-062d89c9
//   [this+0x30] byte = 0 (Dodge) / 1 (m_BreakAway) 062d7877 / 062d8a0e
// then diverge (+0x34 = 5.0f in DodgeIdea, 0 in BreakAwayIdea): size 0x20.
//
// No vtable at +0x14, so no virtuals. Modeled as a member, not a base, so the
// offsets stay pinned by static_assert.
// ============================================================================
struct DirectionPicker
{
    // No retail function: both derived ctors inline this prologue.
    DirectionPicker();

    // FUN_062d88e0 (RET 4). Retail's receiver is
    // the enclosing Idea (DodgeIdea at EvadeBehavior+0x30, BreakAwayIdea at +0x110 --
    // .text:062c8295/062c82b1), and it touches only the Idea's +0x28 and +0x30, i.e. this
    // picker's Watcher (rel +0x14) and m_AlongWatchedHeading (rel +0x1c): Watcher.set(Object ? Object+8 :
    // null) with set()'s own dedup, then m_AlongWatchedHeading = 1. Declared on the picker because both
    // receiving Idea classes hold it at +0x14 and the body reads nothing else.
    void SetWatchObject(void const* object);

    // FUN_062d76b0 (.text:062d76b0-062d76cc, RET 0x10): the four weights, in argument
    // order. Called on <Idea>+0x14 (.text:062c840d `LEA ECX,[ESI+0x44]`, 062c8523
    // `LEA ECX,[ESI+0x124]`), so the receiver really is this sub-object. Every caller passes
    // the four <Block>DirectionWeight{Left,Right,Up,Down} keys in that order (EvadeDodge /
    // EvadeBreak at .text:062c83ee-062c840c / 062c8504-062c8522, BuzzDodge / BuzzBreak in
    // BuzzBehavior::RecomputeApproach), which names the four weights.
    void SetWeights(float left, float right, float up, float down);

    // rel +0x00. Ctor-zeroed. GenericWeightedPick (FUN_062d76d0) zeroes the
    // weight of the direction stored here (1 Left, 2 Right, 3 Up, 4 Down), draws a new one and
    // stores it back -- so it is the last picked direction, never picked twice running.
    int m_LastDirection;
    float m_WeightLeft;          // rel +0x04. Ctor default 1.0f.
    float m_WeightRight;          // rel +0x08. Ctor default 1.0f.
    float m_WeightUp;             // rel +0x0c. Ctor default 1.0f.
    float m_WeightDown;           // rel +0x10. Ctor default 1.0f.
    BaseWatcher m_Watcher;        // rel +0x14, ends rel +0x1c.
    unsigned char m_AlongWatchedHeading; // rel +0x1c. Set: aim along the watched object's forward (Dodge: also its
                                        // speed); clear: opposite
    unsigned char Pad1d[3];     // rel +0x1d, alignment only.
};
static_assert(offsetof(DirectionPicker, m_WeightLeft) == 0x04, "FDirectionPicker::WeightLeft offset");
static_assert(offsetof(DirectionPicker, m_WeightDown) == 0x10, "FDirectionPicker::WeightDown offset");
static_assert(offsetof(DirectionPicker, m_Watcher) == 0x14, "FDirectionPicker::Watcher offset");
static_assert(offsetof(DirectionPicker, m_AlongWatchedHeading) == 0x1c, "FDirectionPicker::bAlongWatchedHeading offset");
static_assert(sizeof(DirectionPicker) == 0x20, "FDirectionPicker size (both derived ctors' shared region is +0x14..+0x34)");

// DodgeIdea::m_DodgeStyle (+0xb4), named after the EvadeDodgeStyleWeight* personality keys
// EvadeBehavior::PickDodgeStyle (FUN_062c8690) draws it from.
enum DodgeStyle
{
    DODGE_STYLE_WAGGLE = 0,
    DODGE_STYLE_WAGGLE_RANDOM = 1,
    DODGE_STYLE_SLIDE = 2,
    DODGE_STYLE_CORKSCREW = 3,
};

// ============================================================================
// DodgeIdea : public BaseIdea (+ DirectionPicker at +0x14) -- Common.dll RTTI
// name ".?AVDodgeIdea@@". Ctor FUN_062d77d0 (vptr 063a04c8 at .text:062d7819).
// ============================================================================
// BuzzBehavior embeds one at +0x178 (its Dodge). Size 0xe0: BuzzBehavior's ctor
// builds the next member (BreakAwayIdea) at +0x258, and this ctor's highest write
// is +0xdc (.text:062d78f5).
//
// Vtable .rdata:063a04c8:
//   0 LAB_062d7920  BaseIdea::SetContext
//   1 LAB_062d7950  Update (1163 instructions, common_dodgeidea.cpp)
//   3 LAB_062d9be0  `MOV AX,0x12; RET`
//   4 LAB_062d8830  Commit
//   2 / 5           BaseIdea's shared stubs
// ============================================================================
class CDodgeIdea : public CBaseIdea  // retail: DodgeIdea
{
public:
    CDodgeIdea();

    // Slot 1, LAB_062d7950.
    int Update(float deltaTime) override;

    short GetKind() const override { return 0x12; }

    // Slot 4, LAB_062d8830.
    void Commit() override;

    // FUN_062d88c0 (RET 4): copies the three dwords of *Value
    // into +0x58..+0x60, then `MOV byte [ECX+0x64],1`. Receivers: EvadeBehavior+0x30
    // (.text:062c85c9) and BuzzBehavior's DodgeIdea.
    void SetPreferredForward(Vector const& value);

    // ---- Confirmed own-data fields, ascending offset order. Every constant is
    // ---- the raw IEEE-754 dword the ctor stores, decoded from .text bytes. ----
    DirectionPicker m_Picker;         // +0x14, ends +0x34. The second base; see
                                      // DirectionPicker above. m_AlongWatchedHeading gets 0.
    // Field names from +0x34 on follow the personality keys both owners copy in, raw dword
    // for raw dword: EvadeBehavior::Slot3 (.text:062c8308-062c83f7, [EvadeDodgeBlock]) and
    // BuzzBehavior::RecomputeApproach (.text:062c5fa7-062c605b, [BuzzHeadTowardBlock]) store
    // the same key of their block through the same setter address.
    float m_IntervalTime;                // +0x34. Ctor default 5.0f
                                       // (0x40a00000). evadeDodgeIntervalTime / buzzDodgeIntervalTime /
                                       // buzzSlideIntervalTime (.text:063275d0).
    float m_IntervalTimeVariancePercent; // +0x38. Ctor-zeroed. Update:
                                       // m_IntervalTimeLeft = m_IntervalTime - m_IntervalTime *
                                       // this * r (.text:062d79b0-062d79d7). The ...m_IntervalTime-
                                       // VariancePercent keys (.text:063275f0).
    float m_ConeAngle;                   // +0x3c. Ctor default 1.0471377f
                                       // (0x3f860a92) -- close to pi/3 but NOT equal to it (pi/3
                                       // is 0x3f860c48), so it is recorded as raw bits.
                                       // evadeDodgeConeAngle / buzzDodgeConeAngle (.text:062a66b0).
    float m_ConeAngleVariancePercent;    // +0x40. Ctor-zeroed. `FMUL [EBP+0x40]`
                                       // at 062d7c0f/7e3f. ...DodgeConeAngleVariancePercent.
    float m_WaggleAxisConeAngle;         // +0x44. Ctor-zeroed. `FMUL/FSUB
                                       // [EBP+0x44]` at 062d7e6d/7e72. ...DodgeWaggleAxisConeAngle.
    float m_RollAngle;                   // +0x48. Ctor-zeroed. Update pushes it as
                                       // FUN_062e2630's bank angle (062d7df9). ...DodgeRollAngle.
    float m_DodgeDistance;               // +0x4c. Ctor default 150.0f; Evade's
                                       // SetContext seeds 50.0f. evadeDodgeDistance
                                       // (.text:062a33d0); the limit in Update is Field50 * this.
    float m_DodgeDistanceScale;                      // +0x50. Ctor-zeroed; Commit()
                                                    // zeroes it again. Update FSTPs
                                                    // (062d79fa) and FLDs (062d829f) it.
    float m_DodgeDistanceVariance;                     // +0x54. Ctor default 0.2f
                                                      // (0x3e4ccccd).
    Vector m_PreferredForward;                           // +0x58, untouched by the ctor. Written
                                                        // only by SetPreferredForward (FUN_062d88c0).
    unsigned char m_HasPreferredForward;                  // +0x64. Ctor-zeroed byte.
    unsigned char Pad65[0x68 - 0x65];                      // +0x65, alignment only.
    Matrix m_WorkingFrame;                                     // +0x68..+0x8b. Ctor-zeroed
                                                              // by `MOV ECX,9; REP STOSD`;
                                                              // Update's steering frame
                                                              // (every `LEA EDI,[EBP+0x68];
                                                              // MOV ECX,9; REP MOVSD`).
    float m_IntervalTimeLeft;            // +0x8c. Ctor-zeroed; Commit() zeroes
                                       // it again. Update counts it down by DeltaTime (062d7975)
                                       // and re-arms it from m_IntervalTime/-VariancePercent.
    float m_TurnThrottle;                // +0x90. Ctor default 1.0f. Scales the
                                       // angular throttle (062d8682-062d86d0).
                                       // evadeDodgeTurnThrottle / buzzDodgeTurnThrottle (FUN_062d8910).
    float m_Throttle;                    // +0x94. Untouched by the ctor. Update
                                       // feeds it to the throttle command (062d8216/062d82bf).
                                       // Writers (FUN_062d9490): EvadeBehavior::Slot3 passes the
                                       // owner's IObjInspect::get_throttle (062c82ed),
                                       // BuzzBehavior buzzHeadTowardEngineThrottle.
    unsigned char m_Field98;                                           // +0x98. Ctor 0, no other writer. Update 062d7a63
                                                                     // picks a point at +0x9c (else -column 2) by it;
                                                                     // result unused
    unsigned char m_Opaque99[0xb4 - 0x99];                               // +0x99, untouched.
    // +0xb4. Ctor default 1. Update's two switches dispatch on it.
    // EvadeBehavior::PickDodgeStyle (FUN_062c8690) picks it from the EvadeDodgeStyleWeight*
    // keys: 0 = Waggle, 1 = WaggleRandom, 2 = Slide, 3 = Corkscrew. BuzzBehavior writes 2 with
    // the BuzzSlide* keys, 0 for Waggle and 3 when buzzHeadTowardRollThrottle != 0.
    int m_DodgeStyle;
    Vector m_VectorB8;                                                      // +0xb8, ends +0xc4.
                                                                           // Ctor-zeroed.
    float m_FieldC4;                                                          // +0xc4. Ctor 30.0f (0x41f00000); no reader
    float m_SlideThrottle;               // +0xc8. Ctor default 1.0f. Scales the
                                       // slide nudge (062d86d0..). evadeDodgeSlideThrottle /
                                       // buzzSlideThrottle (FUN_062d8930).
    // +0xcc, ends +0xd8. Ctor default {0.1f, 0.0f, 1.0f}; Update transforms it by the own
    // orientation as one Vector. .x is evadeDodgeCorkscrewTurnThrottle (FUN_062d8940),
    // .z is evadeDodgeCorkscrewRollThrottle / buzzHeadTowardRollThrottle (FUN_062d8950).
    Vector m_VectorCc;
    unsigned char m_RollFlipDirection;  // +0xd8. Ctor-zeroed. Set: each style-3 reroll
                                       // negates m_VectorCc.z (062d8160). evadeDodgeCorkscrewRollFlipDirection /
                                       // buzzHeadTowardRollFlipDirection (FUN_062d8960).
    // +0xd9. Ctor-zeroed; no other access
    unsigned char m_FlagD9;
    // +0xda. Ctor 0. Set while Timers[4] (AfterburnerDamage) forces the afterburner on; switches it off after
    unsigned char m_DamageAfterburner;
    unsigned char m_PadDB;                                                             // +0xdb, alignment.
    float m_ChaseSpeedScale;                                                            // +0xdc. Ctor
                                                                                       // default 1.0f.
};
static_assert(offsetof(CDodgeIdea, m_Picker) == 0x14, "CDodgeIdea::Picker offset");
static_assert(offsetof(CDodgeIdea, m_IntervalTime) == 0x34, "CDodgeIdea::IntervalTime offset");
static_assert(offsetof(CDodgeIdea, m_ConeAngle) == 0x3c, "CDodgeIdea::ConeAngle offset");
static_assert(offsetof(CDodgeIdea, m_DodgeDistance) == 0x4c, "CDodgeIdea::DodgeDistance offset");
static_assert(offsetof(CDodgeIdea, m_DodgeDistanceVariance) == 0x54, "CDodgeIdea::DodgeDistanceVariance offset");
static_assert(offsetof(CDodgeIdea, m_HasPreferredForward) == 0x64, "CDodgeIdea::bHasPreferredForward offset");
static_assert(offsetof(CDodgeIdea, m_WorkingFrame) == 0x68, "CDodgeIdea::WorkingFrame offset");
static_assert(offsetof(CDodgeIdea, m_DodgeDistanceScale) == 0x50, "CDodgeIdea::DodgeDistanceScale offset");
static_assert(offsetof(CDodgeIdea, m_IntervalTimeLeft) == 0x8c, "CDodgeIdea::IntervalTimeLeft offset");
static_assert(offsetof(CDodgeIdea, m_TurnThrottle) == 0x90, "CDodgeIdea::TurnThrottle offset");
static_assert(offsetof(CDodgeIdea, m_Throttle) == 0x94, "CDodgeIdea::Throttle offset");
static_assert(offsetof(CDodgeIdea, m_Field98) == 0x98, "CDodgeIdea::Field98 offset");
static_assert(offsetof(CDodgeIdea, m_DodgeStyle) == 0xb4, "CDodgeIdea::DodgeStyle offset");
static_assert(offsetof(CDodgeIdea, m_VectorB8) == 0xb8, "CDodgeIdea::VectorB8 offset");
static_assert(offsetof(CDodgeIdea, m_FieldC4) == 0xc4, "CDodgeIdea::FieldC4 offset");
static_assert(offsetof(CDodgeIdea, m_VectorCc) == 0xcc, "CDodgeIdea::VectorCc offset");
static_assert(offsetof(CDodgeIdea, m_SlideThrottle) == 0xc8, "CDodgeIdea::SlideThrottle offset");
static_assert(offsetof(CDodgeIdea, m_RollFlipDirection) == 0xd8, "CDodgeIdea::bRollFlipDirection offset");
static_assert(offsetof(CDodgeIdea, m_ChaseSpeedScale) == 0xdc, "CDodgeIdea::ChaseSpeedScale offset");
static_assert(sizeof(CDodgeIdea) == 0xe0, "CDodgeIdea size (CBuzzBehavior's 0x178..0x258 ctor gap meets the ctor's own +0xdc write)");

// BreakAwayIdea::m_BreakStyle (+0x34), named after the EvadeBreakStyleWeight* personality keys
// EvadeBehavior::OnEngage draws it from (see m_BreakStyle below).
enum BreakStyle
{
    BREAK_STYLE_OUTRUN = 0,     // the "drive forward" arm
    BREAK_STYLE_SIDEWAYS = 1,
    BREAK_STYLE_REVERSE = 2,    // runs the m_AttemptReverseTime / m_ReverseDistance checks
};

// ============================================================================
// BreakAwayIdea : public BaseIdea (+ DirectionPicker at +0x14) -- Common.dll
// RTTI name ".?AVBreakAwayIdea@@". Ctor FUN_062d8970 (vptr 063a04f8 at .text:062d89b6).
// ============================================================================
// BuzzBehavior embeds one at +0x258 (its m_BreakAway). Size 0x9c: BuzzBehavior's next
// member is at +0x2f4, and this ctor's highest write is +0x98 (.text:062d89e0).
//
// Vtable .rdata:063a04f8:
//   0 LAB_062d7920  BaseIdea::SetContext
//   1 LAB_062d8a50  Update (634 instructions)
//   3 LAB_062d93d0  `MOV AX,0x52; RET`
//   4 LAB_062d93e0  Commit: skips its notification when the owner's
//                   IObjInspect::is_player() (vt+0xbc, .text:062d9434) is true
//   2 / 5           BaseIdea's shared stubs
// ============================================================================
class CBreakAwayIdea : public CBaseIdea  // retail: BreakAwayIdea
{
public:
    CBreakAwayIdea();

    // Slot 1, LAB_062d8a50, RET 4. Returns 3 (no Object), 1 (done) or 0.
    int Update(float deltaTime) override;

    // FUN_062d9220, non-virtual; only caller Update (.text:062d8d9b, ECX = this).
    // Returns 2 (nothing watched / still closing), 1 (clear -- break off) or 0.
    int EvaluateBreakAwayClearance();

    // FUN_062d9450, RET 4, non-virtual. One caller, .text:062c6caf, on
    // BuzzBehavior+0x258 (LEA at .text:062c6c8e; the same EDI dispatches to
    // LAB_062d8a50 at 062c6cbc). Picker.Watcher.set(Object ? Object + 8 : nullptr),
    // then Picker.m_AlongWatchedHeading = 0 -- cleared, unlike FaceIdea/MoveIdea's tag setters.
    void SetWatchObject(void const* object);

    short GetKind() const override { return 0x52; }

    // Slot 4, LAB_062d93e0.
    void Commit() override;

    // ---- Fields ----
    DirectionPicker m_Picker;         // +0x14, ends +0x34. m_AlongWatchedHeading gets 1 here.
    // Names below follow the personality keys the owners copy in (EvadeBehavior::Slot3
    // .text:062c84aa-062c8568, [EvadeBreakBlock]; BuzzBehavior::Update .text:062c6c97,
    // [BuzzPassByBlock]; BaseFollowerBehavior .text:062cbe60, formationExitRollOutrunThrottle).
    //
    // +0x34. Ctor-zeroed. Update() dispatches on it (062d8d75). Evade picks it
    // from the EvadeBreakStyleWeight* keys (.text:062c843b-062c84a7): 0 = Outrun (the "drive
    // forward" arm; BaseFollowerBehavior's formationExitRollOutrunThrottle path writes 0),
    // 1 = Sideways, 2 = Reverse (the arm that runs the m_AttemptReverseTime / m_ReverseDistance
    // checks; EvadeBehavior case 3 writes 2). BuzzBehavior writes 1.
    int m_BreakStyle;
    float m_BreakAwayRange;               // +0x38. Ctor default 350.0f (0x43af0000). The range
                                        // Update() hands IsWithinInterceptRangeOfIface
                                        // (062d90d4 / 062d91dc). Evade and Buzz never set it.
    unsigned char m_Flag3c;                // +0x3c. Ctor 1; no reader
    unsigned char Pad3d[3];               // +0x3d, alignment only.
    float m_Throttle;                     // +0x40. Ctor default 1.0f. Update()
                                        // passes it to ThrustManager::SetThrottle (062d8e31,
                                        // 062d9182). Its one writer is EvadeBehavior::Slot3 with
                                        // the owner's IObjInspect::get_throttle (062c8303).
    unsigned char m_Flag44;                    // +0x44. Ctor-zeroed; no other access
    unsigned char Pad45[3];                   // +0x45, alignment only.
    float m_AttemptReverseElapsed;        // +0x48. Ctor-zeroed. m_BreakStyle 2: DeltaTime sum (062d8dbb) compared
                                        // against m_AttemptReverseTime (062d8d8e).
    float m_AttemptReverseTime;           // +0x4c. Ctor default 4.0f.
                                        // evadeBreakAttemptReverseTime (.text:062a33d0).
    float m_ReverseHoldElapsed;                       // +0x50. Ctor-zeroed. `FADD [EBP+0x50];
                                                     // FST; FCOMP [EBP+0x58]` (062d8def).
    float m_ReverseDistance;              // +0x54. Ctor default 100.0f. The
                                        // clearance threshold EvaluateBreakAwayClearance()
                                        // compares against (062d92f9). evadeBreakReverseDistance
                                        // (FUN_062d93b0).
    float m_ReverseHoldTime;                              // +0x58. Ctor default 6.0f -- the
                                                         // cap on m_ReverseHoldElapsed.
    unsigned char m_Reversing;                             // +0x5c. Latched once the reverse (throttle -1) has begun;
                                                          // skips the start tests; cleared when past the beam
    unsigned char Pad5d[0x60 - 0x5d];                       // +0x5d, alignment only.
    Matrix m_Frame60;                                           // +0x60, ends +0x84. Not
                                                               // ctor-initialized. Update's
                                                               // reroll copies
                                                               // BuildOrientationBasis's
                                                               // output here (062d8c3b);
                                                               // the switch arms rotate its
                                                               // rows and pass it as a Matrix.
    float m_IntervalElapsed;              // +0x84. Ctor default 100000.0f
                                        // (0x47c35000); Commit() restores it. The reroll timer:
                                        // Update() adds DeltaTime and re-picks the break-away
                                        // direction once it reaches m_IntervalTime (062d8b9e).
    float m_IntervalTime;                 // +0x88. Ctor default 100000.0f.
                                        // evadeBreakIntervalTime (FUN_062d9480).
    float m_AfterburnerDelay;             // +0x8c. Ctor-zeroed. Evade:
                                        // evadeBreakAfterburnerDelay minus a random share of
                                        // ...AfterburnerDelayVariancePercent (FUN_062d93c0).
    float m_AfterburnerElapsed;           // +0x90. Ctor-zeroed; Commit() zeroes it.
                                        // DeltaTime sum; once it reaches m_AfterburnerDelay Update()
                                        // calls ThrustManager::SetThrustersActive(true)
                                        // (062d90a0-062d90c1, 062d9199-062d91ba).
    float m_TurnThrottle;                 // +0x94. Ctor default 1.0f. Scales the
                                        // steering command (062d8fa7). evadeBreakTurnThrottle /
                                        // buzzBreakTurnThrottle (FUN_062d9490).
    float m_RollThrottle;                 // +0x98. Ctor default 1.0f. The z of the
                                        // {0, 0, m_RollThrottle} command (062d9072, 062d9132).
                                        // evadeBreakRollThrottle / formationExitRollOutrunThrottle
                                        // (FUN_062d94a0).
};
static_assert(offsetof(CBreakAwayIdea, m_Picker) == 0x14, "CBreakAwayIdea::Picker offset");
static_assert(offsetof(CBreakAwayIdea, m_BreakStyle) == 0x34, "CBreakAwayIdea::BreakStyle offset");
static_assert(offsetof(CBreakAwayIdea, m_BreakAwayRange) == 0x38, "CBreakAwayIdea::BreakAwayRange offset");
static_assert(offsetof(CBreakAwayIdea, m_Flag3c) == 0x3c, "CBreakAwayIdea::Flag3c offset");
static_assert(offsetof(CBreakAwayIdea, m_Throttle) == 0x40, "CBreakAwayIdea::Throttle offset");
static_assert(offsetof(CBreakAwayIdea, m_Flag44) == 0x44, "CBreakAwayIdea::Flag44 offset");
static_assert(offsetof(CBreakAwayIdea, m_AttemptReverseTime) == 0x4c, "CBreakAwayIdea::AttemptReverseTime offset");
static_assert(offsetof(CBreakAwayIdea, m_ReverseDistance) == 0x54, "CBreakAwayIdea::ReverseDistance offset");
static_assert(offsetof(CBreakAwayIdea, m_ReverseHoldTime) == 0x58, "CBreakAwayIdea::ReverseHoldTime offset");
static_assert(offsetof(CBreakAwayIdea, m_Reversing) == 0x5c, "CBreakAwayIdea::bReversing offset");
static_assert(offsetof(CBreakAwayIdea, m_Frame60) == 0x60, "CBreakAwayIdea::Frame60 offset");
static_assert(offsetof(CBreakAwayIdea, m_IntervalElapsed) == 0x84, "CBreakAwayIdea::IntervalElapsed offset");
static_assert(offsetof(CBreakAwayIdea, m_AfterburnerDelay) == 0x8c, "CBreakAwayIdea::AfterburnerDelay offset");
static_assert(offsetof(CBreakAwayIdea, m_TurnThrottle) == 0x94, "CBreakAwayIdea::TurnThrottle offset");
static_assert(offsetof(CBreakAwayIdea, m_RollThrottle) == 0x98, "CBreakAwayIdea::RollThrottle offset");
static_assert(sizeof(CBreakAwayIdea) == 0x9c, "CBreakAwayIdea size (CBuzzBehavior's 0x258..0x2f4 upper bound meets the ctor's own +0x98 write)");

// DodgeMissileIdea::m_Mode1c (+0x1c), set by EvadeBehavior::OnUpdate's mode 4 from which of the
// Personality MissileReaction EvadeBreak / EvadeSlide / EvadeAfterburn reaction times the
// incoming missile is inside (SystemManagerTimerTable::MissileWithinReaction00 / 04 / 08).
enum DodgeMissileMode
{
    DODGE_MISSILE_AFTERBURN = 0,   // zero steering command, thrusters on
    DODGE_MISSILE_BREAK = 1,       // fly the perpendicular escape frame
    DODGE_MISSILE_SLIDE = 2,       // nudge sideways
};

// ============================================================================
// DodgeMissileIdea : public BaseIdea -- Common.dll RTTI name
// ".?AVDodgeMissileIdea@@". Ctor FUN_062d94b0 (vptr 063a0524 at .text:062d94dc;
// COL 063a9b88, CHD 063a9b78 numBaseClasses 2: single inheritance).
// ============================================================================
// Size 0x20: Update reads +0x1c (.text:062d964b), and the one embedder,
// FUN_062c7790 (EvadeBehavior's ctor), builds it at +0x1ac and its next member at
// +0x1cc (.text:062c77d6/062c77e6).
//
// Vtable .rdata:063a0524:
//   0 LAB_062d7920  BaseIdea::SetContext
//   1 LAB_062d94f0  Update (428 instructions, RET 4 on all five exits)
//   3 LAB_062d9a60  `MOV AX,0x56; RET`
//   4 LAB_062d9a70  Commit
//   2 / 5           BaseIdea's shared stubs
//
// A thin dispatcher: it turns one watched incoming object (m_MissileWatcher) and a
// mode (m_Mode1c) into nav commands through shared helpers
// (AiVolumeProbeApproachDirection, BuildOrientationBasis, BuildRandomSpreadFrame,
// TurnHelper::get_angular_throttle, ComputeBankedSteeringFrame). The dodge
// direction is normalize(DirToMissile x Axis), Axis being the ship's up or forward
// column depending on how head-on the missile is.
// ============================================================================
class CDodgeMissileIdea : public CBaseIdea  // retail: DodgeMissileIdea
{
public:
    CDodgeMissileIdea();

    // Slot 1, LAB_062d94f0. Returns 3 (no Object), 1 (nothing watched) or 0.
    int Update(float deltaTime) override;

    short GetKind() const override { return 0x56; }

    // Slot 4, LAB_062d9a70.
    void Commit() override;

    // FUN_062d9ae0 (.text:062d9ae0-062d9aff, RET 4): m_MissileWatcher.set(Object ? Object+8 :
    // null), retail's own `CMP EAX,[ECX]; JZ` dedup then a tail JMP into set_pointer.
    // No tag byte. Only caller: EvadeBehavior::Slot7 mode 4 (.text:062c7f30/7f62/7f75/7faa).
    void SetWatchObject(void const* object);

    // ---- Fields ----

    // +0x14, ends +0x1c. A bare BaseWatcher (the ctor zeroes only these two dwords,
    // .text:062d94d2/062d94d5), not an DirectionPicker.
    BaseWatcher m_MissileWatcher;

    // +0x1c. Update's switch (.text:062d964b-062d965f): 0, 1, 2; anything else
    // returns 0. Not ctor-initialized in retail; the port zeroes it. Written by
    // EvadeBehavior::Slot7 mode 4 through .text:0631d950 (`MOV [ECX+0x1c],EAX;
    // RET 4`, ICF-labelled CEquip::ConnectClientEquip) on this+0x1ac (062c7fb1)
    // with 1, 2 or 0.
    int m_Mode1c;
};
static_assert(offsetof(CDodgeMissileIdea, m_MissileWatcher) == 0x14, "CDodgeMissileIdea::MissileWatcher offset");
static_assert(offsetof(CDodgeMissileIdea, m_Mode1c) == 0x1c, "CDodgeMissileIdea::Mode1c offset");
static_assert(sizeof(CDodgeMissileIdea) == 0x20, "CDodgeMissileIdea size (host FUN_062c7790's 0x1ac..0x1cc sub-object span meets Update's own +0x1c read)");
