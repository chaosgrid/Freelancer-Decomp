// Private to ClientShipGameobj.cpp and ClientSolarGameobj.cpp: the createeffect.h sequence
// the notify handlers share. Defined in ClientShipGameobj.cpp.
//
// Retail: freelancer.exe, Client\space\createeffect.h.

#pragma once

#include "Common/Graphics/VisEffectArch.h"  // EffectArch (a member by value)

class CClientGameobj;
class Transform;

// EffectArch's constructor / destructor (FUN_0040e250 / FUN_0040e2a0), used for the stack
// archetypes the notify handlers build, live with the registry in VisEffectArch.cpp.
// The stack archetype is EH state 0 of those frames, so its destructor also runs on the
// unwind path: hence a scoped object.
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

// The createeffect.h sequence the notify handlers inline (ship FUN_00545670, solar
// FUN_005478f0 three times; the attach step is out of line as FUN_005480c0 in the solar
// copies). Only with EFFECTS on. The archetype is not AddRef'd; on success the companion is
// copied into Go's effect list (FUN_004fcea0) -- slot 0 there keeps the address of the
// caller's stack archetype, exactly as retail's does. The local companion is cleared
// (FUN_00502d90) either way.
void CreateEffectOnGameobj(CClientGameobj* go, EffectArch* arch, long engineIndex,
                           Transform const* pose);
