// CInstantTradeLaneBehavior: the AI behavior that runs a ship through a trade lane.
//
// Derives from CBehavior and IObjAffect::CRequestCB, like CDockBehavior.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class InstantTradeLaneBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"

#include <cstddef>

// CInstantTradeLaneBehavior::m_LaneState, the state Update switches on. States 1 and 2 are
// never entered; anything above ITL_STATE_FAILED runs like 1.
enum ItlState
{
    ITL_STATE_START = 0,     // OnEngage's value: looks up the lane (GetLaneStart)
    ITL_STATE_ENTER = 3,     // lane found / request granted: GoTradelane
    ITL_STATE_IN_LANE = 4,    // GoTradelane succeeded; travelling
    ITL_STATE_LEFT_LANE = 5,  // the ship left the lane (EVENT_TRADELANE, EnteringLane == 0): finishes COMPLETED
    ITL_STATE_FAILED = 6,    // request refused or GoTradelane failed: finishes FAILED
};
// retail: InstantTradeLaneBehavior
class CInstantTradeLaneBehavior : public CBehavior, public IObjAffect::CRequestCB
{
public:
    // inTypeID is the behavior type id (BEHAVIOR_INSTANT_TRADE_LANE), forwarded to CBehavior's
    // constructor.
    explicit CInstantTradeLaneBehavior(int inTypeID);

    // ~CBehavior runs after this body.
    ~CInstantTradeLaneBehavior() override;

    // BindContext with all three parameters; on success clears the cached lane state. Returns
    // BindContext's result.
    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys);

    // With an owner context: avoidance off, m_LaneState = ITL_STATE_START,
    // CBehavior::OnEngage, cruise off.
    void TurnOff();

    // With an owner context: sets BEHAVIOR_FLAG_DISENGAGE_REQUESTED; when the ship is in the
    // lane, asks it to leave (CShip::RequestExitTradelane); then CBehavior::OnDisengage and
    // avoidance off.
    void RequestExitTradeLane();

    // BEHAVIOR_READINESS_WEIGHTED while in the lane or when m_EntranceRing is a trade lane
    // ring (OBJ_TRADELANE_RING), BEHAVIOR_READINESS_DISABLED when m_Disabled is set, else
    // BEHAVIOR_READINESS_NOT_READY. Stored in m_Readiness and returned.
    int UpdateMode();

    // Switches on m_LaneState:
    //   ITL_STATE_START: unless m_ExitRing is set, GetLaneStart fills m_ExitRing, m_LaneStart
    //            and m_LaneEnd; failure returns BEHAVIOR_UPDATE_ABORTED. Then
    //            m_LaneState = ITL_STATE_ENTER, m_LaneRequestActive = 1, BEHAVIOR_UPDATE_RUNNING.
    //   ITL_STATE_ENTER: GoTradelane(m_EntranceRing, m_ExitRing, true, m_LaneSpeed). On
    //            success queues FORMATION_NOTIFY_UPDATE_FORMATION for the followers, sets
    //            m_InTradeLane, m_LaneState = ITL_STATE_IN_LANE, BEHAVIOR_UPDATE_BUSY. On
    //            failure m_LaneState = ITL_STATE_FAILED, BEHAVIOR_UPDATE_RUNNING.
    //   ITL_STATE_LEFT_LANE / ITL_STATE_FAILED: BEHAVIOR_FLAG_DISENGAGE_REQUESTED,
    //            OnDisengage(), SetDirectiveResult(BEHAVIOR_INSTANT_TRADE_LANE,
    //            DIRECTIVE_RESULT_COMPLETED or DIRECTIVE_RESULT_FAILED); BEHAVIOR_UPDATE_FINISHED.
    //   Any other state: BEHAVIOR_UPDATE_RUNNING, no other effect.
    int Update();

    // Called by IBehaviorManager::UpdateBehaviorTick.
    int OnUpdate() override { return Update(); }

    // The other overrides.
    void OnEngage() override { TurnOff(); }
    void OnDisengage() override { RequestExitTradeLane(); }
    int OnEvaluateReadiness(float) override { return UpdateMode(); }
    bool OnApplyDirective(pub::AI::CBaseOp const* directiveOp) override
    { return AttachDirective(static_cast<pub::AI::CDirectiveInstantTradelaneOp const*>(directiveOp)); }
    void OnEvent(BehaviorManagerEvent const* event) override { HandleTargetEvent(event); }

    // Resolves m_EntranceRing and m_ExitRing through m_SysMgr's timer table
    // (SystemManagerTimerTable::FindVerifiedObject).
    bool AttachDirective(pub::AI::CDirectiveInstantTradelaneOp const* op);

    // For an EVENT_TRADELANE event with EnteringLane zero whose ShipID is the owner's id:
    // m_LaneState = ITL_STATE_LEFT_LANE (regardless of m_EntranceRing); then, with
    // m_EntranceRing set, cancels the lane request (RequestCancel(REQUEST_EVENT_TRADELANE, ...)).
    void HandleTargetEvent(BehaviorManagerEvent const* event);

    // The answer to the lane request. arg3 != -1: m_LaneRequestActive = 1,
    // m_LaneState = ITL_STATE_ENTER. Otherwise m_LaneState = ITL_STATE_FAILED and, with
    // m_LaneRequestActive set, the same RequestCancel as HandleTargetEvent.
    bool OnResult(int param1, int param2, int arg3) override;

private:
    // ItlState: the state Update switches on.
    int m_LaneState;

    // The ring the ship enters the lane at: GetLaneStart's first argument and GoTradelane's
    // entrance ring. AttachDirective() resolves it from the op's TradeLaneID.
    IObjInspect const* m_EntranceRing;

    // GoTradelane's exit ring. AttachDirective() resolves it from the op's ExitRingID; when
    // that is 0, Update's ITL_STATE_START fills it from GetLaneStart.
    IObjInspect const* m_ExitRing;

    // GetLaneStart's start and end points of the lane.
    Vector m_LaneStart;
    Vector m_LaneEnd;
    // Set when GoTradelane succeeds; RequestExitTradeLane then asks the ship to leave the lane,
    // and UpdateMode reports BEHAVIOR_READINESS_WEIGHTED.
    unsigned char m_InTradeLane;
    // Only ever zeroed; nothing depends on it.
    unsigned char m_Flag55;
    // Set on entering ITL_STATE_ENTER (lane found or granted); a refused OnResult then cancels
    // the lane request.
    unsigned char m_LaneRequestActive;
    // Set by AttachDirective() from the op's LaneSpeed; GoTradelane's fourth argument, which
    // the server forwards to CShip::GoTradelane as the speed.
    float m_LaneSpeed;
};
