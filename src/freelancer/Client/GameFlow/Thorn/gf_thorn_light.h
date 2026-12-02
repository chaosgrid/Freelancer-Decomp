// Thorn_Light and Thorn_LightReference: the objects LIGHT entities of a Thorn script are bound
// to. RTTI .?AUThorn_Light@@ / .?AUThorn_LightReference@@.
//
// The script light registry, the engine light wrapper (GFLightWrapper) and the nearest-light
// selection the room draw uses are declared here too.
//
// Retail: freelancer.exe, Client\GF\ScriptLight.cpp.

#pragma once

// A Thorn_Light (operator new(0xa4) in FUN_0044e260, ctor FUN_00452fa0, identity vtable
// 0x005cd524) owns an engine light wrapper (FUN_00556fd0, below) and a slot of the script
// light registry DAT_0066d130 / DAT_0066d230, which the room draw enumerates (FUN_0044b450).
// A Thorn_LightReference (operator new(0x70) in FUN_0044e2d0, ctor FUN_00453480, identity vtable
// 0x005cd734) looks up a created light of the same name in the running scripts (FUN_00456790)
// and forwards to it.

#include "engine/engine_instance.h" // InstanceIndex / ArchetypeIndex
#include "common_csys.h"
#include "GameFlow/Thorn/gf_thorn_component.h"

struct GFLightWrapper;

// The script light registry at .data 0x0066d130 / 0x0066d230 (ScriptLight.cpp unit): 64
// engine-light wrappers and their enable bytes, filled by the Thorn_Light ctor
// (FUN_00452fa0), emptied by its release slot (LAB_00453100) and enumerated by the room's
// per-frame light list (FUN_0044b450 through FUN_00452f70 / FUN_00452f80).

// FUN_00452f70 -- the registry's capacity, 0x40.
int GFLightRegistryCount();

// FUN_00452f80 -- the wrapper in slot Index when its enable byte is exactly 1, else null.
// The wrapper is FUN_00556fd0's 8-byte { CEngineLight*, byte group }.
GFLightWrapper* GFLightRegistryGet(int index);

// FUN_00452fa0 tail: the first null slot takes the wrapper and the
// enable byte bOn != 0; returns that index, or -1 when all 64 are taken.
int GFLightRegistryAdd(GFLightWrapper* wrapper, bool on);

// The enable byte of slot Index, written by Thorn_Light's D3D-light slot 3 (LAB_00453310) and
// read by its slot 6 (LAB_004533f0). No range check, as retail.
void GFLightRegistrySetEnabled(int index, bool on);
bool GFLightRegistryIsEnabled(int index);

// LAB_00453100 head: clear the slot and its enable byte. The caller then resets its index
// to -1 and destroys the wrapper (FUN_00557130).
void GFLightRegistryRemove(int index);

struct CEngineLight;
struct D3DLight8;
class Csys;

// FUN_00556fd0's 8-byte result: the engine light and the light group byte. Both the script
// lights (FUN_00452fa0) and the room's own lights (FUN_004496b0, RoomControl+0xe4) are these.
struct GFLightWrapper
{
    CEngineLight* light;     // +0x00
    unsigned char group;     // +0x04
    unsigned char Pad05[3];
};

// FUN_00556fd0(Frame, Source, Direction, Group): operator new(8) zeroed, then the engine light
// (EngineLightCreate: Frame12 = position + 3x3 orientation, Direction = the local direction
// the orientation turns), then the group byte. Returns the wrapper.
GFLightWrapper* GFLightWrapperCreate(Csys const* frame12, D3DLight8 const* source,
                                      Vector const* direction, unsigned char group);

// FUN_00557130(GFLightWrapper** Field): nothing when *Field is null; otherwise the light is
// released through its slot 0 when present, both wrapper fields cleared, the wrapper freed and
// *Field nulled.
void GFLightWrapperDestroy(GFLightWrapper** field);

// FUN_005586f0 (cdecl) -- how strongly a light reaches Pos3, for the nearest-light pick.
// Directional: 3.0, taken. Range 0: 0, not taken. Point: 2 - dist^2/range^2. Spot: the same,
// unless Pos3 lies outside the half cone (cos(Phi/2)), when the cosine of the angle replaces
// the 2. Radius is passed by retail and never read.
bool GFLightScore(D3DLight8 const* d3d, Vector const* lightPos3, Vector const* dir3,
                  float const* pos3, float radius, float* outScore);

// FUN_00557170 (cdecl) -- every wrapper of List that holds a light of this Group and scores,
// inserted into OutLights / OutScores from the highest score down; *InOutCount comes in as the
// number of entries to clear and leaves as the count, cut to MaxCount at the end.
void GFLightsSelectNearest(GFLightWrapper* const* list, int count, float const* pos3,
                           float radius, unsigned char group, int maxCount,
                           CEngineLight** outLights, float* outScores, int* inOutCount);

// FUN_005572b0 (cdecl) -- the up to four best lights of Group for the engine instance's
// position, applied through FUN_004102c0 with the camera and no position.
struct ICamera;
void GFLightsApplyNearest(GFLightWrapper* const* list, int count, InstanceIndex instance,
                          unsigned char group, ICamera* camera);

struct CThornLight : CThornComponent
{
    // FUN_00452fa0 (thiscall, RET 0xc).
    CThornLight(Csys const& scriptFrame, GFScript* inOwner, ThornEntitySnap const* desc);

    // ICompoundControl (0x005cd550 / 0x005cd554)
    Genresult DACOM_API SetTransform(const Transform* transform12) override; // 11 LAB_004531e0
    Genresult DACOM_API GetTransform(Transform* outTransform12) override;    // 12 LAB_004532d0

    // IGeoTransformControl (0x005cd4c4..0x005cd4d0)
    Genresult DACOM_API SetPosition(const Vector* position) override;           // 3  LAB_00453130
    Genresult DACOM_API SetOrientation(const Matrix* orient9) override;         // 4  LAB_00453150
    Genresult DACOM_API GetPosition(Vector* outPosition) override;        // 5  LAB_00453280
    Genresult DACOM_API GetOrientation(Matrix* outOrient9) override;      // 6  LAB_004532b0

    // ID3DLightControl (0x005cd464..0x005cd478)
    Genresult DACOM_API SetOn(int on) override;                          // 3  LAB_00453310
    Genresult DACOM_API SetLight(void const* d3DLight8) override;        // 4  LAB_004533d0
    Genresult DACOM_API SetDirection(Vector* dir) override;              // 5  LAB_00453330
    Genresult DACOM_API GetOn(int* outOn) override;                      // 6  LAB_004533f0
    Genresult DACOM_API GetLight(void* outD3DLight8) override;           // 7  LAB_00453450
    Genresult DACOM_API GetDirection(Vector* outDir) override;           // 8  LAB_00453420

    // identity tail
    void Stop() override;                                                // 14 LAB_00453100
    InstanceIndex GetEngineInstance() override;                                  // 17 FUN_00450870

    GFLightWrapper* m_Wrapper; // +0x6c FUN_00556fd0's wrapper
    int m_RegistryIndex;        // +0x70 slot in DAT_0066d130 / DAT_0066d230, -1 when none
    Matrix m_Orient;            // +0x74 the last orientation Thorn set (script frame)
    Vector m_Direction;         // +0x98 the light direction in Orient's frame (props +0x0c)
};

struct CThornLightReference : CThornComponent
{
    // FUN_00453480 (thiscall, RET 0xc).
    CThornLightReference(Csys const& scriptFrame, GFScript* inOwner,
                         ThornEntitySnap const* desc);

    // ICompoundControl
    Genresult DACOM_API SetTransform(const Transform* transform12) override; // 11 LAB_00457c00
    Genresult DACOM_API GetTransform(Transform* outTransform12) override;    // 12 LAB_00457c20

    // IGeoTransformControl
    Genresult DACOM_API SetPosition(const Vector* position) override;           // 3  LAB_00457bc0
    Genresult DACOM_API SetOrientation(const Matrix* orient9) override;         // 4  LAB_00457be0
    Genresult DACOM_API GetPosition(Vector* outPosition) override;        // 5  LAB_00453560
    Genresult DACOM_API GetOrientation(Matrix* outOrient9) override;      // 6  LAB_00453580

    // ID3DLightControl
    Genresult DACOM_API SetOn(int on) override;                          // 3  LAB_004535a0
    Genresult DACOM_API SetLight(void const* d3DLight8) override;        // 4  LAB_004535e0
    Genresult DACOM_API SetDirection(Vector* dir) override;              // 5  LAB_004535c0
    Genresult DACOM_API GetOn(int* outOn) override;                      // 6  LAB_00453600
    Genresult DACOM_API GetLight(void* outD3DLight8) override;           // 7  LAB_00453640
    Genresult DACOM_API GetDirection(Vector* outDir) override;           // 8  LAB_00453620

    // identity tail
    void Stop() override;                                                // 14 LAB_00450cd0
    InstanceIndex GetEngineInstance() override;                                  // 17 LAB_00453550

    CThornComponent* m_Target; // +0x6c the created light of that name, or null
};

// The reference forwarders shared (ICF) by Thorn_LightReference, Thorn_MarkerReference and
// Thorn_SoundReference: a null target answers -1 without a message.
Genresult ThornReferenceSetPosition(CThornComponent* target, const Vector* position);       // 00457bc0
Genresult ThornReferenceSetOrientation(CThornComponent* target, const Matrix* orient9);     // 00457be0
Genresult ThornReferenceGetPosition(CThornComponent* target, Vector* outPosition);    // 00453560
Genresult ThornReferenceGetOrientation(CThornComponent* target, Matrix* outOrient9);  // 00453580
Genresult ThornReferenceSetTransform(CThornComponent* target, const Transform* xform12); // 00457c00
Genresult ThornReferenceGetTransform(CThornComponent* target, Transform* outXform12);    // 00457c20
InstanceIndex ThornReferenceGetEngineInstance(CThornComponent* target);                      // 00453550
