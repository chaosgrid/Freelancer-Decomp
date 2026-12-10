// PathfindManager: the AI path-finding and obstacle-avoidance manager of Common.dll, with its user
// zones and avoidance records.
//
// Its m_Avoidance member is the ObstacleAvoidance (AISteer.h).
//
// Retail: Common.dll, class PathfindManager.

#pragma once

#include "Exports.h"
#include "INIReader.h"
#include "Csys.h"
#include "Common/Geometry.h"
#include "AISteer.h"

#include <cstddef>

// PathfindManager::UserZone::Mode, which UserZoneContainsPoint tests, takes the values of
// pub::AI::CSetZoneBehaviorParams::ZoneMode.

// PathfindManager::m_AvoidRecordKind, the kind of avoidance record RefreshAvoidance built. Bit 0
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
// PathfindManager -- the per-ship AI path and obstacle state that IBehaviorManager owns
// (m_Pathfind). Server.dll's pub::AI::SubmitState calls the exported ClearUserZone /
// SubmitUserZone on it.
//
// The class has no vtable. The implicit destructor releases the two BaseWatcher members in
// reverse declaration order.
//
// Only ClearUserZone, GetUserZone and SubmitUserZone are exported (no constructor, no
// operator=), so the class carries no export macro.
//
// Members named after their offset have a known type but an unknown meaning. Definitions:
// PathfindManager.cpp and ObstacleAvoidance.cpp.
// ============================================================================
class PathfindManager
{
public:
    // ObstacleReaction::State.
    enum ReactionState
    {
        REACTION_DEFLECT = 0,  // ClassifyObstaclePhase committed a deflection point
        REACTION_ESCAPE = 1,   // ClassifyObstaclePhase committed a heading away from the obstacle
        REACTION_BLEND = 2,    // UpdateHeadingBlend turns the heading towards the target
        REACTION_IDLE = 3,     // no reaction
    };

    // SelectAvoidancePoint's result.
    enum AvoidPointResult
    {
        AVOID_POINT_FOUND = 0,
        AVOID_POINT_NONE = 2,
    };

    // ClassifyObstaclePhase's result. 1 to 3 are NudgeObstaclePathPoint's results (AISteer.h).
    enum ObstaclePhase
    {
        OBSTACLE_PHASE_COMMITTED = 0,    // a reaction was committed
        OBSTACLE_PHASE_TOO_CLOSE = 1,    // too close to the obstacle or aligned with it
        OBSTACLE_PHASE_NO_REROUTE = 2,   // the path keeps enough distance already
        OBSTACLE_PHASE_PATH_CLEAR = 3,   // the path does not pass the obstacle
        OBSTACLE_PHASE_NO_OBSTACLE = 4,  // nothing reacts
    };

    // The user zone Server.dll's pub::AI::SubmitState builds from CSetZoneBehaviorParams (see
    // Pub.cpp) and UserZoneContainsPoint tests. Nested in PathfindManager, as in the original.
    //   Mode       0 = sphere at TargetPoint / Radius, 1 = oriented box, 2 = live target,
    //              anything else = no test;
    //   Invert     the probe's answer is flipped when non-zero (tested as a whole dword);
    //   TargetKey  an object id; mode 2 looks it up in the owner's object database.
    struct UserZone
    {
        // Not exported: every module compiles its own copy. Sets the box's rotation to
        // identity and its centre to zero; no other field is initialised.
        UserZone()
        {
            MatrixSetIdentity(Box.xform.rotation);
            Box.xform.translation = {0.0f, 0.0f, 0.0f};
        }

        int Mode;                // 0 sphere / 1 box / 2 live target
        int Invert;              // non-zero flips the probe result
        Vector TargetPoint;      // mode 0 centre (mode 2 caches the live position here)
        float Radius;            // sphere radius (modes 0 and 2)
        // mode 1 box: orientation, centre and half extents (dim)
        ZoneFrame Box;
        unsigned int TargetKey;  // mode 2 object id, looked up with IObjDB::FindByID
    };

    // Not exported.
    explicit PathfindManager(IBehaviorManager* newOwner);

    COMMON_API void ClearUserZone();  // retail: clear_user_zone
    COMMON_API void SubmitUserZone(UserZone const& zone);  // retail: submit_user_zone
    COMMON_API bool GetUserZone(UserZone& outZone);  // retail: get_user_zone

    // True while the obstacle avoidance has no contact and no obstacle reaction is running.
    // SystemManager's tick stores it in ThrustManager::CruiseUnobstructed, the gate
    // EngageCruise checks.
    bool IsCruiseUnobstructed() const
    {
        bool obstructed = (m_Avoidance.HasContact == 1);
        if (m_Reaction.State != REACTION_IDLE && m_Reaction.InReaction)
            obstructed = true;
        return !obstructed;
    }

    // Not exported. Reached only through CBehavior::SetAvoidanceAllowed, which forwards to its
    // manager's PathfindManager. Only the low byte of value is read. Mask bit 1 latches it into
    // m_AvoidPointAllowed, bit 0 into m_ObstacleNudgeAllowed; a zero value then resets the
    // avoidance record (after handing the ThrustManager a zero nudge when bit 0 was given and
    // m_AvoidRecordKind has AVOID_RECORD_NUDGE set).
    void SetAvoidanceAllowed(int value, unsigned int mask);

    // Not exported. The per-tick update; its one caller is IBehaviorManager::UpdateBehaviorTick
    // with the tick's dt. Only for ship owner types: a 1 s zone-property probe
    // (m_ZoneStatusFlags / m_ZoneProperties), a reset of the obstacle state while Idle, Launch,
    // FreeFlight or no behavior runs, the 0.1 s RefreshAvoidance and the nudge hand-off to the
    // ThrustManager, then (with m_ObstacleAvoidanceEnabled and m_AvoidPointAllowed set)
    // UpdateHeadingBlend and the ObstacleAvoidance tick on its own period.
    void Update(float dt);

    // Not exported. Rebuilds the avoidance record: a point from SelectAvoidancePoint
    // (AVOID_RECORD_POINT), else for fighters, freighters and transports a nudge direction from
    // SelectObstacleDirection (AVOID_RECORD_NUDGE, the obstacle watched in
    // m_AvoidObstacleWatcher), else nothing (AVOID_RECORD_NONE).
    void RefreshAvoidance();

    // Not exported. AVOID_POINT_FOUND with *outPoint / *outScale / *outKind filled
    // (AVOID_SOURCE_USER_ZONE, AVOID_SOURCE_REACTION or AVOID_SOURCE_AVOIDANCE), AVOID_POINT_NONE
    // when nothing applies (*outKind then AVOID_SOURCE_NONE on the avoidance path).
    AvoidPointResult SelectAvoidancePoint(Vector* outPoint, float* outScale, AvoidSource* outKind);

    // Not exported. 0 with a nudge direction and the obstacle it avoids (m_NudgeObstacleFound
    // set, m_NudgeObstacleID its id), 2 otherwise.
    int SelectObstacleDirection(Vector* outDirection, IObjRW** outObstacle, unsigned excludeID);

    // Not exported. Is probePoint inside the user zone? A zone that is not active
    // (m_UserZoneActive clear) admits everything; Invert flips the answer. The original has a
    // second float* argument that it never reads; it is dropped here.
    bool UserZoneContainsPoint(Vector const* probePoint);

    // Not exported. 0 with the unit direction from the owner towards the user zone (away from
    // it when Invert is set) in *outDir, 2 when the zone is inactive or does not apply.
    int GetUserZoneApproachDirection(Vector* outDir);

    // Not exported. Resets m_Reaction, then picks the obstacle whose deflection capsule
    // (padded by 750 / 250 and m_CoastDistanceFrom300) holds the ship and lies closest to the target from
    // the own scan list and a 20000-radius spatial query; commits a REACTION_ESCAPE or asks
    // NudgeObstaclePathPoint for a deflection point (REACTION_DEFLECT). Definition:
    // ObstacleAvoidance.cpp.
    ObstaclePhase ClassifyObstaclePhase();

    // OBSTACLE_PHASE_COMMITTED latches m_Reaction.Heading into m_BlendStart and restarts the
    // 4 s m_BlendTimer; OBSTACLE_PHASE_TOO_CLOSE, an expired timer or a clear m_BlendEnabled
    // reset m_Reaction (REACTION_IDLE, Heading 0); otherwise m_Reaction.Heading turns from
    // m_BlendStart towards m_TargetPosition by the elapsed fraction of the blend (snapping when
    // within acos(0.999)), REACTION_BLEND. Definition: ObstacleAvoidance.cpp.
    void UpdateHeadingBlend(float dt);

    // The obstacle reaction ClassifyObstaclePhase commits and UpdateHeadingBlend turns. The
    // PathfindManager constructor runs ResetState on it. Field names follow AISteer.h's
    // heading-blend table.
    struct ObstacleReaction
    {
        // State = REACTION_IDLE, LastObstacleTag = 0, Heading = 0 (stored z, y, x), InReaction
        // and CloseEncounter false. ActiveSlot is not touched.
        void ResetState();

        ReactionState State;
        unsigned int LastObstacleTag;
        Vector Heading;
        bool InReaction;
        bool CloseEncounter;
        ObstacleAvoidance::Slot ActiveSlot;    // never written by the constructor
    };

private:
    // Member offsets in the comments are the original's; the port leaves out the unused members noted below.
    // Rebuilt by Update's zone probe: 1 when the probe sphere's zone properties have a bit of
    // 0x7000, | 8 while m_Avoidance has a contact. ctor: 0.
    int m_ZoneStatusFlags;                       // +0x000
    int m_ZoneProperties;                        // +0x004 Update's GetSphereProperties result; ctor: 0
    bool m_UserZoneActive;                      // +0x008 SubmitUserZone sets, ClearUserZone clears
    UserZone m_Zone;                             // +0x00C
    // An object id the avoidance ignores (SelectAvoidancePoint skips an avoidance contact with
    // this id; RefreshAvoidance passes it to SelectObstacleDirection). Written by
    // CBaseIdea::PublishTargetID, cleared by CBehavior::OnDisengage. ctor: 0.
    int m_AvoidExcludeID;                        // +0x064
    unsigned int m_NextDeflectionSlot;           // +0x068 round-robin cursor into m_DeflectionSlots
    unsigned int m_RecentObstacleIDs[8];         // +0x06C ctor: all 0
    // The element constructor is empty, so nothing in the array is initialised.
    ObstacleAvoidance::Slot m_DeflectionSlots[8]; // +0x08C
    ObstacleReaction m_Reaction;                 // +0x16C
    float m_BlendTimer;                          // +0x1A0 ctor: 0
    Vector m_BlendStart;                         // +0x1A4 ctor: (0, 1, 0)
    bool m_BlendEnabled;                        // +0x1B0 ctor: 0
    Vector m_TargetPosition;                     // +0x1B4 never written by the ctor
    IBehaviorManager* m_Owner;                   // +0x1C0
    unsigned int m_OwnerType;                    // +0x1C4 the owner object's GetType
    BaseWatcher m_Watcher1C8;                    // +0x1C8
    // The original has a Vector here (+0x1D0) that the constructor zeroes; nothing reads it.
    // The original has an int here (+0x1DC) that the constructor zeroes; nothing reads it.
    // Three phase-offset clocks of Update (each ctor-seeded to rand() / 32768 * its period):
    // the zone probe (1 s), the ObstacleAvoidance tick (0.5 s, 0.1 s while it is active or has
    // a contact) and the RefreshAvoidance rebuild of the +0x214 record (0.1 s).
    float m_ZoneProbeTimer;                      // +0x1E0
    float m_ZoneProbePeriod;                     // +0x1E4 1.0f
    float m_AvoidanceTickTimer;                  // +0x1E8
    float m_AvoidanceTickPeriod;                 // +0x1EC 0.5f / 0.1f
    // The original has an int here (+0x1F0) that the constructor zeroes; nothing reads it.
    float m_MaxEngineSpeed;                      // +0x1F4 the owner's GetSpeed(1.0f, engine); 80.0f before that
    // GetDistanceTravelled(throttle 0, from speed, 1000, engine): the coasting distance from
    // m_MaxEngineSpeed and from 300. 0 when GetSpeed answered -1. ClassifyObstaclePhase pads
    // its capsules by half of m_CoastDistanceFrom300.
    float m_MaxSpeedCoastDistance;               // +0x1F8
    float m_CoastDistanceFrom300;                // +0x1FC
public:
    Vector CachedTargetPosition;               // +0x200 ctor: 0; ClassifyObstaclePhase reads it
private:
    float m_AvoidRecordTimer;                    // +0x20C
    float m_AvoidRecordPeriod;                   // +0x210 0.1f
    // +0x214..+0x243: the avoidance record RefreshAvoidance rebuilds and the Ideas read.
    // Kind: 0 none, 1 a nudge direction (m_AvoidNudgeDirection, handed to the ThrustManager),
    // 2 a point to steer at (m_AvoidTargetPoint / m_AvoidPointScale; DodgeIdea and FaceIdea).
    int m_AvoidRecordKind;                       // +0x214 ctor: 0
    BaseWatcher m_AvoidObstacleWatcher;          // +0x218 the obstacle the nudge steers around
    Vector m_AvoidNudgeDirection;                // +0x220 ctor: 0 (stored z, y, x)
    Vector m_AvoidTargetPoint;                   // +0x22C ctor: 0 (stored z, y, x)
    unsigned char m_AvoidPointContact;           // +0x238 ctor: 0; RefreshAvoidance copies Avoidance.HasContact's raw byte
    float m_AvoidPointScale;                     // +0x23C ctor: 1.0f
    AvoidSource m_AvoidRecordSource;             // +0x240 ctor: NONE
    bool m_BlendAvoidNudge;                     // +0x244 nudge blended in by Update (else set once directly); ctor: 0
    // pub::AI::SubmitState's CSetFlagParams flag 0 stores a raw byte here. Clear, it stops the
    // avoidance point, the obstacle nudge, the heading blend and the ObstacleAvoidance tick.
    // ctor: 1.
    unsigned char m_ObstacleAvoidanceEnabled;   // +0x245
    int m_NudgeObstacleTypeMask;                 // +0x248 SystemManagerTimerTable::FindClosestObstacleToAvoid's type mask; ctor: -1
    // SetAvoidanceAllowed's two latches (raw bytes, ctor: 1): mask bit 0 gates
    // SelectObstacleDirection, bit 1 SelectAvoidancePoint and Update's heading blend / avoidance tick.
    unsigned char m_ObstacleNudgeAllowed;       // +0x24C
    // The original has an int here (+0x250) that the constructor sets to OBJ_SHIP_MASK; nothing reads it.
    unsigned char m_AvoidPointAllowed;          // +0x254
    bool m_NudgeObstacleFound;                  // +0x255 SelectObstacleDirection found one; ctor: 0
    int m_NudgeObstacleID;                       // +0x258 its id; ctor: 0
    AvoidSource m_LastAvoidPointKind;            // +0x25C SelectAvoidancePoint's last *outKind; ctor: NONE
    unsigned int m_CachedObstacleID;             // +0x260 ctor: 0
    bool m_HasCachedObstacle;                   // +0x264 ctor: 0
    ObstacleAvoidance m_Avoidance;               // +0x268

public:
    void SetAvoidExcludeID(int value) { m_AvoidExcludeID = value; }
    // Stores x, y, z one component at a time.
    void SetCachedTargetPosition(float x, float y, float z)
    {
        CachedTargetPosition.x = x;
        CachedTargetPosition.y = y;
        CachedTargetPosition.z = z;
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
};

struct IObjDB;
