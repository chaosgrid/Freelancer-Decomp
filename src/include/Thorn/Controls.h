// The Thorn entity control interfaces: the small DACOM facets that thorn.dll queries off the
// object a script is attached to (transform, camera, script, compound, IK, light).
//
// thorn.dll queries them by IID (Iids::g_GeoTransformControl and friends, in IIDs.h) and calls
// methods on them. freelancer.exe implements them, as several facets of one attach object
// (Client/Gf/ScriptBase.cpp in the original; here CThornComponent and its per-entity-type
// subclasses).
//
// Retail: freelancer.exe, Client\Gf\ScriptBase.cpp.

#pragma once

#include "DACOM/DACOM.h"
#include "Math/Math3D.h"

// Thorn entity control interfaces.
//
// A Thorn scene drives the world through small DACOM facets queried off whatever object the
// script is attached to: one for the transform, one for the camera, one for lights, and so on.
// freelancer.exe's implementation is CThornComponent
// (src/Freelancer/Client/GameFlow/Thorn/ThornComponent.cpp) and its per-entity-type subclasses in
// Thorn*.cpp and Script{Light,Psys,Sound}.cpp. A second, much smaller implementation of
// IGeoTransformControl alone lives in ScriptCamera.cpp.
//
// The signatures follow thorn.dll's call sites, which are ported; where an implementation's
// shape disagreed, the caller wins. The placeholder methods (SlotN) have assumed argument
// widths; nothing calls them.
//
// The method count of each interface follows the original. Every Thorn object in
// freelancer.exe (CThornComponent and its thirteen derived classes) is nine facets in one
// fixed order: ICompoundControl, ISoundControl, IIKControl, IGeoTransformControl,
// ICameraControl, ID3DLightControl, IPSysControl, IFogControl, IReverbControl.
// ILightControl, IScriptControl, ISubtitleControl and IUserEventControl are not among them --
// a Thorn object answers E_NOINTERFACE (-3) for them.

// "1.11_IGeoTransformControl" -- position and orientation of the attached entity.
// The only control every entity type answers to.
struct IGeoTransformControl : IDAComponent
{
    virtual Genresult DACOM_API SetPosition(const Vector* position) = 0;
    virtual Genresult DACOM_API SetOrientation(const Matrix* orient9) = 0;
    virtual Genresult DACOM_API GetPosition(Vector* outPosition) = 0;
    virtual Genresult DACOM_API GetOrientation(Matrix* outOrient9) = 0;
    // The interface stops here: the two implementations in freelancer.exe's script camera
    // have no further methods.
};

// "1.11_ICameraControl" -- camera and monitor entities, implemented by CThornCamera.
// CameraSlot4, SetAspect, CameraSlot9 and GetAspect share one body that takes one dword
// argument and answers "not implemented". Thorn does call SetAspect and GetAspect and gets
// that result back.
struct ICameraControl : IDAComponent
{
    // CameraSlot4 and CameraSlot9 carry the facet prefix (see ICompoundControl).
    // The float pointers carry the raw float word until the callee reads it; the original
    // forwards dwords without evaluating floating arguments.
    virtual Genresult DACOM_API SetFov(const float* fov) = 0;
    virtual Genresult DACOM_API CameraSlot4(void* arg) = 0;
    virtual Genresult DACOM_API SetAspect(const float* aspect) = 0;
    virtual Genresult DACOM_API SetNear(const float* nearObject) = 0;
    virtual Genresult DACOM_API SetFar(const float* farObject) = 0;
    virtual Genresult DACOM_API GetFov(float* outFov) = 0;
    virtual Genresult DACOM_API CameraSlot9(void* arg) = 0;
    virtual Genresult DACOM_API GetAspect(float* outAspect) = 0;
    virtual Genresult DACOM_API GetNear(float* outNear) = 0;
    virtual Genresult DACOM_API GetFar(float* outFar) = 0;
};

// "1.11_IScriptControl" -- a sub-scene entity's control: thorn.dll's own script engine
// answers it (a facet of CScriptEngine), and the parent scene drives the sub-scene through it
// (ThornScene.cpp). Each method forwards to the IScriptEngine method of the same purpose.
struct IScriptControl : IDAComponent
{
    virtual Genresult DACOM_API Start(int arg) = 0;
    virtual Genresult DACOM_API Tick(int dtMs) = 0;
    virtual Genresult DACOM_API Stop() = 0;
    virtual int DACOM_API GetDuration() = 0;
};

// "1.11_ICompoundControl" -- compound and deformable entities: motions, hardpoints, floor
// height. The Thorn object's own virtuals (ThornComponent.h) follow it, not further methods
// of this interface. CThornCompound and CThornDeformable implement it.
struct ICompoundControl : IDAComponent
{
    // NAMES. A Thorn object inherits all nine facets, so two facets' methods with one name and
    // one signature would be a single override in C++ -- CThornCompound's motion stop would
    // answer ISoundControl's and IIKControl's stop too. Every method a sibling facet also
    // declares therefore has a name of its own: from the original bodies where they say what
    // the method does, the facet's prefix plus the method's position where they do not.
    //
    // START_MOTION and its stop, with the motion descriptor (Thorn.h ThornMotionEventDesc).
    virtual Genresult DACOM_API StartMotion(void* desc) = 0;
    virtual Genresult DACOM_API StopMotion(void* desc) = 0;
    // ThornScene sends a float -- the floor height (CThornDeformable stores it and hands the
    // character the height above the script frame).
    virtual Genresult DACOM_API SetFloorHeight(float height) = 0;
    // Elapsed milliseconds (CThornDeformable turns them into the character's update).
    virtual Genresult DACOM_API AdvanceTime(int deltaMs) = 0;
    // CONNECT_HARDPOINTS and its disconnect, with the event descriptor (the two entity
    // indices and the two hardpoint names).
    virtual Genresult DACOM_API ConnectHardpoints(void* desc) = 0;
    virtual Genresult DACOM_API DisconnectHardpoints(void* desc) = 0;
    // ThornScene sends (int targetType, const char* name, Transform* outXform). The out is
    // a Common Transform: the 3x3 orientation, then the position.
    virtual Genresult DACOM_API GetHardpointXform(int targetType, char const* name,
                                                  Transform* outXform) = 0;
    // thorn.dll passes the address its floor height is written to.
    virtual Genresult DACOM_API GetFloorHeight(float* outHeight) = 0;
    // The whole frame as a Common Transform (orientation, then position).
    virtual Genresult DACOM_API SetTransform(const Transform* transform12) = 0;
    virtual Genresult DACOM_API GetTransform(Transform* outTransform12) = 0;
};

// "1.11_IIKControl" -- inverse kinematics on deformable entities, implemented by
// CThornDeformable.
struct IIKControl : IDAComponent
{
    // ThornScene sends (void* desc, Vector* position, Matrix* orientation) to StartIk and
    // UpdateIk. CThornDeformable: StartIk starts an aim on a free slot, StopIk stops the slot
    // whose event id matches, UpdateIk moves a running aim's target.
    virtual Genresult DACOM_API StartIk(void* desc, Vector* position, Matrix* orientation) = 0;
    virtual Genresult DACOM_API StopIk(void* desc) = 0;
    virtual Genresult DACOM_API UpdateIk(void* desc, Vector* position, Matrix* orientation) = 0;
};

// "1.11_ILightControl" -- light and scene entities. ThornScene sends the cone cutoff to
// SetCutoff and the on/off flag to SetOn.
//
// No implementation in the original. ILightControl, ISubtitleControl and IUserEventControl
// have no provider in any shipped binary: the IID strings exist only in thorn.dll,
// freelancer.exe's Thorn objects answer E_NOINTERFACE for them, and thorn's own script engine
// answers only IScriptEngine / IGeoTransformControl / IScriptControl. In the original these
// queries always fail and the controls stay null. thorn.dll calls ILightControl's methods up
// to GetInfinite and the other two interfaces' first two methods only, so the methods after
// those have neither a body nor a call site: their widths are not known and they keep
// placeholders.
struct ILightControl : IDAComponent
{
    virtual Genresult DACOM_API SetColor(int* rgb) = 0;
    virtual Genresult DACOM_API SetDirection(Vector* dir) = 0;
    virtual Genresult DACOM_API SetRange(float range) = 0;
    virtual Genresult DACOM_API SetCutoff(float radians) = 0;
    virtual Genresult DACOM_API SetOn(int on) = 0;
    // ThornScene sends `(Type == 3) ? 1 : 0` (D3DLIGHT_DIRECTIONAL == 3).
    virtual Genresult DACOM_API SetInfinite(int isInfinite) = 0;
    virtual Genresult DACOM_API GetColor(int* outRGB) = 0;
    virtual Genresult DACOM_API GetDirection(Vector* outDir) = 0;
    virtual Genresult DACOM_API GetRange(float* outRange) = 0;
    virtual Genresult DACOM_API GetCutoff(float* outRadians) = 0;
    // The light get writes them to the light props' On and Infinite, the words the set sends
    // to SetOn / SetInfinite.
    virtual Genresult DACOM_API GetOn(int* outOn) = 0;
    virtual Genresult DACOM_API GetInfinite(int* outIsInfinite) = 0;
    // Never called, never implemented (see above); widths not known.
    virtual Genresult DACOM_API Slot15() = 0;
    virtual Genresult DACOM_API Slot16(void* arg) = 0;
    virtual Genresult DACOM_API Slot17(void* arg) = 0;
    virtual Genresult DACOM_API Slot18(void* arg) = 0;
    virtual Genresult DACOM_API Slot19(void* arg) = 0;
};

// "1.11_ID3DLightControl" -- the Direct3D-facing half of a light entity.
//
// ThornScene sends (on-flag, &type, direction) to SetOn, SetLight and SetDirection.
//
// What each method does, from the one implementation, CThornLight: SetOn writes the registry
// enable byte, SetLight hands its argument to the engine light's D3DLIGHT8 setter,
// SetDirection stores a direction, GetOn reads the enable byte into an int, GetLight copies
// the D3DLIGHT8 out of the engine light, GetDirection reads the direction back. ThornScene
// passes the light props' On, embedded D3DLIGHT8 and Direction to exactly these. The
// D3DLIGHT8 travels as void*: freelancer keeps its own FD3dLight8 layout (EngineLight.h) and
// Thorn only forwards the blob.
struct ID3DLightControl : IDAComponent
{
    virtual Genresult DACOM_API SetOn(int on) = 0;
    virtual Genresult DACOM_API SetLight(void const* d3DLight8) = 0;
    virtual Genresult DACOM_API SetDirection(Vector* dir) = 0;
    virtual Genresult DACOM_API GetOn(int* outOn) = 0;
    virtual Genresult DACOM_API GetLight(void* outD3DLight8) = 0;
    virtual Genresult DACOM_API GetDirection(Vector* outDir) = 0;
};

// "1.11_IFogControl" -- scene entities. Shares the attach object's D3D-light facet: a scene
// entity puts its fog facet there instead of the D3D light facet.
// CThornScene (ThornScene.cpp) is the one implementation; the argument widths follow
// CThornComponent's defaults. The colour is three ints whose low bytes are kept, and
// SetPacked / GetPacked exchange the block {on, table, int colour[3], mode, start, end,
// density} (ThornFog8, Thorn.h) through the facet's own setters and getters. thorn.dll passes
// the colour ints straight from that block.
struct ThornFog8; // Thorn.h
struct IFogControl : IDAComponent
{
    virtual Genresult DACOM_API SetOn(unsigned char on) = 0;
    virtual Genresult DACOM_API GetOn(unsigned char* outOn) = 0;
    virtual Genresult DACOM_API SetColor(int const* rgb3) = 0;
    virtual Genresult DACOM_API GetColor(int* outRGB3) = 0;
    virtual Genresult DACOM_API SetRange(float start, float end, float density) = 0;
    virtual Genresult DACOM_API GetRange(float* outStart, float* outEnd,
                                         float* outDensity) = 0;
    virtual Genresult DACOM_API SetTableMode(unsigned char table, unsigned int mode) = 0;
    virtual Genresult DACOM_API GetTableMode(unsigned char* outTable,
                                             unsigned int* outMode) = 0;
    virtual Genresult DACOM_API SetPacked(ThornFog8 const* packed) = 0;
    virtual Genresult DACOM_API GetPacked(ThornFog8* out) = 0;
    // The original has no such method: it takes the range as raw float words and comes after
    // the original's methods, which keep their order.
    virtual Genresult DACOM_API SetRangeValue(const float* start, const float* end,
                                              const float* density) = 0;
};

// "1.11_IReverbControl" -- scene entities.
struct IReverbControl : IDAComponent
{
    // ThornScene sends four dwords to each.
    virtual Genresult DACOM_API SetReverb(unsigned int environment, float volume, float decay,
                                          float damping) = 0;
    virtual Genresult DACOM_API GetReverb(unsigned int* outEnvironment, float* outVolume,
                                          float* outDecay, float* outDamping) = 0;
};

// "1.11_IPSysControl" -- particle-system entities. StopEffect ends the effect: CThornPsys
// destroys it, and ThornScene sends it when a START_PSYS event ends. It cannot be called
// Stop: the Thorn objects carry a Stop() of their own that it would collide with.
struct IPSysControl : IDAComponent
{
    virtual Genresult DACOM_API Start() = 0;
    virtual Genresult DACOM_API StopEffect() = 0;
    virtual Genresult DACOM_API Tick(int deltaMs) = 0;
    virtual Genresult DACOM_API SetSparam(float value) = 0;
    virtual Genresult DACOM_API GetSparam(float* outValue) = 0;
};

// "1.11_ISoundControl" -- sound entities.
struct ISoundControl : IDAComponent
{
    virtual Genresult DACOM_API StartSound(void* desc, int timeMs) = 0;
    // From CThornSound: StopSound stops the playing handle, and ThornScene sends it when a
    // START_SOUND event ends; SetAttenuation / GetAttenuation keep m_Attenuation, which the
    // sound refresh adds to the fade before the handle's SetAttenuation; SetPan / GetPan keep
    // m_Pan, which goes, times 100, to the handle's SetPan.
    virtual Genresult DACOM_API StopSound(void* desc) = 0;
    virtual Genresult DACOM_API SetAttenuation(float attenuation) = 0;
    virtual Genresult DACOM_API SetPan(float pan) = 0;
    virtual Genresult DACOM_API GetAttenuation(float* outAttenuation) = 0;
    virtual Genresult DACOM_API GetPan(float* outPan) = 0;
    // ThornScene sends (float* props8, int mask).
    virtual Genresult DACOM_API SetAudioProps(float const* props8, int mask) = 0;
    // The capture half of the same pair.
    virtual Genresult DACOM_API GetAudioProps(float* props8, int mask) = 0;
};

// "1.11_ISubtitleControl". Thorn binds it separately from IUserEventControl: subtitle calls
// pass a string ID, user-event calls a descriptor. No implementation in the original (see
// ILightControl); Slot5..Slot15 are never called and keep placeholders.
struct ISubtitleControl : IDAComponent
{
    virtual Genresult DACOM_API ShowSubtitle(int stringID) = 0;
    virtual Genresult DACOM_API HideSubtitle(int stringID) = 0;
    virtual Genresult DACOM_API Slot5() = 0;
    virtual Genresult DACOM_API Slot6() = 0;
    virtual Genresult DACOM_API Slot7(void* arg) = 0;
    virtual Genresult DACOM_API Slot8(void* arg) = 0;
    virtual Genresult DACOM_API Slot9(void* arg) = 0;
    virtual Genresult DACOM_API Slot10(void* arg) = 0;
    virtual Genresult DACOM_API Slot11(void* arg) = 0;
    virtual Genresult DACOM_API Slot12(void* arg) = 0;
    virtual Genresult DACOM_API Slot13(void* arg) = 0;
    virtual Genresult DACOM_API Slot14(void* arg) = 0;
    virtual Genresult DACOM_API Slot15(void* arg) = 0;
};

// "1.11_IUserEventControl", queried into every entity's m_UserEventControl. No
// implementation in the original (see ILightControl); Slot5..Slot15 are never called and keep
// placeholders.
struct IUserEventControl : IDAComponent
{
    virtual Genresult DACOM_API StartUserEvent(void* desc) = 0;
    // ThornScene passes a descriptor.
    virtual Genresult DACOM_API StopUserEvent(void* desc) = 0;
    virtual Genresult DACOM_API Slot5() = 0;
    virtual Genresult DACOM_API Slot6() = 0;
    virtual Genresult DACOM_API Slot7(void* arg) = 0;
    virtual Genresult DACOM_API Slot8(void* arg) = 0;
    virtual Genresult DACOM_API Slot9(void* arg) = 0;
    virtual Genresult DACOM_API Slot10(void* arg) = 0;
    virtual Genresult DACOM_API Slot11(void* arg) = 0;
    virtual Genresult DACOM_API Slot12(void* arg) = 0;
    virtual Genresult DACOM_API Slot13(void* arg) = 0;
    virtual Genresult DACOM_API Slot14(void* arg) = 0;
    virtual Genresult DACOM_API Slot15(void* arg) = 0;
};
