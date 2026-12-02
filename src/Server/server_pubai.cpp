// The pub::AI exports: submitting states and directives to an AI object's behavior manager, and
// reading and setting its personality, maneuvers, scan response, forced target and formation
// state.
//
// Retail: Server.dll, namespace pub::AI.

#include "../include/server_pub.h"
#include "../include/common_pathfind.h" // PathfindManager (pub::AI::SubmitState)
#include "../include/common_id.h"
#include "../include/common_goods.h"
#include "../include/common_universe.h"
#include "../include/common_archetype.h"
#include "../include/common_reputation.h"
#include "../include/common_iface.h"
#include "../include/common_cobjdb.h"
#include "../include/common_csys.h"
#include "../include/common_cobject.h"
#include "../include/server_playerdata.h"
#include "../include/server_exports.h"
#include "../include/server_basedb.h"
#include "../include/server_cobject.h"
#include "../include/common_physys.h"
#include "../include/server_gameobject.h"
#include "../include/server_sysdb.h"
#include "../include/common_misc.h"
#include "../include/common_net.h"      // IsMPServer (AdjustCash's gate)
#include "../include/common_newchar.h"   // RtcSlider::get_slider (pub::GF::GetRtcPerformanceSlider)
#include "../include/x86math.h"      // CI3DMathEngine::MatrixToQuaternion (pub::Player::SetCamera)
#include "../include/server_createinfo.h" // Server_Acquire3DMathEngine (FUN_06d5ff70)
#include "../include/rpc_iclient.h"
#include "../include/rpc_iclient_args.h" // PayloadServerSetDirective (pub::AI::SubmitDirective)
#include "../include/server_savefile.h"   // SaveGame_Writer / ISave / Server_FLS1Transform
#include "../include/common_casteroid.h"
#include "server_internal.h"
#include <windows.h>
#include <cstdint>
#include <new>
#include <cmath>
#include <cstring>
#include <map>
#include <stdexcept>   // std::out_of_range (Server_VibeID_Free, FUN_06d15f90)
#include <vector>
#include <list>
#include <cwchar>      // wcslen / wcstombs / swprintf

namespace pub {

// ===========================================================================
// pub::AI exports
// ===========================================================================
namespace AI {

// OP_RTYPE values. Retail exports no enumerator names; the names in common_pubai.h are the
// port's. The functions below return the literal retail values:
//   0  SubmitState: personality applied / zone cleared
//   1  SubmitDirective: accepted (sent to the player's client, or set on the AI)
//   2  SubmitDirective: the AI already has a current directive
//   4  bad id (both), and every SubmitState zone / flag / unknown-op exit
//   5  op failed validate(), no object, not a CSimple, or no behavior for this op
// (IBehaviorManager::set_directive_priority in Common adds 1 and 3.)

// SubmitDirective builds the IDirectiveInfo at S+0x10: Kind (0 cancel, 1 behavior, 2 player
// maneuver), Priority = BaseOp::Priority, BehaviorId (-1 until a branch sets it). Common's own
// builders use the same three words (e.g. common_launchaction.cpp).
static IDirectiveInfo Server_MakeDirectiveInfo(unsigned int kind, unsigned int opField08,
                                               unsigned int behaviorID) {
    IDirectiveInfo dir;
    dir.m_Kind = (int)kind;
    dir.m_Priority = (pub::AI::DirectivePriority)opField08;
    dir.m_BehaviorID = behaviorID;
    return dir;
}

// pub::AI::SubmitState -- retail 0x7c8d0 (.text:06d5c8d0). GetBehaviorManager is not
// null-tested (retail would fault). SetZoneBehaviorParams builds a
// PathfindManager::UserZone for the manager's PathfindManager (+0x0c); SetFlagParams sets
// one of two bytes. Zone and flag ops, and unknown ops, return 4.
SERVER_API OpRtype __cdecl SubmitState(unsigned int flid, CBaseOp* op) {
    if ((flid & 0x3fffffff) == 0) return (OpRtype)4;
    CSrvGameObject* obj = Server_LookupLiveObject(flid);
    if (obj == nullptr) return (OpRtype)4;
    IBehaviorManager* behavior = GetBehaviorManager(obj);

    if (op->m_OpType == OP_TYPE_SET_PERSONALITY_PARAMS) {
        CSetPersonalityParams* params = static_cast<CSetPersonalityParams*>(op);
        behavior->SetStateGraph(params->m_StateGraphID, false);
        // -1 means "leave the callback as it is".
        if (params->m_DirectiveCallbackObject != reinterpret_cast<CDirectiveCallback*>(-1)) {
            behavior->SetDirectiveCallback(params->m_DirectiveCallbackObject);
        }
        if (params->m_ContentCallbackObject != reinterpret_cast<CContentCallback*>(-1)) {
            behavior->SetContentCallback(params->m_ContentCallbackObject);
        }
        if (params->m_SetPersonality != 0) {
            behavior->SetPersonality(params->m_Value);
        }
        return OP_R_TYPE_SUCCESS;
    }

    if (op->m_OpType == OP_TYPE_SET_ZONE_BEHAVIOR_PARAMS) {
        CSetZoneBehaviorParams* params = static_cast<CSetZoneBehaviorParams*>(op);
        PathfindManager* pathfind = behavior->m_Pathfind;                // IBehaviorManager+0x0c

        // The inline ctor sets boxRotation = identity, boxCenter = 0 (common_pathfind.h).
        PathfindManager::UserZone zone;
        // Deviation: retail writes only the fields each zone kind uses and submits the rest
        // as stack residue (+0x08/+0x14/+0x54 for a box, +0x08 for kind 2, +0x00 for an
        // unknown kind, +0x04 for an unknown mode). The port zeroes those fields first.
        zone.mode = CSetZoneBehaviorParams::ZONE_SPHERE;
        zone.invert = 0;
        zone.targetPoint = {0.0f, 0.0f, 0.0f};
        zone.radius = 0.0f;
        zone.boxHalfExtent = {0.0f, 0.0f, 0.0f};
        zone.targetKey = 0;

        if (params->m_InvertMode == CSetZoneBehaviorParams::INVERT_NORMAL) {
            zone.invert = 0;
        } else if (params->m_InvertMode == CSetZoneBehaviorParams::INVERT_INVERTED) {
            zone.invert = 1;
        } else if (params->m_InvertMode == CSetZoneBehaviorParams::INVERT_CLEAR_USER_ZONE) {
            pathfind->ClearUserZone();
            return OP_R_TYPE_SUCCESS;
        }

        // m_BoxMin = Params+0x24..+0x2c, m_BoxMax = Params+0x30..+0x38.
        if (params->m_Mode == CSetZoneBehaviorParams::ZONE_SPHERE) {
            zone.mode = CSetZoneBehaviorParams::ZONE_SPHERE;
            zone.targetPoint = params->m_TargetPoint;
            zone.radius = params->m_Radius;
        } else if (params->m_Mode == CSetZoneBehaviorParams::ZONE_BOX) {
            // Center = (max + min) * 0.5f (DAT_06d6b9cc), each component stored to float
            // before use; extents = |min - center|. Retail re-copies an identity into the
            // rotation, which changes nothing.
            zone.mode = CSetZoneBehaviorParams::ZONE_BOX;
            float const centerX = (params->m_BoxMax.x + params->m_BoxMin.x) * 0.5f;
            float const centerY = (params->m_BoxMax.y + params->m_BoxMin.y) * 0.5f;
            float const centerZ = (params->m_BoxMax.z + params->m_BoxMin.z) * 0.5f;
            zone.boxCenter = {centerX, centerY, centerZ};
            zone.boxHalfExtent.x = std::fabs(params->m_BoxMin.x - centerX);
            zone.boxHalfExtent.y = std::fabs(params->m_BoxMin.y - centerY);
            zone.boxHalfExtent.z = std::fabs(params->m_BoxMin.z - centerZ);
        } else if (params->m_Mode == CSetZoneBehaviorParams::ZONE_OBJECT) {
            zone.mode = CSetZoneBehaviorParams::ZONE_OBJECT;
            zone.radius = params->m_Radius;
            zone.targetKey = params->m_TargetID;
        }
        // Every kind, known or not, is submitted.
        pathfind->SubmitUserZone(zone);
        return (OpRtype)4;
    }

    if (op->m_OpType != OP_TYPE_SET_FLAG_PARAMS)
        return (OpRtype)4;
    CSetFlagParams* params = static_cast<CSetFlagParams*>(op);
    if (params->m_FlagID == 0) {
        // Byte PathfindManager+0x245 (common_pathfind.h m_ObstacleAvoidanceEnabled).
        behavior->m_Pathfind->m_ObstacleAvoidanceEnabled = params->m_Value;
    } else if (params->m_FlagID == 1) {
        // Byte SystemManager+0x11c0 == m_GunGroups (+0x12c) + 0x1094, the "fire control
        // active" byte common_aifirecontrol.cpp tests.
        behavior->m_Sys->m_GunGroups.m_Enabled = params->m_Value;
    }
    return (OpRtype)4;

}

// OpType -> behavior id pairs of SubmitDirective's AI branch, in retail's test order
// (.text:06d5d48b: thirteen independent compares, each setting IDirectiveInfo word 0 = 1
// and word 2 = the id before set_current_directive).
struct SubmitDirectiveBehavior {
    int opType;
    unsigned int behaviorID;
};
static const SubmitDirectiveBehavior g_SubmitDirectiveBehaviors[] = {
    { OP_TYPE_DIRECTIVE_GOTO_OP,              0x02 },
    { OP_TYPE_DIRECTIVE_FOLLOW_OP,            0x11 },
    { OP_TYPE_DIRECTIVE_TRAIL_OP,             0x03 },
    { OP_TYPE_DIRECTIVE_DOCK_OP,              0x07 },
    { OP_TYPE_DIRECTIVE_DELAY_OP,             0x14 },
    { OP_TYPE_DIRECTIVE_IDLE_OP,              0x06 },
    { OP_TYPE_DIRECTIVE_LAUNCH_OP,            0x08 },
    { OP_TYPE_DIRECTIVE_INSTANT_TRADELANE_OP,  0x09 },
    { OP_TYPE_DIRECTIVE_GUIDE_OP,             0x0e },
    { OP_TYPE_DIRECTIVE_FACE_OP,              0x0f },
    { OP_TYPE_DIRECTIVE_EVADE_OP,             0x05 },
    { OP_TYPE_DIRECTIVE_DRASTIC_EVADE_OP,      0x12 },
    { OP_TYPE_DIRECTIVE_TRACTOR_BEAM_OP,       0x10 },
};

// pub::AI::SubmitDirective -- retail 0x7cbb0 (.text:06d5cbb0). Jump tables at .text:06d5d768
// (7 dwords) and .text:06d5d784 (19 bytes, indexed by OpType - 3).
// The object must be a CSimple with an m_ObjectDB (+0xac). When its owner player (+0xb4)
// passes the inlined PlayerDB::is_valid_ship_owner (a live slot whose ship +0x3e4 is this
// object), the directive goes to that player's client (player branch); otherwise to the AI.
SERVER_API OpRtype __cdecl SubmitDirective(unsigned int flid, CBaseOp* op) {
    if ((flid & 0x3fffffff) == 0) return (OpRtype)4;
    if (!op->Validate()) return OP_R_TYPE_INVALID;

    CSrvGameObject* obj = Server_LookupLiveObject(flid);
    if (obj == nullptr) return OP_R_TYPE_INVALID;

    CObject const* inspected = obj->Cobject();
    if (inspected == nullptr) return OP_R_TYPE_INVALID;
    if (!IsObjectClass(inspected, CObject::CLASS_SIMPLE)) return OP_R_TYPE_INVALID;
    if (static_cast<CSimple const*>(inspected)->m_ObjectDB == nullptr) return OP_R_TYPE_INVALID;

    // No null test on csimple() (retail would fault reading +0xb4 of null).
    unsigned int ownerPlayer = obj->Csimple()->m_OwnerPlayer;

    if (g_Players.IsValidShipOwner(ownerPlayer, flid)) {
        // Player branch. Each of the six supported kinds default-constructs the struct
        // (+0x18 = -1, +0x40 = 3, the rest 0), fills its fields, stores the kind at +0x00
        // and sends IClient slot 100 (+0x190) with (&OwnerPlayer, &Info); every send returns
        // 1. Any other op returns 5 with no send. Pad_0x09 / Pad_0x91 are stack residue in
        // retail; zeroed here (rpclocal's marshal zeroes them again).
        PayloadServerSetDirective info = {};
        info.dockPortIndex = -1;
        info.gotoMode = GOTO_KIND_NONE;

        if (op->m_OpType == OP_TYPE_DIRECTIVE_CANCEL_OP) {
            info.directiveKind = DIRECTIVE_KIND_CANCEL;
        } else if (op->m_OpType == OP_TYPE_DIRECTIVE_DELAY_OP) {
            CDirectiveDelayOp* delay = static_cast<CDirectiveDelayOp*>(op);
            info.delaySeconds = delay->m_DelaySeconds;
            info.directiveKind = DIRECTIVE_KIND_DELAY;
        } else if (op->m_OpType == OP_TYPE_DIRECTIVE_DOCK_OP) {
            CDirectiveDockOp* dock = static_cast<CDirectiveDockOp*>(op);
            info.dockObjectID = dock->m_DockObjectID;
            info.dockSecondaryObjectID = dock->m_NextRingID;
            info.dockApproachCleared = dock->m_HasDockPortIndex;
            info.dockPortIndex = dock->m_DockPortIndex;
            info.proxTargetID = (unsigned int)dock->m_TetherObjectID;
            info.proxNearDist = dock->m_TetherNearRange;
            info.proxFarDist = dock->m_TetherFarRange;
            info.directiveKind = DIRECTIVE_KIND_DOCK;
        } else if (op->m_OpType == OP_TYPE_DIRECTIVE_FOLLOW_OP) {
            CDirectiveFollowOp* follow = static_cast<CDirectiveFollowOp*>(op);
            info.followTargetID = follow->m_TargetID;
            info.followDistance = follow->m_FollowDistance;
            info.followOffset = {follow->m_FollowOffsetX, follow->m_FollowOffsetY, follow->m_FollowOffsetZ};
            info.followEngageRange = follow->m_EngageRange;
            info.directiveKind = DIRECTIVE_KIND_FOLLOW;
        } else if (op->m_OpType == OP_TYPE_DIRECTIVE_IDLE_OP) {
            info.directiveKind = DIRECTIVE_KIND_IDLE;
        } else if (op->m_OpType == OP_TYPE_DIRECTIVE_GOTO_OP) {
            // The only kind that fills +0x84..+0x90 (the others zero it before the send).
            CDirectiveGotoOp* directiveGotoOp = static_cast<CDirectiveGotoOp*>(op);
            info.gotoMode = directiveGotoOp->m_GotoKind;
            info.gotoDestination = directiveGotoOp->m_Destination;
            info.gotoTargetID = directiveGotoOp->m_TargetID;
            info.splineP1.xBits = directiveGotoOp->m_SplineP1X;
            info.splineP1.yBits = directiveGotoOp->m_SplineP1Y;
            info.splineP1.zBits = directiveGotoOp->m_SplineP1Z;
            info.splineP2.xBits = directiveGotoOp->m_SplineP2X;
            info.splineP2.yBits = directiveGotoOp->m_SplineP2Y;
            info.splineP2.zBits = directiveGotoOp->m_SplineP2Z;
            info.splineP0.xBits = directiveGotoOp->m_SplineP0X;
            info.splineP0.yBits = directiveGotoOp->m_SplineP0Y;
            info.splineP0.zBits = directiveGotoOp->m_SplineP0Z;
            info.splineP3.xBits = directiveGotoOp->m_SplineP3X;
            info.splineP3.yBits = directiveGotoOp->m_SplineP3Y;
            info.splineP3.zBits = directiveGotoOp->m_SplineP3Z;
            info.gotoRange = directiveGotoOp->m_ArrivalRange;
            info.gotoSpeed = directiveGotoOp->m_MaxSpeed;
            info.gotoFlyThrough = directiveGotoOp->m_FlyThrough;
            info.Field_0x8d = directiveGotoOp->m_Field59;
            info.gotoCruise = directiveGotoOp->m_GotoCruise;
            info.gotoNoCruise = directiveGotoOp->m_GotoNoCruise;
            info.proxTargetID = directiveGotoOp->m_TetherObjectID;
            info.proxNearDist = directiveGotoOp->m_TetherNearRange;
            info.proxFarDist = directiveGotoOp->m_TetherFarRange;
            info.gotoDisableAvoidance = directiveGotoOp->m_DisableAvoidance;
            info.directiveKind = DIRECTIVE_KIND_GOTO;
        } else {
            // Trail, Strafe, Face, Ram, TractorBeam, Evade, DrasticEvade, Launch,
            // InstantTradelane, Formation, Guide, WaitForShip, WaitForPlayerManeuver and the
            // Set*Params ops.
            return OP_R_TYPE_INVALID;
        }

        g_ClientInterface->SendServerSetDirective(ownerPlayer, info);
        return OP_R_TYPE_ACCEPTED;
    }

    // AI branch. GetBehaviorManager is not null-tested (retail would fault).
    IBehaviorManager* behavior = GetBehaviorManager(obj);

    if (op->m_OpType == OP_TYPE_DIRECTIVE_WAIT_FOR_PLAYER_MANEUVER_OP) {
        // Kind 2 with the named behaviour; an unknown name returns 5.
        CDirectiveWaitForPlayerManeuverOp* wait = static_cast<CDirectiveWaitForPlayerManeuverOp*>(op);
        int const behaviorID = BehaviorTypes::GetBehaviorID(wait->m_BehaviorName);
        if (behaviorID == -1) return OP_R_TYPE_INVALID;
        behavior->SetCurrentDirective(
            Server_MakeDirectiveInfo(2, op->m_Priority, (unsigned int)behaviorID), op);
        return OP_R_TYPE_ACCEPTED;
    }

    if (op->m_OpType == OP_TYPE_DIRECTIVE_CANCEL_OP) {
        // The callee's result is ignored.
        behavior->SetCurrentDirective(Server_MakeDirectiveInfo(0, op->m_Priority, 0xffffffff), op);
        return OP_R_TYPE_ACCEPTED;
    }

    // A current directive whose word 0 is non-zero blocks every other op.
    int const currentKind = behavior->GetCurrentDirective()->m_Kind;
    if (currentKind != 0) return OP_R_TYPE_DIRECTIVE_BUSY;

    unsigned int result = OP_R_TYPE_INVALID;
    size_t const pairCount = sizeof(g_SubmitDirectiveBehaviors) / sizeof(g_SubmitDirectiveBehaviors[0]);
    for (size_t index = 0; index < pairCount; ++index) {
        if (op->m_OpType != g_SubmitDirectiveBehaviors[index].opType) continue;
        if (behavior->SetCurrentDirective(
                Server_MakeDirectiveInfo(1, op->m_Priority, g_SubmitDirectiveBehaviors[index].behaviorID), op)) {
            result = OP_R_TYPE_ACCEPTED;
        }
    }
    return (OpRtype)result;
}

// pub::AI::set_directive_priority -- retail 0x7db70. No Flid mask test.
SERVER_API OpRtype __cdecl SetDirectivePriority(unsigned int flid, DirectivePriority priority) {
    CSrvGameObject* obj = Server_LookupLiveObject(flid);
    if (obj == nullptr) return OP_R_TYPE_INVALID;
    IBehaviorManager* behavior = GetBehaviorManager(obj);
    if (behavior == nullptr) return OP_R_TYPE_INVALID;
    return behavior->SetDirectivePriority(priority);
}

// pub::AI::get_behavior_id -- retail 0x7dbb0. IBehaviorManager+0xc0.
SERVER_API int __cdecl GetBehaviorID(unsigned int flid) {
    CSrvGameObject* obj = Server_LookupLiveObject(flid);
    if (obj == nullptr) return -1;
    IBehaviorManager* behavior = GetBehaviorManager(obj);
    if (behavior == nullptr) return -1;
    return behavior->m_CurrentBehaviorIndex;
}

// pub::AI::get_state_graph_id -- retail 0x7dbe0. State graph at IBehaviorManager+0x04.
SERVER_API int __cdecl GetStateGraphID(unsigned int flid) {
    CSrvGameObject* obj = Server_LookupLiveObject(flid);
    if (obj == nullptr) return -1;
    IBehaviorManager* behavior = GetBehaviorManager(obj);
    if (behavior == nullptr) return -1;
    IStateGraph const* graph = behavior->m_StateGraph;
    if (graph == nullptr) return -1;
    return graph->id;
}

// pub::AI::get_personality -- retail 0x7dc20, ?get_personality@AI@pub@@YA_NIAAVPersonality@12@@Z.
// No Flid mask test.
SERVER_API bool __cdecl GetPersonality(unsigned int flid, Personality& outPersonality) {
    CSrvGameObject* obj = Server_LookupLiveObject(flid);
    if (obj == nullptr) return false;
    IBehaviorManager* behavior = GetBehaviorManager(obj);
    if (behavior == nullptr) return false;
    behavior->GetPersonality(outPersonality);
    return true;
}

// pub::AI::enable_maneuver -- retail 0x7dc60. The callee's bool is dropped: true whenever
// the behavior exists.
SERVER_API bool __cdecl EnableManeuver(unsigned int flid, int maneuverID, bool enable) {
    CSrvGameObject* obj = Server_LookupLiveObject(flid);
    if (obj == nullptr) return false;
    IBehaviorManager* behavior = GetBehaviorManager(obj);
    if (behavior == nullptr) return false;
    behavior->EnableManeuver(maneuverID, enable);
    return true;
}

// pub::AI::enable_all_maneuvers -- retail 0x7dca0. A tail call, so the callee's result is
// returned.
SERVER_API bool __cdecl EnableAllManeuvers(unsigned int flid) {
    CSrvGameObject* obj = Server_LookupLiveObject(flid);
    if (obj == nullptr) return false;
    IBehaviorManager* behavior = GetBehaviorManager(obj);
    if (behavior == nullptr) return false;
    return behavior->EnableAllManeuvers();
}

// pub::AI::lock_maneuvers -- retail 0x7dcd0. As enable_maneuver: the callee's bool is
// dropped.
SERVER_API bool __cdecl LockManeuvers(unsigned int flid, bool lock) {
    CSrvGameObject* obj = Server_LookupLiveObject(flid);
    if (obj == nullptr) return false;
    IBehaviorManager* behavior = GetBehaviorManager(obj);
    if (behavior == nullptr) return false;
    behavior->LockManeuvers(lock);
    return true;
}

// pub::AI::get_scan_response -- retail 0x7dd10. The object looked up is the second
// argument. A player-owned target gets IClient::SendServerScanNotify (+0x1b4) and 3;
// otherwise the AI answers. No null test on csimple().
SERVER_API ScanResponse __cdecl GetScanResponse(unsigned int scannerFlid, unsigned int targetFlid, unsigned int goodID) {
    CSrvGameObject* obj = Server_LookupLiveObject(targetFlid);
    if (obj == nullptr) return SCAN_RESP_NONE;
    unsigned int const ownerPlayer = obj->Csimple()->m_OwnerPlayer;
    if (g_Players.IsValidShipOwner(ownerPlayer, targetFlid)) {
        g_ClientInterface->SendServerScanNotify(ownerPlayer, scannerFlid, goodID);
        return SCAN_RESP_NEUTRAL;
    }
    IBehaviorManager* behavior = GetBehaviorManager(obj);
    if (behavior == nullptr) return SCAN_RESP_NONE;
    return behavior->GetScanResponse(scannerFlid);
}

// pub::AI::submit_forced_target -- retail 0x7ddc0. No message and no Flid mask. The
// TargetManager is SystemManager+0x142C (SystemManager::Targeting, common_systemmanager.h);
// submit_forced_target (Common 0x062eec10) appends to an 8-entry id array.
SERVER_API int __cdecl SubmitForcedTarget(unsigned int shipID, unsigned int targetID) {
    CSrvGameObject* obj = Server_LookupLiveObject(shipID);
    if (obj == nullptr) return 0;
    IBehaviorManager* behavior = GetBehaviorManager(obj);
    if (behavior == nullptr) return 0;
    if (behavior->m_Sys == nullptr) return 0;
    return behavior->m_Sys->m_Targeting.SubmitForcedTarget(targetID);
}

// pub::AI::remove_forced_target -- retail 0x7de00. As submit_forced_target, over
// TargetManager::remove_forced_target (Common 0x062eec50).
SERVER_API int __cdecl RemoveForcedTarget(unsigned int shipID, unsigned int targetID) {
    CSrvGameObject* obj = Server_LookupLiveObject(shipID);
    if (obj == nullptr) return 0;
    IBehaviorManager* behavior = GetBehaviorManager(obj);
    if (behavior == nullptr) return 0;
    if (behavior->m_Sys == nullptr) return 0;
    return behavior->m_Sys->m_Targeting.RemoveForcedTarget(targetID);
}

// pub::AI::set_player_enemy_clamp -- retail 0x7de40. As submit_forced_target, over
// TargetManager::set_player_enemy_clamp (Common 0x062ee5e0, stores DAT_063ec754/758). No
// message.
SERVER_API bool __cdecl SetPlayerEnemyClamp(unsigned int playerID, int minRep, int maxRep) {
    CSrvGameObject* obj = Server_LookupLiveObject(playerID);
    if (obj == nullptr) return false;
    IBehaviorManager* behavior = GetBehaviorManager(obj);
    if (behavior == nullptr) return false;
    if (behavior->m_Sys == nullptr) return false;
    behavior->m_Sys->m_Targeting.SetPlayerEnemyClamp(minRep, maxRep);
    return true;
}

// pub::AI::update_formation_state -- retail 0x7d7a0,
// ?update_formation_state@AI@pub@@YA?AW4FORMATION_RTYPE@@IIABVVector@@@Z (the global enum).
// Arguments: the ship changing formation, its new leader (may be 0), its offset. Returns -3
// when the ship does not resolve, else 0.
// Outside SP an unchanged leader returns early. Outside SP, before the change the old
// leader's formation is broadcast (old leader id only when it has followers, every
// follower id except the ship's; the ship still receives it), and after the change the
// new leader's (leader id always, no exclusion). Receivers are the followers and the
// leader whose cobject() is a player CShip (byte +0x2bd), via IClient slot 120 (+0x1e0).
// The old leader drops the ship unless it is the ship (compared by get_id); the new leader
// adds it unless it is the ship (compared by pointer).
// Retail reads Followers[i] for i < count with no bound against the 16-entry array; so
// does the port.

// The receiver step retail inlines four times.
static void FormationSendIDsToOwner(IObjRW const* obj, std::vector<unsigned int> const& ids) {
    CObject const* const cobj = obj->Cobject();                    // +0x150
    if (cobj == nullptr)
        return;
    if (!IsObjectClass(cobj, CObject::CLASS_SHIP))
        return;
    CShip const* const shipCobj = static_cast<CShip const*>(cobj);
    if (shipCobj->m_IsPlayer == 0)                                  // +0x2bd
        return;
    g_ClientInterface->SendServerMiscObjUpdateFormation(shipCobj->m_OwnerPlayer, ids);   // +0xb4
}

SERVER_API FormationRtype __cdecl UpdateFormationState(unsigned int shipFlid, unsigned int leaderFlid, const Vector& offset) {
    CSrvGameObject* ship = Server_LookupLiveObject(shipFlid);
    if (ship == nullptr) return FORMATION_RTYPE_NOT_FOUND;

    IObjRW* oldLeader = nullptr;
    ship->GetFormationLeader(oldLeader);                           // IObjInspect +0xb0
    IObjRW* const newLeader = Server_LookupLiveObject(leaderFlid);
    if (!SinglePlayer() && newLeader == oldLeader)
        return FORMATION_RTYPE_OK;

    if (!SinglePlayer() && oldLeader != nullptr) {
        std::vector<unsigned int> ids;
        int const count = oldLeader->GetFormationFollowerCount(); // IObjAffect +0x20
        IObjRW* followers[0x10];
        oldLeader->GetFormationFollowers(followers, 0x10);        // +0x14c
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
        (void)oldLeader->RemoveFormationFollower(ship);           // IObjAffect +0x1c
    (void)ship->SetFormationLeader(newLeader);                    // +0x10
    (void)ship->SetFormationOffset(offset);                       // +0x14
    if (newLeader != nullptr && newLeader != ship)
        (void)newLeader->AddFormationFollower(ship);              // +0x18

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

// pub::AI::refresh_state_graph -- retail 0x7db40, a tail call into
// IBehaviorManager::refresh_state_graph.
SERVER_API void __cdecl RefreshStateGraph(unsigned int flid) {
    CSrvGameObject* obj = Server_LookupLiveObject(flid);
    if (obj == nullptr) return;
    IBehaviorManager* behavior = GetBehaviorManager(obj);
    if (behavior == nullptr) return;
    behavior->RefreshStateGraph();
}

} // namespace AI

} // namespace pub
