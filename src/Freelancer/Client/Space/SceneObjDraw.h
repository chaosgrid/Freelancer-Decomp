// The in-space scene draw: the space-object mesh draw walk, the light grid, the object lighting
// and LOD pick, the draw queue, and the far-clip globals.
//
// Retail: freelancer.exe, Client\space\Gamecam.cpp and Gameobj.cpp.

#pragma once

#include "EngBase/IEngineInstance.h"

struct CSpaceCamera;
struct ICamera;
struct CNebulaEffect;
struct CEngineLight; // Common/Graphics/EngineLight.h
struct IObjInspect;
struct CI3DMathEngine;
class CClientGameobj;
class CClientEquippedObj;

// Gameobj.cpp's math engine, acquired on first use.
CI3DMathEngine* GameobjMathEngine();

struct GameobjEffectList; // Objects/GameObj.h

// 1.0 - the generic effect perf, left unrounded on the FPU. Callers include
// CClientGameobj::UpdateDrawLighting and the first-person cockpit pass.
double SpaceEffectPerfOneMinus();

// The StarSys per-object lighting: ambient (with the containing nebula's lerp and fog), then
// the nearby lights. Callers: the cockpit pass, the asteroid ambient and
// CClientGameobj::UpdateDrawLighting.
void SpaceApplyObjectLighting(Vector const* pos3, float radius, ICamera* camera, CNebulaEffect* nebula,
                              float fogFactor, unsigned char flag);

// DALib::g_Engine queried for IFLAppearance, then SetInstanceValue(instID, archPath) /
// GetOverrideMaterial(index, out); true when the call returned >= 0, false when the query
// failed. Callers: the draw submits and the Ship draw.
bool SetAppearanceInstanceValue(InstanceIndex instID, void* archPath);
bool GetAppearanceOverrideMaterial(unsigned long index, void** out);

// The layerFlags bits CGameCamera::DrawScene tests (the in-space frame passes 0xffff).
enum SceneLayer
{
    SCENE_LAYER_BACKGROUND = 0x1,   // the background star sphere
    SCENE_LAYER_SHIPS = 0x20,       // the ships' gameobj list (with option SHIPS)
    SCENE_LAYER_SOLARS = 0x40,      // every large solar
    SCENE_LAYER_PROJECTILES = 0x80, // guided, mine and countermeasure lists (with option PROJECTILES)
    SCENE_LAYER_EFFECTS = 0x100,    // the effects pass
    SCENE_LAYER_DEBRIS = 0x400,     // the debris list (with option DEBRIS)
    SCENE_LAYER_LOOT = 0x800        // the loot list (with option DEBRIS)
};

// Nearby light collect from the XZ light grid (max 4 typical).
int SpaceCollectNearbyLights(CEngineLight** outSlots, int maxSlots, float const* pos3, float radius,
                             unsigned char flag);

// Default draw range / far clip: draw range 20000, far clip 21000.
// Caller: the system INI load (before the file opens).
void SpaceResetFarClip();

// [SystemInfo] space_farclip: far clip = max(farClip, 1000) (NaN kept), draw range = that -
// 1000.
void SpaceSetFarClip(float farClip);

// The field controller (a nebula) CGameCamera::SelectFieldControllers picked for the current
// camera, how far the camera is inside it (0 none, 1 partial, 2 fully) and its radius squared.
// Read by the particle visibility test.
CNebulaEffect* GetSpaceFieldController();
int GetSpaceFieldEnclosure();

// The values GetSpaceFieldEnclosure answers.
enum FieldEnclosure
{
    FIELD_ENCLOSURE_NONE = 0,    // the camera is in no nebula
    FIELD_ENCLOSURE_PARTIAL = 1, // the controller's zone is only partly around the camera
    FIELD_ENCLOSURE_INSIDE = 2   // fully inside it
};
float GetSpaceFieldRadiusSq();

// The draw queue's teardown: Heap::Shrink on the two node heaps, free() every queued node and
// empty the five bucket vectors. Callers: the space-state exit and the tail of
// CSpaceApp::Shutdown.
void SpaceDrawQueueRelease();
