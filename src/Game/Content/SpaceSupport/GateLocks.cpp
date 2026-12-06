// The locked gates (DAT_06fd1ca8): locks per player and for NPC ships, with their save-game
// load and save. Declared in GateLocks.h.
//
// Retail: Content.dll, TU53 (06f5c760-06f6b840).

#include "GateLocks.h"

#include "Core/ContentInternal.h"       // ID_VALUE_MASK
#include "Core/IDLists.h"               // Contains
#include "Core/ContentPlayerState.h"    // FindContentPlayerStateByShip
#include "NPCs/ContentNpcShip.h"        // CContentNpcShip::IsSpacePopShip
#include "Universe/SystemInfo.h"        // FindSystemInfo, CSystemInfo::FindShip
#include "Common/INIReader.h"
#include "Server/Pub.h"                 // pub::SinglePlayer, pub::SpaceObj::GetSystem

#include <cstdio>
#include <vector>

// Types and helpers local to this file.
namespace
{
    struct GateLock
    {
        unsigned int gateID;
        std::vector<unsigned int> playerIDs;
    };

    // Retail DAT_06fd1ca8-06fd1cb4: an ordered vector of {gate, players} (0x14 stride).
    std::vector<GateLock> g_ContentGateLocks;
} // namespace

// FUN_06f6d400 (06f6d400-06f6d5ca).
void RegisterContentGateLock(unsigned int playerID, unsigned int gateID)
{
    for (int gateIndex = 0; gateIndex < (int)g_ContentGateLocks.size(); ++gateIndex)
    {
        GateLock& gate = g_ContentGateLocks[gateIndex];
        if (gate.gateID != gateID)
            continue;

        if (!Contains(gate.playerIDs, playerID))
            gate.playerIDs.push_back(playerID);
        return;
    }

    std::vector<unsigned int> players;
    players.push_back(playerID);
    GateLock gate = { gateID, players };
    g_ContentGateLocks.push_back(gate);
}

// FUN_06f6d2b0 (06f6d2b0-06f6d3f5).
void CollectContentGateLocks(unsigned int playerID, std::vector<unsigned int>& outGates)
{
    for (int gateIndex = 0; gateIndex < (int)g_ContentGateLocks.size(); ++gateIndex)
    {
        GateLock const& gate = g_ContentGateLocks[gateIndex];
        if (Contains(gate.playerIDs, playerID) || Contains(gate.playerIDs, 0))
        {
            if (!Contains(outGates, gate.gateID))
                outGates.push_back(gate.gateID);
        }
    }
}

// FUN_06f6ce90 (06f6ce90-06f6cf12, cdecl): only the first lock of GateId counts. Callers TU27,
// TU41 (player 0), TU53.
bool IsContentGateLocked(unsigned int const* playerID, unsigned int const* gateID)
{
    for (int gateIndex = 0; gateIndex < (int)g_ContentGateLocks.size(); ++gateIndex)
    {
        GateLock const& gate = g_ContentGateLocks[gateIndex];
        if (gate.gateID != *gateID)
            continue;
        if (Contains(gate.playerIDs, 0))
            return true;
        return Contains(gate.playerIDs, *playerID);
    }
    return false;
}

// DAT_06fd1cbc: gates locked for NPC traffic, unique ids in insertion order.
// Variables local to this file.
namespace
{
    std::vector<unsigned int> g_ContentNpcGateLocks;
} // namespace

// FUN_06f6d1c0 (06f6d1c0-06f6d212).
void RegisterContentNpcGateLock(unsigned int const* gateID)
{
    if (!Contains(g_ContentNpcGateLocks, *gateID))
        g_ContentNpcGateLocks.insert(g_ContentNpcGateLocks.end(), 1, *gateID);
}

// FUN_06f6d280 (06f6d280-06f6d2ab).
bool IsContentNpcGateLocked(unsigned int const* gateID)
{
    return Contains(g_ContentNpcGateLocks, *gateID);
}

// FUN_06f6d220 (06f6d220-06f6d26f).
void RemoveContentNpcGateLock(unsigned int const* gateID)
{
    for (std::vector<unsigned int>::iterator it = g_ContentNpcGateLocks.begin();
         it != g_ContentNpcGateLocks.end(); ++it)
    {
        if (*it == *gateID)
        {
            g_ContentNpcGateLocks.erase(it);
            return;
        }
    }
}

// Helpers local to this file.
namespace
{
    void EraseFirstID(std::vector<unsigned int>* ids, unsigned int value)
    {
        for (std::vector<unsigned int>::iterator it = ids->begin(); it != ids->end(); ++it)
        {
            if (*it == value)
            {
                ids->erase(it);
                return;
            }
        }
    }

    // FUN_06f6d5d0's per-lock step (inlined twice): in single player a listed player 0 is
    // erased too. Returns whether the lock has no players left.
    bool DropPlayerFromLock(GateLock* lock, unsigned int playerID)
    {
        EraseFirstID(&lock->playerIDs, playerID);
        if (pub::SinglePlayer() && Contains(lock->playerIDs, 0))
            EraseFirstID(&lock->playerIDs, 0);
        return lock->playerIDs.empty();
    }
} // namespace

// FUN_06f6d5d0 (06f6d5d0-06f6d813).
void UnregisterContentGateLock(unsigned int const* playerID, unsigned int const* gateID)
{
    if (*playerID == 0)
    {
        for (std::vector<GateLock>::iterator it = g_ContentGateLocks.begin();
             it != g_ContentGateLocks.end(); ++it)
        {
            if (it->gateID == *gateID)
            {
                it->playerIDs.clear();
                g_ContentGateLocks.erase(it);
                return;
            }
        }
        return;
    }

    if (*gateID == 0)
    {
        std::vector<GateLock>::iterator it = g_ContentGateLocks.begin();
        while (it != g_ContentGateLocks.end())
        {
            if (DropPlayerFromLock(&*it, *playerID))
                it = g_ContentGateLocks.erase(it);
            else
                ++it;
        }
        return;
    }

    for (std::vector<GateLock>::iterator it = g_ContentGateLocks.begin();
         it != g_ContentGateLocks.end(); ++it)
    {
        if (it->gateID != *gateID)
            continue;
        if (DropPlayerFromLock(&*it, *playerID))
            g_ContentGateLocks.erase(it);
        return;
    }
}

// FUN_06f6cf20 (06f6cf20-06f6d032). IsContentGateLocked is inlined in retail; the GetSystem
// result is ignored; IsSpacePopShip is FUN_06f33e80.
bool IsGateLockedForShip(unsigned int shipID, unsigned int gateID)
{
    if (shipID == 0)
        return false;

    CContentPlayerState* player = FindContentPlayerStateByShip(&shipID);
    if (player != nullptr)
    {
        unsigned int const playerID = player->GetPlayerID();
        return IsContentGateLocked(&playerID, &gateID);
    }

    unsigned int systemID = 0;
    pub::SpaceObj::GetSystem(gateID, systemID);
    if ((systemID & ID_VALUE_MASK) == 0)
        return false;
    CSystemInfo* system = FindSystemInfo(&systemID);
    if (system == nullptr)
        return false;
    CContentSpaceObj* object = system->FindShip(shipID);
    if (object != nullptr && !static_cast<CContentNpcShip*>(object)->IsSpacePopShip())
        return false;
    return Contains(g_ContentNpcGateLocks, gateID);
}

// FUN_06f67cd0 (06f67cd0-06f67d7e): [locked_gates] of a save; locked_gate is registered
// for player 0 (.rdata 06fbbb74 = 0), npc_locked_gate for NPCs.
void LoadContentGateLocks(INIReader* reader)
{
    while (reader->ReadHeader())
    {
        if (!reader->IsHeader("locked_gates"))
            continue;
        while (reader->ReadValue())
        {
            if (reader->IsValue("locked_gate"))
            {
                unsigned int gateID = (unsigned int)reader->GetValueInt(0);
                RegisterContentGateLock(0, gateID);                            // FUN_06f6d400
            }
            else if (reader->IsValue("npc_locked_gate"))
            {
                unsigned int gateID = (unsigned int)reader->GetValueInt(0);
                RegisterContentNpcGateLock(&gateID);                            // FUN_06f6d1c0
            }
        }
    }
}

// FUN_06f67bc0 (06f67bc0-06f67ccd).
void SaveContentGateLocks(FILE* file)
{
    std::vector<unsigned int> gates;
    CollectContentGateLocks(0, gates);                                         // FUN_06f6d2b0
    if (!g_ContentNpcGateLocks.empty() || !gates.empty())
        fprintf(file, "[%s]\n", "locked_gates");
    for (std::vector<unsigned int>::iterator it = g_ContentNpcGateLocks.begin();
         it != g_ContentNpcGateLocks.end(); ++it)
    {
        fprintf(file, "%s = %u\n", "npc_locked_gate", *it);
    }
    for (std::vector<unsigned int>::iterator it = gates.begin(); it != gates.end(); ++it)
        fprintf(file, "%s = %u\n", "locked_gate", *it);
}
