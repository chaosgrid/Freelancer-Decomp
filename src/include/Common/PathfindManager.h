// PathfindManager: the AI path-finding and obstacle-avoidance manager of Common.dll, with its user
// zones and avoidance records.
//
// PathfindManager+0x268 holds the ObstacleAvoidance (AISteer.h).
//
// Retail: Common.dll, class PathfindManager.

#pragma once

#include "Exports.h"
#include "INIReader.h"      // Vector
#include "Csys.h"     // Matrix
#include "Common/Geometry.h" // ZoneFrame (UserZone::box)
#include "AISteer.h"  // ObstacleAvoidance, IBehaviorManager

#include <cstddef>

// PathfindManager::UserZone::Mode (+0x00), what UserZoneContainsPoint (FUN_062db830) tests
// against, takes pub::AI::SetZoneBehaviorParams::ZoneMode.

// PathfindManager::m_AvoidRecordKind (+0x214), the kind of avoidance record RefreshAvoidance built. Bit 0
// marks a nudge record and bit 1 a point record (callers test the bits as well as comparing).
enum AvoidRecordKind
{
    AVOID_RECORD_NONE = 0,
    AVOID_RECORD_NUDGE = 1,   // m_AvoidNudgeDirection, handed to the ThrustManager
    AVOID_RECORD_POINT = 2,   // m_AvoidTargetPoint / m_AvoidPointScale, steered at by DodgeIdea and FaceIdea
};

// Where PathfindManager's avoidance record came from (m_AvoidRecordSource): SelectAvoidancePoint's
// kind for a point record (also m_LastAvoidPointKind), or a nudge.
enum AvoidSource
{
    AVOID_SOURCE_NONE = 0,
    AVOID_SOURCE_AVOIDANCE = 1,   // the ObstacleAvoidance contact's avoid point
    AVOID_SOURCE_USER_ZONE = 2,   // 100 units along the user-zone exit direction
    AVOID_SOURCE_REACTION = 3,    // 100 units along the obstacle reaction's heading
    AVOID_SOURCE_NUDGE = 4,       // a nudge around the obstacle SelectObstacleDirection found
};

// ============================================================================
// PathfindManager -- the per-ship AI path/obstacle state IBehaviorManager owns at +0x0C.
//
// Identity: IBehaviorManager's ctor FUN_062d2220 does `PUSH 0x580; CALL operator_new;
// PUSH ESI; MOV ECX,EAX; CALL FUN_062db3b0` and stores the result at IBehaviorManager+0x0C
// (.text:062d2327-062d2369). Server.dll's pub::AI::SubmitState loads that word into ECX and
// calls the exported PathfindManager::clear_user_zone / submit_user_zone on it
// (Server .text:06d5c999, 06d5c9ef, 06d5cb00, 06d5cb42), so FUN_062db3b0 is
// PathfindManager::PathfindManager(IBehaviorManager*) and the object is 0x580 bytes.
// No RTTI: the class has no vtable (the ctor never writes one; +0x00 is a plain dword).
//
// Destructor: never emitted out of line. IBehaviorManager's dtor FUN_062d2530 inlines it at
// .text:062d2573-062d25bc: `if (+0x218) set_pointer(0)`, `if (+0x1c8) set_pointer(0)`, then
// operator delete -- i.e. the implicit destructor of the two BaseWatcher members below, in
// reverse declaration order. The port's implicit destructor does exactly that.
//
// EXPORTS: member-level. Retail exports clear_user_zone / get_user_zone / submit_user_zone and
// nothing else of the class (no ctor, no operator=), so the class carries no export macro.
//
// Layout: every field below is placed from the ctor's own stores and, where named, from the
// readers cited on the field. Offset-named members are fields whose type is confirmed but
// whose meaning is not recovered. Definitions: PathfindManager.cpp and
// ObstacleAvoidance.cpp.
// ============================================================================
class PathfindManager
{
public:
    // Size from get_user_zone / submit_user_zone's dword copy loops (0x16 dwords = 0x58
    // bytes). Nested in PathfindManager, as the retail mangling says
    // (UUserZone@1@ in ?get_user_zone@PathfindManager@@QAE_NAAUUserZone@1@@Z).
    //
    // Field meanings come from the one reader of the zone, the volume probe FUN_062db830
    // (UserZoneContainsPoint), which reads it in place at PathfindManager+0x0C:
    //   Mode       0 = sphere at TargetPoint / Radius, 1 = oriented box, 2 = live target,
    //              anything else = no test;
    //   Invert     the probe's answer is flipped when non-zero (tested as a whole dword);
    //   targetKey  an object id; mode 2 looks it up with Owner->ObjectDb->FindByID(&targetKey).
    // Its one builder, Server.dll pub::AI::SubmitState (.text:06d5c957..06d5cb56), fills
    // exactly these fields from SetZoneBehaviorParams (see Pub.cpp).
    struct UserZone
    {
        // Not exported: every module compiles its own copy. Common's is FUN_062db740
        // (called on PathfindManager+0x24 == Zone+0x18 at .text:062db3da): the matrix at
        // +0x00..+0x20 of the record set to identity (+0x00/+0x10/+0x20 = 1.0f, the other
        // six words 0) and the Vector at +0x24..+0x2C zeroed -- i.e. the box's rotation =
        // identity, its centre = 0. Server's copy is FUN_06d0a850 (identity matrix at S+0x6c)
        // followed by three inline zero stores to the Vector (.text:06d5c969..06d5c97f). No
        // other field is initialised.
        UserZone()
        {
            MatrixSetIdentity(box.xform.rotation);
            box.xform.translation = {0.0f, 0.0f, 0.0f};
        }

        int mode;                // +0x00  0 sphere / 1 box / 2 live target
        int invert;              // +0x04  non-zero flips the probe result
        Vector targetPoint;      // +0x08  mode 0 centre (mode 2 caches the live position here)
        float radius;            // +0x14  sphere radius (modes 0 and 2)
        // +0x18  mode 1 box: orientation +0x18, centre +0x3C, half extents (dim) +0x48
        ZoneFrame box;
        unsigned int targetKey;  // +0x54  mode 2 object id (IObjDB::FindByID(&targetKey) via Owner+0xEC)
    };

    // FUN_062db3b0. Not exported.
    explicit PathfindManager(IBehaviorManager* newOwner);

    // 0x062db820 ?clear_user_zone@PathfindManager@@QAEXXZ
    COMMON_API void ClearUserZone();  // retail: clear_user_zone
    // 0x062db800 ?submit_user_zone@PathfindManager@@QAEXABUUserZone@1@@Z
    COMMON_API void SubmitUserZone(UserZone const& zone);  // retail: submit_user_zone
    // 0x062c5ac0 ?get_user_zone@PathfindManager@@QAE_NAAUUserZone@1@@Z (non-const: QAE)
    COMMON_API bool GetUserZone(UserZone& outZone);  // retail: get_user_zone

    // FUN_062de160, not exported, fastcall on `this`, 16 instructions:
    //   AL = (byte [ECX+0x574] == 1);                        // Avoidance.m_HasContact
    //   if ([ECX+0x16c] != 3 && byte [ECX+0x180] != 0) AL = 1; // Reaction.State / m_InReaction
    //   return AL == 0;                                       // SETZ
    // True while the obstacle avoidance has no contact and no obstacle reaction is running.
    // Callers: SystemManager's tick (.text:062e677e) stores it in ThrustManager::m_CruiseUnobstructed,
    // the gate engage_cruise checks; .text:062d3c01 and .text:062fe296. Retail name unknown.
    bool IsCruiseUnobstructed() const
    {
        bool obstructed = (m_Avoidance.m_HasContact == 1);
        if (m_Reaction.m_State != 3 && m_Reaction.m_InReaction)
            obstructed = true;
        return !obstructed;
    }

    // FUN_062dd3d0, not exported, thiscall, `RET 8`, 108 instructions. Reached only through Behavior::SetAvoidanceAllowed
    // (FUN_062d21d0, 20 call sites across the Behavior family), which tail-jumps here with
    // this = Behavior+0x20 (IBehaviorManager) -> +0x0C. Only the low byte of Value is read
    // (`MOV CL,byte ptr [ESP+param_1]`). Mask bit 1 latches it into m_AvoidPointAllowed, bit 0 into
    // m_ObstacleNudgeAllowed; a zero Value then resets the +0x214..+0x243 record (after notifying the
    // ThrustManager with a zero vector when bit 0 was given and m_AvoidRecordKind bit 0 was set).
    // Retail name unknown; the port name follows the Behavior-side callers.
    void SetAvoidanceAllowed(int value, unsigned int mask);

    // FUN_062dd760, not exported, __thiscall, RET 4. The per-tick update; its one caller is
    // IBehaviorManager::UpdateBehaviorTick (.text:062d2d00) with the tick's Dt. Only for an
    // owner type in 0x7f0000: a 1 s zone-property probe (m_ZoneStatusFlags / m_ZoneProperties), a reset
    // of the obstacle state while behaviour 6 / 8 / 0x13 / -1 runs, the 0.1 s
    // RefreshAvoidance and the nudge hand-off to the ThrustManager, then (with m_ObstacleAvoidanceEnabled and
    // m_AvoidPointAllowed set) UpdateShipHeadingBlend and the ObstacleAvoidance tick on its own period.
    void Update(float dt);

    // FUN_062dd580, not exported, __thiscall, RET 0. Rebuilds the +0x214 record: a point
    // from SelectAvoidancePoint (m_AvoidRecordKind = 2), else for owner types in 0x130000 a nudge
    // direction from SelectObstacleDirection (m_AvoidRecordKind = 1, the obstacle watched in
    // m_AvoidObstacleWatcher), else nothing (m_AvoidRecordKind = 0).
    void RefreshAvoidance();

    // FUN_062dda10, not exported, __thiscall, RET 0xc. 0 with *OutPoint / *OutScale /
    // *OutKind filled (kind 2 = user-zone exit, 3 = obstacle reaction, 1 = avoidance
    // point), 2 when nothing applies (*OutKind then 0 on the avoidance path).
    int SelectAvoidancePoint(Vector* outPoint, float* outScale, AvoidSource* outKind);

    // FUN_062de050, not exported, __thiscall, RET 0xc. 0 with a nudge direction and the
    // obstacle it avoids (m_NudgeObstacleFound = 1, m_NudgeObstacleID = its id), 2 otherwise.
    int SelectObstacleDirection(Vector* outDirection, IObjRW** outObstacle, unsigned excludeID);

    // FUN_062db830, not exported, __thiscall, RET 8 (the second stack argument is a float*
    // the body never reads; dropped). Is ProbePoint inside the user zone? A zone that is not
    // active (m_UserZoneActive clear) admits everything; Invert flips the answer.
    bool UserZoneContainsPoint(Vector const* probePoint);

    // FUN_062ddcd0 (also reached through the thunk 0x062de040), not exported, __thiscall,
    // RET 4. 0 with the unit direction from the owner towards the user zone (away from it when
    // Invert is set) in *OutDir, 2 when the zone is inactive or does not apply.
    int GetUserZoneApproachDirection(Vector* outDir);

    // FUN_062dc840, not exported, __thiscall. Resets Reaction, then picks the obstacle whose deflection capsule
    // (padded by 750 / 250 and m_CoastDistanceFrom300) holds the ship and lies closest to the target from
    // the own scan list and a 20000-radius spatial query; commits a State 1 escape or asks
    // NudgeObstaclePathPoint for a deflection point (State 0). 4 = nothing reacts, 0 = a commit,
    // otherwise NudgeObstaclePathPoint's non-zero result. Definition: ObstacleAvoidance.cpp.
    int ClassifyObstaclePhase();

    // FUN_062dc590, RET 4.
    // Phase 0 latches Reaction.Heading into m_BlendStart and restarts the 4 s m_BlendTimer; phase 1,
    // an expired timer or a clear m_BlendEnabled reset Reaction (State 3, Heading 0); otherwise
    // Reaction.Heading turns from m_BlendStart towards TargetPosition by the elapsed fraction of
    // the blend (snapping when within acos(0.999)), State 2. Definition:
    // ObstacleAvoidance.cpp.
    void UpdateHeadingBlend(float dt);

    // The sub-record at +0x16C. Its ctor is inlined into PathfindManager's: the member at
    // record+0x1C gets the ICF-folded empty ctor 0x06261260 (`MOV EAX,ECX; RET`), then
    // FUN_062db7a0 (ResetState) runs on the record; it is also called from .text:062dd87b.
    // Field names follow AISteer.h's heading-blend table (readers
    // ClassifyObstaclePhase / UpdateHeadingBlend, PathfindManager+0x16C..+0x19F).
    // Retail size 0x34.
    struct ObstacleReaction
    {
        // FUN_062db7a0: State = 3, m_LastObstacleTag = 0, Heading = 0 (stored +0x10, +0x0C,
        // +0x08), m_InReaction = 0, m_CloseEncounter = 0. m_ActiveSlot is not touched.
        void ResetState();

        int m_State;                             // +0x00  (PathfindManager+0x16C) 3 = idle
        unsigned int m_LastObstacleTag;          // +0x04  (+0x170)
        Vector m_Heading;                        // +0x08  (+0x174)
        bool m_InReaction;                      // +0x14  (+0x180)
        bool m_CloseEncounter;                  // +0x15  (+0x181)
        ObstacleAvoidance::Slot m_ActiveSlot;    // +0x18  (+0x184) never written by the ctor
    };

private:
    // +0x000: rebuilt by Update's zone probe: 1 when the probe sphere's zone properties have a
    // bit of 0x7000, | 8 while Avoidance has a contact. ctor: 0 (.text:062db54c).
    int m_ZoneStatusFlags;                       // +0x000
    int m_ZoneProperties;                        // +0x004 Update's GetSphereProperties result; ctor: 0 (.text:062db644)
    bool m_UserZoneActive;                      // +0x008 submit_user_zone sets, clear_user_zone clears
    UserZone m_Zone;                             // +0x00C
    // +0x064: an object id the avoidance ignores (SelectAvoidancePoint skips an avoidance
    // contact with this id; RefreshAvoidance passes it to SelectObstacleDirection). Written by
    // BaseIdea::PublishTargetId, cleared by Behavior::OnDisengage. ctor: 0 (.text:062db519).
    int m_AvoidExcludeID;                        // +0x064
    unsigned int m_NextDeflectionSlot;           // +0x068 round-robin cursor into m_DeflectionSlots
    unsigned int m_RecentObstacleIDs[8];         // +0x06C ctor: REP STOSD 8 x 0 (.text:062db3f4)
    // Built with `eh vector constructor iterator(this+0x8c, 0x1c, 8, 0x06261260)`: the
    // element ctor is the ICF-folded empty body, so nothing in the array is initialised.
    ObstacleAvoidance::Slot m_DeflectionSlots[8]; // +0x08C
    ObstacleReaction m_Reaction;                 // +0x16C
    float m_BlendTimer;                          // +0x1A0 ctor: 0
    Vector m_BlendStart;                         // +0x1A4 ctor: (0, 1, 0) (.text:062db711-062db71d)
    bool m_BlendEnabled;                        // +0x1B0 ctor: 0
    Vector m_TargetPosition;                     // +0x1B4 never written by the ctor
    IBehaviorManager* m_Owner;                   // +0x1C0
    unsigned int m_OwnerType;                    // +0x1C4 Owner object's IObjInspect::get_type (.text:062db57a)
    BaseWatcher m_Watcher1C8;                    // +0x1C8 destroyed by FUN_062d2530 (.text:062d259b)
    Vector m_Field1D0;                          // +0x1D0 ctor: 0 (stored z, y, x); no reader
    int m_Field1DC;                             // +0x1DC ctor: 0; no reader
    // Three phase-offset clocks of Update (each ctor-seeded to rand() / 32768 * its period):
    // the zone probe (1 s), the ObstacleAvoidance tick (0.5 s, 0.1 s while it is active or has
    // a contact) and the RefreshAvoidance rebuild of the +0x214 record (0.1 s).
    float m_ZoneProbeTimer;                      // +0x1E0
    float m_ZoneProbePeriod;                     // +0x1E4 1.0f
    float m_AvoidanceTickTimer;                  // +0x1E8
    float m_AvoidanceTickPeriod;                 // +0x1EC 0.5f / 0.1f
    int m_Field1F0;                             // +0x1F0 ctor: 0; no reader
    float m_MaxEngineSpeed;                      // +0x1F4 Owner get_speed(1.0f, Engine) (seeded 80.0f first)
    // get_distance_travelled(throttle 0, from speed, 1000, Engine): the coasting distance from
    // m_MaxEngineSpeed and from 300. 0 when get_speed answered -1. ClassifyObstaclePhase pads
    // its capsules by half of m_CoastDistanceFrom300.
    float m_MaxSpeedCoastDistance;               // +0x1F8
    float m_CoastDistanceFrom300;                // +0x1FC
    Vector m_CachedTargetPosition;               // +0x200 ctor: 0; ClassifyShipObstaclePhase reads it
    float m_AvoidRecordTimer;                    // +0x20C
    float m_AvoidRecordPeriod;                   // +0x210 0.1f
    // +0x214..+0x243: the avoidance record RefreshAvoidance rebuilds and the Ideas read.
    // Kind: 0 none, 1 a nudge direction (m_AvoidNudgeDirection, handed to the ThrustManager),
    // 2 a point to steer at (m_AvoidTargetPoint / m_AvoidPointScale; DodgeIdea and FaceIdea).
    int m_AvoidRecordKind;                       // +0x214 ctor: 0
    BaseWatcher m_AvoidObstacleWatcher;          // +0x218 the nudged-around obstacle; ctor FUN_062de190(nullptr); destroyed by FUN_062d2530 (.text:062d2580)
    Vector m_AvoidNudgeDirection;                // +0x220 ctor: 0 (stored z, y, x)
    Vector m_AvoidTargetPoint;                   // +0x22C ctor: 0 (stored z, y, x)
    unsigned char m_AvoidPointContact;           // +0x238 ctor: 0; RefreshAvoidance copies Avoidance.m_HasContact's raw byte
    float m_AvoidPointScale;                     // +0x23C ctor: 1.0f
    AvoidSource m_AvoidRecordSource;             // +0x240 ctor: NONE
    bool m_BlendAvoidNudge;                     // +0x244 nudge blended in by Update (else set once directly); ctor: 0
    // +0x245: pub::AI::SubmitState's SetFlagParams m_FlagID 0 stores the raw uint8_t there
    // (Server .text:06d5c93c); Common tests it as a byte (TEST AL,AL at .text:062dd937,
    // 062dda17, 062de058). Clear, it stops the avoidance point, the obstacle nudge, the
    // heading blend and the ObstacleAvoidance tick. ctor: 1.
    unsigned char m_ObstacleAvoidanceEnabled;   // +0x245
    int m_NudgeObstacleTypeMask;                 // +0x248 SystemManagerTimerTable::FindClosestObstacleToAvoid's type mask; ctor: -1
    // SetAvoidanceAllowed's two latches (raw bytes, ctor: 1): mask bit 0 gates
    // SelectObstacleDirection, bit 1 SelectAvoidancePoint and Update's heading blend / avoidance tick.
    unsigned char m_ObstacleNudgeAllowed;       // +0x24C
    int m_Field250;                             // +0x250 ctor: 0x7f0000 (OBJ_SHIP_MASK); no reader
    unsigned char m_AvoidPointAllowed;          // +0x254
    bool m_NudgeObstacleFound;                  // +0x255 SelectObstacleDirection found one; ctor: 0
    int m_NudgeObstacleID;                       // +0x258 its id; ctor: 0
    AvoidSource m_LastAvoidPointKind;            // +0x25C SelectAvoidancePoint's last *OutKind; ctor: NONE
    unsigned int m_CachedObstacleID;             // +0x260 ctor: 0
    bool m_HasCachedObstacle;                   // +0x264 ctor: 0
    ObstacleAvoidance m_Avoidance;               // +0x268 (0x318 bytes -- ends exactly at 0x580)

public:
    void SetAvoidExcludeID(int value) { m_AvoidExcludeID = value; }
    const Vector& GetCachedTargetPosition() const { return m_CachedTargetPosition; }
    void SetCachedTargetPosition(const Vector& value) { m_CachedTargetPosition = value; }
    // Stores x, y, z one component at a time.
    void SetCachedTargetPosition(float x, float y, float z)
    {
        m_CachedTargetPosition.x = x;
        m_CachedTargetPosition.y = y;
        m_CachedTargetPosition.z = z;
    }
    int GetAvoidRecordKind() const { return m_AvoidRecordKind; }
    const Vector& GetAvoidTargetPoint() const { return m_AvoidTargetPoint; }
    float GetAvoidPointScale() const { return m_AvoidPointScale; }
    AvoidSource GetAvoidRecordSource() const { return m_AvoidRecordSource; }
    void SetObstacleAvoidanceEnabled(unsigned char value) { m_ObstacleAvoidanceEnabled = value; }
    void SetNudgeObstacleTypeMask(int value) { m_NudgeObstacleTypeMask = value; }
    unsigned int GetCachedObstacleID() const { return m_CachedObstacleID; }
    bool HasCachedObstacle() const { return m_HasCachedObstacle; }

    void SetObjectDB(IObjDB* objectDB);

private:
    struct LayoutCheck;
};

struct PathfindManager::LayoutCheck
{
    static_assert(offsetof(PathfindManager, m_UserZoneActive) == 0x008, "PathfindManager+0x008 bUserZoneActive");
    static_assert(offsetof(PathfindManager, m_Zone) == 0x00C, "PathfindManager+0x00C Zone");
    static_assert(offsetof(PathfindManager, m_AvoidExcludeID) == 0x064, "PathfindManager+0x064");
    static_assert(offsetof(PathfindManager, m_NextDeflectionSlot) == 0x068, "PathfindManager+0x068");
    static_assert(offsetof(PathfindManager, m_RecentObstacleIDs) == 0x06C, "PathfindManager+0x06C");
    static_assert(offsetof(PathfindManager, m_DeflectionSlots) == 0x08C, "PathfindManager+0x08C");
    static_assert(offsetof(PathfindManager, m_Reaction) == 0x16C, "PathfindManager+0x16C");
    static_assert(offsetof(PathfindManager, m_BlendTimer) == 0x1A0, "PathfindManager+0x1A0");
    static_assert(offsetof(PathfindManager, m_BlendStart) == 0x1A4, "PathfindManager+0x1A4");
    static_assert(offsetof(PathfindManager, m_BlendEnabled) == 0x1B0, "PathfindManager+0x1B0");
    static_assert(offsetof(PathfindManager, m_TargetPosition) == 0x1B4, "PathfindManager+0x1B4");
    static_assert(offsetof(PathfindManager, m_Owner) == 0x1C0, "PathfindManager+0x1C0 Owner");
    static_assert(offsetof(PathfindManager, m_OwnerType) == 0x1C4, "PathfindManager+0x1C4");
    static_assert(offsetof(PathfindManager, m_Watcher1C8) == 0x1C8, "PathfindManager+0x1C8");
    static_assert(offsetof(PathfindManager, m_Field1D0) == 0x1D0, "PathfindManager+0x1D0");
    static_assert(offsetof(PathfindManager, m_ZoneProbeTimer) == 0x1E0, "PathfindManager+0x1E0");
    static_assert(offsetof(PathfindManager, m_MaxEngineSpeed) == 0x1F4, "PathfindManager+0x1F4");
    static_assert(offsetof(PathfindManager, m_CachedTargetPosition) == 0x200, "PathfindManager+0x200");
    static_assert(offsetof(PathfindManager, m_AvoidRecordTimer) == 0x20C, "PathfindManager+0x20C");
    static_assert(offsetof(PathfindManager, m_AvoidRecordKind) == 0x214, "PathfindManager+0x214");
    static_assert(offsetof(PathfindManager, m_AvoidObstacleWatcher) == 0x218, "PathfindManager+0x218");
    static_assert(offsetof(PathfindManager, m_AvoidPointContact) == 0x238, "PathfindManager+0x238");
    static_assert(offsetof(PathfindManager, m_BlendAvoidNudge) == 0x244, "PathfindManager+0x244");
    static_assert(offsetof(PathfindManager, m_ObstacleAvoidanceEnabled) == 0x245, "PathfindManager+0x245");
    static_assert(offsetof(PathfindManager, m_NudgeObstacleTypeMask) == 0x248, "PathfindManager+0x248");
    static_assert(offsetof(PathfindManager, m_Field250) == 0x250, "PathfindManager+0x250");
    static_assert(offsetof(PathfindManager, m_NudgeObstacleFound) == 0x255, "PathfindManager+0x255");
    static_assert(offsetof(PathfindManager, m_CachedObstacleID) == 0x260, "PathfindManager+0x260");
    static_assert(offsetof(PathfindManager, m_HasCachedObstacle) == 0x264, "PathfindManager+0x264");
    static_assert(offsetof(PathfindManager, m_Avoidance) == 0x268, "PathfindManager+0x268 Avoidance");
    static_assert(offsetof(PathfindManager, m_Avoidance) + offsetof(ObstacleAvoidance, m_HasContact) == 0x574,
                  "PathfindManager+0x574 Avoidance.HasContact (FUN_062de160)");
};
static_assert(sizeof(PathfindManager) == 0x580,
    "PathfindManager must match retail's operator_new(0x580) at .text:062d2327");

// FUN_062db7c0 (sole caller FUN_062d2830 at .text:062d2879), thiscall on the
// PathfindManager, `RET 4`. With a database: Avoidance.m_PhysSystemID (+0x26C) =
// ObjectDb->GetZoneDB()->slot 0() -- retail makes the GetZoneDB / slot-0 pair twice and keeps
// the second result (.text:062db7cc-062db7e6). Without one: m_PhysSystemID = 0. The zone
// database's type has no published interface; its slot 0 is the PhySys system id getter the
// launcher line-of-fire probe also calls (AIFireControl.cpp).
struct IObjDB;
