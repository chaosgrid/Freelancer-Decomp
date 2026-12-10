// LaneAction, the trade-lane ride of a ship, with its ring transform.
//
// Retail: Common.dll, class LaneAction.

#pragma once

#include "Common/ActionDB.h"

// LaneRingTransform -- the lane frame at one ring: CLaneAction::m_LegStartXform (the current
// leg's start ring) and m_LegEndXform (its end ring). The CLaneAction constructor seeds an
// identity Orient and a zero Pos; CLaneAction::BuildRingTransform fills all three fields.
struct LaneRingTransform
{
    IObjInspect const* Ring;  // the ring object
    // The "HpRightLane" hardpoint orientation; turned 180 degrees about Y when
    // CLaneAction::m_HPLeftLane is zero.
    Matrix Orient;
    // The "HpRightLane" hardpoint position, or "HpLeftLane"'s when m_HPLeftLane is zero.
    Vector Pos;
};

// The trade lane transit controller: carries the traveller from ring to ring. Not exported
// by the original.
class CLaneAction : public PhySys::CController, public IAction  // retail: LaneAction
{
public:
    CLaneAction(IObjInspect const* inEntranceRing, IObjInspect const* inExitRing, IObjRW* inTradelaneObj,
               bool fastExit, float speed);
    virtual ~CLaneAction();

    // The watched trade lane traveller: CWatchable is IObjRW's third base, so the watcher's
    // target downcast to IObjRW. The original re-derives it at every use.
    IObjRW* TradelaneObj() const;

    virtual char const* GetID() const override { return "LaneAction"; }

    // IAction::Update: the action stays in the owner's ActionDB while m_LaneState is nonzero.
    virtual bool Update(float dt) override;

    // The ctor's last step -- picks the start state and ramp, takes the traveller out
    // of collisions and control, registers this controller and captures the start pose.
    void InitializeApproach();

    // Fills outXform from the ring's lane hardpoints.
    void BuildRingTransform(IObjInspect const* ring, LaneRingTransform& outXform);

    // Projects the traveller onto the a.Pos -> b.Pos segment. *outProgress is the fraction
    // along it; *outResult gets a.Orient and the projected point. The original returns 1,
    // which its only caller ignores.
    void ProjectOntoSegment(LaneRingTransform const& a, LaneRingTransform const& b, float* outProgress, Transform* outResult);

    // The PhySys controller's per-tick lane drive. Reads eventSim->delta_time only.
    virtual void do_simulation_controller(IVP_Event_Sim* eventSim,
                                          IVP_U_Vector<IVP_Core>* coreList) override;

    IObjInspect const* GetEntranceRing() const { return m_EntranceRing; }
    LaneRingTransform const& GetLegStartXform() const { return m_LegStartXform; }

private:
    // The unused members of the original are left out, as noted below.
    BaseWatcher m_TradelaneObjWatcher;  // watches the trade lane traveller's CWatchable
    IObjInspect const* m_EntranceRing;
    IObjInspect const* m_ExitRing;
    // The current leg. Built from m_EntranceRing / m_ExitRing by the constructor; at each
    // ring hop the end frame becomes the start frame and the end frame is rebuilt from the next
    // ring (m_LegEndXform.Ring is nulled when there is none).
    LaneRingTransform m_LegStartXform;
    LaneRingTransform m_LegEndXform;

    // m_LaneState values. LANE_LEAVING is entered by RequestExit, a damaged or missing next
    // ring, the end of the lane or a departed formation leader; at LANE_DONE
    // do_simulation_controller calls Stop(0) in the same tick.
    enum
    {
        LANE_STOPPED = 0,
        LANE_SPIN_UP = 1,
        LANE_CRUISE = 2,
        LANE_LAST_LEG = 3,
        LANE_LEAVING = 4,
        LANE_DONE = 5,
    };
    unsigned int m_LaneState;
    unsigned char m_ExitFlag;          // set with LANE_LEAVING; turns the pose while leaving

    // The original has a byte here that the constructor zeroes; nothing reads it.
    // 1 when the ring after the entrance ring (TraverseRings forward) is the exit
    // ring. It is the direction for every later TraverseRings, and BuildRingTransform takes
    // the "HpLeftLane" position and turns the frame 180 degrees when it is zero.
    unsigned char m_HPLeftLane;
    // The constructor's fastExit (GoTradelane's); InitializeApproach starts at LANE_CRUISE
    // instead of LANE_SPIN_UP.
    unsigned char m_RingApproachValid;
    // The constructor's speed (GoTradelane's); nothing reads it.
    float m_Speed;

    // The pose beamed onto the traveller every tick. Outside LANE_LEAVING it is the
    // projection onto the current leg (ProjectOntoSegment); in LANE_LEAVING the traveller's
    // own transform, turned by m_ExitFlag.
    Transform m_LanePose;

    // The traveller's position and orientation when InitializeApproach ran; the position
    // advances with the lane every tick, and both feed the LANE_SPIN_UP entry blend.
    Vector m_CapturedShipPos;
    Quaternion m_CapturedShipOrient;

    // m_TransitElapsed: seconds since construction. m_TransitRamp: speed fraction (lane speed
    // = LANE_TOP_SPEED (2500) * it). m_TransitRampTarget: the fraction the leaving ramp ends at.
    float m_TransitElapsed;
    float m_TransitRamp;
    float m_TransitRampTarget;

    // m_TransitRamp at the first LANE_LEAVING tick (seeded while it is still 0.0f); the leaving
    // ramp's rate is (it - m_TransitRampTarget * 0.4) per second.
    float m_ExitRampStart;

    // The original has 4 bytes here whose first byte the constructor zeroes; nothing reads
    // them.

public:
    // LANE_LEAVING with m_ExitFlag set.
    void RequestExit();

    // Leaves the lane -- LANE_STOPPED, controller unregistered, the traveller's control
    // exclusion cleared and collisions enabled, IObjAffect::StopTradelane unless
    // skipStopTradelane, throttle 1.0.
    void Stop(char skipStopTradelane = 0);
};
