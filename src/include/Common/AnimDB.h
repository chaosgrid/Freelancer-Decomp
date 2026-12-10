// AnimDB: Common.dll's table of registered animation channels, which it ticks once per frame.
//
// Retail exports two registration families: Add(int) / Rem(int) for freelancer.exe (muzzle joint,
// bay, gates) and Add(CVChannel*) / Rem(CVChannel const*) for per-frame joint channels, plus Count,
// Shutdown and Update. Defined in src/Game/Common/Objects/AnimDB.cpp.
//
// Retail: Common.dll, namespace AnimDB.

#pragma once

#include "Exports.h"


namespace AnimDB {

// An animation channel with no data of its own. AnimDB::Update calls Tick() on every
// registered channel; Add(CVChannel*) reads GetID(). No virtual destructor: nothing deletes a
// channel through this type. Derived classes: CEGun::CJointChannel in Common and one more in
// freelancer.exe.
struct CVChannel  // retail: VChannel
{
    virtual void Tick(float dt) = 0;
    virtual int GetID() const = 0;     // engine instance, -1 when unbound
};

COMMON_API void __cdecl Add(int playbackID);
COMMON_API void __cdecl Add(CVChannel* chan);
COMMON_API void __cdecl Rem(int playbackID);
COMMON_API void __cdecl Rem(CVChannel const* chan);
COMMON_API unsigned int __cdecl Count();
COMMON_API void __cdecl Shutdown();
COMMON_API void __cdecl Update(float dt);

} // namespace AnimDB
