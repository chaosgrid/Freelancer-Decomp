// Implementation of the dock queues declared in DockQueues.h. The formation helpers are in
// ShipFormations.cpp, the dock launch queue in DockLaunchQueue.cpp.
//
// Retail: Content.dll, TU53 (06f5c760-06f6b840).

// TU54's own 16 static ids; the dock-type tests read the last four (ID_CAN_USE_BERTHS ..
// ID_CAN_USE_LARGE_MOORS).
#include "Core/StaticIDs.h"

#include "DockQueues.h"

#include "Bases/BaseDB.h"              // FindContentBaseInfo, CContentBase::FindFaction
#include "Comms/Gcs.h"                // CGcsDockGrantedEvent, g_GcsConversations
#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "Core/IDLists.h"            // Contains
#include "Core/RandomIndex.h"
#include "GateLocks.h"
#include "Guides/Guides.h"              // CContentGuide::Clone / Release (BreakFormationAtDock)
#include "Missions/MissionObjList.h"      // CObjListDock, OBJLIST_DOCK
#include "Missions/MissionObject.h"       // MissionDirectiveList (the ref-owning list of BreakFormationAtDock)
#include "NPCs/ContentNpcShip.h"             // CContentNpcShipParams (g_DockLaunchQueues), CContentNpcShip
#include "Universe/SystemInfo.h"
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

// Types and helpers local to this file.
namespace
{

    // The terminal-type switch inlined twice in FUN_06f6c580.
    bool DoesTerminalFitClasses(unsigned int terminalType, std::vector<unsigned int> const* classIDs)
    {
        switch (terminalType)
        {
        case TERM_BERTH:
        case TERM_PAD:
        case TERM_RING:
            return Contains(*classIDs, ID_CAN_USE_BERTHS);
        case TERM_MOOR_SMALL:
            return Contains(*classIDs, ID_CAN_USE_SMALL_MOORS);
        case TERM_MOOR_MEDIUM:
            return Contains(*classIDs, ID_CAN_USE_MEDIUM_MOORS);
        case TERM_MOOR_LARGE:
            return Contains(*classIDs, ID_CAN_USE_LARGE_MOORS);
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
} // namespace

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

// FUN_06f6ee40. GetTerminalInfo's result is not tested.
void __cdecl CancelDockingBehindLeader(CContentShipBase* ship, unsigned int formationID)
{
    CContentShipBase* leader = FindFormationLeader(formationID);
    if (leader == nullptr)
        return;

    std::list<DockQueueEntry>::iterator it = g_DockingShips.begin();
    for (; it != g_DockingShips.end(); ++it)
    {
        if (it->shipID == leader->GetSpaceObjID())
            break;
    }
    if (it == g_DockingShips.end())
        return;

    unsigned int dockTargetID = it->dockTargetID;
    pub::SpaceObj::TerminalInfo info;
    pub::SpaceObj::GetTerminalInfo(it->dockTargetID, it->dockIndex, info);
    if (info.value == TERM_JUMP || info.value == TERM_AIRLOCK)
        CancelShipDocking(ship->GetSpaceObjID(), dockTargetID, false);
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
    CollectFormationMembers(&members, ship->GetFormationID());
    if (members.empty())
        members.push_back(ship);
    for (int index = 0; index < (int)members.size(); ++index)
        pub::SpaceObj::ActivateEquipment(members[index]->GetSpaceObjID(), &info);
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
    CollectFormationMembers(&members, ship->GetFormationID());
    for (int index = 0; index < (int)members.size(); ++index)
    {
        unsigned int memberID = members[index]->GetSpaceObjID();
        if (memberID != shipID)
            CancelShipDocking(memberID, passThrough, false);
    }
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
                else if (ship->GetFormationSlot() == 0 || ship->GetFormationID() == NO_FORMATION_ID)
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
        pub::AI::SubmitDirective(kick.ship->GetSpaceObjID(), &cancel);
        if (kick.redock)
        {
            pub::AI::CDirectiveDockOp dock;
            dock.m_DockObjectID = kick.dockTargetID;
            pub::AI::SubmitDirective(kick.ship->GetSpaceObjID(), &dock);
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
                        GetDockTypeForClasses(&wait->dockTargetID, &ship->GetClassIDs()));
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
    int shipRep = ship->GetReputationHandle()->GetReputation();
    int response = CheckDockPermission(&ship->GetClassIDs(), &shipRep, shipID, &position,
                                       dockTargetID, dockIndex);
    if (response != DOCK_HOST_RESPONSE_PROCEED)
        return response;

    DockQueueEntry entry;
    entry.time = GetContentGameTime();
    entry.systemID = systemID;
    entry.shipID = ship->GetSpaceObjID();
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
            pub::Player::SendNNMessage(player->GetPlayerID(), messageID);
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
                pub::Player::SendNNMessage(player->GetPlayerID(),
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
        pick = RandomIndex(count);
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
        return Contains(*classIDs, ID_CAN_USE_BERTHS) ? 6 : 0;
    if (Contains(*classIDs, ID_CAN_USE_BERTHS))
        return 1;
    if (Contains(*classIDs, ID_CAN_USE_SMALL_MOORS))
        return 3;
    if (Contains(*classIDs, ID_CAN_USE_MEDIUM_MOORS))
        return 4;
    return Contains(*classIDs, ID_CAN_USE_LARGE_MOORS) ? 5 : 0;
}

// FUN_06f6dd80. FindSystemInfo / FindShip are not null-tested. Element 0 (the sorted leader)
// is skipped.
void __cdecl DockFormationFollowers(unsigned int const* systemID, unsigned int const* shipID,
                                    unsigned int const* dockTargetID, int const* dockIndex)
{
    CSystemInfo* system = FindSystemInfo(systemID);
    CContentShipBase* ship = static_cast<CContentShipBase*>(system->FindShip(*shipID));
    std::vector<CContentShipBase*> members;
    CollectFormationMembers(&members, ship->GetFormationID());
    for (int index = 1; index < (int)members.size(); ++index)
    {
        DockQueueEntry entry;
        entry.time = GetContentGameTime();
        entry.systemID = *systemID;
        entry.shipID = members[index]->GetSpaceObjID();
        entry.dockTargetID = *dockTargetID;
        entry.dockIndex = *dockIndex;
        entry.finishOnClear = false;
        entry.noTimeout = false;
        g_DockingShips.push_back(entry);
        unsigned int memberID = members[index]->GetSpaceObjID();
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
    CollectFormationMembers(&members, ship->GetFormationID());
    for (std::vector<CContentShipBase*>::iterator it = members.begin(); it != members.end(); ++it)
    {
        unsigned int memberID = (*it)->GetSpaceObjID();
        if (FindContentPlayerStateByShip(&memberID) != nullptr)
            return true;
    }
    return false;
}

// FUN_06f6ed10. The leader is not null-tested, nor GetTerminalInfo's status.
void __cdecl FollowLeaderIntoDock(CContentShipBase* ship)
{
    if (ship->GetFormationSlot() == 0 || ship->GetFormationID() == NO_FORMATION_ID)
        return;
    CContentShipBase* leader = FindFormationLeader(ship->GetFormationID());
    unsigned int const leaderID = leader->GetSpaceObjID();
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
    entry.systemID = ship->GetSystem()->GetSystemID();
    entry.shipID = ship->GetSpaceObjID();
    entry.dockTargetID = dockTargetID;
    entry.dockIndex = dockIndex;
    entry.finishOnClear = false;
    entry.noTimeout = false;
    g_DockingShips.push_back(entry);
    unsigned int shipID = ship->GetSpaceObjID();
    pub::SpaceObj::Dock(shipID, dockTargetID, dockIndex, DOCK_HOST_RESPONSE_PROCEED);
}

// FUN_06f6e110. GetType's status is not tested; with index -1 FindShip is not null-tested.
// On 3 a player's ship, a ship with a player in its formation, or a space object of creation
// kind 0 / 1 (+0x1b4 read whatever the object is) queues behind the players already waiting;
// any other ship goes to the end.
int HandleDockRequest(pub::Controller::DockRequestMessage const* request)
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
                GetDockTypeForClasses(&request->dockTargetID, &ship->GetClassIDs()));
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
                             (object->GetCreationKind() == 0 || object->GetCreationKind() == 1);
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
    if (leader->GetFormationSlot() != 0 && leader->GetFormationID() != NO_FORMATION_ID)
        return;
    CollectFormationMembers(&members, leader->GetFormationID());
    if (members.size() <= 1)
        return;

    std::vector<CContentShipBase*> npcMembers;
    std::vector<CContentShipBase*> playerMembers;
    for (int index = 1; index < (int)members.size(); ++index)
    {
        CContentSpaceObj* object = system->FindSpaceObj(members[index]->GetSpaceObjID());
        if (object != nullptr)
        {
            npcMembers.push_back(static_cast<CContentShipBase*>(object));
            continue;
        }
        unsigned int memberID = members[index]->GetSpaceObjID();
        playerMembers.push_back(FindContentPlayerStateByShip(&memberID)->GetShipObject());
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
            FindDockQueueEntry(&g_DockingShips, player->GetSpaceObjID());
        if (!directives.m_Items.empty())
        {
            CObjListDock* dock = directives.m_Items.front()->GetType() == OBJLIST_DOCK
                                     ? dynamic_cast<CObjListDock*>(directives.m_Items.front())
                                     : nullptr;
            if (dock != nullptr)
            {
                pub::AI::CDirectiveDockOp op(dock->GetOp());
                if (entry != g_DockingShips.end())
                {
                    op.m_DockObjectID = entry->dockTargetID;
                    op.m_HasDockPortIndex = 1;
                    op.m_DockPortIndex = entry->dockIndex;
                }
                pub::AI::SubmitDirective(player->GetSpaceObjID(), &op);
            }
        }
        else if (entry != g_DockingShips.end())
        {
            pub::AI::CDirectiveDockOp op;
            op.m_Priority = 1;
            op.m_DockObjectID = entry->dockTargetID;
            op.m_HasDockPortIndex = 1;
            op.m_DockPortIndex = entry->dockIndex;
            pub::AI::SubmitDirective(player->GetSpaceObjID(), &op);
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
    if (ship == nullptr || ship->GetFormationID() == NO_FORMATION_ID)
        return;

    std::vector<CContentShipBase*> members;
    CollectFormationMembers(&members, ship->GetFormationID());
    for (int index = 0; index < (int)members.size(); ++index)
    {
        unsigned int memberID = members[index]->GetSpaceObjID();
        CContentPlayerState* player = FindContentPlayerStateByShip(&memberID);
        if (player == nullptr)
            continue;
        unsigned int const playerID = player->GetPlayerID();
        if (IsContentGateLocked(&playerID, dockTargetID))
            RemoveFromFormation(members[index]);
    }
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
