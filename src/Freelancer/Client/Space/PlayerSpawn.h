// The player ship spawn and the space-connect prelude: the create-ship and launch handshake
// flags, the player's waypoint list and the mission offer answer state.
//
// The spawn builds the player's Ship game object (CClientShipGameobj) as the original does:
// Create, CShip::Init from the character-select globals, the ObjDB registration
// ClientObjDB_RegisterGameobj(go, true) and the player ship watcher on it.
//
// Retail: freelancer.exe, player ship spawn and space-connect prelude.

#pragma once

#include "Common/INIReader.h"

struct CShip;
struct CWatchable;

class CClientShipGameobj;

// One of the player's 99 waypoint records. SystemID is the waypoint's star system (the HUD
// compares it with the player's system, the nav map passes the current ISystem's id);
// ObjectID is the object the waypoint sits on, 0 for none (the ObjDB lookup and the target
// command in the HUD).
struct PlayerWaypointRecord
{
    Vector Pos;
    unsigned SystemID;
    unsigned ObjectID;
    int AutoID;          // largest id + 1 at insert time
};

int GetPlayerWaypointCount();
PlayerWaypointRecord* GetPlayerWaypoint(int index); // null out of range
void ResetPlayerWaypoints();
void RemovePlayerWaypoint(int index);
int GetPlayerWaypointMaxID();
bool AddPlayerWaypoint(Vector const& pos, unsigned systemID, unsigned objectID);
// The object id IClientImpl::SendCommonRequestBestPath gives its last waypoint. Its only
// writer is RequestPlayerBestPath below.
unsigned GetPlayerWaypointTailTag();
// Stores tag as the tail tag and asks the server for a best path from -> to
// (IServer::RequestBestPath, 0x34 bytes: the player vibe, 2, from, the player's system, to,
// toSystemID). Caller: the nav map's best-path button.
void RequestPlayerBestPath(Vector const& from, Vector const& to, unsigned tag, unsigned toSystemID);

// The multiplayer group mission-offer answer. The sequence is the GFScriptSequence showing the
// offer (the sequence stores itself there when it asks a type-3 offer in multiplayer; its
// OnMissionOfferAnswered closes the offer dialog and clears it). The answered value is non-zero
// once the server answered; the acceptor id is the connection id of the player whose answer it
// is.
struct GFScriptSequence;
void ResetMissionOfferAnswer();
void SetMissionOfferAnswer(unsigned answered, unsigned acceptorID);   // IClientImpl::SendServerMiscObjUpdateMission
unsigned GetMissionOfferAnswered();
unsigned GetMissionOfferAcceptorID();
GFScriptSequence* GetMissionOfferSequence();
void SetMissionOfferSequence(GFScriptSequence* sequence);

float GetPlayerShipHoldSize();    // 0 if no ship archetype yet
unsigned GetPlayerCharacterID();
// IClientImpl::SendServerRequestCreateShipResp (REQUESTCREATESHIPRESP): marks the answer
// arrived and stores result and characterID. The waiter on the answer is CSpaceApp::Init.
void SetPlayerCreateShipResponse(unsigned char result, unsigned characterID);
// id has a value bit set (FLIDMaker::ID_VALUE_MASK) and equals the ship id the spawn stores.
bool IsPlayerShipID(unsigned id);
// The ship id itself -- read directly by the system-switch step, which hands it to
// IServer::SystemSwitchOutComplete.
unsigned GetPlayerShipID();
unsigned GetPlayerConnectionID();
// Writers outside the spawn code: CLoginMgr::OnConnectResponse, the disconnect path in
// ServerConnect.cpp (store 0) and IClientImpl::DisconnectClient (store 0).
void SetPlayerConnectionID(unsigned id);
// The watched pointer of the player ship watcher: the player gameobj's watchable, or null once
// that gameobj is gone. GetPlayerObjRW turns it back into the IObjRW.
CWatchable* GetPlayerShipWatcher();
// The CSpaceApp ctor's step on the player ship watcher: unhook it when it holds something.
void ClearPlayerShipWatcher();
// Cleared by the spawn before IServer::PlayerLaunch, set by the IClient launch handler, waited
// on by the space init.
void SetPlayerLaunchAcknowledged(bool acknowledged);
// The space init's side of the create-ship and launch bytes: both create-ship bytes cleared
// before IServer::RequestCreateShip, and the addresses of the two bytes the wait loop waits on.
void ClearPlayerCreateShipResponse();
unsigned char* GetPlayerCreateShipAnsweredByte();
unsigned char* GetPlayerLaunchAcknowledgedByte();

CClientShipGameobj* SpawnPlayerShip();
