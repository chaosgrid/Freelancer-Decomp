// LaneAction, the trade-lane ride of a ship, with its ring transform.
//
// Retail: Common.dll, class LaneAction.

#pragma once

#include "Common/ActionDB.h"

// LaneRingTransform -- the lane frame at one ring, 0x34 bytes, LaneAction+0x28 (the current
// leg's start ring) and +0x5c (its end ring). The ctor (062c1268-062c12b2) seeds an identity Orient and a zero Pos;
// LaneAction::BuildRingTransform (062c1880) fills all three fields.
struct LaneRingTransform
{
    IObjInspect const* ring;  // +0x00: the ring object
    Matrix orient;            // +0x04: the "HpRightLane" hardpoint orientation; turned 180 degrees
                              //        about Y when LaneAction::m_HPLeftLane is zero
    Vector pos;               // +0x28: the "HpRightLane" hardpoint position, or "HpLeftLane"'s
                              //        when m_HPLeftLane is zero
};
static_assert(sizeof(LaneRingTransform) == 0x34, "LaneRingTransform sizeof 0x34");
static_assert(offsetof(LaneRingTransform, orient) == 0x04, "LaneRingTransform+0x04 Orient");
static_assert(offsetof(LaneRingTransform, pos) == 0x28, "LaneRingTransform+0x28 Pos");

// LaneAction — tradelane transit action controller (0x51960 / 0x62c1220)
// Not exported by retail (no LaneAction name in its export table). The offsets below are the
// port's: its PhySys::CController base is 4 bytes smaller than retail's, so every member sits 4
// lower than in retail (retail sizeof 0xfc).
class CLaneAction : public PhySys::CController, public IAction  // retail: LaneAction
{
public:
    CLaneAction(IObjInspect const* inEntranceRing, IObjInspect const* inExitRing, IObjRW* inTradelaneObj,
               bool fastExit, float speed);
    virtual ~CLaneAction();

    // The watched tradelane traveller: Watchable is IObjRW's third base (+8), so retail's
    // `head ? head - 8 : 0` is this downcast. Retail re-derives it at every use.
    IObjRW* TradelaneObj() const;

    virtual char const* GetID() const override { return "LaneAction"; }

    // 062c13f0, IAction slot 1 (reached through the IAction sub-object at +0xc): the action
    // stays in the owner's ActionDB while m_LaneState is nonzero.
    virtual bool Update(float dt) override;

    // 062c1490: the ctor's last step -- picks the start state and ramp, takes the traveller out
    // of collisions and control, registers this controller and captures the start pose.
    void InitializeApproach();

    // 062c1880: fills OutXform from the ring's lane hardpoints.
    void BuildRingTransform(IObjInspect const* ring, LaneRingTransform& outXform);

    // 062c1660: projects the traveller onto the A.Pos -> B.Pos segment. *OutProgress is the
    // fraction along it; *OutResult gets A.Orient and the projected point. Retail returns AL = 1,
    // which its only caller (062c1c0f) ignores.
    void ProjectOntoSegment(LaneRingTransform const& a, LaneRingTransform const& b, float* outProgress, Transform* outResult);

    // 062c19d0, PhySys::Controller slot 4 (RET 0x8): the per-tick lane drive. Reads
    // EventSim->delta_time only.
    virtual void do_simulation_controller(IVP_Event_Sim* eventSim,
                                          IVP_U_Vector<IVP_Core>* coreList) override;

    BaseWatcher m_TradelaneObjWatcher;  // +0x14  watches the tradelane object's Watchable (+8)
    IObjInspect const* m_EntranceRing;  // +0x1c
    IObjInspect const* m_ExitRing;      // +0x20
    // +0x24 / +0x58: the current leg. Built from m_EntranceRing / m_ExitRing by the ctor; at each
    // ring hop the end frame becomes the start frame and the end frame is rebuilt from the next
    // ring (m_LegEndXform.Ring is nulled when there is none).
    LaneRingTransform m_LegStartXform;  // +0x24 .. +0x57
    LaneRingTransform m_LegEndXform;    // +0x58 .. +0x8b

    // +0x8c values. 4 is entered by RequestExit, a damaged or missing next ring, the end of the
    // lane or a departed formation leader; at 5 do_simulation_controller calls stop(0) in the
    // same tick.
    enum
    {
        LANE_STOPPED = 0,
        LANE_SPIN_UP = 1,
        LANE_CRUISE = 2,
        LANE_LAST_LEG = 3,
        LANE_LEAVING = 4,
        LANE_DONE = 5,
    };
    unsigned int m_LaneState;           // +0x8c
    unsigned char m_ExitFlag;          // +0x90: set with LANE_LEAVING; turns the pose while leaving

    unsigned char m_Field95;            // +0x91: zeroed by the ctor (062c1370), no reader in
                                      // 062c1220..062c242a (LaneAction is not exported)
    // +0x92: 1 when the ring after the entrance ring (traverse_rings forward) is the exit
    // ring. It is the direction for every later traverse_rings, and BuildRingTransform takes
    // the "HpLeftLane" position and turns the frame 180 degrees when it is zero.
    unsigned char m_HPLeftLane;
    unsigned char m_RingApproachValid; // +0x93: the ctor's bool (go_tradelane's bFastExit);
                                      // InitializeApproach starts at state 2 instead of 1
    float m_Speed;                      // +0x94: the ctor's float (go_tradelane's); no reader in
                                      // 062c1220..062c242a

    // +0x98: the pose beamed onto the traveller every tick. Outside state 4 it is the
    // projection onto the current leg (ProjectOntoSegment); in state 4 the traveller's own
    // transform, turned by m_ExitFlag.
    Transform m_LanePose;

    // +0xc8 / +0xd4: the traveller's position and orientation when InitializeApproach ran; the
    // position advances with the lane every tick, and both feed the state-1 entry blend.
    Vector m_CapturedShipPos;
    Quaternion m_CapturedShipOrient;

    // +0xe4: seconds since construction. +0xe8: speed fraction (lane speed = 2500 * it).
    // +0xec: the fraction the leaving ramp ends at.
    float m_TransitElapsed;
    float m_TransitRamp;
    float m_TransitRampTarget;

    // +0xf0: m_TransitRamp at the first state-4 tick (seeded while it is still 0.0f); the leaving
    // ramp's rate is (it - m_TransitRampTarget * 0.4) per second.
    float m_ExitRampStart;

    // +0xf4: byte zeroed by the ctor (062c1376), no reader in 062c1220..062c242a;
    // +0xf5..+0xf7 are never written.
    unsigned char m_OpaqueF8[4];

    // 062c2300: state 4 with m_ExitFlag set.
    void RequestExit();

    // 062c2350: leaves the lane -- state 0, controller unregistered, the traveller's control
    // exclusion cleared and collisions enabled, IObjAffect::stop_tradelane unless
    // bSkipStopTradelane, throttle 1.0.
    void Stop(char skipStopTradelane = 0);
};

static_assert(sizeof(CLaneAction) == 0xf8, "CLaneAction sizeof 0xf8 (retail 0xfc)");
static_assert(offsetof(CLaneAction, m_LegStartXform) == 0x24, "CLaneAction+0x24 LegStartXform");
static_assert(offsetof(CLaneAction, m_LegEndXform) == 0x58, "CLaneAction+0x58 LegEndXform");
static_assert(offsetof(CLaneAction, m_LaneState) == 0x8c, "CLaneAction+0x8c LaneState");
static_assert(offsetof(CLaneAction, m_ExitFlag) == 0x90, "CLaneAction+0x90 bExitFlag");
static_assert(offsetof(CLaneAction, m_Field95) == 0x91, "CLaneAction+0x91 Field95");
static_assert(offsetof(CLaneAction, m_HPLeftLane) == 0x92, "CLaneAction+0x92 bHpLeftLane");
static_assert(offsetof(CLaneAction, m_RingApproachValid) == 0x93, "CLaneAction+0x93 bRingApproachValid");
static_assert(offsetof(CLaneAction, m_Speed) == 0x94, "CLaneAction+0x94 Speed");
static_assert(offsetof(CLaneAction, m_LanePose) == 0x98, "CLaneAction+0x98 LanePose");
static_assert(offsetof(CLaneAction, m_CapturedShipPos) == 0xc8, "CLaneAction+0xc8 CapturedShipPos");
static_assert(offsetof(CLaneAction, m_CapturedShipOrient) == 0xd4, "CLaneAction+0xd4 CapturedShipOrient");
static_assert(offsetof(CLaneAction, m_TransitElapsed) == 0xe4, "CLaneAction+0xe4 TransitElapsed");
static_assert(offsetof(CLaneAction, m_TransitRamp) == 0xe8, "CLaneAction+0xe8 TransitRamp");
static_assert(offsetof(CLaneAction, m_TransitRampTarget) == 0xec, "CLaneAction+0xec TransitRampTarget");
static_assert(offsetof(CLaneAction, m_ExitRampStart) == 0xf0, "CLaneAction+0xf0 ExitRampStart");
static_assert(offsetof(CLaneAction, m_OpaqueF8) == 0xf4, "CLaneAction+0xf4 Opaque_F8");
