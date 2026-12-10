// The in-space half of IServerImpl: weapons fire, equipment, cruise and thruster activation,
// targeting, tradelanes, docking, jettison and mining, player-to-player trade, hail and comm,
// and the single-player collision and object-update reports (SP*).
//
// The class is declared in IServerImpl.h; startup, login and base requests are in
// IServerImpl.cpp.
//
// Retail: Server.dll, Server\space\IServerS.cpp, class IServerImpl.

#include "Server/Pub.h"
#include "Common/Hierarchy.h"
#include "Server/PlayerDB.h"
#include "Server/IServerImpl.h"
#include "SrvGameObject.h"
#include "Common/PlayerTradeOffer.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/GoodList.h"
#include "Common/Universe.h"
#include "Server/PlayerData.h"
#include "Server/Controller.h"
#include "Server/StarSystem.h"
#include "../GF/BaseDB.h"
#include "RPC/IClient.h"
#include "RPC/IClientArgs.h"
#include "Common/PhySys.h"
#include "Server/CreateInfo.h"
#include "X86Math/X86Math.h"
#include "../ServerInternal.h"
#include "Common/Solar.h"
#include "Common/RichText.h"
#include "Port/BitCast.h"
#include <windows.h>
#include <vector>
#include <map>
#include <list>
#include <cstring>
#include <cstddef>

// Types and helpers local to this file.
namespace {

// The source file name this file's FDUMP lines carry.
char const* const ISERVER_S_SOURCE = "E:\\FL\\Scratch\\Source\\Server\\space\\IServerS.cpp";

// One entry of the block RequestGroupPositions sends (SendCommonRequestGroupPositions), after
// a dword count of the entries. The client reads it as NavMapGroupMember.
struct GroupPositionEntry {
    Vector Position;         // +0x00 zero when the ship lookup fails; unwritten when in a base
    unsigned int BaseID;     // +0x0c zero when the member has a ship
    unsigned int SystemID;   // +0x10
    unsigned int RepVibe;    // +0x14 PlayerData::RepVibe
};
static_assert(sizeof(GroupPositionEntry) == 0x18, "GroupPositionEntry is 0x18 bytes");

} // namespace

// The player's ship has finished the jump-out animation at a gate/hole; move it into the
// destination system at the arrival object.
// Retail: 0x06cef600
void IServerImpl::SystemSwitchOutComplete(unsigned int shipID, unsigned int sessionID) {
    PlayerSlot* p = PlayerDB_GetPlayer(sessionID);
    if (!p) return;
    // Not in a base, in a ship.
    if ((p->CurrentBase & FLIDMaker::ID_VALUE_MASK) != 0) return;
    if ((p->ShipObjectID & FLIDMaker::ID_VALUE_MASK) == 0) return;
    // The original reads the found object's DockedObjID as a ship's after an owner test
    // that the session's mines, missiles and countermeasures pass as well; here only the
    // session's own ship is taken.
    if (shipID != p->ShipObjectID) return;

    // A miss or a null system (in transit) ends it. obj is not null-tested.
    CSrvGameObject* obj = nullptr;
    CStarSystem* sys = nullptr;
    if (!Server_FindObject(shipID, obj, sys)) return;
    if (sys == nullptr) return;

    // The object's CSimple must be owned by this session. The owner is read off the
    // CSimple narrowing without a null test.
    CObject* const shipRaw = obj->GetCObject();
    CSimple* const shipSimple = ObjectCast<CSimple>(shipRaw, CObject::CLASS_SIMPLE);
    if (shipSimple->GetOwnerPlayer() != sessionID) return;

    // The gate is the ship's DockedObjID (read with no class test; CompleteDock stores the
    // jump object's id right after its controller message), found among the jump gates,
    // airlock gates and jump holes; its CObject must be a CSolar.
    CSrvShip* const dockedShip = static_cast<CSrvShip*>(obj);
    CSrvGameObject* const gate = sys->FindObject(dockedShip->DockedObjID, OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE);
    if (gate == nullptr) return;
    CObject* const gateRaw = gate->GetCObject();
    if (gateRaw == nullptr) return;
    if (!IsObjectClass(gateRaw, CObject::CLASS_SOLAR)) return;
    CSolar* const gateSolar = static_cast<CSolar*>(gateRaw);

    // GetTypeBits is called and its result dropped, as in the original.
    (void)gate->GetTypeBits();

    unsigned int const destSystemID = gateSolar->GetDestSystem();
    IDString destGate = gateSolar->GetDestGate();

    // A gate that leads to a system that does not exist leaves the ship mid-jump with nowhere
    // to arrive. Single player cannot go on; in multiplayer the player is disconnected (the
    // character keeps its last save) and the server goes on.
    CStarSystem* const destSys = SysDB_LookupSystem(destSystemID);
    if (destSys == nullptr) {
        char const* const gateName = gateSolar->GetNickname().GetString();
        if (SinglePlayer()) {
            DACOM_FatalError(ISERVER_S_SOURCE, __LINE__,
                             "Gate %s leads to system 0x%08x, which does not exist; the game "
                             "cannot go on",
                             gateName, destSystemID);
        }
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Gate %s leads to system 0x%08x, which does not exist; player %u "
              "is disconnected\n",
              ISERVER_S_SOURCE, __LINE__, gateName, destSystemID, sessionID);
        g_ClientInterface->DisconnectClient(sessionID);
        return;
    }

    pub::Controller::ShipLeftSystemMessage msg25;
    msg25.ShipID = shipID;
    msg25.GateID = dockedShip->DockedObjID;
    msg25.SystemID = sys->GetSystemInfo()->NicknameID;
    Server_ControllerDispatch(0, pub::Controller::Message::SHIP_LEFT_SYSTEM, &msg25);

    // The transit CreateParms, the defaults; RemoveShip fills it from the body.
    PhySys::CreateParms parms;
    sys->RemoveShip(obj, &parms);
    sys->PlayerSwitchedOut(sessionID, destSystemID);
    destSys->AddPlayer(sessionID);

    // The arrival object picks the spot; without one, an FDUMP, the origin and the
    // identity orientation, and the SYSTEM_ENTER message names no arrival object.
    Vector pos;
    Matrix orient;
    CSrvGameObject* const arrival = destSys->FindSolar(&destGate.ID);
    if (arrival != nullptr) {
        static_cast<CSrvSolar*>(arrival)->ChooseSystemArrivalLocation(obj, pos, orient);
    } else {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Gate %s names arrival object %s in system 0x%08x, which "
              "does not exist; the ship arrives at the system's origin\n",
              ISERVER_S_SOURCE, __LINE__, gateSolar->GetNickname().GetString(),
              destGate.GetString(), destSystemID);
        pos = {0.0f, 0.0f, 0.0f};
        orient = Matrix(1.0f, 0.0f, 0.0f,
                        0.0f, 1.0f, 0.0f,
                        0.0f, 0.0f, 1.0f);
    }

    // ArriveShip is handed the possibly-null arrival object.
    destSys->AddShip(obj, &parms, pos, orient);
    destSys->ArriveShip(obj, arrival, pos, orient);

    p->SystemID = destSystemID;

    pub::Controller::SystemEnterMessage msg3b;
    msg3b.SystemID = destSys->GetSystemInfo()->NicknameID;
    msg3b.PlayerID = sessionID;
    msg3b.OtherSystemID = sys->GetSystemInfo()->NicknameID;
    msg3b.ArrivalObjID = (arrival != nullptr) ? arrival->GetID() : 0;
    msg3b.Position = pos;
    Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_ENTER, &msg3b);

    p->AutoSave();
}

// Reserves the ship id in CreatedShipID (which PlayerLaunch checks) and answers with
// SendServerRequestCreateShipResp, no null test. Without a FLIDMaker the original stores
// `sid & 0xffffff00` as both flid and flag; for every session id below 0x100 that is the
// 0 / false passed here.
// Retail: 0x06cef9e0
void IServerImpl::RequestCreateShip(unsigned int sessionID) {
    if (!g_Players.IsValid(sessionID)) return;
    PlayerSlot* p = &g_Players[sessionID];
    if ((p->CreatedShipID & FLIDMaker::ID_VALUE_MASK) != 0) {
        g_ClientInterface->SendServerRequestCreateShipResp(sessionID, true, p->CreatedShipID);
        return;
    }
    unsigned int flid = 0;
    unsigned int flag = 0;
    FLIDMaker* maker = FLIDMaker::GetInstance();
    if (maker != nullptr) {
        flid = maker->AllocateObjectID();
        flag = (flid != 0) ? 1u : 0u;
    }
    p->CreatedShipID = flid;
    g_ClientInterface->SendServerRequestCreateShipResp(sessionID, flag != 0, flid);
}

// Retail: 0x06cefaa0
void IServerImpl::LaunchComplete(unsigned int baseObjID, unsigned int objectID) {
    // rpclocal serializes both arguments, so neither is an implicit session id; baseObjID
    // goes to IObjAffect::LaunchComplete (CSrvShip::LaunchComplete sends it as the first
    // field of its controller message). No controller message of its own.
    CSrvGameObject* obj = nullptr;
    CStarSystem* sys = nullptr;
    if (!Server_FindObject(objectID, obj, sys))
        return;
    if (obj == nullptr)
        return;
    static_cast<IObjAffect*>(obj)->LaunchComplete(baseObjID);
}

// Retail: 0x06cefae0
void IServerImpl::JumpInComplete(unsigned int systemID, unsigned int objectID) {
    // As LaunchComplete, with IObjAffect::JumpInComplete (CSrvShip::JumpInComplete sends
    // systemID in its controller message).
    CSrvGameObject* obj = nullptr;
    CStarSystem* sys = nullptr;
    if (!Server_FindObject(objectID, obj, sys))
        return;
    if (obj == nullptr)
        return;
    static_cast<IObjAffect*>(obj)->JumpInComplete(systemID);
}

// Retail: 0x06cefb20
void IServerImpl::PlayerLaunch(unsigned int shipID, unsigned int sessionID) {
    PlayerSlot* p = PlayerDB_GetPlayer(sessionID);
    if (!p) return;
    // Not in a ship, and shipID must be the ship RequestCreateShip reserved.
    if ((p->ShipObjectID & FLIDMaker::ID_VALUE_MASK) != 0) return; // Already in ship
    if ((p->CreatedShipID & FLIDMaker::ID_VALUE_MASK) == 0) return; // No ship reserved
    if (shipID != p->CreatedShipID) return; // Ship ID mismatch

    CStarSystem* const sys = SysDB_LookupSystem(p->SystemID);
    if (sys == nullptr) return;
    // The original loads the hull below without a test; here a ship archetype that does not
    // resolve (ReqShipArch accepts 0) refuses the launch, before the player joins the
    // system.
    if (Archetype::GetShip(p->GetShipArchetype()) == nullptr) return;

    // The original calls an empty function on the slot here.

    sys->AddPlayer(sessionID);

    // PLAYER_LAUNCH with ExitedBaseID (the base the session just left).
    pub::Controller::PlayerLaunchMessage msg6 = { sessionID, p->ExitedBaseID };
    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_LAUNCH, &msg6);

    CShipCreateRequest req;
    req.EquipStateData = nullptr;
    req.MarkPlayerID = 0;

    req.ArchetypeNickname = p->GetShipArchetype();
    req.GroupID = g_Players.GetGroupID(sessionID);

    Archetype::CShipArchetype* const shipArch = Archetype::GetShip(req.ArchetypeNickname);
    shipArch->Load();

    // The result is not tested. The original leaves hpPos unset when the call fails; here
    // it starts at zero.
    Vector hpPos;
    hpPos = {0.0f, 0.0f, 0.0f};
    HardpointPositionLocal(shipArch->EngineIndex, "HpMount", &hpPos, nullptr);

    unsigned int launchObjID = 0;
    int launchKind = -1;
    Server_GetLaunchPosition(sessionID, &launchObjID, &launchKind, &req.Position,
                             &req.Orientation);

    Matrix launchOrient;
    Server_MathEngine()->QuaternionToMatrix(launchOrient, req.Orientation);
    Vector hpOffset;
    Server_MathEngine()->TransformMatrix(hpOffset, launchOrient, hpPos);

    // The ship's origin sits HpMount behind the launch point (float per component).
    req.Position.x = req.Position.x - hpOffset.x;
    req.Position.y = req.Position.y - hpOffset.y;
    req.Position.z = req.Position.z - hpOffset.z;

    ServerLaunchInfo launch;
    launch.ShipID = shipID;
    launch.LaunchObjID = launchObjID;
    launch.LaunchPosIndex = (unsigned int)launchKind;
    launch.Orientation = req.Orientation;
    launch.Position = req.Position;
    g_ClientInterface->SendServerLaunch(sessionID, launch);

    if (!SinglePlayer()) {
        g_ClientInterface->SendServerMiscObjUpdateObjectGroup(sessionID, shipID, req.GroupID);
        unsigned int affiliation = NO_AFFILIATION;
        int affiliationVibe = p->RepVibe;
        ::Reputation::Vibe::GetAffiliation(affiliationVibe, affiliation, false);
        g_ClientInterface->SendServerMiscObjUpdateAffiliation(sessionID, shipID, affiliation);
    }

    // The zero velocities are stored again although the request already holds them.
    req.Velocity = {0.0f, 0.0f, 0.0f};
    req.ObjID = shipID;
    req.OwnerPlayer = sessionID;
    req.AngularVelocity = {0.0f, 0.0f, 0.0f};

    // The com_ costume; the accessory loop count is signed, no clamp.
    req.VibeGroupID = p->RepVibe;
    req.CostumeHead = p->ComCostume.PartIDs[0];
    req.CostumeBody = p->ComCostume.PartIDs[1];
    req.CostumeLeftHand = p->ComCostume.PartIDs[2];
    req.CostumeRightHand = p->ComCostume.PartIDs[3];
    req.CostumeAccessoryCount = (int)p->ComCostume.AccessoryCount;
    for (int index = 0; index < req.CostumeAccessoryCount; ++index)
        req.CostumeAccessory[index] = p->ComCostume.AccessoryIDs[index];

    req.VoiceID = CreateID(p->Voice);
    req.HitPts = (int)((double)p->GetRelativeHealth() *
                                  (double)shipArch->HitPts);

    req.Equipment = EquipDescVector(p->GetEquipment());
    req.CollisionGroups = p->GetCollisionGroups();

    // The original leaves rank unset before the call; here it starts at 0.
    unsigned int rank = 0;
    ::Reputation::Vibe::GetRank(req.VibeGroupID, rank);
    req.Throttle = 0.2f;
    req.ReputationRank = rank;
    req.MarkPlayerID = 0;

    ::CSrvShip* const newShip = sys->CreateShip(req);
    shipArch->Release();

    // Launched from an object: launch invincibility on the new wrapper (not null-tested).
    if (launchObjID != 0)
        newShip->ApplyLaunchInvincibility();

    // Single player: the orientation matrix again and BeamObject on the wrapper's raw
    // object under the CLASS_OBJECT test -- called whatever that test yields, as in the
    // original.
    if (SinglePlayer()) {
        Server_MathEngine()->QuaternionToMatrix(launchOrient, req.Orientation);
        CObject* raw = nullptr;
        if (newShip != nullptr) {
            CObject* const obj = newShip->GetCObject();
            if (obj != nullptr && IsObjectClass(obj, CObject::CLASS_OBJECT))
                raw = obj;
        }
        raw->BeamObject(req.Position, launchOrient, false);
    }

    p->ShipObjectID = req.ObjID;

    pub::Controller::SpaceEnterMessage msg36;
    msg36.SystemID = sys->GetSystemInfo()->NicknameID;
    msg36.PlayerID = sessionID;
    msg36.LaunchObjID = launchObjID;
    msg36.LaunchIndex = launchKind;
    Server_ControllerDispatch(0, pub::Controller::Message::SPACE_ENTER, &msg36);
}

// An invalid session skips ONLY the bound check; the update still goes to
// CStarSystem::SPObjUpdate.
// Retail: 0x06cf0620
void IServerImpl::SPObjUpdate(const SPObjUpdateInfo& info, unsigned int sessionID) {
    if (SinglePlayer()) return;
    CSrvGameObject* obj = nullptr;
    CStarSystem* system = nullptr;
    if (!Server_FindObject(info.ObjectID, obj, system)) return;
    if (system == nullptr) return;
    if (g_Players.IsValid(sessionID)) {
        // The bound check reads only the position (PlayerData.h).
        if (!g_Players[sessionID].CheckPositionBound(&info.Position))
            return;
    }
    system->SPObjUpdate(info, sessionID);
}

// Retail: 0x06cf06c0
void IServerImpl::SPMunitionCollision(const SPMunitionCollisionInfo& info, unsigned int sessionID) {
    PlayerSlot* p = PlayerDB_GetPlayer(sessionID);
    if (!p) return;
    if ((p->ShipObjectID & FLIDMaker::ID_VALUE_MASK) == 0) return;
    double const health = (double)p->GetRelativeHealth();
    // x87 compare against 0.0001: an unordered health continues.
    if (health < 0.0001 || health == 0.0001) return;
    CSrvGameObject* obj = nullptr;
    CStarSystem* sys = nullptr;
    if (!Server_FindObject(info.ObjectID, obj, sys))
        return;
    if (sys == nullptr)
        return;
    sys->MunitionCollision(info);
}

// No session test (sessionID is not read). Looks up the target and hands the collision on
// as the CollisionDamageInfo record CSrvGameObject::OnCollision builds on the server side.
// Retail: 0x06cf0750
void IServerImpl::SPObjCollision(const SPObjCollisionInfo& info, unsigned int sessionID) {
    (void)sessionID;
    CSrvGameObject* obj = nullptr;
    CStarSystem* sys = nullptr;
    if (!Server_FindObject(info.TargetID, obj, sys))
        return;
    if (sys == nullptr)
        return;
    CollisionDamageInfo record;
    record.SourceID = info.SourceID;
    record.SourceSubObjID = info.SourceSubObjID;
    record.TargetID = info.TargetID;
    record.TargetSubObjID = info.TargetSubObjID;
    record.Damage = BitCast<float>(info.DamageBits);
    sys->CollisionDamage(record, obj);
}

// No session test (sessionID is not read).
// Retail: 0x06cf0790
void IServerImpl::SPBadLandsObjCollision(const SPBadLandsObjCollisionInfo& info, unsigned int sessionID) {
    (void)sessionID;
    CSrvGameObject* obj = nullptr;
    CStarSystem* sys = nullptr;
    if (!Server_FindObject(info.ObjectID, obj, sys))
        return;
    if (sys == nullptr)
        return;
    sys->BadlandsCollision(info);
}

// sessionID is never read; no controller message.
// Retail: 0x06cf07d0
void IServerImpl::MineAsteroid(unsigned int systemID, const Vector& position, unsigned int lootID,
                      unsigned int secondaryLoot, unsigned int quantity, unsigned int sessionID) {
    (void)sessionID;
    CStarSystem* const system = SysDB_LookupSystem(systemID);
    // The original calls SpawnMinedLoot on the lookup's result without a test; here a
    // system id that names no system of the universe is ignored.
    if (system == nullptr) return;
    system->SpawnMinedLoot(position, lootID, secondaryLoot, (int)quantity);
}

// Only the found flag is tested. All three arguments are serialized by rpclocal -- no
// session id.
// Retail: 0x06cf0800
void IServerImpl::Hail(unsigned int shipID, unsigned int targetID, unsigned int systemID) {
    if (Server_LookupGameObject(shipID) == nullptr)
        return;
    pub::Controller::HailMessage msgData = { shipID, targetID, systemID };
    Server_ControllerDispatch(0, pub::Controller::Message::HAIL, &msgData);
}

// The system comes from the listener's object, else the speaker's. When neither resolves,
// the original sends an unset system id; here it is 0.
// Retail: 0x06cf0850
void IServerImpl::CommComplete(unsigned int speakerID, unsigned int listenerID, unsigned int lastTextID,
                               CommResult result) {
    CSrvGameObject* obj = nullptr;
    CStarSystem* sys = nullptr;
    unsigned int systemRef = 0;
    if (Server_FindObject(listenerID, obj, sys) && sys != nullptr)
        systemRef = sys->GetSystemInfo()->NicknameID;
    else if (Server_FindObject(speakerID, obj, sys) && sys != nullptr)
        systemRef = sys->GetSystemInfo()->NicknameID;
    pub::Controller::CommCompleteMessage msgData = { listenerID, systemRef, speakerID, lastTextID,
                                                     (unsigned int)result };
    Server_ControllerDispatch(0, pub::Controller::Message::COMM_COMPLETE, &msgData);
}

// IObjAffect::RequestEvent with no CRequestCB. The original never reads sessionID; no
// controller message.
// Retail: 0x06cf08e0
void IServerImpl::RequestEvent(int eventType, unsigned int objectID, unsigned int targetID, unsigned int secondID, unsigned long flag, unsigned int sessionID) {
    if (!g_Players.IsValidShipOwner(sessionID, objectID)) return;
    CSrvGameObject* const obj = Server_LookupGameObject(objectID);
    if (obj == nullptr)
        return;
    static_cast<IObjAffect*>(obj)->RequestEvent(eventType, &targetID, &secondID,
                                                 (int)flag, nullptr);
}

// IObjAffect::RequestCancel. The original never reads sessionID; no controller message.
// Retail: 0x06cf0930
void IServerImpl::RequestCancel(int eventType, unsigned int objectID, unsigned int targetID, unsigned long arg3, unsigned int sessionID) {
    if (!g_Players.IsValidShipOwner(sessionID, objectID)) return;
    CSrvGameObject* const obj = Server_LookupGameObject(objectID);
    if (obj == nullptr)
        return;
    static_cast<IObjAffect*>(obj)->RequestCancel(eventType, &targetID, (int)arg3);
}

// Retail: 0x06cf0980
void IServerImpl::ActivateEquip(unsigned int playerID, const ActivateEquipInfo& info) {
    if (!g_Players.IsValidShipOwner(playerID, info.ObjectID)) return;
    CSrvGameObject* const obj = Server_LookupGameObject(info.ObjectID);
    if (obj == nullptr)
        return;
    if (obj->IsDestroyed())
        return;
    static_cast<IObjAffect*>(obj)->ToggleItem(&info.EquipID, info.Activate,
                                           (int)playerID);
}

// Retail: 0x06cf09e0
void IServerImpl::ActivateCruise(unsigned int playerID, const ActivateCruiseInfo& info) {
    if (!g_Players.IsValidShipOwner(playerID, info.ObjectID)) return;
    CSrvGameObject* const obj = Server_LookupGameObject(info.ObjectID);
    if (obj == nullptr)
        return;
    if (obj->IsDestroyed())
        return;
    static_cast<IObjAffect*>(obj)->ToggleCruise(info.Activate, info.DisruptCruise != 0,
                                           (int)playerID);
}

// Retail: 0x06cf0a40
void IServerImpl::ActivateThrusters(unsigned int playerID, const ActivateThrustersInfo& info) {
    if (!g_Players.IsValidShipOwner(playerID, info.ObjectID)) return;
    CSrvGameObject* const obj = Server_LookupGameObject(info.ObjectID);
    if (obj == nullptr)
        return;
    if (obj->IsDestroyed())
        return;
    static_cast<IObjAffect*>(obj)->ToggleThrusters(info.Activate, (int)playerID);
}

// The ship id is read from the raw slot with no PlayerDB::IsValid; the SYSTEM out is
// tested, not the object. The controller message and SendCommonGoTradeLane are
// CStarSystem::NotifyGoTradelane's work.
// Retail: 0x06cf0a90
void IServerImpl::GoTradelane(unsigned int playerID, const GoTradelaneInfo& info) {
    if (info.ObjectID != g_Players[playerID].ShipObjectID) return;
    CSrvGameObject* obj = nullptr;
    CStarSystem* sys = nullptr;
    if (!Server_FindObject(info.ObjectID, obj, sys))
        return;
    if (sys == nullptr)
        return;
    sys->NotifyGoTradelane(info.ObjectID, info.TradelaneRing1, info.TradelaneRing2,
                             info.MidLane, 0.0f);
}

// As GoTradelane, ending in CStarSystem::NotifyStopTradelane.
// Retail: 0x06cf0af0
void IServerImpl::StopTradelane(unsigned int sessionID, unsigned int shipID, unsigned int tradelaneRing1, unsigned int tradelaneRing2) {
    if (shipID != g_Players[sessionID].ShipObjectID) return;
    CSrvGameObject* obj = nullptr;
    CStarSystem* sys = nullptr;
    if (!Server_FindObject(shipID, obj, sys))
        return;
    if (sys == nullptr)
        return;
    sys->NotifyStopTradelane(shipID, tradelaneRing1, tradelaneRing2);
}

// The loop count is signed; missing targets are skipped.
// Retail: 0x06cf0b50
void IServerImpl::TractorObjects(unsigned int playerID, const TractorObjectsInfo& info) {
    if (!g_Players.IsValidShipOwner(playerID, info.ObjectID)) return;
    CSrvGameObject* const obj = Server_LookupGameObject(info.ObjectID);
    if (obj == nullptr)
        return;
    if (obj->IsDestroyed())
        return;
    std::vector<IObjRW*> targets;
    int const count = (int)info.TargetIDs.size();
    for (int index = 0; index < count; ++index)
    {
        IObjRW* const target = Server_LookupGameObject(info.TargetIDs[index]);
        if (target == nullptr)
            continue;
        targets.push_back(target);
    }
    static_cast<IObjAffect*>(obj)->TractorAll(&info.TractorEquipID, targets,
                                           (int)playerID);
}

// A missing target is passed on as null.
// Retail: 0x06cf0c70
void IServerImpl::SetTarget(unsigned int playerID, const SetTargetInfo& info) {
    if (!g_Players.IsValidShipOwner(playerID, info.ObjectID)) return;
    CSrvGameObject* const obj = Server_LookupGameObject(info.ObjectID);
    if (obj == nullptr)
        return;
    if (obj->IsDestroyed())
        return;
    IObjAffect* const affect = static_cast<IObjAffect*>(obj);
    if (info.SubObjID == SUBOBJ_ID_NONE)
    {
        IObjRW* const target = Server_LookupGameObject(info.TargetObjectID);
        affect->SetTarget(target, info.TargetSubObjID, (int)playerID);
        return;
    }
    IObjRW* const target = Server_LookupGameObject(info.TargetObjectID);
    affect->SetGunTarget(&info.SubObjID, target, info.TargetSubObjID,
                    (int)playerID);
}

// Retail: 0x06cf0d50
void IServerImpl::JettisonCargo(unsigned int playerID, const JettisonCargoInfo& info) {
    if (!g_Players.IsValidShipOwner(playerID, info.ObjectID)) return;
    CSrvGameObject* const obj = Server_LookupGameObject(info.ObjectID);
    if (obj == nullptr)
        return;
    if (obj->IsDestroyed())
        return;
    g_Players[playerID].TerminateTrade();
    static_cast<IObjAffect*>(obj)->JettisonCargo(info.ItemID, (int)info.Count,
                                           (int)playerID);
}

// The object-command handlers. Each opens with Server_FindObject (SrvGameObject.h): found
// flag, the IObjRW and its owning CStarSystem. Handlers that only keep the object use
// Server_LookupGameObject (null == not found); the ones that test the SYSTEM out call
// Server_FindObject itself (for an in-transit object that out is 0, not m_OwnerSystem).
// IObjAffect is declared in IObjInspectImpl.h. None of these sends a pub::Controller
// message.
// The original acts on whatever object a client names; here a plain ship command is
// carried out only for the sender's own ship (PlayerDB::IsValidShipOwner) and ignored
// otherwise.

// Retail: 0x06cf0dc0
void IServerImpl::FireWeapon(unsigned int playerID, const FireWeaponInfo& info) {
    if (!g_Players.IsValidShipOwner(playerID, info.ObjectID)) return;
    CSrvGameObject* const obj = Server_LookupGameObject(info.ObjectID);
    if (obj == nullptr)
        return;
    if (obj->IsDestroyed())
        return;
    g_Players[playerID].TerminateTrade();
    static_cast<IObjAffect*>(obj)->FireWeapons(info.Hardpoints.data(),
                                           (unsigned)info.Hardpoints.size(),
                                           &info.TargetPos, (int)playerID);
}

// Helpers local to this file.
namespace
{
    // True when text has the shape of the weapon-group block a stock client sends
    // (WeaponGroups::SendToServer): zero or more lines
    // "wg = <int>, <hardpoint>\n", each at most 0x1ee characters before its '\n' (the client's own
    // 0x1f0-byte line buffer), then one empty line. A hardpoint name may hold any byte but the
    // control characters below 0x20 and 0x7f. Such a text puts only `wg` keys into the character
    // file.
    bool Server_IsWeaponGroupText(const char* text)
    {
        const char* line = text;
        for (;;) {
            if (line[0] == '\n')
                return line[1] == '\0';
            if (strncmp(line, "wg = ", 5) != 0)
                return false;
            const char* cursor = line + 5;
            if (*cursor == '-')
                ++cursor;
            const char* const digits = cursor;
            while (*cursor >= '0' && *cursor <= '9')
                ++cursor;
            if (cursor == digits || cursor - digits > 10)
                return false;
            if (cursor[0] != ',' || cursor[1] != ' ')
                return false;
            cursor += 2;
            while ((unsigned char)(*cursor) >= 0x20 && *cursor != 0x7f)
                ++cursor;
            if (*cursor != '\n' || cursor - line > 0x1ee)
                return false;
            line = cursor + 1;
        }
    }
} // namespace

// Retail: 0x06cf0e40
void IServerImpl::SetWeaponGroup(unsigned int sessionID, unsigned char* data, int size) {
    PlayerSlot* p = PlayerDB_GetPlayer(sessionID);
    if (!p) return;
    // The text is assigned with strlen of the whole buffer, no bound from `size` and no
    // null check on `data`, as in the original. The original stores any text, which the
    // save writes into the [Player] section as it is; here the old groups stay unless the
    // text has the stock shape.
    (void)size;
    if (!Server_IsWeaponGroupText(reinterpret_cast<const char*>(data)))
        return;
    p->SetWeaponGroupName(reinterpret_cast<const char*>(data));
}

// A VisitedStateHeader, then VisitedStateEntry records merged into the visit map. No `data`
// null test.
// Retail: 0x06cf0e90
void IServerImpl::SetVisitedState(unsigned int sessionID, unsigned char* data, int dataLen) {
    if (!g_Players.IsValid(sessionID)) return;
    PlayerSlot* p = &g_Players[sessionID];

    // The original reads the count and its records without looking at dataLen; here a block
    // shorter than its count says is refused.
    if (dataLen < (int)sizeof(VisitedStateHeader)) return;
    const VisitedStateHeader* const header = reinterpret_cast<const VisitedStateHeader*>(data);
    int count = header->Count;
    if (count < 0 ||
        count > (dataLen - (int)sizeof(VisitedStateHeader)) / (int)sizeof(VisitedStateEntry))
        return;
    const VisitedStateEntry* entry = reinterpret_cast<const VisitedStateEntry*>(header + 1);
    for (int i = 0; i < count; i++, ++entry) {
        // OR the flags into the visited MAP (PlayerData::VisitMap), not the pending queue
        // (see PlayerData.h).
        p->MergeVisitFlags(entry->ID, entry->VisitFlags);
    }
}

// Packs the request's cookie, positions and system ids into REQUEST_BEST_PATH. No test on
// `data`.
// Retail: 0x06cf0f00
void IServerImpl::RequestBestPath(unsigned int sessionID, unsigned char* data, int dataLen) {
    PlayerSlot* p = PlayerDB_GetPlayer(sessionID);
    if (!p) return;
    // The original reads the fields without looking at dataLen; here a block shorter than
    // the client's request is refused.
    if (dataLen < (int)sizeof(BestPathRequest)) return;

    // The fields are read in the original's order.
    const BestPathRequest* const request = reinterpret_cast<const BestPathRequest*>(data);
    pub::Controller::BestPathRequestMessage msgData;
    msgData.PlayerID = sessionID;
    msgData.ClientCookie = request->Header.ClientCookie;
    msgData.FromSystemID = request->From.SystemID;
    msgData.FromPosition = request->From.Position;
    msgData.ToPosition = request->To.Position;
    msgData.ToSystemID = request->To.SystemID;
    Server_ControllerDispatch(0, pub::Controller::Message::REQUEST_BEST_PATH, &msgData);
}

// Validates the player and sends REQUEST_PLAYER_STATS.
// Retail: 0x06cf0fa0
void IServerImpl::RequestPlayerStats(unsigned int sessionID, unsigned char* data, int dataLen) {
    (void)data; (void)dataLen;
    PlayerSlot* p = PlayerDB_GetPlayer(sessionID);
    if (!p) return;
    Server_ControllerDispatch(0, pub::Controller::Message::REQUEST_PLAYER_STATS, &sessionID);
}

// Unconditional.
// Retail: 0x06cf0ff0
void IServerImpl::PopUpDialog(unsigned int sessionID, unsigned int buttons) {
    pub::Controller::PopUpDialogMessage msgData = { sessionID, buttons };
    Server_ControllerDispatch(0, pub::Controller::Message::POP_UP_DIALOG, &msgData);
}

// The reply buffer is a count of the OTHER members followed by one GroupPositionEntry
// each, sent as FLPACKET_COMMON_REQUEST_GROUP_POSITIONS. The buffer is handed over:
// rpclocal's sender marks the packet as owning it. The request payload (data/size) is not
// read.
// Retail: 0x06cf1020
void IServerImpl::RequestGroupPositions(unsigned int sessionID, unsigned char* data, int size) {
    (void)data; (void)size;
    PlayerSlot* p = PlayerDB_GetPlayer(sessionID);
    if (!p) return;

    CPlayerGroup* group = p->Group;
    if (!group) {
        // A bare 4-byte block holding 0, handed over as above.
        unsigned int* empty = static_cast<unsigned int*>(::operator new(sizeof(unsigned int)));
        *empty = 0;
        g_ClientInterface->SendCommonRequestGroupPositions(
            sessionID, reinterpret_cast<unsigned char*>(empty), 4);
        return;
    }

    unsigned int count = group->GetMemberCount();
    // Signed test.
    unsigned int others = ((int)count > 0) ? (count - 1) : count;
    unsigned int bufSize = others * 0x18 + 4;
    // Not initialised.
    unsigned char* buf = static_cast<unsigned char*>(::operator new(bufSize));
    *(unsigned int*)buf = others;

    GroupPositionEntry* entry = reinterpret_cast<GroupPositionEntry*>(buf + 4);
    for (int i = 0; i < (int)count; ++i) {
        unsigned int memberID = group->GetMember(i);
        if (memberID == sessionID) continue;
        // g_Players[memberID] is indexed directly, no logged-in test.
        PlayerSlot* member = &g_Players[memberID];
        entry->SystemID = member->SystemID;
        entry->RepVibe = (unsigned int)member->RepVibe;
        if (member->ShipObjectID != 0) {
            entry->BaseID = 0;
            // No null test on the system lookup.
            CStarSystem* const memberSystem = SysDB_LookupSystem(entry->SystemID);
            CSrvGameObject* const memberShip =
                memberSystem->FindObject(member->ShipObjectID, OBJ_SHIP_MASK);
            if (memberShip == nullptr) {
                entry->Position = {0.0f, 0.0f, 0.0f};
            } else {
                entry->Position = memberShip->GetPosition();
            }
        } else {
            // Only baseID is written; position stays as operator new left it.
            entry->BaseID = member->CurrentBase;
        }
        ++entry;
    }

    g_ClientInterface->SendCommonRequestGroupPositions(sessionID, buf, bufSize);
}

// Helpers local to this file.
namespace {
// The widest text the save writer (Server_FormatMissionLogEntry) makes of an entry's header
// ("%u, %u": mad-lib id, node count) and of one node (", %u, %u, %u": value, tag, flags),
// and the line it writes into (the save writer's 0x1000-byte buffer).
const unsigned int LOG_ENTRY_HEADER_TEXT = 10 + 2 + 5;
const unsigned int LOG_NODE_TEXT = 2 + 10 + 2 + 5 + 2 + 3;
const unsigned int LOG_LINE_SIZE = 0x1000;
// The nesting Common's ExtractMissionLogData admits (FMT_STR_FLAT_MAX_DEPTH).
const unsigned int LOG_ENTRY_MAX_DEPTH = 16;
// A flattened node's tag and flags, ahead of its value.
const unsigned int LOG_NODE_HEADER_SIZE = offsetof(FmtValFlat, Value);

// Walks one flattened FmtStr (FmtStr::Flatten: an FmtStrFlat header, then per node the
// FmtValFlat tag and flags and a 4-byte value, the nav-marker block for TAG_NAV_MARKER, or for
// TAG_FMT_STR a nested flattened FmtStr) within size bytes.
// Returns the bytes it takes, or 0 when it does not fit, nests deeper than depth, holds a
// nav marker in multiplayer (the save writer would store its pointer), or would format to
// more than the save writer's line holds; text carries the formatted length.
unsigned int Server_MissionLogEntrySize(const unsigned char* data, unsigned int size,
                                        unsigned int& text, unsigned int depth)
{
    if (size < sizeof(FmtStrFlat))
        return 0;
    unsigned short const nodeCount = reinterpret_cast<const FmtStrFlat*>(data)->NodeCount;
    text += LOG_ENTRY_HEADER_TEXT;
    unsigned int used = sizeof(FmtStrFlat);
    for (unsigned int index = 0; index < nodeCount; ++index) {
        if (size - used < LOG_NODE_HEADER_SIZE)
            return 0;
        unsigned short const tag = reinterpret_cast<const FmtValFlat*>(data + used)->TypeTag;
        used += LOG_NODE_HEADER_SIZE;
        text += LOG_NODE_TEXT;
        if (text >= LOG_LINE_SIZE)
            return 0;
        if (tag == FmtStr::TAG_NAV_MARKER) {
            if (!SinglePlayer())
                return 0;
            if (size - used < sizeof(FmtStr::NavMarker))
                return 0;
            used += sizeof(FmtStr::NavMarker);
        } else if (tag == FmtStr::TAG_FMT_STR) {
            if (depth == 0)
                return 0;
            text += 1;
            unsigned int const nested =
                Server_MissionLogEntrySize(data + used, size - used, text, depth - 1);
            if (nested == 0)
                return 0;
            used += nested;
        } else {
            if (size - used < sizeof(FmtValFlat::Value))
                return 0;
            used += sizeof(FmtValFlat::Value);
        }
    }
    return text < LOG_LINE_SIZE ? used : 0;
}
} // namespace

// The player validation plus PlayerData::ApplyMissionLogUpdate on the mission log; no
// controller message. Op 0 clears the log; op 1 reads a signed count of entries and
// inserts each BEFORE begin() (push_front); any other op does nothing.
// Retail: 0x06cf11c0
void IServerImpl::SetMissionLog(unsigned int sessionID, unsigned char* data, int dataLen) {
    PlayerSlot* p = PlayerDB_GetPlayer(sessionID);
    if (!p) return;

    // The original reads the header and the entries without looking at dataLen. Here the
    // request is refused when they do not fit in dataLen, an entry nests deeper than Common's
    // reader admits, holds a nav marker in multiplayer, or would not fit the save writer's
    // line.
    if (dataLen < (int)sizeof(MissionLogDataHeader)) return;
    const MissionLogDataHeader* const header = reinterpret_cast<const MissionLogDataHeader*>(data);
    if (header->Type == 1) {
        unsigned int left = (unsigned int)dataLen - sizeof(MissionLogDataHeader);
        unsigned char const* walk = data + sizeof(MissionLogDataHeader);
        for (int count = header->Count; count > 0; --count) {
            unsigned int text = 0;
            unsigned int const used =
                Server_MissionLogEntrySize(walk, left, text, LOG_ENTRY_MAX_DEPTH);
            if (used == 0) return;
            walk += used;
            left -= used;
        }
    }
    p->ApplyMissionLogUpdate(data, dataLen);
}

// Stores *data as the player's interface state. Nothing tests `data`.
// Retail: 0x06cf1210
void IServerImpl::SetInterfaceState(unsigned int sessionID, unsigned char* data, int dataLen) {
    if (!g_Players.IsValid(sessionID)) return;
    // The original reads the dword without looking at dataLen; here a shorter block is
    // refused.
    if (dataLen < 4) return;
    g_Players[sessionID].SetInterfaceState(*(unsigned int*)data);
}

// FLPACKET_COMMON_REQUEST_RANK_LEVEL with a 4-byte block holding the rank level in single
// player, else 0xffffffff. The block is handed over: rpclocal's sender marks the packet
// as owning it.
// Retail: 0x06cf1260
void IServerImpl::RequestRankLevel(unsigned int sessionID, unsigned char* data, int dataLen) {
    PlayerSlot* p = PlayerDB_GetPlayer(sessionID);
    if (!p) return;
    unsigned int* const rankBlock = static_cast<unsigned int*>(::operator new(sizeof(unsigned int)));
    if (SinglePlayer()) {
        *rankBlock = p->GetRankLevel();
    } else {
        *rankBlock = 0xFFFFFFFF;
    }
    g_ClientInterface->SendCommonRequestRankLevel(
        sessionID, reinterpret_cast<unsigned char*>(rankBlock), 4);
}

// The original has no branch and never reads the session; CARGO_SCANNED with a TWO-dword
// payload.
// Retail: 0x06cf12e0
void IServerImpl::SPScanCargo(const unsigned int& scannerID, const unsigned int& targetID,
                     unsigned int sessionID) {
    if (!g_Players.IsValidShipOwner(sessionID, scannerID)) return;
    pub::Controller::CargoScannedMessage msgData = { scannerID, targetID };
    Server_ControllerDispatch(0, pub::Controller::Message::CARGO_SCANNED, &msgData);
}

// The original has no session test. Trade is terminated only when UseItem returns 0.
// Retail: 0x06cf1310
void IServerImpl::SPRequestUseItem(const SPUseItem& info, unsigned int sessionID) {
    if (!g_Players.IsValidShipOwner(sessionID, info.ObjectID)) return;
    CSrvGameObject* const obj = Server_LookupGameObject(info.ObjectID);
    if (obj == nullptr)
        return;
    if (obj->IsDestroyed())
        return;
    if (static_cast<IObjAffect*>(obj)->UseItem(info.ItemID, info.Count,
                                               (int)sessionID) != 0)
        return;
    g_Players[sessionID].TerminateTrade();
}

// Raw (unmasked) ship id compare. Turning invincibility on is honoured only for
// INVINCIBILITY_DOCKING (the ship is in some dockable solar's dock queue) or
// INVINCIBILITY_CAMERA. The original leaves the record's pad bytes unset; here they are
// zero.
// Retail: 0x06cf1380
void IServerImpl::SPRequestInvincibility(unsigned int shipID, unsigned char invincible,
                                InvincibilityReason reason, unsigned int sessionID) {
    PlayerSlot* p = PlayerDB_GetPlayer(sessionID);
    if (!p) return;
    if (p->ShipObjectID != shipID) return;

    Invincibility cmd = {};
    cmd.Type = (unsigned int)reason;
    cmd.FromPlayers = invincible;
    cmd.Protect = invincible;
    if (!invincible)
    {
        cmd.MaxHPLoss = 1.0f;
    }
    else
    {
        cmd.MaxHPLoss = 0.0f;
        int const reasonValue = (int)reason;
        if (reasonValue == INVINCIBILITY_DOCKING)
        {
            CStarSystem* const system = SysDB_LookupSystem(p->SystemID);
            if (system == nullptr)
                return;
            bool queued = false;
            std::list<CSrvGameObject*> solars;
            system->CollectDockableSolars(solars, 0);
            for (std::list<CSrvGameObject*>::const_iterator it = solars.begin(); it != solars.end(); ++it)
            {
                if (static_cast<CSrvEqObj*>(*it)->IsShipQueued(shipID))
                {
                    queued = true;
                    break;
                }
            }
            if (!queued)
                return;
        }
        else if (reasonValue != INVINCIBILITY_CAMERA)
        {
            return;
        }
    }

    CSrvGameObject* const obj = Server_LookupGameObject(shipID);
    if (obj == nullptr)
        return;
    if (obj->IsDestroyed())
        return;
    obj->SetInvincible(cmd);
}

// The behavior manager's OnEvent gets EVENT_SET_MANEUVER with the info. Every early out
// skips the single-player message as well.
// Retail: 0x06cf1540
void IServerImpl::SetManeuver(unsigned int sessionID, const SetManeuverInfo& info) {
    if (!g_Players.IsValidShipOwner(sessionID, info.ShipFrom)) return;
    CSrvGameObject* obj = nullptr;
    CStarSystem* system = nullptr;
    if (!Server_FindObject(info.ObjectID, obj, system)) return;
    if (obj == nullptr) return;
    CObject* const raw = obj->GetCObject();
    if (raw == nullptr) return;
    if (!IsObjectClass(raw, CObject::CLASS_EQ_OBJ)) return;
    IBehaviorManager* const manager =
        static_cast<CEqObj*>(raw)->GetBehaviorInterface();
    if (manager != nullptr) {
        BehaviorManagerEvent event;
        event.EventType = BehaviorManagerEvent::EVENT_SET_MANEUVER;
        event.Data = const_cast<SetManeuverInfo*>(&info);
        manager->OnEvent(&event);
    }
    if (!SinglePlayer())
        return;
    pub::Controller::PlayerManeuverMessage msgData;
    msgData.PlayerID = sessionID;
    msgData.TargetID = info.ObjectID;
    msgData.BehaviorID = info.ManeuverID;
    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_MANEUVER, &msgData);
}

// rpclocal serializes baseID only, so the session is the second argument.
// pub::Player::ForceLand is the other caller. The base is entered later, by the
// client's own BaseEnter after FLPACKET_SERVER_LAND.
// Retail: 0x06cf15f0
void IServerImpl::Dock(const unsigned int& baseID, const unsigned int& sessionID) {
    // No validation of sessionID. The system out-parameter is used below without a null
    // test (an in-transit ship leaves it 0, as in the original).
    PlayerData& slot = g_Players[sessionID];
    CSrvGameObject* shipObj = nullptr;
    CStarSystem* system = nullptr;
    if (!Server_FindObject(slot.ShipObjectID, shipObj, system)) return;

    Universe::IBase const* const base = Universe::GetBase(baseID);
    if (base == nullptr) return;

    // The land flag is always set.
    bool const land = true;
    system->QueueDock(shipObj, nullptr, &baseID, &land);

    // A base in the player's current system is landed by the next regular update.
    if (base->SystemID == slot.SystemID) return;

    // Otherwise update the ship's system right now with 0.2f: the dock queue is
    // processed, the LAND goes out and the player leaves that system.
    system->Update(0.2f);

    g_Players[sessionID].FlushPendingVisits();

    pub::Controller::SystemExitMessage leaveEvent;
    leaveEvent.SystemID = system->GetSystemInfo()->NicknameID;
    leaveEvent.ToSystemID = base->SystemID;
    leaveEvent.PlayerID = sessionID;
    Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_EXIT, &leaveEvent);

    g_Players[sessionID].SystemID = leaveEvent.ToSystemID;

    // Value-initialised: arrivalObjID and position are zero.
    pub::Controller::SystemEnterMessage enterEvent = pub::Controller::SystemEnterMessage();
    enterEvent.SystemID = leaveEvent.ToSystemID;
    enterEvent.OtherSystemID = system->GetSystemInfo()->NicknameID;
    enterEvent.PlayerID = sessionID;
    Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_ENTER, &enterEvent);
}

// Trade system. The offers are Common.dll's CPlayerTradeOffer (PlayerTradeOffer.h), used
// through its accessors. No null test on the IClient pointer anywhere in the family.

// Only the TARGET is validated; a live offer on the source is terminated and execution
// falls through. Neither side's TradeRequestPartner is written here.
// Retail: 0x06cf1780
void IServerImpl::InitiateTrade(unsigned int sessionID, unsigned int targetID) {
    PlayerSlot* const target = PlayerDB_GetPlayer(targetID);
    if (!target) {
        TerminateTrade(sessionID, 2);
        return;
    }
    if (target->TradeRequestPartner != sessionID) {
        TerminateTrade(sessionID, 2);
        return;
    }
    if (sessionID == targetID) {
        TerminateTrade(sessionID, 2);
        return;
    }

    PlayerSlot* const p = &g_Players[sessionID];            // raw
    if (p->TradeOffer != nullptr)
        TerminateTrade(sessionID, 4);                     // falls through

    if (target->TradeOffer != nullptr) {
        g_ClientInterface->SendCommonPlayerTradeTerminateTrade(sessionID, 6);
        return;
    }

    CPlayerTradeOffer* const sourceOffer = new CPlayerTradeOffer();
    CPlayerTradeOffer* const targetOffer = new CPlayerTradeOffer();

    sourceOffer->SetSourcePlayerID(sessionID);
    sourceOffer->SetTargetPlayerID(targetID);
    sourceOffer->SetTargetOffer(targetOffer);
    targetOffer->SetSourcePlayerID(targetID);
    targetOffer->SetTargetPlayerID(sessionID);
    targetOffer->SetTargetOffer(sourceOffer);

    g_Players[sessionID].TradeOffer = sourceOffer;
    g_Players[targetID].TradeOffer = targetOffer;

    StopTradeRequest(targetID);

    g_ClientInterface->SendCommonPlayerTradeInitiateTrade(sessionID, g_Players[targetID].ShipObjectID);
    g_ClientInterface->SendCommonPlayerTradeInitiateTrade(targetID, g_Players[sessionID].ShipObjectID);
}

// The partner slot is indexed raw; the requester is always notified, offer or not.
// Retail: 0x06cf1990
void IServerImpl::TerminateTrade(unsigned int sessionID, int reason) {
    PlayerSlot* const p = PlayerDB_GetPlayer(sessionID);
    if (!p) return;

    CPlayerTradeOffer* const offer = p->TradeOffer;
    if (offer != nullptr) {
        unsigned int const partnerID = offer->GetTargetPlayerID();
        p->TradeOffer = nullptr;
        CPlayerTradeOffer* const partnerOffer = offer->GetTargetOffer();
        if (partnerID != 0 && partnerOffer != nullptr) {
            g_Players[partnerID].TradeOffer = nullptr;
            delete partnerOffer;
            g_ClientInterface->SendCommonPlayerTradeTerminateTrade(partnerID, reason);
        }
        delete offer;
    }

    g_ClientInterface->SendCommonPlayerTradeTerminateTrade(sessionID, reason);
}

// The partner slot is indexed raw from the offer and the partner's offer is used with NO
// null test. Money is compared unsigned; each offer's items are matched against a COPY of
// the giver's cargo; free hold is computed per side, truncated to int, and a negative
// result ends the trade (reason 5). The cash exchange is unconditional. SyncCargo is
// called on both narrowed ships, and the system from the own ship's lookup is used
// without a null test.
// Retail: 0x06cf1a40
void IServerImpl::AcceptTrade(unsigned int sessionID, bool accepted) {
    PlayerSlot* const p = PlayerDB_GetPlayer(sessionID);
    if (!p) return;
    CPlayerTradeOffer* const offer = p->TradeOffer;
    if (offer == nullptr) return;

    offer->SetAccepted(accepted);

    unsigned int const partnerID = offer->GetTargetPlayerID();
    PlayerSlot& own = g_Players[sessionID];
    PlayerSlot& partner = g_Players[partnerID];                                 // raw
    g_ClientInterface->SendCommonPlayerTradeAcceptTrade(partnerID, own.ShipObjectID, accepted);

    CPlayerTradeOffer* const partnerOffer = partner.TradeOffer;
    if (!partnerOffer->GetAccepted()) return;
    if (!offer->GetAccepted()) return;

    if (offer->GetMoneyOffered() > (unsigned long)own.GetCash()) {
        TerminateTrade(sessionID, 3);
        return;
    }
    if (partnerOffer->GetMoneyOffered() > (unsigned long)partner.GetCash()) {
        TerminateTrade(sessionID, 3);
        return;
    }

    CSrvGameObject* ownObj = nullptr;
    CSrvGameObject* partnerObj = nullptr;
    CStarSystem* lookupSystem = nullptr;
    if (!Server_FindObject(own.ShipObjectID, ownObj, lookupSystem))
        ownObj = nullptr;
    if (!Server_FindObject(partner.ShipObjectID, partnerObj, lookupSystem))
        partnerObj = nullptr;

    CShip* ownShip = nullptr;
    CBase* const ownBase = ownObj;
    if (ownBase != nullptr) {
        CObject* const cobj = ownBase->Cobject();
        if (cobj != nullptr && IsObjectClass(cobj, CObject::CLASS_SHIP))
            ownShip = static_cast<CShip*>(cobj);
    }
    CShip* partnerShip = nullptr;
    CBase* const partnerBase = partnerObj;
    if (partnerBase != nullptr) {
        CObject* const cobj = partnerBase->Cobject();
        if (cobj != nullptr && IsObjectClass(cobj, CObject::CLASS_SHIP))
            partnerShip = static_cast<CShip*>(cobj);
    }

    std::list<EquipDesc> const& ownItems = offer->GetList().GetItems();
    std::list<EquipDesc> const& partnerItems = partnerOffer->GetList().GetItems();
    std::list<EquipDesc>::const_iterator it;

    EquipDescList ownCargo(own.GetEquipment());
    for (it = ownItems.begin(); it != ownItems.end(); ++it) {
        EquipDesc const* const hit = ownCargo.FindMatchingCargo(it->ArchID, it->Count, it->Health);
        if (hit == nullptr) {
            TerminateTrade(sessionID, 3);
            return;
        }
        ownCargo.RemoveEquipmentItem(hit->ID, it->Count);
    }

    EquipDescList partnerCargo(partner.GetEquipment());
    for (it = partnerItems.begin(); it != partnerItems.end(); ++it) {
        EquipDesc const* const hit = partnerCargo.FindMatchingCargo(it->ArchID, it->Count, it->Health);
        if (hit == nullptr) {
            TerminateTrade(sessionID, 3);
            return;
        }
        partnerCargo.RemoveEquipmentItem(hit->ID, it->Count);
    }

    // The x87 difference is taken in double: both operands are floats, so the
    // subtraction is exact before the truncation to int.
    int const ownOfferVolume = (int)offer->GetList().GetCargoSpaceOccupied();
    int const partnerOfferVolume = (int)partnerOffer->GetList().GetCargoSpaceOccupied();
    // The original reads both hulls and, further on, both ships without a test; here the
    // trade ends (reason 3, as for cargo that does not match) when a side has no hull or no
    // ship in space.
    Archetype::CShipArchetype* const ownShipArch = Archetype::GetShip(own.GetShipArchetype());
    if (ownShipArch == nullptr) {
        TerminateTrade(sessionID, 3);
        return;
    }
    float const ownHold = (float)(int)ownShipArch->HoldSize;
    int const ownFree = (int)((double)ownHold -
                                         (double)own.GetEquipment().GetCargoSpaceOccupied())
                        - partnerOfferVolume + ownOfferVolume;
    Archetype::CShipArchetype* const partnerShipArch = Archetype::GetShip(partner.GetShipArchetype());
    if (partnerShipArch == nullptr) {
        TerminateTrade(sessionID, 3);
        return;
    }
    float const partnerHold = (float)(int)partnerShipArch->HoldSize;
    int const partnerFree = (int)((double)partnerHold -
                                             (double)partner.GetEquipment().GetCargoSpaceOccupied())
                            - ownOfferVolume + partnerOfferVolume;
    if (ownFree < 0 || partnerFree < 0) {
        TerminateTrade(sessionID, 5);
        return;
    }
    if (ownShip == nullptr || partnerShip == nullptr) {
        TerminateTrade(sessionID, 3);
        return;
    }

    own.AdjustCash((int)(partnerOffer->GetMoneyOffered() - offer->GetMoneyOffered()),
                    true);
    partner.AdjustCash((int)(offer->GetMoneyOffered() - partnerOffer->GetMoneyOffered()),
                        true);

    for (it = ownItems.begin(); it != ownItems.end(); ++it) {
        own.RemoveCargo(it->ArchID, it->Count, it->Health, true);
        partner.AddEquipment(it->ArchID, EquipDesc::CARGO_BAY_HP_NAME, it->Count,
                              it->Health, /*equipped*/false, /*bMission*/false,
                              /*bNotify*/true);
    }
    for (it = partnerItems.begin(); it != partnerItems.end(); ++it) {
        partner.RemoveCargo(it->ArchID, it->Count, it->Health, true);
        own.AddEquipment(it->ArchID, EquipDesc::CARGO_BAY_HP_NAME, it->Count,
                          it->Health, /*equipped*/false, /*bMission*/false,
                          /*bNotify*/true);
    }

    ownShip->SyncCargo(own.GetEquipment());
    partnerShip->SyncCargo(partner.GetEquipment());

    CSrvGameObject* scratchObj = nullptr;
    CStarSystem* shipSystem = nullptr;
    if (!Server_FindObject(ownShip->GetID(), scratchObj, shipSystem))
        shipSystem = nullptr;
    shipSystem->SendRemoteCargoUpdate(ownObj);
    shipSystem->SendRemoteCargoUpdate(partnerObj);

    TerminateTrade(sessionID, 1);
}

// Any change clears both sides' Accepted and is echoed to both players.
// Retail: 0x06cf2010
void IServerImpl::SetTradeMoney(unsigned int sessionID, unsigned long money) {
    PlayerSlot* const p = PlayerDB_GetPlayer(sessionID);
    if (!p) return;
    CPlayerTradeOffer* const offer = p->TradeOffer;
    if (offer == nullptr) {
        TerminateTrade(sessionID, 2);
        return;
    }
    CPlayerTradeOffer* const partnerOffer = offer->GetTargetOffer();
    if (partnerOffer != nullptr)
        partnerOffer->SetAccepted(false);
    offer->SetMoneyOffered(money);
    offer->SetAccepted(false);
    g_ClientInterface->SendCommonPlayerTradeSetTradeMoney(
        sessionID, g_Players[sessionID].ShipObjectID, money);
    g_ClientInterface->SendCommonPlayerTradeSetTradeMoney(
        offer->GetTargetPlayerID(), g_Players[sessionID].ShipObjectID, money);
}

// As SetTradeMoney. The AddEquipmentItem result is dropped.
// Retail: 0x06cf20e0
void IServerImpl::AddTradeEquip(unsigned int sessionID, const EquipDesc& equip) {
    PlayerSlot* const p = PlayerDB_GetPlayer(sessionID);
    if (!p) return;
    CPlayerTradeOffer* const offer = p->TradeOffer;
    if (offer == nullptr) {
        TerminateTrade(sessionID, 2);
        return;
    }
    CPlayerTradeOffer* const partnerOffer = offer->GetTargetOffer();
    if (partnerOffer != nullptr)
        partnerOffer->SetAccepted(false);
    offer->GetList().AddEquipmentItem(equip, ArchIsCombinable(equip.ArchID));
    offer->SetAccepted(false);
    g_ClientInterface->SendCommonPlayerTradeAddTradeEquip(
        sessionID, g_Players[sessionID].ShipObjectID, equip);
    g_ClientInterface->SendCommonPlayerTradeAddTradeEquip(
        offer->GetTargetPlayerID(), g_Players[sessionID].ShipObjectID, equip);
}

// As AddTradeEquip.
// Retail: 0x06cf21c0
void IServerImpl::DelTradeEquip(unsigned int sessionID, const EquipDesc& equip) {
    PlayerSlot* const p = PlayerDB_GetPlayer(sessionID);
    if (!p) return;
    CPlayerTradeOffer* const offer = p->TradeOffer;
    if (offer == nullptr) {
        TerminateTrade(sessionID, 2);
        return;
    }
    CPlayerTradeOffer* const partnerOffer = offer->GetTargetOffer();
    if (partnerOffer != nullptr)
        partnerOffer->SetAccepted(false);
    EquipDescList& list = offer->GetList();
    EquipDesc const* const hit = list.FindMatchingCargo(equip.ArchID, equip.Count, equip.Health);
    if (hit != nullptr)
        list.RemoveEquipmentItem(hit->ID, equip.Count);
    offer->SetAccepted(false);
    g_ClientInterface->SendCommonPlayerTradeDelTradeEquip(
        sessionID, g_Players[sessionID].ShipObjectID, equip);
    g_ClientInterface->SendCommonPlayerTradeDelTradeEquip(
        offer->GetTargetPlayerID(), g_Players[sessionID].ShipObjectID, equip);
}

// No IClient call of its own.
// Retail: 0x06cf22c0
void IServerImpl::RequestTrade(unsigned int sessionID, unsigned int targetID) {
    PlayerSlot* const p = PlayerDB_GetPlayer(sessionID);
    if (!p) return;
    PlayerSlot* const target = PlayerDB_GetPlayer(targetID);
    if (!target) return;
    if (g_Players[sessionID].TradeOffer != nullptr) return;
    if (g_Players[targetID].TradeRequestPartner == sessionID) {
        InitiateTrade(sessionID, targetID);
        return;
    }
    g_Players[sessionID].SetTradeRequest(targetID);
}

// PlayerData::CancelTradeRequest with the partner-list unlink on.
// Retail: 0x06cf2350
void IServerImpl::StopTradeRequest(unsigned int sessionID) {
    PlayerSlot* const p = PlayerDB_GetPlayer(sessionID);
    if (!p) return;
    g_ClientInterface->SendCommonPlayerTradeTerminateTrade(sessionID, 0);
    g_Players[sessionID].CancelTradeRequest(true);
}

// Forwards to IClient::DumpPacketStats; the null test is as in the original.
// Retail: 0x06cf23b0
void IServerImpl::DumpPacketStats(const char* name) {
    if (g_ClientInterface) g_ClientInterface->DumpPacketStats(name);
}
