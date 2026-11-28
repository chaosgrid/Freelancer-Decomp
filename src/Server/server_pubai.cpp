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
#include "../include/x86math.h"      // I3DMathEngine::MatrixToQuaternion (pub::Player::SetCamera)
#include "../include/server_createinfo.h" // Server_Acquire3DMathEngine (FUN_06d5ff70)
#include "../include/rpc_iclient.h"
#include "../include/rpc_iclient_args.h" // FPayloadServerSetDirective (pub::AI::SubmitDirective)
#include "../include/server_savefile.h"   // SaveGame_Writer / ISave / Server_FLS1Transform
#include "../include/common_casteroid.h"
#include "server_internal.h"
#include <windows.h>
#include <cstdint>
#include <new>
#include <cmath>
#include <cstring>     // std::memcpy (SpaceObj::Create EquipIdMaker seed)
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
static IDirectiveInfo Server_MakeDirectiveInfo(unsigned int Kind, unsigned int OpField08,
                                               unsigned int BehaviorId) {
    IDirectiveInfo Dir;
    Dir.Kind = static_cast<int>(Kind);
    Dir.Priority = static_cast<pub::AI::DirectivePriority>(OpField08);
    Dir.BehaviorId = BehaviorId;
    return Dir;
}

// pub::AI::SubmitState -- retail 0x7c8d0 (.text:06d5c8d0). GetBehaviorManager is not
// null-tested (retail would fault). SetZoneBehaviorParams builds a
// PathfindManager::UserZone for the manager's PathfindManager (+0x0c); SetFlagParams sets
// one of two bytes. Zone and flag ops, and unknown ops, return 4.
SERVER_API OP_RTYPE __cdecl SubmitState(unsigned int Flid, BaseOp* Op) {
    if ((Flid & 0x3fffffff) == 0) return static_cast<OP_RTYPE>(4);
    GameObject* Obj = Server_LookupLiveObject(Flid);
    if (Obj == nullptr) return static_cast<OP_RTYPE>(4);
    IBehaviorManager* Behavior = GetBehaviorManager(Obj);

    if (Op->OpType == OpType_SetPersonalityParams) {
        SetPersonalityParams* Params = static_cast<SetPersonalityParams*>(Op);
        Behavior->set_state_graph(Params->StateGraphId, false);
        // -1 means "leave the callback as it is".
        if (Params->DirectiveCallbackObject != reinterpret_cast<DirectiveCallback*>(-1)) {
            Behavior->set_directive_callback(Params->DirectiveCallbackObject);
        }
        if (Params->ContentCallbackObject != reinterpret_cast<ContentCallback*>(-1)) {
            Behavior->set_content_callback(Params->ContentCallbackObject);
        }
        if (Params->bSetPersonality != 0) {
            Behavior->set_personality(Params->Value);
        }
        return OpRTypeSuccess;
    }

    if (Op->OpType == OpType_SetZoneBehaviorParams) {
        SetZoneBehaviorParams* Params = static_cast<SetZoneBehaviorParams*>(Op);
        PathfindManager* Pathfind = Behavior->Pathfind;                // IBehaviorManager+0x0c

        // The inline ctor sets BoxRotation = identity, BoxCenter = 0 (common_pathfind.h).
        PathfindManager::UserZone Zone;
        // Deviation: retail writes only the fields each zone kind uses and submits the rest
        // as stack residue (+0x08/+0x14/+0x54 for a box, +0x08 for kind 2, +0x00 for an
        // unknown kind, +0x04 for an unknown mode). The port zeroes those fields first.
        Zone.Mode = SetZoneBehaviorParams::kZoneSphere;
        Zone.Invert = 0;
        Zone.TargetPoint.x = 0.0f;
        Zone.TargetPoint.y = 0.0f;
        Zone.TargetPoint.z = 0.0f;
        Zone.Radius = 0.0f;
        Zone.BoxHalfExtent.x = 0.0f;
        Zone.BoxHalfExtent.y = 0.0f;
        Zone.BoxHalfExtent.z = 0.0f;
        Zone.TargetKey = 0;

        if (Params->InvertMode == SetZoneBehaviorParams::kInvertNormal) {
            Zone.Invert = 0;
        } else if (Params->InvertMode == SetZoneBehaviorParams::kInvertInverted) {
            Zone.Invert = 1;
        } else if (Params->InvertMode == SetZoneBehaviorParams::kInvertClearUserZone) {
            Pathfind->clear_user_zone();
            return OpRTypeSuccess;
        }

        // BoxMin = Params+0x24..+0x2c, BoxMax = Params+0x30..+0x38.
        if (Params->Mode == SetZoneBehaviorParams::kZoneSphere) {
            Zone.Mode = SetZoneBehaviorParams::kZoneSphere;
            Zone.TargetPoint.x = Params->TargetPoint.x;
            Zone.TargetPoint.y = Params->TargetPoint.y;
            Zone.TargetPoint.z = Params->TargetPoint.z;
            Zone.Radius = Params->Radius;
        } else if (Params->Mode == SetZoneBehaviorParams::kZoneBox) {
            // Center = (max + min) * 0.5f (DAT_06d6b9cc), each component stored to float
            // before use; extents = |min - center|. Retail re-copies an identity into the
            // rotation, which changes nothing.
            Zone.Mode = SetZoneBehaviorParams::kZoneBox;
            float const CenterX = (Params->BoxMax.x + Params->BoxMin.x) * 0.5f;
            float const CenterY = (Params->BoxMax.y + Params->BoxMin.y) * 0.5f;
            float const CenterZ = (Params->BoxMax.z + Params->BoxMin.z) * 0.5f;
            Zone.BoxCenter.x = CenterX;
            Zone.BoxCenter.y = CenterY;
            Zone.BoxCenter.z = CenterZ;
            Zone.BoxHalfExtent.x = std::fabs(Params->BoxMin.x - CenterX);
            Zone.BoxHalfExtent.y = std::fabs(Params->BoxMin.y - CenterY);
            Zone.BoxHalfExtent.z = std::fabs(Params->BoxMin.z - CenterZ);
        } else if (Params->Mode == SetZoneBehaviorParams::kZoneObject) {
            Zone.Mode = SetZoneBehaviorParams::kZoneObject;
            Zone.Radius = Params->Radius;
            Zone.TargetKey = Params->TargetId;
        }
        // Every kind, known or not, is submitted.
        Pathfind->submit_user_zone(Zone);
        return static_cast<OP_RTYPE>(4);
    }

    if (Op->OpType == OpType_SetFlagParams) {
        SetFlagParams* Params = static_cast<SetFlagParams*>(Op);
        if (Params->FlagId == 0) {
            // Byte PathfindManager+0x245 (common_pathfind.h bObstacleAvoidanceEnabled).
            Behavior->Pathfind->bObstacleAvoidanceEnabled = Params->bValue;
        } else if (Params->FlagId == 1) {
            // Byte SystemManager+0x11c0 == GunGroups (+0x12c) + 0x1094, the "fire control
            // active" byte common_aifirecontrol.cpp tests.
            Behavior->Sys->GunGroups.bEnabled = Params->bValue;
        }
        return static_cast<OP_RTYPE>(4);
    }

    return static_cast<OP_RTYPE>(4);
}

// OpType -> behavior id pairs of SubmitDirective's AI branch, in retail's test order
// (.text:06d5d48b: thirteen independent compares, each setting IDirectiveInfo word 0 = 1
// and word 2 = the id before set_current_directive).
struct FSubmitDirectiveBehavior {
    int OpType;
    unsigned int BehaviorId;
};
static const FSubmitDirectiveBehavior GSubmitDirectiveBehaviors[] = {
    { OpType_DirectiveGotoOp,              0x02 },
    { OpType_DirectiveFollowOp,            0x11 },
    { OpType_DirectiveTrailOp,             0x03 },
    { OpType_DirectiveDockOp,              0x07 },
    { OpType_DirectiveDelayOp,             0x14 },
    { OpType_DirectiveIdleOp,              0x06 },
    { OpType_DirectiveLaunchOp,            0x08 },
    { OpType_DirectiveInstantTradelaneOp,  0x09 },
    { OpType_DirectiveGuideOp,             0x0e },
    { OpType_DirectiveFaceOp,              0x0f },
    { OpType_DirectiveEvadeOp,             0x05 },
    { OpType_DirectiveDrasticEvadeOp,      0x12 },
    { OpType_DirectiveTractorBeamOp,       0x10 },
};

// pub::AI::SubmitDirective -- retail 0x7cbb0 (.text:06d5cbb0). Jump tables at .text:06d5d768
// (7 dwords) and .text:06d5d784 (19 bytes, indexed by OpType - 3).
// The object must be a CSimple with an ObjectDb (+0xac). When its owner player (+0xb4)
// passes the inlined PlayerDB::is_valid_ship_owner (a live slot whose ship +0x3e4 is this
// object), the directive goes to that player's client (player branch); otherwise to the AI.
SERVER_API OP_RTYPE __cdecl SubmitDirective(unsigned int Flid, BaseOp* Op) {
    if ((Flid & 0x3fffffff) == 0) return static_cast<OP_RTYPE>(4);
    if (!Op->validate()) return OpRTypeInvalid;

    GameObject* Obj = Server_LookupLiveObject(Flid);
    if (Obj == nullptr) return OpRTypeInvalid;

    CObject const* Inspected = Obj->cobject();
    if (Inspected == nullptr) return OpRTypeInvalid;
    if ((static_cast<unsigned int>(Inspected->ObjectClass) & CObject::ClassSimple) != CObject::ClassSimple) return OpRTypeInvalid;
    if (static_cast<CSimple const*>(Inspected)->ObjectDb == nullptr) return OpRTypeInvalid;

    // No null test on csimple() (retail would fault reading +0xb4 of null).
    unsigned int OwnerPlayer = Obj->csimple()->OwnerPlayer;

    if (::Players.is_valid_ship_owner(OwnerPlayer, Flid)) {
        // Player branch. Each of the six supported kinds default-constructs the struct
        // (+0x18 = -1, +0x40 = 3, the rest 0), fills its fields, stores the kind at +0x00
        // and sends IClient slot 100 (+0x190) with (&OwnerPlayer, &Info); every send returns
        // 1. Any other op returns 5 with no send. Pad_0x09 / Pad_0x91 are stack residue in
        // retail; zeroed here (rpclocal's marshal zeroes them again).
        FPayloadServerSetDirective Info = {};
        Info.DockPortIndex = -1;
        Info.GotoMode = kGotoKindNone;

        if (Op->OpType == OpType_DirectiveCancelOp) {
            Info.DirectiveKind = kDirectiveKindCancel;
        } else if (Op->OpType == OpType_DirectiveDelayOp) {
            DirectiveDelayOp* Delay = static_cast<DirectiveDelayOp*>(Op);
            Info.DelaySeconds = Delay->DelaySeconds;
            Info.DirectiveKind = kDirectiveKindDelay;
        } else if (Op->OpType == OpType_DirectiveDockOp) {
            DirectiveDockOp* Dock = static_cast<DirectiveDockOp*>(Op);
            Info.DockObjectId = Dock->DockObjectId;
            Info.DockSecondaryObjectId = Dock->NextRingId;
            Info.bDockApproachCleared = Dock->bHasDockPortIndex;
            Info.DockPortIndex = Dock->DockPortIndex;
            Info.ProxTargetId = static_cast<unsigned int>(Dock->TetherObjectId);
            Info.ProxNearDist = Dock->TetherNearRange;
            Info.ProxFarDist = Dock->TetherFarRange;
            Info.DirectiveKind = kDirectiveKindDock;
        } else if (Op->OpType == OpType_DirectiveFollowOp) {
            DirectiveFollowOp* Follow = static_cast<DirectiveFollowOp*>(Op);
            Info.FollowTargetId = Follow->TargetId;
            Info.FollowDistance = Follow->FollowDistance;
            Info.FollowOffset.x = Follow->FollowOffsetX;
            Info.FollowOffset.y = Follow->FollowOffsetY;
            Info.FollowOffset.z = Follow->FollowOffsetZ;
            Info.FollowEngageRange = Follow->EngageRange;
            Info.DirectiveKind = kDirectiveKindFollow;
        } else if (Op->OpType == OpType_DirectiveIdleOp) {
            Info.DirectiveKind = kDirectiveKindIdle;
        } else if (Op->OpType == OpType_DirectiveGotoOp) {
            // The only kind that fills +0x84..+0x90 (the others zero it before the send).
            DirectiveGotoOp* Goto = static_cast<DirectiveGotoOp*>(Op);
            Info.GotoMode = Goto->GotoKind;
            Info.GotoDestination = Goto->Destination;
            Info.GotoTargetId = Goto->TargetId;
            Info.SplineP1.XBits = Goto->SplineP1X;
            Info.SplineP1.YBits = Goto->SplineP1Y;
            Info.SplineP1.ZBits = Goto->SplineP1Z;
            Info.SplineP2.XBits = Goto->SplineP2X;
            Info.SplineP2.YBits = Goto->SplineP2Y;
            Info.SplineP2.ZBits = Goto->SplineP2Z;
            Info.SplineP0.XBits = Goto->SplineP0X;
            Info.SplineP0.YBits = Goto->SplineP0Y;
            Info.SplineP0.ZBits = Goto->SplineP0Z;
            Info.SplineP3.XBits = Goto->SplineP3X;
            Info.SplineP3.YBits = Goto->SplineP3Y;
            Info.SplineP3.ZBits = Goto->SplineP3Z;
            Info.GotoRange = Goto->ArrivalRange;
            Info.GotoSpeed = Goto->MaxSpeed;
            Info.bGotoFlyThrough = Goto->bFlyThrough;
            Info.Field_0x8d = Goto->Field_59;
            Info.bGotoCruise = Goto->bGotoCruise;
            Info.bGotoNoCruise = Goto->bGotoNoCruise;
            Info.ProxTargetId = Goto->TetherObjectId;
            Info.ProxNearDist = Goto->TetherNearRange;
            Info.ProxFarDist = Goto->TetherFarRange;
            Info.bGotoDisableAvoidance = Goto->bDisableAvoidance;
            Info.DirectiveKind = kDirectiveKindGoto;
        } else {
            // Trail, Strafe, Face, Ram, TractorBeam, Evade, DrasticEvade, Launch,
            // InstantTradelane, Formation, Guide, WaitForShip, WaitForPlayerManeuver and the
            // Set*Params ops.
            return OpRTypeInvalid;
        }

        g_pClientInterface->SendServerSetDirective(OwnerPlayer, Info);
        return OpRTypeAccepted;
    }

    // AI branch. GetBehaviorManager is not null-tested (retail would fault).
    IBehaviorManager* Behavior = GetBehaviorManager(Obj);

    if (Op->OpType == OpType_DirectiveWaitForPlayerManeuverOp) {
        // Kind 2 with the named behaviour; an unknown name returns 5.
        DirectiveWaitForPlayerManeuverOp* Wait = static_cast<DirectiveWaitForPlayerManeuverOp*>(Op);
        int const BehaviorId = BehaviorTypes::get_behavior_id(Wait->BehaviorName);
        if (BehaviorId == -1) return OpRTypeInvalid;
        Behavior->set_current_directive(
            Server_MakeDirectiveInfo(2u, Op->Priority, static_cast<unsigned int>(BehaviorId)), Op);
        return OpRTypeAccepted;
    }

    if (Op->OpType == OpType_DirectiveCancelOp) {
        // The callee's result is ignored.
        Behavior->set_current_directive(Server_MakeDirectiveInfo(0u, Op->Priority, 0xffffffffu), Op);
        return OpRTypeAccepted;
    }

    // A current directive whose word 0 is non-zero blocks every other op.
    int const CurrentKind = Behavior->get_current_directive()->Kind;
    if (CurrentKind != 0) return OpRTypeDirectiveBusy;

    unsigned int Result = OpRTypeInvalid;
    size_t const PairCount = sizeof(GSubmitDirectiveBehaviors) / sizeof(GSubmitDirectiveBehaviors[0]);
    for (size_t Index = 0; Index < PairCount; ++Index) {
        if (Op->OpType != GSubmitDirectiveBehaviors[Index].OpType) continue;
        if (Behavior->set_current_directive(
                Server_MakeDirectiveInfo(1u, Op->Priority, GSubmitDirectiveBehaviors[Index].BehaviorId), Op)) {
            Result = OpRTypeAccepted;
        }
    }
    return static_cast<OP_RTYPE>(Result);
}

// pub::AI::set_directive_priority -- retail 0x7db70. No Flid mask test.
SERVER_API OP_RTYPE __cdecl set_directive_priority(unsigned int Flid, DirectivePriority Priority) {
    GameObject* Obj = Server_LookupLiveObject(Flid);
    if (Obj == nullptr) return OpRTypeInvalid;
    IBehaviorManager* Behavior = GetBehaviorManager(Obj);
    if (Behavior == nullptr) return OpRTypeInvalid;
    return Behavior->set_directive_priority(Priority);
}

// pub::AI::get_behavior_id -- retail 0x7dbb0. IBehaviorManager+0xc0.
SERVER_API int __cdecl get_behavior_id(unsigned int Flid) {
    GameObject* Obj = Server_LookupLiveObject(Flid);
    if (Obj == nullptr) return -1;
    IBehaviorManager* Behavior = GetBehaviorManager(Obj);
    if (Behavior == nullptr) return -1;
    return Behavior->CurrentBehaviorIndex;
}

// pub::AI::get_state_graph_id -- retail 0x7dbe0. State graph at IBehaviorManager+0x04.
SERVER_API int __cdecl get_state_graph_id(unsigned int Flid) {
    GameObject* Obj = Server_LookupLiveObject(Flid);
    if (Obj == nullptr) return -1;
    IBehaviorManager* Behavior = GetBehaviorManager(Obj);
    if (Behavior == nullptr) return -1;
    IStateGraph const* Graph = Behavior->StateGraph;
    if (Graph == nullptr) return -1;
    return Graph->Id;
}

// pub::AI::get_personality -- retail 0x7dc20, ?get_personality@AI@pub@@YA_NIAAVPersonality@12@@Z.
// No Flid mask test.
SERVER_API bool __cdecl get_personality(unsigned int Flid, Personality& OutPersonality) {
    GameObject* Obj = Server_LookupLiveObject(Flid);
    if (Obj == nullptr) return false;
    IBehaviorManager* Behavior = GetBehaviorManager(Obj);
    if (Behavior == nullptr) return false;
    Behavior->get_personality(OutPersonality);
    return true;
}

// pub::AI::enable_maneuver -- retail 0x7dc60. The callee's bool is dropped: true whenever
// the behavior exists.
SERVER_API bool __cdecl enable_maneuver(unsigned int Flid, int ManeuverId, bool bEnable) {
    GameObject* Obj = Server_LookupLiveObject(Flid);
    if (Obj == nullptr) return false;
    IBehaviorManager* Behavior = GetBehaviorManager(Obj);
    if (Behavior == nullptr) return false;
    Behavior->enable_maneuver(ManeuverId, bEnable);
    return true;
}

// pub::AI::enable_all_maneuvers -- retail 0x7dca0. A tail call, so the callee's result is
// returned.
SERVER_API bool __cdecl enable_all_maneuvers(unsigned int Flid) {
    GameObject* Obj = Server_LookupLiveObject(Flid);
    if (Obj == nullptr) return false;
    IBehaviorManager* Behavior = GetBehaviorManager(Obj);
    if (Behavior == nullptr) return false;
    return Behavior->enable_all_maneuvers();
}

// pub::AI::lock_maneuvers -- retail 0x7dcd0. As enable_maneuver: the callee's bool is
// dropped.
SERVER_API bool __cdecl lock_maneuvers(unsigned int Flid, bool bLock) {
    GameObject* Obj = Server_LookupLiveObject(Flid);
    if (Obj == nullptr) return false;
    IBehaviorManager* Behavior = GetBehaviorManager(Obj);
    if (Behavior == nullptr) return false;
    Behavior->lock_maneuvers(bLock);
    return true;
}

// pub::AI::get_scan_response -- retail 0x7dd10. The object looked up is the second
// argument. A player-owned target gets IClient::SendServerScanNotify (+0x1b4) and 3;
// otherwise the AI answers. No null test on csimple().
SERVER_API ScanResponse __cdecl get_scan_response(unsigned int ScannerFlid, unsigned int TargetFlid, unsigned int GoodId) {
    GameObject* Obj = Server_LookupLiveObject(TargetFlid);
    if (Obj == nullptr) return ScanRespNone;
    unsigned int const OwnerPlayer = Obj->csimple()->OwnerPlayer;
    if (::Players.is_valid_ship_owner(OwnerPlayer, TargetFlid)) {
        g_pClientInterface->SendServerScanNotify(OwnerPlayer, ScannerFlid, GoodId);
        return ScanRespNeutral;
    }
    IBehaviorManager* Behavior = GetBehaviorManager(Obj);
    if (Behavior == nullptr) return ScanRespNone;
    return Behavior->get_scan_response(ScannerFlid);
}

// pub::AI::submit_forced_target -- retail 0x7ddc0. No message and no Flid mask. The
// TargetManager is SystemManager+0x142C (SystemManager::Targeting, common_systemmanager.h);
// submit_forced_target (Common 0x062eec10) appends to an 8-entry id array.
SERVER_API int __cdecl submit_forced_target(unsigned int ship_id, unsigned int target_id) {
    GameObject* Obj = Server_LookupLiveObject(ship_id);
    if (Obj == nullptr) return 0;
    IBehaviorManager* Behavior = GetBehaviorManager(Obj);
    if (Behavior == nullptr) return 0;
    if (Behavior->Sys == nullptr) return 0;
    return Behavior->Sys->Targeting.submit_forced_target(target_id);
}

// pub::AI::remove_forced_target -- retail 0x7de00. As submit_forced_target, over
// TargetManager::remove_forced_target (Common 0x062eec50).
SERVER_API int __cdecl remove_forced_target(unsigned int ship_id, unsigned int target_id) {
    GameObject* Obj = Server_LookupLiveObject(ship_id);
    if (Obj == nullptr) return 0;
    IBehaviorManager* Behavior = GetBehaviorManager(Obj);
    if (Behavior == nullptr) return 0;
    if (Behavior->Sys == nullptr) return 0;
    return Behavior->Sys->Targeting.remove_forced_target(target_id);
}

// pub::AI::set_player_enemy_clamp -- retail 0x7de40. As submit_forced_target, over
// TargetManager::set_player_enemy_clamp (Common 0x062ee5e0, stores DAT_063ec754/758). No
// message.
SERVER_API bool __cdecl set_player_enemy_clamp(unsigned int player_id, int min_rep, int max_rep) {
    GameObject* Obj = Server_LookupLiveObject(player_id);
    if (Obj == nullptr) return false;
    IBehaviorManager* Behavior = GetBehaviorManager(Obj);
    if (Behavior == nullptr) return false;
    if (Behavior->Sys == nullptr) return false;
    Behavior->Sys->Targeting.set_player_enemy_clamp(min_rep, max_rep);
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
static void Formation_SendIdsToOwner(IObjRW const* Obj, std::vector<unsigned int> const& Ids) {
    CObject const* const Cobj = Obj->cobject();                    // +0x150
    if (Cobj == nullptr)
        return;
    if ((static_cast<unsigned int>(Cobj->ObjectClass) & CObject::ClassShip) != CObject::ClassShip)
        return;
    CShip const* const ShipCobj = static_cast<CShip const*>(Cobj);
    if (ShipCobj->bIsPlayer == 0)                                  // +0x2bd
        return;
    ::g_pClientInterface->SendServerMiscObjUpdateFormation(ShipCobj->OwnerPlayer, Ids);   // +0xb4
}

SERVER_API FORMATION_RTYPE __cdecl update_formation_state(unsigned int ShipFlid, unsigned int LeaderFlid, const Vector& Offset) {
    GameObject* Ship = Server_LookupLiveObject(ShipFlid);
    if (Ship == nullptr) return FORMATION_RTYPE_NOT_FOUND;

    IObjRW* OldLeader = nullptr;
    Ship->get_formation_leader(OldLeader);                           // IObjInspect +0xb0
    IObjRW* const NewLeader = Server_LookupLiveObject(LeaderFlid);
    if (!SinglePlayer() && NewLeader == OldLeader)
        return FORMATION_RTYPE_OK;

    if (!SinglePlayer() && OldLeader != nullptr) {
        std::vector<unsigned int> Ids;
        int const Count = OldLeader->get_formation_follower_count(); // IObjAffect +0x20
        IObjRW* Followers[0x10];
        OldLeader->get_formation_followers(Followers, 0x10);        // +0x14c
        if (Count != 0)
            Ids.push_back(OldLeader->get_id());
        for (int I = 0; I < Count; ++I) {
            if (Followers[I]->get_id() != Ship->get_id())
                Ids.push_back(Followers[I]->get_id());
        }
        for (int I = 0; I < Count; ++I)
            Formation_SendIdsToOwner(Followers[I], Ids);
        Formation_SendIdsToOwner(OldLeader, Ids);
    }

    if (OldLeader != nullptr && OldLeader->get_id() != Ship->get_id())
        (void)OldLeader->remove_formation_follower(Ship);           // IObjAffect +0x1c
    (void)Ship->set_formation_leader(NewLeader);                    // +0x10
    (void)Ship->set_formation_offset(Offset);                       // +0x14
    if (NewLeader != nullptr && NewLeader != Ship)
        (void)NewLeader->add_formation_follower(Ship);              // +0x18

    if (!SinglePlayer() && NewLeader != nullptr) {
        std::vector<unsigned int> Ids;
        int const Count = NewLeader->get_formation_follower_count();
        IObjRW* Followers[0x10];
        NewLeader->get_formation_followers(Followers, 0x10);
        Ids.push_back(NewLeader->get_id());
        for (int I = 0; I < Count; ++I)
            Ids.push_back(Followers[I]->get_id());
        for (int I = 0; I < Count; ++I)
            Formation_SendIdsToOwner(Followers[I], Ids);
        Formation_SendIdsToOwner(NewLeader, Ids);
    }
    return FORMATION_RTYPE_OK;
}

// pub::AI::refresh_state_graph -- retail 0x7db40, a tail call into
// IBehaviorManager::refresh_state_graph.
SERVER_API void __cdecl refresh_state_graph(unsigned int Flid) {
    GameObject* Obj = Server_LookupLiveObject(Flid);
    if (Obj == nullptr) return;
    IBehaviorManager* Behavior = GetBehaviorManager(Obj);
    if (Behavior == nullptr) return;
    Behavior->refresh_state_graph();
}

} // namespace AI

} // namespace pub
