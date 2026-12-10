// Engine-instance submit for UI widgets (CNNButtonControl and CNNStaticControl mesh branch),
// the cursor unproject and the CWinControl ray-versus-box hit test, all through the Win3D
// scene camera.
//
// Retail: freelancer.exe, Win3D engine submit helpers.

#pragma once

#include "EngBase/IEngineInstance.h"
#include "Common/Graphics/MeshHolder.h"
#include "Space/Cameras/SpaceCamera.h"

// The Win3D scene camera: the submit's arch anchor and the UI unproject camera
// (Win3DGetCamera).
extern CSpaceCamera g_Win3DSceneCamera;

// The lazily acquired 3DMathEngine of the plain submit and CWinButton::Update.
struct CI3DMathEngine;
extern CI3DMathEngine* g_Win3DObjectMath;

// Tinted submit (RGBA bytes). materialSelector goes to IFLAppearance::GetOverrideMaterial;
// depthTested picks the depth function and z-write states, restored afterwards. Both callers
// pass 1 for the selector. Nothing unless GAME_OPT_SHIP_WIRES is on.
void SubmitWin3DTintedEngineInstance(void* archAnchor, InstanceIndex engineInstance,
                                     unsigned char materialSelector, unsigned long flags,
                                     unsigned char const colorRGBA[4],
                                     unsigned char depthTested, float scale);

// Tinted submit with flags | DRAW_NO_VERTEX_COPY | 0x200, plus DRAW_NO_CHILDREN when frontCull
// is 0.
void SubmitWin3DTintedEngineInstanceWrapped(void* archAnchor, InstanceIndex engineInstance,
                                            unsigned char frontCull,
                                            unsigned char const colorRGBA[4],
                                            unsigned char depthTested, float scale,
                                            unsigned long flags);

// The material-parameter submit: nothing for INVALID_INSTANCE_INDEX (returns 1); else the
// depth states from depthTested, material 0 given parameter 0 = colorRGBA / 255 and parameter
// 0xa = param10, then the render with flags | DRAW_NO_CULL (| DRAW_NO_CHILDREN when frontCull
// is 0, | DRAW_ROTATE_OFFSET | DRAW_CONJUGATE with a scaled identity when scale != 1).
// Returns the renderer's answer. Callers: SubmitWin3DOutlinedEngineInstance and one caller
// that is not ported.
int SubmitWin3DMaterialEngineInstance(void* camera, InstanceIndex engineInstance, unsigned char frontCull,
                                      unsigned char const colorRGBA[4],
                                      unsigned char depthTested, float scale,
                                      unsigned char param10, unsigned long flags);

// The outlined wire: the material submit in black with depthTested 0 and parameter 0xa off,
// then the tinted submit with colorRGBA and flags | DRAW_NO_VERTEX_COPY | DRAW_NO_CULL
// (| DRAW_NO_CHILDREN when frontCull is 0). Caller: CNNStaticControl::Draw.
void SubmitWin3DOutlinedEngineInstance(void* camera, InstanceIndex engineInstance,
                                       unsigned char frontCull, unsigned char const colorRGBA[4],
                                       float scale, unsigned long flags);

// Three slab tests, strict < half.
bool Win3DRayHitsAABBHalfExtents(Vector const* halfExtents, Transform const* xform,
                                 Vector const* rayDir);

