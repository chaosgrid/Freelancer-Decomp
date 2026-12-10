// CThornComponent: the base class of every object a Thorn script entity is bound to. Thirteen
// classes derive from it (Thorn*.h, Script{Light,Psys,Sound}.h), the four references through
// CThornReference.
//
// Retail: freelancer.exe, Client\Gf\ScriptBase.cpp.

#pragma once

// The object implements the nine Thorn control interfaces (Controls.h) and hands each of them
// out through one QueryInterface; all nine share one reference count. The Gf script spawn
// (GFScript::Spawn and its factories, ScriptSpawn.cpp) news the concrete class per entity type.

#include "EngBase/IEngineInstance.h"
#include "Common/Csys.h"
#include "Thorn/Controls.h"
#include "Thorn/Thorn.h"

#include <cstdint>

struct CCharacterObject;
struct CThornScene;
struct GFScript;
struct ICamera;

static_assert(sizeof(void*) == 4, "the facet offsets of the QI table (0x005cca20) are x86 offsets");

// The "not implemented" answer of the default facet functions. DACOM.h has no name for it.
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
    // m_EntityIndex -1, m_RefCount 1, the script's frame copied, the owner, the entity's type,
    // a MallocStrcpy of its name, the reference bit (Flags & 1).
    CThornComponent(Csys const& scriptFrame, GFScript* inOwner, ThornEntitySnap const* desc);

    // MallocStrfree(m_Name).
    virtual ~CThornComponent();

    // --- IDAComponent, one body for all nine facets ---------------------------------------
    // The facet table, exact strcmp. A hit AddRefs the facet and hands it out, GR_OK; a miss
    // writes null and answers GR_INTERFACE_UNSUPPORTED.
    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    // ++m_RefCount.
    unsigned long DACOM_API AddRef() override;
    // See the .cpp: the last release frees the memory without running the destructor.
    unsigned long DACOM_API Release() override;

    // --- ICompoundControl defaults -------------------------------------------------------------
    Genresult DACOM_API StartMotion(void* desc) override;
    Genresult DACOM_API StopMotion(void* desc) override;
    Genresult DACOM_API SetFloorHeight(float height) override;
    Genresult DACOM_API AdvanceTime(int deltaMs) override;
    Genresult DACOM_API ConnectHardpoints(void* desc) override;
    Genresult DACOM_API DisconnectHardpoints(void* desc) override;
    Genresult DACOM_API GetHardpointXform(int targetType, char const* name,
                                          Transform* outXform) override;
    Genresult DACOM_API GetFloorHeight(float* outHeight) override;
    Genresult DACOM_API SetTransform(const Transform* transform12) override;
    Genresult DACOM_API GetTransform(Transform* outTransform12) override;

    // --- ISoundControl defaults ---------------------------------------------------------------
    Genresult DACOM_API StartSound(void* desc, int timeMs) override;
    Genresult DACOM_API StopSound(void* desc) override;
    Genresult DACOM_API SetAttenuation(float attenuation) override;
    Genresult DACOM_API SetPan(float pan) override;
    Genresult DACOM_API GetAttenuation(float* outAttenuation) override;
    Genresult DACOM_API GetPan(float* outPan) override;
    Genresult DACOM_API SetAudioProps(float const* props8, int mask) override;
    Genresult DACOM_API GetAudioProps(float* props8, int mask) override;

    // --- IIKControl defaults ------------------------------------------------------------------
    Genresult DACOM_API StartIk(void* desc, Vector* position, Matrix* orientation) override;
    Genresult DACOM_API StopIk(void* desc) override;
    Genresult DACOM_API UpdateIk(void* desc, Vector* position, Matrix* orientation) override;

    // --- IGeoTransformControl defaults --------------------------------------------------------
    Genresult DACOM_API SetPosition(const Vector* position) override;
    Genresult DACOM_API SetOrientation(const Matrix* orient9) override;
    Genresult DACOM_API GetPosition(Vector* outPosition) override;
    Genresult DACOM_API GetOrientation(Matrix* outOrient9) override;

    // --- ICameraControl defaults --------------------------------------------------------------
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

    // --- ID3DLightControl defaults ------------------------------------------------------------
    Genresult DACOM_API SetOn(int on) override;
    Genresult DACOM_API SetLight(void const* d3DLight8) override;
    Genresult DACOM_API SetDirection(Vector* dir) override;
    Genresult DACOM_API GetOn(int* outOn) override;
    Genresult DACOM_API GetLight(void* outD3DLight8) override;
    Genresult DACOM_API GetDirection(Vector* outDir) override;

    // --- IPSysControl defaults -----------------------------------------------------------------
    Genresult DACOM_API Start() override;
    Genresult DACOM_API StopEffect() override;
    Genresult DACOM_API Tick(int deltaMs) override;
    Genresult DACOM_API SetSparam(float value) override;
    Genresult DACOM_API GetSparam(float* outValue) override;

    // --- IFogControl defaults ------------------------------------------------------------------
    Genresult DACOM_API SetOn(unsigned char on) override;
    Genresult DACOM_API GetOn(unsigned char* outOn) override;
    Genresult DACOM_API SetColor(int const* rgb3) override;
    Genresult DACOM_API GetColor(int* outRGB3) override;
    Genresult DACOM_API SetRange(float start, float end, float density) override;
    Genresult DACOM_API GetRange(float* outStart, float* outEnd,
                                 float* outDensity) override;
    Genresult DACOM_API SetTableMode(unsigned char table, unsigned int mode) override;
    Genresult DACOM_API GetTableMode(unsigned char* outTable,
                                     unsigned int* outMode) override;
    Genresult DACOM_API SetPacked(ThornFog8 const* packed) override;
    Genresult DACOM_API GetPacked(ThornFog8* out) override;
    Genresult DACOM_API SetRangeValue(const float* start, const float* end,
                                      const float* density) override;

    // --- IReverbControl defaults ---------------------------------------------------------------
    Genresult DACOM_API SetReverb(unsigned int environment, float volume, float decay,
                                  float damping) override;
    Genresult DACOM_API GetReverb(unsigned int* outEnvironment, float* outVolume, float* outDecay,
                                  float* outDamping) override;

    // --- the object's own virtuals -----------------------------------------------------------
    // The script stops: the entity lets go of what it holds. Base: nothing.
    virtual void Stop();
    // The script's spawned table. Base: nothing.
    virtual void SetSpawnTable(CThornComponent** table, int count);
    // The actor named actorName, if this entity is it. Base: false.
    virtual bool FindActor(char const* actorName, void** outActorField, CCharacterObject** outActor);
    // The engine instance the entity moves.
    virtual InstanceIndex GetEngineInstance() = 0;
    // The effects pass (GFScript::DrawEffects, per spawned entity). Base: nothing.
    virtual void DrawEffects(ICamera* camera);
    // The scene entity whose ambient override the room object takes
    // (CRoomObject::GetAmbientOverride). Base: nothing.
    virtual void SetScene(CThornScene* scene);
    // The room object's visible, lit, fog and running-lights flags. Base: nothing.
    virtual void SetFlags(unsigned char visible, unsigned char lit, unsigned char fog,
                          unsigned char runningLights);
    // Re-apply the entity's sound state to what plays it. Only CThornSound has a body; the Gf
    // fade tick (CGFScriptManager::Update) sends it to every spawned entity of the playing
    // scripts. Base: nothing.
    virtual void RefreshSound();
    // A background (music / ambience) sound. Only CThornSound has a body; the spawn skips the
    // initial property writes for one. Base: false.
    virtual bool IsBackgroundSound();

    // A created (not reference) entity of this type and name.
    bool MatchesEntity(int inType, char const* inName) const;

    // DALib::g_Hardpoint->ConnectHardpoints from the owner's entity indexB's hardpoint hpB to
    // entity indexA's hpA; "Cannot connect" FDUMP on failure.
    void ConnectEntityHardpoints(int indexA, char const* hpA, int indexB, char const* hpB);
    // DALib::g_Engine->DestroyJoint on the same pair; "Cannot
    // disconnect" FDUMP unless it answers 1.
    void DisconnectEntityHardpoints(int indexA, char const* hpA, int indexB, char const* hpB);

    void SetEntityIndex(int value) { m_EntityIndex = value; }
    Csys const& GetFrame() const { return m_Frame; }
    GFScript* GetOwner() const { return m_Owner; }
    char* GetName() const { return m_Name; }

private:
    int m_EntityIndex;          // -1 (written by the spawn)
    unsigned long m_RefCount;
    Csys m_Frame;               // the owning script's frame (GFScript::m_Frame)
    GFScript* m_Owner;
    int m_Type;                 // a THORN_ENTITY_* type (ThornEntitySnap::Type)
    char* m_Name;               // malloc'd copy of ThornEntitySnap::Name
    unsigned char m_Reference; // ThornEntitySnap::Flags bit 0
};

// The base of the light, marker, sound and camera references: an entity that names an entity of
// another running script and forwards to it. The light, marker and sound references share these
// forwarders; a null target answers THORN_REFERENCE_MISSING (GetEngineInstance: -1) without a
// message. The camera reference replaces every forwarder with its own reporting one and shares
// only Stop.
struct CThornReference : CThornComponent
{
    // The base constructor, m_Target = null (the derived constructors or the spawn write the
    // target).
    CThornReference(Csys const& scriptFrame, GFScript* inOwner, ThornEntitySnap const* desc);

    // ICompoundControl
    Genresult DACOM_API SetTransform(const Transform* transform12) override;
    Genresult DACOM_API GetTransform(Transform* outTransform12) override;

    // IGeoTransformControl
    Genresult DACOM_API SetPosition(const Vector* position) override;
    Genresult DACOM_API SetOrientation(const Matrix* orient9) override;
    Genresult DACOM_API GetPosition(Vector* outPosition) override;
    Genresult DACOM_API GetOrientation(Matrix* outOrient9) override;

    // CThornComponent
    void Stop() override;
    InstanceIndex GetEngineInstance() override;

    CThornComponent* GetTarget() const { return m_Target; }
    void SetTarget(CThornComponent* value) { m_Target = value; }

private:
    CThornComponent* m_Target; // the referenced entity, or null
};
