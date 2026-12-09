// The Thorn entity class: the light-entity defaults and publishing helpers, the monitor-link list
// (ThornMonitorLinks) and the entity itself with its user properties, hardpoint resolution,
// pose and property updates, scene blob, fog, audio, camera and particle properties, and its
// monitor links.
//
// CThornEntity and ThornMonitorLinks are declared in ThornScene.h. Helpers shared with the event
// and scene code are in ThornSceneInternal.h.
//
// Retail: Thorn.dll, the entity class of Src\THORN\Thorn.cpp.

#include "ThornScene.h"
#include "ReadFile/ReadFile.h"
#include "Port/BitCast.h"

#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <malloc.h>
#include <new>
#include <memory>
#include <string>
#include <stdexcept>
#include <vector>
#include <windows.h>

#include "ThornSceneInternal.h"

// Types and helpers local to this file.
namespace
{
    // The cleanup thunks 06f4a910 / 06f4a930 / 06f4a950: release a non-null interface and
    // clear the slot.
    template <class ControlType>
    void ReleaseControl(ControlType*& control)
    {
        IDAComponent* const asComponent = control;
        if (asComponent != nullptr)
            asComponent->Release();
        control = nullptr;
    }

    template <class ControlType>
    class ThornControlReleaseStage
    {
    public:
        explicit ThornControlReleaseStage(ControlType*& inControl) : control(inControl) {}
        ~ThornControlReleaseStage() noexcept(false) { ReleaseControl(control); }
        ThornControlReleaseStage(const ThornControlReleaseStage&) = delete;
        ThornControlReleaseStage& operator=(const ThornControlReleaseStage&) = delete;
    private:
        ControlType*& control;
    };

    // Releases and clears slot, then QIs straight into it (a failed QI leaves
    // whatever the callee wrote).
    template <class ControlType>
    void BindQi(void* engineObj, const char* iid, ControlType*& slot, int& result)
    {
        if (slot != nullptr)
        {
            ControlType* previous = slot;
            previous->Release();
            slot = nullptr;
        }
        IDAComponent* engineObject = static_cast<IDAComponent*>(engineObj);
        const Genresult hr = engineObject->QueryInterface(iid, reinterpret_cast<void**>(&slot));
        if (hr >= 0)
            result = 0;
    }

    // FUN_06f40380; callers pass the common packet by value.
    void PackEntitySnapCommon(ThornEntitySnap* destination,
                              const ThornEntitySnap& snapshot)
    {
        destination->Type = snapshot.Type;
        destination->Orient = snapshot.Orient;
        destination->Pos = snapshot.Pos;
        destination->LtGrp = snapshot.LtGrp;
        destination->SrtGrp = snapshot.SrtGrp;
        destination->Flags = snapshot.Flags;
        destination->UsrFlg = snapshot.UsrFlg;
        destination->Name = nullptr;
        destination->TemplateName = nullptr;
    }

    void CopyMotionPathBytesForward(char* destination, const char* source, std::size_t length)
    {
        std::size_t offset = 0;
        for (; offset + sizeof(unsigned int) <= length; offset += sizeof(unsigned int))
        {
            unsigned int word;
            std::memcpy(&word, source + offset, sizeof(word));
            std::memcpy(destination + offset, &word, sizeof(word));
        }
        for (; offset < length; ++offset)
            destination[offset] = source[offset];
    }
} // namespace

// Port-side string owner; retail used a VC6 std::string with a shared-buffer header.
const char* CThornEntity::AssignMotionPathType(const char* source, bool constructionCopy)
{
    static const char empty[] = "";
    const std::size_t length = std::strlen(source);
    if (length > 0xfffffffd)
        throw std::length_error("Thorn descriptor string too long");
    if (length == 0)
    {
        delete[] m_PathType;
        m_PathType = nullptr;
        m_PathTypeCapacity = 0;
        return empty;
    }
    // Retail reuses sufficient capacity only while it is <= 31.
    if (m_PathTypeCapacity < length ||
        (!constructionCopy && m_PathTypeCapacity > 31))
    {
        std::unique_ptr<char[]> aliasedData;
        const UINT_PTR sourceAddress = reinterpret_cast<UINT_PTR>(source);
        const UINT_PTR dataAddress = reinterpret_cast<UINT_PTR>(m_PathType);
        if (m_PathType != nullptr && sourceAddress >= dataAddress &&
            sourceAddress - dataAddress <= m_PathTypeCapacity)
            aliasedData.reset(m_PathType);
        else
            delete[] m_PathType;
        m_PathType = nullptr;
        m_PathTypeCapacity = 0;
        // An aliased source stays alive until copied (retail read freed bytes).
        const std::size_t capacity = length | std::size_t(31);
        char* replacement = new char[capacity + 1];
        CopyMotionPathBytesForward(replacement, source, length);
        replacement[length] = 0;
        m_PathType = replacement;
        m_PathTypeCapacity = capacity;
    }
    else
    {
        CopyMotionPathBytesForward(m_PathType, source, length);
        m_PathType[length] = 0;
    }
    return m_PathType;
}

void CThornEntity::ApplyMotionPathDesc(const ThornMotionPathDesc* desc)
{
    // Retail has one string owner (+0xd4) and a separate descriptor pointer
    // (+0xc8). A null input clears only the pointer, keeping the owner.
    const char* source = desc->PathType;
    if (source != nullptr)
    {
        m_Snap.MotionPath.PathType = AssignMotionPathType(source, false);
    }
    else
        m_Snap.MotionPath.PathType = nullptr;

    // Desc may alias the entity's own packet, so Desc->MotionPath is reread
    // after the Release, as retail does.
    if (m_Snap.MotionPath.MotionPath != nullptr)
        m_Snap.MotionPath.MotionPath->Release();
    m_Snap.MotionPath.MotionPath = desc->MotionPath;
    if (m_Snap.MotionPath.MotionPath != nullptr)
        m_Snap.MotionPath.MotionPath->AddRef();
}


void ThornInitLightEntityDefaults(ThornLightProps* props)
{
    // FUN_06f41840: the light entity defaults; every other word is zero.
    if (props == nullptr)
        return;

    std::memset(props, 0, sizeof(*props));
    props->Color[0] = 0xff;
    props->Color[1] = 0xff;
    props->Color[2] = 0xff;
    props->Direction = {0.0f, 0.0f, 1.0f};
    props->ScriptRange = 1000.0f;
    props->ScriptCutoff = 180.0f;
    props->On = 1;
    props->Infinite = 0;
    props->D3d.Type = 2;
    props->D3d.Diffuse[0] = 1.0f;
    props->D3d.Diffuse[1] = 1.0f;
    props->D3d.Diffuse[2] = 1.0f;
    props->D3d.Diffuse[3] = 1.0f;
    props->D3d.Range = 1000.0f;
    props->D3d.Falloff = 1.0f;
    props->D3d.Attenuation[0] = 0.0f;
    props->D3d.Attenuation[1] = 0.0f;
    props->D3d.Attenuation[2] = 0.0001f;
    props->D3d.Theta = BitCast<float>(0x4020d97cu);  // 0.8 pi
    props->D3d.Phi = BitCast<float>(0x40490fdbu); // pi
}

void ThornConvertCompactLight(ThornLightProps* blob)
{
    ConvertCompactLight(blob);
}

void CThornEntity::InitializeLightEntityPortState()
{
    ThornLightProps defaults;
    ThornInitLightEntityDefaults(&defaults);
    // FUN_06f41840 writes these defaults into the +0x160 blob itself.
    m_LightEntityDescriptor = defaults;
    UnpackLightProps(&defaults);
    m_LightRuntimeState[0] = 0;
    m_LightRuntimeState[1] = 0;
    m_LightStateInitialized = 1;
}


ThornMonitorLinks::ThornMonitorLinks()
    : Sentinel(&m_InactiveSentinel), Count(0)
{
    Sentinel->Next = Sentinel;
    Sentinel->Previous = Sentinel;
    Sentinel->Entity = nullptr;
}

ThornMonitorLinks::~ThornMonitorLinks()
{
    Reset();
}

void ThornMonitorLinks::Initialize()
{
    // Allocated only after common entity construction (FUN_06f41144 area).
    m_OwnedSentinel.reset(new ThornMonitorLinkNode);
    Sentinel = m_OwnedSentinel.get();
    Sentinel->Next = Sentinel;
    Sentinel->Previous = Sentinel;
    Sentinel->Entity = nullptr;
    Count = 0;
}

void ThornMonitorLinks::Reset()
{
    Clear();
    m_OwnedSentinel.reset();
    Sentinel = &m_InactiveSentinel;
    Sentinel->Next = Sentinel;
    Sentinel->Previous = Sentinel;
    Sentinel->Entity = nullptr;
    Count = 0;
}

void ThornMonitorLinks::Erase(ThornMonitorLinkNode* node)
{
    node->Previous->Next = node->Next;
    node->Next->Previous = node->Previous;
    delete node;
    --Count;
}

void ThornMonitorLinks::Clear()
{
    ThornMonitorLinkNode* node = Sentinel->Next;
    while (node != Sentinel)
    {
        ThornMonitorLinkNode* next = node->Next;
        Erase(node);
        node = next;
    }
}

// FUN_06f3fcc0: unsigned minimum length, _memicmp, then length tie-break.
bool ThornUserPropLess::operator()(const std::string& left, const std::string& right) const
{
    const size_t length = left.size() < right.size() ? left.size() : right.size();
    const int comparison = _memicmp(left.data(), right.data(), length);
    if (comparison != 0)
        return comparison < 0;
    return left.size() < right.size();
}

// Every member from m_Snap on starts at zero (value-initialised), apart from the ones set here.
CThornEntity::CThornEntity()
    : m_NameStorage(std::in_place), m_TemplateStorage(std::in_place), m_UserProps(std::in_place),
      m_Snap(), m_LoadPos(), m_LoadOrient(), m_ParentCsys(), m_BindState(), m_Bound(),
      m_BoundControlType(-1), m_GeoControl(), m_CameraControl(), m_CompoundControl(),
      m_IkControl(), m_LightControl(), m_D3DLightControl(), m_SoundControl(),
      m_UserEventControl(), m_SubtitleControl(), m_FogControl(), m_ReverbControl(),
      m_PsysControl(), m_MotionPath(), m_ParsedMotionPathDescObject(), m_MotionPathBoundObject(),
      m_MotionPathDescriptorOwner(false), m_MotionPathConstructionComplete(false),
      m_ScriptControl(), m_DescriptorOwnerType(), m_CameraRuntimeProps(), m_FloorHeight(),
      m_LightMask(), m_LightOn(), m_LightInfinite(), m_LightType(), m_LightColor(),
      m_LightDiffuse(), m_LightSpecular(), m_LightAmbient(), m_LightDirection(), m_LightRange(),
      m_LightCutoff(), m_LightTheta(), m_LightAtten(), m_LightRuntimeState(),
      m_LightStateInitialized(), m_LightEntityDescriptor(), m_Audio(), m_AudioMask(),
      m_PsysRuntimeSparam(), m_PathType(), m_PathTypeCapacity(), m_MotionPathBoundType(),
      m_PathData(), m_SceneAmbient(), m_LiveSceneBlob(), m_UpAxisSink(), m_FrontAxisSink()
{
    MatrixSetIdentity(m_Snap.Orient);
    m_Snap.Camera.Fovh = 60.0f;
    m_Snap.Camera.NearPlane = 0.1f;
    m_Snap.Camera.FarPlane = 100000.0f;
    m_Snap.Camera.Aspect = 4.0f / 3.0f;
    InitializeLightEntityPortState();
}

// Construction completes before LAB_06f3a3f0 binds or publishes the entity.
CThornEntity::CThornEntity(int type, const ThornEntitySnap* desc)
    : CThornEntity()
{
    m_DescriptorOwnerType = type;
    // Common construction reads strings before the original descriptor pose.
    AssignEntityName(desc->Name);
    AssignEntityTemplate(desc->TemplateName);
    m_LoadPos = desc->Pos;
    m_LoadOrient = desc->Orient;
    if (type == THORN_ENTITY_COMPOUND || type == THORN_ENTITY_DEFORMABLE)
        m_Snap.FloorHeight = 0.0f;
    else if (type == THORN_ENTITY_CAMERA || type == THORN_ENTITY_MONITOR)
    {
        m_MonitorLinks.Initialize();
        m_Snap.Camera.Fovh = 60.0f;
        m_Snap.Camera.NearPlane = 0.1f;
        m_Snap.Camera.FarPlane = 100000.0f;
        m_Snap.Camera.Aspect = 4.0f / 3.0f;
    }
    else if (type == THORN_ENTITY_LIGHT)
        ThornInitLightEntityDefaults(&m_Snap.Light);
    else if (type == THORN_ENTITY_SOUND)
        InitializeSoundDefaults();
    else if (type == THORN_ENTITY_SCENE || type == THORN_ENTITY_SUB_SCENE)
    {
        std::memset(m_Snap.SceneBlob, 0, sizeof(m_Snap.SceneBlob));
        m_Snap.SceneBlob[5] = 6;
        m_Snap.SceneBlob[6] = 6;
    }
    else if (type == THORN_ENTITY_MOTION_PATH)
    {
        m_Snap.MotionPath = {nullptr, nullptr};
        m_MotionPathDescriptorOwner = true;
    }
    else if (type == THORN_ENTITY_PSYS)
        m_Snap.PsysSparam = 0.0f;
    ApplyDesc(desc);
    if (type == THORN_ENTITY_COMPOUND || type == THORN_ENTITY_DEFORMABLE)
    {
        // The typed constructors replay floor and pose after ApplyDesc.
        m_FloorHeight = m_Snap.FloorHeight;
        InnerSetPos(&m_LoadPos);
        InnerSetOrient(&m_LoadOrient);
    }
    else if (type == THORN_ENTITY_CAMERA || type == THORN_ENTITY_MONITOR)
    {
        ApplyCameraProps(&m_Snap.Camera.Fovh);
        InnerSetPos(&m_LoadPos);
        InnerSetOrient(&m_LoadOrient);
    }
    else if (type == THORN_ENTITY_LIGHT)
    {
        ApplyLightProps(&m_Snap.Light);
        InnerSetPos(&m_LoadPos);
        InnerSetOrient(&m_LoadOrient);
    }
    else if (type == THORN_ENTITY_MARKER || type == THORN_ENTITY_HARDPOINT)
    {
        InnerSetPos(&m_LoadPos);
        InnerSetOrient(&m_LoadOrient);
    }
    else if (type == THORN_ENTITY_SOUND)
    {
        ApplyAudioProps(m_Snap.Audio);
        InnerSetPos(&m_LoadPos);
        InnerSetOrient(&m_LoadOrient);
    }
    else if (type == THORN_ENTITY_SCENE || type == THORN_ENTITY_SUB_SCENE)
    {
        ApplySceneBlob(m_Snap.SceneBlob, 0xFF);
        InnerSetPos(&m_LoadPos);
        InnerSetOrient(&m_LoadOrient);
    }
    else if (type == THORN_ENTITY_PSYS)
    {
        InnerSetPos(&m_LoadPos);
        InnerSetOrient(&m_LoadOrient);
    }
    // The MOTION_PATH constructor FUN_06f426f0 follows its ApplyDesc with
    // FUN_06f427d0; the update slot (LAB_06f38bd0) only re-applies the
    // descriptor, so this binding belongs to construction alone.
    if (type != THORN_ENTITY_MOTION_PATH)
        return;

    BindMotionPathFromDescObject();
    InnerSetPos(&m_LoadPos);
    InnerSetOrient(&m_LoadOrient);
    m_MotionPathConstructionComplete = true;
}

CThornEntity::~CThornEntity() noexcept(false)
{
    struct CommonTeardownStage
    {
        CThornEntity* Entity;
        ~CommonTeardownStage() noexcept(false) { Entity->ReleaseCommonEntityState(); }
    };
    CommonTeardownStage commonTeardown{this};
    // Retail's typed destructors release their specialized controls before
    // the common entity destructor. MOTION_PATH (FUN_06f42cb0) releases +0xe8
    // (bound path object) and +0xcc (descriptor's path object) before the
    // path-type string and +0xd0.
    if (m_MotionPathDescriptorOwner)
    {
        ThornControlReleaseStage<IMotionPath> runtimeTeardown(m_MotionPath);
        struct PathTypeTeardownStage
        {
            CThornEntity* Entity;
            ~PathTypeTeardownStage()
            {
                delete[] Entity->m_PathType;
                Entity->m_PathType = nullptr;
                Entity->m_PathTypeCapacity = 0;
            }
        };
        PathTypeTeardownStage pathTypeTeardown{this};
        // Each pointer is read after the preceding Release. A constructor
        // (FUN_06f426f0) unwind has only the string/runtime/common stages.
        if (m_MotionPathConstructionComplete)
        {
            if (m_MotionPathBoundObject != nullptr)
                m_MotionPathBoundObject->Release();
            if (m_Snap.MotionPath.MotionPath != nullptr)
                m_Snap.MotionPath.MotionPath->Release();
        }
        // The stages above free the string, then +0xd0, even if a Release throws.
    }
    else
        ReleaseControl(m_MotionPathBoundObject);
    ReleaseControl(m_ParsedMotionPathDescObject);
    const bool cameraOwner = m_DescriptorOwnerType == THORN_ENTITY_CAMERA ||
                              m_DescriptorOwnerType == THORN_ENTITY_MONITOR;
    const bool psysOwner = m_DescriptorOwnerType == THORN_ENTITY_PSYS;
    const bool sceneOwner = m_DescriptorOwnerType == THORN_ENTITY_SCENE ||
                             m_DescriptorOwnerType == THORN_ENTITY_SUB_SCENE;
    if (sceneOwner)
    {
        ThornControlReleaseStage<ILightControl> lightTeardown(m_LightControl);
        ThornControlReleaseStage<IScriptControl> scriptTeardown(m_ScriptControl);
        ThornControlReleaseStage<IFogControl> fogTeardown(m_FogControl);
        ThornControlReleaseStage<IReverbControl> reverbTeardown(m_ReverbControl);
        ReleaseControl(m_SubtitleControl);
    }
    else if (psysOwner)
    {
        // FUN_06f434f0 adds only +0xcc; the common base frees strings and
        // m_UserProps before +0x14/+0x10.
        ReleaseControl(m_PsysControl);
    }
    else if (cameraOwner)
    {
        // FUN_06f41210, unlike Detach (FUN_06f417e0): no reciprocal
        // UnbindMonitorChildren, and +0xe8 is released before +0xe4.
        struct MonitorTeardownStage
        {
            ThornMonitorLinks& Links;
            ~MonitorTeardownStage() { Links.Reset(); }
        };
        MonitorTeardownStage monitorTeardown{m_MonitorLinks};
        ThornControlReleaseStage<ICameraControl> cameraTeardown(m_CameraControl);
        ReleaseControl(m_SubtitleControl);
    }
    else
        ReleaseDerivedControls();
    // Deletes each node without touching the linked entity.
    m_MonitorLinks.Clear();

}

void CThornEntity::ReleaseCommonEntityState()
{
    // FUN_06f405e0 (common entity destructor): frees the ref-counted strings
    // and the m_UserProps tree, then releases the two bound controls.
    m_UserProps.reset();
    m_TemplateStorage.reset();
    m_NameStorage.reset();
    delete[] m_PathType;
    m_PathType = nullptr;
    delete[] m_PathData;
    m_PathData = nullptr;
    // User is released before Geo.
    {
        // Geo is read when this stage runs, also when the User Release throws.
        ThornControlReleaseStage<IGeoTransformControl> geoTeardown(m_GeoControl);
        ReleaseControl(m_UserEventControl);
    }
    // Borrowed (+0x4); not deleted.
    m_ParentCsys = nullptr;
}

char* CThornEntity::AssignEntityName(const char* source)
{
    if (source == nullptr)
        return nullptr;
    const std::size_t length = std::strlen(source);
    const std::size_t snapshotSize = (length + 4) & ~std::size_t(3);
    char* snapshot = static_cast<char*>(_alloca(snapshotSize));
    std::memcpy(snapshot, source, length + 1);
    m_NameStorage->assign(snapshot, length);
    return m_NameStorage->data();
}

char* CThornEntity::AssignEntityTemplate(const char* source)
{
    if (source == nullptr)
        return nullptr;
    const std::size_t length = std::strlen(source);
    const std::size_t snapshotSize = (length + 4) & ~std::size_t(3);
    char* snapshot = static_cast<char*>(_alloca(snapshotSize));
    std::memcpy(snapshot, source, length + 1);
    m_TemplateStorage->assign(snapshot, length);
    return m_TemplateStorage->data();
}

void CThornEntity::InnerUnused1()
{
}

void CThornEntity::ApplyDesc(const ThornEntitySnap* snap)
{
    // Retail passes a 17-dword snapshot of the common part; Name/Template are
    // reread from the input afterwards.
    ThornEntitySnap commonSnapshot;
    commonSnapshot.Type = snap->Type;
    commonSnapshot.Flags = snap->Flags;
    commonSnapshot.Pos = snap->Pos;
    commonSnapshot.Orient = snap->Orient;
    commonSnapshot.Name = snap->Name;
    commonSnapshot.TemplateName = snap->TemplateName;
    commonSnapshot.LtGrp = snap->LtGrp;
    commonSnapshot.SrtGrp = snap->SrtGrp;
    commonSnapshot.UsrFlg = snap->UsrFlg;
    PackEntitySnapCommon(&m_Snap, commonSnapshot);
    if (m_DescriptorOwnerType != THORN_ENTITY_SOUND)
    {
        m_Snap.Name = AssignEntityName(snap->Name);
        m_Snap.TemplateName = AssignEntityTemplate(snap->TemplateName);
    }
    InnerApplyDesc(snap);
}

void CThornEntity::InnerApplyDesc(const ThornEntitySnap* snapIn)
{
    // Retail per-type versions: FUN_06f41c50 / FUN_06f41fe0 / FUN_06f42410 /
    // FUN_06f42a10 / FUN_06f43590. The common descriptor was already copied
    // by ApplyDesc; this is the type-specific tail.
    // With a parent Csys bound, the incoming world pose is first converted
    // into the parent frame in place (parent inverse, then math +0x28
    // Transform for Pos and +0x20 MulMatrix for Orient); the GENRESULTs are
    // not tested.
    if (m_ParentCsys != nullptr)
    {
        Transform inv;
        InvertEventParentCsys(&inv, m_ParentCsys);
        CI3DMathEngine* math = AcquireSceneEventMathEngine();
        Vector localPos;
        SceneMathTransform(math, &localPos, &inv, &m_Snap.Pos);
        CopyPoseWordsForward(&m_Snap.Pos, &localPos);
        Matrix localOrient;
        SceneMathMulMatrix(math, &localOrient, &inv.rotation, &m_Snap.Orient);
        CopyPoseWordsForward(&m_Snap.Orient, &localOrient);
    }

    // Every per-type ApplyDesc ends with FUN_06f40c40 / FUN_06f40c60: a plain
    // copy of the m_Snap pose into entity +0x38 / +0x44, no control publish
    // (FUN_06f40900 / FUN_06f40ab0 are called by the constructors only).
    // m_LoadPos/m_LoadOrient are what IScriptEngine slots 10/11 report.
    CopyPoseWordsForward(&m_LoadPos, &m_Snap.Pos);
    CopyPoseWordsForward(&m_LoadOrient, &m_Snap.Orient);

    if (m_DescriptorOwnerType == THORN_ENTITY_PSYS &&
        (snapIn->Flags & THORN_ENTITY_FLAG_REFERENCE) == 0 && snapIn->Type == THORN_ENTITY_PSYS)
        m_Snap.PsysSparam = snapIn->PsysSparam;

    if ((m_DescriptorOwnerType == THORN_ENTITY_SCENE || m_DescriptorOwnerType == THORN_ENTITY_SUB_SCENE) &&
        (snapIn->Flags & THORN_ENTITY_FLAG_REFERENCE) == 0 && snapIn->Type == THORN_ENTITY_SCENE)
    {
        for (int index = 0; index < 15; ++index)
        {
            unsigned int word;
            word = snapIn->SceneBlob[index];
            m_Snap.SceneBlob[index] = word;
        }
        ApplySceneBlob(m_Snap.SceneBlob, 0xFF);
    }

    if (m_DescriptorOwnerType == THORN_ENTITY_SOUND)
    {
        if ((snapIn->Flags & THORN_ENTITY_FLAG_REFERENCE) == 0 && snapIn->Type == THORN_ENTITY_SOUND)
            CopyPoseWordsForward(m_Snap.Audio, snapIn->Audio, 8);
        // Name/Template are read after the pose and tail.
        m_Snap.Name = AssignEntityName(snapIn->Name);
        m_Snap.TemplateName = AssignEntityTemplate(snapIn->TemplateName);
    }

    if (m_DescriptorOwnerType == THORN_ENTITY_MOTION_PATH &&
        (snapIn->Flags & THORN_ENTITY_FLAG_REFERENCE) == 0 && snapIn->Type == THORN_ENTITY_MOTION_PATH)
        ApplyMotionPathDesc(&snapIn->MotionPath);

    if (m_DescriptorOwnerType == THORN_ENTITY_LIGHT &&
        (snapIn->Flags & THORN_ENTITY_FLAG_REFERENCE) == 0 && snapIn->Type == THORN_ENTITY_LIGHT)
    {
        // Raw 36-word tail copy.
        for (int index = 0; index < 36; ++index)
        {
            unsigned int word;
            std::memcpy(&word, reinterpret_cast<const unsigned char*>(&snapIn->Light) +
                                   index * sizeof(word), sizeof(word));
            std::memcpy(reinterpret_cast<unsigned char*>(&m_Snap.Light) +
                            index * sizeof(word), &word, sizeof(word));
        }
    }

    if ((m_DescriptorOwnerType == THORN_ENTITY_COMPOUND || m_DescriptorOwnerType == THORN_ENTITY_DEFORMABLE) &&
        (snapIn->Flags & THORN_ENTITY_FLAG_REFERENCE) == 0 &&
        (snapIn->Type == THORN_ENTITY_COMPOUND || snapIn->Type == THORN_ENTITY_DEFORMABLE))
    {
        // Only the descriptor copy (FUN_06f40f80); FUN_06f40f90 sets the runtime value.
        m_Snap.FloorHeight = snapIn->FloorHeight;
    }

    if (m_DescriptorOwnerType != THORN_ENTITY_CAMERA && m_DescriptorOwnerType != THORN_ENTITY_MONITOR)
        return;

    // The input flags/type/tail are read only after the unlink.
    UnbindMonitorChildren();
    if ((snapIn->Flags & THORN_ENTITY_FLAG_REFERENCE) != 0 || snapIn->Type != THORN_ENTITY_CAMERA)
        return;

    // Raw stores in Near/Far/Fov/Aspect order.
    const int storeOrder[4] = {1, 2, 0, 3};
    for (int index = 0; index < 4; ++index)
    {
        const int field = storeOrder[index];
        unsigned int word;
        std::memcpy(&word, reinterpret_cast<const unsigned char*>(&snapIn->Camera) +
                           field * sizeof(word), sizeof(word));
        std::memcpy(reinterpret_cast<unsigned char*>(&m_Snap.Camera) +
                    field * sizeof(word), &word, sizeof(word));
    }
}

const Vector* CThornEntity::InnerGetPos()
{
    GetRelativePosition(&m_Snap.Pos);
    return &m_Snap.Pos;
}

const Matrix* CThornEntity::InnerGetOrient()
{
    GetRelativeOrientation(&m_Snap.Orient);
    return &m_Snap.Orient;
}

void CThornEntity::InnerSetPos(const Vector* pos)
{
    // FUN_06f40900 / LAB_06f49f00 (vtable +0x0c). CAMERA (FUN_06f41490): after
    // the store, a non-MONITOR fans out to the +0x88 list via child +0x0c.
    m_Snap.Pos = *pos;
    if (m_GeoControl != nullptr)
    {
        Vector world;
        world = *pos;
        if (m_ParentCsys != nullptr)
        {
            const ThornCsys* parent = m_ParentCsys;
            CI3DMathEngine* math = AcquireSceneEventMathEngine();
            Vector out;
            // The Genresult is not tested.
            SceneMathTransform(math, &out, parent, pos);
            world = out;
        }
        m_GeoControl->SetPosition(&world);
    }
    // Only CAMERA/MONITOR entities fan out (FUN_06f41490).
    if (!((m_DescriptorOwnerType == THORN_ENTITY_CAMERA || m_DescriptorOwnerType == THORN_ENTITY_MONITOR) &&
        m_Snap.Type != THORN_ENTITY_MONITOR))
        return;

    ThornMonitorLinkNode* node = m_MonitorLinks.Sentinel->Next;
    while (node != m_MonitorLinks.Sentinel)
    {
        node->Entity->InnerSetPos(pos);
        node = node->Next; // Read after the child callback.
    }
}

void CThornEntity::InnerSetOrient(const Matrix* orient)
{
    // FUN_06f40ab0 / LAB_06f49f20 (vtable +0x10). CAMERA (FUN_06f414d0): after
    // the store, fans out to the linked list via child +0x10; MONITOR nodes
    // are terminal. Forward raw copy one dword at a time (REP MOVSD in retail), defined for
    // overlap.
    for (int index = 0; index < 9; ++index)
        BitCopy((&m_Snap.Orient.e[0][0])[index], (&orient->e[0][0])[index]);
    if (m_GeoControl != nullptr)
    {
        Matrix world;
        world = *orient;
        if (m_ParentCsys != nullptr)
        {
            const ThornCsys* parent = m_ParentCsys;
            CI3DMathEngine* math = AcquireSceneEventMathEngine();
            Matrix out9;
            // The Genresult is not tested.
            SceneMathMulMatrix(math, &out9, &parent->rotation, orient);
            world = out9;
        }
        m_GeoControl->SetOrientation(&world);
    }
    // Only CAMERA/MONITOR entities fan out (FUN_06f414d0).
    if (!((m_DescriptorOwnerType == THORN_ENTITY_CAMERA || m_DescriptorOwnerType == THORN_ENTITY_MONITOR) &&
        m_Snap.Type != THORN_ENTITY_MONITOR))
        return;

    ThornMonitorLinkNode* node = m_MonitorLinks.Sentinel->Next;
    while (node != m_MonitorLinks.Sentinel)
    {
        node->Entity->InnerSetOrient(orient);
        node = node->Next; // Read after the child callback.
    }
}

void CThornEntity::CaptureAudioProps(float* out8)
{
    // Optional GET (result ignored), then a raw forward 8-word copy.
    ISoundControl* control = m_SoundControl;
    if (control != nullptr)
        control->GetAudioProps(m_Audio, -1);
    CopyPoseWordsForward(out8, m_Audio, 8);
}

void CThornEntity::InitializeSoundDefaults()
{
    // FUN_06f42210 descriptor defaults: dmin=1, dmax=1e9, integer cones=360.
    // The constructor copies them to the runtime cache after ApplyDesc.
    std::memset(m_Audio, 0, sizeof(m_Audio));
    m_AudioMask = 0;
    m_Audio[2] = 1.0f;
    m_Audio[3] = 1000000000.0f;
    const int defaultAinAout = 0x168;
    BitCopy(m_Audio[4], defaultAinAout); // integer cone angles in float slots
    BitCopy(m_Audio[5], defaultAinAout);
    std::memcpy(m_Snap.Audio, m_Audio, sizeof(m_Snap.Audio));
}

void CThornEntity::ReleaseLightControls()
{
    // FUN_06f41a20: +0x15c (ID3DLightControl), then +0x158 (ILightControl).
    ThornControlReleaseStage<ILightControl> lightTeardown(m_LightControl);
    ReleaseControl(m_D3DLightControl);
}

int CThornEntity::InnerBindControls(void* engineObj)
{
    // Keyed on the constructed type, even if slot 2 changed the descriptor Type.
    const int type = m_DescriptorOwnerType;
    m_BoundControlType = type;

    int result = -1;
    if (type == THORN_ENTITY_COMPOUND || type == THORN_ENTITY_DEFORMABLE)
    {
        BindQi(engineObj, Iids::g_CompoundControl, m_CompoundControl, result);
        BindQi(engineObj, Iids::g_IKControl, m_IkControl, result);
        BindQi(engineObj, Iids::g_GeoTransformControl, m_GeoControl, result);
        BindQi(engineObj, Iids::g_UserEventControl, m_UserEventControl, result);
        BindQi(engineObj, Iids::g_SubtitleControl, m_SubtitleControl, result);
    }
    else if (type == THORN_ENTITY_CAMERA || type == THORN_ENTITY_MONITOR)
    {
        // FUN_06f41700: Geo, Camera, UserEvent, Subtitle, in this order.
        BindQi(engineObj, Iids::g_GeoTransformControl, m_GeoControl, result);
        BindQi(engineObj, Iids::g_CameraControl, m_CameraControl, result);
        BindQi(engineObj, Iids::g_UserEventControl, m_UserEventControl, result);
        BindQi(engineObj, Iids::g_SubtitleControl, m_SubtitleControl, result);
    }
    else if (type == THORN_ENTITY_LIGHT)
    {
        BindQi(engineObj, Iids::g_GeoTransformControl, m_GeoControl, result);
        BindQi(engineObj, Iids::g_LightControl, m_LightControl, result);
        BindQi(engineObj, Iids::D3DLightControl, m_D3DLightControl, result);
        BindQi(engineObj, Iids::g_UserEventControl, m_UserEventControl, result);
    }
    else if (type == THORN_ENTITY_SOUND)
    {
        BindQi(engineObj, Iids::g_SoundControl, m_SoundControl, result);
        BindQi(engineObj, Iids::g_GeoTransformControl, m_GeoControl, result);
        BindQi(engineObj, Iids::g_UserEventControl, m_UserEventControl, result);
        BindQi(engineObj, Iids::g_SubtitleControl, m_SubtitleControl, result);
    }
    else if (type == THORN_ENTITY_MARKER || type == THORN_ENTITY_HARDPOINT)
    {
        BindQi(engineObj, Iids::g_GeoTransformControl, m_GeoControl, result);
        BindQi(engineObj, Iids::g_UserEventControl, m_UserEventControl, result);
    }
    else if (type == THORN_ENTITY_SCENE || type == THORN_ENTITY_SUB_SCENE)
    {
        // LAB_06f43230.
        BindQi(engineObj, Iids::g_GeoTransformControl, m_GeoControl, result);
        BindQi(engineObj, Iids::g_LightControl, m_LightControl, result);
        BindQi(engineObj, Iids::g_UserEventControl, m_UserEventControl, result);
        BindQi(engineObj, Iids::g_ScriptControl, m_ScriptControl, result);
        BindQi(engineObj, Iids::g_FogControl, m_FogControl, result);
        BindQi(engineObj, Iids::g_ReverbControl, m_ReverbControl, result);
        BindQi(engineObj, Iids::g_SubtitleControl, m_SubtitleControl, result);
        // A sentinel 6 axis (FUN_06f42d70) is replaced in descriptor and live blob alike.
        if (m_Snap.SceneBlob[6] == THORN_AXIS_UNSET)
        {
            m_Snap.SceneBlob[6] = THORN_AXIS_NEG_Z;
            m_LiveSceneBlob[6] = THORN_AXIS_NEG_Z;
        }
        if (m_Snap.SceneBlob[5] == THORN_AXIS_UNSET)
        {
            m_Snap.SceneBlob[5] = THORN_AXIS_Y;
            m_LiveSceneBlob[5] = THORN_AXIS_Y;
        }
    }
    else if (type == THORN_ENTITY_MOTION_PATH)
    {
        BindQi(engineObj, Iids::g_GeoTransformControl, m_GeoControl, result);
        BindQi(engineObj, Iids::g_MotionPath, m_MotionPath, result);
        BindQi(engineObj, Iids::g_UserEventControl, m_UserEventControl, result);
    }
    else if (type == THORN_ENTITY_PSYS)
    {
        // FUN_06f43730.
        BindQi(engineObj, Iids::g_GeoTransformControl, m_GeoControl, result);
        BindQi(engineObj, Iids::g_PSysControl, m_PsysControl, result);
        BindQi(engineObj, Iids::g_UserEventControl, m_UserEventControl, result);
    }
    else
    {
        BindQi(engineObj, Iids::g_GeoTransformControl, m_GeoControl, result);
        BindQi(engineObj, Iids::g_UserEventControl, m_UserEventControl, result);
    }

    m_Bound = (result == 0) ? 1 : 0;
    m_BindState = 2;
    return result;
}

void CThornEntity::ResetBindState()
{
    m_Bound = 0;
    m_BindState = 0;
}

void CThornEntity::BindSceneFrame(ThornCsys* parentCsys, unsigned int* upAxisSink,
                                  unsigned int* frontAxisSink)
{
    m_ParentCsys = parentCsys;
    m_UpAxisSink = upAxisSink;
    m_FrontAxisSink = frontAxisSink;
}

// The temporary key is destroyed before the end() test, as in retail.
char* CThornEntity::FindUserProp(const char* key)
{
    ThornUserProps::iterator prop;
    {
        const std::string keyOwner(key, std::strlen(key));
        prop = m_UserProps->find(keyOwner);
    }
    if (prop == m_UserProps->end())
        return nullptr;
    return prop->second.data();
}

// Value string, key string, pair copy, then a unique insert.
void CThornEntity::SetUserProp(const char* key, const char* value)
{
    ThornUserProps::iterator prop;
    {
        const std::string keyOwner(key, std::strlen(key));
        prop = m_UserProps->find(keyOwner);
    }
    if (prop != m_UserProps->end())
    {
        prop->second.assign(value, std::strlen(value));
        return;
    }
    const std::string valueOwner(value, std::strlen(value));
    const std::string keyOwner(key, std::strlen(key));
    const std::pair<std::string, std::string> property(keyOwner, valueOwner);
    m_UserProps->insert(property);
}

void CThornEntity::InnerUnbindControls()
{
    // Entity vtable +0x24; the release orders differ from the destructors'.
    // Keyed on the constructed type, even if ApplyDesc changed m_Snap.Type.
    const int type = m_DescriptorOwnerType;
    if (type == THORN_ENTITY_COMPOUND || type == THORN_ENTITY_DEFORMABLE)
    {
        // FUN_06f410a0: +0x10, +0xd0, +0xcc, +0x14, +0xd4.
        ReleaseControl(m_GeoControl);
        ReleaseControl(m_IkControl);
        ReleaseControl(m_CompoundControl);
        ReleaseControl(m_UserEventControl);
        ReleaseControl(m_SubtitleControl);
    }
    else if (type == THORN_ENTITY_CAMERA || type == THORN_ENTITY_MONITOR)
    {
        // FUN_06f417e0: child unlink, +0xe4, +0x10, +0x14, +0xe8.
        UnbindMonitorChildren();
        ReleaseControl(m_CameraControl);
        ReleaseControl(m_GeoControl);
        ReleaseControl(m_UserEventControl);
        ReleaseControl(m_SubtitleControl);
    }
    else if (type == THORN_ENTITY_LIGHT)
    {
        // FUN_06f41ed0: +0x158 before +0x15c, unlike the destructor (FUN_06f41a20).
        ReleaseControl(m_LightControl);
        ReleaseControl(m_D3DLightControl);
        ReleaseControl(m_GeoControl);
        ReleaseControl(m_UserEventControl);
    }
    else if (type == THORN_ENTITY_SOUND)
    {
        // FUN_06f42690: +0x10, +0xe8, +0x14, +0xec.
        ReleaseControl(m_GeoControl);
        ReleaseControl(m_SoundControl);
        ReleaseControl(m_UserEventControl);
        ReleaseControl(m_SubtitleControl);
    }
    else if (type == THORN_ENTITY_SCENE || type == THORN_ENTITY_SUB_SCENE)
    {
        ReleaseSceneBoundControls();
    }
    else if (type == THORN_ENTITY_MOTION_PATH)
    {
        ReleaseMotionPathControls();
    }
    else if (type == THORN_ENTITY_PSYS)
    {
        // FUN_06f437e0 (PSYS): +0x10, +0xcc, +0x14.
        ReleaseControl(m_GeoControl);
        ReleaseControl(m_PsysControl);
        ReleaseControl(m_UserEventControl);
    }
    else
    {
        // FUN_06f421e0: +0x10, +0x14.
        ReleaseControl(m_GeoControl);
        ReleaseControl(m_UserEventControl);
    }
    m_Bound = 0;
}

void CThornEntity::ReleaseDerivedControls()
{
    // Keyed on the constructed type. The common User/Geo controls are released
    // later, after the common data teardown.
    const int type = m_DescriptorOwnerType;
    if (type == THORN_ENTITY_COMPOUND || type == THORN_ENTITY_DEFORMABLE)
    {
        // Each field is read only when its stage runs.
        ThornControlReleaseStage<ICompoundControl> compoundTeardown(m_CompoundControl);
        ThornControlReleaseStage<IIKControl> ikTeardown(m_IkControl);
        ReleaseControl(m_SubtitleControl);
        return;
    }
    else if (type == THORN_ENTITY_LIGHT)
        ReleaseLightControls();
    else if (type == THORN_ENTITY_SOUND)
    {
        ThornControlReleaseStage<ISoundControl> soundTeardown(m_SoundControl);
        ReleaseControl(m_SubtitleControl);
    }
    else if (type == THORN_ENTITY_MOTION_PATH)
        ReleaseControl(m_MotionPath);
    m_Bound = 0;
}

void CThornEntity::ReleaseSceneBoundControls()
{
    // FUN_06f433c0: +0x10 Geo, +0x104 Light, +0x14 UserEvent,
    // +0x108 Script, +0x10c Fog, +0x114 Subtitle. Retail does not
    // release +0x110 Reverb on this unbind path; the scene destructor
    // releases it later through ReleaseDerivedControls().
    ReleaseControl(m_GeoControl);
    ReleaseControl(m_LightControl);
    ReleaseControl(m_UserEventControl);
    ReleaseControl(m_ScriptControl);
    ReleaseControl(m_FogControl);
    ReleaseControl(m_SubtitleControl);
    m_Bound = 0;
}

void CThornEntity::ReleaseMotionPathControls()
{
    // FUN_06f42c60: +0xd0 (IMotionPath), +0x10 (IGeo), +0x14 (IUserEvent);
    // retail order, not the reverse of the bind sequence.
    ReleaseControl(m_MotionPath);
    ReleaseControl(m_GeoControl);
    ReleaseControl(m_UserEventControl);
    m_Bound = 0;
}

void CThornEntity::BindMotionPathFromDescObject()
{
    // FUN_06f427d0, called by the MOTION_PATH constructor (FUN_06f426f0) with
    // the entity's own m_Snap.MotionPath pair (+0xc8). The +0xe4 pointer is a
    // second cache of the one +0xd4 string, set before any interface call;
    // null clears only the cache. Retail's self-assignment/allocation details
    // for it are unconfirmed.
    const char* source = m_Snap.MotionPath.PathType;
    m_MotionPathBoundType = source != nullptr ? AssignMotionPathType(source, true) : nullptr;
    // Release the old +0xe8, +0xe8 = +0xcc (AddRef), release +0xd0, then QI
    // "1.11_IMotionPath" from +0xe8 straight into +0xd0.
    if (m_MotionPathBoundObject != nullptr)
        m_MotionPathBoundObject->Release();
    // +0xcc is reread after the Release.
    m_MotionPathBoundObject = m_Snap.MotionPath.MotionPath;
    if (m_MotionPathBoundObject == nullptr)
        return;
    m_MotionPathBoundObject->AddRef();
    ReleaseControl(m_MotionPath);
    m_MotionPathBoundObject->QueryInterface(Iids::g_MotionPath,
                                          reinterpret_cast<void**>(&m_MotionPath));
}

// FUN_06f431d0(blob, mask): copy 15 dwords, mirror words 5/6 through the
// optional output pointers, and push the colour to the light control on
// mask bit 1.
void CThornEntity::ApplySceneBlob(const void* sceneBlob, unsigned char mask)
{
    const unsigned char* source = static_cast<const unsigned char*>(sceneBlob);
    for (int index = 0; index < 15; ++index)
    {
        unsigned int word;
        std::memcpy(&word, source + index * sizeof(word), sizeof(word));
        m_LiveSceneBlob[index] = word;
    }
    if (m_UpAxisSink != nullptr)
        *m_UpAxisSink = m_LiveSceneBlob[5];
    if (m_FrontAxisSink != nullptr)
        *m_FrontAxisSink = m_LiveSceneBlob[6];
    if (m_LightControl != nullptr && (mask & 1) != 0)
    {
        // +0x104 is ILightControl (from its QI); slot 3 reads RGB words 0..2.
        m_LightControl->SetColor(reinterpret_cast<int*>(m_LiveSceneBlob));
    }
}

// FUN_06f409a0: m_GeoControl GetPosition, then the inline parent inverse and
// TransformXform through the DAT_06f61e20 math engine.
void CThornEntity::GetRelativePosition(Vector* position)
{
    if (m_GeoControl == nullptr)
        return;
    m_GeoControl->GetPosition(position);
    if (m_ParentCsys == nullptr)
        return;

    const ThornCsys* parent = m_ParentCsys;
    Transform inv;
    InvertEventParentCsys(&inv, parent, EventInverseNegateOrder::POSITION);
    CI3DMathEngine* math = AcquireSceneEventMathEngine();
    Vector result;
    SceneMathTransform(math, &result, &inv, position);
    *position = result;
}

// FUN_06f40b30: m_GeoControl GetOrientation, then the inline parent inverse
// and MulMatrix through DAT_06f61e20. Retail still computes the inverse
// translation although only the rotation is used. The Genresult is not tested.
void CThornEntity::GetRelativeOrientation(Matrix* orientation)
{
    if (m_GeoControl == nullptr)
        return;
    m_GeoControl->GetOrientation(orientation);
    if (m_ParentCsys == nullptr)
        return;

    const ThornCsys* parent = m_ParentCsys;
    Transform inv;
    InvertEventParentCsys(&inv, parent, EventInverseNegateOrder::ORIENTATION);
    CI3DMathEngine* math = AcquireSceneEventMathEngine();
    Matrix result;
    SceneMathMulMatrix(math, &result, &inv.rotation, orientation);
    *orientation = result;
}

// FUN_06f423a0: copy 8 dwords -> entity+0xf0, SET slot 9.
void CThornEntity::ApplyAudioProps(const float* props8)
{
    // The control is read before the copy.
    ISoundControl* control = m_SoundControl;
    CopyPoseWordsForward(m_Audio, props8, 8);
    if (control != nullptr)
        control->SetAudioProps(m_Audio, -1);
}

// FUN_06f41540 (thiscall, RET 4).
void CThornEntity::ApplyCameraProps(const float* fovNearFarAspect)
{
    // Raw writes in near/far/fov/aspect order (as retail), before the SETs.
    const int storeOrder[4] = {1, 2, 0, 3};
    for (int index = 0; index < 4; ++index)
    {
        const int field = storeOrder[index];
        BitCopy(m_CameraRuntimeProps[field], fovNearFarAspect[field]);
    }
    if (m_CameraControl != nullptr)
    {
        // Every argument and receiver is reread after the preceding callback.
        m_CameraControl->SetFov(&m_CameraRuntimeProps[0]);
        m_CameraControl->SetAspect(&m_CameraRuntimeProps[3]);
        m_CameraControl->SetNear(&m_CameraRuntimeProps[1]);
        m_CameraControl->SetFar(&m_CameraRuntimeProps[2]);
    }
    if (m_Snap.Type == THORN_ENTITY_MONITOR)
        return;

    ThornMonitorLinkNode* node = m_MonitorLinks.Sentinel->Next;
    while (node != m_MonitorLinks.Sentinel)
    {
        node->Entity->ApplyCameraProps(m_CameraRuntimeProps);
        // Next is read after the child callback, not before.
        node = node->Next;
    }
}

// FUN_06f41660: erase the first link to Other.
unsigned char CThornEntity::RemoveMonitorLink(CThornEntity* other)
{
    ThornMonitorLinkNode* sentinel = m_MonitorLinks.Sentinel;
    ThornMonitorLinkNode* node = sentinel->Next;
    while (node != sentinel)
    {
        if (node->Entity == other)
        {
            m_MonitorLinks.Erase(node);
            return 1;
        }
        node = node->Next;
    }
    return 0;
}

// FUN_06f416b0 (thiscall).
unsigned char CThornEntity::UnbindMonitorChildren()
{
    ThornMonitorLinkNode* node = m_MonitorLinks.Sentinel->Next;
    while (node != m_MonitorLinks.Sentinel)
    {
        node->Entity->RemoveMonitorLink(this);
        // Next is read after the reciprocal removal. Retail continues at SavedNext->Next
        // (06f416ef), so it skips every other link (wrapping through the sentinel); the port
        // continues at SavedNext and unbinds every link. A self-link frees Node in the
        // reciprocal removal, in retail as here.
        ThornMonitorLinkNode* savedNext = node->Next;
        m_MonitorLinks.Erase(node);
        node = savedNext;
    }
    return 1; // Also for an empty list.
}

// FUN_06f43140(mask): IFogControl from packed +0x138. Bits 1 / 0xA / 0x70 / 4.
void CThornEntity::ApplySceneFog(unsigned char mask)
{
    if (m_FogControl == nullptr)
        return;
    const unsigned char* fogBytes = reinterpret_cast<const unsigned char*>(&m_LiveSceneBlob[7]);
    if ((mask & THORN_FOG_BIT_ON) != 0)
        m_FogControl->SetOn(fogBytes[0]);
    if ((mask & (THORN_FOG_BIT_TABLE | THORN_FOG_BIT_MODE)) != 0)
        m_FogControl->SetTableMode(fogBytes[1], m_LiveSceneBlob[11]);
    if ((mask & (THORN_FOG_BIT_START | THORN_FOG_BIT_END | THORN_FOG_BIT_DENSITY)) != 0)
    {
        float rangeValues[3];
        std::memcpy(rangeValues, &m_LiveSceneBlob[12], sizeof(rangeValues));
        m_FogControl->SetRangeValue(&rangeValues[0], &rangeValues[1], &rangeValues[2]);
    }
    if ((mask & THORN_FOG_BIT_COLOR) != 0)
    {
        // The packed block's int colour, not a float copy.
        m_FogControl->SetColor(reinterpret_cast<const int*>(&m_LiveSceneBlob[8]));
    }
}

// FUN_06f43560: descriptor +0xc8 is untouched; +0xd0 is runtime state.
// Retail loads the value once with FLD and stores it with FST/FSTP
// (docs/deviations.md, "Float copies through the x87 stack are plain
// assignments").
void CThornEntity::ApplyPsysSparam(const float* value)
{
    const float argument = *value;
    m_PsysRuntimeSparam = argument;
    // Retail reads the control after it stores the runtime float.
    IPSysControl* control = m_PsysControl;
    if (control != nullptr)
    {
        // Slot 6.
        control->SetSparam(argument);
    }
}

// FUN_06f415f0: append Other unless already linked; returns 1 if added.
unsigned char CThornEntity::AddMonitorLink(CThornEntity* other)
{
    ThornMonitorLinkNode* sentinel = m_MonitorLinks.Sentinel;
    ThornMonitorLinkNode* node = sentinel->Next;
    while (node != sentinel)
    {
        if (node->Entity == other)
            return 0;
        node = node->Next;
    }
    ThornMonitorLinkNode* previous = sentinel->Previous;
    node = new ThornMonitorLinkNode;
    node->Next = sentinel;
    // A null tail falls back to Node itself.
    if (previous == nullptr)
        previous = node;
    node->Previous = previous;
    sentinel->Previous = node;
    previous->Next = node;
    node->Entity = other;
    ++m_MonitorLinks.Count;
    return 1;
}
