// Thorn_Component: the base class of every object a Thorn script entity is bound to. RTTI
// .?AVThorn_Component@@. Thirteen classes derive from it (Thorn*.h, Script{Light,Psys,Sound}.h),
// the four references through CThornReference.
//
// Retail: freelancer.exe, Client\Gf\ScriptBase.cpp.

#pragma once

// LAYOUT. Nine facets, one vptr each, in the order of the QueryInterface table at 0x005cca20
// (Controls.h lists it). The identity vtable (facet +0x00, ICompoundControl) carries the
// object's own thiscall virtuals after ICompoundControl's thirteen slots: 13 the scalar deleting
// destructor, 14..22 below. Every facet's IDAComponent slots are the shared LAB_004500d0 /
// LAB_00450180 / LAB_00450190; the eight other facets reach them through the compiler's
// this-adjustor thunks, which C++ multiple inheritance produces.
//
// CONSTRUCTION. The Gf script spawn FUN_0044ed90 and its factories FUN_0044d630..FUN_0044e3c0
// (ScriptSpawn.cpp) new the concrete class per entity type.

#include "EngBase/IEngineInstance.h" // InstanceIndex / ArchetypeIndex
#include "Common/Csys.h"
#include "Thorn/Controls.h"
#include "Thorn/Thorn.h"

#include <cstdint>

struct CCharacterObject;
struct GFScript;
struct ICamera;

static_assert(sizeof(void*) == 4, "the facet offsets of the QI table (0x005cca20) are x86 offsets");

// The "not implemented" answer of every default slot (LAB_00454190, LAB_0044fcc0..LAB_0044fcf0).
// DACOM.h has no name for it.
static const Genresult THORN_SLOT_NOT_IMPLEMENTED = (Genresult)0xFFFFFFF9;

// The answer of a camera / light reference whose referenced entity is missing.
static const Genresult THORN_REFERENCE_MISSING = (Genresult)(-1);

struct CThornComponent : ICompoundControl,
                         ISoundControl,
                         IIKControl,
                         IGeoTransformControl,
                         ICameraControl,
                         ID3DLightControl,
                         IPSysControl,
                         IFogControl,
                         IReverbControl
{
    // FUN_0044fbe0 (thiscall, RET 0xc). m_EntityIndex -1, RefCount 1, the script's frame copied,
    // Owner, the entity's type, a malloc_strcpy of its name (+0x38), the reference bit (Flags & 1).
    CThornComponent(Csys const& scriptFrame, GFScript* inOwner, ThornEntitySnap const* desc);

    // 13: FUN_0044fd80 (FUN_0044fd10 is the scalar deleting variant) -- malloc_strfree(Name).
    virtual ~CThornComponent();

    // --- IDAComponent, one body for all nine facets ---------------------------------------
    // LAB_004500d0 (RET 0xc) -- the table at 0x005cca20, exact strcmp. A hit AddRefs the facet
    // (slot 1) and hands it out, 0; a miss writes null and answers -3.
    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    // LAB_00450180 -- ++RefCount.
    unsigned long DACOM_API AddRef() override;
    // LAB_00450190 -- see the .cpp: the last release frees the memory WITHOUT the destructor.
    unsigned long DACOM_API Release() override;

    // --- ICompoundControl defaults (Thorn_Component 0x005cc6e0..0x005cc704) ------------------
    Genresult DACOM_API StartMotion(void* desc) override;                 // 3  LAB_00454190
    Genresult DACOM_API StopMotion(void* desc) override;                  // 4  LAB_00454190
    Genresult DACOM_API SetFloorHeight(float height) override;            // 5  LAB_00451370: 0
    Genresult DACOM_API AdvanceTime(int deltaMs) override;                // 6  LAB_00451370: 0
    Genresult DACOM_API ConnectHardpoints(void* desc) override;           // 7  LAB_00454190
    Genresult DACOM_API DisconnectHardpoints(void* desc) override;        // 8  LAB_00454190
    Genresult DACOM_API GetHardpointXform(int targetType, char const* name,
                                          Transform* outXform) override;  // 9  LAB_0044fcd0
    Genresult DACOM_API GetFloorHeight(float* outHeight) override;        // 10 LAB_0044fcb0
    Genresult DACOM_API SetTransform(const Transform* transform12) override;  // 11 LAB_00454190
    Genresult DACOM_API GetTransform(Transform* outTransform12) override;     // 12 LAB_00454190

    // --- ISoundControl defaults (0x005cc6ac..0x005cc6c8) --------------------------------------
    Genresult DACOM_API StartSound(void* desc, int timeMs) override;      // 3  LAB_0044fce0
    Genresult DACOM_API StopSound(void* desc) override;                   // 4..8 LAB_00454190
    Genresult DACOM_API SetAttenuation(float attenuation) override;
    Genresult DACOM_API SetPan(float pan) override;
    Genresult DACOM_API GetAttenuation(float* outAttenuation) override;
    Genresult DACOM_API GetPan(float* outPan) override;
    Genresult DACOM_API SetAudioProps(float const* props8, int mask) override; // 9  LAB_0044fce0
    Genresult DACOM_API GetAudioProps(float* props8, int mask) override;       // 10 LAB_0044fce0

    // --- IIKControl defaults (0x005cc690..0x005cc698) ----------------------------------------
    Genresult DACOM_API StartIk(void* desc, Vector* position, Matrix* orientation) override;  // LAB_0044fcd0
    Genresult DACOM_API StopIk(void* desc) override;                                          // LAB_00454190
    Genresult DACOM_API UpdateIk(void* desc, Vector* position, Matrix* orientation) override; // LAB_0044fcd0

    // --- IGeoTransformControl defaults (all LAB_00454190) ------------------------------------
    Genresult DACOM_API SetPosition(const Vector* position) override;
    Genresult DACOM_API SetOrientation(const Matrix* orient9) override;
    Genresult DACOM_API GetPosition(Vector* outPosition) override;
    Genresult DACOM_API GetOrientation(Matrix* outOrient9) override;

    // --- ICameraControl defaults (all LAB_00454190) ------------------------------------------
    Genresult DACOM_API SetFov(const float* fov) override;
    Genresult DACOM_API CameraSlot4(void* arg) override;
    Genresult DACOM_API SetAspect(const float* aspect) override;
    Genresult DACOM_API SetNear(const float* nearObject) override;
    Genresult DACOM_API SetFar(const float* farObject) override;
    Genresult DACOM_API GetFov(float* outFov) override;
    Genresult DACOM_API CameraSlot9(void* arg) override;
    Genresult DACOM_API GetAspect(float* outAspect) override;
    Genresult DACOM_API GetNear(float* outNear) override;
    Genresult DACOM_API GetFar(float* outFar) override;

    // --- ID3DLightControl defaults (0x005cc610..0x005cc624, all LAB_00454190) -----------------
    Genresult DACOM_API SetOn(int on) override;
    Genresult DACOM_API SetLight(void const* d3DLight8) override;
    Genresult DACOM_API SetDirection(Vector* dir) override;
    Genresult DACOM_API GetOn(int* outOn) override;
    Genresult DACOM_API GetLight(void* outD3DLight8) override;
    Genresult DACOM_API GetDirection(Vector* outDir) override;

    // --- IPSysControl defaults (0x005cc5ec..0x005cc5fc) --------------------------------------
    Genresult DACOM_API Start() override;                                 // 3  LAB_0044fcc0
    Genresult DACOM_API StopEffect() override;                            // 4  LAB_0044fcc0
    Genresult DACOM_API Tick(int deltaMs) override;                       // 5..7 LAB_00454190
    Genresult DACOM_API SetSparam(float value) override;
    Genresult DACOM_API GetSparam(float* outValue) override;

    // --- IFogControl defaults (0x005cc5b4..0x005cc5d8) ---------------------------------------
    Genresult DACOM_API SetOn(unsigned char on) override;                 // 3..6 LAB_00454190
    Genresult DACOM_API GetOn(unsigned char* outOn) override;
    Genresult DACOM_API SetColor(int const* rgb3) override;
    Genresult DACOM_API GetColor(int* outRGB3) override;
    Genresult DACOM_API SetRange(float start, float end, float density) override; // 7 LAB_0044fcd0
    Genresult DACOM_API GetRange(float* outStart, float* outEnd,
                                 float* outDensity) override;                     // 8 LAB_0044fcd0
    Genresult DACOM_API SetTableMode(unsigned char table, unsigned int mode) override; // 9 LAB_0044fce0
    Genresult DACOM_API GetTableMode(unsigned char* outTable,
                                     unsigned int* outMode) override;             // 10 LAB_0044fce0
    Genresult DACOM_API SetPacked(ThornFog8 const* packed) override; // 11, 12 LAB_00454190
    Genresult DACOM_API GetPacked(ThornFog8* out) override;
    Genresult DACOM_API SetRangeValue(const float* start, const float* end,
                                      const float* density) override; // modern 13 +0x34

    // --- IReverbControl defaults (0x005cc59c / 0x005cc5a0, LAB_0044fcf0) ----------------------
    Genresult DACOM_API SetReverb(unsigned int environment, float volume, float decay,
                                  float damping) override;
    Genresult DACOM_API GetReverb(float* outEnvironment, float* outVolume, float* outDecay,
                                  float* outDamping) override;

    // --- the identity table's own thiscall virtuals (Thorn_Component 0x005cc70c..0x005cc72c) --
    // 14 (+0x38) -- the script stops: the entity lets go of what it holds. Base: RET.
    virtual void Stop();
    // 15 (+0x3c) -- the script's spawned table. Base: RET 8.
    virtual void SetSpawnTable(CThornComponent** table, int count);
    // 16 (+0x40) -- the actor named Name, if this entity is it. Base: false.
    virtual bool FindActor(char const* actorName, void** outActorField, CCharacterObject** outActor);
    // 17 (+0x44) -- the engine instance the entity moves. Base: _purecall.
    virtual InstanceIndex GetEngineInstance() = 0;
    // 18 (+0x48) -- the effects pass (FUN_0044f970, per spawned entity). Base: RET 4.
    virtual void DrawEffects(ICamera* camera);
    // 19 (+0x4c) -- the scene entity whose ambient override the room object takes (RoomObject
    // +0x0c, FUN_00559590). Base: RET 4.
    virtual void SetScene(void* scene);
    // 20 (+0x50) -- RoomObject +0x10 / +0x11 / +0x12 / +0x14. Base: RET 0x10.
    virtual void SetFlags(unsigned char visible, unsigned char lit, unsigned char fog,
                          unsigned char runningLights);
    // 21 (+0x54) -- re-apply the entity's sound state to what plays it. Only Thorn_Sound has a
    // body (LAB_00457630); the Gf fade tick (FUN_00456650) sends it to every spawned entity of
    // the playing scripts. Base: RET.
    virtual void RefreshSound();
    // 22 (+0x58) -- a background (music / ambience) sound. Only Thorn_Sound has a body
    // (LAB_00456ea0); the spawn skips the initial property writes for one.
    // Base: FUN_0044fd00 (false).
    virtual bool IsBackgroundSound();

    // FUN_00450070 (thiscall, RET 8) -- a created (not reference) entity of this type and name.
    bool MatchesEntity(int inType, char const* inName) const;

    // FUN_0044fdd0 (thiscall, RET 0x10) -- DALib::g_Hardpoint slot 6 from the Owner's entity
    // IndexB's hardpoint HpB to entity IndexA's HpA; "Cannot connect" FDUMP on failure.
    void ConnectEntityHardpoints(int indexA, char const* hpA, int indexB, char const* hpB);
    // FUN_0044ff30 (thiscall, RET 0x10) -- DALib::g_Engine slot 48 on the same pair; "Cannot
    // disconnect" FDUMP unless it answers 1.
    void DisconnectEntityHardpoints(int indexA, char const* hpA, int indexB, char const* hpB);

    void SetEntityIndex(int value) { m_EntityIndex = value; }
    Csys const& GetFrame() const { return m_Frame; }
    GFScript* GetOwner() const { return m_Owner; }
    char* GetName() const { return m_Name; }

private:
    int m_EntityIndex;          // +0x24 -1 (written by the spawn)
    unsigned long m_RefCount;   // +0x28 1
    Csys m_Frame;               // +0x2c the owning script's frame (GFScript +0x00)
    GFScript* m_Owner;         // +0x5c
    int m_Type;                 // +0x60 kThornEntity* (ThornEntitySnap +0x00)
    char* m_Name;               // +0x64 malloc'd copy of ThornEntitySnap +0x38
    unsigned char m_Reference; // +0x68 ThornEntitySnap +0x04 bit 0
};

// The base of the light, marker, sound and camera references: an entity that names an entity of
// another running script and forwards to it. Retail shares the bodies of these slots between the
// light, marker and sound references (one body per slot in all three vtables); a null target
// answers THORN_REFERENCE_MISSING (GetEngineInstance: -1) without a message. The camera
// reference replaces every forwarder with its own reporting one and shares only Stop.
struct CThornReference : CThornComponent
{
    // The base constructor, +0x6c = 0 (the derived constructors or the spawn write the target).
    CThornReference(Csys const& scriptFrame, GFScript* inOwner, ThornEntitySnap const* desc);

    // ICompoundControl
    Genresult DACOM_API SetTransform(const Transform* transform12) override; // 11 LAB_00457c00
    Genresult DACOM_API GetTransform(Transform* outTransform12) override;    // 12 LAB_00457c20

    // IGeoTransformControl
    Genresult DACOM_API SetPosition(const Vector* position) override;        // 3  LAB_00457bc0
    Genresult DACOM_API SetOrientation(const Matrix* orient9) override;      // 4  LAB_00457be0
    Genresult DACOM_API GetPosition(Vector* outPosition) override;           // 5  LAB_00453560
    Genresult DACOM_API GetOrientation(Matrix* outOrient9) override;         // 6  LAB_00453580

    // identity tail
    void Stop() override;                                                    // 14 LAB_00450cd0
    InstanceIndex GetEngineInstance() override;                              // 17 LAB_00453550

    CThornComponent* GetTarget() const { return m_Target; }
    void SetTarget(CThornComponent* value) { m_Target = value; }

private:
    CThornComponent* m_Target; // +0x6c the referenced entity, or null
};
