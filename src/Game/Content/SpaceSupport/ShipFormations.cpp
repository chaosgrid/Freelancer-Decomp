// The formation helpers of the dock queues and the spawners, declared in ShipFormations.h.
//
// Retail: Content.dll.

#include "ShipFormations.h"

#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "Port/Vc6Sort.h"
#include "Encounters/Formations.h"
#include "NPCs/ContentNpcShip.h"
#include "DockLaunchQueue.h"
#include "DockQueues.h"
#include "GateLocks.h"
#include "Universe/SystemInfo.h"
#include "Common/FLIDMaker.h"
#include "Common/NewCharDB.h"
#include "Common/PubStateGraph.h"
#include "Server/Pub.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

// The whole vector is sorted by the signed slot with Vc6Sort, the original's std::sort, so
// ties keep the original order.
// Retail: 0x06f66220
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

    Vc6Sort::Sort(out->data(), out->data() + out->size(),
                  [](CContentShipBase* a, CContentShipBase* b)
                  {
                      return (int)a->GetFormationSlot() < (int)b->GetFormationSlot();
                  });
}

// The player walk sits inside the system loop (as in the original, the players are
// rescanned per system).
// Retail: 0x06f67660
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

// The CSetPersonalityParams carries only the state graph. A follower without a leader gets
// nothing.
// Retail: 0x06f671a0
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
        params.StateGraphID = pub::StateGraph::GetStateGraph(
            pub::AI::GetStateGraphID(ship->SpaceObjID), pub::StateGraph::ESCORT);
        pub::AI::SubmitState(ship->SpaceObjID, &params);
        pub::AI::UpdateFormationState(ship->SpaceObjID, leader->SpaceObjID, offset);
        return;
    }

    params.StateGraphID = pub::StateGraph::GetStateGraph(
        pub::AI::GetStateGraphID(ship->SpaceObjID), pub::StateGraph::LEADER);
    pub::AI::SubmitState(ship->SpaceObjID, &params);
    unsigned int leaderID = formationID == NO_FORMATION_ID ? 0 : ship->SpaceObjID;
    pub::AI::UpdateFormationState(ship->SpaceObjID, leaderID, offset);
}

// A leader's members are looked up again in their own system; a dissolved member
// gets slot 0, a single leaver slot -1.
// Retail: 0x06f67090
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
            unsigned int memberID = member->SpaceObjID;
            CContentShipBase* live =
                static_cast<CContentShipBase*>(member->GetSystem()->FindShip(memberID));
            if (live != nullptr && live->GetFormationID() != NO_FORMATION_ID)
            {
                CancelDockingBehindLeader(live, live->GetFormationID());
                live->SetFormation(NO_FORMATION_ID, 0, nullptr);
            }
            ResetFormationState(member);
        }
        return;
    }

    if (formationID == NO_FORMATION_ID)
        return;
    ship->SetFormation(NO_FORMATION_ID, 0xffffffff, nullptr);
    ResetFormationState(ship);
}

// Retail: 0x06f66dc0
void __cdecl ReleaseFormationMembers(CContentShipBase* ship, std::list<CContentShipBase*>* ships)
{
    std::vector<CContentShipBase*> members;
    CollectFormationMembers(&members, ship->GetFormationID());
    for (int index = 0; index < (int)members.size(); ++index)
    {
        CContentShipBase* member = members[index];
        unsigned int memberID = member->SpaceObjID;
        if (memberID == ship->SpaceObjID)
            continue;
        CContentPlayerState* player = FindContentPlayerStateByShip(&memberID);
        if (player != nullptr && player->GetShipObject() != nullptr)
            ships->push_back(player->GetShipObject());
        RemoveFromFormation(member);
    }
}

// As in the original: in pass 1 an NPC ship that meets a player slot is skipped without
// advancing slot, so it gets no formation; in pass 2 slot is not advanced, so every player
// shares one slot.
// Retail: 0x06f66ec0
void __cdecl FormFormation(std::list<CContentShipBase*>* ships, Formation* formation,
                           bool releaseLeaderFollowers)
{
    // With no formation (a random encounter pack whose formation does not exist, or none
    // picked) there are no slots; the ships stay as they are.
    if (ships->empty() || formation == nullptr)
        return;

    CContentShipBase* first = ships->front();
    if (first->GetFormationID() != NO_FORMATION_ID && first->IsNpcShip())
        ReleaseFormationMembers(first, ships);

    unsigned int formationID = AllocateFormationID();
    int slot = 0;
    for (std::list<CContentShipBase*>::iterator it = ships->begin(); it != ships->end(); ++it)
    {
        CContentShipBase* ship = *it;
        unsigned int shipID = ship->SpaceObjID;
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
        unsigned int shipID = ship->SpaceObjID;
        if (FindContentPlayerStateByShip(&shipID) == nullptr)
            continue;
        if (!formation->IsPlayerSlot(slot))
        {
            while (slot < (int)formation->Slots.size())
            {
                ++slot;
                if (formation->IsPlayerSlot(slot))
                    break;
            }
        }
        if (slot < (int)formation->Slots.size())
        {
            ship->SetFormation(formationID, (unsigned int)slot, formation);
            ResetFormationState(ship);
        }
    }
}

// Retail: 0x06f67740
void __cdecl RelocateShip(unsigned int const* shipID, unsigned int const* systemID,
                          Vector const* position, Matrix const* orientation)
{
    pub::SpaceObj::Relocate(*shipID, *systemID, *position, *orientation);
    if (*systemID == 0)
        CancelShipDocking(*shipID, 0, false);
    UpdateDockQueues();
}

// x87: unordered takes the random pick.
// Retail: 0x06f682c0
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

// Two paths: single player or NPC-only uses freighter_basic and a player / non-player slot
// match; multiplayer with a player uses multiplayer_freighter and moves the ship's whole
// formation when it leads one.
// As in the original, the leader formation's element 0 is read without an empty test; in the
// multiplayer path the members list is not refreshed per joiner, so several joiners can get
// the same slot (a full formation -> FULL at that joiner).
// Retail: 0x06f66690
FormationRtype __cdecl HandleFormationRequest(unsigned int const* shipID,
                                              unsigned int const* leaderID, CSystemInfo* system)
{
    CContentShipBase* leader = static_cast<CContentShipBase*>(system->FindShip(*leaderID));
    if (leader == nullptr)
        return FORMATION_RTYPE_LEADER_NOT_FOUND;
    CContentShipBase* ship = static_cast<CContentShipBase*>(system->FindShip(*shipID));
    if (ship == nullptr)
        return FORMATION_RTYPE_NOT_FOUND;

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
        return FORMATION_RTYPE_REFUSED;

    if (!playerRules)
    {
        if (leaderFormation == NO_FORMATION_ID)
        {
            leaderFormation = AllocateFormationID();
            leader->SetFormation(leaderFormation, 0, freighterBasic);
            ResetFormationState(leader);
        }
        if (shipFormation == leaderFormation)
            return FORMATION_RTYPE_SELF;

        std::vector<CContentShipBase*> members;
        CollectFormationMembers(&members, leaderFormation);
        CContentShipBase* const first = *members.data();     // no empty test
        if (first->GetFormationSlot() != 0 && first->GetFormationID() != NO_FORMATION_ID)
            return FORMATION_RTYPE_REFUSED;

        CContentPlayerState* const player = FindContentPlayerStateByShip(shipID);
        unsigned int dockTargetID = 0;
        unsigned int firstID = first->SpaceObjID;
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
                    return FORMATION_RTYPE_DOCK_TARGET_LOCKED;
            }
        }

        Formation* const formation = first->GetFormation();
        int const slotCount = (int)formation->Slots.size();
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
            return FORMATION_RTYPE_OK;
        }
        return FORMATION_RTYPE_FULL;
    }

    if (shipPlayer != nullptr && leaderPlayer != nullptr &&
        !shipPlayer->IsGroupMember(leaderPlayer->GetPlayerID()))
        return FORMATION_RTYPE_REFUSED;
    if (shipLeader != nullptr && shipLeader == leaderLeader)
        return FORMATION_RTYPE_SELF;

    formationName = CreateID("multiplayer_freighter");
    Formation* const formation = FindFormation(&formationName);
    if (leaderFormation == NO_FORMATION_ID)
    {
        leaderFormation = AllocateFormationID();
        leader->SetFormation(leaderFormation, 0, formation);
        ResetFormationState(leader);
    }

    std::vector<CContentShipBase*> joining;
    if (shipLeader == ship && shipFormation != NO_FORMATION_ID)
    {
        CollectFormationMembers(&joining, shipFormation);
        for (std::vector<CContentShipBase*>::iterator it = joining.begin(); it != joining.end(); ++it)
        {
            unsigned int const memberID = (*it)->SpaceObjID;
            CContentShipBase* member =
                static_cast<CContentShipBase*>((*it)->GetSystem()->FindShip(memberID));
            if (member == nullptr || member->GetFormationID() == NO_FORMATION_ID)
                continue;
            CancelDockingBehindLeader(member, member->GetFormationID());
            member->SetFormation(NO_FORMATION_ID, 0, nullptr);
        }
    }
    else
    {
        joining.push_back(ship);
    }

    std::vector<CContentShipBase*> members;
    CollectFormationMembers(&members, leaderFormation);
    int const slotCount = (int)formation->Slots.size();
    for (std::vector<CContentShipBase*>::iterator join = joining.begin(); join != joining.end();
         ++join)
    {
        int slot = 0;
        if (slotCount <= 0)
            return FORMATION_RTYPE_FULL;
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
                return FORMATION_RTYPE_FULL;
        }
        (*join)->SetFormation(leaderFormation, (unsigned int)slot, formation);
        ResetFormationState(*join);
    }
    return FORMATION_RTYPE_OK;
}

// Every object of the system's space objects is taken as an NPC ship. The radius test keeps
// the differences unrounded; the cone test rounds V, |V|^2, |F|^2, V.F and |V| to float (fast
// reciprocal square root; cos 35 degrees in double). x87: unordered compares fail.
// Retail: 0x06f67440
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
        double dx = (double)placement->Position.x - position.x;
        double dy = (double)placement->Position.y - position.y;
        double dz = (double)placement->Position.z - position.z;
        double distanceSquare = dz * dz + dy * dy + dx * dx;
        if (!(distanceSquare <= radiusSquare))
        {
            if (!(*coneRange > 0.0f))
                continue;
            Vector const v = SubtractVectors(position, placement->Position);
            float vx = v.x;
            float vy = v.y;
            float vz = v.z;
            float vSquare = (float)((double)vz * vz +
                                               (double)vy * vy +
                                               (double)vx * vx);
            if (!(FastReciprocalSqrt(vSquare) * vSquare <= *coneRange))
                continue;
            float fx = -placement->Orientation.e[0][2];
            float fy = -placement->Orientation.e[1][2];
            float fz = -placement->Orientation.e[2][2];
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

// GetSlotTransform's result is not tested.
// Retail: 0x06f66c80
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
            it->FormationSlot = (unsigned int)slot;
            it->FormationArch = formation;
            it->FormationID = formationID;
        }
        ++slot;
    }

    // As in the original, only GetSlotTransform writes these locals, so a block whose slot it
    // rejects (a player slot left at -1 by pass 1, or an index past the slots) gets the
    // previous block's transform. Declared outside the loop for the same carry-over; the
    // original's first values are indeterminate, here they are zero.
    Vector slotPosition;
    slotPosition = {0.0f, 0.0f, 0.0f};
    Matrix slotOrientation;
    std::memset(&slotOrientation, 0, sizeof(slotOrientation));
    for (std::list<CContentNpcShipParams>::iterator it = blocks->begin(); it != blocks->end();
         ++it)
    {
        formation->GetSlotTransform(it->FormationSlot, &slotPosition, &slotOrientation);

        Vector world;
        GetSpaceMathEngine()->TransformXform(world, *placement, slotPosition);
        it->Position = world;

        Matrix orientation;
        GetSpaceMathEngine()->MulMatrix(orientation, placement->rotation, slotOrientation);
        it->Orientation = orientation;
    }
}
