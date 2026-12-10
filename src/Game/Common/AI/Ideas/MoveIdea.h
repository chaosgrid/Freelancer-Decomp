// CMoveIdea: the idea that flies the ship to a point, along a direction or toward a watched
// object and stops it there, with the MoveMode, MoveTargetKind and MoveStopStyle values it uses.
//
// Retail: Common.dll, class MoveIdea.

#pragma once

#include "Idea.h"

#include <cstddef>

// CMoveIdea::m_Mode, chosen by SetMode. It picks the thrust equipment SetThrottleScale projects
// with (THRUST_EQUIP_ENGINE / THRUST_EQUIP_TRADELANE / THRUST_EQUIP_CRUISE) and what Update
// drives: the cruise throttle, the nudge direction, or the engine throttle.
enum MoveMode
{
    MOVE_MODE_ENGINE = 0,
    MOVE_MODE_TRADELANE = 1,
    MOVE_MODE_CRUISE = 2,
};

// What CMoveIdea flies to; the target setters store it in m_TargetKind.
enum MoveTargetKind
{
    MOVE_TARGET_NONE = 0,
    MOVE_TARGET_OBJECT = 1,      // SetWatchObject
    MOVE_TARGET_POINT = 2,       // SetPosition
    MOVE_TARGET_DIRECTION = 3,   // SetDirection / SetDirectionFrom
};

// How CMoveIdea slows down near the target (SetStopStyle, m_StopStyle).
enum MoveStopStyle
{
    MOVE_STOP_THROTTLE_CUT = 0,   // throttle to zero; braking distance from Behavior_GetCoastDistance
    MOVE_STOP_IDEA = 1,          // runs m_EmbeddedStop; braking distance from Behavior_GetDistanceTravelled
    MOVE_STOP_FLY_THROUGH = 2,    // no braking distance, nothing stopped
};

// Flies the ship to its target and slows it down there. Most behaviors embed one.
class CMoveIdea : public CBaseIdea  // retail: MoveIdea
{
public:
    CMoveIdea();

    // Binds as CBaseIdea does, binds m_EmbeddedStop, and takes the ship's top speed and turn
    // rate.
    bool SetContext(IObjRW* inObject, SystemManager* inHandle, IBehaviorManager* inContext) override;

    // Flies one tick toward the target. Returns IDEA_RESULT_DONE on arrival, after Commit;
    // IDEA_RESULT_FAILED when ThrustManager refuses the engine throttle; IDEA_RESULT_NO_TARGET
    // without an object; else IDEA_RESULT_RUNNING.
    int Update(float deltaTime) override;

    short GetKind() const override { return 6; }

    // Zeroes the nudge; zeroes both throttles outside trade-lane mode for the throttle-cut and
    // stop-idea styles; clears the PathfindManager's excluded id and cached target position.
    void Commit() override;

    // Flies to the point and gives it to the PathfindManager as its cached target position.
    void SetPosition(Vector const& pos);

    // Flies along the direction, normalised in place; a zero vector is not guarded against.
    void SetDirection(Vector const& dir);

    // Flies along the forward axis of the basis (minus its column 2), normalised.
    void SetDirectionFrom(Matrix const* src);

    // Flies to the object and gives the PathfindManager its id as the excluded object and its
    // position as the cached target position. Null leaves no target and zeroes both.
    void SetWatchObject(IObjRW const* object);

    // Changes the mode. Leaving cruise zeroes the cruise throttle, leaving trade-lane mode the
    // nudge, and leaving engine mode for trade-lane mode the engine throttle.
    void SetMode(int newMode);

    void SetMaxThrustBearing(float value);

    void SetArrivalRange(float value);

    void SetThrottle(float value);

    // m_Throttle becomes the ship's projected throttle for value, with the thrust equipment of
    // m_Mode. Any other mode passes value's bits as the equipment type, as the original does.
    void SetThrottleScale(float value);

    // A MoveStopStyle; callers pass MOVE_STOP_THROTTLE_CUT or MOVE_STOP_FLY_THROUGH.
    void SetStopStyle(int value);

    void SetKillEngineOffBearing(unsigned char value);

    void SetOffset(Vector const& value) { m_Offset = value; }

    // As SetPosition.
    void MoveToPoint(Vector const& pos);

    // Same as SetMode(MOVE_MODE_CRUISE).
    void EnterCruiseMode();

    void ClearWatcher() { m_Watcher.Set(nullptr); }

private:
    BaseWatcher m_Watcher;          // MOVE_TARGET_OBJECT
    Vector m_Position;              // MOVE_TARGET_POINT
    Vector m_Direction;             // MOVE_TARGET_DIRECTION, kept normalised by its setters
    int m_Mode;                     // a MoveMode
    // Update thrusts toward the goal only while the bearing to it is below this angle; pi at
    // first. Otherwise it drops cruise, or cuts the engine throttle and switches the engine as
    // m_KillEngineOffBearing says.
    float m_MaxThrustBearing;
    // Update arrives (Commit, IDEA_RESULT_DONE) within this distance, and adds it to the
    // braking distance; 200 at first.
    float m_ArrivalRange;
    // The throttle Update drives: the cap of the engine throttle, the cruise throttle, the
    // scale of the nudge. 1 at first; SetThrottleScale sets it from the ship's projected
    // throttle.
    float m_Throttle;
    // A MoveStopStyle: how Update slows down once the braking distance reaches the target
    // while the ship still moves. MOVE_STOP_FLY_THROUGH also keeps cruise near the target.
    int m_StopStyle;
    MoveTargetKind m_TargetKind;
    // An offset in the ship's frame; Update turns it into world space and adds it to the
    // ship's cached position.
    Vector m_Offset;
    // The original has a byte here that the constructor zeroes and a setter sets from
    // CGotoBehavior and three other behaviors; nothing reads it.
    // When the bearing is not below m_MaxThrustBearing, Update switches the engine off while
    // this is set and on while it is clear; 1 at first.
    unsigned char m_KillEngineOffBearing;
    float m_MaxSpeed;               // the ship's top engine speed, set by SetContext
    float m_MaxAngularSpeedXY;      // the ship's turn rate, set by SetContext
    CStopIdea m_EmbeddedStop;       // run for MOVE_STOP_IDEA
};
