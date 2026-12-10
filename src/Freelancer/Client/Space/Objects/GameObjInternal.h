// Private to the game object source files: the narrowing, create and server helpers they all use.
//
// Retail: freelancer.exe, Client\space\Gameobj.cpp.

#pragma once

#include "EquippedObj.h"

#include "Common/Object.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
// GetLocalServerInterface, the server interface every multiplayer path talks to.
#include "Network/ServerConnect.h"

// The Find of the solar and ship classes. No null test on the narrowed object before
// Connect. Defined in GameObj.cpp, one function for both callers.
bool FindAndConnect(CClientEquippedObj* self, CObject::Class objectClass, unsigned const& id);

// The create tail the solar and ship Create share. No null test on the narrowed object.
// Defined in GameObj.cpp, one function for both callers.
void CreateOpenConnect(CClientEquippedObj* self, CObject::Class objectClass, Archetype::CRootArchetype* arch);
