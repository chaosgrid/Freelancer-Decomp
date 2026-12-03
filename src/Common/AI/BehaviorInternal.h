// Helpers shared by the follower behavior source files, in namespace CmnBehavior.
//
// Used by Behavior.cpp, BaseFollowerBehavior.cpp, FormationBehavior.cpp and
// SystemManagerFormationLeader.cpp; defined in Behavior.cpp.
//
// Port-only: the helpers are retail inline code shared here to avoid repeating it.

#pragma once

#include "Common/SystemManager.h" // SystemManager, IObjRW, CObject

struct CShip; // Ship.h

namespace CmnBehavior
{
    // IObjInspect::is_player on the owner (Sys->m_SelfTarget.Iface); no null tests, as retail.
    bool OwnerIsPlayer(SystemManager* sys);

    // `[obj+0x4c] & 0x503 == 0x503` -- the object as a CShip if it is a ship, else null.
    CShip const* ShipOrNull(CObject const* object);
}
