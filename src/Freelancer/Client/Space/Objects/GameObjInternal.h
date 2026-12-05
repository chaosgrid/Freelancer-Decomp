// Private to the game object source files: the narrowing, create and server helpers they all use.
//
// Retail: freelancer.exe, Client\space\Gameobj.cpp.

#pragma once

#include "EquippedObj.h"

#include "Common/Object.h"
#include "Server/Pub.h"
#include "Server/IServer.h"   // IServer (DAT_0067ecd0)
#include "Network/ServerConnect.h"      // GetLocalServerInterface (DAT_0067ecd0), the server
                                        // interface every multiplayer path talks to

// FUN_00547760 (solar, 0x303) / FUN_005465d0 (ship, 0x503). No null test on the narrowed
// object before connect. Defined in GameObj.cpp, one function for both callers.
bool FindAndConnect(CClientEquippedObj* self, CObject::Class objectClass, unsigned const& id);

// The create tail FUN_005477d0 (solar, 0x303) and LAB_00546550 (ship, 0x503) share. No
// null test on the narrowed object. Defined in GameObj.cpp, one function for both callers.
void CreateOpenConnect(CClientEquippedObj* self, CObject::Class objectClass, Archetype::CRootArchetype* arch);
