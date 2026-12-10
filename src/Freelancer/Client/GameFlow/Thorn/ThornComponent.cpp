// Thorn_Component: the shared behaviour of every object a Thorn script entity is bound to (the
// QueryInterface facet table, name and entity bookkeeping, default answers of the facets).
// The class is declared in ThornComponent.h.
//
// Retail: freelancer.exe, Client\Gf\ScriptBase.cpp.

#include "ThornComponent.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Common/Hardpoint.h"
#include "Common/CmnMisc.h"
#include "Script.h"

#include <cstdint>
#include <cstring>
#include <new>

// Types and helpers local to this file.
namespace
{
    char const* const g_ScriptBaseFile = "E:\\FL\\Scratch\\Source\\Client\\Gf\\ScriptBase.cpp";

    // The QueryInterface table: {IID, facet offset}, null-terminated. An offset with the high
    // bit set would name a field holding the facet pointer; none of the nine entries uses it.
    struct ThornFacetEntry
    {
        char const* InterfaceID;
        unsigned long Offset;
    };

    ThornFacetEntry const g_ThornFacetTable[] = {
        {Iids::g_CompoundControl, 0x00},     {Iids::g_SoundControl, 0x04},
        {Iids::g_IKControl, 0x08},           {Iids::g_GeoTransformControl, 0x0c},
        {Iids::g_CameraControl, 0x10},       {Iids::g_D3DLightControl, 0x14},
        {Iids::g_PSysControl, 0x18},         {Iids::g_FogControl, 0x1c},
        {Iids::g_ReverbControl, 0x20},       {nullptr, 0},
    };

} // namespace

// m_Name is not cleared first: MallocStrcpy overwrites it.
// Retail: 0x0044fbe0
CThornComponent::CThornComponent(Csys const& scriptFrame, GFScript* inOwner,
                                 ThornEntitySnap const* desc)
    : m_EntityIndex(-1),
      m_RefCount(1),
      m_Frame(scriptFrame),
      m_Owner(inOwner),
      m_Type(desc->Type)
{
    MallocStrcpy(&m_Name, desc->Name);
    m_Reference = (unsigned char)(desc->Flags & 1);
}

// Retail: 0x0044fd80
CThornComponent::~CThornComponent()
{
    MallocStrfree(&m_Name);
}

// Retail: 0x004500d0
Genresult DACOM_API CThornComponent::QueryInterface(const char* iid, void** out)
{
    unsigned char* base = reinterpret_cast<unsigned char*>(static_cast<ICompoundControl*>(this));
    int index = 0;
    for (; g_ThornFacetTable[index].InterfaceID != nullptr; ++index)
    {
        if (std::strcmp(g_ThornFacetTable[index].InterfaceID, iid) != 0)
            continue;

        unsigned long const offset = g_ThornFacetTable[index].Offset;
        IDAComponent* facet = nullptr;
        if ((offset & 0x80000000) != 0)
            facet = *reinterpret_cast<IDAComponent**>(base + (offset & 0x7fffffff));
        else
            facet = reinterpret_cast<IDAComponent*>(base + offset);
        facet->AddRef();
        *out = facet;
        return GR_OK;
    }
    *out = nullptr;
    return GR_INTERFACE_UNSUPPORTED;
}

// Retail: 0x00450180
unsigned long DACOM_API CThornComponent::AddRef()
{
    ++m_RefCount;
    return m_RefCount;
}

// A count of 0 is not decremented. At zero the count goes back to 1 and operator delete frees
// the block: the destructor does not run, so the name copy (and a derived class's resources)
// is never released on this path, as in the original. delete through the virtual destructor
// is the path that does run it.
// Retail: 0x00450190
unsigned long DACOM_API CThornComponent::Release()
{
    if (m_RefCount > 0)
        --m_RefCount;
    if (m_RefCount != 0)
        return m_RefCount;
    m_RefCount = 1;
    ::operator delete(static_cast<void*>(this));
    return 0;
}

// --- defaults -------------------------------------------------------------------------------
// Every default answers THORN_SLOT_NOT_IMPLEMENTED except SetFloorHeight, AdvanceTime and
// GetFloorHeight, which answer GR_OK.

// Retail: 0x00454190
Genresult DACOM_API CThornComponent::StartMotion(void*) { return THORN_SLOT_NOT_IMPLEMENTED; }
// Retail: 0x00454190
Genresult DACOM_API CThornComponent::StopMotion(void*) { return THORN_SLOT_NOT_IMPLEMENTED; }
// Retail: 0x00451370
Genresult DACOM_API CThornComponent::SetFloorHeight(float) { return GR_OK; }
// Retail: 0x00451370
Genresult DACOM_API CThornComponent::AdvanceTime(int) { return GR_OK; }
// Retail: 0x00454190
Genresult DACOM_API CThornComponent::ConnectHardpoints(void*) { return THORN_SLOT_NOT_IMPLEMENTED; }
// Retail: 0x00454190
Genresult DACOM_API CThornComponent::DisconnectHardpoints(void*) { return THORN_SLOT_NOT_IMPLEMENTED; }
// Retail: 0x0044fcd0
Genresult DACOM_API CThornComponent::GetHardpointXform(int, char const*, Transform*)
{
    return THORN_SLOT_NOT_IMPLEMENTED;
}

// Retail: 0x0044fcb0
Genresult DACOM_API CThornComponent::GetFloorHeight(float* outHeight)
{
    *outHeight = 0.0f;
    return GR_OK;
}

// Retail: 0x00454190
Genresult DACOM_API CThornComponent::SetTransform(const Transform*) { return THORN_SLOT_NOT_IMPLEMENTED; }
// Retail: 0x00454190
Genresult DACOM_API CThornComponent::GetTransform(Transform*) { return THORN_SLOT_NOT_IMPLEMENTED; }

// Retail: 0x0044fce0
Genresult DACOM_API CThornComponent::StartSound(void*, int) { return THORN_SLOT_NOT_IMPLEMENTED; }
// Retail: 0x00454190
Genresult DACOM_API CThornComponent::StopSound(void*) { return THORN_SLOT_NOT_IMPLEMENTED; }
Genresult DACOM_API CThornComponent::SetAttenuation(float) { return THORN_SLOT_NOT_IMPLEMENTED; }
Genresult DACOM_API CThornComponent::SetPan(float) { return THORN_SLOT_NOT_IMPLEMENTED; }
Genresult DACOM_API CThornComponent::GetAttenuation(float*) { return THORN_SLOT_NOT_IMPLEMENTED; }
Genresult DACOM_API CThornComponent::GetPan(float*) { return THORN_SLOT_NOT_IMPLEMENTED; }
// Retail: 0x0044fce0
Genresult DACOM_API CThornComponent::SetAudioProps(float const*, int) { return THORN_SLOT_NOT_IMPLEMENTED; }
// Retail: 0x0044fce0
Genresult DACOM_API CThornComponent::GetAudioProps(float*, int) { return THORN_SLOT_NOT_IMPLEMENTED; }

// Retail: 0x0044fcd0
Genresult DACOM_API CThornComponent::StartIk(void*, Vector*, Matrix*) { return THORN_SLOT_NOT_IMPLEMENTED; }
// Retail: 0x00454190
Genresult DACOM_API CThornComponent::StopIk(void*) { return THORN_SLOT_NOT_IMPLEMENTED; }
// Retail: 0x0044fcd0
Genresult DACOM_API CThornComponent::UpdateIk(void*, Vector*, Matrix*) { return THORN_SLOT_NOT_IMPLEMENTED; }

// Retail: 0x00454190
Genresult DACOM_API CThornComponent::SetPosition(const Vector*) { return THORN_SLOT_NOT_IMPLEMENTED; }
// Retail: 0x00454190
Genresult DACOM_API CThornComponent::SetOrientation(const Matrix*) { return THORN_SLOT_NOT_IMPLEMENTED; }
// Retail: 0x00454190
Genresult DACOM_API CThornComponent::GetPosition(Vector*) { return THORN_SLOT_NOT_IMPLEMENTED; }
// Retail: 0x00454190
Genresult DACOM_API CThornComponent::GetOrientation(Matrix*) { return THORN_SLOT_NOT_IMPLEMENTED; }

// Retail: 0x00454190
Genresult DACOM_API CThornComponent::SetFov(const float*) { return THORN_SLOT_NOT_IMPLEMENTED; }
// Retail: 0x00454190
Genresult DACOM_API CThornComponent::CameraSlot4(void*) { return THORN_SLOT_NOT_IMPLEMENTED; }
// Retail: 0x00454190
Genresult DACOM_API CThornComponent::SetAspect(const float*) { return THORN_SLOT_NOT_IMPLEMENTED; }
// Retail: 0x00454190
Genresult DACOM_API CThornComponent::SetNear(const float*) { return THORN_SLOT_NOT_IMPLEMENTED; }
// Retail: 0x00454190
Genresult DACOM_API CThornComponent::SetFar(const float*) { return THORN_SLOT_NOT_IMPLEMENTED; }
// Retail: 0x00454190
Genresult DACOM_API CThornComponent::GetFov(float*) { return THORN_SLOT_NOT_IMPLEMENTED; }
// Retail: 0x00454190
Genresult DACOM_API CThornComponent::CameraSlot9(void*) { return THORN_SLOT_NOT_IMPLEMENTED; }
// Retail: 0x00454190
Genresult DACOM_API CThornComponent::GetAspect(float*) { return THORN_SLOT_NOT_IMPLEMENTED; }
// Retail: 0x00454190
Genresult DACOM_API CThornComponent::GetNear(float*) { return THORN_SLOT_NOT_IMPLEMENTED; }
// Retail: 0x00454190
Genresult DACOM_API CThornComponent::GetFar(float*) { return THORN_SLOT_NOT_IMPLEMENTED; }

// Retail: 0x00454190
Genresult DACOM_API CThornComponent::SetOn(int) { return THORN_SLOT_NOT_IMPLEMENTED; }
// Retail: 0x00454190
Genresult DACOM_API CThornComponent::SetLight(void const*) { return THORN_SLOT_NOT_IMPLEMENTED; }
// Retail: 0x00454190
Genresult DACOM_API CThornComponent::SetDirection(Vector*) { return THORN_SLOT_NOT_IMPLEMENTED; }
// Retail: 0x00454190
Genresult DACOM_API CThornComponent::GetOn(int*) { return THORN_SLOT_NOT_IMPLEMENTED; }
// Retail: 0x00454190
Genresult DACOM_API CThornComponent::GetLight(void*) { return THORN_SLOT_NOT_IMPLEMENTED; }
// Retail: 0x00454190
Genresult DACOM_API CThornComponent::GetDirection(Vector*) { return THORN_SLOT_NOT_IMPLEMENTED; }

// Retail: 0x0044fcc0
Genresult DACOM_API CThornComponent::Start() { return THORN_SLOT_NOT_IMPLEMENTED; }
// Retail: 0x0044fcc0
Genresult DACOM_API CThornComponent::StopEffect() { return THORN_SLOT_NOT_IMPLEMENTED; }
// Retail: 0x00454190
Genresult DACOM_API CThornComponent::Tick(int) { return THORN_SLOT_NOT_IMPLEMENTED; }
Genresult DACOM_API CThornComponent::SetSparam(float) { return THORN_SLOT_NOT_IMPLEMENTED; }
Genresult DACOM_API CThornComponent::GetSparam(float*) { return THORN_SLOT_NOT_IMPLEMENTED; }

// Retail: 0x00454190
Genresult DACOM_API CThornComponent::SetOn(unsigned char) { return THORN_SLOT_NOT_IMPLEMENTED; }
// Retail: 0x00454190
Genresult DACOM_API CThornComponent::GetOn(unsigned char*) { return THORN_SLOT_NOT_IMPLEMENTED; }
// Retail: 0x00454190
Genresult DACOM_API CThornComponent::SetColor(int const*) { return THORN_SLOT_NOT_IMPLEMENTED; }
// Retail: 0x00454190
Genresult DACOM_API CThornComponent::GetColor(int*) { return THORN_SLOT_NOT_IMPLEMENTED; }
// Retail: 0x0044fcd0
Genresult DACOM_API CThornComponent::SetRange(float, float, float) { return THORN_SLOT_NOT_IMPLEMENTED; }
Genresult DACOM_API CThornComponent::SetRangeValue(const float*, const float*, const float*) { return THORN_SLOT_NOT_IMPLEMENTED; }
// Retail: 0x0044fcd0
Genresult DACOM_API CThornComponent::GetRange(float*, float*, float*) { return THORN_SLOT_NOT_IMPLEMENTED; }
// Retail: 0x0044fce0
Genresult DACOM_API CThornComponent::SetTableMode(unsigned char, unsigned int)
{
    return THORN_SLOT_NOT_IMPLEMENTED;
}
// Retail: 0x0044fce0
Genresult DACOM_API CThornComponent::GetTableMode(unsigned char*, unsigned int*) { return THORN_SLOT_NOT_IMPLEMENTED; }
// Retail: 0x00454190
Genresult DACOM_API CThornComponent::SetPacked(ThornFog8 const*) { return THORN_SLOT_NOT_IMPLEMENTED; }
Genresult DACOM_API CThornComponent::GetPacked(ThornFog8*) { return THORN_SLOT_NOT_IMPLEMENTED; }

// Retail: 0x0044fcf0
Genresult DACOM_API CThornComponent::SetReverb(unsigned int, float, float, float)
{
    return THORN_SLOT_NOT_IMPLEMENTED;
}
// Retail: 0x0044fcf0
Genresult DACOM_API CThornComponent::GetReverb(unsigned int*, float*, float*, float*)
{
    return THORN_SLOT_NOT_IMPLEMENTED;
}

// --- the base bodies of the object's own virtuals -------------------------------------------
void CThornComponent::Stop() {}
void CThornComponent::SetSpawnTable(CThornComponent**, int) {}
bool CThornComponent::FindActor(char const*, void**, CCharacterObject**) { return false; }
void CThornComponent::DrawEffects(ICamera*) {}
void CThornComponent::SetScene(CThornScene*) {}
void CThornComponent::SetFlags(unsigned char, unsigned char, unsigned char, unsigned char) {}
void CThornComponent::RefreshSound() {}
// Retail: 0x0044fd00
bool CThornComponent::IsBackgroundSound() { return false; }

// Retail: 0x00450070
bool CThornComponent::MatchesEntity(int inType, char const* inName) const
{
    if (m_Reference != 0)
        return false;
    if (m_Type != inType)
        return false;
    return std::strcmp(m_Name, inName) == 0;
}

// The two summaries are destroy()ed A then B before their destructors run (B,
// then A).
// Retail: 0x0044fdd0
void CThornComponent::ConnectEntityHardpoints(int indexA, char const* hpA, int indexB,
                                              char const* hpB)
{
    CThornComponent* entityA = m_Owner->GetSpawned()[indexA];
    CThornComponent* entityB = m_Owner->GetSpawned()[indexB];
    if (entityA == nullptr || entityB == nullptr)
        return;

    CHardpointSummary summaryA;
    CHardpointSummary summaryB;
    summaryA.AnalyzeInstance(entityA->GetEngineInstance());
    summaryB.AnalyzeInstance(entityB->GetEngineInstance());

    NameKey keyA;
    keyA.Name = hpA;
    keyA.CRC = DACOM_CRC::GetCRC32(hpA);
    NameKey keyB;
    keyB.Name = hpB;
    keyB.CRC = DACOM_CRC::GetCRC32(hpB);

    long const instanceA = summaryA.FindNameInstance(hpA);
    long const instanceB = summaryB.FindNameInstance(hpB);
    if (DALib::g_Hardpoint->ConnectHardpoints(instanceB, &keyB,
                                            instanceA, &keyA) != 0)
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Cannot connect hardpoint %s on entity %s to hardpoint %s on "
              "entity %s",
              g_ScriptBaseFile, 0x5e, hpB, entityB->m_Name, hpA, entityA->m_Name);
    }

    summaryA.Destroy();
    summaryB.Destroy();
}

// Same shape; the joint goes away through DALib::g_Engine->DestroyJoint with
// (instance B, instance A), and anything but 1 is reported.
// Retail: 0x0044ff30
void CThornComponent::DisconnectEntityHardpoints(int indexA, char const* hpA, int indexB,
                                                 char const* hpB)
{
    CThornComponent* entityA = m_Owner->GetSpawned()[indexA];
    CThornComponent* entityB = m_Owner->GetSpawned()[indexB];
    if (entityA == nullptr || entityB == nullptr)
        return;

    CHardpointSummary summaryA;
    CHardpointSummary summaryB;
    summaryA.AnalyzeInstance(entityA->GetEngineInstance());
    summaryB.AnalyzeInstance(entityB->GetEngineInstance());

    long const instanceA = summaryA.FindNameInstance(hpA);
    long const instanceB = summaryB.FindNameInstance(hpB);
    if (DALib::g_Engine->DestroyJoint(instanceB, instanceA) != 1)
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Cannot disconnect hardpoint %s on entity %s from hardpoint %s "
              "on entity %s",
              g_ScriptBaseFile, 0x81, hpB, entityB->m_Name, hpA, entityA->m_Name);
    }

    summaryA.Destroy();
    summaryB.Destroy();
}

// ---------------------------------------------------------------------------------------
// CThornReference: the forwarders the light, marker and sound references share
// ---------------------------------------------------------------------------------------

CThornReference::CThornReference(Csys const& scriptFrame, GFScript* inOwner,
                                 ThornEntitySnap const* desc)
    : CThornComponent(scriptFrame, inOwner, desc),
      m_Target(nullptr)
{
}

// Retail: 0x00457c00
Genresult DACOM_API CThornReference::SetTransform(const Transform* transform12)
{
    if (m_Target == nullptr)
        return THORN_REFERENCE_MISSING;
    return m_Target->SetTransform(transform12);
}

// Retail: 0x00457c20
Genresult DACOM_API CThornReference::GetTransform(Transform* outTransform12)
{
    if (m_Target == nullptr)
        return THORN_REFERENCE_MISSING;
    return m_Target->GetTransform(outTransform12);
}

// Retail: 0x00457bc0
Genresult DACOM_API CThornReference::SetPosition(const Vector* position)
{
    if (m_Target == nullptr)
        return THORN_REFERENCE_MISSING;
    return m_Target->SetPosition(position);
}

// Retail: 0x00457be0
Genresult DACOM_API CThornReference::SetOrientation(const Matrix* orient9)
{
    if (m_Target == nullptr)
        return THORN_REFERENCE_MISSING;
    return m_Target->SetOrientation(orient9);
}

// Retail: 0x00453560
Genresult DACOM_API CThornReference::GetPosition(Vector* outPosition)
{
    if (m_Target == nullptr)
        return THORN_REFERENCE_MISSING;
    return m_Target->GetPosition(outPosition);
}

// Retail: 0x00453580
Genresult DACOM_API CThornReference::GetOrientation(Matrix* outOrient9)
{
    if (m_Target == nullptr)
        return THORN_REFERENCE_MISSING;
    return m_Target->GetOrientation(outOrient9);
}

// m_Target = null (also the camera reference's Stop).
// Retail: 0x00450cd0
void CThornReference::Stop()
{
    m_Target = nullptr;
}

// Retail: 0x00453550
InstanceIndex CThornReference::GetEngineInstance()
{
    if (m_Target == nullptr)
        return (intptr_t)(-1);
    return m_Target->GetEngineInstance();
}
