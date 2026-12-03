// Private to the game object source files: the narrowing, create and server helpers they all use.
//
// Retail: freelancer.exe, Client\space\Gameobj.cpp.

#pragma once

#include "EquippedObj.h"

#include "Common/Object.h"
#include "Server/Pub.h"
#include "Server/IServer.h"   // IServer (DAT_0067ecd0)
#include "Network/ServerConnect.h"      // GetLocalServerInterface (DAT_0067ecd0)

namespace
{
    // FUN_00547760 (solar, 0x303) / FUN_005465d0 (ship, 0x503). No null test on the narrowed
    // object before connect.
    bool FindAndConnect(CClientEquippedObj* self, CObject::Class objectClass, unsigned const& id)
    {
        // The reference overload ?Find@CObject@@SAPAU1@ABIW4Class@1@@Z, as the exe imports.
        self->m_Object = CObject::Find(id, objectClass);
        self->Advise(true);
        ObjectCast<CEqObj>(self->m_Object, objectClass)
            ->Connect(static_cast<INotify*>(self));
        return self->m_Object != nullptr;
    }

    // The server interface every multiplayer path talks to: DAT_0067ecd0.
    IServer* LocalServer()
    {
        return GetLocalServerInterface();
    }
}

// The create tail FUN_005477d0 (solar, 0x303) and LAB_00546550 (ship, 0x503) share. No
// null test on the narrowed object. Defined in GameObj.cpp, one function for both callers.
void CreateOpenConnect(CClientEquippedObj* self, CObject::Class objectClass, Archetype::CRootArchetype* arch);
