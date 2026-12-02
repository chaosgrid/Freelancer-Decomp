// Thorn script glue of Common.dll: the entity descriptor types of thorn.dll and the ThornGet*
// and ThornScript* accessors.
//
// The accessors are implemented in Bases/common_roomdata.cpp; thorn_iface.h publishes the layouts
// of the descriptors.
//
// Retail: Common.dll, Common\ThornScript.cpp.

#pragma once

#include "common_exports.h"
#include "common_csys.h"
#include "thorn_iface.h" // ThornEntitySnap, ThornLightProps, IScriptEngine

// ---------------------------------------------------------------------------
// The retail names Common's exports give thorn.dll's entity descriptor (IScriptEngine slot 9)
// and its two property tails, e.g. ?ThornGetRenderType@@YAKPBUThornEntity@@PBD@Z and
// ?add_set_script_light@RoomData@@AAEXKABVCsys@@PBUThornLightProperties@@E@Z. The layouts are
// the ones thorn_iface.h publishes; the names stay distinct types for the mangled signatures.
// ---------------------------------------------------------------------------
struct ThornEntity : ThornEntitySnap
{
};

// The LIGHT entity's tail at +0x44 (0x90 bytes).
struct ThornLightProperties : ThornLightProps
{
};

// The CAMERA / MONITOR entity's tail at +0x44: fovh, near, far, aspect.
// add_set_script_Camera (06275a50) reads the first three.
struct ThornCameraProperties
{
    float fovh;      // +0x00 (entity +0x44)
    float nearPlane; // +0x04
    float farPlane;  // +0x08
    float aspect;    // +0x0c
};
static_assert(sizeof(ThornCameraProperties) == 0x10, "camera tail is four floats");

// Thorn glue -- E:\FL\Scratch\Source\Common\ThornScript.cpp.
// All five accessors below share one shape: entity name from slot 7 (+0x1c), user property
// from slot 33 (+0x84), 0 meaning "found".
COMMON_API char const* __cdecl ThornGetUserString(IScriptEngine* engine, int index, char const* key);
// 0x0627bd00 / 0x0627bca0 -- the same lookup parsed with atol / atof.
COMMON_API bool __cdecl ThornGetUserInt(IScriptEngine* engine, int index, char const* key,
                                        int* out);
COMMON_API bool __cdecl ThornGetUserFloat(IScriptEngine* engine, int index, char const* key,
                                          float* out);
// 0x0627bd60. Reads the flag byte at entity +0x42: bit 0 -> 1, bit 1 -> 2 (bit 1 wins), else 0.
// The second parameter is accepted and ignored, exactly as in retail.
COMMON_API unsigned long __cdecl ThornGetRenderType(ThornEntity const* entity, char const* unused);
// 0x0627b8f0. Creates the "IScriptEngine" component through DALib::g_Dacom, queries
// "1.11_IScriptEngine" off it, then feeds it the script file opened as a "DOS" filesystem.
COMMON_API IScriptEngine* __cdecl ThornScriptLoad(char const* path);
// 0x0627ba10 -- folded onto DAEngine_release_filesystem in retail: release through slot 2 and null.
COMMON_API void __cdecl ThornScriptDestroy(IScriptEngine** engine);
// 0x0627ba30. The first type-2 entity whose "actor" user property equals ActorName wins (with a
// null ActorName: no actor property, or any actor except "player"); its Csys is
// {x from +0x08, y from +0x44, z from +0x10} with the 3x3 at +0x14. Identity on a miss.
COMMON_API Csys __cdecl ThornScriptGetCsys(IScriptEngine* engine, char const* actorName);
