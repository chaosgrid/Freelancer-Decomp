// Implementation of the dock queues and the formation helpers declared in DockQueues.h.
//
// Retail: Content.dll, TU53 (06f5c760-06f6b840).

// TU54's own 16 static ids; the dock-type tests read the last four (ID_CAN_USE_BERTHS ..
// ID_CAN_USE_LARGE_MOORS).
#include "Core/ContentStaticIds.h"

#include "SpaceSupport/DockQueues.h"

#include "Bases/BaseDB.h"              // FindContentBaseInfo, CContentBase::FindFaction
#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "Core/ContentSort.h"         // ContentSort (the VC6 std::sort of CollectFormationMembers)
#include "Encounters/Formations.h"          // Formation::GetSlotPosition
#include "Guides/Guides.h"              // CContentGuide::Clone / Release (BreakFormationAtDock)
#include "Missions/MissionObjList.h"      // CreateObjListDirective, CObjListDelay, CObjListLaunch
#include "Missions/MissionObject.h"       // MissionDirectiveList (the ref-owning list of BreakFormationAtDock)
#include "NPCs/NpcShip.h"             // CContentNpcShipParams (g_DockLaunchQueues), CContentNpcShip
#include "Universe/SystemInfo.h"
#include "Common/FLIDMaker.h"           // CreateID
#include "Common/NewCharDB.h"      // pub::m_StateGraph::get_state_graph
#include "Server/Pub.h"
#include "Server/Controller.h"   // pub::Controller::_SendMessage
#include "Server/SpaceObjInfo.h"      // EQInfo, TerminalInfo, ActivateEquipment, GetTerminalInfo
#include "Port/BitCast.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>

std::list<DockQueueEntry> g_DockWaitingShips;
std::list<DockQueueEntry> g_DockingShips;
std::vector<DockTerminal> g_DockTerminals;
std::vector<DockTerminal> g_DockTerminalsApplied;
std::map<unsigned int, std::list<CContentNpcShipParams>> g_DockLaunchQueues;

// LAB_06f6eec0: copied from DAT_06fbbcf4.
float g_DockHostileAttitude = -0.6f;

namespace
{

    bool ContainsClass(std::vector<unsigned int> const* classIDs, unsigned int classID)
    {
        // FUN_06eb5f30.
        return std::find(classIDs->begin(), classIDs->end(), classID) != classIDs->end();
    }

    // The terminal-type switch inlined twice in FUN_06f6c580.
    bool DoesTerminalFitClasses(unsigned int terminalType, std::vector<unsigned int> const* classIDs)
    {
        switch (terminalType)
        {
        case TERM_BERTH:
        case TERM_PAD:
        case TERM_RING:
            return ContainsClass(classIDs, ID_CAN_USE_BERTHS);
        case TERM_MOOR_SMALL:
            return ContainsClass(classIDs, ID_CAN_USE_SMALL_MOORS);
        case TERM_MOOR_MEDIUM:
            return ContainsClass(classIDs, ID_CAN_USE_MEDIUM_MOORS);
        case TERM_MOOR_LARGE:
            return ContainsClass(classIDs, ID_CAN_USE_LARGE_MOORS);
        case TERM_JUMP:
        case TERM_AIRLOCK:
            return true;
        default:
            return false;
        }
    }

    // The docking-list scan inlined twice in FUN_06f6c580.
    bool IsDockTerminalInUse(unsigned int dockTargetID, int dockIndex)
    {
        for (std::list<DockQueueEntry>::iterator it = g_DockingShips.begin();
             it != g_DockingShips.end(); ++it)
        {
            if (it->dockIndex == dockIndex && it->dockTargetID == dockTargetID)
                return true;
        }
        return false;
    }

    // FUN_06f6c250's local vector (0x14-byte elements).
    struct DockKick
    {
        CContentShipBase* ship;      // +0x00 null: cancel the docking by id
        unsigned int shipID;         // +0x04 only written (and read) for a null Ship
        unsigned int dockTargetID;   // +0x08
        int dockIndex;               // +0x0c
        bool redock;                // +0x10
    };

    // FUN_06eeaee0 / FUN_06eb7810: each component of the difference is stored as a float;
    // the squares are summed on the x87 stack (kept here in double).
    double DistanceSquared(Vector const& a, Vector const& b)
    {
        float x = a.x - b.x;
        float y = a.y - b.y;
        float z = a.z - b.z;
        return (double)z * z + (double)y * y + (double)x * x;
    }

    // The 0x5f3759df inverse-square-root idiom inlined twice in FUN_06f6bdd0 (one Newton step,
    // times Square).
    double ApproximateSqrt(float storedSquare, double square)
    {
        int const bits = 0x5f3759df - (BitCast<int>(storedSquare) >> 1);
        float const y = BitCast<float>(bits);
        double step = 1.5 - (double)y * y * square * 0.5;
        return step * y * square;
    }
}

// FUN_06f6e530, also inlined in FUN_06f6c250 and FUN_06f6e9d0. A set flag is never cleared
// here.
void __cdecl MarkDockTerminal(unsigned int dockTargetID, int dockIndex, bool occupied)
{
    for (std::vector<DockTerminal>::iterator it = g_DockTerminals.begin();
         it != g_DockTerminals.end(); ++it)
    {
        if (it->dockTargetID == dockTargetID && it->dockIndex == dockIndex)
        {
            if (!it->occupied)
                it->occupied = occupied;
            return;
        }
    }
    DockTerminal terminal;
    terminal.dockTargetID = dockTargetID;
    terminal.dockIndex = dockIndex;
    terminal.occupied = occupied;
    g_DockTerminals.push_back(terminal);
}

// FUN_06f6bbf0.
DockQueueEntry::DockQueueEntry()
    : systemID(0)
    , shipID(0)
    , dockTargetID(0)
    , dockIndex(-1)
    , finishOnClear(false)
    , time(GetContentGameTime())
    , noTimeout(false)
{
}

// FUN_06f601f0.
std::list<DockQueueEntry>::iterator __cdecl FindDockQueueEntry(std::list<DockQueueEntry>* list,
                                                                unsigned int shipID)
{
    for (std::list<DockQueueEntry>::iterator it = list->begin(); it != list->end(); ++it)
    {
        if (it->shipID == shipID)
            return it;
    }
    return list->end();
}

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
        std::list<CContentSpaceObj*>& objects = systemIt->second.m_SpaceObjs;
        for (std::list<CContentSpaceObj*>::iterator objIt = objects.begin(); objIt != objects.end();
             ++objIt)
        {
            CContentShipBase* ship = static_cast<CContentShipBase*>(*objIt);
            if (ship->m_FormationID == formationID)
                out->push_back(ship);
        }
    }

    std::map<unsigned int, std::unique_ptr<CContentPlayerState>>& players = GetContentPlayerStates();
    for (std::map<unsigned int, std::unique_ptr<CContentPlayerState>>::iterator playerIt =
             players.begin();
         playerIt != players.end(); ++playerIt)
    {
        CContentShipBase* ship = playerIt->second->m_ShipObject;
        if (ship != nullptr && ship->m_FormationID == formationID)
            out->push_back(ship);
    }

    ContentSort(out->data(), out->data() + out->size(),
                [](CContentShipBase* a, CContentShipBase* b)
                {
                    return (int)a->m_FormationSlot < (int)b->m_FormationSlot;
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
        std::list<CContentSpaceObj*>& objects = systemIt->second.m_SpaceObjs;
        for (std::list<CContentSpaceObj*>::iterator objIt = objects.begin(); objIt != objects.end();
             ++objIt)
        {
            CContentShipBase* ship = static_cast<CContentShipBase*>(*objIt);
            if (ship->m_FormationID == formationID &&
                (ship->m_FormationSlot == 0 || ship->m_FormationID == NO_FORMATION_ID))
                return ship;
        }

        std::map<unsigned int, std::unique_ptr<CContentPlayerState>>& players = GetContentPlayerStates();
        for (std::map<unsigned int, std::unique_ptr<CContentPlayerState>>::iterator playerIt =
                 players.begin();
             playerIt != players.end(); ++playerIt)
        {
            CContentShipBase* ship = playerIt->second->m_ShipObject;
            if (ship != nullptr && ship->m_FormationID == formationID &&
                (ship->m_FormationSlot == 0 || ship->m_FormationID == NO_FORMATION_ID))
                return ship;
        }
    }
    return nullptr;
}

// FUN_06f6ee40. GetTerminalInfo's result is not tested.
void __cdecl CancelDockingBehindLeader(CContentShipBase* ship, unsigned int formationID)
{
    CContentShipBase* leader = FindFormationLeader(formationID);
    if (leader == nullptr)
        return;

    std::list<DockQueueEntry>::iterator it = g_DockingShips.begin();
    for (; it != g_DockingShips.end(); ++it)
    {
        if (it->shipID == leader->m_SpaceObjID)
            break;
    }
    if (it == g_DockingShips.end())
        return;

    unsigned int dockTargetID = it->dockTargetID;
    pub::SpaceObj::TerminalInfo info;
    pub::SpaceObj::GetTerminalInfo(it->dockTargetID, it->dockIndex, info);
    if (info.value == TERM_JUMP || info.value == TERM_AIRLOCK)
        CancelShipDocking(ship->m_SpaceObjID, dockTargetID, false);
}

// FUN_06f671a0 (slot position FUN_06efcb20). The SetPersonalityParams carries only the state
// graph. A follower without a leader gets nothing.
void __cdecl ResetFormationState(CContentShipBase* ship)
{
    unsigned int formationID = ship->m_FormationID;
    Vector offset;
    offset = {0.0f, 0.0f, 0.0f};
    if (ship->m_Formation != nullptr)
    {
        Vector slotPosition = ship->m_Formation->GetSlotPosition(ship->m_FormationSlot);
        offset = slotPosition;
    }

    pub::AI::CSetPersonalityParams params;
    if (formationID != NO_FORMATION_ID && ship->m_FormationSlot != 0 && ship->m_FormationID != NO_FORMATION_ID)
    {
        CContentShipBase* leader = FindFormationLeader(formationID);
        if (leader == nullptr)
            return;
        params.m_StateGraphID = pub::StateGraph::GetStateGraph(
            pub::AI::GetStateGraphID(ship->m_SpaceObjID), pub::StateGraph::ESCORT);
        pub::AI::SubmitState(ship->m_SpaceObjID, &params);
        pub::AI::UpdateFormationState(ship->m_SpaceObjID, leader->m_SpaceObjID, offset);
        return;
    }

    params.m_StateGraphID = pub::StateGraph::GetStateGraph(
        pub::AI::GetStateGraphID(ship->m_SpaceObjID), pub::StateGraph::LEADER);
    pub::AI::SubmitState(ship->m_SpaceObjID, &params);
    unsigned int leaderID = formationID == NO_FORMATION_ID ? 0 : ship->m_SpaceObjID;
    pub::AI::UpdateFormationState(ship->m_SpaceObjID, leaderID, offset);
}

// FUN_06f67090. A leader's members are looked up again in their own system; a dissolved member
// gets slot 0, a single leaver slot -1.
void __cdecl RemoveFromFormation(CContentShipBase* ship)
{
    unsigned int formationID = ship->m_FormationID;
    if (FindFormationLeader(formationID) == ship)
    {
        std::vector<CContentShipBase*> members;
        CollectFormationMembers(&members, formationID);
        for (int index = 0; index < (int)members.size(); ++index)
        {
            CContentShipBase* member = members[index];
            unsigned int memberID = member->m_SpaceObjID;
            CContentShipBase* live =
                static_cast<CContentShipBase*>(member->GetSystem()->FindShip(memberID));
            if (live != nullptr && live->m_FormationID != NO_FORMATION_ID)
            {
                CancelDockingBehindLeader(live, live->m_FormationID);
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
    CollectFormationMembers(&members, ship->m_FormationID);
    for (int index = 0; index < (int)members.size(); ++index)
    {
        CContentShipBase* member = members[index];
        unsigned int memberID = member->m_SpaceObjID;
        if (memberID == ship->m_SpaceObjID)
            continue;
        CContentPlayerState* player = FindContentPlayerStateByShip(&memberID);
        if (player != nullptr && player->m_ShipObject != nullptr)
            ships->push_back(player->m_ShipObject);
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
    if (first->m_FormationID != NO_FORMATION_ID && first->IsNpcShip())
        ReleaseFormationMembers(first, ships);

    unsigned int formationID = AllocateFormationID();
    int slot = 0;
    for (std::list<CContentShipBase*>::iterator it = ships->begin(); it != ships->end(); ++it)
    {
        CContentShipBase* ship = *it;
        unsigned int shipID = ship->m_SpaceObjID;
        if (FindContentPlayerStateByShip(&shipID) != nullptr)
            continue;
        if (formation->IsPlayerSlot(slot))
            continue;
        if (releaseLeaderFollowers && ship->m_FormationSlot == 0)
            ReleaseFormationMembers(ship, ships);
        ship->SetFormation(formationID, (unsigned int)slot, formation);
        ResetFormationState(ship);
        ++slot;
    }

    for (std::list<CContentShipBase*>::iterator it = ships->begin(); it != ships->end(); ++it)
    {
        CContentShipBase* ship = *it;
        unsigned int shipID = ship->m_SpaceObjID;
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

// FUN_06f6eca0.
bool __cdecl GetShipDockingTarget(unsigned int const* shipID, unsigned int* dockTargetID,
                                  int* dockIndex, unsigned int* outTerminalType)
{
    for (std::list<DockQueueEntry>::iterator it = g_DockingShips.begin(); it != g_DockingShips.end();
         ++it)
    {
        if (it->shipID != *shipID)
            continue;
        *dockIndex = it->dockIndex;
        *dockTargetID = it->dockTargetID;
        if (outTerminalType != nullptr)
        {
            pub::SpaceObj::TerminalInfo info;
            pub::SpaceObj::GetTerminalInfo(it->dockTargetID, *dockIndex, info);
            *outTerminalType = info.value;
        }
        return true;
    }
    return false;
}

// FUN_06f6dff0. Deviation: retail writes only Type and the flag byte of EQInfo; the port
// zero-fills the rest.
void __cdecl SetDockEquipment(unsigned int shipID, bool on, bool formation, CSystemInfo* system)
{
    pub::SpaceObj::EQInfo info;
    std::memset(&info, 0, sizeof(info));
    info.type = pub::SpaceObj::EQINFO_TYPE_DOCKING_LIGHTS;
    info.equipID = on ? 1 : 0;

    if (!formation)
    {
        pub::SpaceObj::ActivateEquipment(shipID, &info);
        return;
    }

    CContentShipBase* ship = static_cast<CContentShipBase*>(system->FindShip(shipID));
    if (ship == nullptr)
        return;

    std::vector<CContentShipBase*> members;
    CollectFormationMembers(&members, ship->m_FormationID);
    if (members.empty())
        members.push_back(ship);
    for (int index = 0; index < (int)members.size(); ++index)
        pub::SpaceObj::ActivateEquipment(members[index]->m_SpaceObjID, &info);
}

// FUN_06f6e810. The system is looked up at the first matching entry of either list and
// reused. With bFormation the ship is not null-tested.
void __cdecl CancelShipDocking(unsigned int shipID, unsigned int passThrough, bool formation)
{
    CSystemInfo* system = nullptr;

    std::list<DockQueueEntry>::iterator it = FindDockQueueEntry(&g_DockWaitingShips, shipID);
    while (it != g_DockWaitingShips.end())
    {
        if (it->shipID != shipID)
        {
            ++it;
            continue;
        }
        if (system == nullptr)
            system = FindSystemInfo(&it->systemID);
        SetDockEquipment(it->shipID, false, true, system);
        it = g_DockWaitingShips.erase(it);
    }

    it = FindDockQueueEntry(&g_DockingShips, shipID);
    if (it != g_DockingShips.end())
    {
        pub::SpaceObj::Dock(shipID, it->dockTargetID, -1, DOCK_HOST_RESPONSE_NO_TERMINAL);
        while (it != g_DockingShips.end())
        {
            if (it->shipID != shipID)
            {
                ++it;
                continue;
            }
            if (system == nullptr)
                system = FindSystemInfo(&it->systemID);
            FinishDocking(&it);
        }
    }

    if (system == nullptr || !formation)
        return;

    CContentShipBase* ship = static_cast<CContentShipBase*>(system->FindShip(shipID));
    std::vector<CContentShipBase*> members;
    CollectFormationMembers(&members, ship->m_FormationID);
    for (int index = 0; index < (int)members.size(); ++index)
    {
        unsigned int memberID = members[index]->m_SpaceObjID;
        if (memberID != shipID)
            CancelShipDocking(memberID, passThrough, false);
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

// FUN_06f6c250. A docking entry times out after 90 s (DAT_06fbbd20): a gone ship is cancelled
// by id, a leader or formation-less ship cancels its directive and docks again, a follower
// gets nothing. The kicks run after the list walk.
void __cdecl UpdateDockQueues()
{
    std::vector<DockKick> kicks;

    std::list<DockQueueEntry>::iterator it = g_DockingShips.begin();
    while (it != g_DockingShips.end())
    {
        DockQueueEntry& entry = *it;
        if (!entry.noTimeout && !entry.finishOnClear)
        {
            double now = GetContentGameTime();
            // x87: unordered does not time out.
            if (GetContentTimeDistance(&now, &entry.time) > 90.0)
            {
                CSystemInfo* system = FindSystemInfo(&entry.systemID);
                CContentShipBase* ship =
                    static_cast<CContentShipBase*>(system->FindShip(entry.shipID));
                if (ship == nullptr)
                {
                    DockKick kick;
                    kick.ship = nullptr;
                    kick.shipID = entry.shipID;
                    kick.dockTargetID = entry.dockTargetID;
                    kick.dockIndex = entry.dockIndex;
                    kick.redock = false;
                    kicks.push_back(kick);
                }
                else if (ship->m_FormationSlot == 0 || ship->m_FormationID == NO_FORMATION_ID)
                {
                    DockKick kick;
                    kick.ship = ship;
                    kick.shipID = 0;   // +0x04 left unwritten by retail
                    kick.dockTargetID = entry.dockTargetID;
                    kick.dockIndex = entry.dockIndex;
                    kick.redock = true;
                    kicks.push_back(kick);
                }
                ++it;
                continue;
            }
        }

        if (IsShipAtDockPoint(entry.systemID, &entry.shipID, &entry.dockTargetID, &entry.dockIndex))
        {
            MarkDockTerminal(entry.dockTargetID, entry.dockIndex, true);
            ++it;
            continue;
        }
        if (entry.finishOnClear)
        {
            FinishDocking(&it);
            continue;
        }
        MarkDockTerminal(entry.dockTargetID, entry.dockIndex, false);
        ++it;
    }

    for (int index = 0; index < (int)kicks.size(); ++index)
    {
        DockKick& kick = kicks[index];
        if (kick.ship == nullptr)
        {
            CancelShipDocking(kick.shipID, kick.dockTargetID, false);
            continue;
        }
        pub::AI::CDirectiveCancelOp cancel;
        pub::AI::SubmitDirective(kick.ship->m_SpaceObjID, &cancel);
        if (kick.redock)
        {
            pub::AI::CDirectiveDockOp dock;
            dock.m_DockObjectID = kick.dockTargetID;
            pub::AI::SubmitDirective(kick.ship->m_SpaceObjID, &dock);
        }
    }
}

// FUN_06f6e9d0. The launch-queue lookup is map operator[] (it inserts an empty queue). A
// granted gate / airlock / jump hole (type & 0xc40) takes the followers along, any other
// target breaks the formation up; response 3 keeps the waiting entry.
void __cdecl FinishDocking(std::list<DockQueueEntry>::iterator* it)
{
    DockQueueEntry& finished = **it;
    if (g_DockLaunchQueues[finished.dockTargetID].empty())
        MarkDockTerminal(finished.dockTargetID, finished.dockIndex, false);
    *it = g_DockingShips.erase(*it);

    std::list<DockQueueEntry>::iterator wait = g_DockWaitingShips.begin();
    while (wait != g_DockWaitingShips.end())
    {
        int dockIndex = -1;
        int response = DOCK_HOST_RESPONSE_NO_TERMINAL;
        unsigned int targetType = 0;
        if (pub::SpaceObj::GetType(wait->dockTargetID, targetType) == 0)
        {
            if ((targetType & OBJ_DOCKING_RING) != 0)
                dockIndex = wait->finishOnClear ? 1 : 0;
            response = TryStartDocking(wait->systemID, &wait->shipID, &wait->dockTargetID,
                                       &dockIndex, wait->noTimeout);
            if (response == DOCK_HOST_RESPONSE_PROCEED)
            {
                // The radio chatter of a granted dock (DAT_06fd1c08, FUN_06ee8d70; its float
                // result is dropped). System is not null-tested before FindShip.
                CGcsDockGrantedEvent event;
                event.m_System = FindSystemInfo(&wait->systemID);
                if (dockIndex != -1)
                {
                    pub::SpaceObj::TerminalInfo info;
                    pub::SpaceObj::GetTerminalInfo(wait->dockTargetID, dockIndex, info);
                    event.m_DockType = info.value;
                }
                else
                {
                    CContentShipBase* ship =
                        static_cast<CContentShipBase*>(event.m_System->FindShip(wait->shipID));
                    event.m_DockType = (unsigned int)(
                        GetDockTypeForClasses(&wait->dockTargetID, &ship->m_ClassIDs));
                }
                event.m_Speaker = wait->dockTargetID;
                event.m_Listener = wait->shipID;
                event.m_DockIndex = dockIndex;
                event.m_Response = DOCK_HOST_RESPONSE_PROCEED;
                event.m_WaitedInQueue = true;
                g_GcsConversations.QueueConversation(&event);
                unsigned int dockTargetType = 0;
                pub::SpaceObj::GetType(wait->dockTargetID, dockTargetType);
                pub::SpaceObj::Dock(wait->shipID, wait->dockTargetID, dockIndex, DOCK_HOST_RESPONSE_PROCEED);
                if ((dockTargetType & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) == 0)
                    BreakFormationAtDock(&wait->systemID, &wait->shipID, false, true);
                else
                {
                    DockFormationFollowers(&wait->systemID, &wait->shipID, &wait->dockTargetID,
                                           &dockIndex);
                }
                wait = g_DockWaitingShips.erase(wait);
                continue;
            }
        }

        switch (response)
        {
        case DOCK_HOST_RESPONSE_DENIED_HOSTILE:
        case DOCK_HOST_RESPONSE_ACCESS_DENIED:
        case DOCK_HOST_RESPONSE_NO_FITTING_TERMINAL:
        case DOCK_HOST_RESPONSE_NO_TERMINAL:
            pub::SpaceObj::Dock(wait->shipID, wait->dockTargetID, -1,
                                (DockHostResponse)response);
            wait = g_DockWaitingShips.erase(wait);
            break;
        case DOCK_HOST_RESPONSE_BUSY:
            ++wait;
            break;
        default:
            // Retail does not advance here (unreachable: TryStartDocking returns 1..5).
            break;
        }
    }
}

// FUN_06f6d820. FindSystemInfo is not null-tested.
int __cdecl TryStartDocking(unsigned int systemID, unsigned int const* shipID,
                            unsigned int const* dockTargetID, int* dockIndex, bool noTimeout)
{
    CSystemInfo* system = FindSystemInfo(&systemID);
    CContentShipBase* ship = static_cast<CContentShipBase*>(system->FindShip(*shipID));
    if (ship == nullptr)
        return DOCK_HOST_RESPONSE_NO_TERMINAL;

    Vector position;
    ship->GetPosition(&position);
    int shipRep = ship->m_ReputationHandle->GetReputation();
    int response = CheckDockPermission(&ship->m_ClassIDs, &shipRep, shipID, &position,
                                       dockTargetID, dockIndex);
    if (response != DOCK_HOST_RESPONSE_PROCEED)
        return response;

    DockQueueEntry entry;
    entry.time = GetContentGameTime();
    entry.systemID = systemID;
    entry.shipID = ship->m_SpaceObjID;
    entry.dockTargetID = *dockTargetID;
    entry.dockIndex = *dockIndex;
    entry.finishOnClear = false;
    entry.noTimeout = noTimeout;
    g_DockingShips.push_back(entry);
    return response;
}

// FUN_06f6c920 (CanDockAt = FUN_06f47d10). x87: an unordered attitude refuses. The chosen
// terminal's TerminalInfo is fetched but unused; the motion threshold 0.01 is DAT_06fb7a88.
int __cdecl CheckDockPermission(std::vector<unsigned int> const* classIDs, int const* shipRep,
                                unsigned int const* shipID, Vector const* position,
                                unsigned int const* dockTargetID, int* dockIndex)
{
    CContentPlayerState* player = FindContentPlayerStateByShip(shipID);
    bool playerMayDock = true;
    if (player != nullptr)
        playerMayDock = player->CanDockAt(*dockTargetID);

    if (IsGateLockedForShip(*shipID, *dockTargetID) || (player != nullptr && !playerMayDock))
    {
        if (player != nullptr)
        {
            unsigned int messageID;
            if (player->GetLiveMission() != 0 && !playerMayDock)
                messageID = pub::GetNicknameID("dock_disallowed");
            else
                messageID = pub::GetNicknameID("info_access_denied");
            pub::Player::SendNNMessage(player->m_PlayerID, messageID);
        }
        *dockIndex = -1;
        return DOCK_HOST_RESPONSE_ACCESS_DENIED;
    }

    unsigned int targetType = 0;
    pub::SpaceObj::GetType(*dockTargetID, targetType);
    if ((targetType & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) == 0)
    {
        float attitude = 1.0f;
        if (*shipRep != -1)
        {
            int targetRep = 0;
            pub::SpaceObj::GetRep(*dockTargetID, targetRep);
            pub::Reputation::GetAttitude(targetRep, *shipRep, attitude);
        }
        if (!(attitude > g_DockHostileAttitude))
        {
            *dockIndex = -1;
            if (player != nullptr)
                pub::Player::SendNNMessage(player->m_PlayerID,
                                           pub::GetNicknameID("nnv_dock_denied_destination_hostile"));
            return DOCK_HOST_RESPONSE_DENIED_HOSTILE;
        }
    }

    DropPlayersLockedOutOfGate(shipID, dockTargetID);
    int response = ChooseDockTerminal(classIDs, dockTargetID, position, dockIndex);
    if (response != DOCK_HOST_RESPONSE_PROCEED)
        return response;

    pub::SpaceObj::TerminalInfo info;
    pub::SpaceObj::GetTerminalInfo(*dockTargetID, *dockIndex, info);
    Vector linear;
    Vector angular;
    if (pub::SpaceObj::GetMotion(*dockTargetID, linear, angular) != 0)
        return DOCK_HOST_RESPONSE_PROCEED;
    double linearSpeed = std::sqrt((double)linear.y * linear.y +
                                   (double)linear.z * linear.z +
                                   (double)linear.x * linear.x);
    if (linearSpeed > 0.01)
        return DOCK_HOST_RESPONSE_BUSY;
    double angularSpeed = std::sqrt((double)angular.y * angular.y +
                                    (double)angular.z * angular.z +
                                    (double)angular.x * angular.x);
    if (angularSpeed > 0.01)
        return DOCK_HOST_RESPONSE_BUSY;
    return DOCK_HOST_RESPONSE_PROCEED;
}

// FUN_06f6c580. With index -1 the terminals are walked until GetTerminalInfo fails (failing at
// 0 -> 5); none fitting -> 2, none free -> 3. The nearest pick needs a strictly smaller squared
// distance (GetHardpoint results not tested); without a Position a random candidate
// (rand() * n / 32768, no rand() for one). Every refusal also stores -1.
int __cdecl ChooseDockTerminal(std::vector<unsigned int> const* classIDs,
                               unsigned int const* dockTargetID, Vector const* position,
                               int* dockIndex)
{
    std::list<int> candidates;
    pub::SpaceObj::TerminalInfo info;

    if (*dockIndex == -1)
    {
        int index = 0;
        if (pub::SpaceObj::GetTerminalInfo(*dockTargetID, 0, info) != 0)
        {
            *dockIndex = -1;
            return DOCK_HOST_RESPONSE_NO_TERMINAL;
        }
        bool anyFits = false;
        do
        {
            if (DoesTerminalFitClasses(info.value, classIDs))
            {
                anyFits = true;
                if (!IsDockTerminalInUse(*dockTargetID, index))
                    candidates.push_back(index);
            }
            ++index;
        } while (pub::SpaceObj::GetTerminalInfo(*dockTargetID, index, info) == 0);
        if (!anyFits)
        {
            *dockIndex = -1;
            return DOCK_HOST_RESPONSE_NO_FITTING_TERMINAL;
        }
    }
    else
    {
        if (pub::SpaceObj::GetTerminalInfo(*dockTargetID, *dockIndex, info) != 0)
        {
            *dockIndex = -1;
            return DOCK_HOST_RESPONSE_NO_TERMINAL;
        }
        if (!DoesTerminalFitClasses(info.value, classIDs))
        {
            *dockIndex = -1;
            return DOCK_HOST_RESPONSE_NO_FITTING_TERMINAL;
        }
        if (!IsDockTerminalInUse(*dockTargetID, *dockIndex))
            candidates.push_back(*dockIndex);
    }

    if (candidates.empty())
    {
        *dockIndex = -1;
        return DOCK_HOST_RESPONSE_BUSY;
    }

    if (*dockIndex == -1 && position != nullptr)
    {
        int bestIndex = -1;
        float bestDistance = FLT_MAX;
        // Retail keeps one local across the loop and overwrites it with the difference; a
        // failed GetHardpoint (Common 0630ef30 writes nothing) leaves the previous difference
        // in it, as here. Deviation: before the first call the retail slot is stack residue;
        // the port starts it at zero.
        Vector work;
        work = {0.0f, 0.0f, 0.0f};
        for (std::list<int>::iterator it = candidates.begin(); it != candidates.end(); ++it)
        {
            pub::SpaceObj::GetTerminalInfo(*dockTargetID, *it, info);
            pub::SpaceObj::GetHardpoint(*dockTargetID, info.name, &work, nullptr);
            work.x = work.x - position->x;
            work.y = work.y - position->y;
            work.z = work.z - position->z;
            // x87 sum order (x*x + z*z) + y*y.
            double distance = (double)work.x * work.x +
                              (double)work.z * work.z +
                              (double)work.y * work.y;
            if (distance < bestDistance)
            {
                bestIndex = *it;
                bestDistance = (float)distance;
            }
        }
        *dockIndex = bestIndex;
        return DOCK_HOST_RESPONSE_PROCEED;
    }

    int count = (int)candidates.size();
    int pick = 0;
    if (count - 1 != 0)
        pick = rand() * count / 32768;
    std::list<int>::iterator chosen = candidates.begin();
    for (; pick != 0; --pick)
        ++chosen;
    *dockIndex = *chosen;
    return DOCK_HOST_RESPONSE_PROCEED;
}

// FUN_06f6bdd0. Constants: 40000 DAT_06fbbcfc, 6250000 DAT_06fbbd00, 250000 DAT_06fbbd04, 10
// DAT_06fbbd18, 25 / 5000 DAT_06fbbd10 / DAT_06fbbd08, 1.85 DAT_06fbbcf8. A berth (6) also
// accepts a ship on the segment from the hardpoint to 5000 behind it. x87: every unordered
// compare is false.
bool __cdecl IsShipAtDockPoint(unsigned int systemID, unsigned int const* shipID,
                               unsigned int const* dockTargetID, int const* dockIndex)
{
    pub::SpaceObj::TerminalInfo info;
    if (pub::SpaceObj::GetTerminalInfo(*dockTargetID, *dockIndex, info) != 0)
        return false;
    Vector hardpoint;
    Matrix hardpointOrientation;
    if (pub::SpaceObj::GetHardpoint(*dockTargetID, info.name, &hardpoint, &hardpointOrientation) != 0)
        return false;
    CSystemInfo* system = FindSystemInfo(&systemID);
    if (system->FindShip(*shipID) == nullptr)
        return false;
    Vector shipPosition;
    Matrix shipOrientation;
    if (pub::SpaceObj::GetLocation(*shipID, shipPosition, shipOrientation) != 0)
        return false;

    switch (info.value)
    {
    case TERM_BERTH:
    case TERM_MOOR_SMALL:
    case TERM_MOOR_MEDIUM:
    case TERM_MOOR_LARGE:
    {
        // The one call of FUN_06eeaee0 here; x87 sum order (z*z + y*y) + x*x.
        Vector const delta = SubtractVectors(shipPosition, hardpoint);
        return ((double)delta.z * delta.z + (double)delta.y * delta.y) +
                   (double)delta.x * delta.x < 40000.0f;
    }
    case TERM_JUMP:
        return DistanceSquared(shipPosition, hardpoint) < 6250000.0f;
    case TERM_AIRLOCK:
        return DistanceSquared(shipPosition, hardpoint) < 250000.0f;
    case TERM_RING:
        break;
    default:
        return false;
    }

    if (std::fabs((double)hardpoint.x - shipPosition.x) < 10.0 &&
        std::fabs((double)hardpoint.z - shipPosition.z) < 10.0)
        return true;

    Transform hardpointXform;
    hardpointXform.rotation = hardpointOrientation;
    hardpointXform.translation = hardpoint;
    Vector back;
    back = {0.0f, 0.0f, -5000.0f};
    Vector farPoint;
    ContentMathEngine()->TransformXform(farPoint, hardpointXform, back);
    Vector farObject;
    farObject = farPoint;

    double toFarSquare = DistanceSquared(shipPosition, farObject);
    float toFarStored = (float)toFarSquare;
    double toHardpointSquare = DistanceSquared(shipPosition, hardpoint);
    double toHardpoint = ApproximateSqrt((float)toHardpointSquare, toHardpointSquare);
    double toFar = ApproximateSqrt(toFarStored, toFarStored);
    if (std::fabs(5000.0f - (toFar + toHardpoint)) < 25.0)
        return true;

    float radius = 0.0f;
    Vector center;
    pub::SpaceObj::GetRadius(*dockTargetID, radius, center);
    // Unlike FUN_06eb7810, the three differences are not rounded to float here.
    double const deltaX = (double)shipPosition.x - hardpoint.x;
    double const deltaY = (double)shipPosition.y - hardpoint.y;
    double const deltaZ = (double)shipPosition.z - hardpoint.z;
    double distanceSquare = deltaZ * deltaZ + deltaY * deltaY + deltaX * deltaX;
    double distance = ApproximateSqrt((float)distanceSquare, distanceSquare);
    return (double)radius * 1.85f > distance;
}

// FUN_06f6e420. GetType's result is not tested; Server's GetType zeroes the type first, so a
// failure reads 0.
int __cdecl GetDockTypeForClasses(unsigned int const* dockTargetID,
                                  std::vector<unsigned int> const* classIDs)
{
    unsigned int targetType = 0;
    pub::SpaceObj::GetType(*dockTargetID, targetType);
    if ((targetType & (OBJ_JUMP_GATE | OBJ_JUMP_HOLE)) != 0)
        return 7;
    if ((targetType & OBJ_AIRLOCK_GATE) != 0)
        return 8;
    if ((targetType & OBJ_DOCKING_RING) != 0)
        return ContainsClass(classIDs, ID_CAN_USE_BERTHS) ? 6 : 0;
    if (ContainsClass(classIDs, ID_CAN_USE_BERTHS))
        return 1;
    if (ContainsClass(classIDs, ID_CAN_USE_SMALL_MOORS))
        return 3;
    if (ContainsClass(classIDs, ID_CAN_USE_MEDIUM_MOORS))
        return 4;
    return ContainsClass(classIDs, ID_CAN_USE_LARGE_MOORS) ? 5 : 0;
}

// FUN_06f6dd80. FindSystemInfo / FindShip are not null-tested. Element 0 (the sorted leader)
// is skipped.
void __cdecl DockFormationFollowers(unsigned int const* systemID, unsigned int const* shipID,
                                    unsigned int const* dockTargetID, int const* dockIndex)
{
    CSystemInfo* system = FindSystemInfo(systemID);
    CContentShipBase* ship = static_cast<CContentShipBase*>(system->FindShip(*shipID));
    std::vector<CContentShipBase*> members;
    CollectFormationMembers(&members, ship->m_FormationID);
    for (int index = 1; index < (int)members.size(); ++index)
    {
        DockQueueEntry entry;
        entry.time = GetContentGameTime();
        entry.systemID = *systemID;
        entry.shipID = members[index]->m_SpaceObjID;
        entry.dockTargetID = *dockTargetID;
        entry.dockIndex = *dockIndex;
        entry.finishOnClear = false;
        entry.noTimeout = false;
        g_DockingShips.push_back(entry);
        unsigned int memberID = members[index]->m_SpaceObjID;
        pub::SpaceObj::Dock(memberID, *dockTargetID, *dockIndex, DOCK_HOST_RESPONSE_PROCEED);
    }
}

// FUN_06f6df00. The ship is not null-tested.
bool __cdecl IsPlayerInShipFormation(CSystemInfo* system, unsigned int shipID)
{
    if (FindContentPlayerStateByShip(&shipID) != nullptr)
        return true;
    std::vector<CContentShipBase*> members;
    CContentShipBase* ship = static_cast<CContentShipBase*>(system->FindShip(shipID));
    CollectFormationMembers(&members, ship->m_FormationID);
    for (std::vector<CContentShipBase*>::iterator it = members.begin(); it != members.end(); ++it)
    {
        unsigned int memberID = (*it)->m_SpaceObjID;
        if (FindContentPlayerStateByShip(&memberID) != nullptr)
            return true;
    }
    return false;
}

// FUN_06f6ed10. The leader is not null-tested, nor GetTerminalInfo's status.
void __cdecl FollowLeaderIntoDock(CContentShipBase* ship)
{
    if (ship->m_FormationSlot == 0 || ship->m_FormationID == NO_FORMATION_ID)
        return;
    CContentShipBase* leader = FindFormationLeader(ship->m_FormationID);
    unsigned int const leaderID = leader->m_SpaceObjID;
    std::list<DockQueueEntry>::iterator it = g_DockingShips.begin();
    while (it != g_DockingShips.end() && it->shipID != leaderID)
        ++it;
    if (it == g_DockingShips.end())
        return;

    unsigned int dockTargetID = it->dockTargetID;
    int const dockIndex = it->dockIndex;
    pub::SpaceObj::TerminalInfo info;
    pub::SpaceObj::GetTerminalInfo(it->dockTargetID, dockIndex, info);
    if (info.value != TERM_JUMP && info.value != TERM_AIRLOCK)
        return;

    DockQueueEntry entry;
    entry.time = GetContentGameTime();
    entry.systemID = ship->GetSystem()->m_SystemID;
    entry.shipID = ship->m_SpaceObjID;
    entry.dockTargetID = dockTargetID;
    entry.dockIndex = dockIndex;
    entry.finishOnClear = false;
    entry.noTimeout = false;
    g_DockingShips.push_back(entry);
    unsigned int shipID = ship->m_SpaceObjID;
    pub::SpaceObj::Dock(shipID, dockTargetID, dockIndex, DOCK_HOST_RESPONSE_PROCEED);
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

    unsigned int leaderFormation = leader->m_FormationID;
    unsigned int const shipFormation = ship->m_FormationID;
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
        if (first->m_FormationSlot != 0 && first->m_FormationID != NO_FORMATION_ID)
            return -8;

        CContentPlayerState* const player = FindContentPlayerStateByShip(shipID);
        unsigned int dockTargetID = 0;
        unsigned int firstID = first->m_SpaceObjID;
        int dockIndex = 0;
        GetShipDockingTarget(&firstID, &dockTargetID, &dockIndex, nullptr);
        if ((dockTargetID & ID_VALUE_MASK) != 0)
        {
            unsigned int targetType = 0;
            pub::SpaceObj::GetType(dockTargetID, targetType);
            if (player != nullptr)
            {
                unsigned int playerID = player->m_PlayerID;
                if (IsContentGateLocked(&playerID, &dockTargetID) ||
                    (targetType & (OBJ_DOCKING_RING | OBJ_STATION)) != 0)
                    return -9;
            }
        }

        Formation* const formation = first->m_Formation;
        int const slotCount = (int)formation->m_Slots.size();
        for (int slot = 0; slot < slotCount; ++slot)
        {
            bool taken = false;
            for (std::vector<CContentShipBase*>::iterator it = members.begin(); it != members.end();
                 ++it)
            {
                if ((*it)->m_FormationSlot == (unsigned int)slot)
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
            ship->SetFormation(first->m_FormationID, (unsigned int)slot, formation);
            return 0;
        }
        return -5;
    }

    if (shipPlayer != nullptr && leaderPlayer != nullptr &&
        !shipPlayer->IsGroupMember(leaderPlayer->m_PlayerID))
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
            unsigned int const memberID = (*it)->m_SpaceObjID;
            CContentShipBase* member =
                static_cast<CContentShipBase*>((*it)->GetSystem()->FindShip(memberID));
            if (member == nullptr || member->m_FormationID == NO_FORMATION_ID)
                continue;
            CancelDockingBehindLeader(member, member->m_FormationID);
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
                if ((*it)->m_FormationSlot == (unsigned int)slot)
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

// FUN_06f6e110. GetType's status is not tested; with index -1 FindShip is not null-tested.
// On 3 a player's ship, a ship with a player in its formation, or a space object of creation
// kind 0 / 1 (+0x1b4 read whatever the object is) queues behind the players already waiting;
// any other ship goes to the end.
int HandleDockRequest(DockRequest const* request)
{
    unsigned int targetType = 0;
    pub::SpaceObj::GetType(request->dockTargetID, targetType);
    int dockIndex = (targetType & OBJ_DOCKING_RING) != 0 ? 0 : -1;
    int const response = TryStartDocking(request->systemID, &request->shipID,
                                         &request->dockTargetID, &dockIndex,
                                         request->noTimeout);
    CSystemInfo* system = FindSystemInfo(&request->systemID);

    if (response != DOCK_HOST_RESPONSE_NO_TERMINAL)
    {
        CGcsDockGrantedEvent event;
        event.m_System = system;
        if (dockIndex != -1)
        {
            pub::SpaceObj::TerminalInfo info;
            pub::SpaceObj::GetTerminalInfo(request->dockTargetID, dockIndex, info);
            event.m_DockType = info.value;
        }
        else
        {
            CContentShipBase* ship =
                static_cast<CContentShipBase*>(system->FindShip(request->shipID));
            event.m_DockType = (unsigned int)(
                GetDockTypeForClasses(&request->dockTargetID, &ship->m_ClassIDs));
        }
        event.m_Speaker = request->dockTargetID;
        event.m_Listener = request->shipID;
        event.m_DockIndex = dockIndex;
        event.m_Response = response;
        g_GcsConversations.QueueConversation(&event);
    }

    if (response == DOCK_HOST_RESPONSE_PROCEED)
    {
        unsigned int dockTargetType = 0;
        pub::SpaceObj::GetType(request->dockTargetID, dockTargetType);
        pub::SpaceObj::Dock(request->shipID, request->dockTargetID, dockIndex,
                            DOCK_HOST_RESPONSE_PROCEED);
        if ((dockTargetType & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) != 0)
        {
            DockFormationFollowers(&request->systemID, &request->shipID, &request->dockTargetID,
                                   &dockIndex);
        }
        else
        {
            bool const releasePlayers = (dockTargetType & (OBJ_DOCKING_RING | OBJ_STATION)) != 0;
            BreakFormationAtDock(&request->systemID, &request->shipID, false,
                                 releasePlayers);
        }
        return response;
    }

    if (response == DOCK_HOST_RESPONSE_BUSY)
    {
        DockQueueEntry entry;
        entry.time = GetContentGameTime();
        entry.systemID = request->systemID;
        entry.shipID = request->shipID;
        entry.dockTargetID = request->dockTargetID;
        entry.dockIndex = dockIndex;
        entry.finishOnClear = false;
        entry.noTimeout = false;

        bool behindPlayers = FindContentPlayerStateByShip(&entry.shipID) != nullptr ||
                              IsPlayerInShipFormation(system, entry.shipID);
        if (!behindPlayers)
        {
            CContentNpcShip* object =
                static_cast<CContentNpcShip*>(system->FindSpaceObj(entry.shipID));
            behindPlayers = object != nullptr &&
                             (object->m_CreationKind == 0 || object->m_CreationKind == 1);
        }
        std::list<DockQueueEntry>::iterator position = g_DockWaitingShips.end();
        if (behindPlayers)
        {
            position = g_DockWaitingShips.begin();
            while (position != g_DockWaitingShips.end() &&
                   FindContentPlayerStateByShip(&position->shipID) != nullptr)
                ++position;
        }
        g_DockWaitingShips.insert(position, entry);
        pub::SpaceObj::Dock(request->shipID, request->dockTargetID, -1, DOCK_HOST_RESPONSE_BUSY);
        return response;
    }

    if (response == DOCK_HOST_RESPONSE_NO_FITTING_TERMINAL || response == DOCK_HOST_RESPONSE_ACCESS_DENIED ||
        response == DOCK_HOST_RESPONSE_DENIED_HOSTILE || response == DOCK_HOST_RESPONSE_NO_TERMINAL)
    {
        pub::SpaceObj::Dock(request->shipID, request->dockTargetID, dockIndex,
                            (DockHostResponse)response);
    }
    return response;
}

// FUN_06f6d920. The system is not null-tested, nor the player state of a non-NPC member.
// Deviations: retail reads the leader's guide at +0x178 whatever the ship is (for a player's
// ship the low dword of CalmSince); the port reads a guide from NPC ships only. Type 0x13 also
// names InstantTradelane directives (GetType ICF-shared): retail copies their bytes (and 20
// bytes past the end of the 0x124-byte object) as a DockOp with their own OpType 15, which
// Server's SubmitDirective (06d5cbb0) answers with 5 for a player's ship without sending
// anything; the port copies Dock directives only, so neither gives a dock order.
void __cdecl BreakFormationAtDock(unsigned int const* systemID, unsigned int const* shipID,
                                  bool redirectPlayers, bool releasePlayers)
{
    std::vector<CContentShipBase*> members;
    CSystemInfo* system = FindSystemInfo(systemID);
    CContentShipBase* leader = static_cast<CContentShipBase*>(system->FindShip(*shipID));
    if (leader == nullptr)
        return;
    if (leader->m_FormationSlot != 0 && leader->m_FormationID != NO_FORMATION_ID)
        return;
    CollectFormationMembers(&members, leader->m_FormationID);
    if (members.size() <= 1)
        return;

    std::vector<CContentShipBase*> npcMembers;
    std::vector<CContentShipBase*> playerMembers;
    for (int index = 1; index < (int)members.size(); ++index)
    {
        CContentSpaceObj* object = system->FindSpaceObj(members[index]->m_SpaceObjID);
        if (object != nullptr)
        {
            npcMembers.push_back(static_cast<CContentShipBase*>(object));
            continue;
        }
        unsigned int memberID = members[index]->m_SpaceObjID;
        playerMembers.push_back(FindContentPlayerStateByShip(&memberID)->m_ShipObject);
    }

    for (int index = 0; index < (int)npcMembers.size(); ++index)
    {
        CContentNpcShip* member = static_cast<CContentNpcShip*>(npcMembers[index]);
        RemoveFromFormation(member);
        member->FollowDirectivesOf(leader);
        CContentGuide* leaderGuide =
            leader->IsNpcShip() ? static_cast<CContentNpcShip*>(leader)->GetGuide() : nullptr;
        if (leaderGuide == nullptr)
            continue;
        member->SetGuide(leaderGuide->Clone(), true, false);
        member->GetGuide()->Release();
    }

    if (!releasePlayers && !redirectPlayers)
        return;
    for (int index = 0; index < (int)playerMembers.size(); ++index)
        RemoveFromFormation(playerMembers[index]);
    if (!redirectPlayers || playerMembers.empty())
        return;

    for (int index = 0; index < (int)playerMembers.size(); ++index)
    {
        CContentShipBase* player = playerMembers[index];
        // The copy lives in a list that owns its references (retail unwind FUN_06ecfa90).
        MissionDirectiveList directives;
        directives.m_Items = leader->CopyDirectives();
        std::list<DockQueueEntry>::iterator entry =
            FindDockQueueEntry(&g_DockingShips, player->m_SpaceObjID);
        if (!directives.m_Items.empty())
        {
            CObjListDock* dock = directives.m_Items.front()->GetType() == OBJLIST_DOCK
                                     ? dynamic_cast<CObjListDock*>(directives.m_Items.front())
                                     : nullptr;
            if (dock != nullptr)
            {
                pub::AI::CDirectiveDockOp op(dock->m_Op);
                if (entry != g_DockingShips.end())
                {
                    op.m_DockObjectID = entry->dockTargetID;
                    op.m_HasDockPortIndex = 1;
                    op.m_DockPortIndex = entry->dockIndex;
                }
                pub::AI::SubmitDirective(player->m_SpaceObjID, &op);
            }
        }
        else if (entry != g_DockingShips.end())
        {
            pub::AI::CDirectiveDockOp op;
            op.m_Priority = 1;
            op.m_DockObjectID = entry->dockTargetID;
            op.m_HasDockPortIndex = 1;
            op.m_DockPortIndex = entry->dockIndex;
            pub::AI::SubmitDirective(player->m_SpaceObjID, &op);
        }
    }
}

// FUN_06f6d040 (the IsContentGateLocked test inlined).
void __cdecl DropPlayersLockedOutOfGate(unsigned int const* shipID, unsigned int const* dockTargetID)
{
    if ((*shipID & ID_VALUE_MASK) == 0)
        return;
    unsigned int systemID = 0;
    pub::SpaceObj::GetSystem(*shipID, systemID);
    CSystemInfo* system = FindSystemInfo(&systemID);
    if (system == nullptr)
        return;
    CContentShipBase* ship = static_cast<CContentShipBase*>(system->FindShip(*shipID));
    if (ship == nullptr || ship->m_FormationID == NO_FORMATION_ID)
        return;

    std::vector<CContentShipBase*> members;
    CollectFormationMembers(&members, ship->m_FormationID);
    for (int index = 0; index < (int)members.size(); ++index)
    {
        unsigned int memberID = members[index]->m_SpaceObjID;
        CContentPlayerState* player = FindContentPlayerStateByShip(&memberID);
        if (player == nullptr)
            continue;
        if (IsContentGateLocked(&player->m_PlayerID, dockTargetID))
            RemoveFromFormation(members[index]);
    }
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
    for (std::list<CContentSpaceObj*>::iterator it = system->m_SpaceObjs.begin();
         it != system->m_SpaceObjs.end(); ++it)
    {
        CContentNpcShip* ship = static_cast<CContentNpcShip*>(*it);
        if (ship->m_ExcludeFromShipCount != 0)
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

// FUN_06f6cb20. Server's GetDockingTarget zeroes the out value first, so a failed call reads 0.
bool __cdecl IsGroupAtDockBase(unsigned int const* group, unsigned int const* objectID)
{
    unsigned int baseID = 0;
    pub::SpaceObj::GetDockingTarget(*objectID, baseID);
    if (baseID == 0)
        return false;
    CContentBase* base = FindContentBaseInfo(&baseID);
    return base->FindFaction(*group) != nullptr;
}

// FUN_06f6cb90: retail has two copies of one body that differ only in the attitude source.
// x87: an unordered attitude refuses.
bool __cdecl CanUseDockTarget(std::vector<unsigned int> const* classIDs, int const* shipRep,
                              unsigned int const* group, unsigned int const* shipID,
                              unsigned int const* dockTargetID)
{
    if (IsGateLockedForShip(*shipID, *dockTargetID))
        return false;

    // Retail keeps the out-values in argument slots it no longer needs, and GetRep's result is
    // not checked: a failed GetRep (it writes only on success) leaves the argument pointer's own
    // value in the slot, and the next call reads it as the rep. The build is Win32 only, so the
    // seeds below carry exactly retail's 32-bit value. GetAffiliation always writes its
    // out-value (-1 on failure).
    float attitude = 1.0f;
    if (*shipRep != -1)
    {
        // The target rep lands in the ShipRep argument's slot.
        int targetRep = (int)reinterpret_cast<uintptr_t>(shipRep);
        pub::SpaceObj::GetRep(*dockTargetID, targetRep);
        pub::Reputation::GetAttitude(targetRep, *shipRep, attitude);
    }
    else if (*group != 0xffffffff)
    {
        // The target rep lands in the Group argument's slot, the affiliation in ShipId's.
        int targetRep = (int)reinterpret_cast<uintptr_t>(group);
        pub::SpaceObj::GetRep(*dockTargetID, targetRep);
        unsigned int affiliation = (unsigned int)reinterpret_cast<uintptr_t>(shipID);
        pub::Reputation::GetAffiliation(targetRep, affiliation);
        if (affiliation != NO_AFFILIATION)
            pub::Reputation::GetReputation(affiliation, *group, attitude);
    }
    if (!(attitude > g_DockHostileAttitude))
        return false;

    pub::SpaceObj::TerminalInfo info;
    int index = 0;
    if (pub::SpaceObj::GetTerminalInfo(*dockTargetID, index, info) != 0)
        return false;
    for (;;)
    {
        switch (info.value)
        {
        case TERM_JUMP:
        case TERM_AIRLOCK:
            return true;
        default:
            if (DoesTerminalFitClasses(info.value, classIDs))
                return true;
            break;
        }
        ++index;
        if (pub::SpaceObj::GetTerminalInfo(*dockTargetID, index, info) != 0)
            return false;
    }
}

// FUN_06f6bc20.
void __cdecl ApplyDockTerminalStates()
{
    std::vector<unsigned int> occupiedTargets;
    for (std::vector<DockTerminal>::iterator pending = g_DockTerminals.begin();
         pending != g_DockTerminals.end(); ++pending)
    {
        std::vector<DockTerminal>::iterator applied = g_DockTerminalsApplied.begin();
        for (; applied != g_DockTerminalsApplied.end(); ++applied)
        {
            if (applied->dockTargetID == pending->dockTargetID &&
                applied->dockIndex == pending->dockIndex)
                break;
        }

        if (applied != g_DockTerminalsApplied.end())
        {
            if (applied->occupied == pending->occupied)
                continue;
            if (pub::SpaceObj::Activate(pending->dockTargetID, pending->occupied,
                                        pending->dockIndex) != 0)
                continue;
            applied->occupied = pending->occupied;
        }
        else
        {
            if (pub::SpaceObj::Activate(pending->dockTargetID, pending->occupied,
                                        pending->dockIndex) != 0)
                continue;
            g_DockTerminalsApplied.push_back(*pending);
        }
        if (pending->occupied)
            occupiedTargets.push_back(pending->dockTargetID);
    }
    g_DockTerminals.clear();

    for (int index = 0; index < (int)occupiedTargets.size(); ++index)
    {
        unsigned int const controller = 0;
        unsigned int targetID = occupiedTargets[index];
        pub::Controller::_SendMessage(controller, pub::Controller::Message::JUMPGATE_ACT, &targetID);
    }
}

// LAB_06ee9660 (ICF-shared).
int CGcsDockGrantedEvent::GetType() const
{
    return GCS_EVENT_DOCK_GRANTED;
}

// LAB_06f5e540.
int CGcsLaunchEvent::GetType() const
{
    return GCS_EVENT_LAUNCH;
}

// ---------------------------------------------------------------------------------------
// The dock launch queue (DAT_06fd1b84): FUN_06f60340, FUN_06f603d0, FUN_06f607e0.
// ---------------------------------------------------------------------------------------

CI3DMathEngine* GetSpaceMathEngine()
{
    return ContentMathEngine();
}

namespace
{
    // PlaceLaunchedShip hands the math engine copies of its operands (the frame has a slot
    // for each), not the originals.
    Vector CopyVector(Vector const& source)
    {
        Vector out;
        out = source;
        return out;
    }

    Matrix CopyMatrix(Matrix const& source)
    {
        return source;
    }

    // .rdata 06fbbb70: the ship id CheckDockPermission gets for a ship that does not exist
    // yet (0).
    unsigned int const LAUNCH_NO_SHIP_ID = 0;

    // Inlined twice in FUN_06f607e0 (no null test). The creating reference belongs to the
    // caller's holder, which releases it.
    void AddLeadingDirective(CContentNpcShipParams* params, CObjListDirective* directive)
    {
        params->m_Directives.m_Items.push_front(directive);
        directive->AddRef();
    }

    // FUN_06f603d0: where a ship launched from a terminal starts. A docking ring only offsets
    // the position (constants DAT_06fb4448, DAT_06fbbc38, DAT_06fbbc30); otherwise a non-moor
    // terminal turns the orientation half a circle about its own column 1 (pi/2 is double
    // DAT_06fb74e8). Every intermediate sum is stored as float.
    // Retail quirks kept: FindHardpoint's result is not tested (the port's outputs start at
    // zero, retail's keep earlier values); the mount-orientation product is computed into a
    // local that is never read. |column 1| is x87 extended in retail; the port uses double.
    void PlaceLaunchedShip(CContentNpcShipParams* params, unsigned int const* targetType,
                           unsigned int terminalType, Vector const* hardpointPosition,
                           Matrix const* hardpointOrientation)
    {
        if ((*targetType & OBJ_DOCKING_RING) != 0)
        {
            int random = rand();
            Vector offset;
            offset.x = 0.0f;
            offset.y = (float)((double)random *
                                              (double)(3.0517578125e-05f) * 10000.0 +
                                          (double)10000.0f);
            offset.z = 0.0f;
            params->m_Position.x = hardpointPosition->x + offset.x;
            params->m_Position.y = hardpointPosition->y + offset.y;
            params->m_Position.z = hardpointPosition->z + offset.z;
            return;
        }

        params->m_Orientation = *hardpointOrientation;
        if (terminalType != TERM_MOOR_SMALL && terminalType != TERM_MOOR_MEDIUM &&
            terminalType != TERM_MOOR_LARGE)
        {
            Vector axis;
            axis = {params->m_Orientation.e[0][1], params->m_Orientation.e[1][1], params->m_Orientation.e[2][1]};
            float sinHalf = (float)std::sin(1.5707963267948966);
            double length = std::sqrt((double)axis.x * axis.x +
                                      (double)axis.y * axis.y +
                                      (double)axis.z * axis.z);
            float scale = (float)(sinHalf / length);
            Quaternion quat;
            quat.w = (float)std::cos(1.5707963267948966);
            quat.x = scale * axis.x;
            quat.y = scale * axis.y;
            quat.z = scale * axis.z;
            Matrix rotation;
            GetSpaceMathEngine()->QuaternionToMatrix(rotation, quat);
            Matrix current = CopyMatrix(params->m_Orientation);
            Matrix product;
            GetSpaceMathEngine()->MulMatrix(product, rotation, current);
            params->m_Orientation = product;
        }

        Vector mountPosition;
        mountPosition = {0.0f, 0.0f, 0.0f};
        Matrix mountOrientation;
        std::memset(&mountOrientation, 0, sizeof(mountOrientation));
        pub::FindHardpoint("HpMount", params->m_ShipArchID, mountPosition, mountOrientation);

        Matrix current = CopyMatrix(params->m_Orientation);
        Vector rotated;
        GetSpaceMathEngine()->TransformMatrix(rotated, current, CopyVector(mountPosition));
        Vector mountPoint;
        mountPoint.x = rotated.x + hardpointPosition->x;
        mountPoint.y = rotated.y + hardpointPosition->y;
        mountPoint.z = rotated.z + hardpointPosition->z;

        Matrix mountProduct;
        GetSpaceMathEngine()->MulMatrix(mountProduct, current, CopyMatrix(mountOrientation));

        Vector offset;
        offset.x = hardpointPosition->x - mountPoint.x;
        offset.y = hardpointPosition->y - mountPoint.y;
        offset.z = hardpointPosition->z - mountPoint.z;

        Matrix transposed(params->m_Orientation.e[0][0], params->m_Orientation.e[1][0],
                          params->m_Orientation.e[2][0], params->m_Orientation.e[0][1],
                          params->m_Orientation.e[1][1], params->m_Orientation.e[2][1],
                          params->m_Orientation.e[0][2], params->m_Orientation.e[1][2],
                          params->m_Orientation.e[2][2]);
        Vector local;
        GetSpaceMathEngine()->TransformMatrix(local, CopyMatrix(transposed), CopyVector(offset));
        Vector back;
        GetSpaceMathEngine()->TransformMatrix(back, current, local);
        params->m_Position.x = back.x + hardpointPosition->x;
        params->m_Position.y = back.y + hardpointPosition->y;
        params->m_Position.z = back.z + hardpointPosition->z;
    }

    // The whole-queue erase of FUN_06f607e0: element by element from the front.
    void EraseLaunchQueue(std::list<CContentNpcShipParams>* queue)
    {
        while (!queue->empty())
            queue->erase(queue->begin());
    }
}

// FUN_06f60340 (the block's copy ctor is FUN_06ef7bd0).
bool __cdecl QueueDockLaunch(CContentNpcShipParams const* params, unsigned int dockTarget,
                             CContentNpcShip** outShip)
{
    g_DockLaunchQueues[dockTarget].push_back(*params);
    if (outShip != nullptr)
        *outShip = LaunchQueuedShips();
    else
        LaunchQueuedShips();
    return !g_DockLaunchQueues[dockTarget].empty();
}

// FUN_06f607e0. A gate-type target gives a non-follower a leading 2 s Delay directive; a
// base / ring target asks CheckDockPermission (0, 2 erase the block, 5 the whole queue, 3 keeps
// the block while Longevity < 0 else erases the queue) and gives a Launch directive unless
// Longevity is exactly -1.0f (an integer compare) and the terminal is 2..5.
// Retail quirks kept: on responses 1 and above 5 the terminal / hardpoint locals still hold an
// earlier block's values (the port's start at zero); after a created ship the loop increment
// runs on the iterator erase returned, so the next block is skipped this pass, and erasing the
// last one wraps to the queue's first block (the VC6 list head links back to it).
CContentNpcShip* __cdecl LaunchQueuedShips()
{
    CContentNpcShip* result = nullptr;

    unsigned int targetType = 0;
    int dockIndex = -1;
    pub::SpaceObj::TerminalInfo info;
    std::memset(&info, 0, sizeof(info));
    Vector hardpointPosition;
    hardpointPosition = {0.0f, 0.0f, 0.0f};
    Matrix hardpointOrientation;
    std::memset(&hardpointOrientation, 0, sizeof(hardpointOrientation));

    std::map<unsigned int, std::list<CContentNpcShipParams>>::iterator queueIt =
        g_DockLaunchQueues.begin();
    while (queueIt != g_DockLaunchQueues.end())
    {
        unsigned int const* dockTargetID = &queueIt->first;
        std::list<CContentNpcShipParams>& queue = queueIt->second;

        std::list<CContentNpcShipParams>::iterator it = queue.begin();
        while (it != queue.end())
        {
            if (pub::SpaceObj::GetType(*dockTargetID, targetType) != 0)
            {
                EraseLaunchQueue(&queue);
                break;
            }

            CContentNpcShipParams& params = *it;
            dockIndex = params.m_DockIndex;

            if ((targetType & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) != 0)
            {
                if (params.m_FormationSlot == 0 || params.m_FormationID == NO_FORMATION_ID)
                {
                    RefHandle<CObjListDirective> directive;
                    CreateObjListDirective(OBJLIST_DELAY, &directive.pointer);
                    static_cast<CObjListDelay*>(directive.pointer)->SetDelay(2.0f);
                    AddLeadingDirective(&params, directive);
                }
            }
            else if ((targetType & (OBJ_DOCKING_RING | OBJ_JUMP_GATE | OBJ_TRADELANE_RING |
                                    OBJ_STATION | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE |
                                    OBJ_CAPITAL | OBJ_MINING)) != 0)   // 0x600de0
            {
                if ((targetType & OBJ_DOCKING_RING) != 0)
                    dockIndex = 1;
                int shipRep = params.m_ReputationHandle->GetReputation();
                int response = CheckDockPermission(&params.m_ClassIDs, &shipRep, &LAUNCH_NO_SHIP_ID,
                                                   nullptr, dockTargetID, &dockIndex);
                if (response == DOCK_HOST_RESPONSE_DENIED_HOSTILE || response == DOCK_HOST_RESPONSE_NO_FITTING_TERMINAL)
                {
                    it = queue.erase(it);
                    continue;
                }
                if (response == DOCK_HOST_RESPONSE_NO_TERMINAL)
                {
                    EraseLaunchQueue(&queue);
                    break;
                }
                if (response == DOCK_HOST_RESPONSE_BUSY)
                {
                    if (params.m_Longevity >= 0.0f)
                    {
                        EraseLaunchQueue(&queue);
                        break;
                    }
                    ++it;
                    continue;
                }
                if (response == DOCK_HOST_RESPONSE_PROCEED)
                {
                    pub::SpaceObj::GetTerminalInfo(*dockTargetID, dockIndex, info);
                    pub::SpaceObj::GetHardpoint(*dockTargetID, info.name, &hardpointPosition,
                                                &hardpointOrientation);
                }

                PlaceLaunchedShip(&params, &targetType, info.value, &hardpointPosition,
                                  &hardpointOrientation);
                bool openTerminal = !(info.value == TERM_PAD || info.value == TERM_MOOR_SMALL ||
                                       info.value == TERM_MOOR_MEDIUM ||
                                       info.value == TERM_MOOR_LARGE);
                if (params.m_Longevity != -1.0f || openTerminal)
                {
                    RefHandle<CObjListDirective> directive;
                    CreateObjListDirective(OBJLIST_LAUNCH, &directive.pointer);
                    static_cast<CObjListLaunch*>(directive.pointer)->SetLaunch(
                        dockTargetID, dockIndex, (int)info.value);
                    AddLeadingDirective(&params, directive);
                }
            }

            params.m_DockIndex = dockIndex;
            params.m_GuideTargetID = *dockTargetID;
            CContentNpcShip* ship = new CContentNpcShip(&params);
            if (params.m_Longevity >= 0.0f)
                result = ship;
            params.m_System->AddSpaceObj(ship);
            unsigned int const controller = 0;
            CContentNpcShip* msgShip = ship;
            pub::Controller::_SendMessage(controller, pub::Controller::Message::NPC_SHIP_CREATED, &msgShip);

            if ((targetType & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) != 0)
            {
                unsigned int shipID = ship->m_SpaceObjID;
                pub::SpaceObj::JumpIn(shipID, *dockTargetID);
            }
            else if ((targetType & (OBJ_DOCKING_RING | OBJ_JUMP_GATE | OBJ_TRADELANE_RING |
                                    OBJ_STATION | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE |
                                    OBJ_CAPITAL | OBJ_MINING)) != 0)   // 0x600de0
            {
                DockQueueEntry entry;
                entry.systemID = params.m_System->m_SystemID;
                entry.dockIndex = dockIndex;
                entry.dockTargetID = *dockTargetID;
                entry.shipID = ship->m_SpaceObjID;
                entry.finishOnClear = true;
                g_DockingShips.push_back(entry);

                if ((targetType & (OBJ_STATION | OBJ_CAPITAL)) != 0)
                {
                    // The dock hail handler keeps quiet about this ship for 30 s (FUN_06ee9b70;
                    // phantom DAT_06fbbb98 = 0, i.e. any).
                    int const handlerType = GCS_HANDLER_DOCK_HAIL;
                    void* const anyPhantom = nullptr;
                    unsigned int shipID = ship->m_SpaceObjID;
                    static_cast<CGcsDockHailHandler*>(GetGcsHandler(&handlerType))
                        ->SuppressHail(&shipID, &anyPhantom, 0x1e);
                }

                // The info goes into the same local as the permission path's, so a later
                // block's case 1 sees it.
                CGcsLaunchEvent event;
                event.m_System = params.m_System;
                pub::SpaceObj::GetTerminalInfo(entry.dockTargetID, entry.dockIndex, info);
                event.m_TerminalType = info.value;
                event.m_Speaker = entry.dockTargetID;
                event.m_DockIndex = entry.dockIndex;
                event.m_Listener = ship->m_SpaceObjID;
                g_GcsConversations.QueueConversation(&event);

                if ((targetType & OBJ_STATION) == 0)
                {
                    unsigned int shipID = ship->m_SpaceObjID;
                    pub::SpaceObj::Launch(shipID, *dockTargetID, 0);
                }
            }

            it = queue.erase(it);
            if (it == queue.end())
                it = queue.begin();
            else
                ++it;
        }

        if (queue.empty())
            queueIt = g_DockLaunchQueues.erase(queueIt);
        else
            ++queueIt;
    }
    return result;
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
