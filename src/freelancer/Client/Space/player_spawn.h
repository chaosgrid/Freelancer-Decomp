// The player ship spawn and the space-connect prelude: the create-ship and launch handshake
// flags, the player's waypoint list and the mission offer answer state.
//
// The spawn builds the player's Ship game object (CClientShipGameobj, FUN_00543380) exactly as
// retail does: slot 90 create, CShip::init from the character-select globals, the ObjDB
// registration FUN_00540c30(Go, 1) and the BaseWatcher DAT_00679744 on it.
//
// Retail: freelancer.exe, player ship spawn FUN_0054b520 and space-connect prelude FUN_0054ab40.

#pragma once

#include "Common/INIReader.h" // Vector

struct CShip;
struct CWatchable;

class CClientShipGameobj;

// DAT_00672978 -- one of the player's 99 waypoint records (stride 0x18), counted by
// DAT_00673374. Layout straight from FUN_004c4780's stores; the two middle dwords are its
// second and third arguments. +0x0c is the waypoint's star system (the HUD compares it with
// the player's system, the nav map passes the current ISystem's id); +0x10 is the object the
// waypoint sits on, 0 for none (FUN_005416c0 lookup and the target command in the HUD).
struct PlayerWaypointRecord
{
    Vector pos;          // +0x00
    unsigned systemID;   // +0x0c
    unsigned objectID;   // +0x10
    int autoID;          // +0x14  largest id + 1 at insert time
};
static_assert(sizeof(PlayerWaypointRecord) == 0x18, "waypoint record 0x18");

int GetPlayerWaypointCountRetail();                    // FUN_004c4690
PlayerWaypointRecord* GetPlayerWaypointRetail(int index); // FUN_004c46a0 (null out of range)
void ResetPlayerWaypointsRetail();                     // FUN_004c46c0
void RemovePlayerWaypointRetail(int index);            // FUN_004c46e0
int GetPlayerWaypointMaxIDRetail();                    // FUN_004c4750
bool AddPlayerWaypointRetail(Vector const& pos, unsigned systemID, unsigned objectID); // FUN_004c4780
// FUN_004c4ea0 -- DAT_00673390, the third argument IClient slot 93 gives its last waypoint.
// Its only writer is FUN_004c4eb0 below.
unsigned GetPlayerWaypointTailTagRetail();
// FUN_004c4eb0 -- DAT_00673390 = Tag, and ask the server for a best path From -> To (IServer
// slot 72 RequestBestPath, 0x34 bytes: player vibe DAT_0061226c, 2, From, the player's system
// DAT_00673354, To, ToSystemId). Caller: the nav map's best-path button.
void RequestBestPathRetail(Vector const& from, Vector const& to, unsigned tag, unsigned toSystemID);

// The multiplayer group mission-offer answer. DAT_00673350 is the Gf ScriptSequence showing
// the offer (the sequence stores itself there when it asks a type-3 offer in multiplayer; its
// FUN_004557d0 closes the NN_OfferDialog and clears it). DAT_00673348 is non-zero once the
// server answered; DAT_0067334c is the connection id of the player whose answer it is.
struct GFScriptSequence;
void ResetMissionOfferAnswerRetail();                                       // FUN_004c55b0
void SetMissionOfferAnswerRetail(unsigned answered, unsigned acceptorID);   // IClient slot 114
unsigned GetMissionOfferAnsweredRetail();                                   // DAT_00673348
unsigned GetMissionOfferAcceptorIDRetail();                                 // DAT_0067334c
GFScriptSequence* GetMissionOfferSequenceRetail();                         // DAT_00673350
void SetMissionOfferSequenceRetail(GFScriptSequence* sequence);            // DAT_00673350

float GetPlayerShipHoldSizeRetail();    // retail FUN_004c4610 (0 if no ship archetype yet)
unsigned GetPlayerCharacterID();       // retail DAT_00673378
// IClient slot 61 (LAB_0053d920, REQUESTCREATESHIPRESP): DAT_00678b95 = 1, DAT_00678b94 = Result,
// DAT_00673378 = CharacterId. The waiter on +0x95 is FUN_0054ab40 (SpaceApp::Init).
void SetPlayerCreateShipResponse(unsigned char result, unsigned characterID);
// FUN_00548eb0 -- Id & 0x3fffffff non-zero and equal to DAT_00679774, the ship id the spawn
// stores. 13 call sites.
bool IsPlayerShipID(unsigned id);
// DAT_00679774 itself -- read directly by the system-switch step FUN_0054a940, which hands it
// to IServer::SystemSwitchOutComplete.
unsigned GetPlayerShipID();
unsigned GetPlayerConnectionID();        // retail DAT_00673344
// Writers of DAT_00673344 outside the spawn code: CLoginMgr::OnConnectResponse, the disconnect
// paths of FUN_005a8080 / 005a8260 / 005a8770 / 005a8840 (store 0) and IClient slot 17
// (store 0).
void SetPlayerConnectionID(unsigned id);
// The watched pointer of the BaseWatcher DAT_00679744: the player gameobj's Watchable
// (IObjRW+8), or null once that gameobj is gone. FUN_0054baf0 subtracts eight from it.
CWatchable* GetPlayerShipWatcher();
// The SpaceApp ctor's step on DAT_00679744: unhook it when it holds something.
void ClearPlayerShipWatcher();
// DAT_00678b96: cleared by the spawn before IServer::PlayerLaunch, set by the IClient launch
// handler, waited on by FUN_0054ab40.
void SetPlayerLaunchAcknowledged(bool acknowledged);
// The space init's side of DAT_00678b94 / 95 / 96 (FUN_0054ab40): both create-ship bytes cleared
// before IServer::RequestCreateShip, and the addresses of the two bytes FUN_005a89b0 waits on.
void ClearPlayerCreateShipResponse();
unsigned char* GetPlayerCreateShipAnsweredByte();
unsigned char* GetPlayerLaunchAcknowledgedByte();

CClientShipGameobj* SpawnPlayerShip();                   // FUN_0054b520
