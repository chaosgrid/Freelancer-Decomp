// The dock launch queue (DAT_06fd1b84, declared in DockLaunchQueue.h): ships queued to launch
// from a dock target, and their launch.
//
// Retail: Content.dll, TU53 (FUN_06f60340, FUN_06f603d0, FUN_06f607e0).

#include "DockLaunchQueue.h"

#include "Comms/Gcs.h"                 // CGcsLaunchEvent, CGcsDockHailHandler, GetGcsHandler, g_GcsConversations
#include "Core/ContentInternal.h"
#include "Missions/MissionObjList.h"   // CreateObjListDirective, CObjListDelay, CObjListLaunch
#include "NPCs/ContentNpcShip.h"
#include "DockQueues.h"   // CheckDockPermission, DockQueueEntry, g_DockingShips
#include "Universe/SystemInfo.h"
#include "Server/Pub.h"
#include "Server/Controller.h"         // pub::Controller::_SendMessage
#include "Server/SpaceObjInfo.h"       // TerminalInfo, GetTerminalInfo

#include <cmath>
#include <cstdlib>
#include <cstring>

CI3DMathEngine* GetSpaceMathEngine()
{
    return ContentMathEngine();
}

// Helpers local to this file.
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
} // namespace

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
                unsigned int shipID = ship->GetSpaceObjID();
                pub::SpaceObj::JumpIn(shipID, *dockTargetID);
            }
            else if ((targetType & (OBJ_DOCKING_RING | OBJ_JUMP_GATE | OBJ_TRADELANE_RING |
                                    OBJ_STATION | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE |
                                    OBJ_CAPITAL | OBJ_MINING)) != 0)   // 0x600de0
            {
                DockQueueEntry entry;
                entry.systemID = params.m_System->GetSystemID();
                entry.dockIndex = dockIndex;
                entry.dockTargetID = *dockTargetID;
                entry.shipID = ship->GetSpaceObjID();
                entry.finishOnClear = true;
                g_DockingShips.push_back(entry);

                if ((targetType & (OBJ_STATION | OBJ_CAPITAL)) != 0)
                {
                    // The dock hail handler keeps quiet about this ship for 30 s (FUN_06ee9b70;
                    // phantom DAT_06fbbb98 = 0, i.e. any).
                    int const handlerType = GCS_HANDLER_DOCK_HAIL;
                    void* const anyPhantom = nullptr;
                    unsigned int shipID = ship->GetSpaceObjID();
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
                event.m_Listener = ship->GetSpaceObjID();
                g_GcsConversations.QueueConversation(&event);

                if ((targetType & OBJ_STATION) == 0)
                {
                    unsigned int shipID = ship->GetSpaceObjID();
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
