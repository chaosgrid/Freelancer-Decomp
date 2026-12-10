// CSplineMoveIdea: the idea that flies the ship along a Catmull-Rom spline segment
// (ICRSplineSegment), steering with an embedded CMoveIdea and CFaceIdea.
//
// Retail: Common.dll, class SplineMoveIdea.

#pragma once

#include "Idea.h"
#include "Common/ICRSplineSegment.h"
#include "MoveIdea.h"
#include "FaceIdea.h"

#include <cstddef>

// Flies along one spline segment: m_Move flies to its end point P2 and m_Face turns toward a
// point further along. CGotoBehavior and CDockBehavior embed one.
class CSplineMoveIdea : public CBaseIdea  // retail: SplineMoveIdea
{
public:
    CSplineMoveIdea();

    // Binds the idea and both embedded ideas with the same three pointers, clears m_Spline,
    // the PathfindManager's excluded id and m_PersistedT.
    bool SetContext(IObjRW* inObject, SystemManager* inHandle, IBehaviorManager* inContext) override;

    // Follows the spline: steers m_Move to P2 and m_Face to the far point (or along the P2 to
    // P3 chord), and commits itself once the end is reached. Returns IDEA_RESULT_NO_TARGET
    // when not ready, IDEA_RESULT_DONE at the end, else IDEA_RESULT_RUNNING.
    int Update(float deltaTime) override;

    short GetKind() const override { return 0x16; }

    // m_Face's remaining angle. CDockBehavior reads it on its approach.
    float GetFaceAngle() const { return m_Face.GetRemainingAngle(); }

    // Clears the watchers of m_Face, then m_Move.
    void ClearWatchers()
    {
        m_Face.ClearWatcher();
        m_Move.ClearWatcher();
    }

    // Clears the PathfindManager's excluded id, commits both embedded ideas, zeroes the nudge
    // and m_PersistedT.
    void Commit() override;

    // CGotoBehavior calls it.
    void SetBankBlendCap(float value);

    // m_BankBlendCap becomes the ship's projected engine throttle for value; unlike
    // CMoveIdea::SetThrottleScale there is no choice of thrust equipment.
    // CGotoBehavior::FlySpline and CDockBehavior::AdvancePreamble call it.
    void SetThrottleScale(float value);

    // Stores the byte as given and switches m_Move to MOVE_MODE_CRUISE when it is set, else to
    // MOVE_MODE_ENGINE. CGotoBehavior calls it.
    void SetWideMode(unsigned char value);

    // The MoveStopStyle m_Move gets at the end of the segment; callers pass
    // MOVE_STOP_THROTTLE_CUT or MOVE_STOP_FLY_THROUGH. CGotoBehavior and CDockBehavior call it.
    void SetStopStyle(int value);

    // Sets the segment to follow. m_Move gets m_ExtrapolateBase as its arrival range,
    // MOVE_STOP_FLY_THROUGH and a clear m_KillEngineOffBearing; m_MaxSpeed, m_CoastDistance
    // (from the rounded m_MaxSpeed) and m_SplineLength are taken from the ship and the spline.
    // CGotoBehavior and CDockBehavior call it.
    void SetSpline(ICRSplineSegment* newSpline);

private:
    CMoveIdea m_Move;
    CFaceIdea m_Face;
    // The segment followed. The original's constructor leaves it unset; SetContext clears it.
    ICRSplineSegment* m_Spline;
    unsigned char m_WideMode;       // set: cruise along the spline, with a wider look-ahead
    // The cap on the throttle Update gives m_Move; 1 at first.
    float m_BankBlendCap;
    // The MoveStopStyle m_Move gets at the end of the segment.
    int m_StopStyle;
    // Set by SetSpline: the ship's top engine speed, as CMoveIdea::m_MaxSpeed.
    float m_MaxSpeed;
    // Set by SetSpline: the distance the ship coasts from m_MaxSpeed.
    float m_CoastDistance;
    // Set by SetSpline: ICRSplineSegment::GetSplineLength.
    float m_SplineLength;
    // GetTFromPoint's step is this over m_SplineLength; 10 at first.
    float m_StepNumerator;
    // m_Move's arrival range. Update ends the segment once the point this much plus 1 back
    // from P2 along the chord is behind the ship. 50 at first.
    float m_ExtrapolateBase;
    // The spline parameter reached last tick; SetContext and Commit zero it.
    float m_PersistedT;
};
