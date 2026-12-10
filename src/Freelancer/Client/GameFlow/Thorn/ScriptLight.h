// CThornLight and CThornLightReference: the objects LIGHT entities of a Thorn script are bound
// to.
//
// The script light registry, the engine light wrapper (GFLightWrapper) and the nearest-light
// selection the room draw uses are declared here too.
//
// Retail: freelancer.exe, Client\GF\ScriptLight.cpp.

#pragma once

// A CThornLight owns an engine light wrapper (GFLightWrapperCreate, below) and a slot of the
// script light registry, which the room draw enumerates. A CThornLightReference looks up a
// created light of the same name in the running scripts (CGFScriptManager::FindCreatedEntity)
// and forwards to it.

#include "EngBase/IEngineInstance.h"
#include "Common/Csys.h"
#include "ThornComponent.h"

struct GFLightWrapper;

// The script light registry: 64 engine-light wrappers and their enable bytes, filled by the
// CThornLight constructor, emptied by its Stop and enumerated by the room's per-frame light
// list (through GFLightRegistryCount / GFLightRegistryGet).

// The registry's capacity, 0x40.
int GFLightRegistryCount();

// The wrapper in slot index when its enable byte is exactly 1, else null.
GFLightWrapper* GFLightRegistryGet(int index);

// The first null slot takes the wrapper and the enable byte on != 0; returns that index, or -1
// when all 64 are taken.
int GFLightRegistryAdd(GFLightWrapper* wrapper, bool on);

// The enable byte of slot index, written by CThornLight::SetOn and read by CThornLight::GetOn.
// No range check, as in the original.
void GFLightRegistrySetEnabled(int index, bool on);
bool GFLightRegistryIsEnabled(int index);

// Clear the slot and its enable byte. The caller (CThornLight::Stop) then resets its index to
// -1 and destroys the wrapper (GFLightWrapperDestroy).
void GFLightRegistryRemove(int index);

struct CEngineLight;
struct D3DLight8;
class Csys;

// An engine light and its light group byte. Both the script lights (CThornLight) and the
// room's own lights (RoomControl) are these.
struct GFLightWrapper
{
    CEngineLight* Light;
    unsigned char Group;
};

// A zeroed wrapper, then the engine light (EngineLightCreate: frame12 = position + 3x3
// orientation, direction = the local direction the orientation turns), then the group byte.
// Returns the wrapper.
GFLightWrapper* GFLightWrapperCreate(Csys const* frame12, D3DLight8 const* source,
                                      Vector const* direction, unsigned char group);

// Nothing when *field is null; otherwise the light is destroyed when present, both wrapper
// fields cleared, the wrapper freed and *field nulled.
void GFLightWrapperDestroy(GFLightWrapper** field);

// How strongly a light reaches pos3, for the nearest-light pick.
// Directional: 3.0, taken. Range 0: 0, not taken. Point: 2 - dist^2/range^2. Spot: the same,
// unless pos3 lies outside the half cone (cos(Phi/2)), when the cosine of the angle replaces
// the 2. radius is never read.
bool GFLightScore(D3DLight8 const* light, Vector const* lightPos3, Vector const* dir3,
                  float const* pos3, float radius, float* outScore);

// Every wrapper of List that holds a light of this Group and scores,
// inserted into OutLights / OutScores from the highest score down; *InOutCount comes in as the
// number of entries to clear and leaves as the count, cut to MaxCount at the end.
void GFLightsSelectNearest(GFLightWrapper* const* list, int count, float const* pos3,
                           float radius, unsigned char group, int maxCount,
                           CEngineLight** outLights, float* outScores, int* inOutCount);

// The up to four best lights of group for the engine instance's position, applied through
// EngineLightApplyList with the camera and no position.
struct ICamera;
void GFLightsApplyNearest(GFLightWrapper* const* list, int count, InstanceIndex instance,
                          unsigned char group, ICamera* camera);

struct CThornLight : CThornComponent
{
    CThornLight(Csys const& scriptFrame, GFScript* inOwner, ThornEntitySnap const* desc);

    // ICompoundControl
    Genresult DACOM_API SetTransform(const Transform* transform12) override;
    Genresult DACOM_API GetTransform(Transform* outTransform12) override;

    // IGeoTransformControl
    Genresult DACOM_API SetPosition(const Vector* position) override;
    Genresult DACOM_API SetOrientation(const Matrix* orient9) override;
    Genresult DACOM_API GetPosition(Vector* outPosition) override;
    Genresult DACOM_API GetOrientation(Matrix* outOrient9) override;

    // ID3DLightControl
    Genresult DACOM_API SetOn(int on) override;
    Genresult DACOM_API SetLight(void const* d3DLight8) override;
    Genresult DACOM_API SetDirection(Vector* dir) override;
    Genresult DACOM_API GetOn(int* outOn) override;
    Genresult DACOM_API GetLight(void* outD3DLight8) override;
    Genresult DACOM_API GetDirection(Vector* outDir) override;

    // CThornComponent
    void Stop() override;
    InstanceIndex GetEngineInstance() override;

private:
    // The direction carried into the current orientation, pushed to the engine light.
    void PushLightOrientation();

    GFLightWrapper* m_Wrapper; // GFLightWrapperCreate's wrapper
    int m_RegistryIndex;        // slot in the script light registry, -1 when none
    Matrix m_Orient;            // the last orientation Thorn set (script frame)
    Vector m_Direction;         // the light direction in m_Orient's frame (ThornLightProps)
};

struct CThornLightReference : CThornReference
{
    CThornLightReference(Csys const& scriptFrame, GFScript* inOwner,
                         ThornEntitySnap const* desc);

    // The transform functions, Stop and GetEngineInstance: CThornReference's.

    // ID3DLightControl
    Genresult DACOM_API SetOn(int on) override;
    Genresult DACOM_API SetLight(void const* d3DLight8) override;
    Genresult DACOM_API SetDirection(Vector* dir) override;
    Genresult DACOM_API GetOn(int* outOn) override;
    Genresult DACOM_API GetLight(void* outD3DLight8) override;
    Genresult DACOM_API GetDirection(Vector* outDir) override;

    // m_Target: the created light of that name, or null.
};
