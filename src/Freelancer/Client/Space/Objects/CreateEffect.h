// Private to ClientShipGameobj.cpp and ClientSolarGameobj.cpp: the createeffect.h sequence
// the notify handlers share. Defined in ClientShipGameobj.cpp.
//
// Retail: freelancer.exe, Client\space\createeffect.h.

#pragma once

#include "Common/Graphics/VisEffectArch.h"  // EffectArch (a member by value)

class CClientGameobj;
class Transform;

// EffectArch's construct / destruct, used for the stack archetypes the notify handlers build,
// live with the registry in VisEffectArch.cpp. The stack archetype's destructor also runs when
// an exception leaves those handlers: hence a scoped object.
struct ScopedEffectArch
{
    ScopedEffectArch()
    {
        Arch.Construct();
    }
    ~ScopedEffectArch()
    {
        Arch.Destruct();
    }
    EffectArch Arch;

private:
    ScopedEffectArch(ScopedEffectArch const&) = delete;
    ScopedEffectArch& operator=(ScopedEffectArch const&) = delete;
};

// The createeffect.h sequence the notify handlers share (the ship's Notify once, the solar's
// three times). Only with EFFECTS on. The archetype is not AddRef'd; on success the companion
// is copied into go's effect list -- its arch entry keeps the address of the caller's stack
// archetype, as in the original. The local companion is cleared either way.
void CreateEffectOnGameobj(CClientGameobj* go, EffectArch* arch, long engineIndex,
                           Transform const* pose);
