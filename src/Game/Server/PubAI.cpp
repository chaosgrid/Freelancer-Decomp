// The pub::AI exports: submitting states and directives to an AI object's behavior manager, and
// reading and setting its personality, maneuvers, scan response, forced target and formation
// state.
//
// Retail: Server.dll, namespace pub::AI.

#include "Server/Pub.h"
#include "Server/PlayerDB.h"
#include "Common/PathfindManager.h"
#include "Common/FLIDMaker.h"
#include "Common/Universe.h"
#include "Common/Archetype.h"
#include "Common/Reputation.h"
#include "Common/IObjInspectImpl.h"
#include "Common/IObjDB.h"
#include "Common/Csys.h"
#include "Common/Object.h"
#include "Server/PlayerData.h"
#include "Server/Exports.h"
#include "GF/BaseDB.h"
#include "Server/SpaceObjInfo.h"
#include "Common/PhySys.h"
#include "Space/SrvGameObject.h"
#include "Server/StarSystem.h"
#include "Common/CmnMisc.h"
#include "Common/NewCharDB.h"
#include "Common/PubStateGraph.h"
#include "X86Math/X86Math.h"
#include "RPC/IClient.h"
#include "RPC/IClientArgs.h"
#include "SaveGame.h"
#include "Common/AsteroidSystem.h"
#include "ServerInternal.h"
#include <windows.h>
#include <cstdint>
#include <new>
#include <cmath>
#include <cstring>
#include <map>
#include <stdexcept>
#include <vector>
#include <list>
#include <cwchar>

namespace pub {

// ===========================================================================
// pub::AI exports
// ===========================================================================
namespace AI {

// OpRtype values. The original exports no enumerator names; the names in PubAI.h are the
// port's. The functions below return the literal values:
//   0  SubmitState: personality applied / zone cleared
//   1  SubmitDirective: accepted (sent to the player's client, or set on the AI)
//   2  SubmitDirective: the AI already has a current directive
//   4  bad id (both), and every SubmitState zone / flag / unknown-op exit
//   5  op failed Validate(), no object, not a CSimple, or no behavior for this op
// (IBehaviorManager::SetDirectivePriority in Common adds 1 and 3.)

// SubmitDirective builds the IDirectiveInfo: the DirectiveInfoKind, Priority =
// CBaseOp::Priority, BehaviorID (-1 until a branch sets it). Common's own builders use the
// same three words (e.g. LaunchAction.cpp).
static IDirectiveInfo Server_MakeDirectiveInfo(DirectiveInfoKind kind, unsigned int priority,
                                               unsigned int behaviorID) {
    IDirectiveInfo dir;
    dir.Kind = kind;
    dir.Priority = (pub::AI::DirectivePriority)priority;
    dir.BehaviorID = behaviorID;
    return dir;
}

// GetBehaviorManager is not null-tested (the original would fault). CSetZoneBehaviorParams
// builds a PathfindManager::UserZone for the manager's PathfindManager; CSetFlagParams sets
// one of two flags. Zone and flag ops, and unknown ops, return 4.
// Retail: 0x06d5c8d0
SERVER_API OpRtype __cdecl SubmitState(unsigned int flid, CBaseOp* op) {
    if ((flid & 0x3fffffff) == 0) return (OpRtype)4;
    CSrvGameObject* obj = Server_LookupLiveObject(flid);
    if (obj == nullptr) return (OpRtype)4;
    IBehaviorManager* behavior = GetBehaviorManager(obj);

    if (op->OperationType == OP_TYPE_SET_PERSONALITY_PARAMS) {
        CSetPersonalityParams* params = static_cast<CSetPersonalityParams*>(op);
        behavior->SetStateGraph(params->StateGraphID, false);
        // -1 means "leave the callback as it is".
        if (params->DirectiveCallbackObject != reinterpret_cast<CDirectiveCallback*>(-1)) {
            behavior->SetDirectiveCallback(params->DirectiveCallbackObject);
        }
        if (params->ContentCallbackObject != reinterpret_cast<CContentCallback*>(-1)) {
            behavior->SetContentCallback(params->ContentCallbackObject);
        }
        if (params->SetPersonality != 0) {
            behavior->SetPersonality(params->Value);
        }
        return OP_R_TYPE_SUCCESS;
    }

    if (op->OperationType == OP_TYPE_SET_ZONE_BEHAVIOR_PARAMS) {
        CSetZoneBehaviorParams* params = static_cast<CSetZoneBehaviorParams*>(op);
        PathfindManager* pathfind = behavior->GetPathfind();

        // The inline ctor sets the box's rotation = identity, its centre = 0 (PathfindManager.h).
        PathfindManager::UserZone zone;
        // The original writes only the fields each zone kind uses and submits the rest as
        // stack residue; here those fields start at zero.
        zone.Mode = CSetZoneBehaviorParams::ZONE_SPHERE;
        zone.Invert = 0;
        zone.TargetPoint = {0.0f, 0.0f, 0.0f};
        zone.Radius = 0.0f;
        zone.Box.dim[0] = 0.0f;
        zone.Box.dim[1] = 0.0f;
        zone.Box.dim[2] = 0.0f;
        zone.TargetKey = 0;

        if (params->ZoneInvertMode == CSetZoneBehaviorParams::INVERT_NORMAL) {
            zone.Invert = 0;
        } else if (params->ZoneInvertMode == CSetZoneBehaviorParams::INVERT_INVERTED) {
            zone.Invert = 1;
        } else if (params->ZoneInvertMode == CSetZoneBehaviorParams::INVERT_CLEAR_USER_ZONE) {
            pathfind->ClearUserZone();
            return OP_R_TYPE_SUCCESS;
        }

        if (params->Mode == CSetZoneBehaviorParams::ZONE_SPHERE) {
            zone.Mode = CSetZoneBehaviorParams::ZONE_SPHERE;
            zone.TargetPoint = params->TargetPoint;
            zone.Radius = params->Radius;
        } else if (params->Mode == CSetZoneBehaviorParams::ZONE_BOX) {
            // Center = (max + min) * 0.5f, each component stored to float before use;
            // extents = |min - center|. The original re-copies an identity into the
            // rotation, which changes nothing.
            zone.Mode = CSetZoneBehaviorParams::ZONE_BOX;
            float const centerX = (params->BoxMax.x + params->BoxMin.x) * 0.5f;
            float const centerY = (params->BoxMax.y + params->BoxMin.y) * 0.5f;
            float const centerZ = (params->BoxMax.z + params->BoxMin.z) * 0.5f;
            zone.Box.xform.translation = {centerX, centerY, centerZ};
            zone.Box.dim[0] = std::fabs(params->BoxMin.x - centerX);
            zone.Box.dim[1] = std::fabs(params->BoxMin.y - centerY);
            zone.Box.dim[2] = std::fabs(params->BoxMin.z - centerZ);
        } else if (params->Mode == CSetZoneBehaviorParams::ZONE_OBJECT) {
            zone.Mode = CSetZoneBehaviorParams::ZONE_OBJECT;
            zone.Radius = params->Radius;
            zone.TargetKey = params->TargetID;
        }
        // Every kind, known or not, is submitted.
        pathfind->SubmitUserZone(zone);
        return (OpRtype)4;
    }

    if (op->OperationType != OP_TYPE_SET_FLAG_PARAMS)
        return (OpRtype)4;
    CSetFlagParams* params = static_cast<CSetFlagParams*>(op);
    if (params->FlagID == 0) {
        // PathfindManager's obstacle avoidance flag.
        behavior->GetPathfind()->SetObstacleAvoidanceEnabled(params->Enabled);
    } else if (params->FlagID == 1) {
        // The gun groups' "fire control active" flag that AIFireControl.cpp tests.
        behavior->GetSys()->GunGroups.SetEnabled(params->Enabled);
    }
    return (OpRtype)4;

}

// OpType -> behavior id pairs of SubmitDirective's AI branch, in the original's test order
// (thirteen independent compares, each building a DIRECTIVE_INFO_BEHAVIOR info with the id
// before SetCurrentDirective).
struct SubmitDirectiveBehavior {
    int OpType;
    unsigned int BehaviorID;
};
static const SubmitDirectiveBehavior g_SubmitDirectiveBehaviors[] = {
    { OP_TYPE_DIRECTIVE_GOTO_OP,              BEHAVIOR_GOTO },
    { OP_TYPE_DIRECTIVE_FOLLOW_OP,            BEHAVIOR_FOLLOW },
    { OP_TYPE_DIRECTIVE_TRAIL_OP,             BEHAVIOR_TRAIL },
    { OP_TYPE_DIRECTIVE_DOCK_OP,              BEHAVIOR_DOCK },
    { OP_TYPE_DIRECTIVE_DELAY_OP,             BEHAVIOR_DELAY },
    { OP_TYPE_DIRECTIVE_IDLE_OP,              BEHAVIOR_IDLE },
    { OP_TYPE_DIRECTIVE_LAUNCH_OP,            BEHAVIOR_LAUNCH },
    { OP_TYPE_DIRECTIVE_INSTANT_TRADELANE_OP,  BEHAVIOR_INSTANT_TRADE_LANE },
    { OP_TYPE_DIRECTIVE_GUIDE_OP,             BEHAVIOR_GUIDE },
    { OP_TYPE_DIRECTIVE_FACE_OP,              BEHAVIOR_FACE },
    { OP_TYPE_DIRECTIVE_EVADE_OP,             BEHAVIOR_EVADE },
    { OP_TYPE_DIRECTIVE_DRASTIC_EVADE_OP,      BEHAVIOR_DRASTIC_EVADE },
    { OP_TYPE_DIRECTIVE_TRACTOR_BEAM_OP,       BEHAVIOR_LOOT },
};

// The object must be a CSimple with an object database. When its owner player passes
// PlayerDB::IsValidShipOwner (a live slot whose ship is this object), the directive goes
// to that player's client (player branch); otherwise to the AI.
// Retail: 0x06d5cbb0
SERVER_API OpRtype __cdecl SubmitDirective(unsigned int flid, CBaseOp* op) {
    if ((flid & 0x3fffffff) == 0) return (OpRtype)4;
    if (!op->Validate()) return OP_R_TYPE_INVALID;

    CSrvGameObject* obj = Server_LookupLiveObject(flid);
    if (obj == nullptr) return OP_R_TYPE_INVALID;

    CObject const* inspected = obj->Cobject();
    if (inspected == nullptr) return OP_R_TYPE_INVALID;
    if (!IsObjectClass(inspected, CObject::CLASS_SIMPLE)) return OP_R_TYPE_INVALID;
    if (static_cast<CSimple const*>(inspected)->GetObjectDatabase() == nullptr) return OP_R_TYPE_INVALID;

    // No null test on Csimple() (the original would fault on null).
    unsigned int ownerPlayer = obj->Csimple()->GetOwnerPlayer();

    if (g_Players.IsValidShipOwner(ownerPlayer, flid)) {
        // Player branch. Each of the six supported kinds default-constructs the record
        // (DockPortIndex = -1, GotoMode = GOTO_KIND_NONE, the rest 0), fills its fields,
        // stores the kind and sends SendServerSetDirective; every send returns 1. Any other
        // op returns 5 with no send. The original leaves the padding as stack residue; here
        // it is zero (rpclocal's marshal zeroes it again).
        PayloadServerSetDirective info = {};
        info.DockPortIndex = -1;
        info.GotoMode = GOTO_KIND_NONE;

        if (op->OperationType == OP_TYPE_DIRECTIVE_CANCEL_OP) {
            info.DirectiveKind = DIRECTIVE_KIND_CANCEL;
        } else if (op->OperationType == OP_TYPE_DIRECTIVE_DELAY_OP) {
            CDirectiveDelayOp* delay = static_cast<CDirectiveDelayOp*>(op);
            info.DelaySeconds = delay->DelaySeconds;
            info.DirectiveKind = DIRECTIVE_KIND_DELAY;
        } else if (op->OperationType == OP_TYPE_DIRECTIVE_DOCK_OP) {
            CDirectiveDockOp* dock = static_cast<CDirectiveDockOp*>(op);
            info.DockObjectID = dock->DockObjectID;
            info.DockSecondaryObjectID = dock->NextRingID;
            info.DockApproachCleared = dock->HasDockPortIndex;
            info.DockPortIndex = dock->DockPortIndex;
            info.ProxTargetID = (unsigned int)dock->TetherObjectID;
            info.ProxNearDist = dock->TetherNearRange;
            info.ProxFarDist = dock->TetherFarRange;
            info.DirectiveKind = DIRECTIVE_KIND_DOCK;
        } else if (op->OperationType == OP_TYPE_DIRECTIVE_FOLLOW_OP) {
            CDirectiveFollowOp* follow = static_cast<CDirectiveFollowOp*>(op);
            info.FollowTargetID = follow->TargetID;
            info.FollowDistance = follow->FollowDistance;
            info.FollowOffset = {follow->FollowOffsetX, follow->FollowOffsetY, follow->FollowOffsetZ};
            info.FollowEngageRange = follow->EngageRange;
            info.DirectiveKind = DIRECTIVE_KIND_FOLLOW;
        } else if (op->OperationType == OP_TYPE_DIRECTIVE_IDLE_OP) {
            info.DirectiveKind = DIRECTIVE_KIND_IDLE;
        } else if (op->OperationType == OP_TYPE_DIRECTIVE_GOTO_OP) {
            // The only kind that fills the goto fields (the others leave them zero).
            CDirectiveGotoOp* directiveGotoOp = static_cast<CDirectiveGotoOp*>(op);
            info.GotoMode = directiveGotoOp->GotoKind;
            info.GotoDestination = directiveGotoOp->Destination;
            info.GotoTargetID = directiveGotoOp->TargetID;
            info.SplineP1.XBits = directiveGotoOp->SplineP1X;
            info.SplineP1.YBits = directiveGotoOp->SplineP1Y;
            info.SplineP1.ZBits = directiveGotoOp->SplineP1Z;
            info.SplineP2.XBits = directiveGotoOp->SplineP2X;
            info.SplineP2.YBits = directiveGotoOp->SplineP2Y;
            info.SplineP2.ZBits = directiveGotoOp->SplineP2Z;
            info.SplineP0.XBits = directiveGotoOp->SplineP0X;
            info.SplineP0.YBits = directiveGotoOp->SplineP0Y;
            info.SplineP0.ZBits = directiveGotoOp->SplineP0Z;
            info.SplineP3.XBits = directiveGotoOp->SplineP3X;
            info.SplineP3.YBits = directiveGotoOp->SplineP3Y;
            info.SplineP3.ZBits = directiveGotoOp->SplineP3Z;
            info.GotoRange = directiveGotoOp->ArrivalRange;
            info.GotoSpeed = directiveGotoOp->MaxSpeed;
            info.GotoFlyThrough = directiveGotoOp->FlyThrough;
            info.Field_0x8d = directiveGotoOp->Field59;
            info.GotoCruise = directiveGotoOp->GotoCruise;
            info.GotoNoCruise = directiveGotoOp->GotoNoCruise;
            info.ProxTargetID = directiveGotoOp->TetherObjectID;
            info.ProxNearDist = directiveGotoOp->TetherNearRange;
            info.ProxFarDist = directiveGotoOp->TetherFarRange;
            info.GotoDisableAvoidance = directiveGotoOp->DisableAvoidance;
            info.DirectiveKind = DIRECTIVE_KIND_GOTO;
        } else {
            // Trail, Strafe, Face, Ram, TractorBeam, Evade, DrasticEvade, Launch,
            // InstantTradelane, Formation, Guide, WaitForShip, WaitForPlayerManeuver and the
            // Set*Params ops.
            return OP_R_TYPE_INVALID;
        }

        g_ClientInterface->SendServerSetDirective(ownerPlayer, info);
        return OP_R_TYPE_ACCEPTED;
    }

    // AI branch. GetBehaviorManager is not null-tested (the original would fault).
    IBehaviorManager* behavior = GetBehaviorManager(obj);

    if (op->OperationType == OP_TYPE_DIRECTIVE_WAIT_FOR_PLAYER_MANEUVER_OP) {
        // A maneuver directive with the named behaviour; an unknown name returns 5.
        CDirectiveWaitForPlayerManeuverOp* wait = static_cast<CDirectiveWaitForPlayerManeuverOp*>(op);
        int const behaviorID = BehaviorTypes::GetBehaviorID(wait->BehaviorName);
        if (behaviorID == BEHAVIOR_NONE) return OP_R_TYPE_INVALID;
        behavior->SetCurrentDirective(
            Server_MakeDirectiveInfo(DIRECTIVE_INFO_MANEUVER, op->Priority, (unsigned int)behaviorID), op);
        return OP_R_TYPE_ACCEPTED;
    }

    if (op->OperationType == OP_TYPE_DIRECTIVE_CANCEL_OP) {
        // The callee's result is ignored.
        behavior->SetCurrentDirective(Server_MakeDirectiveInfo(DIRECTIVE_INFO_CANCEL, op->Priority, 0xffffffff), op);
        return OP_R_TYPE_ACCEPTED;
    }

    // A current directive blocks every other op.
    DirectiveInfoKind const currentKind = behavior->GetCurrentDirective()->Kind;
    if (currentKind != DIRECTIVE_INFO_CANCEL) return OP_R_TYPE_DIRECTIVE_BUSY;

    unsigned int result = OP_R_TYPE_INVALID;
    size_t const pairCount = sizeof(g_SubmitDirectiveBehaviors) / sizeof(g_SubmitDirectiveBehaviors[0]);
    for (size_t index = 0; index < pairCount; ++index) {
        if (op->OperationType != g_SubmitDirectiveBehaviors[index].OpType) continue;
        if (behavior->SetCurrentDirective(
                Server_MakeDirectiveInfo(DIRECTIVE_INFO_BEHAVIOR, op->Priority, g_SubmitDirectiveBehaviors[index].BehaviorID), op)) {
            result = OP_R_TYPE_ACCEPTED;
        }
    }
    return (OpRtype)result;
}

// No flid mask test.
// Retail: 0x06d5db70
SERVER_API OpRtype __cdecl SetDirectivePriority(unsigned int flid, DirectivePriority priority) {
    CSrvGameObject* obj = Server_LookupLiveObject(flid);
    if (obj == nullptr) return OP_R_TYPE_INVALID;
    IBehaviorManager* behavior = GetBehaviorManager(obj);
    if (behavior == nullptr) return OP_R_TYPE_INVALID;
    return behavior->SetDirectivePriority(priority);
}

// Retail: 0x06d5dbb0
SERVER_API int __cdecl GetBehaviorID(unsigned int flid) {
    CSrvGameObject* obj = Server_LookupLiveObject(flid);
    if (obj == nullptr) return -1;
    IBehaviorManager* behavior = GetBehaviorManager(obj);
    if (behavior == nullptr) return -1;
    return behavior->GetCurrentBehaviorIndex();
}

// Retail: 0x06d5dbe0
SERVER_API int __cdecl GetStateGraphID(unsigned int flid) {
    CSrvGameObject* obj = Server_LookupLiveObject(flid);
    if (obj == nullptr) return -1;
    IBehaviorManager* behavior = GetBehaviorManager(obj);
    if (behavior == nullptr) return -1;
    IStateGraph const* graph = behavior->GetStateGraph();
    if (graph == nullptr) return -1;
    return graph->ID;
}

// No flid mask test.
// Retail: 0x06d5dc20
SERVER_API bool __cdecl GetPersonality(unsigned int flid, Personality& outPersonality) {
    CSrvGameObject* obj = Server_LookupLiveObject(flid);
    if (obj == nullptr) return false;
    IBehaviorManager* behavior = GetBehaviorManager(obj);
    if (behavior == nullptr) return false;
    behavior->GetPersonality(outPersonality);
    return true;
}

// The callee's bool is dropped: true whenever the behavior exists.
// Retail: 0x06d5dc60
SERVER_API bool __cdecl EnableManeuver(unsigned int flid, int maneuverID, bool enable) {
    CSrvGameObject* obj = Server_LookupLiveObject(flid);
    if (obj == nullptr) return false;
    IBehaviorManager* behavior = GetBehaviorManager(obj);
    if (behavior == nullptr) return false;
    behavior->EnableManeuver(maneuverID, enable);
    return true;
}

// The callee's result is returned.
// Retail: 0x06d5dca0
SERVER_API bool __cdecl EnableAllManeuvers(unsigned int flid) {
    CSrvGameObject* obj = Server_LookupLiveObject(flid);
    if (obj == nullptr) return false;
    IBehaviorManager* behavior = GetBehaviorManager(obj);
    if (behavior == nullptr) return false;
    return behavior->EnableAllManeuvers();
}

// As EnableManeuver: the callee's bool is dropped.
// Retail: 0x06d5dcd0
SERVER_API bool __cdecl LockManeuvers(unsigned int flid, bool lock) {
    CSrvGameObject* obj = Server_LookupLiveObject(flid);
    if (obj == nullptr) return false;
    IBehaviorManager* behavior = GetBehaviorManager(obj);
    if (behavior == nullptr) return false;
    behavior->LockManeuvers(lock);
    return true;
}

// The object looked up is the second argument. A player-owned target gets
// IClient::SendServerScanNotify and SCAN_RESP_NEUTRAL; otherwise the AI answers. No null
// test on Csimple().
// Retail: 0x06d5dd10
SERVER_API ScanResponse __cdecl GetScanResponse(unsigned int scannerFlid, unsigned int targetFlid, unsigned int goodID) {
    CSrvGameObject* obj = Server_LookupLiveObject(targetFlid);
    if (obj == nullptr) return SCAN_RESP_NONE;
    unsigned int const ownerPlayer = obj->Csimple()->GetOwnerPlayer();
    if (g_Players.IsValidShipOwner(ownerPlayer, targetFlid)) {
        g_ClientInterface->SendServerScanNotify(ownerPlayer, scannerFlid, goodID);
        return SCAN_RESP_NEUTRAL;
    }
    IBehaviorManager* behavior = GetBehaviorManager(obj);
    if (behavior == nullptr) return SCAN_RESP_NONE;
    return behavior->GetScanResponse(scannerFlid);
}

// No message and no flid mask. The target manager is SystemManager::Targeting
// (SystemManager.h); its SubmitForcedTarget appends to an 8-entry id array.
// Retail: 0x06d5ddc0
SERVER_API int __cdecl SubmitForcedTarget(unsigned int shipID, unsigned int targetID) {
    CSrvGameObject* obj = Server_LookupLiveObject(shipID);
    if (obj == nullptr) return 0;
    IBehaviorManager* behavior = GetBehaviorManager(obj);
    if (behavior == nullptr) return 0;
    if (behavior->GetSys() == nullptr) return 0;
    return behavior->GetSys()->Targeting.SubmitForcedTarget(targetID);
}

// As SubmitForcedTarget, over TargetManager::RemoveForcedTarget.
// Retail: 0x06d5de00
SERVER_API int __cdecl RemoveForcedTarget(unsigned int shipID, unsigned int targetID) {
    CSrvGameObject* obj = Server_LookupLiveObject(shipID);
    if (obj == nullptr) return 0;
    IBehaviorManager* behavior = GetBehaviorManager(obj);
    if (behavior == nullptr) return 0;
    if (behavior->GetSys() == nullptr) return 0;
    return behavior->GetSys()->Targeting.RemoveForcedTarget(targetID);
}

// As SubmitForcedTarget, over TargetManager::SetPlayerEnemyClamp. No message.
// Retail: 0x06d5de40
SERVER_API bool __cdecl SetPlayerEnemyClamp(unsigned int playerID, int minRep, int maxRep) {
    CSrvGameObject* obj = Server_LookupLiveObject(playerID);
    if (obj == nullptr) return false;
    IBehaviorManager* behavior = GetBehaviorManager(obj);
    if (behavior == nullptr) return false;
    if (behavior->GetSys() == nullptr) return false;
    behavior->GetSys()->Targeting.SetPlayerEnemyClamp(minRep, maxRep);
    return true;
}

// The receiver step, used four times below.
static void FormationSendIDsToOwner(IObjRW const* obj, std::vector<unsigned int> const& ids) {
    CObject const* const cobj = obj->Cobject();
    if (cobj == nullptr)
        return;
    if (!IsObjectClass(cobj, CObject::CLASS_SHIP))
        return;
    CShip const* const shipCobj = static_cast<CShip const*>(cobj);
    if (!shipCobj->IsPlayer())
        return;
    g_ClientInterface->SendServerMiscObjUpdateFormation(shipCobj->GetOwnerPlayer(), ids);
}

// Arguments: the ship changing formation, its new leader (may be 0), its offset. Returns
// FORMATION_RTYPE_NOT_FOUND when the ship does not resolve, else FORMATION_RTYPE_OK.
// Outside SP an unchanged leader returns early. Outside SP, before the change the old
// leader's formation is broadcast (old leader id only when it has followers, every
// follower id except the ship's; the ship still receives it), and after the change the
// new leader's (leader id always, no exclusion). Receivers are the followers and the
// leader whose Cobject() is a player CShip, via SendServerMiscObjUpdateFormation.
// The old leader drops the ship unless it is the ship (compared by GetID); the new leader
// adds it unless it is the ship (compared by pointer).
// followers[i] is read for i < count with no bound against the 16-entry array, as in the
// original.
// Retail: 0x06d5d7a0
SERVER_API FormationRtype __cdecl UpdateFormationState(unsigned int shipFlid, unsigned int leaderFlid, const Vector& offset) {
    CSrvGameObject* ship = Server_LookupLiveObject(shipFlid);
    if (ship == nullptr) return FORMATION_RTYPE_NOT_FOUND;

    IObjRW* oldLeader = nullptr;
    ship->GetFormationLeader(oldLeader);
    IObjRW* const newLeader = Server_LookupLiveObject(leaderFlid);
    if (!SinglePlayer() && newLeader == oldLeader)
        return FORMATION_RTYPE_OK;

    if (!SinglePlayer() && oldLeader != nullptr) {
        std::vector<unsigned int> ids;
        int const count = oldLeader->GetFormationFollowerCount();
        IObjRW* followers[0x10];
        oldLeader->GetFormationFollowers(followers, 0x10);
        if (count != 0)
            ids.push_back(oldLeader->GetID());
        for (int i = 0; i < count; ++i) {
            if (followers[i]->GetID() != ship->GetID())
                ids.push_back(followers[i]->GetID());
        }
        for (int i = 0; i < count; ++i)
            FormationSendIDsToOwner(followers[i], ids);
        FormationSendIDsToOwner(oldLeader, ids);
    }

    if (oldLeader != nullptr && oldLeader->GetID() != ship->GetID())
        (void)oldLeader->RemoveFormationFollower(ship);
    (void)ship->SetFormationLeader(newLeader);
    (void)ship->SetFormationOffset(offset);
    if (newLeader != nullptr && newLeader != ship)
        (void)newLeader->AddFormationFollower(ship);

    if (SinglePlayer() || newLeader == nullptr)
        return FORMATION_RTYPE_OK;
    std::vector<unsigned int> ids;
    int const count = newLeader->GetFormationFollowerCount();
    IObjRW* followers[0x10];
    newLeader->GetFormationFollowers(followers, 0x10);
    ids.push_back(newLeader->GetID());
    for (int i = 0; i < count; ++i)
        ids.push_back(followers[i]->GetID());
    for (int i = 0; i < count; ++i)
        FormationSendIDsToOwner(followers[i], ids);
    FormationSendIDsToOwner(newLeader, ids);
    return FORMATION_RTYPE_OK;
}

// Forwards to IBehaviorManager::RefreshStateGraph.
// Retail: 0x06d5db40
SERVER_API void __cdecl RefreshStateGraph(unsigned int flid) {
    CSrvGameObject* obj = Server_LookupLiveObject(flid);
    if (obj == nullptr) return;
    IBehaviorManager* behavior = GetBehaviorManager(obj);
    if (behavior == nullptr) return;
    behavior->RefreshStateGraph();
}

} // namespace AI

} // namespace pub
