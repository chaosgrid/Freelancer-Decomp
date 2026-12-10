// The locked gates: locks per player and for NPC ships, with their save-game
// load and save. Declared in GateLocks.h.
//
// Retail: Content.dll.

#include "GateLocks.h"

#include "Core/ContentInternal.h"
#include "Core/IDLists.h"
#include "Core/ContentPlayerState.h"
#include "NPCs/ContentNpcShip.h"
#include "Universe/SystemInfo.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"

#include <cstdio>
#include <vector>

// Types and helpers local to this file.
namespace
{
    struct GateLock
    {
        unsigned int GateID;
        std::vector<unsigned int> PlayerIDs;
    };

    // The player gate locks: one {gate, players} entry per gate, in insertion order.
    std::vector<GateLock> g_ContentGateLocks;
} // namespace

// Retail: 0x06f6d400
void RegisterContentGateLock(unsigned int playerID, unsigned int gateID)
{
    for (int gateIndex = 0; gateIndex < (int)g_ContentGateLocks.size(); ++gateIndex)
    {
        GateLock& gate = g_ContentGateLocks[gateIndex];
        if (gate.GateID != gateID)
            continue;

        if (!Contains(gate.PlayerIDs, playerID))
            gate.PlayerIDs.push_back(playerID);
        return;
    }

    std::vector<unsigned int> players;
    players.push_back(playerID);
    GateLock gate = { gateID, players };
    g_ContentGateLocks.push_back(gate);
}

// Retail: 0x06f6d2b0
void CollectContentGateLocks(unsigned int playerID, std::vector<unsigned int>& outGates)
{
    for (int gateIndex = 0; gateIndex < (int)g_ContentGateLocks.size(); ++gateIndex)
    {
        GateLock const& gate = g_ContentGateLocks[gateIndex];
        if (Contains(gate.PlayerIDs, playerID) || Contains(gate.PlayerIDs, 0))
        {
            if (!Contains(outGates, gate.GateID))
                outGates.push_back(gate.GateID);
        }
    }
}

// Only the first lock of gateID counts.
// Retail: 0x06f6ce90
bool IsContentGateLocked(unsigned int const* playerID, unsigned int const* gateID)
{
    for (int gateIndex = 0; gateIndex < (int)g_ContentGateLocks.size(); ++gateIndex)
    {
        GateLock const& gate = g_ContentGateLocks[gateIndex];
        if (gate.GateID != *gateID)
            continue;
        if (Contains(gate.PlayerIDs, 0))
            return true;
        return Contains(gate.PlayerIDs, *playerID);
    }
    return false;
}

// Gates locked for NPC traffic, unique ids in insertion order.
// Variables local to this file.
namespace
{
    std::vector<unsigned int> g_ContentNpcGateLocks;
} // namespace

// Retail: 0x06f6d1c0
void RegisterContentNpcGateLock(unsigned int const* gateID)
{
    if (!Contains(g_ContentNpcGateLocks, *gateID))
        g_ContentNpcGateLocks.insert(g_ContentNpcGateLocks.end(), 1, *gateID);
}

// Retail: 0x06f6d280
bool IsContentNpcGateLocked(unsigned int const* gateID)
{
    return Contains(g_ContentNpcGateLocks, *gateID);
}

// Retail: 0x06f6d220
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

    // UnregisterContentGateLock's per-lock step: in single player a listed player 0 is
    // erased too. Returns whether the lock has no players left.
    bool DropPlayerFromLock(GateLock* lock, unsigned int playerID)
    {
        EraseFirstID(&lock->PlayerIDs, playerID);
        if (pub::SinglePlayer() && Contains(lock->PlayerIDs, 0))
            EraseFirstID(&lock->PlayerIDs, 0);
        return lock->PlayerIDs.empty();
    }
} // namespace

// Retail: 0x06f6d5d0
void UnregisterContentGateLock(unsigned int const* playerID, unsigned int const* gateID)
{
    if (*playerID == 0)
    {
        for (std::vector<GateLock>::iterator it = g_ContentGateLocks.begin();
             it != g_ContentGateLocks.end(); ++it)
        {
            if (it->GateID == *gateID)
            {
                it->PlayerIDs.clear();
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
        if (it->GateID != *gateID)
            continue;
        if (DropPlayerFromLock(&*it, *playerID))
            g_ContentGateLocks.erase(it);
        return;
    }
}

// The GetSystem result is ignored.
// Retail: 0x06f6cf20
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

// [locked_gates] of a save; locked_gate is registered for player 0, npc_locked_gate for NPCs.
// Retail: 0x06f67cd0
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
                RegisterContentGateLock(0, gateID);
            }
            else if (reader->IsValue("npc_locked_gate"))
            {
                unsigned int gateID = (unsigned int)reader->GetValueInt(0);
                RegisterContentNpcGateLock(&gateID);
            }
        }
    }
}

// Retail: 0x06f67bc0
void SaveContentGateLocks(FILE* file)
{
    std::vector<unsigned int> gates;
    CollectContentGateLocks(0, gates);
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
