// CMatchThrottle2Idea: the idea that matches a watched ship's throttle (and optionally its cruise
// and nudge) to hold station on it.
//
// Retail: Common.dll, class MatchThrottle2Idea.

#pragma once

#include "Idea.h"

#include <cstddef>

// Matches the watched ship's throttle (and optionally its cruise and nudge). Update measures
// the distance and closing speed to the watched object, turns them through the ship's thrust
// model (projected throttle, speed, time to accelerate, distance travelled) into a throttle
// and drives the ThrustManager with it. CTrailBehavior, CFollowBehavior and CFormationBehavior
// embed one. Its members are not CMoveIdea's, although GetKind returns the same number.
class CMatchThrottle2Idea : public CBaseIdea  // retail: MatchThrottle2Idea
{
public:
    CMatchThrottle2Idea();

    // Fails for a null inObject or inHandle; otherwise stores the three, sets m_Attached, and
    // sets m_CruiseSpeed and m_EngineSpeed from the ship's thrust model.
    bool SetContext(IObjRW* inObject, SystemManager* inHandle, IBehaviorManager* inContext) override;

    // Sets throttle, thrusters and nudge for one tick. Returns IDEA_RESULT_NO_TARGET when
    // nothing is watched or no object is bound, else IDEA_RESULT_RUNNING.
    int Update(float deltaTime) override;

    // Engages or drops cruise to follow the watched ship. The argument is not read.
    void SyncCruise(float deltaTime) override;

    short GetKind() const override { return 6; }

    // Zeroes the nudge; zeroes the engine throttle and drops cruise unless
    // m_KeepThrottleOnCommit is set; switches the thrusters off; clears the PathfindManager's
    // cached target position.
    void Commit() override;

    // Watches the object, aims at the point with m_Distance 0, and copies the watched
    // object's position into PathfindManager::CachedTargetPosition.
    void SetWatchAndPosition(IObjRW const* object, Vector const& point);

    // Watches the object, zeroes m_Position, stores the distance in m_Distance, and copies the
    // position as SetWatchAndPosition does.
    void SetWatchAndDistance(IObjRW const* object, float distance);

    // The flag setters store the byte as given, not normalised to 0 or 1.
    void SetMatchCruise(unsigned char value) { m_MatchCruise = value; }
    void SetKeepThrottleOnCommit(unsigned char value) { m_KeepThrottleOnCommit = value; }
    void SetMatchNudge(unsigned char value) { m_MatchNudge = value; }
    void SetAllowAfterburner(unsigned char value) { m_AllowAfterburner = value; }

    void SetCatchUpRange(float range) { m_CatchUpRange = range; }

    // CTrailBehavior::SetContext passes pi.
    void SetMaxBearing(float angle) { m_MaxBearing = angle; }

private:
    BaseWatcher m_Watcher;          // the ship being matched
    // Update: the watched centre; SetWatchAndPosition: the point to aim at.
    Vector m_Position;
    // The standoff distance from the watched ship; 0 aims at m_Position instead.
    float m_Distance;
    // Update: m_CruiseSpeed or m_EngineSpeed, or the distance covered while slowing down.
    float m_ReferenceSpeed;
    float m_ThrottleBias;           // Update's correction to the matched throttle
    // Beyond this bearing (and 200 units out) Update skips catch-up and the thrusters; pi/4 at
    // first.
    float m_MaxBearing;
    // Set: follow the watched ship's cruise (SyncCruise, and Update asks whether it cruises).
    // Set at first.
    unsigned char m_MatchCruise;
    // Set: Commit leaves the throttle and cruise alone.
    unsigned char m_KeepThrottleOnCommit;
    // Set: copy the watched ship's nudge vector.
    unsigned char m_MatchNudge;
    // Set: the afterburner is allowed; clear: the thrusters are switched off unless the
    // afterburner-damage timer runs.
    unsigned char m_AllowAfterburner;
    // Set: catch up (throttle 1.2, cruise) beyond m_CatchUpRange. Set at first.
    unsigned char m_AllowCatchUp;
    // Set by Update while catching up this tick; SyncCruise keeps cruise while it is set.
    unsigned char m_CatchingUp;
    float m_ClosingFloor;           // -200 at first
    float m_ClosingBias;            // -0.5 at first
    // The original has a float here that the constructor sets to 0.05f; nothing reads it.
    // Set by SetContext: Behavior_GetTimeToAccelerate up to the ship's top cruise speed, plus
    // 300. Update divides the closing distance by it.
    float m_CruiseSpeed;
    // The same for the engine, plus 50.
    float m_EngineSpeed;
    float m_ClosingWindow;          // 5 at first
    float m_CatchUpRange;           // 500 at first
};
