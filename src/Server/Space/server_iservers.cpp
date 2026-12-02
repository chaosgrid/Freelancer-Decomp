// The in-space half of IServerImpl: weapons fire, equipment, cruise and thruster activation,
// targeting, tradelanes, docking, jettison and mining, player-to-player trade, hail and comm,
// and the single-player collision and object-update reports (SP*).
//
// The class is declared in server_iserverimpl.h; startup, login and base requests are in
// server_iserverimpl.cpp.
//
// Retail: Server.dll, class IServerImpl.

#include "../../include/server_pub.h"
#include "../../include/server_iserverimpl.h"   // IServerImpl, Server
#include "../../include/server_gameobject.h"
#include "../../include/common_tradeoffer.h" // CPlayerTradeOffer
#include "../../include/common_id.h"
#include "../../include/common_ini.h"
#include "../../include/common_goods.h"
#include "../../include/common_universe.h"
#include "../../include/server_playerdata.h"
#include "../../include/server_controller.h"
#include "../../include/server_sysdb.h"
#include "../../include/server_basedb.h"
#include "../../include/rpc_iclient.h"
#include "../../include/rpc_iclient_args.h" // ServerSetReputationInfo / ServerCharSelectVerifiedInfo
#include "../../include/common_physys.h"
#include "../../include/server_createinfo.h" // CShipCreateRequest, Server_Acquire3DMathEngine (PlayerLaunch)
#include "../../include/x86math.h"           // CI3DMathEngine (PlayerLaunch)
#include "../server_internal.h"
#include <windows.h>
#include <vector>
#include <map>
#include <list>
#include <cstring>
#include <cstddef>

namespace {

// One entry of the block RequestGroupPositions sends (IClient slot 96), after a dword count of
// the entries. freelancer.exe reads it as FNavMapGroupMember.
struct GroupPositionEntry {
    Vector position;         // +0x00 zero when the ship lookup fails; unwritten when in a base
    unsigned int baseID;     // +0x0c zero when the member has a ship
    unsigned int systemID;   // +0x10
    unsigned int repVibe;    // +0x14 PlayerData::m_RepVibe
};
static_assert(sizeof(GroupPositionEntry) == 0x18, "GroupPositionEntry is 0x18 bytes");

} // namespace

    // SystemSwitchOutComplete -- retail .text:06cef600: the player's ship has finished the
    // jump-out animation at a gate/hole; move it into the destination system at the arrival
    // object.
void IServerImpl::SystemSwitchOutComplete(unsigned int shipID, unsigned int sessionID) {
        // PlayerDB::is_valid inlined.
        unsigned int maxPlayers = PlayerDB_GetMaxPlayers();
        if (sessionID == 0 || (sessionID - 1) >= maxPlayers) return;
        PlayerSlot* p = GetPlayerBySession(sessionID);
        if (!p) return;
        // Not in a base, in a ship.
        if ((p->m_CurrentBase & 0x3fffffff) != 0) return;
        if ((p->m_ShipObjectID & 0x3fffffff) == 0) return;
        // Retail (06cef6b2..06cef6c8) reads the found object's m_DockedObjID as a Ship's after an
        // owner test that the session's mines, missiles and countermeasures pass as well; the
        // port takes only the session's own ship.
        if (shipID != p->m_ShipObjectID) return;

        // A miss or a null system (in transit) ends it. Obj is not null-tested.
        CSrvGameObject* obj = nullptr;
        CStarSystem* sys = nullptr;
        if (!Server_FindObject(shipID, obj, sys)) return;
        if (sys == nullptr) return;

        // The object's CSimple must be owned by this session. Retail reads +0xb4 off the
        // (& 3) accessor's result without a null test.
        CObject* const shipRaw = obj->m_Object;
        CSimple* const shipSimple = ObjectCast<CSimple>(shipRaw, CObject::CLASS_SIMPLE);
        if (shipSimple->m_OwnerPlayer != sessionID) return;

        // The gate is the ship's m_DockedObjID (+0x90, read with no class test; CompleteDock
        // stores the jump object's id right after controller event 0x11), found under type
        // mask 0xc40; its CObject must be a CSolar (0x303).
        unsigned int* const gateIDField = &static_cast<CSrvShip*>(obj)->m_DockedObjID;
        CSrvGameObject* const gate = sys->FindObject(*gateIDField, OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE);
        if (gate == nullptr) return;
        CObject* const gateRaw = gate->m_Object;
        if (gateRaw == nullptr) return;
        if (!IsObjectClass(gateRaw, CObject::CLASS_SOLAR)) return;
        CSolar* const gateSolar = static_cast<CSolar*>(gateRaw);

        // Retail calls GetTypeBits and drops the result.
        (void)gate->GetTypeBits();

        unsigned int const destSystemID = gateSolar->m_DestSystem;
        IDString destGate = gateSolar->m_DestGate;

        // A miss FDUMPs (the gate's nickname is pushed though the format has no slot for
        // it) and returns.
        CStarSystem* const destSys = SysDB_LookupSystem(destSystemID);
        if (destSys == nullptr) {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: FATAL: Couldn't find gate destination system!",
                  "E:\\FL\\Scratch\\Source\\Server\\space\\IServerS.cpp", 0x6b,
                  gateSolar->m_Nickname.GetString());
            return;
        }

        // Controller event 0x25 {ship, gate, the system being left}.
        unsigned int msg25[3];
        msg25[0] = shipID;
        msg25[1] = *gateIDField;
        msg25[2] = sys->m_SystemInfo->m_NicknameID;
        Server_ControllerDispatch(0, pub::Controller::Message::SHIP_LEFT_SYSTEM, msg25);

        // The transit CreateParms. The bytes retail never writes (+0x1f .. +0x25, +0x27) are
        // stack contents there; the port zero-initialises them.
        PhySys::CreateParms parms = {};
        parms.mass = 1.0f;                                                 // 0x3f800000
        parms.linearDamping = PhySys::g_DefaultLinearDamping;
        parms.angularDamping.x = PhySys::g_DefaultAngularDamping.x;
        parms.angularDamping.y = PhySys::g_DefaultAngularDamping.y;
        parms.angularDamping.z = PhySys::g_DefaultAngularDamping.z;
        parms.systemID = 0;                                                // +0x14
        parms.type = 2;                                                    // +0x18
        parms.physicalUnmoveable = 0;
        parms.enableCollisions = 1;
        parms.name[0] = '\0';                                              // +0x1e
        parms.hasInertia = 0;                                             // +0x26
        parms.inertia = {0.0f, 0.0f, 0.0f};

        sys->RemoveShip(obj, &parms);
        sys->PlayerSwitchedOut(sessionID, destSystemID);
        destSys->AddPlayer(sessionID);

        // The arrival object picks the spot; without one, an FDUMP, the origin and the
        // identity orientation.
        Vector pos;
        Matrix orient;
        CSrvGameObject* const arrival = destSys->FindSolar(&destGate.m_ID);
        if (arrival != nullptr) {
            static_cast<CSrvSolar*>(arrival)->ChooseSystemArrivalLocation(obj, pos, orient);
        } else {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Couldn't find arrival gate %s.",
                  "E:\\FL\\Scratch\\Source\\Server\\space\\IServerS.cpp", 0x8d,
                  destGate.GetString());
            pos = {0.0f, 0.0f, 0.0f};
            orient = Matrix(1.0f, 0.0f, 0.0f,
                            0.0f, 1.0f, 0.0f,
                            0.0f, 0.0f, 1.0f);
        }

        // ArriveShip is handed the possibly-null arrival object.
        destSys->AddShip(obj, &parms, pos, orient);
        destSys->ArriveShip(obj, arrival, pos, orient);

        p->m_SystemID = destSystemID;

        // Controller event 0x3b. Retail calls the arrival object's get_id with no null
        // test -- after the "Couldn't find arrival gate" FDUMP it faults here, and so does
        // the port.
        SystemEnterEvent msg3b;
        msg3b.systemID = destSys->m_SystemInfo->m_NicknameID;
        msg3b.playerID = sessionID;
        msg3b.otherSystemID = sys->m_SystemInfo->m_NicknameID;
        msg3b.arrivalObjID = arrival->GetID();
        msg3b.position = pos;
        Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_ENTER, &msg3b);

        p->AutoSave();
    }

    // RequestCreateShip -- retail .text:06cef9e0: reserves the ship id in +0x3E8
    // m_CreatedShipID (which PlayerLaunch checks) and answers with IClient
    // SendServerRequestCreateShipResp, no null test. Retail's null-CFLIDMaker path stores
    // `sid & 0xffffff00` as both flid and flag; for every session id below 0x100 that is
    // the 0 / false the port passes.
void IServerImpl::RequestCreateShip(unsigned int sessionID) {
        if (!g_Players.IsValid(sessionID)) return;
        PlayerSlot* p = &g_Players[sessionID];
        if ((p->m_CreatedShipID & 0x3fffffff) != 0) {
            g_ClientInterface->SendServerRequestCreateShipResp(sessionID, true, p->m_CreatedShipID);
            return;
        }
        unsigned int flid = 0;
        unsigned int flag = 0;
        FLIDMaker* maker = FLIDMaker::GetInstance();
        if (maker != nullptr) {
            flid = maker->AllocateObjectID();
            flag = (flid != 0) ? 1u : 0u;
        }
        p->m_CreatedShipID = flid;
        g_ClientInterface->SendServerRequestCreateShipResp(sessionID, flag != 0, flid);
    }

void IServerImpl::LaunchComplete(unsigned int baseObjID, unsigned int objectID) {
        // Retail .text:06cefaa0. rpclocal serializes both arguments, so neither is an
        // implicit session id; base_obj_id goes to IObjAffect slot 28 (Ship::LaunchComplete
        // sends it as the first dword of controller event 0x28). No controller message of its
        // own.
        CSrvGameObject* obj = nullptr;
        CStarSystem* sys = nullptr;
        if (!Server_FindObject(objectID, obj, sys))
            return;
        if (obj == nullptr)
            return;
        static_cast<IObjAffect*>(obj)->LaunchComplete(baseObjID);
    }

void IServerImpl::JumpInComplete(unsigned int systemID, unsigned int objectID) {
        // Retail .text:06cefae0, as LaunchComplete with IObjAffect slot 29 (Ship::JumpInComplete
        // sends system_id in controller event 0x26).
        CSrvGameObject* obj = nullptr;
        CStarSystem* sys = nullptr;
        if (!Server_FindObject(objectID, obj, sys))
            return;
        if (obj == nullptr)
            return;
        static_cast<IObjAffect*>(obj)->JumpInComplete(systemID);
    }

    // PlayerLaunch -- retail .text:06cefb20.
void IServerImpl::PlayerLaunch(unsigned int shipID, unsigned int sessionID) {
        unsigned int maxPlayers = PlayerDB_GetMaxPlayers();
        if (sessionID == 0 || (sessionID - 1) >= maxPlayers) return;
        PlayerSlot* p = GetPlayerBySession(sessionID);
        if (!p) return;
        // Not in a ship, and ship_id must be the ship RequestCreateShip reserved (+0x3E8).
        if ((p->m_ShipObjectID & 0x3fffffff) != 0) return; // Already in ship
        if ((p->m_CreatedShipID & 0x3fffffff) == 0) return; // No ship reserved
        if (shipID != p->m_CreatedShipID) return; // Ship ID mismatch

        CStarSystem* const sys = SysDB_LookupSystem(p->m_SystemID);
        if (sys == nullptr) return;
        // Retail loads the hull below without a test (06cefc6f..06cefc7e); a ship archetype that
        // does not resolve (ReqShipArch accepts 0) refuses the launch here, before the player
        // joins the system.
        if (Archetype::GetShip(p->m_ShipArchetype) == nullptr) return;

        // Retail calls an empty function on the slot here (.text:06ce1090, an ICF fold).

        sys->AddPlayer(sessionID);

        // Controller event 6 {sid, m_ExitedBaseID (the base the session just left)}.
        unsigned int msg6[2] = { sessionID, p->m_ExitedBaseID };
        Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_LAUNCH, msg6);

        // FUN_06cf0330 (the CShipCreateInfo constructor).
        CShipCreateRequest req;
        req.m_EquipStateData = nullptr;
        req.m_MarkPlayerID = 0;

        req.m_ArchetypeNickname = p->m_ShipArchetype;
        req.m_GroupID = g_Players.GetGroupID(sessionID);

        Archetype::CShipArchetype* const shipArch = Archetype::GetShip(req.m_ArchetypeNickname);
        shipArch->Load();

        // The result is not tested. Retail leaves HpPos as the stack held it when the call
        // fails; the port starts it at zero.
        Vector hpPos;
        hpPos = {0.0f, 0.0f, 0.0f};
        HardpointPositionA(shipArch->m_EngineIndex, "HpMount", &hpPos, nullptr);

        // FUN_06d00830.
        unsigned int launchObjID = 0;
        int launchKind = -1;
        Server_GetLaunchPosition(sessionID, &launchObjID, &launchKind, &req.m_Position,
                                 &req.m_Orientation);

        Matrix launchOrient;
        Server_MathEngine()->QuaternionToMatrix(launchOrient, req.m_Orientation);
        Vector hpOffset;
        Server_MathEngine()->TransformMatrix(hpOffset, launchOrient, hpPos);

        // The ship's origin sits HpMount behind the launch point (float per component).
        req.m_Position.x = req.m_Position.x - hpOffset.x;
        req.m_Position.y = req.m_Position.y - hpOffset.y;
        req.m_Position.z = req.m_Position.z - hpOffset.z;

        ServerLaunchInfo launch;
        launch.shipID = shipID;
        launch.launchObjID = launchObjID;
        launch.launchPosIndex = (unsigned int)launchKind;
        launch.orientation = req.m_Orientation;
        launch.position = req.m_Position;
        g_ClientInterface->SendServerLaunch(sessionID, launch);

        if (!SinglePlayer()) {
            g_ClientInterface->SendServerMiscObjUpdateObjectGroup(sessionID, shipID, req.m_GroupID);
            unsigned int affiliation = NO_AFFILIATION;
            int affiliationVibe = p->m_RepVibe;
            ::Reputation::Vibe::GetAffiliation(affiliationVibe, affiliation, false);
            g_ClientInterface->SendServerMiscObjUpdateAffiliation(sessionID, shipID, affiliation);
        }

        // Retail stores the zero velocities again although the request already holds them.
        req.m_Velocity = {0.0f, 0.0f, 0.0f};
        req.m_ObjID = shipID;
        req.m_OwnerPlayer = sessionID;
        req.m_AngularVelocity = {0.0f, 0.0f, 0.0f};

        // The com_ costume; the accessory loop count is signed, no clamp.
        req.m_VibeGroupID = p->m_RepVibe;
        req.m_CostumeHead = p->m_ComCostume.m_PartIDs[0];
        req.m_CostumeBody = p->m_ComCostume.m_PartIDs[1];
        req.m_CostumeLeftHand = p->m_ComCostume.m_PartIDs[2];
        req.m_CostumeRightHand = p->m_ComCostume.m_PartIDs[3];
        req.m_CostumeAccessoryCount = (int)p->m_ComCostume.m_AccessoryCount;
        for (int index = 0; index < req.m_CostumeAccessoryCount; ++index)
            req.m_CostumeAccessory[index] = p->m_ComCostume.m_AccessoryIDs[index];

        req.m_VoiceID = CreateID(p->m_Voice);
        req.m_HitPts = (int)((double)p->m_RelativeHealth *
                                      (double)shipArch->m_HitPts);

        req.m_Equipment = EquipDescVector(p->m_Equipment);
        req.m_CollisionGroups = p->m_CollisionGroups;

        // Retail's Rank is not initialised before the call; the port starts it at 0.
        unsigned int rank = 0;
        ::Reputation::Vibe::GetRank(req.m_VibeGroupID, rank);
        req.m_Throttle = 0.2f;                                               // DAT_06d65bb8
        req.m_ReputationRank = rank;
        req.m_MarkPlayerID = 0;

        ::CSrvShip* const newShip = sys->CreateShip(req);                    // FUN_06d0a880
        shipArch->Release();

        // Launched from an object: FUN_06d01110 on the new wrapper (not null-tested).
        if (launchObjID != 0)
            newShip->ApplyLaunchInvincibility();

        // Single player: the orientation matrix again and beam_object on the wrapper's raw
        // object under the (& 1) test -- called whatever that test yields, as in retail.
        if (SinglePlayer()) {
            Server_MathEngine()->QuaternionToMatrix(launchOrient, req.m_Orientation);
            CObject* raw = nullptr;
            if (newShip != nullptr) {
                CObject* const obj = newShip->m_Object;
                if (obj != nullptr && IsObjectClass(obj, CObject::CLASS_OBJECT))
                    raw = obj;
            }
            raw->BeamObject(req.m_Position, launchOrient, false);
        }

        p->m_ShipObjectID = req.m_ObjID;

        // Controller event 0x36 {system, sid, launch object, launch_pos index}.
        unsigned int msg36[4];
        msg36[0] = sys->m_SystemInfo->m_NicknameID;
        msg36[1] = sessionID;
        msg36[2] = launchObjID;
        msg36[3] = (unsigned int)launchKind;
        Server_ControllerDispatch(0, pub::Controller::Message::SPACE_ENTER, msg36);
    }

    // SPObjUpdate -- retail .text:06cf0620. An invalid session skips ONLY the bound check;
    // the update still goes to StarSystem::SPObjUpdate (FUN_06d0bbc0).
void IServerImpl::SPObjUpdate(const SPObjUpdateInfo& info, unsigned int sessionID) {
        if (SinglePlayer()) return;
        CSrvGameObject* obj = nullptr;
        CStarSystem* system = nullptr;
        if (!Server_FindObject(info.objectID, obj, system)) return;
        if (system == nullptr) return;
        if (g_Players.IsValid(sessionID)) {
            // FUN_06d498f0 reads only its first stack argument; the port's helper takes
            // just that one (server_playerdata.h).
            if (!g_Players[sessionID].CheckPositionBound(&info.position))
                return;
        }
        system->SPObjUpdate(info, sessionID);
    }

    // SPMunitionCollision -- retail .text:06cf06c0; StarSystem::MunitionCollision is
    // FUN_06d0d500.
void IServerImpl::SPMunitionCollision(const SPMunitionCollisionInfo& info, unsigned int sessionID) {
        unsigned int maxPlayers = PlayerDB_GetMaxPlayers();
        if (sessionID == 0 || (sessionID - 1) >= maxPlayers) return;
        PlayerSlot* p = GetPlayerBySession(sessionID);
        if (!p) return;
        if ((p->m_ShipObjectID & 0x3fffffff) == 0) return;
        double const health = (double)p->m_RelativeHealth;   // FUN_06d4ed00
        // x87 compare against 0.0001 (.rdata:06d65190): an unordered health continues.
        if (health < 0.0001 || health == 0.0001) return;
        CSrvGameObject* obj = nullptr;
        CStarSystem* sys = nullptr;
        if (!Server_FindObject(info.objectID, obj, sys))
            return;
        if (sys == nullptr)
            return;
        sys->MunitionCollision(info);
    }

    // SPObjCollision -- retail .text:06cf0750; no session test (session_id is not read).
    // StarSystem::CollisionDamage is FUN_06d0d730. SSPObjCollisionInfo IS the 0x14-byte
    // CollisionDamageInfo record GameObject::OnCollision builds (+8 target id is the object
    // looked up here); the static_asserts pin the two layouts together and the pointer is
    // passed on unchanged, as retail does.
void IServerImpl::SPObjCollision(const SPObjCollisionInfo& info, unsigned int sessionID) {
        static_assert(sizeof(SPObjCollisionInfo) == sizeof(CollisionDamageInfo),
                      "SSPObjCollisionInfo is the CollisionDamageInfo record");
        static_assert(offsetof(SPObjCollisionInfo, objectID) == offsetof(CollisionDamageInfo, targetID),
                      "+8 is the target FUN_06d006c0 resolves");
        static_assert(offsetof(SPObjCollisionInfo, subObjID) == offsetof(CollisionDamageInfo, targetSubObjID),
                      "+0xc is the target's sub-object");
        static_assert(offsetof(SPObjCollisionInfo, damageBits) == offsetof(CollisionDamageInfo, damage),
                      "+0x10 is the damage");
        (void)sessionID;
        CSrvGameObject* obj = nullptr;
        CStarSystem* sys = nullptr;
        if (!Server_FindObject(info.objectID, obj, sys))
            return;
        if (sys == nullptr)
            return;
        sys->CollisionDamage(reinterpret_cast<CollisionDamageInfo const&>(info), obj);
    }

    // SPBadLandsObjCollision -- retail .text:06cf0790; no session test (session_id is not
    // read). StarSystem::BadlandsCollision is FUN_06d0d6e0.
void IServerImpl::SPBadLandsObjCollision(const SPBadLandsObjCollisionInfo& info, unsigned int sessionID) {
        (void)sessionID;
        CSrvGameObject* obj = nullptr;
        CStarSystem* sys = nullptr;
        if (!Server_FindObject(info.objectID, obj, sys))
            return;
        if (sys == nullptr)
            return;
        sys->BadlandsCollision(info);
    }

    // MineAsteroid -- retail .text:06cf07d0: the SysDB lookup is not null-tested in retail;
    // StarSystem::SpawnMinedLoot is FUN_06d0d9b0. session_id is never read; no controller
    // message.
void IServerImpl::MineAsteroid(unsigned int systemID, const Vector& position, unsigned int lootID,
                      unsigned int secondaryLoot, unsigned int quantity, unsigned int sessionID) {
        (void)sessionID;
        CStarSystem* const system = SysDB_LookupSystem(systemID);
        // Retail calls SpawnMinedLoot on the lookup's result without a test; the port ignores a
        // system id that names no system of the universe.
        if (system == nullptr) return;
        system->SpawnMinedLoot(position, lootID, secondaryLoot, (int)quantity);
    }

    // Hail -- retail .text:06cf0800. Only the found flag is tested. All three arguments are
    // serialized by rpclocal -- no session id.
void IServerImpl::Hail(unsigned int objectID, unsigned int arg1, unsigned int arg2) {
        if (Server_LookupGameObject(objectID) == nullptr)
            return;
        unsigned int msgData[3] = { objectID, arg1, arg2 };
        Server_ControllerDispatch(0, pub::Controller::Message::HAIL, msgData);
    }

    // CommComplete -- retail .text:06cf0850. The system comes from arg1's object, else
    // arg0's. When neither resolves, retail sends whatever the stack held in payload+4; the
    // port sends 0 (safety fix, deviations.md "indeterminate stack bytes are written as zeros").
void IServerImpl::CommComplete(unsigned int arg0, unsigned int arg1, unsigned int arg2, CommResult result) {
        CSrvGameObject* obj = nullptr;
        CStarSystem* sys = nullptr;
        unsigned int systemRef = 0;
        if (Server_FindObject(arg1, obj, sys) && sys != nullptr)
            systemRef = sys->m_SystemInfo->m_NicknameID;
        else if (Server_FindObject(arg0, obj, sys) && sys != nullptr)
            systemRef = sys->m_SystemInfo->m_NicknameID;
        unsigned int msgData[5] = { arg1, systemRef, arg0, arg2, (unsigned int)result };
        Server_ControllerDispatch(0, pub::Controller::Message::COMM_COMPLETE, msgData);
    }

    // RequestEvent -- retail .text:06cf08e0: IObjAffect +0x5c with no RequestCB. retail never
    // reads session_id; no controller message.
void IServerImpl::RequestEvent(int eventType, unsigned int objectID, unsigned int targetID, unsigned int secondID, unsigned long flag, unsigned int sessionID) {
        if (!g_Players.IsValidShipOwner(sessionID, objectID)) return;
        CSrvGameObject* const obj = Server_LookupGameObject(objectID);
        if (obj == nullptr)
            return;
        static_cast<IObjAffect*>(obj)->RequestEvent(eventType, &targetID, &secondID,
                                                     (int)flag, nullptr);
    }

    // RequestCancel -- retail .text:06cf0930: IObjAffect +0x60. retail never reads session_id;
    // no controller message.
void IServerImpl::RequestCancel(int eventType, unsigned int objectID, unsigned int targetID, unsigned long arg3, unsigned int sessionID) {
        if (!g_Players.IsValidShipOwner(sessionID, objectID)) return;
        CSrvGameObject* const obj = Server_LookupGameObject(objectID);
        if (obj == nullptr)
            return;
        static_cast<IObjAffect*>(obj)->RequestCancel(eventType, &targetID, (int)arg3);
    }

    // Slot 1: ActivateEquip -- retail .text:06cf0980.
void IServerImpl::ActivateEquip(unsigned int playerID, const ActivateEquipInfo& info) {
        if (!g_Players.IsValidShipOwner(playerID, info.objectID)) return;
        CSrvGameObject* const obj = Server_LookupGameObject(info.objectID);
        if (obj == nullptr)
            return;
        if (obj->IsDestroyed())
            return;
        static_cast<IObjAffect*>(obj)->ToggleItem(&info.equipID, info.activate,
                                               (int)playerID);
    }

    // Slot 2: ActivateCruise -- retail .text:06cf09e0.
void IServerImpl::ActivateCruise(unsigned int playerID, const ActivateCruiseInfo& info) {
        if (!g_Players.IsValidShipOwner(playerID, info.objectID)) return;
        CSrvGameObject* const obj = Server_LookupGameObject(info.objectID);
        if (obj == nullptr)
            return;
        if (obj->IsDestroyed())
            return;
        static_cast<IObjAffect*>(obj)->ToggleCruise(info.activate, info.disruptCruise != 0,
                                               (int)playerID);
    }

    // Slot 3: ActivateThrusters -- retail .text:06cf0a40.
void IServerImpl::ActivateThrusters(unsigned int playerID, const ActivateThrustersInfo& info) {
        if (!g_Players.IsValidShipOwner(playerID, info.objectID)) return;
        CSrvGameObject* const obj = Server_LookupGameObject(info.objectID);
        if (obj == nullptr)
            return;
        if (obj->IsDestroyed())
            return;
        static_cast<IObjAffect*>(obj)->ToggleThrusters(info.activate, (int)playerID);
    }

    // Slot 6: GoTradelane -- retail .text:06cf0a90. The ship id is read from the raw slot
    // with no PlayerDB::is_valid; the SYSTEM out is tested, not the object. Controller event
    // 0x16 and SendCommonGoTradeLane are StarSystem::NotifyGoTradelane's (FUN_06d0df40) work.
void IServerImpl::GoTradelane(unsigned int playerID, const GoTradelaneInfo& info) {
        if (info.objectID != g_Players[playerID].m_ShipObjectID) return;
        CSrvGameObject* obj = nullptr;
        CStarSystem* sys = nullptr;
        if (!Server_FindObject(info.objectID, obj, sys))
            return;
        if (sys == nullptr)
            return;
        sys->NotifyGoTradelane(info.objectID, info.tradelaneRing1, info.tradelaneRing2,
                                 info.midLane, 0.0f);
    }

    // Slot 7: StopTradelane -- retail .text:06cf0af0; as GoTradelane, ending in
    // StarSystem::NotifyStopTradelane (FUN_06d0e120).
void IServerImpl::StopTradelane(unsigned int sessionID, unsigned int shipID, unsigned int tradelaneRing1, unsigned int tradelaneRing2) {
        if (shipID != g_Players[sessionID].m_ShipObjectID) return;
        CSrvGameObject* obj = nullptr;
        CStarSystem* sys = nullptr;
        if (!Server_FindObject(shipID, obj, sys))
            return;
        if (sys == nullptr)
            return;
        sys->NotifyStopTradelane(shipID, tradelaneRing1, tradelaneRing2);
    }

    // Slot 5: TractorObjects -- retail .text:06cf0b50. The loop count is signed; missing
    // targets are skipped.
void IServerImpl::TractorObjects(unsigned int playerID, const TractorObjectsInfo& info) {
        if (!g_Players.IsValidShipOwner(playerID, info.objectID)) return;
        CSrvGameObject* const obj = Server_LookupGameObject(info.objectID);
        if (obj == nullptr)
            return;
        if (obj->IsDestroyed())
            return;
        std::vector<IObjRW*> targets;
        int const count = (int)info.targetIDs.size();
        for (int index = 0; index < count; ++index)
        {
            IObjRW* const target = Server_LookupGameObject(info.targetIDs[index]);
            if (target == nullptr)
                continue;
            targets.push_back(target);
        }
        static_cast<IObjAffect*>(obj)->TractorAll(&info.tractorEquipID, targets,
                                               (int)playerID);
    }

    // Slot 4: SetTarget -- retail .text:06cf0c70. A missing target is passed on as null.
void IServerImpl::SetTarget(unsigned int playerID, const SetTargetInfo& info) {
        if (!g_Players.IsValidShipOwner(playerID, info.objectID)) return;
        CSrvGameObject* const obj = Server_LookupGameObject(info.objectID);
        if (obj == nullptr)
            return;
        if (obj->IsDestroyed())
            return;
        IObjAffect* const affect = static_cast<IObjAffect*>(obj);
        if (info.subObjID == SUBOBJ_ID_NONE)
        {
            IObjRW* const target = Server_LookupGameObject(info.targetObjectID);
            affect->SetTarget(target, info.targetSubObjID, (int)playerID);
            return;
        }
        IObjRW* const target = Server_LookupGameObject(info.targetObjectID);
        affect->SetGunTarget(&info.subObjID, target, info.targetSubObjID,
                        (int)playerID);
    }

    // Slot 8: JettisonCargo -- retail .text:06cf0d50.
void IServerImpl::JettisonCargo(unsigned int playerID, const JettisonCargoInfo& info) {
        if (!g_Players.IsValidShipOwner(playerID, info.objectID)) return;
        CSrvGameObject* const obj = Server_LookupGameObject(info.objectID);
        if (obj == nullptr)
            return;
        if (obj->IsDestroyed())
            return;
        g_Players[playerID].TerminateTrade();
        static_cast<IObjAffect*>(obj)->JettisonCargo(info.itemID, (int)info.count,
                                               (int)playerID);
    }

    // Slots 0..8 -- the object-command handlers. Each opens with FUN_06d006c0
    // (Server_FindObject, server_gameobject.h): found flag, the IObjRW and its owning
    // StarSystem. Handlers that only keep the object use Server_LookupGameObject (null ==
    // not found); the ones that test the SYSTEM out call Server_FindObject itself (for an
    // in-transit object that out is 0, not m_OwnerSystem). The IObjAffect sub-object is at
    // obj + 4; its slots are declared in common_iface.h. None of these sends a
    // pub::Controller message.
    // Retail acts on whatever object a client names; the port carries a plain ship command out
    // only for the sender's own ship (PlayerDB::is_valid_ship_owner) and ignores it otherwise.

    // Slot 0: FireWeapon -- retail .text:06cf0dc0. FUN_06d50af0 is TerminateTrade.
void IServerImpl::FireWeapon(unsigned int playerID, const FireWeaponInfo& info) {
        if (!g_Players.IsValidShipOwner(playerID, info.objectID)) return;
        CSrvGameObject* const obj = Server_LookupGameObject(info.objectID);
        if (obj == nullptr)
            return;
        if (obj->IsDestroyed())
            return;
        g_Players[playerID].TerminateTrade();
        static_cast<IObjAffect*>(obj)->FireWeapons(info.hardpoints.data(),
                                               (unsigned)info.hardpoints.size(),
                                               &info.targetPos, (int)playerID);
    }

// True when Text has the shape of the weapon-group block a stock client sends
// (FWeaponGroups::SendToServer, freelancer.exe 004f5c20): zero or more lines
// "wg = <int>, <hardpoint>\n", each at most 0x1ee characters before its '\n' (the client's own
// 0x1f0-byte line buffer), then one empty line. A hardpoint name may hold any byte but the
// control characters below 0x20 and 0x7f. Such a text puts only `wg` keys into the character
// file.
static bool Server_IsWeaponGroupText(const char* text)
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

    // SetWeaponGroup -- retail .text:06cf0e40.
void IServerImpl::SetWeaponGroup(unsigned int sessionID, unsigned char* data, int size) {
        unsigned int maxPlayers = PlayerDB_GetMaxPlayers();
        if (sessionID == 0 || (sessionID - 1) >= maxPlayers) return;
        PlayerSlot* p = GetPlayerBySession(sessionID);
        if (!p) return;
        // FUN_06d504f0 is the inlined string assign on player+0x380: strlen of the whole
        // buffer, no bound from `size` and no null check on `data`, as in retail. Retail stores
        // any text, which the save writes into the [Player] section as it is; the port keeps
        // the old groups unless the text has the stock shape.
        (void)size;
        if (!Server_IsWeaponGroupText(reinterpret_cast<const char*>(data)))
            return;
        p->m_WeaponGroupName = reinterpret_cast<const char*>(data);
    }

    // SetVisitedState -- retail .text:06cf0e90: a signed count, then 5-byte records into
    // FUN_06d508a0. No `data` null test.
void IServerImpl::SetVisitedState(unsigned int sessionID, unsigned char* data, int dataLen) {
        if (!g_Players.IsValid(sessionID)) return;
        PlayerSlot* p = &g_Players[sessionID];

        // Retail reads the count and its records without looking at data_len; the port refuses a
        // block shorter than its count says.
        if (dataLen < 4) return;
        int count = *(int*)data;
        if (count < 0 || count > (dataLen - 4) / 5) return;
        unsigned char* ptr = data + 4;
        for (int i = 0; i < count; i++) {
            unsigned int systemID = *(unsigned int*)ptr;
            unsigned char visitFlags = ptr[4];
            ptr += 5;
            // FUN_06d508a0: OR the flags into the visited MAP at +0x3a0 (PlayerData::m_VisitMap),
            // not the pending queue at +0x3b8 (see server_playerdata.h).
            std::map<unsigned int, unsigned char>::iterator existing =
                p->m_VisitMap.find(systemID);
            if (existing != p->m_VisitMap.end()) {
                existing->second = (unsigned char)(existing->second | visitFlags);
            } else {
                p->m_VisitMap[systemID] = visitFlags;
            }
        }
    }

    // RequestBestPath -- retail .text:06cf0f00: packs nine fields from the buffer, message
    // 0x31. No test on `data`.
void IServerImpl::RequestBestPath(unsigned int sessionID, unsigned char* data, int dataLen) {
        unsigned int maxPlayers = PlayerDB_GetMaxPlayers();
        if (sessionID == 0 || (sessionID - 1) >= maxPlayers) return;
        PlayerSlot* p = GetPlayerBySession(sessionID);
        if (!p) return;
        // Retail reads the fields up to +0x33 without looking at data_len; the port refuses a
        // block shorter than the client's 0x34-byte request.
        if (dataLen < 0x34) return;

        // Retail's field order.
        unsigned int msgData[10];
        msgData[0] = sessionID;
        msgData[1] = *(unsigned int*)(data + 0x00);
        msgData[2] = *(unsigned int*)(data + 0x1c);
        msgData[3] = *(unsigned int*)(data + 0x0c);
        msgData[4] = *(unsigned int*)(data + 0x10);
        msgData[5] = *(unsigned int*)(data + 0x14);
        msgData[6] = *(unsigned int*)(data + 0x20);
        msgData[7] = *(unsigned int*)(data + 0x24);
        msgData[8] = *(unsigned int*)(data + 0x28);
        msgData[9] = *(unsigned int*)(data + 0x30);
        Server_ControllerDispatch(0, pub::Controller::Message::REQUEST_BEST_PATH, msgData);
    }

    // RequestPlayerStats — retail 0x10fa0: validates player, sends message 0x33
void IServerImpl::RequestPlayerStats(unsigned int sessionID, unsigned char* data, int dataLen) {
        unsigned int maxPlayers = PlayerDB_GetMaxPlayers();
        if (sessionID == 0 || (sessionID - 1) >= maxPlayers) return;
        (void)data; (void)dataLen;
        PlayerSlot* p = GetPlayerBySession(sessionID);
        if (!p) return;
        Server_ControllerDispatch(0, pub::Controller::Message::REQUEST_PLAYER_STATS, &sessionID);
    }

    // PopUpDialog -- retail .text:06cf0ff0, unconditional; message 0x30.
void IServerImpl::PopUpDialog(unsigned int sessionID, unsigned int buttons) {
        unsigned int msgData[2] = { sessionID, buttons };
        Server_ControllerDispatch(0, pub::Controller::Message::POP_UP_DIALOG, msgData);
    }

    // RequestGroupPositions -- retail .text:06cf1020, ordinal 380. The reply buffer is a
    // count of the OTHER members followed by one GroupPositionEntry each, sent through
    // IClient slot 96 (FLPACKET_COMMON_REQUEST_GROUP_POSITIONS). The buffer is
    // handed over: rpclocal's sender (0x06d8b7a0) marks the packet as owning it. The
    // request payload (data/size) is not read.
void IServerImpl::RequestGroupPositions(unsigned int sessionID, unsigned char* data, int size) {
        (void)data; (void)size;
        unsigned int maxPlayers = PlayerDB_GetMaxPlayers();
        if (sessionID == 0 || (sessionID - 1) >= maxPlayers) return;
        PlayerSlot* p = GetPlayerBySession(sessionID);
        if (!p) return;

        CPlayerGroup* group = p->m_GroupPtr;
        if (!group) {
            // A bare 4-byte block holding 0, handed over as above.
            unsigned int* empty = static_cast<unsigned int*>(::operator new(4));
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
            // Retail indexes Players[member] directly, no logged-in test.
            PlayerSlot* member = &g_Players[memberID];
            entry->systemID = member->m_SystemID;
            entry->repVibe = (unsigned int)member->m_RepVibe;
            if (member->m_ShipObjectID != 0) {
                entry->baseID = 0;
                // No null test on the system lookup.
                CStarSystem* const memberSystem = SysDB_LookupSystem(entry->systemID);
                CSrvGameObject* const memberShip =
                    memberSystem->FindObject(member->m_ShipObjectID, OBJ_SHIP_MASK);
                if (memberShip == nullptr) {
                    entry->position = {0.0f, 0.0f, 0.0f};
                } else {
                    entry->position = memberShip->GetPosition();
                }
            } else {
                // Only baseID is written; position stays as operator new left it.
                entry->baseID = member->m_CurrentBase;
            }
            ++entry;
        }

        g_ClientInterface->SendCommonRequestGroupPositions(sessionID, buf, bufSize);
    }

namespace {
// The widest text the save writer (Server_FormatMissionLogEntry, retail FUN_06d4cc20) makes of
// an entry's header ("%u, %u": mad-lib id, node count) and of one node (", %u, %u, %u": value,
// tag, flags), and the line it writes into (FUN_06d4ccd0's 0x1000-byte stack buffer).
const unsigned int LOG_ENTRY_HEADER_TEXT = 10 + 2 + 5;
const unsigned int LOG_NODE_TEXT = 2 + 10 + 2 + 5 + 2 + 3;
const unsigned int LOG_LINE_SIZE = 0x1000;
// The nesting Common's ExtractMissionLogData admits (FMT_STR_FLAT_MAX_DEPTH).
const unsigned int LOG_ENTRY_MAX_DEPTH = 16;

// Walks one flattened FmtStr (FmtStr::flatten, Common 0630df60: {mad-lib id dword, node count
// word}, then per node a {tag word, flags byte} header and a 4-byte value, the 0x14-byte
// nav-marker block for tag 0x4e, or for tag 0x21 a nested flattened FmtStr) within Size bytes.
// Returns the bytes it takes, or 0 when it does not fit, nests deeper than Depth, holds a nav
// marker in multiplayer (the save writer would store its pointer), or would format to more
// than the save writer's line holds; Text carries the formatted length.
unsigned int Server_MissionLogEntrySize(const unsigned char* data, unsigned int size,
                                        unsigned int& text, unsigned int depth)
{
    if (size < 6)
        return 0;
    unsigned short nodeCount;
    memcpy(&nodeCount, data + 4, sizeof(nodeCount));
    text += LOG_ENTRY_HEADER_TEXT;
    unsigned int used = 6;
    for (unsigned int index = 0; index < nodeCount; ++index) {
        if (size - used < 3)
            return 0;
        unsigned short tag;
        memcpy(&tag, data + used, sizeof(tag));
        used += 3;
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
            if (size - used < 4)
                return 0;
            used += 4;
        }
    }
    return text < LOG_LINE_SIZE ? used : 0;
}
}

    // SetMissionLog -- retail .text:06cf11c0: the player validation plus FUN_06d505a0 on the
    // std::list<FmtStr> at +0x390; no controller message, no check on data/data_len in retail.
    // Op 0 clears the log; op 1 reads a signed count of entries and inserts each BEFORE
    // begin() (push_front); any other op does nothing.
void IServerImpl::SetMissionLog(unsigned int sessionID, unsigned char* data, int dataLen) {
        unsigned int maxPlayers = PlayerDB_GetMaxPlayers();
        if (sessionID == 0 || (sessionID - 1) >= maxPlayers) return;
        PlayerSlot* p = GetPlayerBySession(sessionID);
        if (!p) return;

        // Retail reads the two header dwords and the entries without looking at data_len. The
        // port refuses the request when they do not fit in data_len, an entry nests deeper than
        // Common's reader admits, holds a nav marker in multiplayer, or would not fit the save
        // writer's line.
        if (dataLen < 8) return;
        int* const ops = reinterpret_cast<int*>(data);
        if (ops[0] == 1) {
            unsigned int left = (unsigned int)dataLen - 8;
            unsigned char const* walk = data + 8;
            for (int count = ops[1]; count > 0; --count) {
                unsigned int text = 0;
                unsigned int const used =
                    Server_MissionLogEntrySize(walk, left, text, LOG_ENTRY_MAX_DEPTH);
                if (used == 0) return;
                walk += used;
                left -= used;
            }
        }
        if (ops[0] == 0) {
            p->m_MissionLog.clear();
        } else if (ops[0] == 1) {
            dataLen -= 8;
            int count = ops[1];
            unsigned char* cursor = data + 8;
            for (; count > 0; --count) {
                FmtStr entry;
                ExtractMissionLogData(&entry, cursor, dataLen);
                p->m_MissionLog.push_front(entry);
            }
        }
    }

    // SetInterfaceState -- retail .text:06cf1210: FUN_06d50730 stores *data into +0x39C.
    // Nothing tests `data`.
void IServerImpl::SetInterfaceState(unsigned int sessionID, unsigned char* data, int dataLen) {
        if (!g_Players.IsValid(sessionID)) return;
        // Retail reads the dword without looking at data_len; the port refuses a shorter block.
        if (dataLen < 4) return;
        g_Players[sessionID].m_InterfaceState = *(unsigned int*)data;
    }

    // RequestRankLevel -- retail .text:06cf1260: IClient slot 99
    // (FLPACKET_COMMON_REQUEST_RANK_LEVEL) with a 4-byte block holding m_RankLevel (+0x284,
    // FUN_06d4ec00) in single player, else 0xffffffff. The block is handed over: rpclocal's
    // sender (0x06d8b890) marks the packet as owning it.
void IServerImpl::RequestRankLevel(unsigned int sessionID, unsigned char* data, int dataLen) {
        unsigned int maxPlayers = PlayerDB_GetMaxPlayers();
        if (sessionID == 0 || (sessionID - 1) >= maxPlayers) return;
        PlayerSlot* p = GetPlayerBySession(sessionID);
        if (!p) return;
        unsigned int* const rankBlock = static_cast<unsigned int*>(::operator new(4));
        if (SinglePlayer()) {
            *rankBlock = p->m_RankLevel;
        } else {
            *rankBlock = 0xFFFFFFFF;
        }
        g_ClientInterface->SendCommonRequestRankLevel(
            sessionID, reinterpret_cast<unsigned char*>(rankBlock), 4);
    }

    // SPScanCargo -- retail .text:06cf12e0: no branch; retail never reads the session; message 3
    // with a TWO-dword payload.
void IServerImpl::SPScanCargo(const unsigned int& scannerID, const unsigned int& targetID,
                     unsigned int sessionID) {
        if (!g_Players.IsValidShipOwner(sessionID, scannerID)) return;
        unsigned int msgData[2] = { scannerID, targetID };
        Server_ControllerDispatch(0, pub::Controller::Message::CARGO_SCANNED, msgData);
    }

    // SPRequestUseItem -- retail .text:06cf1310; no session test in retail. Trade is terminated
    // only when UseItem returns 0.
void IServerImpl::SPRequestUseItem(const SPUseItem& info, unsigned int sessionID) {
        if (!g_Players.IsValidShipOwner(sessionID, info.objectID)) return;
        CSrvGameObject* const obj = Server_LookupGameObject(info.objectID);
        if (obj == nullptr)
            return;
        if (obj->IsDestroyed())
            return;
        if (static_cast<IObjAffect*>(obj)->UseItem(info.itemID, info.count,
                                                   (int)sessionID) != 0)
            return;
        g_Players[sessionID].TerminateTrade();
    }

    // SPRequestInvincibility -- retail .text:06cf1380. Raw (unmasked) ship id compare.
    // Turning invincibility on is honoured only for reason 2 (the ship is in some dockable
    // solar's dock queue, FUN_06d0cd60 / FUN_06ce7c50) or reason 5. The record's pad bytes
    // (+6/+7) are never written by retail; the port zeroes them (safety fix, deviations.md
    // "indeterminate stack bytes are written as zeros").
void IServerImpl::SPRequestInvincibility(unsigned int shipID, unsigned char invincible,
                                InvincibilityReason reason, unsigned int sessionID) {
        PlayerSlot* p = GetPlayerBySession(sessionID);
        if (!p) return;
        if (p->m_ShipObjectID != shipID) return;

        Invincibility cmd = {};
        cmd.type = (unsigned int)reason;
        cmd.fromPlayers = invincible;
        cmd.protect = invincible;
        if (!invincible)
        {
            cmd.maxHPLoss = 1.0f;
        }
        else
        {
            cmd.maxHPLoss = 0.0f;
            int const reasonValue = (int)reason;
            if (reasonValue == 2)
            {
                CStarSystem* const system = SysDB_LookupSystem(p->m_SystemID);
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
            else if (reasonValue != 5)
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

    // SetManeuver -- retail .text:06cf1540. The behavior manager's slot 0 (Common
    // LAB_062d3f90) gets the event {2, &info}. Every early out skips the single-player
    // message as well.
void IServerImpl::SetManeuver(unsigned int sessionID, const SetManeuverInfo& info) {
        if (!g_Players.IsValidShipOwner(sessionID, info.shipFrom)) return;
        CSrvGameObject* obj = nullptr;
        CStarSystem* system = nullptr;
        if (!Server_FindObject(info.objectID, obj, system)) return;
        if (obj == nullptr) return;
        CObject* const raw = obj->m_Object;
        if (raw == nullptr) return;
        if (!IsObjectClass(raw, CObject::CLASS_EQ_OBJ)) return;
        IBehaviorManager* const manager =
            static_cast<CEqObj*>(raw)->GetBehaviorInterface();
        if (manager != nullptr) {
            BehaviorManagerEvent event;
            event.type = BehaviorManagerEvent::EVENT_SET_MANEUVER;
            event.data = const_cast<SetManeuverInfo*>(&info);
            manager->OnEvent(&event);
        }
        if (!SinglePlayer())
            return;
        unsigned int msgData[3];
        msgData[0] = sessionID;
        msgData[1] = info.objectID;
        msgData[2] = info.flag;
        Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_MANEUVER, msgData);
    }

    // Slot 91: Dock -- retail .text:06cf15f0, ?Dock@IServerImpl@@UAEXABI0@Z. rpclocal
    // serializes *BaseId only, so the session is the second argument.
    // pub::Player::ForceLand is the other caller. The base is entered later, by the
    // client's own BaseEnter after FLPACKET_SERVER_LAND.
void IServerImpl::Dock(const unsigned int& baseID, const unsigned int& sessionID) {
        // No validation of sid. The system out-parameter is used below without a null test
        // (an in-transit ship leaves it 0, as in retail).
        PlayerData& slot = g_Players[sessionID];
        CSrvGameObject* shipObj = nullptr;
        CStarSystem* system = nullptr;
        if (!Server_FindObject(slot.m_ShipObjectID, shipObj, system)) return;

        Universe::IBase const* const base = Universe::GetBase(baseID);
        if (base == nullptr) return;

        // FUN_06d0d370. Retail's land flag is the caller's own param_2 slot, overwritten
        // with 1.
        bool const land = true;
        system->QueueDock(shipObj, nullptr, &baseID, &land);

        // A base in the player's current system is landed by the next regular update.
        if (base->m_SystemID == slot.m_SystemID) return;

        // Otherwise update the ship's system right now with 0.2f: the dock queue is
        // processed, the LAND goes out and the player leaves that system.
        system->Update(0.2f);

        g_Players[sessionID].FlushPendingVisits();   // FUN_06d4b450

        unsigned int leaveEvent[3];
        leaveEvent[0] = system->m_SystemInfo->m_NicknameID;
        leaveEvent[1] = base->m_SystemID;
        leaveEvent[2] = sessionID;
        Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_EXIT, leaveEvent);

        g_Players[sessionID].m_SystemID = leaveEvent[1];

        unsigned int enterEvent[7];
        enterEvent[0] = leaveEvent[1];
        enterEvent[1] = system->m_SystemInfo->m_NicknameID;
        enterEvent[2] = sessionID;
        enterEvent[3] = 0;
        enterEvent[4] = 0;
        enterEvent[5] = 0;
        enterEvent[6] = 0;
        Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_ENTER, enterEvent);
    }

    // Trade system. The offers are Common.dll's CPlayerTradeOffer (common_tradeoffer.h,
    // retail sizeof 0x24). Server.dll imports its ctor/dtor and setters and reads +8 / +0xc /
    // +0x10 / +0x1c / +0x20 inline; the port uses the exported accessors. No null test on
    // the IClient pointer anywhere in the family.

    // Slot 79: InitiateTrade -- retail .text:06cf1780. Only the TARGET is validated; a live
    // offer on the source is terminated and execution falls through. Retail stamps Server's
    // own copy of the offer vtable (.rdata:06d65f80, deleting dtor FUN_06cf1970). Retail
    // writes neither side's m_TradeRequestPartner here.
void IServerImpl::InitiateTrade(unsigned int sessionID, unsigned int targetID) {
        PlayerSlot* const target = GetPlayerBySession(targetID);
        if (!target) {
            TerminateTrade(sessionID, 2);
            return;
        }
        if (target->m_TradeRequestPartner != sessionID) {
            TerminateTrade(sessionID, 2);
            return;
        }
        if (sessionID == targetID) {
            TerminateTrade(sessionID, 2);
            return;
        }

        PlayerSlot* const p = &g_Players[sessionID];            // raw
        if (p->m_TradeOffer != nullptr)
            TerminateTrade(sessionID, 4);                     // falls through

        if (target->m_TradeOffer != nullptr) {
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

        g_Players[sessionID].m_TradeOffer = sourceOffer;
        g_Players[targetID].m_TradeOffer = targetOffer;

        StopTradeRequest(targetID);

        g_ClientInterface->SendCommonPlayerTradeInitiateTrade(sessionID, g_Players[targetID].m_ShipObjectID);
        g_ClientInterface->SendCommonPlayerTradeInitiateTrade(targetID, g_Players[sessionID].m_ShipObjectID);
    }

    // Slot 80: TerminateTrade -- retail .text:06cf1990. The partner slot is indexed raw;
    // the requester is always notified, offer or not.
void IServerImpl::TerminateTrade(unsigned int sessionID, int reason) {
        PlayerSlot* const p = GetPlayerBySession(sessionID);
        if (!p) return;

        CPlayerTradeOffer* const offer = p->m_TradeOffer;
        if (offer != nullptr) {
            unsigned int const partnerID = offer->GetTargetPlayerID();
            p->m_TradeOffer = nullptr;
            CPlayerTradeOffer* const partnerOffer = offer->GetTargetOffer();
            if (partnerID != 0 && partnerOffer != nullptr) {
                g_Players[partnerID].m_TradeOffer = nullptr;
                delete partnerOffer;
                g_ClientInterface->SendCommonPlayerTradeTerminateTrade(partnerID, reason);
            }
            delete offer;
        }

        g_ClientInterface->SendCommonPlayerTradeTerminateTrade(sessionID, reason);
    }

    // Slot 81: AcceptTrade -- retail .text:06cf1a40. The partner slot is indexed raw from
    // the offer and the partner's offer is used with NO null test. Money is compared
    // unsigned; each offer's items are matched against a COPY of the giver's cargo; free hold
    // is computed per side through ftol and a negative result ends the trade (reason 5). The
    // cash exchange is unconditional. sync_cargo is called on both narrowed ships, and the
    // system from the own ship's lookup is used, all without null tests.
    // FUN_06d4f460 = PlayerData::GetCash, FUN_06d4f4e0 = PlayerData::AdjustCash,
    // FUN_06d4f260 = PlayerData::RemoveCargo, FUN_06d4f230 = PlayerData::AddEquipment with
    // the cargo-bay hardpoint, FUN_06d0b110 = StarSystem::SendRemoteCargoUpdate.
void IServerImpl::AcceptTrade(unsigned int sessionID, bool accepted) {
        PlayerSlot* const p = GetPlayerBySession(sessionID);
        if (!p) return;
        CPlayerTradeOffer* const offer = p->m_TradeOffer;
        if (offer == nullptr) return;

        offer->SetAccepted(accepted);

        unsigned int const partnerID = offer->GetTargetPlayerID();
        PlayerSlot& own = g_Players[sessionID];
        PlayerSlot& partner = g_Players[partnerID];                                 // raw
        g_ClientInterface->SendCommonPlayerTradeAcceptTrade(partnerID, own.m_ShipObjectID, accepted);

        CPlayerTradeOffer* const partnerOffer = partner.m_TradeOffer;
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
        if (!Server_FindObject(own.m_ShipObjectID, ownObj, lookupSystem))
            ownObj = nullptr;
        if (!Server_FindObject(partner.m_ShipObjectID, partnerObj, lookupSystem))
            partnerObj = nullptr;

        CShip* ownShip = nullptr;
        CBase* const ownBase = ownObj;
        if (ownBase != nullptr) {
            CObject* const cobj = ownBase->m_Object;
            if (cobj != nullptr && IsObjectClass(cobj, CObject::CLASS_SHIP))
                ownShip = static_cast<CShip*>(cobj);
        }
        CShip* partnerShip = nullptr;
        CBase* const partnerBase = partnerObj;
        if (partnerBase != nullptr) {
            CObject* const cobj = partnerBase->m_Object;
            if (cobj != nullptr && IsObjectClass(cobj, CObject::CLASS_SHIP))
                partnerShip = static_cast<CShip*>(cobj);
        }

        std::list<EquipDesc> const& ownItems = offer->GetList().m_Items;
        std::list<EquipDesc> const& partnerItems = partnerOffer->GetList().m_Items;
        std::list<EquipDesc>::const_iterator it;

        EquipDescList ownCargo(own.m_Equipment);
        for (it = ownItems.begin(); it != ownItems.end(); ++it) {
            EquipDesc const* const hit = ownCargo.FindMatchingCargo(it->m_ArchID, it->m_Count, it->m_Health);
            if (hit == nullptr) {
                TerminateTrade(sessionID, 3);
                return;
            }
            ownCargo.RemoveEquipmentItem(hit->m_ID, it->m_Count);
        }

        EquipDescList partnerCargo(partner.m_Equipment);
        for (it = partnerItems.begin(); it != partnerItems.end(); ++it) {
            EquipDesc const* const hit = partnerCargo.FindMatchingCargo(it->m_ArchID, it->m_Count, it->m_Health);
            if (hit == nullptr) {
                TerminateTrade(sessionID, 3);
                return;
            }
            partnerCargo.RemoveEquipmentItem(hit->m_ID, it->m_Count);
        }

        // The x87 difference is taken in double: both operands are floats, so the
        // subtraction is exact before ftol truncates it.
        int const ownOfferVolume = (int)offer->GetList().GetCargoSpaceOccupied();
        int const partnerOfferVolume = (int)partnerOffer->GetList().GetCargoSpaceOccupied();
        // Retail reads both hulls and, further on, both ships without a test (06cf1d38,
        // 06cf1eaf); the port ends the trade (reason 3, as for cargo that does not match) when a
        // side has no hull or no ship in space.
        Archetype::CShipArchetype* const ownShipArch = Archetype::GetShip(own.m_ShipArchetype);
        if (ownShipArch == nullptr) {
            TerminateTrade(sessionID, 3);
            return;
        }
        float const ownHold = (float)(int)ownShipArch->m_HoldSize;
        int const ownFree = (int)((double)ownHold -
                                             (double)own.m_Equipment.GetCargoSpaceOccupied())
                            - partnerOfferVolume + ownOfferVolume;
        Archetype::CShipArchetype* const partnerShipArch = Archetype::GetShip(partner.m_ShipArchetype);
        if (partnerShipArch == nullptr) {
            TerminateTrade(sessionID, 3);
            return;
        }
        float const partnerHold = (float)(int)partnerShipArch->m_HoldSize;
        int const partnerFree = (int)((double)partnerHold -
                                                 (double)partner.m_Equipment.GetCargoSpaceOccupied())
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
            own.RemoveCargo(it->m_ArchID, it->m_Count, it->m_Health, true);
            partner.AddEquipment(it->m_ArchID, EquipDesc::CARGO_BAY_HP_NAME, it->m_Count,
                                  it->m_Health, /*m_Equipped*/false, /*bMission*/false,
                                  /*bNotify*/true);
        }
        for (it = partnerItems.begin(); it != partnerItems.end(); ++it) {
            partner.RemoveCargo(it->m_ArchID, it->m_Count, it->m_Health, true);
            own.AddEquipment(it->m_ArchID, EquipDesc::CARGO_BAY_HP_NAME, it->m_Count,
                              it->m_Health, /*m_Equipped*/false, /*bMission*/false,
                              /*bNotify*/true);
        }

        ownShip->SyncCargo(own.m_Equipment);
        partnerShip->SyncCargo(partner.m_Equipment);

        CSrvGameObject* scratchObj = nullptr;
        CStarSystem* shipSystem = nullptr;
        if (!Server_FindObject(ownShip->m_ID, scratchObj, shipSystem))
            shipSystem = nullptr;
        shipSystem->SendRemoteCargoUpdate(ownObj);
        shipSystem->SendRemoteCargoUpdate(partnerObj);

        TerminateTrade(sessionID, 1);
    }

    // Slot 82: SetTradeMoney -- retail .text:06cf2010. Any change clears both sides'
    // Accepted and is echoed to both players.
void IServerImpl::SetTradeMoney(unsigned int sessionID, unsigned long money) {
        PlayerSlot* const p = GetPlayerBySession(sessionID);
        if (!p) return;
        CPlayerTradeOffer* const offer = p->m_TradeOffer;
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
            sessionID, g_Players[sessionID].m_ShipObjectID, money);
        g_ClientInterface->SendCommonPlayerTradeSetTradeMoney(
            offer->GetTargetPlayerID(), g_Players[sessionID].m_ShipObjectID, money);
    }

    // Slot 83: AddTradeEquip -- retail .text:06cf20e0, as SetTradeMoney. The
    // add_equipment_item result is dropped.
void IServerImpl::AddTradeEquip(unsigned int sessionID, const EquipDesc& equip) {
        PlayerSlot* const p = GetPlayerBySession(sessionID);
        if (!p) return;
        CPlayerTradeOffer* const offer = p->m_TradeOffer;
        if (offer == nullptr) {
            TerminateTrade(sessionID, 2);
            return;
        }
        CPlayerTradeOffer* const partnerOffer = offer->GetTargetOffer();
        if (partnerOffer != nullptr)
            partnerOffer->SetAccepted(false);
        offer->GetList().AddEquipmentItem(equip, ArchIsCombinable(equip.m_ArchID));
        offer->SetAccepted(false);
        g_ClientInterface->SendCommonPlayerTradeAddTradeEquip(
            sessionID, g_Players[sessionID].m_ShipObjectID, equip);
        g_ClientInterface->SendCommonPlayerTradeAddTradeEquip(
            offer->GetTargetPlayerID(), g_Players[sessionID].m_ShipObjectID, equip);
    }

    // Slot 84: DelTradeEquip -- retail .text:06cf21c0, as AddTradeEquip.
void IServerImpl::DelTradeEquip(unsigned int sessionID, const EquipDesc& equip) {
        PlayerSlot* const p = GetPlayerBySession(sessionID);
        if (!p) return;
        CPlayerTradeOffer* const offer = p->m_TradeOffer;
        if (offer == nullptr) {
            TerminateTrade(sessionID, 2);
            return;
        }
        CPlayerTradeOffer* const partnerOffer = offer->GetTargetOffer();
        if (partnerOffer != nullptr)
            partnerOffer->SetAccepted(false);
        EquipDescList& list = offer->GetList();
        EquipDesc const* const hit = list.FindMatchingCargo(equip.m_ArchID, equip.m_Count, equip.m_Health);
        if (hit != nullptr)
            list.RemoveEquipmentItem(hit->m_ID, equip.m_Count);
        offer->SetAccepted(false);
        g_ClientInterface->SendCommonPlayerTradeDelTradeEquip(
            sessionID, g_Players[sessionID].m_ShipObjectID, equip);
        g_ClientInterface->SendCommonPlayerTradeDelTradeEquip(
            offer->GetTargetPlayerID(), g_Players[sessionID].m_ShipObjectID, equip);
    }

    // Slot 85: RequestTrade -- retail .text:06cf22c0. FUN_06d50920 is
    // PlayerData::SetTradeRequest. Retail's own body makes no IClient call.
void IServerImpl::RequestTrade(unsigned int sessionID, unsigned int targetID) {
        PlayerSlot* const p = GetPlayerBySession(sessionID);
        if (!p) return;
        PlayerSlot* const target = GetPlayerBySession(targetID);
        if (!target) return;
        if (g_Players[sessionID].m_TradeOffer != nullptr) return;
        if (g_Players[targetID].m_TradeRequestPartner == sessionID) {
            InitiateTrade(sessionID, targetID);
            return;
        }
        g_Players[sessionID].SetTradeRequest(targetID);
    }

    // Slot 86: StopTradeRequest -- retail .text:06cf2350. FUN_06d50a40(record, 1) is
    // PlayerData::CancelTradeRequest with the partner-list unlink on.
void IServerImpl::StopTradeRequest(unsigned int sessionID) {
        PlayerSlot* const p = GetPlayerBySession(sessionID);
        if (!p) return;
        g_ClientInterface->SendCommonPlayerTradeTerminateTrade(sessionID, 0);
        g_Players[sessionID].CancelTradeRequest(true);
    }

    // DumpPacketStats -- retail .text:06cf23b0: forwards to IClient slot 125, the same code as
    // rpclocal's ?DumpPacketStats@IServerImpl@@UAEXPBD@Z; the null test is retail's.
void IServerImpl::DumpPacketStats(const char* name) {
        if (g_ClientInterface) g_ClientInterface->DumpPacketStats(name);
    }
