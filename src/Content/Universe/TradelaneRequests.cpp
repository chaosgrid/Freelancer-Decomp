// Implementation of the trade lane request handlers declared in TradelaneRequests.h.
//
// Retail: Content.dll, TU55.

#include "Universe/TradelaneRequests.h"

#include "Core/ContentStaticIds.h"     // TU55 static IDs (DAT_06fd1d4c..DAT_06fd1d10)
#include "Core/ContentInternal.h"     // ObjectType
#include "Core/ContentPlayerState.h"   // FindContentPlayerStateByShip (FUN_06f49bc0)
#include "SpaceSupport/DockQueues.h"           // CGcsDockGrantedEvent (vtable 06fbbd70)
#include "Comms/Gcs.h"                  // g_GcsConversations (DAT_06fd1c08)
#include "Universe/SystemInfo.h"           // FindSystemInfo (FUN_06f75f30)
#include "Server/Pub.h"        // pub::SpaceObj::GetType / Activate / LaneResponse

#include <cstdint>

// FUN_06f6fcb0. The response stays 5 unless the object asked for is a trade lane ring (bit 7
// of GetType's low byte). A player ship whose route check (TU46 FUN_06f47ee0) answers 1 or 2
// gets response 1 (no event); any other answer, and every non-player ship, gets response 4
// with the GCS "granted" event (type 2) queued (FUN_06ee8d70, its float dropped).
void HandleTradelaneRequest(TradelaneRequest const* request)
{
    // Retail's out slot is the argument's own stack slot, so a failed GetType (it writes
    // nothing on -4/-2) leaves the parameter pointer there and its low byte is tested.
    unsigned int ringType = (unsigned int)reinterpret_cast<std::uintptr_t>(request);
    pub::SpaceObj::GetType(request->ringID, ringType);
    int response = DOCK_HOST_RESPONSE_NO_TERMINAL;
    if ((ringType & OBJ_TRADELANE_RING) != 0)
    {
        bool answered = false;
        CContentPlayerState* player = FindContentPlayerStateByShip(&request->shipID);
        if (player != nullptr)
        {
            int const check = player->CheckTradelaneRoute(request->ringID, request->endRingID); // FUN_06f47ee0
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
            event.m_System = FindSystemInfo(&request->systemID);
            event.m_Speaker = request->ringID;
            event.m_Listener = request->shipID;
            event.m_DockIndex = -1;
            event.m_DockType = 0;
            event.m_WaitedInQueue = false;
            event.m_Response = response;
            g_GcsConversations.QueueConversation(&event);
        }
    }
    pub::SpaceObj::LaneResponse(request->shipID, response);
    if (response == DOCK_HOST_RESPONSE_PROCEED)
        pub::SpaceObj::Activate(request->ringID, true, (int)request->shipID);
}

// FUN_06f6fc90.
void HandleTradelaneRelease(TradelaneRequest const* request)
{
    pub::SpaceObj::Activate(request->ringID, false, (int)request->shipID);
}
