// The Thorn entity control interfaces: the small DACOM facets that thorn.dll queries off the
// object a script is attached to (transform, camera, script, compound, IK, light).
//
// thorn.dll queries them by IID (Iids::g_GeoTransformControl and friends, in dacom_iids.h) and calls
// slots on them. freelancer.exe implements them, as several facets of one attach object
// (Client/Gf/ScriptBase.cpp in retail; here Thorn_Component and its per-entity-type subclasses).
//
// Retail: freelancer.exe, Client\Gf\ScriptBase.cpp.

#pragma once

#include "DACOM/DACOM.h"
#include "Math/Math3D.h"

// Thorn entity control interfaces.
//
// A Thorn scene drives the world through small DACOM facets QI'd off whatever object the
// script is attached to: one for the transform, one for the camera, one for lights, and so on.
// thorn.dll QIs them by IID (Iids::g_GeoTransformControl and friends, all in dacom_iids.h) and
// then calls slots on them. freelancer.exe implements them, as several facets of one attach
// object -- Client/Gf/ScriptBase.cpp in retail; here Thorn_Component
// (src/freelancer/Client/gf_thorn_component.cpp) and its per-entity-type subclasses in
// gf_thorn_*.cpp. A second, much smaller implementation of IGeoTransformControl alone lives in
// space_camera_script.cpp.
//
// WHERE THE SIGNATURES COME FROM. thorn.dll's side of this contract is ported, so a Thorn call
// site is a trace of what retail pushes; where the freelancer side's slot shape disagreed, the
// caller wins. Slots marked TODO have assumed widths, not recovered ones, and must not be
// called until someone reads the retail body.
//
// SLOT COUNTS follow retail's tables. Every Thorn object in freelancer.exe (RTTI Thorn_Component and its thirteen
// derived classes, Client\Gf\ScriptBase.cpp) is these nine facets in one fixed order, and the
// shared QueryInterface LAB_004500d0 answers them from the table at 0x005cca20:
//   +0x00 ICompoundControl      +0x04 ISoundControl        +0x08 IIKControl
//   +0x0c IGeoTransformControl  +0x10 ICameraControl       +0x14 ID3DLightControl
//   +0x18 IPSysControl          +0x1c IFogControl          +0x20 IReverbControl
// Thorn_Component's tables (0x005cc590 .. 0x005cc6d4, each followed by the next table's RTTI
// locator) fix the length of every facet and, through each default body's RET n, the width of
// every slot. ILightControl, IScriptControl, ISubtitleControl and IUserEventControl
// are not in that table -- a Thorn object answers E_NOINTERFACE (-3) for them.

// "1.11_IGeoTransformControl" -- position and orientation of the attached entity.
// Retail: the only control every entity type answers to.
struct IGeoTransformControl : IDAComponent
{
    virtual Genresult DACOM_API SetPosition(const Vector* position) = 0;     // 3
    virtual Genresult DACOM_API SetOrientation(const Matrix* orient9) = 0;   // 4
    virtual Genresult DACOM_API GetPosition(Vector* outPosition) = 0;  // 5
    virtual Genresult DACOM_API GetOrientation(Matrix* outOrient9) = 0; // 6
    // The interface stops here: the two retail sinks in freelancer.exe's script camera
    // (.rdata tables behind 0x0051e830) are seven entries long.
};

// "1.11_ICameraControl" -- camera and monitor entities.
// Retail sink: the Thorn_Camera camera facet, .rdata 0x005ccb18, thirteen entries (the dword
// at 0x005ccb4c is the next table's RTTI locator). Slots 4, 5, 9 and 10 are all LAB_00454190
// (MOV EAX,0xfffffff9; RET 8): one dword argument, "not implemented". Thorn does call 5 and
// 10 (the aspect pair) and gets that result back.
struct ICameraControl : IDAComponent
{
    // Slots 4 and 9 carry the facet prefix (see ICompoundControl).
    // Modern typed pointer transport preserves the raw F32 word until the callee
    // consumes it. Retail forwards DWORDs without evaluating floating arguments.
    // Slot count/order is unchanged; every port caller and implementation agrees.
    virtual Genresult DACOM_API SetFov(const float* fov) = 0;          // 3  LAB_00450b40
    virtual Genresult DACOM_API CameraSlot4(void* arg) = 0;     // 4  LAB_00454190
    virtual Genresult DACOM_API SetAspect(const float* aspect) = 0;    // 5  LAB_00454190
    virtual Genresult DACOM_API SetNear(const float* nearObject) = 0;        // 6  LAB_00450b80
    virtual Genresult DACOM_API SetFar(const float* farObject) = 0;          // 7  LAB_00450bc0
    virtual Genresult DACOM_API GetFov(float* outFov) = 0;      // 8  LAB_00450c00
    virtual Genresult DACOM_API CameraSlot9(void* arg) = 0;     // 9  LAB_00454190
    virtual Genresult DACOM_API GetAspect(float* outAspect) = 0; // 10 LAB_00454190
    virtual Genresult DACOM_API GetNear(float* outNear) = 0;    // 11 LAB_00450c20
    virtual Genresult DACOM_API GetFar(float* outFar) = 0;      // 12 LAB_00450c40
};

// "1.11_IScriptControl" -- a sub-scene entity's control: thorn.dll's own script engine
// answers it (FScriptEngine facet +8, offset 8 in the {IID, offset} table .rdata:06f5b010),
// and the parent scene drives the sub-scene through it (ThornScene.cpp). Seven slots: the
// engine's abstract-base table .rdata:06f5ae04 and its final table .rdata:06f5ad18 both end
// after slot 6 (the next dword is the following table). Slots 3..6 are adjustor thunks
// (`this -= 8; JMP [vtbl+n]`) into IScriptEngine slots 22 / 26 / 23 / 17, which name them.
struct IScriptControl : IDAComponent
{
    virtual Genresult DACOM_API Start(int arg) = 0;      // 3  LAB_06f3c080 -> engine slot 22
    virtual Genresult DACOM_API Tick(int dtMs) = 0;      // 4  LAB_06f3c0a0 -> engine slot 26
    virtual Genresult DACOM_API Stop() = 0;              // 5  LAB_06f3c0c0 -> engine slot 23
    virtual int DACOM_API GetDuration() = 0;             // 6  LAB_06f3c0e0 -> engine slot 17
};

// "1.11_ICompoundControl" -- compound and deformable entities: motions, hardpoints, floor
// height. Ten slots (Thorn_Component 0x005cc6e0..0x005cc704); the identity table continues
// with the Thorn object's own thiscall virtuals (gf_thorn_component.h), not with this interface.
// Thorn_Compound 0x005ccf78.., Thorn_Deformable 0x005cd1f8.. implement it.
struct ICompoundControl : IDAComponent
{
    // NAMES. A Thorn object inherits all nine facets, so two facets' slots with one name and one
    // signature would be a single override in C++ -- Thorn_Compound's motion stop would answer
    // ISoundControl slot 4 and IIKControl slot 4 too. Every slot a sibling facet also declares
    // therefore has a name of its own: recovered from the retail bodies where they say what the
    // slot does, the facet's prefix plus the slot number where they do not.
    //
    // 3 / 4: START_MOTION / its stop, with the motion descriptor (thorn_iface.h
    // ThornMotionEventDesc). Compound FUN_004513b0 / FUN_00451450, Deformable LAB_00452240 /
    // LAB_004523a0.
    virtual Genresult DACOM_API StartMotion(void* desc) = 0;  // 3
    virtual Genresult DACOM_API StopMotion(void* desc) = 0;   // 4
    // 5: ThornScene sends a float -- the floor height (Deformable LAB_00452d00 stores it at
    // +0x74 and hands the character the height above the script frame).
    virtual Genresult DACOM_API SetFloorHeight(float height) = 0;
    // 6: elapsed milliseconds (Deformable LAB_00452210 turns them into the character's update).
    virtual Genresult DACOM_API AdvanceTime(int deltaMs) = 0;
    // 7 / 8: CONNECT_HARDPOINTS / its disconnect, with the event descriptor (+0x1c / +0x20 the
    // two entity indices, +0x2c / +0x30 the two hardpoint names).
    virtual Genresult DACOM_API ConnectHardpoints(void* desc) = 0;
    virtual Genresult DACOM_API DisconnectHardpoints(void* desc) = 0;
    // 9: ThornScene sends (int TargetType, const char* Name, Transform* OutXform). The out is
    // a Common Transform: the 3x3 orientation, then the position at +0x24.
    virtual Genresult DACOM_API GetHardpointXform(int targetType, char const* name,
                                                  Transform* outXform) = 0;
    // 10: GET, not set. Retail's thorn at 0x06f497fa does `LEA EAX,[ESI+0x70]; PUSH EAX;
    // PUSH ECX; CALL [EDX+0x28]` -- slot 10, and the argument is an address.
    virtual Genresult DACOM_API GetFloorHeight(float* outHeight) = 0;
    // 11 / 12: the whole frame as a Common Transform (orientation, then position at +0x24):
    // Compound LAB_00451660 / LAB_00451a00, Deformable LAB_00452b50 / LAB_00452c70. Both RET 8.
    virtual Genresult DACOM_API SetTransform(const Transform* transform12) = 0;
    virtual Genresult DACOM_API GetTransform(Transform* outTransform12) = 0;
};

// "1.11_IIKControl" -- inverse kinematics on deformable entities. Three slots
// (Thorn_Component 0x005cc690..0x005cc698; Thorn_Deformable 0x005cd1a8.. LAB_00452460 /
// FUN_00452a30 / LAB_00452680).
struct IIKControl : IDAComponent
{
    // 3 and 5: ThornScene sends (void* Desc, Vector* Position, Matrix* Orientation) to both.
    // Deformable: 3 starts an aim on a free slot, 4 stops the slot whose event id matches, 5
    // moves a running aim's target.
    virtual Genresult DACOM_API StartIk(void* desc, Vector* position, Matrix* orientation) = 0;
    virtual Genresult DACOM_API StopIk(void* desc) = 0;
    virtual Genresult DACOM_API UpdateIk(void* desc, Vector* position, Matrix* orientation) = 0;
};

// "1.11_ILightControl" -- light and scene entities. ThornScene sends the cone cutoff to slot 6
// and the on/off flag to slot 7.
//
// NO RETAIL IMPLEMENTATION. ILightControl, ISubtitleControl and IUserEventControl have no
// provider in any shipped binary: the IID strings exist only in thorn.dll, freelancer.exe's
// Thorn objects answer E_NOINTERFACE for them, and thorn's own script engine answers only
// IScriptEngine / IGeoTransformControl / IScriptControl ({IID, offset} table 06f5b010). In
// retail these QIs always fail and the controls stay null. thorn.dll calls ILightControl
// slots 3..14 and the other two interfaces' slots 3 and 4 only, so the slots after those have
// neither a body nor a call site: their widths cannot be recovered and they keep placeholders.
struct ILightControl : IDAComponent
{
    virtual Genresult DACOM_API SetColor(int* rgb) = 0;        // 3
    virtual Genresult DACOM_API SetDirection(Vector* dir) = 0; // 4
    virtual Genresult DACOM_API SetRange(float range) = 0;     // 5
    virtual Genresult DACOM_API SetCutoff(float radians) = 0;  // 6
    virtual Genresult DACOM_API SetOn(int on) = 0;             // 7
    // 8: ThornScene sends `(Type == 3) ? 1 : 0` (D3DLIGHT_DIRECTIONAL == 3).
    virtual Genresult DACOM_API SetInfinite(int isInfinite) = 0;
    virtual Genresult DACOM_API GetColor(int* outRGB) = 0;        // 9
    virtual Genresult DACOM_API GetDirection(Vector* outDir) = 0; // 10
    virtual Genresult DACOM_API GetRange(float* outRange) = 0;    // 11
    virtual Genresult DACOM_API GetCutoff(float* outRadians) = 0; // 12
    // 13 / 14: the light GET (06f457bf..06f457e2) writes them to light props +0x20 (On) and
    // +0x24 (Infinite), the words the SET sends to slots 7 / 8.
    virtual Genresult DACOM_API GetOn(int* outOn) = 0;
    virtual Genresult DACOM_API GetInfinite(int* outIsInfinite) = 0;
    // 15..19: never called, never implemented (see above); widths unrecoverable.
    virtual Genresult DACOM_API Slot15() = 0;
    virtual Genresult DACOM_API Slot16(void* arg) = 0;
    virtual Genresult DACOM_API Slot17(void* arg) = 0;
    virtual Genresult DACOM_API Slot18(void* arg) = 0;
    virtual Genresult DACOM_API Slot19(void* arg) = 0;
};

// "1.11_ID3DLightControl" -- the Direct3D-facing half of a light entity.
//
// ThornScene sends (on-flag, &type, direction) to slots 3, 4 and 5.
//
// Slot semantics read off the one implementation, Thorn_Light (freelancer.exe table 0x005cd458):
// 3 LAB_00453310 writes the registry enable byte, 4 LAB_004533d0 hands its
// argument to the engine light's D3DLIGHT8 setter FUN_00411120, 5 LAB_00453330 stores a
// direction, 6 LAB_004533f0 reads the enable byte into an int, 7 LAB_00453450 copies 0x68 bytes
// (a D3DLIGHT8) out of the engine light, 8 LAB_00453420 reads the direction back. ThornScene
// passes the light props' +0x20 (On), +0x28 (the embedded D3DLIGHT8) and +0x0c (Direction) to
// exactly these. The D3DLIGHT8 travels as void*: freelancer keeps its own FD3dLight8 layout
// (engine_light.h) and Thorn only forwards the blob.
struct ID3DLightControl : IDAComponent
{
    virtual Genresult DACOM_API SetOn(int on) = 0;                   // 3
    virtual Genresult DACOM_API SetLight(void const* d3DLight8) = 0; // 4
    virtual Genresult DACOM_API SetDirection(Vector* dir) = 0;       // 5
    virtual Genresult DACOM_API GetOn(int* outOn) = 0;               // 6
    virtual Genresult DACOM_API GetLight(void* outD3DLight8) = 0;    // 7
    virtual Genresult DACOM_API GetDirection(Vector* outDir) = 0;    // 8
    // Six slots (Thorn_Component 0x005cc610..0x005cc624, all LAB_00454190: one argument).
};

// "1.11_IFogControl" -- scene entities. Shares the attach object's D3D-light facet field:
// a scene entity puts the fog table there instead of the D3D light table.
// Ten slots; the widths are Thorn_Component's defaults (0x005cc5b4..0x005cc5d8): 3..6 and
// 11..12 LAB_00454190 (one argument), 7..8 LAB_0044fcd0 (three), 9..10 LAB_0044fce0 (two).
// Thorn_Scene's table 0x005cdec0 is the one implementation (FThorn_Scene, gf_thorn_scene.cpp).
// Names and argument types read off that table (LAB_00454450..FUN_00454690): the colour is
// three ints whose low bytes are kept (LAB_00454500), and slots 11 / 12 exchange the 0x20-byte
// block {+0 on, +1 table, +4 int colour[3], +0x10 mode, +0x14 start, +0x18 end, +0x1c density}
// (ThornFog8, thorn_iface.h) through the facet's own slots 3/5/7/9 and 4/6/8/10. thorn.dll FUN_06f43140 passes the colour
// ints straight from that block (0x06f431bb ADD ESI,0x13c; PUSH ESI).
struct ThornFog8; // thorn_iface.h
struct IFogControl : IDAComponent
{
    virtual Genresult DACOM_API SetOn(unsigned char on) = 0;                          // 3
    virtual Genresult DACOM_API GetOn(unsigned char* outOn) = 0;                      // 4
    virtual Genresult DACOM_API SetColor(int const* rgb3) = 0;                        // 5
    virtual Genresult DACOM_API GetColor(int* outRGB3) = 0;                           // 6
    virtual Genresult DACOM_API SetRange(float start, float end, float density) = 0;  // 7
    virtual Genresult DACOM_API GetRange(float* outStart, float* outEnd,
                                         float* outDensity) = 0;                      // 8
    virtual Genresult DACOM_API SetTableMode(unsigned char table, unsigned int mode) = 0; // 9
    virtual Genresult DACOM_API GetTableMode(unsigned char* outTable,
                                             unsigned int* outMode) = 0;              // 10
    virtual Genresult DACOM_API SetPacked(ThornFog8 const* packed) = 0;              // 11
    virtual Genresult DACOM_API GetPacked(ThornFog8* out) = 0;                       // 12
    // Modern raw-DWORD transport; original thirteen slots retain their indices.
    virtual Genresult DACOM_API SetRangeValue(const float* start, const float* end,
                                              const float* density) = 0;             // 13 +0x34
};

// "1.11_IReverbControl" -- scene entities.
struct IReverbControl : IDAComponent
{
    // 3 and 4: ThornScene sends four dwords to each.
    virtual Genresult DACOM_API SetReverb(unsigned int environment, float volume, float decay,
                                          float damping) = 0;
    virtual Genresult DACOM_API GetReverb(float* outEnvironment, float* outVolume,
                                          float* outDecay, float* outDamping) = 0;
    // Two slots (Thorn_Component 0x005cc59c / 0x005cc5a0, LAB_0044fcf0: four arguments).
};

// "1.11_IPSysControl" -- particle-system entities. Five slots (Thorn_Component
// 0x005cc5ec..0x005cc5fc: 3 and 4 LAB_0044fcc0 with no argument, 5..7 LAB_00454190 with one).
// Slot 4 ends the effect: Thorn_Psys LAB_00453fd0 destroys it (FUN_005574a0), and ThornScene
// sends it when a START_PSYS event ends. It cannot be called Stop: the Thorn objects carry a
// thiscall Stop() of their own (identity slot 14) that it would collide with.
struct IPSysControl : IDAComponent
{
    virtual Genresult DACOM_API Start() = 0;                   // 3
    virtual Genresult DACOM_API StopEffect() = 0;              // 4
    virtual Genresult DACOM_API Tick(int deltaMs) = 0;         // 5
    virtual Genresult DACOM_API SetSparam(float value) = 0;    // 6
    virtual Genresult DACOM_API GetSparam(float* outValue) = 0; // 7
};

// "1.11_ISoundControl" -- sound entities. Eight slots (Thorn_Component 0x005cc6ac..0x005cc6c8:
// 3, 9 and 10 LAB_0044fce0 with two arguments, 4..8 LAB_00454190 with one).
struct ISoundControl : IDAComponent
{
    virtual Genresult DACOM_API StartSound(void* desc, int timeMs) = 0; // 3
    // 4..8 read off Thorn_Sound's table 0x005ce234: slot 4 (LAB_004575e0) stops the playing
    // handle and ThornScene sends it when a START_SOUND event ends; 5 / 7 (LAB_004576c0 /
    // LAB_00457700) keep the attenuation at +0x88 that identity slot 21 adds to the fade before
    // the handle's SetAttenuation (ISoundSource slot 32); 6 / 8 (LAB_00457720 / LAB_00457740)
    // keep the pan at +0x8c that goes, times 100, to the handle's SetPan (slot 33).
    virtual Genresult DACOM_API StopSound(void* desc) = 0;               // 4
    virtual Genresult DACOM_API SetAttenuation(float attenuation) = 0;   // 5
    virtual Genresult DACOM_API SetPan(float pan) = 0;                   // 6
    virtual Genresult DACOM_API GetAttenuation(float* outAttenuation) = 0; // 7
    virtual Genresult DACOM_API GetPan(float* outPan) = 0;               // 8
    // 9: ThornScene sends (float* Props8, int Mask).
    virtual Genresult DACOM_API SetAudioProps(float const* props8, int mask) = 0;
    // 10: the capture half of the same pair.
    virtual Genresult DACOM_API GetAudioProps(float* props8, int mask) = 0;
};

// "1.11_ISubtitleControl". Thorn binds it separately from UserEventControl: subtitle calls
// pass a string ID, user-event calls a descriptor. No retail implementation (see
// ILightControl); slots 5..15 are never called and keep placeholders.
struct ISubtitleControl : IDAComponent
{
    virtual Genresult DACOM_API ShowSubtitle(int stringID) = 0;   // 3
    virtual Genresult DACOM_API HideSubtitle(int stringID) = 0;   // 4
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

// "1.11_IUserEventControl", QI'd into every entity's UserEventControl field. No retail
// implementation (see ILightControl); slots 5..15 are never called and keep placeholders.
struct IUserEventControl : IDAComponent
{
    virtual Genresult DACOM_API StartUserEvent(void* desc) = 0; // 3
    // 4: ThornScene passes a descriptor.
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
