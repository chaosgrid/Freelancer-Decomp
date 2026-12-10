// The player ship spawn, the space-connect prelude state, the player's waypoint list and the
// mission offer answer state.
//
// The declarations are in PlayerSpawn.h.
//
// Retail: freelancer.exe, the player ship spawn and space-connect prelude.

#include "PlayerSpawn.h"
#include "Space/Objects/ClientObjDB.h"

#include "Core/Player.h"
#include "Common/CliArch.h"
#include "Space/Effects/ClientFuse.h"
#include "Space/Objects/ClientShipGameobj.h"
#include "Space/HUD/HUD_Waypoint.h"
#include "Interface/LoadingScreen.h"
#include "Common/Graphics/EngineLight.h"
#include "Common/Archetype.h"
#include "Common/Object.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/Reputation.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Common/CmnMisc.h"
#include "Common/Universe.h"
#include "Space/Effects/GateTunnel.h"
#include "Network/LoginMgr.h"
#include "Interface/KeyMap.h"
#include "Common/Audio/ClientSoundArch.h"
#include "NeuroNet/NNModal.h"
#include "Network/ServerConnect.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/Environment/StarSys.h"

#include <cstddef>
#include <list>
#include <new>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

// Helpers local to this file.
namespace
{
    // Globals touched by the spawn and the space-connect prelude.
    // The ship archetype lives in Player.cpp.
    static unsigned g_PlayerCharacterID = 0;
    static unsigned g_PlayerConnectionID = 0;
    static unsigned g_PlayerShipCharMirror = 0;
    // The BaseWatcher on the player's Ship gameobj. SpawnPlayerShip points it at the gameobj it
    // builds; GetPlayerObjRW turns the watched pointer back into the IObjRW.
    static BaseWatcher g_PlayerShipWatcher;
    // See PlayerSpawn.h. A byte, because the wait takes it by address.
    static unsigned char g_PlayerLaunchAcknowledged = 0;

    // The player's 99 waypoint records and the count.
    static const int MAX_PLAYER_WAYPOINTS = 0x63;
    static PlayerWaypointRecord g_PlayerWaypoints[MAX_PLAYER_WAYPOINTS] = {};
    static int g_PlayerWaypointCount = 0;
    // Read by GetPlayerWaypointTailTag, written only by RequestPlayerBestPath.
    static unsigned g_PlayerWaypointTailTag = 0;

    // The multiplayer group mission-offer answer (PlayerSpawn.h).
    static unsigned g_MissionOfferAnswered = 0;
    static unsigned g_MissionOfferAcceptorID = 0;
    static GFScriptSequence* g_MissionOfferSequence = nullptr;
} // namespace

// Retail: 0x004c4690
int GetPlayerWaypointCount()
{
    return g_PlayerWaypointCount;
}

// Retail: 0x004c46a0
PlayerWaypointRecord* GetPlayerWaypoint(int index)
{
    // Signed compares.
    if (index < 0 || index >= g_PlayerWaypointCount)
        return nullptr;
    return &g_PlayerWaypoints[index];
}

// Retail: 0x004c46c0
void ResetPlayerWaypoints()
{
    // Only a positive count is cleared and notified.
    if (g_PlayerWaypointCount > 0)
    {
        g_PlayerWaypointCount = 0;
        CHUD_Waypoint::OnPlayerWaypointsCleared();
    }
}

// Retail: 0x004c46e0
void RemovePlayerWaypoint(int index)
{
    if (index < 0 || index >= g_PlayerWaypointCount)
        return;
    g_PlayerWaypointCount = g_PlayerWaypointCount - 1;
    for (int slot = index; slot < g_PlayerWaypointCount; ++slot)
        g_PlayerWaypoints[slot] = g_PlayerWaypoints[slot + 1];
}

// Retail: 0x004c4750
int GetPlayerWaypointMaxID()
{
    // Signed compares.
    int maxID = 0;
    for (int slot = 0; slot < g_PlayerWaypointCount; ++slot)
    {
        if (g_PlayerWaypoints[slot].AutoID > maxID)
            maxID = g_PlayerWaypoints[slot].AutoID;
    }
    return maxID;
}

// Retail: 0x004c4ea0
unsigned GetPlayerWaypointTailTag()
{
    return g_PlayerWaypointTailTag;
}

// Retail: 0x004c4eb0
void RequestPlayerBestPath(Vector const& from, Vector const& to, unsigned tag, unsigned toSystemID)
{
    // The request through IServer::RequestBestPath. The bytes the request does not write are
    // zero (the original leaves them as stack garbage). The server
    // forwards the cookie, the from system, the from position, the to position and the to
    // system as the BestPathRequestMessage's clientCookie, fromSystemID, fromPosition,
    // toPosition and toSystemID; the cookie comes back in the reply header. The second dword
    // is not forwarded.
    g_PlayerWaypointTailTag = tag;
    unsigned char request[0x34];
    memset(request, 0, sizeof(request));
    unsigned const clientCookie = (unsigned)GetPlayerRepVibe();
    unsigned const field04 = 2;
    unsigned const fromSystemID = GetPlayerStarSystemID();
    memcpy(request + 0x00, &clientCookie, sizeof(clientCookie));
    memcpy(request + 0x04, &field04, sizeof(field04));
    memcpy(request + 0x0c, &from, sizeof(from));
    memcpy(request + 0x1c, &fromSystemID, sizeof(fromSystemID));
    memcpy(request + 0x20, &to, sizeof(to));
    memcpy(request + 0x30, &toSystemID, sizeof(toSystemID));
    g_Server->RequestBestPath(GetPlayerConnectionID(), request, 0x34);
}

// Retail: 0x004c55b0
void ResetMissionOfferAnswer()
{
    g_MissionOfferAnswered = 0;
    g_MissionOfferAcceptorID = 0;
    g_MissionOfferSequence = nullptr;
}

void SetMissionOfferAnswer(unsigned answered, unsigned acceptorID)
{
    // IClientImpl::SendServerMiscObjUpdateMission (inline in the original).
    g_MissionOfferAcceptorID = acceptorID;
    g_MissionOfferAnswered = answered;
}

unsigned GetMissionOfferAnswered()
{
    return g_MissionOfferAnswered;
}

unsigned GetMissionOfferAcceptorID()
{
    return g_MissionOfferAcceptorID;
}

GFScriptSequence* GetMissionOfferSequence()
{
    return g_MissionOfferSequence;
}

void SetMissionOfferSequence(GFScriptSequence* sequence)
{
    g_MissionOfferSequence = sequence;
}

// Retail: 0x004c4780
bool AddPlayerWaypoint(Vector const& pos, unsigned systemID, unsigned objectID)
{
    // Refused at MAX_PLAYER_WAYPOINTS records or once the largest AutoID reaches that number.
    if (g_PlayerWaypointCount >= MAX_PLAYER_WAYPOINTS)
        return false;
    int const maxID = GetPlayerWaypointMaxID();
    if (maxID >= MAX_PLAYER_WAYPOINTS)
        return false;
    PlayerWaypointRecord& record = g_PlayerWaypoints[g_PlayerWaypointCount];
    record.Pos = pos;
    record.SystemID = systemID;
    record.ObjectID = objectID;
    record.AutoID = maxID + 1;
    g_PlayerWaypointCount = g_PlayerWaypointCount + 1;
    return true;
}

// The player ship archetype's HoldSize; used with GetCargoSpaceOccupied to compute remaining
// cargo space.
// Retail: 0x004c4610
float GetPlayerShipHoldSize()
{
    // 0 without a ship archetype id; GetShip is not null-tested.
    if (GetPlayerShipArchetypeID() == 0)
        return 0.0f;
    Archetype::CShipArchetype* const shipArch = Archetype::GetShip(GetPlayerShipArchetypeID());
    return shipArch->HoldSize;
}

unsigned GetPlayerCharacterID()
{
    return g_PlayerCharacterID;
}

// Variables local to this file.
namespace
{
    // The server's answer to IServer::RequestCreateShip and "an answer arrived". Written by
    // IClientImpl::SendServerRequestCreateShipResp; the space init clears both before the
    // request and waits on the second.
    unsigned char g_PlayerCreateShipResult = 0;
    unsigned char g_PlayerCreateShipAnswered = 0;
} // namespace

void SetPlayerCreateShipResponse(unsigned char result, unsigned characterID)
{
    // The only writer of g_PlayerCharacterID.
    g_PlayerCreateShipAnswered = 1;
    g_PlayerCreateShipResult = result;
    g_PlayerCharacterID = characterID;
}

void ClearPlayerCreateShipResponse()
{
    g_PlayerCreateShipAnswered = 0;
    g_PlayerCreateShipResult = 0;
}

unsigned char* GetPlayerCreateShipAnsweredByte()
{
    return &g_PlayerCreateShipAnswered;
}

unsigned char* GetPlayerLaunchAcknowledgedByte()
{
    return &g_PlayerLaunchAcknowledged;
}

// Retail: 0x00548eb0
bool IsPlayerShipID(unsigned id)
{
    if ((id & FLIDMaker::ID_VALUE_MASK) == 0)
    {
        return false;
    }
    return g_PlayerShipCharMirror == id;
}

unsigned GetPlayerShipID()
{
    return g_PlayerShipCharMirror;
}

unsigned GetPlayerConnectionID()
{
    return g_PlayerConnectionID;
}

void SetPlayerConnectionID(unsigned id)
{
    g_PlayerConnectionID = id;
}

CWatchable* GetPlayerShipWatcher()
{
    return const_cast<CWatchable*>(g_PlayerShipWatcher.Target());
}

void ClearPlayerShipWatcher()
{
    // Inline in the SpaceApp ctor.
    if (g_PlayerShipWatcher.Target() != nullptr)
        g_PlayerShipWatcher.Set(nullptr);
}

void SetPlayerLaunchAcknowledged(bool acknowledged)
{
    g_PlayerLaunchAcknowledged = acknowledged ? 1 : 0;
}

// Retail: 0x0054b520
CClientShipGameobj* SpawnPlayerShip()
{
    // The one caller drops the result.
    CClientShipGameobj* const go = new CClientShipGameobj();

    // As in the original, neither the archetype nor the gameobj is tested.
    Archetype::CShipArchetype* const shipArch = Archetype::GetShip(GetPlayerShipArchetypeID());
    shipArch->Load();
    go->Create(shipArch);
    shipArch->Release();

    CObject* const obj = go->GetObject();
    CShip* const ship = ObjectCast<CShip>(obj, CObject::CLASS_SHIP);

    // The CSimple head holds its defaults; value-initialisation covers the rest of the
    // original's stores.
    CShip::CreateParms parms{};
    parms.DockingBaseID = 0;
    parms.VibeID = 0xffffffff;

    parms.ID = g_PlayerCharacterID;
    parms.ObjDB = GetClientObjDB();
    parms.OwnerPlayer = g_PlayerConnectionID;

    // The player's reputation vibe.
    parms.VibeID = (unsigned)GetPlayerRepVibe();

    // The player's com costume.
    unsigned const* const comParts = GetPlayerComCostumeParts();
    parms.SpaceCostume.PartIDs[0] = comParts[0];
    parms.SpaceCostume.PartIDs[1] = comParts[1];
    parms.SpaceCostume.PartIDs[2] = comParts[2];
    parms.SpaceCostume.PartIDs[3] = comParts[3];
    parms.SpaceCostume.AccessoryCount = GetPlayerComCostumeAccessoryCount();
    unsigned const* const comAccessories = GetPlayerComCostumeAccessories();
    for (int index = 0; index < (int)parms.SpaceCostume.AccessoryCount; ++index)
        parms.SpaceCostume.AccessoryIDs[index] = comAccessories[index];

    parms.VoiceID = GetPlayerVoiceID();
    // GetPlayerHealthScale is a health fraction.
    parms.HitPts = GetPlayerHealthScale() * shipArch->HitPts;

    parms.Equipment = EquipDescVector(GetPlayerEquipDescList());
    parms.ArchGroupDescs = GetPlayerCollisionGroupList();

    // GetRank's return value is ignored (it writes the out value on every path).
    int const vibeID = GetPlayerRepVibe();
    unsigned rank = 0;
    Reputation::Vibe::GetRank(vibeID, rank);
    parms.Rank = rank;
    // Not reproduced: the original copies the character's name into the part of the record
    // where CreateParms has the CSolar fields. Only CSolar::Init reads that part, so nothing on
    // this path does.

    ship->Init(parms);

    ship->GetArchetype()->Companion->Load(1);

    Archetype::LoadMountedEquipmentCompanions(&parms.Equipment, 1);
    Archetype::HookUpInstanceTreeMaterials(go->GetIndex());

    go->PostCreateInit();

    // ObjDB bucket + remote-physics block.
    ClientObjDB_RegisterGameobj(go, true);

    if (!SinglePlayer())
        ship->EnableCollisionsR(true);

    g_PlayerShipCharMirror = g_PlayerCharacterID;

    g_PlayerShipWatcher.Set(static_cast<CWatchable const*>(static_cast<IObjRW*>(go)));

    // IServer::PlayerLaunch; no null test on the server.
    g_PlayerLaunchAcknowledged = false;
    GetLocalServerInterface()
        ->PlayerLaunch(g_PlayerCharacterID, g_PlayerConnectionID);

    return go;
}
