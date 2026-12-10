// Implementation of the trade lane request handlers declared in TradelaneRequests.h.
//
// Retail: Content.dll.

#include "TradelaneRequests.h"

#include "Core/StaticIDs.h"
#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "Comms/Gcs.h"
#include "Universe/SystemInfo.h"
#include "Server/Pub.h"

#include <cstdint>

// The response stays DOCK_HOST_RESPONSE_NO_TERMINAL unless the object asked for is a trade
// lane ring. A player ship whose route check (CContentPlayerState::CheckTradelaneRoute)
// answers 1 or 2 gets DOCK_HOST_RESPONSE_ACCESS_DENIED (no event); any other answer, and every
// non-player ship, gets DOCK_HOST_RESPONSE_PROCEED with the GCS "granted" event queued.
// Retail: 0x06f6fcb0
void HandleTradelaneRequest(pub::Controller::TradelaneRequestMessage const* request)
{
    // As in the original, the type starts as the request pointer itself: a failed GetType
    // writes nothing, and the pointer's low byte is then tested.
    unsigned int ringType = (unsigned int)reinterpret_cast<std::uintptr_t>(request);
    pub::SpaceObj::GetType(request->RingID, ringType);
    int response = DOCK_HOST_RESPONSE_NO_TERMINAL;
    if ((ringType & OBJ_TRADELANE_RING) != 0)
    {
        bool answered = false;
        CContentPlayerState* player = FindContentPlayerStateByShip(&request->ShipID);
        if (player != nullptr)
        {
            int const check = player->CheckTradelaneRoute(request->RingID, request->EndRingID);
            if (check == 1)
            {
                response = check;
                answered = true;
            }
            else if (check == 2)
            {
                response = DOCK_HOST_RESPONSE_ACCESS_DENIED;
                answered = true;
            }
        }
        if (!answered)
        {
            response = DOCK_HOST_RESPONSE_PROCEED;
            CGcsDockGrantedEvent event;
            event.System = FindSystemInfo(&request->SystemID);
            event.Speaker = request->RingID;
            event.Listener = request->ShipID;
            event.DockIndex = -1;
            event.DockType = 0;
            event.WaitedInQueue = false;
            event.Response = response;
            g_GcsConversations.QueueConversation(&event);
        }
    }
    pub::SpaceObj::LaneResponse(request->ShipID, response);
    if (response == DOCK_HOST_RESPONSE_PROCEED)
        pub::SpaceObj::Activate(request->RingID, true, (int)request->ShipID);
}

// Retail: 0x06f6fc90
void HandleTradelaneRelease(pub::Controller::ShipRequestMessage const* release)
{
    pub::SpaceObj::Activate(release->TargetID, false, (int)release->ShipID);
}
