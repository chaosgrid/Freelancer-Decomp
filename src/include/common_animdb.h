// AnimDB: Common.dll's table of registered animation channels, which it ticks once per frame.
//
// Retail exports two registration families: Add(int) / Rem(int) for freelancer.exe (muzzle joint,
// bay, gates) and Add(VChannel*) / Rem(VChannel const*) for per-frame joint channels, plus Count,
// Shutdown and Update. Defined in src/Common/Objects/common_animdb.cpp.
//
// Retail: Common.dll, namespace AnimDB.

#pragma once

#include "common_exports.h"


namespace AnimDB {

// Retail RTTI ".?AUVChannel@AnimDB@@": an abstract struct with no data and two __thiscall
// slots. AnimDB::Update calls slot 0 on every registered channel (.text:0627def0);
// Add(VChannel*) calls slot 1 (.text:0627d4df). No virtual destructor: retail never deletes a channel through this type. Known derived
// classes: CEGun::JointChannel (Common, vftable .rdata:0639d200); freelancer.exe carries one
// more (its RTTI base list at .rdata:005eda74).
struct CVChannel  // retail: VChannel
{
    virtual void Tick(float dt) = 0;   // slot 0 (+0x00)
    virtual int GetID() const = 0;     // slot 1 (+0x04): engine instance, -1 when unbound
};

COMMON_API void __cdecl Add(int playbackID);                 // 0x0627d8a0 ?Add@AnimDB@@YAXH@Z
COMMON_API void __cdecl Add(CVChannel* chan);                 // 0x0627d4a0 ?Add@AnimDB@@YAXPAUVChannel@1@@Z
COMMON_API void __cdecl Rem(int playbackID);                 // 0x0627dc80 ?Rem@AnimDB@@YAXH@Z
COMMON_API void __cdecl Rem(CVChannel const* chan);           // 0x0627d680 ?Rem@AnimDB@@YAXPBUVChannel@1@@Z
COMMON_API unsigned int __cdecl Count();                     // 0x0627e480 ?Count@AnimDB@@YAIXZ
COMMON_API void __cdecl Shutdown();                          // 0x0627d470 ?Shutdown@AnimDB@@YAXXZ
COMMON_API void __cdecl Update(float dt);                    // 0x0627dda0 ?Update@AnimDB@@YAXM@Z

} // namespace AnimDB
