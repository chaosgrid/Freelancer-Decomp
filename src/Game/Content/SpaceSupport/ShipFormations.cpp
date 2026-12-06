// The formation helpers of the dock queues and the spawners, declared in ShipFormations.h.
//
// Retail: Content.dll, TU53 (06f66220-06f682c0).

#include "ShipFormations.h"

#include "Core/ContentInternal.h"     // ID_VALUE_MASK, SubtractVectors, FastReciprocalSqrt
#include "Core/ContentPlayerState.h"  // FindContentPlayerStateByShip
#include "Core/Sort.h"         // ContentSort (the VC6 std::sort of CollectFormationMembers)
#include "Encounters/Formations.h"    // Formation::GetSlotPosition
#include "NPCs/ContentNpcShip.h"
#include "DockLaunchQueue.h" // GetSpaceMathEngine
#include "DockQueues.h"  // CancelDockingBehindLeader, GetShipDockingTarget, CancelShipDocking, UpdateDockQueues
#include "GateLocks.h"   // IsContentGateLocked
#include "Universe/SystemInfo.h"
#include "Common/FLIDMaker.h"         // CreateID
#include "Common/NewCharDB.h"
#include "Common/PubStateGraph.h"     // pub::StateGraph::GetStateGraph
#include "Server/Pub.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

// FUN_06f66220. The whole vector is sorted by the signed slot with retail's inlined VC6
// std::sort (ContentSort), so ties keep retail's order.
void __cdecl CollectFormationMembers(std::vector<CContentShipBase*>* out, unsigned int formationID)
{
    if (formationID == NO_FORMATION_ID)
        return;

    std::map<unsigned int, CSystemInfo>* systems = GetSystemInfos();
    for (std::map<unsigned int, CSystemInfo>::iterator systemIt = systems->begin();
         systemIt != systems->end(); ++systemIt)
    {
        std::list<CContentSpaceObj*> const& objects = systemIt->second.GetSpaceObjs();
        for (std::list<CContentSpaceObj*>::const_iterator objIt = objects.begin(); objIt != objects.end();
             ++objIt)
        {
            CContentShipBase* ship = static_cast<CContentShipBase*>(*objIt);
            if (ship->GetFormationID() == formationID)
                out->push_back(ship);
        }
    }

    std::map<unsigned int, std::unique_ptr<CContentPlayerState>>& players = GetContentPlayerStates();
    for (std::map<unsigned int, std::unique_ptr<CContentPlayerState>>::iterator playerIt =
             players.begin();
         playerIt != players.end(); ++playerIt)
    {
        CContentShipBase* ship = playerIt->second->GetShipObject();
        if (ship != nullptr && ship->GetFormationID() == formationID)
            out->push_back(ship);
    }

    ContentSort(out->data(), out->data() + out->size(),
                [](CContentShipBase* a, CContentShipBase* b)
                {
                    return (int)a->GetFormationSlot() < (int)b->GetFormationSlot();
                });
}

// FUN_06f67660. The player walk sits inside the system loop (retail quirk: the players are
// rescanned per system).
CContentShipBase* __cdecl FindFormationLeader(unsigned int formationID)
{
    std::map<unsigned int, CSystemInfo>* systems = GetSystemInfos();
    for (std::map<unsigned int, CSystemInfo>::iterator systemIt = systems->begin();
         systemIt != systems->end(); ++systemIt)
    {
        std::list<CContentSpaceObj*> const& objects = systemIt->second.GetSpaceObjs();
        for (std::list<CContentSpaceObj*>::const_iterator objIt = objects.begin(); objIt != objects.end();
             ++objIt)
        {
            CContentShipBase* ship = static_cast<CContentShipBase*>(*objIt);
            if (ship->GetFormationID() == formationID &&
                (ship->GetFormationSlot() == 0 || ship->GetFormationID() == NO_FORMATION_ID))
                return ship;
        }

        std::map<unsigned int, std::unique_ptr<CContentPlayerState>>& players = GetContentPlayerStates();
        for (std::map<unsigned int, std::unique_ptr<CContentPlayerState>>::iterator playerIt =
                 players.begin();
             playerIt != players.end(); ++playerIt)
        {
            CContentShipBase* ship = playerIt->second->GetShipObject();
            if (ship != nullptr && ship->GetFormationID() == formationID &&
                (ship->GetFormationSlot() == 0 || ship->GetFormationID() == NO_FORMATION_ID))
                return ship;
        }
    }
    return nullptr;
}

// FUN_06f671a0 (slot position FUN_06efcb20). The SetPersonalityParams carries only the state
// graph. A follower without a leader gets nothing.
void __cdecl ResetFormationState(CContentShipBase* ship)
{
    unsigned int formationID = ship->GetFormationID();
    Vector offset;
    offset = {0.0f, 0.0f, 0.0f};
    if (ship->GetFormation() != nullptr)
    {
        Vector slotPosition = ship->GetFormation()->GetSlotPosition(ship->GetFormationSlot());
        offset = slotPosition;
    }

    pub::AI::CSetPersonalityParams params;
    if (formationID != NO_FORMATION_ID && ship->GetFormationSlot() != 0 && ship->GetFormationID() != NO_FORMATION_ID)
    {
        CContentShipBase* leader = FindFormationLeader(formationID);
        if (leader == nullptr)
            return;
        params.m_StateGraphID = pub::StateGraph::GetStateGraph(
            pub::AI::GetStateGraphID(ship->GetSpaceObjID()), pub::StateGraph::ESCORT);
        pub::AI::SubmitState(ship->GetSpaceObjID(), &params);
        pub::AI::UpdateFormationState(ship->GetSpaceObjID(), leader->GetSpaceObjID(), offset);
        return;
    }

    params.m_StateGraphID = pub::StateGraph::GetStateGraph(
        pub::AI::GetStateGraphID(ship->GetSpaceObjID()), pub::StateGraph::LEADER);
    pub::AI::SubmitState(ship->GetSpaceObjID(), &params);
    unsigned int leaderID = formationID == NO_FORMATION_ID ? 0 : ship->GetSpaceObjID();
    pub::AI::UpdateFormationState(ship->GetSpaceObjID(), leaderID, offset);
}

// FUN_06f67090. A leader's members are looked up again in their own system; a dissolved member
// gets slot 0, a single leaver slot -1.
void __cdecl RemoveFromFormation(CContentShipBase* ship)
{
    unsigned int formationID = ship->GetFormationID();
    if (FindFormationLeader(formationID) == ship)
    {
        std::vector<CContentShipBase*> members;
        CollectFormationMembers(&members, formationID);
        for (int index = 0; index < (int)members.size(); ++index)
        {
            CContentShipBase* member = members[index];
            unsigned int memberID = member->GetSpaceObjID();
            CContentShipBase* live =
                static_cast<CContentShipBase*>(member->GetSystem()->FindShip(memberID));
            if (live != nullptr && live->GetFormationID() != NO_FORMATION_ID)
            {
                CancelDockingBehindLeader(live, live->GetFormationID());
                live->SetFormation(0xffffffff, 0, nullptr);
            }
            ResetFormationState(member);
        }
        return;
    }

    if (formationID == NO_FORMATION_ID)
        return;
    ship->SetFormation(0xffffffff, 0xffffffff, nullptr);
    ResetFormationState(ship);
}

// FUN_06f66dc0.
void __cdecl ReleaseFormationMembers(CContentShipBase* ship, std::list<CContentShipBase*>* ships)
{
    std::vector<CContentShipBase*> members;
    CollectFormationMembers(&members, ship->GetFormationID());
    for (int index = 0; index < (int)members.size(); ++index)
    {
        CContentShipBase* member = members[index];
        unsigned int memberID = member->GetSpaceObjID();
        if (memberID == ship->GetSpaceObjID())
            continue;
        CContentPlayerState* player = FindContentPlayerStateByShip(&memberID);
        if (player != nullptr && player->GetShipObject() != nullptr)
            ships->push_back(player->GetShipObject());
        RemoveFromFormation(member);
    }
}

// FUN_06f66ec0 (IsPlayerSlot = FUN_06efccd0). Retail quirk: in pass 1 an NPC ship that meets
// a player slot is skipped without advancing Slot, so it gets no formation; in pass 2 Slot is
// not advanced, so every player shares one slot.
void __cdecl FormFormation(std::list<CContentShipBase*>* ships, Formation* formation,
                           bool releaseLeaderFollowers)
{
    if (ships->empty())
        return;

    CContentShipBase* first = ships->front();
    if (first->GetFormationID() != NO_FORMATION_ID && first->IsNpcShip())
        ReleaseFormationMembers(first, ships);

    unsigned int formationID = AllocateFormationID();
    int slot = 0;
    for (std::list<CContentShipBase*>::iterator it = ships->begin(); it != ships->end(); ++it)
    {
        CContentShipBase* ship = *it;
        unsigned int shipID = ship->GetSpaceObjID();
        if (FindContentPlayerStateByShip(&shipID) != nullptr)
            continue;
        if (formation->IsPlayerSlot(slot))
            continue;
        if (releaseLeaderFollowers && ship->GetFormationSlot() == 0)
            ReleaseFormationMembers(ship, ships);
        ship->SetFormation(formationID, (unsigned int)slot, formation);
        ResetFormationState(ship);
        ++slot;
    }

    for (std::list<CContentShipBase*>::iterator it = ships->begin(); it != ships->end(); ++it)
    {
        CContentShipBase* ship = *it;
        unsigned int shipID = ship->GetSpaceObjID();
        if (FindContentPlayerStateByShip(&shipID) == nullptr)
            continue;
        if (!formation->IsPlayerSlot(slot))
        {
            while (slot < (int)formation->m_Slots.size())
            {
                ++slot;
                if (formation->IsPlayerSlot(slot))
                    break;
            }
        }
        if (slot < (int)formation->m_Slots.size())
        {
            ship->SetFormation(formationID, (unsigned int)slot, formation);
            ResetFormationState(ship);
        }
    }
}

// FUN_06f67740.
void __cdecl RelocateShip(unsigned int const* shipID, unsigned int const* systemID,
                          Vector const* position, Matrix const* orientation)
{
    pub::SpaceObj::Relocate(*shipID, *systemID, *position, *orientation);
    if (*systemID == 0)
        CancelShipDocking(*shipID, 0, false);
    UpdateDockQueues();
}

// FUN_06f682c0 (1/32768 = DAT_06fb4448). x87: unordered takes the random pick.
float __cdecl SetObjectAttitude(unsigned int objA, unsigned int objB, float lo, float hi)
{
    float result = -2.0f;
    int repA;
    int const resultA = pub::SpaceObj::GetRep(objA, repA);
    int repB;
    int const resultB = pub::SpaceObj::GetRep(objB, repB);
    if (resultA != 0 || resultB != 0)
        return result;
    result = lo;
    if (!(lo == hi))
    {
        double const random = (double)rand() * (1.0 / 32768.0);
        result = (float)(random * ((double)hi - lo) + lo);
    }
    pub::Reputation::SetAttitude(repA, repB, result);
    return result;
}

// FUN_06f66690 (FindFormation = FUN_06efd1a0). Two paths: single player or NPC-only uses
// freighter_basic and a player / non-player slot match; multiplayer with a player uses
// multiplayer_freighter and moves the ship's whole formation when it leads one.
// Retail quirks kept: the leader formation's element 0 is read without an empty test; in the
// multiplayer path the members list is not refreshed per joiner, so several joiners can get
// the same slot (a full formation -> -5 at that joiner).
int __cdecl HandleFormationRequest(unsigned int const* shipID, unsigned int const* leaderID,
                                   CSystemInfo* system)
{
    CContentShipBase* leader = static_cast<CContentShipBase*>(system->FindShip(*leaderID));
    if (leader == nullptr)
        return -4;
    CContentShipBase* ship = static_cast<CContentShipBase*>(system->FindShip(*shipID));
    if (ship == nullptr)
        return -3;

    unsigned int leaderFormation = leader->GetFormationID();
    unsigned int const shipFormation = ship->GetFormationID();
    CContentShipBase* const shipLeader = ship->GetFormationLeader();
    CContentShipBase* const leaderLeader = leader->GetFormationLeader();
    CContentPlayerState* const shipPlayer = FindContentPlayerStateByShip(shipID);
    CContentPlayerState* const leaderPlayer = FindContentPlayerStateByShip(leaderID);
    bool const playerRules =
        !pub::SinglePlayer() && (shipPlayer != nullptr || leaderPlayer != nullptr);

    unsigned int formationName = CreateID("multiplayer_freighter");
    Formation* const multiplayerFreighter = FindFormation(&formationName);
    formationName = CreateID("freighter_basic");
    Formation* const freighterBasic = FindFormation(&formationName);
    if (multiplayerFreighter == nullptr || freighterBasic == nullptr)
        return -8;

    if (!playerRules)
    {
        if (leaderFormation == NO_FORMATION_ID)
        {
            leaderFormation = AllocateFormationID();
            leader->SetFormation(leaderFormation, 0, freighterBasic);
            ResetFormationState(leader);
        }
        if (shipFormation == leaderFormation)
            return -1;

        std::vector<CContentShipBase*> members;
        CollectFormationMembers(&members, leaderFormation);
        CContentShipBase* const first = *members.data();     // no empty test
        if (first->GetFormationSlot() != 0 && first->GetFormationID() != NO_FORMATION_ID)
            return -8;

        CContentPlayerState* const player = FindContentPlayerStateByShip(shipID);
        unsigned int dockTargetID = 0;
        unsigned int firstID = first->GetSpaceObjID();
        int dockIndex = 0;
        GetShipDockingTarget(&firstID, &dockTargetID, &dockIndex, nullptr);
        if ((dockTargetID & ID_VALUE_MASK) != 0)
        {
            unsigned int targetType = 0;
            pub::SpaceObj::GetType(dockTargetID, targetType);
            if (player != nullptr)
            {
                unsigned int playerID = player->GetPlayerID();
                if (IsContentGateLocked(&playerID, &dockTargetID) ||
                    (targetType & (OBJ_DOCKING_RING | OBJ_STATION)) != 0)
                    return -9;
            }
        }

        Formation* const formation = first->GetFormation();
        int const slotCount = (int)formation->m_Slots.size();
        for (int slot = 0; slot < slotCount; ++slot)
        {
            bool taken = false;
            for (std::vector<CContentShipBase*>::iterator it = members.begin(); it != members.end();
                 ++it)
            {
                if ((*it)->GetFormationSlot() == (unsigned int)slot)
                {
                    taken = true;
                    break;
                }
            }
            if (taken)
                continue;
            bool const playerShip = FindContentPlayerStateByShip(shipID) != nullptr;
            bool const playerSlot = formation->IsPlayerSlot(slot);
            if (playerShip != playerSlot)
                continue;
            ship->SetFormation(first->GetFormationID(), (unsigned int)slot, formation);
            return 0;
        }
        return -5;
    }

    if (shipPlayer != nullptr && leaderPlayer != nullptr &&
        !shipPlayer->IsGroupMember(leaderPlayer->GetPlayerID()))
        return -8;
    if (shipLeader != nullptr && shipLeader == leaderLeader)
        return -1;

    formationName = CreateID("multiplayer_freighter");
    Formation* const formation = FindFormation(&formationName);
    if (leaderFormation == NO_FORMATION_ID)
    {
        leaderFormation = AllocateFormationID();
        leader->SetFormation(leaderFormation, 0, formation);
        ResetFormationState(leader);
    }

    std::vector<CContentShipBase*> joining;
    if (shipLeader == ship && shipFormation != 0xffffffff)
    {
        CollectFormationMembers(&joining, shipFormation);
        for (std::vector<CContentShipBase*>::iterator it = joining.begin(); it != joining.end(); ++it)
        {
            unsigned int const memberID = (*it)->GetSpaceObjID();
            CContentShipBase* member =
                static_cast<CContentShipBase*>((*it)->GetSystem()->FindShip(memberID));
            if (member == nullptr || member->GetFormationID() == NO_FORMATION_ID)
                continue;
            CancelDockingBehindLeader(member, member->GetFormationID());
            member->SetFormation(0xffffffff, 0, nullptr);
        }
    }
    else
    {
        joining.push_back(ship);
    }

    std::vector<CContentShipBase*> members;
    CollectFormationMembers(&members, leaderFormation);
    int const slotCount = (int)formation->m_Slots.size();
    for (std::vector<CContentShipBase*>::iterator join = joining.begin(); join != joining.end();
         ++join)
    {
        int slot = 0;
        if (slotCount <= 0)
            return -5;
        for (;;)
        {
            bool taken = false;
            for (std::vector<CContentShipBase*>::iterator it = members.begin(); it != members.end();
                 ++it)
            {
                if ((*it)->GetFormationSlot() == (unsigned int)slot)
                {
                    taken = true;
                    break;
                }
            }
            if (!taken)
                break;
            ++slot;
            if (slot >= slotCount)
                return -5;
        }
        (*join)->SetFormation(leaderFormation, (unsigned int)slot, formation);
        ResetFormationState(*join);
    }
    return 0;
}

// FUN_06f67440. Every object of m_SpaceObjs is taken as an NPC ship. The radius test keeps the
// differences unrounded; the cone test rounds V, |V|^2, |F|^2, V.F and |V| to float (fast
// rsqrt FUN_06f5aeb0; cos 35 degrees from double DAT_06fbbcc8). x87: unordered compares fail.
int __cdecl CountNpcShipsNear(CSystemInfo* system, SpaceObjPlacement const* placement,
                              float const* radius, float const* coneRange,
                              unsigned int const* classID)
{
    float radiusSquare = (float)((double)(*radius) * *radius);
    int count = 0;
    for (std::list<CContentSpaceObj*>::const_iterator it = system->GetSpaceObjs().begin();
         it != system->GetSpaceObjs().end(); ++it)
    {
        CContentNpcShip* ship = static_cast<CContentNpcShip*>(*it);
        if (ship->IsExcludedFromShipCount())
            continue;
        Vector position;
        ship->GetPosition(&position);
        double dx = (double)placement->m_Position.x - position.x;
        double dy = (double)placement->m_Position.y - position.y;
        double dz = (double)placement->m_Position.z - position.z;
        double distanceSquare = dz * dz + dy * dy + dx * dx;
        if (!(distanceSquare <= radiusSquare))
        {
            if (!(*coneRange > 0.0f))
                continue;
            Vector const v = SubtractVectors(position, placement->m_Position);
            float vx = v.x;
            float vy = v.y;
            float vz = v.z;
            float vSquare = (float)((double)vz * vz +
                                               (double)vy * vy +
                                               (double)vx * vx);
            if (!(FastReciprocalSqrt(vSquare) * vSquare <= *coneRange))
                continue;
            float fx = -placement->m_Orientation.e[0][2];
            float fy = -placement->m_Orientation.e[1][2];
            float fz = -placement->m_Orientation.e[2][2];
            float fSquare = (float)((double)fz * fz +
                                               (double)fy * fy +
                                               (double)fx * fx);
            float dot = (float)((double)vz * fz +
                                           (double)vy * fy +
                                           (double)fx * vx);
            float vLength = (float)(FastReciprocalSqrt(vSquare) * vSquare);
            double fLength = FastReciprocalSqrt(fSquare) * fSquare;
            double cosine = dot / (fLength * vLength);
            if (!(std::cos(0.6108652334660292) <= cosine))
                continue;
        }
        if (classID != nullptr && !ship->HasClassID(classID))
            continue;
        ++count;
    }
    return count;
}

// FUN_06f66c80 (GetSlotTransform = FUN_06efcbe0, result not tested).
void __cdecl PlaceFormationBlocks(std::list<CContentNpcShipParams>* blocks, Formation* formation,
                                  Transform const* placement)
{
    unsigned int formationID = AllocateFormationID();
    int slot = 0;
    for (std::list<CContentNpcShipParams>::iterator it = blocks->begin(); it != blocks->end();
         ++it)
    {
        if (!formation->IsPlayerSlot(slot))
        {
            it->m_FormationSlot = (unsigned int)slot;
            it->m_Formation = formation;
            it->m_FormationID = formationID;
        }
        ++slot;
    }

    // Retail quirk: only GetSlotTransform writes these locals, so a block whose slot it rejects
    // (a player slot left at -1 by pass 1, or an index past the slots) gets the previous
    // block's transform. Declared outside the loop for the same carry-over; retail's first
    // values are indeterminate, the port's are zero.
    Vector slotPosition;
    slotPosition = {0.0f, 0.0f, 0.0f};
    Matrix slotOrientation;
    std::memset(&slotOrientation, 0, sizeof(slotOrientation));
    for (std::list<CContentNpcShipParams>::iterator it = blocks->begin(); it != blocks->end();
         ++it)
    {
        formation->GetSlotTransform(it->m_FormationSlot, &slotPosition, &slotOrientation);

        Vector world;
        GetSpaceMathEngine()->TransformXform(world, *placement, slotPosition);
        it->m_Position = world;

        Matrix orientation;
        GetSpaceMathEngine()->MulMatrix(orientation, placement->rotation, slotOrientation);
        it->m_Orientation = orientation;
    }
}
