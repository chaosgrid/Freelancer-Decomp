// The Thorn entity class: the light-entity defaults and publishing helpers, the monitor-link list
// (FThornMonitorLinks) and the entity itself with its user properties, hardpoint resolution and
// pose and property updates.
//
// FThornEntity and FThornMonitorLinks are declared in ThornScene.h. Helpers shared with the event
// and scene code are in ThornSceneInternal.h.
//
// Retail: Thorn.dll, the entity class of Src\THORN\Thorn.cpp.

#include "ThornScene.h"
#include "readfile.h"
#include "ThornControlCalls.h"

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

namespace
{

    void WriteRetailFloat(unsigned char* Blob, unsigned int Offset, float Value)
    {
        std::memcpy(Blob + Offset, &Value, sizeof(Value));
    }

    void WriteRetailInt(unsigned char* Blob, unsigned int Offset, int Value)
    {
        std::memcpy(Blob + Offset, &Value, sizeof(Value));
    }

    // The cleanup thunks 06f4a910 / 06f4a930 / 06f4a950: release a non-null interface and
    // clear the slot.
    template <class TControl>
    void ReleaseControl(TControl*& Control)
    {
        IDAComponent* const AsComponent = Control;
        if (AsComponent != nullptr)
            AsComponent->Release();
        Control = nullptr;
    }

    template <class TControl>
    class FThornControlReleaseStage
    {
    public:
        explicit FThornControlReleaseStage(TControl*& InControl) : Control(InControl) {}
        ~FThornControlReleaseStage() noexcept(false) { ReleaseControl(Control); }
        FThornControlReleaseStage(const FThornControlReleaseStage&) = delete;
        FThornControlReleaseStage& operator=(const FThornControlReleaseStage&) = delete;
    private:
        TControl*& Control;
    };

    void CopyMotionPathBytesForward(char* Destination, const char* Source, std::size_t Length)
    {
        std::size_t Offset = 0;
        for (; Offset + sizeof(unsigned int) <= Length; Offset += sizeof(unsigned int))
        {
            unsigned int Word;
            std::memcpy(&Word, Source + Offset, sizeof(Word));
            std::memcpy(Destination + Offset, &Word, sizeof(Word));
        }
        for (; Offset < Length; ++Offset)
            Destination[Offset] = Source[Offset];
    }

    // Port-side string owner; retail used a VC6 std::string with a shared-buffer header.
    const char* AssignMotionPathType(FThornEntity* Entity, const char* Source, bool bConstructionCopy)
    {
        static const char Empty[] = "";
        const std::size_t Length = std::strlen(Source);
        if (Length > 0xfffffffdu)
            throw std::length_error("Thorn descriptor string too long");
        if (Length == 0)
        {
            delete[] Entity->PathType;
            Entity->PathType = nullptr;
            Entity->PathTypeCapacity = 0;
            return Empty;
        }
        // Retail reuses sufficient capacity only while it is <= 31.
        if (Entity->PathTypeCapacity < Length ||
            (!bConstructionCopy && Entity->PathTypeCapacity > 31))
        {
            std::unique_ptr<char[]> AliasedData;
            const UINT_PTR SourceAddress = reinterpret_cast<UINT_PTR>(Source);
            const UINT_PTR DataAddress = reinterpret_cast<UINT_PTR>(Entity->PathType);
            if (Entity->PathType != nullptr && SourceAddress >= DataAddress &&
                SourceAddress - DataAddress <= Entity->PathTypeCapacity)
                AliasedData.reset(Entity->PathType);
            else
                delete[] Entity->PathType;
            Entity->PathType = nullptr;
            Entity->PathTypeCapacity = 0;
            // An aliased source stays alive until copied (retail read freed bytes).
            const std::size_t Capacity = Length | std::size_t(31);
            char* Replacement = new char[Capacity + 1];
            CopyMotionPathBytesForward(Replacement, Source, Length);
            Replacement[Length] = 0;
            Entity->PathType = Replacement;
            Entity->PathTypeCapacity = Capacity;
        }
        else
        {
            CopyMotionPathBytesForward(Entity->PathType, Source, Length);
            Entity->PathType[Length] = 0;
        }
        return Entity->PathType;
    }

    void ApplyMotionPathDesc(FThornEntity* Entity, const FThornMotionPathDesc* Desc)
    {
        // Retail has one string owner (+0xd4) and a separate descriptor pointer
        // (+0xc8). A null input clears only the pointer, keeping the owner.
        const char* Source = Desc->PathType;
        if (Source != nullptr)
        {
            Entity->Snap.MotionPath.PathType = AssignMotionPathType(Entity, Source, false);
        }
        else
            Entity->Snap.MotionPath.PathType = nullptr;

        // Desc may alias the entity's own packet, so Desc->MotionPath is reread
        // after the Release, as retail does.
        if (Entity->Snap.MotionPath.MotionPath != nullptr)
            Entity->Snap.MotionPath.MotionPath->Release();
        Entity->Snap.MotionPath.MotionPath = Desc->MotionPath;
        if (Entity->Snap.MotionPath.MotionPath != nullptr)
            Entity->Snap.MotionPath.MotionPath->AddRef();
    }
}


void ThornInitLightEntityDefaults(FThornLightProps* Props)
{
    // FUN_06f41840: runs the retail initialization on a raw-offset buffer,
    // then copies the values into the port-side record.
    static const unsigned int kOneBits = 0x3f800000;
    if (Props == nullptr)
        return;

    unsigned char Retail[0xd4];
    std::memset(Retail, 0, sizeof(Retail));
    WriteRetailFloat(Retail, 0x5c, 1000.0f);
    WriteRetailFloat(Retail, 0x60, 180.0f);
    WriteRetailInt(Retail, 0x64, 1);
    WriteRetailFloat(Retail, 0x58, 1.0f);
    WriteRetailFloat(Retail, 0x68, 0.0f);
    WriteRetailInt(Retail, 0x44, 0xff);
    WriteRetailInt(Retail, 0x48, 0xff);
    WriteRetailInt(Retail, 0x4c, 0xff);
    WriteRetailInt(Retail, 0x6c, 2);
    WriteRetailFloat(Retail, 0x70, 1.0f);
    WriteRetailFloat(Retail, 0x74, 1.0f);
    WriteRetailFloat(Retail, 0x78, 1.0f);
    WriteRetailFloat(Retail, 0x7c, 1.0f);
    WriteRetailFloat(Retail, 0xb8, 1000.0f);
    WriteRetailFloat(Retail, 0xbc, 1.0f);
    WriteRetailFloat(Retail, 0xc0, 0.0f);
    WriteRetailFloat(Retail, 0xc4, 0.0f);
    WriteRetailFloat(Retail, 0xc8, 0.0001f);
    WriteRetailInt(Retail, 0xcc, 0x4020d97c);
    WriteRetailInt(Retail, 0xd0, 0x40490fdb);

    std::memset(Props, 0, sizeof(*Props));
    Props->Color[0] = ReadRetailInt(Retail, 0x44);
    Props->Color[1] = ReadRetailInt(Retail, 0x48);
    Props->Color[2] = ReadRetailInt(Retail, 0x4c);
    Props->Direction.x = ReadRetailFloat(Retail, 0x50);
    Props->Direction.y = ReadRetailFloat(Retail, 0x54);
    Props->Direction.z = ReadRetailFloat(Retail, 0x58);
    Props->RangeTemp = ReadRetailFloat(Retail, 0x5c);
    Props->CutoffTemp = ReadRetailFloat(Retail, 0x60);
    Props->On = ReadRetailInt(Retail, 0x64);
    Props->Infinite = ReadRetailInt(Retail, 0x68);
    Props->Type = ReadRetailInt(Retail, 0x6c);
    Props->Diffuse[0] = ReadRetailFloat(Retail, 0x70);
    Props->Diffuse[1] = ReadRetailFloat(Retail, 0x74);
    Props->Diffuse[2] = ReadRetailFloat(Retail, 0x78);
    Props->Diffuse[3] = ReadRetailFloat(Retail, 0x7c);
    Props->Range = ReadRetailFloat(Retail, 0xb8);
    std::memcpy(&Props->Unused1e, &kOneBits, sizeof(Props->Unused1e));
    Props->Atten[0] = ReadRetailFloat(Retail, 0xc0);
    Props->Atten[1] = ReadRetailFloat(Retail, 0xc4);
    Props->Atten[2] = ReadRetailFloat(Retail, 0xc8);
    Props->Theta = ReadRetailFloat(Retail, 0xcc);
    Props->Cutoff = ReadRetailFloat(Retail, 0xcc + 4);
}

void ThornConvertCompactLight(FThornLightProps* Blob)
{
    ConvertCompactLight(Blob);
}

void ThornCopyLightPropsToEntity(FThornEntity* Entity, const FThornLightProps* Props)
{
    if (Entity == nullptr || Props == nullptr)
        return;
    // The retail loader (FUN_06f28a60 case 5) fills the entity's +0x160 blob;
    // LightEntityDescriptor mirrors it so the START_LIGHT_PROP_ANIM capture can
    // seed from it.
    std::memcpy(&Entity->LightEntityDescriptor, Props, sizeof(Entity->LightEntityDescriptor));
    UnpackEntityLightProps(Entity, Props);
}

static void InitializeLightEntityPortState(FThornEntity* Entity)
{
    if (Entity == nullptr)
        return;
    FThornLightProps Defaults;
    ThornInitLightEntityDefaults(&Defaults);
    // FUN_06f41840 writes these defaults into the +0x160 blob itself.
    std::memcpy(&Entity->LightEntityDescriptor, &Defaults, sizeof(Entity->LightEntityDescriptor));
    UnpackEntityLightProps(Entity, &Defaults);
    Entity->LightRuntimeState[0] = 0;
    Entity->LightRuntimeState[1] = 0;
    Entity->bLightStateInitialized = 1;
}

void ThornPublishEntityDescTail(FThornEntity* Entity)
{
    // Retail's loader builds each entity's descriptor, tail included, and the type's
    // constructor copies it into the entity (LIGHT keeps it at +0x84, LAB_06f4a110);
    // IScriptEngine slots 8 / 9 hand that copy out. The port's Lua loader writes the
    // native fields instead, so the descriptor tail (thorn_iface.h FThornEntitySnap)
    // is filled from them here, once per loaded entity.
    if (Entity == nullptr)
        return;
    const int Type = Entity->Snap.Type;
    Entity->DescriptorOwnerType = Type;
    if (Type == kThornEntityCamera || Type == kThornEntityMonitor)
        ApplyCameraProps(Entity, &Entity->Snap.Fovh);
    if (Type == kThornEntityCompound || Type == kThornEntityDeformable)
        Entity->Snap.FloorHeight = Entity->FloorHeight;
    else if (Type == kThornEntityLight)
    {
        // A reference entity (flag 1) gets the defaults, not the parsed fields.
        if ((Entity->Snap.Flags & kThornEntityFlagReference) != 0)
        {
            ThornInitLightEntityDefaults(&Entity->Snap.Light);
            ThornCopyLightPropsToEntity(Entity, &Entity->Snap.Light);
        }
        else
            std::memcpy(&Entity->Snap.Light, &Entity->LightEntityDescriptor, sizeof(Entity->Snap.Light));
    }
    else if (Type == kThornEntitySound)
    {
        // All eight words, even for reference entities; the constructor
        // (IScriptEngine slot 35) applies the reference gate later.
        std::memcpy(Entity->Snap.Audio, Entity->Audio, sizeof(Entity->Snap.Audio));
    }
    else if (Type == kThornEntityScene || Type == kThornEntitySubScene)
    {
        if (Type == kThornEntityScene && (Entity->Snap.Flags & kThornEntityFlagReference) == 0)
            std::memcpy(Entity->Snap.SceneBlob, Entity->LiveSceneBlob, sizeof(Entity->Snap.SceneBlob));
        else
        {
            std::memset(Entity->Snap.SceneBlob, 0, sizeof(Entity->Snap.SceneBlob));
            Entity->Snap.SceneBlob[5] = 6;
            Entity->Snap.SceneBlob[6] = 6;
        }
        ApplySceneBlob(Entity, Entity->Snap.SceneBlob, 0xFF);
    }
    else if (Type == kThornEntityMotionPath)
    {
        if ((Entity->Snap.Flags & kThornEntityFlagReference) == 0)
        {
            Entity->Snap.MotionPath.PathType = Entity->PathType;
            Entity->Snap.MotionPath.MotionPath = Entity->ParsedMotionPathDescObject;
        }
        else
            Entity->Snap.MotionPath = {nullptr, nullptr};
    }
    else if (Type == kThornEntityPsys && (Entity->Snap.Flags & kThornEntityFlagReference) != 0)
        std::memset(&Entity->Snap.PsysSparam, 0, sizeof(Entity->Snap.PsysSparam));
}


FThornMonitorLinks::FThornMonitorLinks()
    : Sentinel(&InactiveSentinel), Count(0)
{
    Sentinel->Next = Sentinel;
    Sentinel->Previous = Sentinel;
    Sentinel->Entity = nullptr;
}

FThornMonitorLinks::~FThornMonitorLinks()
{
    Reset();
}

void FThornMonitorLinks::Initialize()
{
    // Allocated only after common entity construction (FUN_06f41144 area).
    OwnedSentinel.reset(new FThornMonitorLinkNode);
    Sentinel = OwnedSentinel.get();
    Sentinel->Next = Sentinel;
    Sentinel->Previous = Sentinel;
    Sentinel->Entity = nullptr;
    Count = 0;
}

void FThornMonitorLinks::Reset()
{
    Clear();
    OwnedSentinel.reset();
    Sentinel = &InactiveSentinel;
    Sentinel->Next = Sentinel;
    Sentinel->Previous = Sentinel;
    Sentinel->Entity = nullptr;
    Count = 0;
}

void FThornMonitorLinks::Erase(FThornMonitorLinkNode* Node)
{
    Node->Previous->Next = Node->Next;
    Node->Next->Previous = Node->Previous;
    delete Node;
    --Count;
}

void FThornMonitorLinks::Clear()
{
    FThornMonitorLinkNode* Node = Sentinel->Next;
    while (Node != Sentinel)
    {
        FThornMonitorLinkNode* Next = Node->Next;
        Erase(Node);
        Node = Next;
    }
}

// FUN_06f3fcc0: unsigned minimum length, _memicmp, then length tie-break.
bool FThornUserPropLess::operator()(const std::string& Left, const std::string& Right) const
{
    const size_t Length = Left.size() < Right.size() ? Left.size() : Right.size();
    const int Comparison = _memicmp(Left.data(), Right.data(), Length);
    if (Comparison != 0)
        return Comparison < 0;
    return Left.size() < Right.size();
}

FThornEntity::FThornEntity()
    : NameStorage(std::in_place), TemplateStorage(std::in_place), UserProps(std::in_place)
{
    std::memset(&Snap, 0, sizeof(FThornEntity) - offsetof(FThornEntity, Snap));
    bMotionPathDescriptorOwner = false;
    bMotionPathConstructionComplete = false;
    IdentityOrient(&Snap.Orient);
    Snap.Fovh = 60.0f;
    Snap.NearPlane = 0.1f;
    Snap.FarPlane = 100000.0f;
    Snap.Aspect = 4.0f / 3.0f;
    BoundControlType = -1;
    InitializeLightEntityPortState(this);
}

// Construction completes before LAB_06f3a3f0 binds or publishes the entity.
FThornEntity::FThornEntity(int Type, const FThornEntitySnap* Desc, FThornScene* OwnerScene)
    : FThornEntity()
{
    DescriptorOwnerType = Type;
    // Common construction reads strings before the original descriptor pose.
    AssignEntityName(Desc->Name);
    AssignEntityTemplate(Desc->TemplateName);
    std::memcpy(&LoadPos, &Desc->Pos, sizeof(LoadPos));
    std::memcpy(&LoadOrient, &Desc->Orient, sizeof(LoadOrient));
    if (Type == kThornEntityCompound || Type == kThornEntityDeformable)
        Snap.FloorHeight = 0.0f;
    else if (Type == kThornEntityCamera || Type == kThornEntityMonitor)
    {
        MonitorLinks.Initialize();
        Snap.Fovh = 60.0f;
        Snap.NearPlane = 0.1f;
        Snap.FarPlane = 100000.0f;
        Snap.Aspect = 4.0f / 3.0f;
    }
    else if (Type == kThornEntityLight)
        ThornInitLightEntityDefaults(&Snap.Light);
    else if (Type == kThornEntitySound)
        InitializeSoundDefaults();
    else if (Type == kThornEntityScene || Type == kThornEntitySubScene)
    {
        std::memset(Snap.SceneBlob, 0, sizeof(Snap.SceneBlob));
        Snap.SceneBlob[5] = 6;
        Snap.SceneBlob[6] = 6;
    }
    else if (Type == kThornEntityMotionPath)
    {
        Snap.MotionPath = {nullptr, nullptr};
        bMotionPathDescriptorOwner = true;
    }
    else if (Type == kThornEntityPsys)
        Snap.PsysSparam = 0.0f;
    OwnerScene->ApplyEntitySnap(this, Desc);
    if (Type == kThornEntityCompound || Type == kThornEntityDeformable)
    {
        // The typed constructors replay floor and pose after ApplyDesc.
        std::memcpy(&FloorHeight, &Snap.FloorHeight, sizeof(FloorHeight));
        InnerSetPos(&LoadPos);
        InnerSetOrient(&LoadOrient);
    }
    else if (Type == kThornEntityCamera || Type == kThornEntityMonitor)
    {
        ApplyCameraProps(this, &Snap.Fovh);
        InnerSetPos(&LoadPos);
        InnerSetOrient(&LoadOrient);
    }
    else if (Type == kThornEntityLight)
    {
        ApplyEntityLightRuntimeProps(this, &Snap.Light);
        InnerSetPos(&LoadPos);
        InnerSetOrient(&LoadOrient);
    }
    else if (Type == kThornEntityMarker || Type == kThornEntityHardpoint)
    {
        InnerSetPos(&LoadPos);
        InnerSetOrient(&LoadOrient);
    }
    else if (Type == kThornEntitySound)
    {
        ApplyAudioProps(this, Snap.Audio);
        InnerSetPos(&LoadPos);
        InnerSetOrient(&LoadOrient);
    }
    else if (Type == kThornEntityScene || Type == kThornEntitySubScene)
    {
        ApplySceneBlob(this, Snap.SceneBlob, 0xFF);
        InnerSetPos(&LoadPos);
        InnerSetOrient(&LoadOrient);
    }
    else if (Type == kThornEntityPsys)
    {
        InnerSetPos(&LoadPos);
        InnerSetOrient(&LoadOrient);
    }
    // The MOTION_PATH constructor FUN_06f426f0 follows its ApplyDesc with
    // FUN_06f427d0; the update slot (LAB_06f38bd0) only re-applies the
    // descriptor, so this binding belongs to construction alone.
    if (Type == kThornEntityMotionPath)
    {
        BindMotionPathFromDescObject();
        InnerSetPos(&LoadPos);
        InnerSetOrient(&LoadOrient);
        bMotionPathConstructionComplete = true;
    }
}

FThornEntity::~FThornEntity() noexcept(false)
{
    struct FCommonTeardownStage
    {
        FThornEntity* Entity;
        ~FCommonTeardownStage() noexcept(false) { Entity->ReleaseCommonEntityState(); }
    };
    FCommonTeardownStage CommonTeardown{this};
    // Retail's typed destructors release their specialized controls before
    // the common entity destructor. MOTION_PATH (FUN_06f42cb0) releases +0xe8
    // (bound path object) and +0xcc (descriptor's path object) before the
    // path-type string and +0xd0.
    if (bMotionPathDescriptorOwner)
    {
        FThornControlReleaseStage<IMotionPath> RuntimeTeardown(MotionPath);
        struct FPathTypeTeardownStage
        {
            FThornEntity* Entity;
            ~FPathTypeTeardownStage()
            {
                delete[] Entity->PathType;
                Entity->PathType = nullptr;
                Entity->PathTypeCapacity = 0;
            }
        };
        FPathTypeTeardownStage PathTypeTeardown{this};
        // Each pointer is read after the preceding Release. A constructor
        // (FUN_06f426f0) unwind has only the string/runtime/common stages.
        if (bMotionPathConstructionComplete)
        {
            if (MotionPathBoundObject != nullptr)
                MotionPathBoundObject->Release();
            if (Snap.MotionPath.MotionPath != nullptr)
                Snap.MotionPath.MotionPath->Release();
        }
        // The stages above free the string, then +0xd0, even if a Release throws.
    }
    else
        ReleaseControl(MotionPathBoundObject);
    ReleaseControl(ParsedMotionPathDescObject);
    const bool bCameraOwner = DescriptorOwnerType == kThornEntityCamera ||
                              DescriptorOwnerType == kThornEntityMonitor;
    const bool bPsysOwner = DescriptorOwnerType == kThornEntityPsys;
    const bool bSceneOwner = DescriptorOwnerType == kThornEntityScene ||
                             DescriptorOwnerType == kThornEntitySubScene;
    if (bSceneOwner)
    {
        FThornControlReleaseStage<ILightControl> LightTeardown(LightControl);
        FThornControlReleaseStage<IScriptControl> ScriptTeardown(ScriptControl);
        FThornControlReleaseStage<IFogControl> FogTeardown(FogControl);
        FThornControlReleaseStage<IReverbControl> ReverbTeardown(ReverbControl);
        ReleaseControl(SubtitleControl);
    }
    else if (bPsysOwner)
    {
        // FUN_06f434f0 adds only +0xcc; the common base frees strings and
        // UserProps before +0x14/+0x10.
        ReleaseControl(PsysControl);
    }
    else if (bCameraOwner)
    {
        // FUN_06f41210, unlike Detach (FUN_06f417e0): no reciprocal
        // UnbindMonitorChildren, and +0xe8 is released before +0xe4.
        struct FMonitorTeardownStage
        {
            FThornMonitorLinks& Links;
            ~FMonitorTeardownStage() { Links.Reset(); }
        };
        FMonitorTeardownStage MonitorTeardown{MonitorLinks};
        FThornControlReleaseStage<ICameraControl> CameraTeardown(CameraControl);
        ReleaseControl(SubtitleControl);
    }
    else
        ReleaseDerivedControls();
    // Deletes each node without touching the linked entity.
    MonitorLinks.Clear();

}

void FThornEntity::ReleaseCommonEntityState()
{
    // FUN_06f405e0 (common entity destructor): frees the ref-counted strings
    // and the UserProps tree, then releases the two bound controls.
    UserProps.reset();
    TemplateStorage.reset();
    NameStorage.reset();
    delete[] PathType;
    PathType = nullptr;
    delete[] PathData;
    PathData = nullptr;
    // User is released before Geo.
    {
        // Geo is read when this stage runs, also when the User Release throws.
        FThornControlReleaseStage<IGeoTransformControl> GeoTeardown(GeoControl);
        ReleaseControl(UserEventControl);
    }
    // Borrowed (+0x4); not deleted.
    ParentCsys = nullptr;
}

char* FThornEntity::AssignEntityName(const char* Source)
{
    if (Source == nullptr)
        return nullptr;
    const std::size_t Length = std::strlen(Source);
    const std::size_t SnapshotSize = (Length + 4u) & ~std::size_t(3u);
    char* Snapshot = static_cast<char*>(_alloca(SnapshotSize));
    std::memcpy(Snapshot, Source, Length + 1u);
    NameStorage->assign(Snapshot, Length);
    return NameStorage->data();
}

char* FThornEntity::AssignEntityTemplate(const char* Source)
{
    if (Source == nullptr)
        return nullptr;
    const std::size_t Length = std::strlen(Source);
    const std::size_t SnapshotSize = (Length + 4u) & ~std::size_t(3u);
    char* Snapshot = static_cast<char*>(_alloca(SnapshotSize));
    std::memcpy(Snapshot, Source, Length + 1u);
    TemplateStorage->assign(Snapshot, Length);
    return TemplateStorage->data();
}

void FThornEntity::InnerUnused1()
{
}

void FThornEntity::InnerApplyDesc(const FThornEntitySnap* SnapIn)
{
    // Retail per-type versions: FUN_06f41c50 / FUN_06f41fe0 / FUN_06f42410 /
    // FUN_06f42a10 / FUN_06f43590. The common descriptor was already copied
    // by FThornScene::ApplyEntitySnap; this is the type-specific tail.
    // With a parent Csys bound, the incoming world pose is first converted
    // into the parent frame in place (parent inverse, then math +0x28
    // Transform for Pos and +0x20 MulMatrix for Orient); the GENRESULTs are
    // not tested.
    if (ParentCsys != nullptr)
    {
        Transform Inv;
        InvertEventParentCsys(&Inv, ParentCsys);
        I3DMathEngine* Math = AcquireSceneEventMathEngine();
        Vector LocalPos;
        SceneMathTransform(Math, &LocalPos, &Inv, &Snap.Pos);
        CopyPoseWordsForward(&Snap.Pos, &LocalPos);
        Matrix LocalOrient;
        SceneMathMulMatrix(Math, &LocalOrient, &Inv.Rotation, &Snap.Orient);
        CopyPoseWordsForward(&Snap.Orient, &LocalOrient);
    }

    // Every per-type ApplyDesc ends with FUN_06f40c40 / FUN_06f40c60: a plain
    // copy of the Snap pose into entity +0x38 / +0x44, no control publish
    // (FUN_06f40900 / FUN_06f40ab0 are called by the constructors only).
    // LoadPos/LoadOrient are what IScriptEngine slots 10/11 report.
    CopyPoseWordsForward(&LoadPos, &Snap.Pos);
    CopyPoseWordsForward(&LoadOrient, &Snap.Orient);

    if (DescriptorOwnerType == kThornEntityPsys &&
        (SnapIn->Flags & kThornEntityFlagReference) == 0 && SnapIn->Type == kThornEntityPsys)
        std::memcpy(&Snap.PsysSparam, &SnapIn->PsysSparam, sizeof(Snap.PsysSparam));

    if ((DescriptorOwnerType == kThornEntityScene || DescriptorOwnerType == kThornEntitySubScene) &&
        (SnapIn->Flags & kThornEntityFlagReference) == 0 && SnapIn->Type == kThornEntityScene)
    {
        for (int Index = 0; Index < 15; ++Index)
        {
            unsigned int Word;
            std::memcpy(&Word, &SnapIn->SceneBlob[Index], sizeof(Word));
            std::memcpy(&Snap.SceneBlob[Index], &Word, sizeof(Word));
        }
        ApplySceneBlob(this, Snap.SceneBlob, 0xFF);
    }

    if (DescriptorOwnerType == kThornEntitySound)
    {
        if ((SnapIn->Flags & kThornEntityFlagReference) == 0 && SnapIn->Type == kThornEntitySound)
            CopyPoseWordsForward(Snap.Audio, SnapIn->Audio, 8);
        // Name/Template are read after the pose and tail.
        Snap.Name = AssignEntityName(SnapIn->Name);
        Snap.TemplateName = AssignEntityTemplate(SnapIn->TemplateName);
    }

    if (DescriptorOwnerType == kThornEntityMotionPath &&
        (SnapIn->Flags & kThornEntityFlagReference) == 0 && SnapIn->Type == kThornEntityMotionPath)
        ApplyMotionPathDesc(this, &SnapIn->MotionPath);

    if (DescriptorOwnerType == kThornEntityLight &&
        (SnapIn->Flags & kThornEntityFlagReference) == 0 && SnapIn->Type == kThornEntityLight)
    {
        // Raw 36-word tail copy.
        for (int Index = 0; Index < 36; ++Index)
        {
            unsigned int Word;
            std::memcpy(&Word, reinterpret_cast<const unsigned char*>(&SnapIn->Light) +
                                   Index * sizeof(Word), sizeof(Word));
            std::memcpy(reinterpret_cast<unsigned char*>(&Snap.Light) +
                            Index * sizeof(Word), &Word, sizeof(Word));
        }
    }

    if ((DescriptorOwnerType == kThornEntityCompound || DescriptorOwnerType == kThornEntityDeformable) &&
        (SnapIn->Flags & kThornEntityFlagReference) == 0 &&
        (SnapIn->Type == kThornEntityCompound || SnapIn->Type == kThornEntityDeformable))
    {
        // Only the descriptor copy (FUN_06f40f80); FUN_06f40f90 sets the runtime value.
        std::memcpy(&Snap.FloorHeight, &SnapIn->FloorHeight, sizeof(Snap.FloorHeight));
    }

    if (DescriptorOwnerType != kThornEntityCamera && DescriptorOwnerType != kThornEntityMonitor)
        return;

    // The input flags/type/tail are read only after the unlink.
    UnbindMonitorChildren(this);
    if ((SnapIn->Flags & kThornEntityFlagReference) != 0 || SnapIn->Type != kThornEntityCamera)
        return;

    // Raw stores in Near/Far/Fov/Aspect order.
    const int StoreOrder[4] = {1, 2, 0, 3};
    for (int Index = 0; Index < 4; ++Index)
    {
        const int Field = StoreOrder[Index];
        unsigned int Word;
        std::memcpy(&Word, reinterpret_cast<const unsigned char*>(&SnapIn->Fovh) +
                           Field * sizeof(Word), sizeof(Word));
        std::memcpy(reinterpret_cast<unsigned char*>(&Snap.Fovh) +
                    Field * sizeof(Word), &Word, sizeof(Word));
    }
}

Vector* FThornEntity::InnerGetPos()
{
    GetRetailRelativePosition(this, &Snap.Pos);
    return &Snap.Pos;
}

Matrix* FThornEntity::InnerGetOrient()
{
    GetRetailRelativeOrientation(this, &Snap.Orient);
    return &Snap.Orient;
}

void FThornEntity::InnerSetPos(const Vector* Pos)
{
    // FUN_06f40900 / LAB_06f49f00 (vtable +0x0c). CAMERA (FUN_06f41490): after
    // the store, a non-MONITOR fans out to the +0x88 list via child +0x0c.
    for (int Index = 0; Index < 3; ++Index)
    {
        unsigned int Word;
        std::memcpy(&Word, &Pos->x + Index, sizeof(Word));
        std::memcpy(&Snap.Pos.x + Index, &Word, sizeof(Word));
    }
    if (GeoControl != nullptr)
    {
        Vector World;
        std::memcpy(&World, Pos, sizeof(World));
        if (ParentCsys != nullptr)
        {
            const FThornCsys* Parent = ParentCsys;
            I3DMathEngine* Math = AcquireSceneEventMathEngine();
            Vector Out;
            // The GENRESULT is not tested.
            SceneMathTransform(Math, &Out, Parent, Pos);
            std::memcpy(&World, &Out, sizeof(World));
        }
        GeoControl->SetPosition(&World);
    }
    // Only CAMERA/MONITOR entities fan out (FUN_06f41490).
    if ((DescriptorOwnerType == kThornEntityCamera || DescriptorOwnerType == kThornEntityMonitor) &&
        Snap.Type != kThornEntityMonitor)
    {
        FThornMonitorLinkNode* Node = MonitorLinks.Sentinel->Next;
        while (Node != MonitorLinks.Sentinel)
        {
            Node->Entity->InnerSetPos(Pos);
            Node = Node->Next; // Read after the child callback.
        }
    }
}

void FThornEntity::InnerSetOrient(const Matrix* Orient)
{
    // FUN_06f40ab0 / LAB_06f49f20 (vtable +0x10). CAMERA (FUN_06f414d0): after
    // the store, fans out to the linked list via child +0x10; MONITOR nodes
    // are terminal. Forward word copy (REP MOVSD), defined for overlap.
    for (int Index = 0; Index < 9; ++Index)
    {
        unsigned int Word;
        std::memcpy(&Word, &Orient->E[0][0] + Index, sizeof(Word));
        std::memcpy(&Snap.Orient.E[0][0] + Index, &Word, sizeof(Word));
    }
    if (GeoControl != nullptr)
    {
        Matrix World;
        std::memcpy(&World, Orient, sizeof(World));
        if (ParentCsys != nullptr)
        {
            const FThornCsys* Parent = ParentCsys;
            I3DMathEngine* Math = AcquireSceneEventMathEngine();
            Matrix Out9;
            // The GENRESULT is not tested.
            SceneMathMulMatrix(Math, &Out9, &Parent->Rotation, Orient);
            std::memcpy(&World, &Out9, sizeof(World));
        }
        GeoControl->SetOrientation(&World);
    }
    // Only CAMERA/MONITOR entities fan out (FUN_06f414d0).
    if ((DescriptorOwnerType == kThornEntityCamera || DescriptorOwnerType == kThornEntityMonitor) &&
        Snap.Type != kThornEntityMonitor)
    {
        FThornMonitorLinkNode* Node = MonitorLinks.Sentinel->Next;
        while (Node != MonitorLinks.Sentinel)
        {
            Node->Entity->InnerSetOrient(Orient);
            Node = Node->Next; // Read after the child callback.
        }
    }
}

void FThornEntity::CaptureAudioProps(float* Out8)
{
    // Optional GET (result ignored), then a raw forward 8-word copy.
    ISoundControl* Control = SoundControl;
    if (Control != nullptr)
        Control->GetAudioProps(Audio, -1);
    CopyPoseWordsForward(Out8, Audio, 8);
}

void FThornEntity::InitializeSoundDefaults()
{
    // FUN_06f42210 descriptor defaults: dmin=1, dmax=1e9, integer cones=360.
    // The constructor copies them to the runtime cache after ApplyDesc.
    std::memset(Audio, 0, sizeof(Audio));
    AudioMask = 0;
    Audio[2] = 1.0f;
    Audio[3] = 1000000000.0f;
    const int DefaultAinAout = 0x168;
    std::memcpy(&Audio[4], &DefaultAinAout, sizeof(DefaultAinAout));
    std::memcpy(&Audio[5], &DefaultAinAout, sizeof(DefaultAinAout));
    std::memcpy(Snap.Audio, Audio, sizeof(Snap.Audio));
}

void FThornEntity::ReleaseLightControls()
{
    // FUN_06f41a20: +0x15c (ID3DLightControl), then +0x158 (ILightControl).
    FThornControlReleaseStage<ILightControl> LightTeardown(LightControl);
    ReleaseControl(D3dLightControl);
}

void FThornEntity::InnerUnbindControls()
{
    // Entity vtable +0x24; the release orders differ from the destructors'.
    // Keyed on the constructed type, even if ApplyDesc changed Snap.Type.
    const int Type = DescriptorOwnerType;
    if (Type == kThornEntityCompound || Type == kThornEntityDeformable)
    {
        // FUN_06f410a0: +0x10, +0xd0, +0xcc, +0x14, +0xd4.
        ReleaseControl(GeoControl);
        ReleaseControl(IkControl);
        ReleaseControl(CompoundControl);
        ReleaseControl(UserEventControl);
        ReleaseControl(SubtitleControl);
    }
    else if (Type == kThornEntityCamera || Type == kThornEntityMonitor)
    {
        // FUN_06f417e0: child unlink, +0xe4, +0x10, +0x14, +0xe8.
        UnbindMonitorChildren(this);
        ReleaseControl(CameraControl);
        ReleaseControl(GeoControl);
        ReleaseControl(UserEventControl);
        ReleaseControl(SubtitleControl);
    }
    else if (Type == kThornEntityLight)
    {
        // FUN_06f41ed0: +0x158 before +0x15c, unlike the destructor (FUN_06f41a20).
        ReleaseControl(LightControl);
        ReleaseControl(D3dLightControl);
        ReleaseControl(GeoControl);
        ReleaseControl(UserEventControl);
    }
    else if (Type == kThornEntitySound)
    {
        // FUN_06f42690: +0x10, +0xe8, +0x14, +0xec.
        ReleaseControl(GeoControl);
        ReleaseControl(SoundControl);
        ReleaseControl(UserEventControl);
        ReleaseControl(SubtitleControl);
    }
    else if (Type == kThornEntityScene || Type == kThornEntitySubScene)
    {
        ReleaseSceneBoundControls();
    }
    else if (Type == kThornEntityMotionPath)
    {
        ReleaseMotionPathControls();
    }
    else if (Type == kThornEntityPsys)
    {
        // FUN_06f437e0 (PSYS): +0x10, +0xcc, +0x14.
        ReleaseControl(GeoControl);
        ReleaseControl(PsysControl);
        ReleaseControl(UserEventControl);
    }
    else
    {
        // FUN_06f421e0: +0x10, +0x14.
        ReleaseControl(GeoControl);
        ReleaseControl(UserEventControl);
    }
    bBound = 0;
}

void FThornEntity::ReleaseDerivedControls()
{
    // Keyed on the constructed type. The common User/Geo controls are released
    // later, after the common data teardown.
    const int Type = DescriptorOwnerType;
    if (Type == kThornEntityCompound || Type == kThornEntityDeformable)
    {
        // Each field is read only when its stage runs.
        FThornControlReleaseStage<ICompoundControl> CompoundTeardown(CompoundControl);
        FThornControlReleaseStage<IIKControl> IkTeardown(IkControl);
        ReleaseControl(SubtitleControl);
        return;
    }
    else if (Type == kThornEntityLight)
        ReleaseLightControls();
    else if (Type == kThornEntitySound)
    {
        FThornControlReleaseStage<ISoundControl> SoundTeardown(SoundControl);
        ReleaseControl(SubtitleControl);
    }
    else if (Type == kThornEntityMotionPath)
        ReleaseControl(MotionPath);
    bBound = 0;
}

void FThornEntity::ReleaseSceneBoundControls()
{
    // FUN_06f433c0: +0x10 Geo, +0x104 Light, +0x14 UserEvent,
    // +0x108 Script, +0x10c Fog, +0x114 Subtitle. Retail does not
    // release +0x110 Reverb on this unbind path; the scene destructor
    // releases it later through ReleaseDerivedControls().
    ReleaseControl(GeoControl);
    ReleaseControl(LightControl);
    ReleaseControl(UserEventControl);
    ReleaseControl(ScriptControl);
    ReleaseControl(FogControl);
    ReleaseControl(SubtitleControl);
    bBound = 0;
}

void FThornEntity::ReleaseMotionPathControls()
{
    // FUN_06f42c60: +0xd0 (IMotionPath), +0x10 (IGeo), +0x14 (IUserEvent);
    // retail order, not the reverse of the bind sequence.
    ReleaseControl(MotionPath);
    ReleaseControl(GeoControl);
    ReleaseControl(UserEventControl);
    bBound = 0;
}

void FThornEntity::BindMotionPathFromDescObject()
{
    // FUN_06f427d0, called by the MOTION_PATH constructor (FUN_06f426f0) with
    // the entity's own Snap.MotionPath pair (+0xc8). The +0xe4 pointer is a
    // second cache of the one +0xd4 string, set before any interface call;
    // null clears only the cache. Retail's self-assignment/allocation details
    // for it are unconfirmed.
    const char* Source = Snap.MotionPath.PathType;
    MotionPathBoundType = Source != nullptr ? AssignMotionPathType(this, Source, true) : nullptr;
    // Release the old +0xe8, +0xe8 = +0xcc (AddRef), release +0xd0, then QI
    // "1.11_IMotionPath" from +0xe8 straight into +0xd0.
    if (MotionPathBoundObject != nullptr)
        MotionPathBoundObject->Release();
    // +0xcc is reread after the Release.
    MotionPathBoundObject = Snap.MotionPath.MotionPath;
    if (MotionPathBoundObject == nullptr)
        return;
    MotionPathBoundObject->AddRef();
    ReleaseControl(MotionPath);
    MotionPathBoundObject->QueryInterface(Iids::MotionPath,
                                          reinterpret_cast<void**>(&MotionPath));
}
