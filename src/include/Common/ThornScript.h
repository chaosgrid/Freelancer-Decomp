// Thorn script glue of Common.dll: the entity descriptor types of thorn.dll and the ThornGet*
// and ThornScript* accessors.
//
// The accessors are implemented in Bases/ThornScript.cpp; Thorn.h publishes the layouts
// of the descriptors.
//
// Retail: Common.dll, Common\ThornScript.cpp.

#pragma once

#include "Exports.h"
#include "Csys.h"
#include "Thorn/Thorn.h"

// ---------------------------------------------------------------------------
// The original's names for thorn.dll's entity descriptor and its two property tails, as
// Common's exported signatures use them. The layouts are the ones Thorn.h publishes; the names
// stay distinct types for those signatures.
// ---------------------------------------------------------------------------
struct ThornEntity : ThornEntitySnap
{
};

// The light entity's property tail.
struct ThornLightProperties : ThornLightProps
{
};

// The camera / monitor entity's property tail: fovh, near, far, aspect.
// RoomData::AddSetScriptCamera reads the first three.
struct ThornCameraProperties : ThornCameraProps
{
};
static_assert(sizeof(ThornCameraProperties) == 0x10, "camera tail is four floats");

// Thorn glue. The user-property accessors share one shape: the entity handle by index, then
// the user property by key, 0 meaning "found".
COMMON_API char const* __cdecl ThornGetUserString(IScriptEngine* engine, int index, char const* key);
// The same lookup parsed with atoi / atof.
COMMON_API bool __cdecl ThornGetUserInt(IScriptEngine* engine, int index, char const* key,
                                        int* out);
COMMON_API bool __cdecl ThornGetUserFloat(IScriptEngine* engine, int index, char const* key,
                                          float* out);
// Reads the entity's UsrFlg byte: bit 0 -> 1, bit 1 -> 2 (bit 1 wins), else 0.
// The second parameter is accepted and ignored, as in the original.
COMMON_API unsigned long __cdecl ThornGetRenderType(ThornEntity const* entity, char const* unused);
// Creates the "IScriptEngine" component through DALib::g_Dacom, queries
// "1.11_IScriptEngine" off it, then feeds it the script file opened as a "DOS" filesystem.
COMMON_API IScriptEngine* __cdecl ThornScriptLoad(char const* path);
// Releases the engine and nulls the pointer; in the original it shares its body with
// DAEngineReleaseFilesystem.
COMMON_API void __cdecl ThornScriptDestroy(IScriptEngine** engine);
// The first THORN_ENTITY_DEFORMABLE entity whose "actor" user property equals actorName wins
// (with a null actorName: no actor property, or any actor except "player"); its Csys takes x
// and z from the entity position, y from its floor height, and the entity's orientation.
// Identity on a miss.
COMMON_API Csys __cdecl ThornScriptGetCsys(IScriptEngine* engine, char const* actorName);
