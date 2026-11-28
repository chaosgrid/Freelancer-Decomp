// Private to the game object source files: the narrowing, create and server helpers they all use.
//
// Retail: freelancer.exe, Client\space\Gameobj.cpp.

#pragma once

#include "Space/client_gameobj.h"

#include "common_cobject.h"
#include "server_pub.h"       // IServer (DAT_0067ecd0)
#include "Network/server_connect.h"      // GetLocalServerInterface (DAT_0067ecd0)

namespace
{
    // The object narrowed by (ObjectClass & Mask) == Mask, null otherwise. `this + 0xc` (the
    // CBase sub-object) is never null for a live gameobj, so the tests retail makes on it and on
    // `this` fold into the object test.
    CObject* NarrowObject(FClientGameobj const* Self, unsigned Mask)
    {
        CObject* const Obj = Self->Object;
        if (Obj == nullptr || (static_cast<unsigned>(Obj->ObjectClass) & Mask) != Mask)
            return nullptr;
        return Obj;
    }

    // FUN_00547760 (solar, 0x303) / FUN_005465d0 (ship, 0x503). No null test on the narrowed
    // object before connect.
    bool FindAndConnect(FClientEquippedObj* Self, CObject::Class ObjectClass, unsigned const& Id)
    {
        // The reference overload ?Find@CObject@@SAPAU1@ABIW4Class@1@@Z, as the exe imports.
        Self->Object = CObject::Find(Id, ObjectClass);
        Self->advise(true);
        static_cast<CEqObj*>(NarrowObject(Self, static_cast<unsigned>(ObjectClass)))
            ->connect(static_cast<INotify*>(Self));
        return Self->Object != nullptr;
    }

    // The server interface every multiplayer path talks to: DAT_0067ecd0.
    IServer* LocalServer()
    {
        return GetLocalServerInterface();
    }
}

// The create tail FUN_005477d0 (solar, 0x303) and LAB_00546550 (ship, 0x503) share. No
// null test on the narrowed object. Defined in client_gameobj.cpp, one function for both callers.
void CreateOpenConnect(FClientEquippedObj* Self, CObject::Class ObjectClass, Archetype::Root* Arch);
