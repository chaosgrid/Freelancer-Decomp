// Implementation of the dock queues declared in DockQueues.h. The formation helpers are in
// ShipFormations.cpp, the dock launch queue in DockLaunchQueue.cpp.
//
// Retail: Content.dll.

// The dock-type tests read ID_CAN_USE_BERTHS .. ID_CAN_USE_LARGE_MOORS.
#include "Core/StaticIDs.h"

#include "DockQueues.h"

#include "Bases/BaseDB.h"
#include "Comms/Gcs.h"
#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "Core/IDLists.h"
#include "Core/RandomIndex.h"
#include "GateLocks.h"
#include "Guides/Guides.h"
#include "Missions/MissionObjList.h"
#include "Missions/MissionObject.h"       // MissionDirectiveList (the ref-owning list of BreakFormationAtDock)
#include "NPCs/ContentNpcShip.h"
#include "Universe/SystemInfo.h"
#include "Server/Pub.h"
#include "Server/Controller.h"
#include "Server/SpaceObjInfo.h"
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

// The attitude at or below which a dock target refuses a ship.
float g_DockHostileAttitude = -0.6f;

// Types and helpers local to this file.
namespace
{

    // Whether a terminal of this type takes a ship of these classes.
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

    // Whether a ship in the docking list holds the terminal.
    bool IsDockTerminalInUse(unsigned int dockTargetID, int dockIndex)
    {
        for (std::list<DockQueueEntry>::iterator it = g_DockingShips.begin();
             it != g_DockingShips.end(); ++it)
        {
            if (it->DockIndex == dockIndex && it->DockTargetID == dockTargetID)
                return true;
        }
        return false;
    }

    // A timed-out docking entry that UpdateDockQueues handles after its list walk.
    struct DockKick
    {
        CContentShipBase* Ship;      // null: cancel the docking by id
        unsigned int ShipID;         // only written (and read) for a null Ship
        unsigned int DockTargetID;
        int DockIndex;
        bool Redock;
    };

    // Each component of the difference is stored as a float; the squares are summed in x87
    // precision (double here).
    double DistanceSquared(Vector const& a, Vector const& b)
    {
        float x = a.x - b.x;
        float y = a.y - b.y;
        float z = a.z - b.z;
        return (double)z * z + (double)y * y + (double)x * x;
    }

    // The approximate square root of IsShipAtDockPoint: the fast inverse square root (one
    // Newton step) times square.
    double ApproximateSqrt(float storedSquare, double square)
    {
        int const bits = 0x5f3759df - (BitCast<int>(storedSquare) >> 1);
        float const y = BitCast<float>(bits);
        double step = 1.5 - (double)y * y * square * 0.5;
        return step * y * square;
    }
} // namespace

// A set flag is never cleared here.
// Retail: 0x06f6e530
void __cdecl MarkDockTerminal(unsigned int dockTargetID, int dockIndex, bool occupied)
{
    for (std::vector<DockTerminal>::iterator it = g_DockTerminals.begin();
         it != g_DockTerminals.end(); ++it)
    {
        if (it->DockTargetID == dockTargetID && it->DockIndex == dockIndex)
        {
            if (!it->Occupied)
                it->Occupied = occupied;
            return;
        }
    }
    DockTerminal terminal;
    terminal.DockTargetID = dockTargetID;
    terminal.DockIndex = dockIndex;
    terminal.Occupied = occupied;
    g_DockTerminals.push_back(terminal);
}

// Retail: 0x06f6bbf0
DockQueueEntry::DockQueueEntry()
    : SystemID(0)
    , ShipID(0)
    , DockTargetID(0)
    , DockIndex(-1)
    , FinishOnClear(false)
    , Time(GetContentGameTime())
    , NoTimeout(false)
{
}

// Retail: 0x06f601f0
std::list<DockQueueEntry>::iterator __cdecl FindDockQueueEntry(std::list<DockQueueEntry>* list,
                                                                unsigned int shipID)
{
    for (std::list<DockQueueEntry>::iterator it = list->begin(); it != list->end(); ++it)
    {
        if (it->ShipID == shipID)
            return it;
    }
    return list->end();
}

// GetTerminalInfo's result is not tested.
// Retail: 0x06f6ee40
void __cdecl CancelDockingBehindLeader(CContentShipBase* ship, unsigned int formationID)
{
    CContentShipBase* leader = FindFormationLeader(formationID);
    if (leader == nullptr)
        return;

    std::list<DockQueueEntry>::iterator it = g_DockingShips.begin();
    for (; it != g_DockingShips.end(); ++it)
    {
        if (it->ShipID == leader->SpaceObjID)
            break;
    }
    if (it == g_DockingShips.end())
        return;

    unsigned int dockTargetID = it->DockTargetID;
    pub::SpaceObj::TerminalInfo info;
    pub::SpaceObj::GetTerminalInfo(it->DockTargetID, it->DockIndex, info);
    if (info.Type == TERM_JUMP || info.Type == TERM_AIRLOCK)
        CancelShipDocking(ship->SpaceObjID, dockTargetID, false);
}

// Retail: 0x06f6eca0
bool __cdecl GetShipDockingTarget(unsigned int const* shipID, unsigned int* dockTargetID,
                                  int* dockIndex, unsigned int* outTerminalType)
{
    for (std::list<DockQueueEntry>::iterator it = g_DockingShips.begin(); it != g_DockingShips.end();
         ++it)
    {
        if (it->ShipID != *shipID)
            continue;
        *dockIndex = it->DockIndex;
        *dockTargetID = it->DockTargetID;
        if (outTerminalType != nullptr)
        {
            pub::SpaceObj::TerminalInfo info;
            pub::SpaceObj::GetTerminalInfo(it->DockTargetID, *dockIndex, info);
            *outTerminalType = info.Type;
        }
        return true;
    }
    return false;
}

// The original writes only Type and EquipID of EQInfo; here the rest is zero-filled.
// Retail: 0x06f6dff0
void __cdecl SetDockEquipment(unsigned int shipID, bool on, bool formation, CSystemInfo* system)
{
    pub::SpaceObj::EQInfo info;
    std::memset(&info, 0, sizeof(info));
    info.Type = pub::SpaceObj::EQINFO_TYPE_DOCKING_LIGHTS;
    info.EquipID = on ? 1 : 0;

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
        pub::SpaceObj::ActivateEquipment(members[index]->SpaceObjID, &info);
}

// The system is looked up at the first matching entry of either list and
// reused. With formation the ship is not null-tested.
// Retail: 0x06f6e810
void __cdecl CancelShipDocking(unsigned int shipID, unsigned int passThrough, bool formation)
{
    CSystemInfo* system = nullptr;

    std::list<DockQueueEntry>::iterator it = FindDockQueueEntry(&g_DockWaitingShips, shipID);
    while (it != g_DockWaitingShips.end())
    {
        if (it->ShipID != shipID)
        {
            ++it;
            continue;
        }
        if (system == nullptr)
            system = FindSystemInfo(&it->SystemID);
        SetDockEquipment(it->ShipID, false, true, system);
        it = g_DockWaitingShips.erase(it);
    }

    it = FindDockQueueEntry(&g_DockingShips, shipID);
    if (it != g_DockingShips.end())
    {
        pub::SpaceObj::Dock(shipID, it->DockTargetID, -1, DOCK_HOST_RESPONSE_NO_TERMINAL);
        while (it != g_DockingShips.end())
        {
            if (it->ShipID != shipID)
            {
                ++it;
                continue;
            }
            if (system == nullptr)
                system = FindSystemInfo(&it->SystemID);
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
        unsigned int memberID = members[index]->SpaceObjID;
        if (memberID != shipID)
            CancelShipDocking(memberID, passThrough, false);
    }
}

// A docking entry times out after 90 s: a gone ship is cancelled
// by id, a leader or formation-less ship cancels its directive and docks again, a follower
// gets nothing. The kicks run after the list walk.
// Retail: 0x06f6c250
void __cdecl UpdateDockQueues()
{
    std::vector<DockKick> kicks;

    std::list<DockQueueEntry>::iterator it = g_DockingShips.begin();
    while (it != g_DockingShips.end())
    {
        DockQueueEntry& entry = *it;
        if (!entry.NoTimeout && !entry.FinishOnClear)
        {
            double now = GetContentGameTime();
            // x87: unordered does not time out.
            if (GetContentTimeDistance(&now, &entry.Time) > 90.0)
            {
                CSystemInfo* system = FindSystemInfo(&entry.SystemID);
                CContentShipBase* ship =
                    static_cast<CContentShipBase*>(system->FindShip(entry.ShipID));
                if (ship == nullptr)
                {
                    DockKick kick;
                    kick.Ship = nullptr;
                    kick.ShipID = entry.ShipID;
                    kick.DockTargetID = entry.DockTargetID;
                    kick.DockIndex = entry.DockIndex;
                    kick.Redock = false;
                    kicks.push_back(kick);
                }
                else if (ship->GetFormationSlot() == 0 || ship->GetFormationID() == NO_FORMATION_ID)
                {
                    DockKick kick;
                    kick.Ship = ship;
                    kick.ShipID = 0;   // the original leaves it unwritten
                    kick.DockTargetID = entry.DockTargetID;
                    kick.DockIndex = entry.DockIndex;
                    kick.Redock = true;
                    kicks.push_back(kick);
                }
                ++it;
                continue;
            }
        }

        if (IsShipAtDockPoint(entry.SystemID, &entry.ShipID, &entry.DockTargetID, &entry.DockIndex))
        {
            MarkDockTerminal(entry.DockTargetID, entry.DockIndex, true);
            ++it;
            continue;
        }
        if (entry.FinishOnClear)
        {
            FinishDocking(&it);
            continue;
        }
        MarkDockTerminal(entry.DockTargetID, entry.DockIndex, false);
        ++it;
    }

    for (int index = 0; index < (int)kicks.size(); ++index)
    {
        DockKick& kick = kicks[index];
        if (kick.Ship == nullptr)
        {
            CancelShipDocking(kick.ShipID, kick.DockTargetID, false);
            continue;
        }
        pub::AI::CDirectiveCancelOp cancel;
        pub::AI::SubmitDirective(kick.Ship->SpaceObjID, &cancel);
        if (kick.Redock)
        {
            pub::AI::CDirectiveDockOp dock;
            dock.DockObjectID = kick.DockTargetID;
            pub::AI::SubmitDirective(kick.Ship->SpaceObjID, &dock);
        }
    }
}

// The launch-queue lookup is map operator[] (it inserts an empty queue). A
// granted gate / airlock / jump hole takes the followers along, any other target breaks the
// formation up; DOCK_HOST_RESPONSE_BUSY keeps the waiting entry.
// Retail: 0x06f6e9d0
void __cdecl FinishDocking(std::list<DockQueueEntry>::iterator* it)
{
    DockQueueEntry& finished = **it;
    if (g_DockLaunchQueues[finished.DockTargetID].empty())
        MarkDockTerminal(finished.DockTargetID, finished.DockIndex, false);
    *it = g_DockingShips.erase(*it);

    std::list<DockQueueEntry>::iterator wait = g_DockWaitingShips.begin();
    while (wait != g_DockWaitingShips.end())
    {
        int dockIndex = -1;
        int response = DOCK_HOST_RESPONSE_NO_TERMINAL;
        unsigned int targetType = 0;
        if (pub::SpaceObj::GetType(wait->DockTargetID, targetType) == 0)
        {
            if ((targetType & OBJ_DOCKING_RING) != 0)
                dockIndex = wait->FinishOnClear ? 1 : 0;
            response = TryStartDocking(wait->SystemID, &wait->ShipID, &wait->DockTargetID,
                                       &dockIndex, wait->NoTimeout);
            if (response == DOCK_HOST_RESPONSE_PROCEED)
            {
                // The radio chatter of a granted dock. System is not null-tested before
                // FindShip.
                CGcsDockGrantedEvent event;
                event.System = FindSystemInfo(&wait->SystemID);
                if (dockIndex != -1)
                {
                    pub::SpaceObj::TerminalInfo info;
                    pub::SpaceObj::GetTerminalInfo(wait->DockTargetID, dockIndex, info);
                    event.DockType = info.Type;
                }
                else
                {
                    CContentShipBase* ship =
                        static_cast<CContentShipBase*>(event.System->FindShip(wait->ShipID));
                    event.DockType = (unsigned int)(
                        GetDockTypeForClasses(&wait->DockTargetID, &ship->GetClassIDs()));
                }
                event.Speaker = wait->DockTargetID;
                event.Listener = wait->ShipID;
                event.DockIndex = dockIndex;
                event.Response = DOCK_HOST_RESPONSE_PROCEED;
                event.WaitedInQueue = true;
                g_GcsConversations.QueueConversation(&event);
                unsigned int dockTargetType = 0;
                pub::SpaceObj::GetType(wait->DockTargetID, dockTargetType);
                pub::SpaceObj::Dock(wait->ShipID, wait->DockTargetID, dockIndex, DOCK_HOST_RESPONSE_PROCEED);
                if ((dockTargetType & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) == 0)
                    BreakFormationAtDock(&wait->SystemID, &wait->ShipID, false, true);
                else
                {
                    DockFormationFollowers(&wait->SystemID, &wait->ShipID, &wait->DockTargetID,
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
            pub::SpaceObj::Dock(wait->ShipID, wait->DockTargetID, -1,
                                (DockHostResponse)response);
            wait = g_DockWaitingShips.erase(wait);
            break;
        case DOCK_HOST_RESPONSE_BUSY:
            ++wait;
            break;
        default:
            // Unreachable: TryStartDocking returns only the responses above. The original does
            // not advance here.
            break;
        }
    }
}

// FindSystemInfo is not null-tested.
// Retail: 0x06f6d820
int __cdecl TryStartDocking(unsigned int systemID, unsigned int const* shipID,
                            unsigned int const* dockTargetID, int* dockIndex, bool noTimeout)
{
    CSystemInfo* system = FindSystemInfo(&systemID);
    CContentShipBase* ship = static_cast<CContentShipBase*>(system->FindShip(*shipID));
    if (ship == nullptr)
        return DOCK_HOST_RESPONSE_NO_TERMINAL;

    Vector position;
    ship->GetPosition(&position);
    int shipRep = ship->ReputationHandle->GetReputation();
    int response = CheckDockPermission(&ship->GetClassIDs(), &shipRep, shipID, &position,
                                       dockTargetID, dockIndex);
    if (response != DOCK_HOST_RESPONSE_PROCEED)
        return response;

    DockQueueEntry entry;
    entry.Time = GetContentGameTime();
    entry.SystemID = systemID;
    entry.ShipID = ship->SpaceObjID;
    entry.DockTargetID = *dockTargetID;
    entry.DockIndex = *dockIndex;
    entry.FinishOnClear = false;
    entry.NoTimeout = noTimeout;
    g_DockingShips.push_back(entry);
    return response;
}

// x87: an unordered attitude refuses. The chosen terminal's TerminalInfo is fetched but
// unused.
// Retail: 0x06f6c920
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

// With index -1 the terminals are walked until GetTerminalInfo fails (failing at
// 0 -> DOCK_HOST_RESPONSE_NO_TERMINAL); none fitting -> DOCK_HOST_RESPONSE_NO_FITTING_TERMINAL,
// none free -> DOCK_HOST_RESPONSE_BUSY. The nearest pick needs a strictly smaller squared
// distance (GetHardpoint results not tested); without a Position a random candidate
// (rand() * n / 32768, no rand() for one). Every refusal also stores -1.
// Retail: 0x06f6c580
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
            if (DoesTerminalFitClasses(info.Type, classIDs))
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
        if (!DoesTerminalFitClasses(info.Type, classIDs))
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
        // As in the original, one local is kept across the loop and overwritten with the
        // difference; a failed GetHardpoint writes nothing and leaves the previous difference
        // in it. Before the first call the original holds whatever was there; here it starts
        // at zero.
        Vector work;
        work = {0.0f, 0.0f, 0.0f};
        for (std::list<int>::iterator it = candidates.begin(); it != candidates.end(); ++it)
        {
            pub::SpaceObj::GetTerminalInfo(*dockTargetID, *it, info);
            pub::SpaceObj::GetHardpoint(*dockTargetID, info.Name, &work, nullptr);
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

// A TERM_RING terminal also accepts a ship on the segment from the hardpoint to 5000 behind
// it. x87: every unordered compare is false.
// Retail: 0x06f6bdd0
bool __cdecl IsShipAtDockPoint(unsigned int systemID, unsigned int const* shipID,
                               unsigned int const* dockTargetID, int const* dockIndex)
{
    pub::SpaceObj::TerminalInfo info;
    if (pub::SpaceObj::GetTerminalInfo(*dockTargetID, *dockIndex, info) != 0)
        return false;
    Vector hardpoint;
    Matrix hardpointOrientation;
    if (pub::SpaceObj::GetHardpoint(*dockTargetID, info.Name, &hardpoint, &hardpointOrientation) != 0)
        return false;
    CSystemInfo* system = FindSystemInfo(&systemID);
    if (system->FindShip(*shipID) == nullptr)
        return false;
    Vector shipPosition;
    Matrix shipOrientation;
    if (pub::SpaceObj::GetLocation(*shipID, shipPosition, shipOrientation) != 0)
        return false;

    switch (info.Type)
    {
    case TERM_BERTH:
    case TERM_MOOR_SMALL:
    case TERM_MOOR_MEDIUM:
    case TERM_MOOR_LARGE:
    {
        // x87 sum order (z*z + y*y) + x*x.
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
    // Unlike DistanceSquared, the three differences are not rounded to float here.
    double const deltaX = (double)shipPosition.x - hardpoint.x;
    double const deltaY = (double)shipPosition.y - hardpoint.y;
    double const deltaZ = (double)shipPosition.z - hardpoint.z;
    double distanceSquare = deltaZ * deltaZ + deltaY * deltaY + deltaX * deltaX;
    double distance = ApproximateSqrt((float)distanceSquare, distanceSquare);
    return (double)radius * 1.85f > distance;
}

// GetType's result is not tested; Server's GetType zeroes the type first, so a
// failure reads 0.
// Retail: 0x06f6e420
int __cdecl GetDockTypeForClasses(unsigned int const* dockTargetID,
                                  std::vector<unsigned int> const* classIDs)
{
    unsigned int targetType = 0;
    pub::SpaceObj::GetType(*dockTargetID, targetType);
    if ((targetType & (OBJ_JUMP_GATE | OBJ_JUMP_HOLE)) != 0)
        return TERM_JUMP;
    if ((targetType & OBJ_AIRLOCK_GATE) != 0)
        return TERM_AIRLOCK;
    if ((targetType & OBJ_DOCKING_RING) != 0)
        return Contains(*classIDs, ID_CAN_USE_BERTHS) ? TERM_RING : TERM_NONE;
    if (Contains(*classIDs, ID_CAN_USE_BERTHS))
        return TERM_BERTH;
    if (Contains(*classIDs, ID_CAN_USE_SMALL_MOORS))
        return TERM_MOOR_SMALL;
    if (Contains(*classIDs, ID_CAN_USE_MEDIUM_MOORS))
        return TERM_MOOR_MEDIUM;
    return Contains(*classIDs, ID_CAN_USE_LARGE_MOORS) ? TERM_MOOR_LARGE : TERM_NONE;
}

// FindSystemInfo / FindShip are not null-tested. Element 0 (the sorted leader)
// is skipped.
// Retail: 0x06f6dd80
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
        entry.Time = GetContentGameTime();
        entry.SystemID = *systemID;
        entry.ShipID = members[index]->SpaceObjID;
        entry.DockTargetID = *dockTargetID;
        entry.DockIndex = *dockIndex;
        entry.FinishOnClear = false;
        entry.NoTimeout = false;
        g_DockingShips.push_back(entry);
        unsigned int memberID = members[index]->SpaceObjID;
        pub::SpaceObj::Dock(memberID, *dockTargetID, *dockIndex, DOCK_HOST_RESPONSE_PROCEED);
    }
}

// The ship is not null-tested.
// Retail: 0x06f6df00
bool __cdecl IsPlayerInShipFormation(CSystemInfo* system, unsigned int shipID)
{
    if (FindContentPlayerStateByShip(&shipID) != nullptr)
        return true;
    std::vector<CContentShipBase*> members;
    CContentShipBase* ship = static_cast<CContentShipBase*>(system->FindShip(shipID));
    CollectFormationMembers(&members, ship->GetFormationID());
    for (std::vector<CContentShipBase*>::iterator it = members.begin(); it != members.end(); ++it)
    {
        unsigned int memberID = (*it)->SpaceObjID;
        if (FindContentPlayerStateByShip(&memberID) != nullptr)
            return true;
    }
    return false;
}

// The leader is not null-tested, nor GetTerminalInfo's status.
// Retail: 0x06f6ed10
void __cdecl FollowLeaderIntoDock(CContentShipBase* ship)
{
    if (ship->GetFormationSlot() == 0 || ship->GetFormationID() == NO_FORMATION_ID)
        return;
    CContentShipBase* leader = FindFormationLeader(ship->GetFormationID());
    unsigned int const leaderID = leader->SpaceObjID;
    std::list<DockQueueEntry>::iterator it = g_DockingShips.begin();
    while (it != g_DockingShips.end() && it->ShipID != leaderID)
        ++it;
    if (it == g_DockingShips.end())
        return;

    unsigned int dockTargetID = it->DockTargetID;
    int const dockIndex = it->DockIndex;
    pub::SpaceObj::TerminalInfo info;
    pub::SpaceObj::GetTerminalInfo(it->DockTargetID, dockIndex, info);
    if (info.Type != TERM_JUMP && info.Type != TERM_AIRLOCK)
        return;

    DockQueueEntry entry;
    entry.Time = GetContentGameTime();
    entry.SystemID = ship->GetSystem()->GetSystemID();
    entry.ShipID = ship->SpaceObjID;
    entry.DockTargetID = dockTargetID;
    entry.DockIndex = dockIndex;
    entry.FinishOnClear = false;
    entry.NoTimeout = false;
    g_DockingShips.push_back(entry);
    unsigned int shipID = ship->SpaceObjID;
    pub::SpaceObj::Dock(shipID, dockTargetID, dockIndex, DOCK_HOST_RESPONSE_PROCEED);
}

// GetType's status is not tested; with index -1 FindShip is not null-tested.
// On DOCK_HOST_RESPONSE_BUSY a player's ship, a ship with a player in its formation, or a
// space object of creation kind 0 / 1 (read whatever the object is) queues behind the players
// already waiting; any other ship goes to the end.
// Retail: 0x06f6e110
int HandleDockRequest(pub::Controller::DockRequestMessage const* request)
{
    unsigned int targetType = 0;
    pub::SpaceObj::GetType(request->DockTargetID, targetType);
    int dockIndex = (targetType & OBJ_DOCKING_RING) != 0 ? 0 : -1;
    int const response = TryStartDocking(request->SystemID, &request->ShipID,
                                         &request->DockTargetID, &dockIndex,
                                         request->NoTimeout);
    CSystemInfo* system = FindSystemInfo(&request->SystemID);

    if (response != DOCK_HOST_RESPONSE_NO_TERMINAL)
    {
        CGcsDockGrantedEvent event;
        event.System = system;
        if (dockIndex != -1)
        {
            pub::SpaceObj::TerminalInfo info;
            pub::SpaceObj::GetTerminalInfo(request->DockTargetID, dockIndex, info);
            event.DockType = info.Type;
        }
        else
        {
            CContentShipBase* ship =
                static_cast<CContentShipBase*>(system->FindShip(request->ShipID));
            event.DockType = (unsigned int)(
                GetDockTypeForClasses(&request->DockTargetID, &ship->GetClassIDs()));
        }
        event.Speaker = request->DockTargetID;
        event.Listener = request->ShipID;
        event.DockIndex = dockIndex;
        event.Response = response;
        g_GcsConversations.QueueConversation(&event);
    }

    if (response == DOCK_HOST_RESPONSE_PROCEED)
    {
        unsigned int dockTargetType = 0;
        pub::SpaceObj::GetType(request->DockTargetID, dockTargetType);
        pub::SpaceObj::Dock(request->ShipID, request->DockTargetID, dockIndex,
                            DOCK_HOST_RESPONSE_PROCEED);
        if ((dockTargetType & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) != 0)
        {
            DockFormationFollowers(&request->SystemID, &request->ShipID, &request->DockTargetID,
                                   &dockIndex);
        }
        else
        {
            bool const releasePlayers = (dockTargetType & (OBJ_DOCKING_RING | OBJ_STATION)) != 0;
            BreakFormationAtDock(&request->SystemID, &request->ShipID, false,
                                 releasePlayers);
        }
        return response;
    }

    if (response == DOCK_HOST_RESPONSE_BUSY)
    {
        DockQueueEntry entry;
        entry.Time = GetContentGameTime();
        entry.SystemID = request->SystemID;
        entry.ShipID = request->ShipID;
        entry.DockTargetID = request->DockTargetID;
        entry.DockIndex = dockIndex;
        entry.FinishOnClear = false;
        entry.NoTimeout = false;

        bool behindPlayers = FindContentPlayerStateByShip(&entry.ShipID) != nullptr ||
                              IsPlayerInShipFormation(system, entry.ShipID);
        if (!behindPlayers)
        {
            CContentNpcShip* object =
                static_cast<CContentNpcShip*>(system->FindSpaceObj(entry.ShipID));
            behindPlayers = object != nullptr &&
                             (object->GetCreationKind() == NPC_CREATION_MISSION ||
                              object->GetCreationKind() == NPC_CREATION_RANDOM_MISSION);
        }
        std::list<DockQueueEntry>::iterator position = g_DockWaitingShips.end();
        if (behindPlayers)
        {
            position = g_DockWaitingShips.begin();
            while (position != g_DockWaitingShips.end() &&
                   FindContentPlayerStateByShip(&position->ShipID) != nullptr)
                ++position;
        }
        g_DockWaitingShips.insert(position, entry);
        pub::SpaceObj::Dock(request->ShipID, request->DockTargetID, -1, DOCK_HOST_RESPONSE_BUSY);
        return response;
    }

    if (response == DOCK_HOST_RESPONSE_NO_FITTING_TERMINAL || response == DOCK_HOST_RESPONSE_ACCESS_DENIED ||
        response == DOCK_HOST_RESPONSE_DENIED_HOSTILE || response == DOCK_HOST_RESPONSE_NO_TERMINAL)
    {
        pub::SpaceObj::Dock(request->ShipID, request->DockTargetID, dockIndex,
                            (DockHostResponse)response);
    }
    return response;
}

// The system is not null-tested, nor the player state of a non-NPC member.
// The original reads the leader's guide whatever the ship is (for a player's ship that is part
// of m_CalmSince); here a guide is read from NPC ships only. In the original InstantTradelane
// directives also answer GetType with OBJLIST_DOCK: their bytes (and some past the end of the
// object) are copied as a dock op that keeps their own op type, which Server's SubmitDirective
// refuses for a player's ship without sending anything. Here only Dock directives are copied,
// so neither gives a dock order.
// Retail: 0x06f6d920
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
        CContentSpaceObj* object = system->FindSpaceObj(members[index]->SpaceObjID);
        if (object != nullptr)
        {
            npcMembers.push_back(static_cast<CContentShipBase*>(object));
            continue;
        }
        unsigned int memberID = members[index]->SpaceObjID;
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
        // The copy lives in a list that owns its references.
        MissionDirectiveList directives;
        directives.Items = leader->CopyDirectives();
        std::list<DockQueueEntry>::iterator entry =
            FindDockQueueEntry(&g_DockingShips, player->SpaceObjID);
        if (!directives.Items.empty())
        {
            CObjListDock* dock = directives.Items.front()->GetType() == OBJLIST_DOCK
                                     ? dynamic_cast<CObjListDock*>(directives.Items.front())
                                     : nullptr;
            if (dock != nullptr)
            {
                pub::AI::CDirectiveDockOp op(dock->Op);
                if (entry != g_DockingShips.end())
                {
                    op.DockObjectID = entry->DockTargetID;
                    op.HasDockPortIndex = 1;
                    op.DockPortIndex = entry->DockIndex;
                }
                pub::AI::SubmitDirective(player->SpaceObjID, &op);
            }
        }
        else if (entry != g_DockingShips.end())
        {
            pub::AI::CDirectiveDockOp op;
            op.Priority = 1;
            op.DockObjectID = entry->DockTargetID;
            op.HasDockPortIndex = 1;
            op.DockPortIndex = entry->DockIndex;
            pub::AI::SubmitDirective(player->SpaceObjID, &op);
        }
    }
}

// Retail: 0x06f6d040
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
        unsigned int memberID = members[index]->SpaceObjID;
        CContentPlayerState* player = FindContentPlayerStateByShip(&memberID);
        if (player == nullptr)
            continue;
        unsigned int const playerID = player->GetPlayerID();
        if (IsContentGateLocked(&playerID, dockTargetID))
            RemoveFromFormation(members[index]);
    }
}

// Server's GetDockingTarget zeroes the out value first, so a failed call reads 0.
// Retail: 0x06f6cb20
bool __cdecl IsGroupAtDockBase(unsigned int const* group, unsigned int const* objectID)
{
    unsigned int baseID = 0;
    pub::SpaceObj::GetDockingTarget(*objectID, baseID);
    if (baseID == 0)
        return false;
    CContentBase* base = FindContentBaseInfo(&baseID);
    return base->FindFaction(*group) != nullptr;
}

// The original has two copies of one body that differ only in the attitude source.
// x87: an unordered attitude refuses.
// Retail: 0x06f6cb90
bool __cdecl CanUseDockTarget(std::vector<unsigned int> const* classIDs, int const* shipRep,
                              unsigned int const* group, unsigned int const* shipID,
                              unsigned int const* dockTargetID)
{
    if (IsGateLockedForShip(*shipID, *dockTargetID))
        return false;

    // As in the original, GetRep's result is not checked and the out-values start as argument
    // pointers: a failed GetRep (it writes only on success) leaves the pointer value, and the
    // next call reads it as the rep. GetAffiliation always writes its out-value (-1 on
    // failure).
    float attitude = 1.0f;
    if (*shipRep != -1)
    {
        // The target rep starts as the shipRep pointer.
        int targetRep = (int)reinterpret_cast<uintptr_t>(shipRep);
        pub::SpaceObj::GetRep(*dockTargetID, targetRep);
        pub::Reputation::GetAttitude(targetRep, *shipRep, attitude);
    }
    else if (*group != 0xffffffff)
    {
        // The target rep starts as the group pointer, the affiliation as the shipID pointer.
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
        switch (info.Type)
        {
        case TERM_JUMP:
        case TERM_AIRLOCK:
            return true;
        default:
            if (DoesTerminalFitClasses(info.Type, classIDs))
                return true;
            break;
        }
        ++index;
        if (pub::SpaceObj::GetTerminalInfo(*dockTargetID, index, info) != 0)
            return false;
    }
}

// Retail: 0x06f6bc20
void __cdecl ApplyDockTerminalStates()
{
    std::vector<unsigned int> occupiedTargets;
    for (std::vector<DockTerminal>::iterator pending = g_DockTerminals.begin();
         pending != g_DockTerminals.end(); ++pending)
    {
        std::vector<DockTerminal>::iterator applied = g_DockTerminalsApplied.begin();
        for (; applied != g_DockTerminalsApplied.end(); ++applied)
        {
            if (applied->DockTargetID == pending->DockTargetID &&
                applied->DockIndex == pending->DockIndex)
                break;
        }

        if (applied != g_DockTerminalsApplied.end())
        {
            if (applied->Occupied == pending->Occupied)
                continue;
            if (pub::SpaceObj::Activate(pending->DockTargetID, pending->Occupied,
                                        pending->DockIndex) != 0)
                continue;
            applied->Occupied = pending->Occupied;
        }
        else
        {
            if (pub::SpaceObj::Activate(pending->DockTargetID, pending->Occupied,
                                        pending->DockIndex) != 0)
                continue;
            g_DockTerminalsApplied.push_back(*pending);
        }
        if (pending->Occupied)
            occupiedTargets.push_back(pending->DockTargetID);
    }
    g_DockTerminals.clear();

    for (int index = 0; index < (int)occupiedTargets.size(); ++index)
    {
        unsigned int const controller = 0;
        unsigned int targetID = occupiedTargets[index];
        pub::Controller::_SendMessage(controller, pub::Controller::Message::JUMPGATE_ACT, &targetID);
    }
}
