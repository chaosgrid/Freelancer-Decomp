// CBreakAwayIdea: the break-away manoeuvre (outrun, sideways or reverse, the BreakStyle values)
// in a direction drawn by its DirectionPicker (Idea.h).
//
// Retail: Common.dll, class BreakAwayIdea.

#pragma once

#include "Idea.h"

#include <cstddef>

// CBreakAwayIdea::m_BreakStyle, named after the EvadeBreakStyleWeight* personality keys
// CEvadeBehavior::OnEngage draws it from (see m_BreakStyle below).
enum BreakStyle
{
    BREAK_STYLE_OUTRUN = 0,     // drives forward until out of range
    BREAK_STYLE_SIDEWAYS = 1,
    BREAK_STYLE_REVERSE = 2,    // runs the m_AttemptReverseTime / m_ReverseDistance checks
};

// Breaks the ship away from the watched object. CEvadeBehavior, CBuzzBehavior and
// CBaseFollowerBehavior use one.
class CBreakAwayIdea : public CBaseIdea  // retail: BreakAwayIdea
{
public:
    CBreakAwayIdea();

    // Steers one tick of the manoeuvre m_BreakStyle selects. Returns IDEA_RESULT_NO_TARGET
    // without an object, IDEA_RESULT_DONE once the break-away is over, else
    // IDEA_RESULT_RUNNING.
    int Update(float deltaTime) override;

    // The reverse test of BREAK_STYLE_REVERSE; only Update calls it. Returns 2 when nothing is
    // watched or the ship is not (yet) placed to reverse, 1 when the ship is clear and the
    // break-away ends, 0 while it reverses.
    int EvaluateBreakAwayClearance();

    // Watches the object, or nothing for null, and clears AlongWatchedHeading, unlike the
    // watch setters of CFaceIdea and CMoveIdea. CBuzzBehavior calls it.
    void SetWatchObject(IObjRW const* object);

    short GetKind() const override { return 0x52; }

    // Re-arms the direction draw, clears the afterburner time and the axis throttle, and
    // switches the thrusters off unless the ship is the player's.
    void Commit() override;

    // The setters below take the behavior's personality keys of the same name.
    void SetBreakStyle(int value) { m_BreakStyle = value; }
    void SetThrottle(float value) { m_Throttle = value; }
    void SetAttemptReverseTime(float value) { m_AttemptReverseTime = value; }
    void SetReverseDistance(float value) { m_ReverseDistance = value; }
    void SetIntervalTime(float value) { m_IntervalTime = value; }
    void SetAfterburnerDelay(float value) { m_AfterburnerDelay = value; }
    void SetTurnThrottle(float value) { m_TurnThrottle = value; }
    void SetRollThrottle(float value) { m_RollThrottle = value; }

    // The picker's watcher, weights and watched object.
    void ClearWatcher() { m_Picker.Watcher.Set(nullptr); }
    void SetPickerWeights(float left, float right, float up, float down) { m_Picker.SetWeights(left, right, up, down); }
    void SetPickerWatchObject(IObjRW const* object) { m_Picker.SetWatchObject(object); }

private:
    // The direction draw and the watched object; AlongWatchedHeading starts set.
    DirectionPicker m_Picker;
    // The members from here on are named after the personality keys the behaviors copy in:
    // CEvadeBehavior ([EvadeBreakBlock]), CBuzzBehavior ([BuzzPassByBlock]) and
    // CBaseFollowerBehavior (formationExitRollOutrunThrottle).
    //
    // A BreakStyle; BREAK_STYLE_OUTRUN at first. CEvadeBehavior draws it from the
    // EvadeBreakStyleWeight* keys, CBuzzBehavior sets BREAK_STYLE_SIDEWAYS, and
    // CBaseFollowerBehavior's formationExitRollOutrunThrottle path BREAK_STYLE_OUTRUN.
    int m_BreakStyle;
    // The break-away ends once the watched object is out of this range; 350 at first. No
    // behavior sets it.
    float m_BreakAwayRange;
    unsigned char m_Flag3c;              // 1 at first; nothing reads it
    // The engine throttle Update sets; 1 at first. CEvadeBehavior passes the ship's own
    // throttle.
    float m_Throttle;
    unsigned char m_Flag44;              // only the constructor writes it
    // BREAK_STYLE_REVERSE: the time spent trying to reverse, compared against
    // m_AttemptReverseTime.
    float m_AttemptReverseElapsed;
    float m_AttemptReverseTime;          // 4 at first
    // BREAK_STYLE_REVERSE: the time spent holding while still reversing, up to
    // m_ReverseHoldTime.
    float m_ReverseHoldElapsed;
    // The clearance below which EvaluateBreakAwayClearance starts the reverse; 100 at first.
    float m_ReverseDistance;
    float m_ReverseHoldTime;             // the cap on m_ReverseHoldElapsed; 6 at first
    // Set once the reverse (throttle -1) has begun, which skips the start tests; cleared once
    // the ship is past the watched object's beam.
    unsigned char m_Reversing;
    // The frame BREAK_STYLE_SIDEWAYS steers toward: a basis facing away from the ship's
    // heading, rotated by the drawn direction each interval.
    Matrix m_BreakFrame;
    // The time since the last direction draw; Update draws again once it reaches
    // m_IntervalTime. 100000 at first, and Commit restores that, so the first tick draws.
    float m_IntervalElapsed;
    float m_IntervalTime;                // 100000 at first
    // The time before the thrusters switch on. CEvadeBehavior passes
    // evadeBreakAfterburnerDelay less a random share of ...AfterburnerDelayVariancePercent.
    float m_AfterburnerDelay;
    // The time summed toward m_AfterburnerDelay; Commit zeroes it.
    float m_AfterburnerElapsed;
    float m_TurnThrottle;                // scales the steering command; 1 at first
    // The z of the forward axis throttle {0, 0, m_RollThrottle}; 1 at first.
    float m_RollThrottle;
};
