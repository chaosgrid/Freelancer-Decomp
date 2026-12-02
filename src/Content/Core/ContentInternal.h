// Helpers shared inside Content.dll (not a DACOM surface): the id value mask, game time,
// vector helpers, the data-path helpers, the [Developer] switch of freelancer.ini, and the
// factory function of every controller that CreateInstance builds.
//
// Definitions are spread over Content.cpp, GameSupport.cpp, ContentDataPath.cpp,
// ContentDeveloper.cpp, BasePop.cpp, SpacePop.cpp and SpaceSupport.cpp, as the comment on each
// declaration says.
//
// Retail: Content.dll.

#pragma once

#include "Content/Content.h"
#include "Common/Archetype.h"   // ObjectType (OBJECT_TYPE bits)
#include "Common/IObjInspectImpl.h"       // BehaviorTypeID, TERMINAL_TYPE (TERM_*)
#include "X86Math/X86Math.h"

#include <cstdio>
#include <windows.h>

// The value bits of an id (nickname, system, base, object and ID_String ids): retail tests an
// id for "set" with TEST id,0x3fffffff and compares the masked values.
constexpr unsigned int ID_VALUE_MASK = 0x3fffffff;

extern HMODULE g_ContentModule;

// Retail DAT_06fce76c (.data, initial 1): module-wide id generator, post-incremented by
// the timer/handler-id writers of TU21, TU25, TU36, TU38, TU47 and TU53. Content.cpp.
extern unsigned int g_ContentNextUniqueID;

// Retail FUN_06efec10 (TU33, GameSupport.cpp): DAT_06fcf430, the game time accumulated
// from GameSupport heartbeats.
double __cdecl GetContentGameTime();

// Retail FUN_06efec20 (TU33, GameSupport.cpp): |*A - *B|, or the .rdata default
// DAT_06fb78f0 when either time is the -1.0 sentinel. Callers: GCS, TU54, TU57.
double __cdecl GetContentTimeDistance(double const* a, double const* b);

class Vector;   // common_ini.h

// Retail FUN_06eeaee0 (cdecl, COMDAT emitted in TU25; SpacePop.cpp): A - B returned by
// value, each component rounded to float. 34 call sites across TU25, TU37, TU40, TU45, TU46,
// TU52, TU53, TU54, TU58 and TU61.
Vector __cdecl SubtractVectors(Vector const& a, Vector const& b);

// Retail FUN_06f5aeb0 (cdecl, TU52; SpacePop.cpp): y = bits 0x5f3759df - (bits(Value)
// SAR 1); returns (1.5f - ((y * y) * Value) * 0.5f) * y on the x87 stack (double here).
// Callers in TU52 and TU53.
double __cdecl FastReciprocalSqrt(float value);

// Retail DAT_06fd1c74 (TU53, SpaceSupport.cpp): the SpaceSupport controller id, written by
// its ctor FUN_06f5cd10; timers of the message router are set on it.
extern unsigned int g_SpaceSupportControllerID;

// TU36 message router singleton (DAT_06fcf254); class in ContentMessageRouter.h.
class CContentMessageRouter;
extern CContentMessageRouter* g_MessageRouter;

CI3DMathEngine* __cdecl ContentAcquire3DMathEngine();
// The module's one lazily created engine (a deviation: retail has one per source file).
CI3DMathEngine* ContentMathEngine();
void __cdecl ContentSetGcsClampEnabled(unsigned char enabledByte);
bool __cdecl ContentIsGcsClampEnabled();
void __cdecl SpacePopSetGcsClampEnabled(unsigned char enabledByte);

class INIReader;

// Port-only (ContentDeveloper.cpp): freelancer.ini [Developer] missions_cannot_fail, 1 or 0, read
// at the first call. The FMissionScript constructor stores it to bIgnoreFail.
unsigned char ContentMissionsCannotFail();

// FUN_06f24280 (ContentDataPath.cpp): pub::GetDataPath() + _makepath + INI_Reader::open(path, false).
bool __cdecl OpenContentDataINI(char const* relativePath, INIReader* reader);

// FUN_06f243d0 (ContentDataPath.cpp; callers TU31 06efc589, TU38 06f16339): Out's position is
// Anchor * (cos Heading * Range, 0, -sin Heading * Range) and its rotation faces away from
// Anchor's position (the z column points from the anchor to Out, y stays in the vertical plane).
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
// StoryMissions.cpp: one class per CreateInstance name (FUN_06eeec50 table).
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

// SpacePop exclusion spheres (retail DAT_06fd0e58/5c/60).
void __cdecl SpacePopSetPopulationEnabled(unsigned char enabledByte);
unsigned char __cdecl SpacePopGetPopulationEnabled();
void __cdecl SpacePopSetEncounterEnabled(unsigned char enabledByte);
unsigned char __cdecl SpacePopGetEncounterEnabled();
void __cdecl SpacePopSetAttackClamp(unsigned char enabledByte);
bool __cdecl SpacePopPositionIsExcluded(Vector const* position);
void __cdecl SpacePopAddExclusionSphere(float x, float y, float z, float radius);
void __cdecl SpacePopRemoveExclusionSphere(float x, float y, float z, float radius);
void __cdecl SpacePopClearExclusionSpheres();
