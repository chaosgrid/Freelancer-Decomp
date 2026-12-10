// Helpers shared inside Content.dll (not a DACOM surface): the id value mask, game time,
// vector helpers, the data-path helpers, the [Developer] switch of freelancer.ini, and the
// factory function of every controller that CreateInstance builds.
//
// Definitions are spread over Content.cpp, GameSupport.cpp, DataPath.cpp,
// Developer.cpp, BasePop.cpp, SpacePop.cpp and SpaceSupport.cpp, as the comment on each
// declaration says.
//
// Retail: Content.dll.

#pragma once

#include "Content/Content.h"
#include "Common/Archetype.h"
#include "Common/IObjInspectImpl.h"
#include "X86Math/X86Math.h"

#include <cstdio>
#include <windows.h>

// The value bits of an id (nickname, system, base, object and IDString ids): an id counts as
// set when any of these bits is set, and ids compare by their masked values.
constexpr unsigned int ID_VALUE_MASK = 0x3fffffff;

extern HMODULE g_ContentModule;

// Module-wide id generator (Content.cpp), starting at 1; timer and handler ids are taken
// from it by post-increment.
extern unsigned int g_ContentNextUniqueID;

// GameSupport.cpp: the game time accumulated from GameSupport heartbeats.
double __cdecl GetContentGameTime();

// GameSupport.cpp: |*a - *b|, or -1.0 when either time is the -1.0 sentinel.
double __cdecl GetContentTimeDistance(double const* a, double const* b);

class Vector;   // INIReader.h

// SpacePop.cpp: a - b returned by value, each component rounded to float.
Vector __cdecl SubtractVectors(Vector const& a, Vector const& b);

// SpacePop.cpp: the integer-shift estimate y of 1 / sqrt(value) refined by one Newton step,
// (1.5f - ((y * y) * value) * 0.5f) * y, returned in double as the x87 stack holds it.
double __cdecl FastReciprocalSqrt(float value);

// SpaceSupport.cpp: the SpaceSupport controller id, written by its constructor; the message
// router sets its timers on it.
extern unsigned int g_SpaceSupportControllerID;

// The message router singleton; the class is in ContentMessageRouter.h.
class CContentMessageRouter;
extern CContentMessageRouter* g_MessageRouter;

// The module's one lazily created engine (the original has one per source file).
CI3DMathEngine* ContentMathEngine();
void __cdecl ContentSetGcsClampEnabled(unsigned char enabledByte);
bool __cdecl ContentIsGcsClampEnabled();
void __cdecl SpacePopSetGcsClampEnabled(unsigned char enabledByte);

class INIReader;

// Port-only (Developer.cpp): freelancer.ini [Developer] missions_cannot_fail, 1 or 0, read
// at the first call. The CMissionScript constructor stores it to m_IgnoreFail.
unsigned char ContentMissionsCannotFail();

// DataPath.cpp: opens relativePath under the data path (pub::GetDataPath()) with
// INIReader::Open(path, false).
bool __cdecl OpenContentDataINI(char const* relativePath, INIReader* reader);

// DataPath.cpp: out's position is anchor * (cos heading * range, 0, -sin heading * range) and
// its rotation faces away from anchor's position (the z column points from the anchor to out,
// y stays in the vertical plane).
void __cdecl PlaceFacingAnchor(Transform const* anchor, float const* heading, float const* range,
                               Transform* out);

IDLL* CreateGameSupport(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateSpaceSupport(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateBaseSupport(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateSpacePop(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateBasePop(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateStoryLauncher(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateStory(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateDestroyMission(char const* name, unsigned int controllerID, void const* parms);
// StoryMissions.cpp: one class per CreateInstance name.
IDLL* CreateGenericMission(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateMission01a(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateMission01b(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateMission02(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateMission03(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateMission04(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateMission05(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateMission06(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateMission07(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateMission08(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateMission09(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateMission10(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateMission11(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateMission12(char const* name, unsigned int controllerID, void const* parms);
IDLL* CreateMission13(char const* name, unsigned int controllerID, void const* parms);
