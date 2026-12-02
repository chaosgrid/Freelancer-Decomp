// The player ship spawn, the space-connect prelude state, the player's waypoint list and the
// mission offer answer state.
//
// The declarations are in player_spawn.h.
//
// Retail: freelancer.exe, the player ship spawn (FUN_0054b520) and space-connect prelude
// (FUN_0054ab40).

#include "Space/player_spawn.h"
#include "Space/client_objdb.h"

#include "Core/player_state.h"
#include "Common/client_cliobj.h"   // Archetype::LoadMountedEquipmentCompanions / HookUpInstanceTreeMaterials
#include "Space/Effects/client_fuse.h"
#include "Space/client_gameobj.h"  // CClientShipGameobj (FUN_00543380)
#include "Space/HUD/hud_waypoint.h"    // HUDWaypointOnPlayerWaypointsCleared (FUN_004f4cd0)
#include "Interface/loading_screen.h"  // LoadingScreenStart (FUN_00579290)
#include "Common/Graphics/engine_light.h"
#include "Common/Archetype.h"
#include "Common/Object.h"
#include "Common/Goods.h"    // BaseWatcher, EquipDescVector
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/Reputation.h"
#include "Server/Pub.h"   // IServer (DAT_0067ecd0)
#include "Common/CmnMisc.h"     // SinglePlayer
#include "Common/Universe.h"
#include "Space/Effects/gate_tunnel.h"     // GateTunnelINILoad (FUN_004fe1c0)
#include "Network/login_mgr.h"       // g_Server (DAT_0067ecd0)
#include "Core/globals.h"         // g_Display.m_GateTunnels (DAT_0067a22c)
#include "Interface/keymap.h"
#include "Common/Audio/sound_arch.h"  // PreloadClientSoundArchesByCategory (FUN_0042acb0)
#include "NeuroNet/nn_modal.h"         // NNSystemInit (FUN_0045a100)
#include "Network/server_connect.h"
#include "Space/Cameras/space_camera.h"
#include "Space/Environment/star_sys.h"

#include <cstddef>
#include <list>
#include <new>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

namespace
{
    // Retail globals touched by FUN_0054b520 / FUN_0054ab40.
    // DAT_0067337c (ship archetype) lives in player_state.cpp.
    static unsigned g_PlayerCharacterID = 0;       // DAT_00673378
    static unsigned g_PlayerConnectionID = 0;        // DAT_00673344
    static unsigned g_PlayerShipCharMirror = 0;    // DAT_00679774
    // DAT_00679744 -- the BaseWatcher on the player's Ship gameobj (its Watchable at IObjRW+8).
    // FUN_0054b520 points it at the gameobj it builds; FUN_0054baf0 and its inlined copies read
    // the watched pointer and subtract eight.
    static BaseWatcher g_PlayerShipWatcher;
    // DAT_00678b96 (see player_spawn.h). A byte, because the wait takes it by address.
    static unsigned char g_PlayerLaunchAcknowledged = 0;

    // DAT_00672978 (99 records of 0x18) and DAT_00673374 (the count).
    static const int MAX_PLAYER_WAYPOINTS = 0x63;
    static PlayerWaypointRecord g_PlayerWaypoints[MAX_PLAYER_WAYPOINTS] = {};
    static int g_PlayerWaypointCount = 0;
    // DAT_00673390 -- read by FUN_004c4ea0, written only by FUN_004c4eb0.
    static unsigned g_PlayerWaypointTailTag = 0;

    // DAT_00673348 / DAT_0067334c / DAT_00673350 -- the multiplayer group mission-offer answer
    // (player_spawn.h).
    static unsigned g_MissionOfferAnswered = 0;              // DAT_00673348
    static unsigned g_MissionOfferAcceptorID = 0;            // DAT_0067334c
    static GFScriptSequence* g_MissionOfferSequence = nullptr; // DAT_00673350
}

int GetPlayerWaypointCountRetail()
{
    // FUN_004c4690
    return g_PlayerWaypointCount;
}

PlayerWaypointRecord* GetPlayerWaypointRetail(int index)
{
    // FUN_004c46a0 (signed compares).
    if (index < 0 || index >= g_PlayerWaypointCount)
        return nullptr;
    return &g_PlayerWaypoints[index];
}

void ResetPlayerWaypointsRetail()
{
    // FUN_004c46c0: only a positive count is cleared and notified (FUN_004f4cd0).
    if (g_PlayerWaypointCount > 0)
    {
        g_PlayerWaypointCount = 0;
        HUDWaypointOnPlayerWaypointsCleared();
    }
}

void RemovePlayerWaypointRetail(int index)
{
    // FUN_004c46e0
    if (index < 0 || index >= g_PlayerWaypointCount)
        return;
    g_PlayerWaypointCount = g_PlayerWaypointCount - 1;
    for (int slot = index; slot < g_PlayerWaypointCount; ++slot)
        g_PlayerWaypoints[slot] = g_PlayerWaypoints[slot + 1];
}

int GetPlayerWaypointMaxIDRetail()
{
    // FUN_004c4750 (signed compares).
    int maxID = 0;
    for (int slot = 0; slot < g_PlayerWaypointCount; ++slot)
    {
        if (g_PlayerWaypoints[slot].autoID > maxID)
            maxID = g_PlayerWaypoints[slot].autoID;
    }
    return maxID;
}

unsigned GetPlayerWaypointTailTagRetail()
{
    // FUN_004c4ea0
    return g_PlayerWaypointTailTag;
}

void RequestBestPathRetail(Vector const& from, Vector const& to, unsigned tag, unsigned toSystemID)
{
    // FUN_004c4eb0: the 0x34-byte request through IServer slot 72. Port deviation: the
    // untouched bytes (+0x09..+0x0b) are stack garbage in retail; the port zeroes them.
    // Server's RequestBestPath forwards +0x00, +0x1c, +0x0c, +0x20 and +0x30 as Content's
    // FBestPathRequest {+0x04 cookie, FromSystemId, FromPosition, ToPosition, ToSystemId}; the
    // cookie comes back in the reply header +0x00. +0x04 is not forwarded.
    g_PlayerWaypointTailTag = tag;
    unsigned char request[0x34];
    memset(request, 0, sizeof(request));
    unsigned const clientCookie = (unsigned)GetPlayerRepVibeRetail(); // DAT_0061226c
    unsigned const field04 = 2;
    unsigned const fromSystemID = GetPlayerStarSystemIDRetail(); // DAT_00673354
    memcpy(request + 0x00, &clientCookie, sizeof(clientCookie));
    memcpy(request + 0x04, &field04, sizeof(field04));
    memcpy(request + 0x0c, &from, sizeof(from));
    memcpy(request + 0x1c, &fromSystemID, sizeof(fromSystemID));
    memcpy(request + 0x20, &to, sizeof(to));
    memcpy(request + 0x30, &toSystemID, sizeof(toSystemID));
    g_Server->RequestBestPath(GetPlayerConnectionID(), request, 0x34);
}

void ResetMissionOfferAnswerRetail()
{
    // FUN_004c55b0
    g_MissionOfferAnswered = 0;
    g_MissionOfferAcceptorID = 0;
    g_MissionOfferSequence = nullptr;
}

void SetMissionOfferAnswerRetail(unsigned answered, unsigned acceptorID)
{
    // IClient slot 114 (inline in retail).
    g_MissionOfferAcceptorID = acceptorID;
    g_MissionOfferAnswered = answered;
}

unsigned GetMissionOfferAnsweredRetail()
{
    return g_MissionOfferAnswered;
}

unsigned GetMissionOfferAcceptorIDRetail()
{
    return g_MissionOfferAcceptorID;
}

GFScriptSequence* GetMissionOfferSequenceRetail()
{
    return g_MissionOfferSequence;
}

void SetMissionOfferSequenceRetail(GFScriptSequence* sequence)
{
    g_MissionOfferSequence = sequence;
}

bool AddPlayerWaypointRetail(Vector const& pos, unsigned systemID, unsigned objectID)
{
    // FUN_004c4780: refused at 0x63 records or once the largest autoID reaches 0x63.
    if (g_PlayerWaypointCount >= MAX_PLAYER_WAYPOINTS)
        return false;
    int const maxID = GetPlayerWaypointMaxIDRetail();
    if (maxID >= MAX_PLAYER_WAYPOINTS)
        return false;
    PlayerWaypointRecord& record = g_PlayerWaypoints[g_PlayerWaypointCount];
    record.pos = pos;
    record.systemID = systemID;
    record.objectID = objectID;
    record.autoID = maxID + 1;
    g_PlayerWaypointCount = g_PlayerWaypointCount + 1;
    return true;
}

// FUN_004c4610 -- the player ship archetype's m_HoldSize (+0x100); used with
// get_cargo_space_occupied (FUN_004c4640) to compute remaining cargo space.
float GetPlayerShipHoldSizeRetail()
{
    // 0.0 (DAT_005c7474) without a ship archetype id; GetShip is not null-tested.
    if (GetPlayerShipArchetypeIDRetail() == 0)
        return 0.0f;
    Archetype::CShipArchetype* const shipArch = Archetype::GetShip(GetPlayerShipArchetypeIDRetail());
    return shipArch->m_HoldSize;
}

unsigned GetPlayerCharacterID()
{
    return g_PlayerCharacterID;
}

namespace
{
    // DAT_00678b94 / DAT_00678b95 -- the server's answer to IServer::RequestCreateShip and "an
    // answer arrived". Written by IClient slot 61; FUN_0054ab40 clears both before the request
    // and waits on +0x95 through FUN_005a89b0.
    unsigned char g_PlayerCreateShipResult = 0;      // DAT_00678b94
    unsigned char g_PlayerCreateShipAnswered = 0;   // DAT_00678b95
}

void SetPlayerCreateShipResponse(unsigned char result, unsigned characterID)
{
    // LAB_0053d920 -- the only retail writer of DAT_00673378.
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

bool IsPlayerShipID(unsigned id)
{
    // FUN_00548eb0
    if ((id & 0x3fffffff) == 0)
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

CClientShipGameobj* SpawnPlayerShip()
{
    // FUN_0054b520 (the one caller drops the result).
    CClientShipGameobj* const go = new CClientShipGameobj();

    // Retail tests neither the archetype nor the gameobj.
    Archetype::CShipArchetype* const shipArch = Archetype::GetShip(GetPlayerShipArchetypeIDRetail());
    shipArch->Load();
    go->Create(shipArch);
    shipArch->Release();

    CObject* const obj = go->m_Object;
    CShip* const ship = ObjectCast<CShip>(obj, CObject::CLASS_SHIP);

    // FUN_0052e0a0 on the CSimple head, FUN_004cdc10 on the costume; value-initialisation
    // covers the rest of retail's stores.
    CShip::CreateParms parms{};
    InitCreateParmsScratchRetail(&parms);
    parms.dockingBaseID = 0;
    parms.vibeID = 0xffffffff;

    parms.id = g_PlayerCharacterID;
    parms.objDB = GetClientObjDB();
    parms.ownerPlayer = g_PlayerConnectionID;

    // FUN_004c4670: the player's reputation vibe (DAT_0061226c).
    parms.vibeID = (unsigned)GetPlayerRepVibeRetail();

    // The costume from FUN_004c3de0 (DAT_006728e4).
    unsigned const* const comParts = GetPlayerComCostumePartsRetail();
    parms.spaceCostume.m_PartIDs[0] = comParts[0];
    parms.spaceCostume.m_PartIDs[1] = comParts[1];
    parms.spaceCostume.m_PartIDs[2] = comParts[2];
    parms.spaceCostume.m_PartIDs[3] = comParts[3];
    parms.spaceCostume.m_AccessoryCount = GetPlayerComCostumeAccessoryCountRetail();
    unsigned const* const comAccessories = GetPlayerComCostumeAccessoriesRetail();
    for (int index = 0; index < (int)parms.spaceCostume.m_AccessoryCount; ++index)
        parms.spaceCostume.m_AccessoryIDs[index] = comAccessories[index];

    parms.voiceID = GetPlayerVoiceIDRetail(); // FUN_004c4650 (DAT_00673360)
    // FUN_004c4f70 (DAT_00673380) is a health fraction.
    parms.hitPts = GetPlayerHealthScaleRetail() * shipArch->m_HitPts;

    parms.equipment = EquipDescVector(GetPlayerEquipDescListRetail());
    parms.archGroupDescs = GetPlayerCollisionGroupListRetail();

    // GetRank's return value is ignored (it writes the out value on every path).
    int const vibeID = GetPlayerRepVibeRetail();
    unsigned rank = 0;
    Reputation::Vibe::GetRank(vibeID, rank);
    parms.rank = rank;
    // Not reproduced: retail's wcscpy of the character's name (DAT_006732f0) into +0xb8.
    // Nothing on this path reads +0xb8..+0xe7 (only CSolar::init does), and the port's
    // CreateParms has named CSolar fields there instead.

    ship->Init(parms);

    ship->GetArchetype()->m_Companion->Load(1);

    Archetype::LoadMountedEquipmentCompanions(&parms.equipment, 1);
    Archetype::HookUpInstanceTreeMaterials(go->GetIndex());

    go->PostCreateInit();

    // ObjDB bucket + remote-physics block.
    ClientObjDB_RegisterGameobj(go, true);

    if (!SinglePlayer())
        ship->EnableCollisionsR(true);

    g_PlayerShipCharMirror = g_PlayerCharacterID;

    g_PlayerShipWatcher.Set(static_cast<CWatchable const*>(static_cast<IObjRW*>(go)));

    // IServer slot 48; no null test on the server.
    g_PlayerLaunchAcknowledged = false;
    GetLocalServerInterface()
        ->PlayerLaunch(g_PlayerCharacterID, g_PlayerConnectionID);

    return go;
}
