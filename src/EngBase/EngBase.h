// Internal declarations of the engine and animation core: the Engine, Animation, Hardpoint and
// ChannelArchetype components, the archetype and instance tree, scripts, typed channels, the
// mixer nodes and playbacks.
//
// Interface methods are __stdcall (this on the stack); the C helpers are __cdecl. The public
// interfaces (IEngine, IAnimation2, IChannel, IHardpoint) are in src/include/engine/engbase.h.
//
// Retail: EngBase.dll.

#pragma once

#include "dacom.h"
#include "luaprofile.h"
#include "engine/engbase.h"
#include "x86math.h"

#include <cstddef>
#include <list>
#include <map>
#include <set>
#include <string>
#include <vector>

static const GENRESULT GR_E_FAIL = (GENRESULT)0x80004005;

static const char* const G_NameEngine = "Engine";
static const char* const G_NameAnimation = "Animation";
static const char* const G_NameHardpoint = "Hardpoint";
static const char* const G_NameChannelArchetype = "ChannelArchetype";
static const char* const G_NameSearchPath = "SearchPath";
static const char* const G_NameFileSystem = "FileSystem";
static const char* const G_NameHardpointsFolder = "Hardpoints";
static const char* const G_NameCmpnd = "Cmpnd";
static const char* const G_NameRoot = "Root";
static const char* const G_NamePartStar = "Part*";
static const char* const G_NameCons = "Cons";
static const char* const G_NameStar = "*";
static const char* const G_NameFix = "Fix";
static const char* const G_NamePris = "Pris";
static const char* const G_NameRev = "Rev";
static const char* const G_NameCyl = "Cyl";
static const char* const G_NameSphere = "Sphere";
static const char* const G_NameTrans = "Trans";
static const char* const G_NameLoose = "Loose";
static const char* const G_NamePosition = "Position";
static const char* const G_NameOrientation = "Orientation";
static const char* const G_NameAxis = "Axis";
static const char* const G_NameMin = "Min";
static const char* const G_NameMax = "Max";
static const char* const G_NameFixed = "Fixed";
static const char* const G_NameRevolute = "Revolute";
static const char* const G_NamePrismatic = "Prismatic";
static const char* const G_NameObjectName = "Object name";
static const char* const G_NameFileName = "File name";
static const char* const G_Name3DMathEngine = "3DMathEngine";
static const char* const G_NameScript = "Script";
static const char* const G_NameParentDot = "..";
static const char* const G_NameFrames = "Frames";
static const char* const G_NameChannel = "Channel";
static const char* const G_NameHeader = "Header";
// .data:0662a308: the implementation name ChannelArchetype::Load puts at +8 of its FileSystem
// open descriptor.
static const char* const G_NameDos = "DOS";
static const char* const G_NameJointMap = "Joint map";
static const char* const G_NameObjectMap = "Object map";
static const char* const G_NameEventMap = "Event map";
static const char* const G_NameParentName = "Parent name";
static const char* const G_NameChildName = "Child name";
static const char* const G_NameRootHeight = "Root height";

// ChannelArchetype Header flags (LAB_0661d8d0 stride).
static const unsigned long G_ChannelFlagScalar = 0x1;
static const unsigned long G_ChannelFlagPosition = 0x2;
static const unsigned long G_ChannelFlagQuat = 0x4;
static const unsigned long G_ChannelFlagScalarOnly = 0x8;
static const unsigned long G_ChannelFlagZeroPos = 0x10;
static const unsigned long G_ChannelFlagIdentQuat = 0x20;
static const unsigned long G_ChannelFlagCompQuat3 = 0x40;
static const unsigned long G_ChannelFlagCompAxis = 0x80;
static const unsigned long G_ChannelFlagCompQuat4 = 0x100;
static const unsigned long G_ChannelCompressMask = 0x1F0;
static const unsigned long G_MixKindScalar = 1;
static const unsigned long G_MixKindVec3 = 3;
static const unsigned long G_MixKindQuat = 4;
static const unsigned long G_MixKindPosQuat = 7;
// FTypedChannel::GetType() / the creation switch of NewTypedChannelWithOwner: scalar, vector,
// quaternion, position + orientation, and the bare base class (no sampled value).
static const unsigned long G_TypedTypeScalar = 1;
static const unsigned long G_TypedTypeVector = 2;
static const unsigned long G_TypedTypeQuat = 4;
static const unsigned long G_TypedTypePosQuat = 6;
static const unsigned long G_TypedTypeBase = 8;
// FAnimBindOut::Kind / FTypedChannel::Kind: what the channel is bound to.
static const unsigned long G_BindKindJoint = 0;
static const unsigned long G_BindKindObject = 1;
static const unsigned long G_BindKindRoot = 2;
// FTypedChannel::LoopFlags (header[1]): bit 1 loop, bit 2 ping-pong; the mixer reads bits 3..5
// as the axis of a pose blend that survives (FMixerStack::Evaluate) and bit 7 on attach.
static const unsigned long G_LoopFlagLoop = 0x2;
static const unsigned long G_LoopFlagPingPong = 0x4;
static const unsigned long G_LoopFlagPoseAxisX = 0x8;
static const unsigned long G_LoopFlagPoseAxisY = 0x10;
static const unsigned long G_LoopFlagPoseAxisZ = 0x20;
static const unsigned long G_LoopFlagKeepOutgoing = 0x80;
// FTypedChannel::PlayState bit 0: the channel is playing (IChannel::Play sets it, StopGraph
// and the mixer pass clear it).
static const unsigned long G_PlayStatePlaying = 0x1;
// IChannel::Play flags: bit 0 plays backwards (the remaining bits become LoopFlags).
static const unsigned long G_PlayFlagReverse = 0x1;
// FTypedChannel::Collect's Mode: sample the first key time (T0) and / or the last (T1)
// themselves as well as the keys between them.
static const unsigned long G_CollectIncludeStart = 0x1;
static const unsigned long G_CollectIncludeEnd = 0x2;
static const float G_ShortToUnit = 3.051851e-05f;
static const unsigned long G_MixerTypeLeaf = 0;
static const unsigned long G_MixerTypeBlend = 1;
static const unsigned long G_MixerTypeOverlay = 2;
static const unsigned long G_MixerFlagKeep = 0x1;
static const unsigned long G_MixerFlagPose = 0x2;
static const unsigned long G_ChannelPlayFlag = 0x1;
static const unsigned long G_ChannelBlendFlag = 0x2;
static const unsigned long G_ChannelHoldFlag = 0x4;

// FUN_06616c10: the first playback id IAnimation2::PlayScript hands out.
static const unsigned long G_AnimFirstPlaybackId = 0xED;

static const unsigned long G_EngineInstanceSize = 0xEC;
static const unsigned long G_TransformObjectSize = 0x48;
static const unsigned long G_InstanceFlagOwnedTransform = 2;
static const unsigned long G_AggDescSizeMath = 0xC;

static const unsigned long G_PriorityEngine = 0x40000000;
static const unsigned long G_PriorityAnimation = 0x40000000;
static const unsigned long G_PriorityHardpoint = 0x80000000;
static const unsigned long G_PriorityChannelArchetype = 0x80000000;

static const unsigned long G_AggDescSizeEngine = 0x8;
static const unsigned long G_AggDescSizeSearchPath = 0x8;
static const unsigned long G_AggDescSizeChannelArchetype = 0x8;
static const unsigned long G_AggDescSizeAnimation = 0x18;
static const unsigned long G_AggDescSizeHardpoint = 0x18;

static const unsigned long G_EngineObjectSize = 0x64;
static const unsigned long G_AnimationObjectSize = 0x60;
static const unsigned long G_HardpointObjectSize = 0x44;
static const unsigned long G_ChannelArchetypeObjectSize = 0x20;

struct FAggDesc8
{
    unsigned long Size;
    const char* Name;
};

// Built on the stack by load_engine_components; read by the factories FUN_0661a750 / FUN_06627c40.
struct FAggDesc18
{
    unsigned long Size;
    const char* Name;
    IDAComponent* Inner;
    IDAComponent** Outer;
    const char* Value;
    void* SystemContainer;
};

struct FDacomFactory : IComponentFactory
{
    unsigned long RefCount;
    const char* Name;

    GENRESULT DACOM_API QueryInterface(const char* Iid, void** Out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
};

// One factory per component, each with its own four-slot table: slots 0-2 FDacomFactory's,
// slot 3 the component's CreateInstance (defined beside the component it creates).
struct FEngineFactory : FDacomFactory
{
    GENRESULT DACOM_API CreateInstance(AGGDESC* Desc, void** Out) override; // LAB_06625380 (EngBaseEngine.cpp)
};

struct FAnimationFactory : FDacomFactory
{
    GENRESULT DACOM_API CreateInstance(AGGDESC* Desc, void** Out) override; // FUN_0661a750 (EngBaseAnimComponent.cpp)
};

struct FHardpointFactory : FDacomFactory
{
    GENRESULT DACOM_API CreateInstance(AGGDESC* Desc, void** Out) override; // FUN_06627c40 (EngBaseHardPoint.cpp)
};

struct FChannelArchetypeFactory : FDacomFactory
{
    GENRESULT DACOM_API CreateInstance(AGGDESC* Desc, void** Out) override; // LAB_0661e800 (EngBaseChannelArch.cpp)
};

// Nondelegating inner unknowns own the aggregate lifetime.
struct FAnimationObject;
struct FHardpointObject;
struct FEngineObject;

struct FAnimationInner : IDAComponent
{
    unsigned long RefCount;      // +0x04
    FAnimationObject* Object;    // +0x08

    GENRESULT DACOM_API QueryInterface(const char* Iid, void** Out) override;  // LAB_0661a880
    unsigned long DACOM_API AddRef() override;                                 // LAB_06627ef0
    unsigned long DACOM_API Release() override;                                // LAB_0661a940
};

struct FHardpointInner : IDAComponent
{
    unsigned long RefCount;      // +0x04
    FHardpointObject* Object;    // +0x08

    GENRESULT DACOM_API QueryInterface(const char* Iid, void** Out) override;  // LAB_06627e30
    unsigned long DACOM_API AddRef() override;                                 // LAB_06627ef0
    unsigned long DACOM_API Release() override;                                // LAB_06627f00
};

// Node 0x3C of a circular list with a sentinel.
struct FEngineChildNode
{
    FEngineChildNode* Next;
    FEngineChildNode* Prev;
    char Name[0x30];
    // +0x38: an inner unknown (component list) or an IEngineComponent facet (engine-component list).
    IDAComponent* Object;

    // FUN_066235d0. Defined in EngBaseEngine.cpp.
    void Insert(unsigned long* Count, const char* Name, IDAComponent* Object);
};

inline IEngineComponent* AsEngineComponent(IDAComponent* Object)
{
    return static_cast<IEngineComponent*>(Object);
}

// Caller name wrapper (create_compound / slot 12): Text @ +0, CRC @ +4. FUN_0661f8b0 reads +4.
using FArchetypeName = FEngineName;

// Compound child value; its archetype handle is managed by the engine.
struct FArchetypeChild
{
    char Name[0x40];
    unsigned long Crc;
    struct FArchetypeHandle* Handle;
};

// Handle +0x2C vector element, stride 0x64, appended by insert(end, 1, record) (FUN_066237a0).
// The payload starts with the joint type; the rest is remapped from the UTF record (not linear).
struct FConstraintRecord
{
    FArchetypeChild* ChildPart;
    FArchetypeChild* ParentPart;
    unsigned long Payload[G_EngineJointPayloadDwords];  // 0x17, engine/engbase.h
};

// Pooled archetype handle; destroy members before returning storage.
struct FArchetypeHandle
{
    std::string Name;                          // +0x00
    unsigned long Crc;                         // +0x10
    unsigned long RefCount;                    // +0x14
    std::vector<FArchetypeChild> Children;     // +0x18
    std::vector<FConstraintRecord> Constraints; // +0x28

    explicit FArchetypeHandle(const FArchetypeName* Source); // FUN_0661ea00

    // FUN_0661eab0. Defined in EngBaseEngine.cpp.
    unsigned long AddRef(FEngineObject* Engine);

    // FUN_0661eaf0. Defined in EngBaseEngine.cpp.
    unsigned long Release(FEngineObject* Engine);

    // FUN_0661eb30. Defined in EngBaseEngine.cpp.
    FArchetypeChild* FindChildByCrc(unsigned long Crc);
};

// Archetype handles indexed by name CRC.
typedef std::map<unsigned long, FArchetypeHandle*> FArchetypeMap;

// Cached blocks are uninitialized; the first word links free entries.
struct FEngBaseFreeList
{
    unsigned long ElementSize;
    void* FreeHead;
    long FreeLimit;
    long FreeCount;

    // FUN_06625bd0. Defined in EngBaseEngine.cpp.
    void* Alloc();

    // FUN_06625c00. Defined in EngBaseEngine.cpp.
    void Free(void* Element);

    // FUN_06625c40. Defined in EngBaseEngine.cpp.
    void Drain();
};

struct FEngineInstance;

// Root instances indexed by signed pointer keys.
typedef std::map<long, FEngineInstance*> FEngineInstanceMap;

// Owns a lowercase name and the hardpoint's 0x48-byte payload.
struct FHardpointRecord
{
    unsigned long Crc;
    char* Name;
    FHardpointData Data;

    FHardpointRecord(unsigned long InCrc, char const* InName);
    FHardpointRecord(FHardpointRecord const& Other);
    ~FHardpointRecord();
    FHardpointRecord& operator=(FHardpointRecord const& Other) = delete;
};

// Retail keeps one std::list of records per archetype handle, in a std::map keyed by the
// handle as a signed int (FUN_06612e70 compares signed; the dtor prints it with %d).
typedef std::list<FHardpointRecord> FHardpointList;
typedef std::map<long, FHardpointList> FHardpointMap;

// Engine-owned IEngineInstance; only InstanceFlags is initialized by the constructor.
struct FInstanceTransform : IEngineInstance
{
    FInstanceTransform() { InstanceFlags = 0; } // FUN_0661f310; every other member keeps the block's bytes

    void DACOM_API initialize_instance(long Inst) override;                            // LAB_0661f340
    void DACOM_API create_instance(long Inst) override;                                // LAB_06612160
    void DACOM_API destroy_instance(long Inst) override;                               // LAB_06612160
    void DACOM_API set_position(long Inst, Vector const& Pos) override;                // LAB_0661f380
    Vector const& DACOM_API get_position(long Inst) const override;                    // LAB_0661f3a0
    void DACOM_API set_orientation(long Inst, Matrix const& Orient) override;          // LAB_0661f3b0
    Matrix const& DACOM_API get_orientation(long Inst) const override;                 // LAB_0661f3d0
    void DACOM_API set_transform(long Inst, Transform const& NewXform) override;       // LAB_0661f3e0
    Transform const& DACOM_API get_transform(long Inst) const override;                // LAB_0661f3d0
    void DACOM_API get_centered_radius(long Inst, float* OutRadius,
                                       Vector* OutCenter) const override;              // LAB_0661f400
    void DACOM_API set_centered_radius(long Inst, float NewRadius,
                                       Vector const& NewCenter) override;              // LAB_0661f430
    void DACOM_API set_instance_flags(long Inst, unsigned long Flags) override;        // LAB_0661f460
    unsigned long DACOM_API get_instance_flags(long Inst) const override;              // LAB_0661f470
    bool DACOM_API joint_changed(long Inst) override;                                  // LAB_0661f320

    Transform Xform;             // +0x04
    float Radius;                // +0x34
    Vector Center;               // +0x38
    unsigned long InstanceFlags; // +0x44

    // FUN_0661f330. Defined in EngBaseEngine.cpp.
    void Free();
};

// FUN_0661eb80 / pool DAT_0662b158 size 0xEC.
// Parent list: +0x10 / +0x14 / +0x18; children +0x1C / +0x20 / +0x24 (FUN_0661ec90).
// Part record @ +0xE8 (FUN_06622860). 3x4 identity @ +0x2C.
struct FEngineInstance
{
    unsigned long Flags;
    IEngineInstance* Callbacks;      // +0x04: owned FInstanceTransform (flag 2) or a caller's
    FArchetypeHandle* Archetype;
    FArchetypeHandle* ParentArchetype;
    FEngineInstance* Parent;
    FEngineInstance* NextSibling;
    FEngineInstance* PrevSibling;
    FEngineInstance* FirstChild;
    FEngineInstance* LastChild;
    unsigned long ChildCount;
    void* UserData;
    Transform Matrix;
    // FUN_06625560 applies it to Matrix.
    FEngineJointBlock Relative;  // 0x17 dwords, engine/engbase.h
    float JointState[7];
    unsigned char bWorldDirty;
    unsigned char PadD5[3];
    float Extent;
    Vector ExtentVec;
    FArchetypeChild* PartChild;

    // FUN_0661ed40. Defined in EngBaseEngine.cpp.
    void TransformExtra(float* OutExtent, Vector* OutVec);

    // FUN_0661ec90. Defined in EngBaseEngine.cpp.
    unsigned char ConnectChild(FEngineInstance* Child, const unsigned long* Payload);

    // FUN_0661ed60. Defined in EngBaseEngine.cpp.
    unsigned char InvalidateExtentChain(unsigned char bFromThis);

    // FUN_0661ece0. Defined in EngBaseEngine.cpp.
    void SetExtentAndInvalidate(float Extent, const Vector* Vec, unsigned char bXform);

    // FUN_0661ec30. Defined in EngBaseEngine.cpp.
    unsigned char UnlinkChild(FEngineInstance* Node);

    // FUN_0661f250. Defined in EngBaseEngine.cpp.
    unsigned char ComposeWorld();

    // FUN_0661ed90. Defined in EngBaseEngine.cpp.
    void ComputeInstanceExtent(unsigned char bRecursive, float* OutExtent, Vector* OutVec);

    // FUN_0661eb80 (thiscall). Defined in EngBaseEngine.cpp.
    FEngineInstance* Init(FArchetypeHandle* Handle);
};

struct FAggDescC
{
    unsigned long Size;
    const char* Name;
    unsigned long Extra;
};

// Engine component lists, archetype map and root-instance cache.
struct FEngineObject : IEngine
{
    IDAComponent* SearchPath;                       // retail +0x04
    unsigned long InstanceLookupCount;              // retail +0x08
    unsigned long InstanceCacheHits;                // retail +0x0C
    FEngineInstanceMap Instances;                   // retail +0x10
    FEngineInstanceMap::iterator CachedInstance;    // retail +0x28
    unsigned char bInstanceCacheValid;              // retail +0x2C
    FArchetypeMap Archetypes;                       // retail +0x30
    unsigned char bInitialized;                     // retail +0x44
    FEngineChildNode* ComponentList;                // retail +0x4C (list +0x48)
    unsigned long ComponentCount;                   // retail +0x50
    FEngineChildNode* EngineComponentList;          // retail +0x58 (list +0x54)
    unsigned long EngineComponentCount;             // retail +0x5C
    unsigned long RefCount;                         // retail +0x60

    GENRESULT DACOM_API QueryInterface(const char* Iid, void** Out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
    GENRESULT DACOM_API LoadEngineComponents(IDAComponent* SystemContainer) override;
    unsigned long DACOM_API EnumerateEngineComponents(
        int(__cdecl* Callback)(const char*, void*)) override;
    GENRESULT DACOM_API NotifyEngineComponents(void* Arg) override;
    GENRESULT DACOM_API SetSearchPath(const char* Path) override;
    GENRESULT DACOM_API QuerySearchPath(char* Dest, unsigned long MaxChars) override;
    GENRESULT DACOM_API SetFilesystem(IDAComponent* NewPath) override;
    GENRESULT DACOM_API GetSearchPath(IDAComponent** Out) override;
    GENRESULT DACOM_API CreateFileSystem(const char* Path, IFileSystem** Out, IComponentFactory* Factory) override;
    ArchetypeIndex DACOM_API CreateCompoundArchetype(FEngineName* Name) override;
    ArchetypeIndex DACOM_API CreateArchetypeHandle(FEngineName* Name, IFileSystem* FileSystem) override; // LAB_06621150 (+0x30)
    ArchetypeIndex DACOM_API DuplicateArchetype(ArchetypeIndex ArchIn, FEngineName* Name) override;
    unsigned long DACOM_API AddRefHandle(ArchetypeIndex Handle) override;   // LAB_066213b0 (+0x38)
    unsigned long DACOM_API ReleaseHandle(ArchetypeIndex Handle) override;  // LAB_066213d0 (+0x3C)
    FEngineName* DACOM_API GetArchetypeName(FEngineName* Out, ArchetypeIndex Handle) override;
    ArchetypeIndex DACOM_API FindArchetype(FEngineName* Name) override;
    GENRESULT DACOM_API QueryEngineComponent(ArchetypeIndex Archetype, const char* Iid,
                                             void** Out) override;
    unsigned long DACOM_API IsCompoundArchetype(ArchetypeIndex Handle) override;
    GENRESULT DACOM_API EnumerateArchetypeConstraints(
        ArchetypeIndex Handle, int(__cdecl* Callback)(ArchetypeIndex, ArchetypeIndex, void*, void*),
        void* Context) override;
    GENRESULT DACOM_API EnumerateArchetypeChildren(
        ArchetypeIndex Handle, int(__cdecl* Callback)(ArchetypeIndex, ArchetypeIndex, int, void*),
        void* Context) override;
    InstanceIndex DACOM_API CreateInstanceFromName(FEngineName* Name, IFileSystem* FileSystem,
                                             IEngineInstance* Transform) override;
    InstanceIndex DACOM_API CreateInstance(ArchetypeIndex Handle, IEngineInstance* Transform) override; // FUN_06621630 (+0x5C)
    GENRESULT DACOM_API DestroyInstance(InstanceIndex Instance) override;
    ArchetypeIndex DACOM_API GetInstanceArchetype(InstanceIndex Instance) override;
    FEngineName* DACOM_API GetInstanceName(FEngineName* Out, InstanceIndex Instance) override;
    GENRESULT DACOM_API UpdateInstance(InstanceIndex Instance, unsigned long Flags, void* Arg) override;
    GENRESULT DACOM_API SetInstanceTransform(InstanceIndex Instance, IEngineInstance* Transform) override;
    GENRESULT DACOM_API GetInstanceTransformObject(InstanceIndex Instance, IEngineInstance** Out) override;
    GENRESULT DACOM_API QueryInstance(InstanceIndex Instance, const char* Iid, void** Out) override;
    GENRESULT DACOM_API SetInstanceUserData(InstanceIndex Instance, void* Value) override;
    void* DACOM_API GetInstanceUserData(InstanceIndex Instance) override;
    GENRESULT DACOM_API SetInstanceExtent(InstanceIndex Instance, unsigned long Flags, float Extent,
                                          const Vector* Vec) override;
    GENRESULT DACOM_API GetInstanceExtent(InstanceIndex Instance, unsigned long Flags, float* OutExtent,
                                          Vector* OutVec) override;
    void DACOM_API SetInstancePosition(InstanceIndex Instance, const Vector* Position) override;
    const Vector* DACOM_API GetInstancePosition(InstanceIndex Instance) override;
    void DACOM_API SetInstanceOrientation(InstanceIndex Instance, const Matrix* Orient) override;
    const Matrix* DACOM_API GetInstanceOrientation(InstanceIndex Instance) override;
    void DACOM_API SetInstanceMatrix(InstanceIndex Instance, const Transform* Matrix) override;
    const Transform* DACOM_API GetInstanceTransform(InstanceIndex Instance) override;
    // 06626ce0 (+0xA4), shared with NoOp43 and the hardpoint's UpdateInstance. TODO: original
    // operation purpose.
    GENRESULT DACOM_API NoOp41(void* A, void* B) override;
    float* DACOM_API GetIdentityMatrix(void* Unused) override;      // LAB_06621c30 (+0xA8)
    // 06626ce0 (+0xAC). TODO: original operation purpose.
    GENRESULT DACOM_API NoOp43(void* A, void* B) override;
    float* DACOM_API GetIdentityMatrix2(void* Unused) override;     // LAB_06621c30 (+0xB0)
    void DACOM_API SetTransformUser(InstanceIndex Instance, unsigned long User) override;
    unsigned long DACOM_API GetTransformUser(InstanceIndex Instance) override;
    unsigned long DACOM_API CreateJoint(InstanceIndex Parent, InstanceIndex Child,
                                         const unsigned long* Payload) override;
    unsigned long DACOM_API DestroyJoint(InstanceIndex Parent, InstanceIndex Child) override;
    FEngineJointBlock* DACOM_API GetInstanceRelative(InstanceIndex Instance) override;
    unsigned long DACOM_API SetJointParams(InstanceIndex Instance, unsigned long Index,
                                            const float* Values) override;
    unsigned long DACOM_API GetJointParams(InstanceIndex Instance, unsigned long Index,
                                            float* Out) override;
    InstanceIndex DACOM_API FindMappedInstance(InstanceIndex Instance) override;
    InstanceIndex DACOM_API GetInstanceParent(InstanceIndex Instance) override;
    InstanceIndex DACOM_API GetRelatedInstance(InstanceIndex From, unsigned long Flags, InstanceIndex Cursor) override;
    InstanceIndex DACOM_API GetInstanceRoot(InstanceIndex Instance) override;
    void* DACOM_API FindArchetypeChild(ArchetypeIndex Handle, ArchetypeIndex ChildHandle) override;
    unsigned long DACOM_API RejectOperation(void* A, void* B) override; // TODO: original operation purpose.

    // FUN_0661f550. Defined in EngBaseEngine.cpp.
    void Construct();

    // FUN_0661f750. Defined in EngBaseEngine.cpp.
    void Destruct();

    // FUN_0661f8b0. Defined in EngBaseEngine.cpp.
    FArchetypeHandle* LookupArchetype(FArchetypeName* Name);

    // FUN_06621710. Defined in EngBaseEngine.cpp.
    void DestroyInstanceBody(FEngineInstance* Instance);

    // FUN_066201b0 (thiscall). Defined in EngBaseEngine.cpp.
    GENRESULT LinkCmpndPartHandle(const char* Name, IFileSystem* CmpndFs, unsigned long FindHandle,
                                  IFileSystem* ParentFs, FArchetypeChild* Child);

    // FUN_06620500 (thiscall). Defined in EngBaseEngine.cpp.
    GENRESULT ParseCmpndChildren(FArchetypeHandle* Handle, IFileSystem* CmpndFs, IFileSystem* ParentFs);

    // FUN_06622860 (thiscall). Defined in EngBaseEngine.cpp.
    FEngineInstance* CreateInstanceTree(FArchetypeHandle* Handle, IEngineInstance* Callbacks);

private:
    // FUN_06621ea0 (thiscall). Defined in EngBaseEngine.cpp.
    void UpdateInstanceTree(FEngineInstance* Instance, unsigned long Flags, void* Arg);

    // Steps the retail functions named on each definition inline (EngBaseEngine.cpp).
    void ReplaceSearchPath(IDAComponent* NewPath);
    void FanoutCreateArchetype(FArchetypeHandle* Handle, IFileSystem* FileSystem);
    void FanoutDuplicateArchetype(FArchetypeHandle* NewHandle, FArchetypeHandle* OldHandle);
    void FanoutUpdateInstance(FEngineInstance* Instance, void* Arg);
    FEngineInstance* CreateLeafInstance(FArchetypeHandle* Handle, IEngineInstance* Callbacks);
    void InsertRootInstance(FEngineInstance* Instance);
    void EraseRootInstance(FEngineInstance* Instance);
};

// Track copies retain the channel and duplicate names; destruction releases them.
struct FAnimTrack
{
    struct FChannelArchetypeObject* Channel = nullptr; // +0x00
    unsigned long ParentCrc = 0;                       // +0x04
    unsigned long ChildCrc = 0;                        // +0x08
    char* ParentName = nullptr;                        // +0x0C (malloc'd by FUN_06611290)
    char* ChildName = nullptr;                         // +0x10

    FAnimTrack() = default;
    FAnimTrack(const FAnimTrack& Other);    // FUN_06613210
    ~FAnimTrack();                          // FUN_066131d0
    FAnimTrack& operator=(const FAnimTrack&) = delete;

    // FUN_06611350. Defined in EngBaseAnim.cpp.
    void LoadChannelNode(IFileSystem* FileSystem);
};

// Script animation value owns tracks and retains its longest channel.
struct FAnimNameEntry
{
    // Retail value +0: the channel archetype with the longest duration, AddRef'd. Read by
    // GetNamedDuration and GetScriptDuration.
    struct FChannelArchetypeObject* LongestChannel = nullptr;
    // Retail value +4: set to 1 once a "Root height" file was read.
    unsigned long bHasRootHeight = 0;
    // Retail value +8: the "Root height" float, read back by GetNamedDurationOut and
    // GetDurationIfNamed.
    float RootHeight = 0.0f;
    char* Name = nullptr;                    // retail value +0xC (_strdup)
    std::vector<FAnimTrack> Tracks;          // retail value +0x10 vector, in file order

    FAnimNameEntry() = default;
    ~FAnimNameEntry();                       // FUN_066113c0 (EngBaseAnim.cpp)
    FAnimNameEntry(const FAnimNameEntry&) = delete;
    FAnimNameEntry& operator=(const FAnimNameEntry&) = delete;

    // FUN_06611440. Defined in EngBaseAnim.cpp.
    void LoadScriptMaps(const char* Name, IFileSystem* FileSystem);
};

// The script's name map, keyed by CRC32 of the name and compared unsigned; every walk over it
// (EnumScriptNames, GetFirstInstanceField) visits the keys in ascending order.
using FAnimNameMap = std::map<unsigned long, FAnimNameEntry>;

// Private reference-counted script handle; public callers use it opaquely.
class FAnimScript
{
public:
    // LAB_06612df0 (vtable +0x00): answers -1. The same body is also referenced from 06629714
    // (ICF fold); its name is not recovered.
    virtual unsigned long DACOM_API RejectOperation(void* ArgA, void* ArgB);
    // LAB_06612d20 (vtable +0x04).
    virtual unsigned long DACOM_API AddRef();
    // FUN_06612d30 (vtable +0x08); deletes the script at zero.
    virtual unsigned long DACOM_API Release();

    FAnimNameMap Names;                      // retail +0x04..+0x17
    unsigned long RefCount = 1;              // retail +0x18

protected:
    // Only Release destroys a script (retail inlines the destructor there).
    ~FAnimScript() = default;
};

// Bind descriptor: kind, sink, context token and target instance.
struct FAnimBindOut
{
    unsigned long Kind;         // 0 joint, 1 object, 2 root (event channels only)
    void* Sink;                 // IChannelSink*: PlayScript's sink, typed +0x0C
    void* SinkContext;          // PlayScript's sink context, typed +0x10
    FEngineInstance* Instance;
};

// The seven-dword play header FUN_066126e0 / FUN_066127e0 build and the typed channel's slot 1
// (BindHeader) takes; IChannel::Play passes the caller's own.
struct FPlayHeader
{
    float StartTime;            // [0] FUN_0661af70 accepts -1, 0, -2 or a time in range
    unsigned long LoopFlags;    // [1] typed +0x20
    float Rate;                 // [2] signed playback rate, typed +0x28
    float BlendDuration;        // [3] the mixer blend time (MixerBlendAttach)
    float Scale;                // [4] typed +0x2C
    float TranslationScale;     // [5] typed +0x30
    const ::Transform* Transform; // [6] type 6 only: 3x3 orientation + translation, or null
};
static_assert(sizeof(FPlayHeader) == 7 * 4, "play header is seven dwords");

// Constructors leave unspecified members uninitialized; release the archetype before freeing.
struct FTypedChannel
{
    explicit FTypedChannel(IChannelOwner* NewOwner); // FUN_0661ad50
    explicit FTypedChannel(struct FChannelArchetypeObject* NewArchetype);    // FUN_0661acf0

    // Base table 066294ac.
    virtual unsigned long Interpolate(float* Out, const float* Left, const float* Right, double Alpha); // LAB_0661b820 (+0x00)
    virtual unsigned long BindHeader(const FPlayHeader* Header);                                       // FUN_0661af30 (+0x04)
    virtual unsigned long Apply(const float* Left, const float* Right, double Alpha);                  // LAB_0661b810 (+0x08)
    virtual unsigned long InterpolatePose(float* Out, const float* Left, const float* Right, double Alpha); // LAB_0661b820 (+0x0C)
    virtual unsigned long SetTime(float Time);
    virtual unsigned long GetType();
    virtual unsigned long CopySampled(float* Out);
    virtual unsigned long BindMap(unsigned long* Map, void* Bind);                                     // FUN_0661adc0 (+0x1C)
    virtual unsigned long SetOverlayPos(const Vector* Pos);
    virtual unsigned long SetOverlayExtra(const Matrix* Extra);
    virtual unsigned long AddOverlayPos(const Vector* Delta);
    virtual float* GetSampled();
    virtual unsigned long TouchMapped(Vector* OutPos, Vector* OutSampledPos);
    virtual unsigned long UpdateDeltaRate(float Dt);
    virtual unsigned long Step(Vector* Out, float Dt);

    IChannelOwner* Owner;                            // +0x04
    unsigned long Kind;                              // +0x08
    unsigned long Sink;                              // +0x0C IChannelSink* / callback sink
    unsigned long SinkContext;                       // +0x10 sink user context
    unsigned long Instance;                          // +0x14 FEngineInstance* / 0xFFFFFFFF unbound
    void* Bind;                                      // +0x18
    float Time;                                      // +0x1C
    // Retail +0x20: header[1] as FUN_0661af30 stores it; bit 1 loop, bit 2 ping-pong.
    unsigned long LoopFlags;                         // +0x20
    struct FChannelArchetypeObject* Archetype;       // +0x24
    // Signed playback rate: Time advances by Dt * Rate, < 0 plays backwards, ping-pong negates it.
    float Rate;                                      // +0x28 (header[2])
    float Scale;                                     // +0x2C (header[4])
    // Multiplies every sampled translation (with Scale for the position kinds). TODO: what the
    // callers' header[5] stands for.
    float TranslationScale;                          // +0x30 (header[5])
    unsigned long PlayFlags;                         // +0x34
    // Retail +0x38, a byte: bit 0 is set from FUN_0661ad90's result by IChannel::Play, tested by
    // IChannel::StopGraph and the standalone pass of LAB_066157f0, cleared by FUN_06611f90.
    unsigned char PlayState;                         // +0x38

    // Typed-channel members the mixer drives (EngBaseTypedChannel.cpp).
    void ApplyFromArchetype();
    unsigned long Tick(float Dt);

    // FUN_0661af70. Defined in EngBaseTypedChannel.cpp.
    unsigned long DACOM_API TimePlayable(const float* Time);

    // FUN_0661ad90. Defined in EngBaseTypedChannel.cpp.
    unsigned long DACOM_API TryBindIfTimeValid(const FPlayHeader* Header);

    // FUN_0661b120. Defined in EngBaseTypedChannel.cpp.
    unsigned long Collect(float T0, float T1, unsigned long Mode, float* Buf, unsigned long Cap,
                          unsigned long* Count);

    // &typed+0x08: Kind / Sink / SinkContext / Instance read as the 16-byte bind descriptor
    // (layout checked below the class).
    FAnimBindOut* BindDesc()
    {
        return reinterpret_cast<FAnimBindOut*>(&Kind);
    }

    // The mixer-map key: Bind (+0x18) read as a signed int, the key FAnimationObject::MixerFindKey
    // (FUN_06614f70) looks up.
    long MixerKey() const
    {
        return (long)(ptrdiff_t)(Bind);
    }

private:
    // FUN_0661acd0 (thiscall), called by both constructors. Defined in EngBaseTypedChannel.cpp.
    void ResetPlayState();
};

// Type 1, operator new 0x44, table 066291a4: one float sampled at +0x3C.
struct FScalarTypedChannel : FTypedChannel
{
    explicit FScalarTypedChannel(IChannelOwner* NewOwner);
    explicit FScalarTypedChannel(struct FChannelArchetypeObject* NewArchetype);

    unsigned long Apply(const float* Left, const float* Right, double Alpha) override;          // LAB_0661b880
    unsigned long InterpolatePose(float* Out, const float* Left, const float* Right, double Alpha) override; // LAB_0661b8a0
    unsigned long GetType() override;                                                         // LAB_0661b870
    unsigned long CopySampled(float* Out) override;                                           // LAB_06612190
    unsigned long BindMap(unsigned long* Map, void* Bind) override;                           // FUN_0661b830
    float* GetSampled() override;                                                             // LAB_066121a0

    float Sampled[1];                                // +0x3C
    // Retail +0x40: 0xFFFFFFFF at construction, the bound instance's joint type (IEngine+0xC4
    // result [0]) after slot 7 FUN_0661b830, tested `== 2` by the slot 3 wrap-lerp LAB_0661b8a0.
    unsigned long JointType;                         // +0x40
};

// Type 2, operator new 0x48, table 06629168: a three-float vector sampled at +0x3C.
struct FVectorTypedChannel : FTypedChannel
{
    explicit FVectorTypedChannel(IChannelOwner* NewOwner);
    explicit FVectorTypedChannel(struct FChannelArchetypeObject* NewArchetype);

    unsigned long Apply(const float* Left, const float* Right, double Alpha) override;          // LAB_0661b880
    unsigned long InterpolatePose(float* Out, const float* Left, const float* Right, double Alpha) override; // LAB_0661cfa0
    unsigned long GetType() override;                                                         // LAB_0661d040
    unsigned long CopySampled(float* Out) override;                                           // LAB_066121d0
    float* GetSampled() override;                                                             // LAB_066121a0

    Vector Sampled;                                  // +0x3C
};

// Type 4, operator new 0x4C, table 0662912c: a quaternion sampled at +0x3C.
struct FQuatTypedChannel : FTypedChannel
{
    explicit FQuatTypedChannel(IChannelOwner* NewOwner);
    explicit FQuatTypedChannel(struct FChannelArchetypeObject* NewArchetype);

    unsigned long Apply(const float* Left, const float* Right, double Alpha) override;          // LAB_0661b880
    unsigned long InterpolatePose(float* Out, const float* Left, const float* Right, double Alpha) override; // LAB_0661b950
    unsigned long GetType() override;                                                         // LAB_0661b940
    unsigned long CopySampled(float* Out) override;                                           // LAB_066121b0
    float* GetSampled() override;                                                             // LAB_066121a0

    Quaternion Sampled;                              // +0x3C
};

// Type 6, operator new 0x94, table 066290f0: position + orientation.
struct FPosQuatTypedChannel : FTypedChannel
{
    explicit FPosQuatTypedChannel(IChannelOwner* NewOwner);
    explicit FPosQuatTypedChannel(struct FChannelArchetypeObject* NewArchetype);

    unsigned long Interpolate(float* Out, const float* Left, const float* Right, double Alpha) override;
    unsigned long BindHeader(const FPlayHeader* Header) override;
    unsigned long Apply(const float* Left, const float* Right, double Alpha) override;
    unsigned long InterpolatePose(float* Out, const float* Left, const float* Right, double Alpha) override;
    unsigned long GetType() override;
    unsigned long CopySampled(float* Out) override;
    unsigned long SetOverlayPos(const Vector* Pos) override;
    unsigned long SetOverlayExtra(const Matrix* Extra) override;
    unsigned long AddOverlayPos(const Vector* Delta) override;
    float* GetSampled() override;
    unsigned long TouchMapped(Vector* OutPos, Vector* OutSampledPos) override;
    unsigned long UpdateDeltaRate(float Dt) override;
    unsigned long Step(Vector* Out, float Dt) override;

    Matrix Orientation;                              // +0x3C
    Vector Delta;                                    // +0x60
    Vector StepDelta;                                // +0x6C (LAB_0661c320)
    Vector AppliedPos;                               // +0x78
    Quaternion AppliedQuat;                          // +0x84

private:
    // Steps the retail functions inline twice (EngBaseTypedChannel.cpp): one sampling pass of
    // LAB_0661c320, and the scaled end frame of LAB_0661bd30.
    void SampleXform(float Time, const float** KeyA, const float** KeyB, float* Alpha, Vector* Xformed);
    void ScaledFrame(unsigned char bLast, Vector* Out);
};

// Retail sizes, on the 32-bit target the port builds for.
static_assert(sizeof(void*) != 4 || sizeof(FTypedChannel) == 0x3C, "type-8 channel 0x3C");
static_assert(sizeof(void*) != 4 || sizeof(FScalarTypedChannel) == 0x44, "type-1 channel 0x44");
static_assert(sizeof(void*) != 4 || sizeof(FVectorTypedChannel) == 0x48, "type-2 channel 0x48");
static_assert(sizeof(void*) != 4 || sizeof(FQuatTypedChannel) == 0x4C, "type-4 channel 0x4C");
static_assert(sizeof(void*) != 4 || sizeof(FPosQuatTypedChannel) == 0x94, "type-6 channel 0x94");

// &typed+0x08: the 16-byte bind descriptor. FTypedChannel keeps Kind/Sink/SinkContext/Instance
// as four consecutive dwords, which is FAnimBindOut's layout on this 32-bit target.
static_assert(offsetof(FTypedChannel, Instance) - offsetof(FTypedChannel, Kind) == 0xC,
              "bind descriptor is four consecutive dwords");
static_assert(sizeof(FAnimBindOut) == 0x10, "bind descriptor is 16 bytes");

// Live typed channels keyed by pointer, also shared by playback records.
using FTypedChannelSet = std::set<FTypedChannel*>;

// Animation mixer: bind-key and descriptor maps hold linked evaluation nodes.

struct FMixerNode;

// FUN_0661d0b0 / FUN_0661d0d0 / FUN_0661d0f0: 0x101 dwords on FUN_066152d0's frame, the node
// pointers first and the count at +0x400. No bound check in retail.
struct FMixerStack
{
    FMixerNode* Nodes[0x100];
    unsigned long Count;

    // FUN_0661d0b0. Defined in EngBaseMixer.cpp.
    void Push(FMixerNode* Node);
    // FUN_0661d0d0. Defined in EngBaseMixer.cpp.
    FMixerNode* Pop();
    // FUN_0661d0f0. Defined in EngBaseMixer.cpp.
    void Evaluate(float* Out, unsigned long Kind);
};

// The value of the inner map (node +0x1C): head, tail, count, and at +0xC the blend
// duration FUN_06616090 records and FUN_066152d0 reads back.
struct FMixerList
{
    FMixerNode* Head;
    FMixerNode* Tail;
    unsigned long Count;
    float BlendDuration;

    // Mixer list primitives (EngBaseMixer.cpp).
    void Unlink(FMixerNode* Node);
    void UnlinkAndFree(FMixerNode* Node);
    void FreeList();
    void UnlinkParentBlend(FMixerNode* Node, unsigned char bOuter);
};

// Nodes have no virtual destructor; MixerFreeNode deallocates their storage directly.
struct FMixerNode
{
    // Slot 0: advance by Dt; 1 means "finished".
    virtual unsigned long Tick(float Dt) = 0;
    // Slot 1: write this node's value into Out, popping any inputs it needs from Stack.
    // FUN_0661d0f0 enters it with a tail jump.
    virtual void Evaluate(float* Out, FMixerStack* Stack) = 0;
    // Slot 2: advance the sampled delta rate; blend and overlay nodes ignore Dt.
    virtual void UpdateDeltaRate(float Dt) = 0;
    // Slot 3: sample displacement into Out and return its address.
    virtual Vector* SampleDisplacement(Vector* Out, float Dt) = 0;

    unsigned long Type;     // +0x04: 0 leaf, 1 blend, 2 overlay
    FMixerNode* Prev;       // +0x08
    FMixerNode* Next;       // +0x0C
    unsigned char bRemove;  // +0x10: FUN_066152d0's third pass unlinks and frees these
};

// operator_new(0x18), vtable PTR_LAB_06629228 (built by FUN_06616090).
struct FMixerLeaf : FMixerNode
{
    FTypedChannel* Typed;   // +0x14

    unsigned long Tick(float Dt) override;                    // LAB_0661d110
    void Evaluate(float* Out, FMixerStack* Stack) override;   // LAB_0661d120
    void UpdateDeltaRate(float Dt) override;
    Vector* SampleDisplacement(Vector* Out, float Dt) override;
};

// operator_new(0x48), vtable PTR_LAB_06629210 (built by FUN_06616090 and FUN_066152d0).
struct FMixerBlend : FMixerNode
{
    float Time;             // +0x14
    float Duration;         // +0x18
    float InvDuration;      // +0x1C
    // +0x20, a byte: bit 0 "drop the outgoing side when done" (FUN_066152d0),
    // bit 1 "carry the root's position through the blend".
    unsigned char Flags;
    Vector PoseStart;       // +0x24: IEngine+0x90 of the root when the blend was attached
    Vector PoseRate;        // +0x30: predecessor's slot 3 over the duration, times InvDuration
    Vector PoseCtrl;        // +0x3C: new leaf's slot 3 times InvDuration, minus PoseRate

    unsigned long Tick(float Dt) override;                    // LAB_0661d130
    void Evaluate(float* Out, FMixerStack* Stack) override;   // LAB_0661d160
    void UpdateDeltaRate(float Dt) override;
    Vector* SampleDisplacement(Vector* Out, float Dt) override;
};

// operator_new(0x34), FUN_0661d5b0, vtable PTR_FUN_06629518: the value the target had when
// the first blend was attached, replayed as the bottom of the stack.
struct FMixerOverlay : FMixerNode
{
    unsigned long Count;    // +0x14: dwords LAB_0661d710 copies (1/2/3/4/7, 0 = none)
    float Values[7];        // +0x18

    explicit FMixerOverlay(const FAnimBindOut* Desc);         // FUN_0661d5b0

    unsigned long Tick(float Dt) override;                    // FUN_0661d700
    void Evaluate(float* Out, FMixerStack* Stack) override;   // LAB_0661d710
    void UpdateDeltaRate(float Dt) override;
    Vector* SampleDisplacement(Vector* Out, float Dt) override;
};

// FUN_06612b20, the inner map's ordering.
struct FAnimBindLess
{
    bool operator()(const FAnimBindOut& Left, const FAnimBindOut& Right) const;
};

using FMixerDescMap = std::map<FAnimBindOut, FMixerList, FAnimBindLess>;
// Retail compares the outer key as a signed int (FUN_06614f70).
using FMixerKeyMap = std::map<long, FMixerDescMap>;

// Playback value: track channels, root instance, longest channel and retained script.
struct FAnimPlayback
{
    FAnimNameEntry* Name;                 // +0x00: set by FUN_06611f90
    FEngineInstance* Root;                // +0x04: -1 until FUN_066124e0 binds it
    // +0x08: VC6 vector (allocator byte, First +0xC, Last +0x10, End +0x14) of the channels
    // FUN_06611f90 created, one per track, minus the ones FUN_066124e0 failed to bind.
    std::vector<FTypedChannel*> Typed;
    FTypedChannel* LongestTyped;          // +0x18: set by FUN_066124e0, 0 when none bound
    FAnimScript* Script;                  // +0x1C: set by LAB_06614920

    // Playback overlay writers (EngBaseMixer.cpp). Inner is the playback root's entry in the
    // mixer map (FUN_06614f70 on playback+4).
    void WriteOverlayPos(const Vector* Pos, FMixerDescMap* Inner);
    void AddOverlayPos(const Vector* Delta, FMixerDescMap* Inner);

    // FUN_06612a00. Defined in EngBaseAnim.cpp.
    void FreeTyped();

    // FUN_06611f90. Defined in EngBaseAnim.cpp.
    void CloneTypedChannels(FAnimNameEntry* Entry);

    // FUN_06612250. Defined in EngBaseAnim.cpp.
    unsigned long FilterTyped(IChannel* Filter);

    // FUN_066122a0. Defined in EngBaseAnim.cpp.
    unsigned long HasTyped(void* Object);

    // FUN_066122d0. Defined in EngBaseAnim.cpp.
    unsigned long TouchMappedTyped(Vector* OutPos, Vector* OutSampledPos);

    // FUN_066128f0. Defined in EngBaseAnim.cpp.
    void StopTyped();

    // FUN_06612920. Defined in EngBaseAnim.cpp.
    void ApplyTyped();

    // FUN_066126e0. Defined in EngBaseAnim.cpp.
    unsigned long EvalTyped(unsigned long Flags, float Start, float Speed,
                            unsigned long BlendDurationBits, unsigned long ScaleBits,
                            unsigned long TranslationScaleBits, const ::Transform* Transform);

    // FUN_066127e0. Defined in EngBaseAnim.cpp.
    unsigned long EvalStoredTyped();

    // FUN_06612940. Defined in EngBaseAnim.cpp.
    FTypedChannel* FindTypedByHeader(const FAnimBindOut* Header);

    // FUN_066129c0. Defined in EngBaseAnim.cpp.
    void SetTypedTime(float Time);

    // FUN_066129f0. Defined in EngBaseAnim.cpp.
    float StoredDuration();

                                   // FUN_06612a70
    void WriteOverlayOrient(const Matrix* Mat, FMixerDescMap* Inner);

    // FUN_066124e0 (thiscall). Defined in EngBaseAnim.cpp.
    void BindTracks(FEngineInstance* Root, void* Sink, void* SinkContext);
};

// Retail Animation+0x14: playback id -> record. FUN_06614580 / FUN_06612e70 compare the key
// signed.
using FAnimPlaybackMap = std::map<long, FAnimPlayback>;

// Animation exposes four facets sharing the aggregate's controlling unknown.
struct FAnimation2Facet : IAnimation2
{
    unsigned long DACOM_API SetOverlayPos(unsigned long PlaybackId, const Vector* Pos) override;
    unsigned long DACOM_API SetOverlayExtra(unsigned long PlaybackId, const Matrix* Extra) override;
    unsigned long DACOM_API AddOverlayPos(unsigned long PlaybackId, const Vector* Delta) override;
};

// IChannel @ Animation +8 (slots 3..18 of 06629370: LAB_06615950 .. LAB_06616a80).
struct FAnimationChannelFacet : IChannel
{
    unsigned long DACOM_API CreateTyped(void* Owner, unsigned long Type, void* BindA,
                                        void* BindB) override;
    unsigned long DACOM_API CreateFromObject(void* Object, void* BindA, void* BindB) override;
    unsigned long DACOM_API Destroy(unsigned long Key) override;
    unsigned long DACOM_API GetObject(unsigned long Key, void** Out) override;
    unsigned long DACOM_API Play(unsigned long Key, float* Time) override;
    unsigned long DACOM_API StopGraph(unsigned long Key) override;
    float DACOM_API GetDuration(unsigned long Key) override;
    unsigned long DACOM_API Blend(unsigned long Key, float Duration) override;
    GENRESULT DACOM_API SetUser(unsigned long Key, unsigned long User) override;
    float DACOM_API GetUser(unsigned long Key) override;
    GENRESULT DACOM_API SetOverlayPos(unsigned long Key, const Vector* Pos) override;
    GENRESULT DACOM_API SetOverlayExtra(unsigned long Key, const Matrix* Extra) override;
    unsigned long DACOM_API InMixer(unsigned long Key) override;
    unsigned long* DACOM_API GetHeader(unsigned long* Out, unsigned long Key) override;
    GENRESULT DACOM_API AddOverlayPos(unsigned long Key, const Vector* Delta) override;
    GENRESULT DACOM_API GetMapped(unsigned long Key, unsigned char* Out) override;
};

struct FAnimationObject : FAnimation2Facet, IAggregateComponent, FAnimationChannelFacet, IRootData
{
    // Retail +0x10: the next playback id, seeded with 0xED by FUN_06616c10.
    unsigned long NextPlaybackId;
    // No retail ABI: retail holds the three trees below in place (VC6 _Tree, 0x14 bytes each).
    // The port holds them through pointers so the object keeps its 0x60 size under every
    // iterator-debug level; allocated by FAnimationFactory::CreateInstance, released by
    // DestroyLists.
    // Retail +0x14: the playback map.
    FAnimPlaybackMap* Playbacks;
    unsigned char Pad18[0x10];
    // Retail +0x28: the typed-channel set.
    FTypedChannelSet* Channels;
    unsigned char Pad2C[0x10];
    // Retail +0x3C: the mixer map.
    FMixerKeyMap* Mixers;
    unsigned char Pad40[0x10];
    IDAComponent* Controller;    // +0x50: desc +8 (the aggregating outer) or &Inner
    FAnimationInner Inner;       // +0x54

    GENRESULT DACOM_API QueryInterface(const char* Iid, void** Out) override; // LAB_0661a980 (+0x00)
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
    void* DACOM_API OpenScript(IFileSystem* FileSystem) override;
    GENRESULT DACOM_API CloseScript(void* Script) override;
    float DACOM_API GetScriptDuration(void* Script) override;
    float DACOM_API GetNamedDuration(void* Script, const char* Name) override;
    GENRESULT DACOM_API EnumScriptNames(FAnimNameProc Callback, void* Script, void* Context) override;
    GENRESULT DACOM_API FindScriptName(FAnimChannelProc Callback, void* Script, const char* Name,
                                        void* Context) override;
    unsigned long DACOM_API PlayScript(void* Script, InstanceIndex Root, const char* Name, void* Sink,
                                         void* SinkContext) override;
    GENRESULT DACOM_API DestroyScript(void* Script) override;
    unsigned long DACOM_API EvalPlayback(unsigned long PlaybackId, unsigned long Flags, float Time,
                                         float Speed, void* BlendDuration, void* Scale,
                                         void* TranslationScale, const Transform* Xform) override;
    unsigned long DACOM_API EvalStored(unsigned long PlaybackId) override;
    unsigned long DACOM_API ApplyChannels(unsigned long PlaybackId) override;
    unsigned long DACOM_API StopPlayback(unsigned long PlaybackId) override;
    unsigned long DACOM_API StopChannels(unsigned long PlaybackId, void* Unused) override;
    float DACOM_API GetStoredDuration(unsigned long PlaybackId) override;
    unsigned long DACOM_API FilterObjects(void* Filter) override;
    unsigned long DACOM_API HasObject(unsigned long PlaybackId, void* Object) override;
    unsigned long DACOM_API TouchMapped(unsigned long PlaybackId, Vector* OutPos,
                                        Vector* OutSampledPos) override;
    unsigned long DACOM_API GetFirstInstanceField(unsigned long PlaybackId, unsigned long* Out) override;
    unsigned long DACOM_API GetDurationIfNamed(unsigned long PlaybackId, float* Out) override;
    unsigned long DACOM_API GetNamedDurationOut(void* Script, const char* Name, float* Out) override;
    unsigned long DACOM_API FindObject(unsigned long PlaybackId, void* Query) override;
    unsigned long DACOM_API MixerWalk(unsigned long Key, float Dt) override;  // LAB_06616800 (+0x6C, EngBaseMixer.cpp)
    unsigned long DACOM_API MixerWalkAll(float Dt) override;                  // LAB_066157f0 (+0x70, EngBaseMixer.cpp)
    void* DACOM_API CreateEmptyScript() override;
    unsigned long DACOM_API AddScriptNames(void* Script, IFileSystem* FileSystem, const char** Names,
                                           int Count) override;
    unsigned long DACOM_API RemoveScriptNames(void* Script, const char** Names, int Count) override;
    unsigned long DACOM_API EnumFsScripts(FAnimNameProc Callback, IFileSystem* FileSystem, void* Context) override;
    unsigned long DACOM_API HasScriptName(void* Script, const char* Name) override;
    unsigned long DACOM_API GetScriptNameCount(void* Script, unsigned long* Out) override;
    unsigned long DACOM_API EnumObjects(FAnimObjectProc Callback, unsigned long PlaybackId,
                                         void* Context) override;
    unsigned long DACOM_API RegisterHandle(unsigned long Key) override;
    unsigned long DACOM_API HasHandle(unsigned long Key, unsigned char* Out) override;
    unsigned long DACOM_API HasAnyHandle(unsigned long Key) override;

    // IAggregateComponent @ +4, slot 3 (LAB_06616d40).
    GENRESULT DACOM_API Initialize() override;
    // IRootData @ +0xC, slot 3 (LAB_06614b30).
    unsigned char DACOM_API Eval(unsigned long PlaybackId, Vector* OutSampledPos, unsigned long Flags,
                                 float Time, float Speed, void* BlendDuration, void* Scale,
                                 float TranslationScale) override;

    // Mixer maps on the Animation object (EngBaseMixer.cpp).
    FMixerDescMap* MixerFindKey(long Key);            // FUN_06614f70 (thiscall)
    FMixerDescMap* MixerFindOrAddKey(long Key);       // FUN_06614e20 (thiscall)
    void MixerDestroyAll();                           // FUN_06616d90 (+0x3C part)
    // FUN_066152d0 (thiscall; this is not read).
    void MixerWalkPlayback(const FAnimBindOut* Desc, FMixerList* List, float Dt);
    // FUN_06616090 (thiscall).
    void MixerBlendAttach(FTypedChannel* Typed, float Duration, unsigned long Flags);
    // FUN_06615ec0 (thiscall).
    void MixerUnbindTyped(FTypedChannel* Typed);

    // Playbacks and channels (EngBaseAnimComponent.cpp). The facet classes call them, so they
    // are public.
    // FUN_06614580 (thiscall).
    unsigned char FindPlayback(unsigned long Key, FAnimPlayback** Out);
    // The shared tail IChannel::CreateTyped and CreateFromObject inline.
    unsigned long BindAndInsertChannel(FTypedChannel* Typed, void* BindA, void* BindB,
                                       unsigned char bFreeOnRefusal);
    // The channel-set lookup the IChannel methods inline: the channel whose pointer is Key, or
    // null for the key 0xFFFFFFFF or a key not in the set.
    FTypedChannel* FindTypedChannel(unsigned long Key);
    // The work of the destructor FUN_06616d90 (thiscall): the handle list, the mixer map, the
    // channel set and the playback map.
    void DestroyLists();
};

// Hardpoint and EngineComponent facets share a cache and nondelegating inner unknown.
struct FHardpointObject : IHardpoint, IEngineComponent
{
    unsigned long LookupCount;
    unsigned long CacheHits;
    FHardpointMap Archetypes;
    unsigned long Field_0x24; // +0x24 zeroed by the ctor (FUN_06625c70, .text:06625cd7); nothing else reads or writes
                              // it
    FHardpointMap::iterator CachedNode;
    unsigned char bCacheValid;
    IEngine* Engine;
    IDAComponent* Controller;    // desc +8 (the aggregating outer) or &Inner
    FHardpointInner Inner;

    GENRESULT DACOM_API QueryInterface(const char* Iid, void** Out) override; // FUN_06627f40 (+0x00)
    unsigned long DACOM_API AddRef() override;                                // FUN_06627f50 (+0x04)
    unsigned long DACOM_API Release() override;                               // FUN_06627f60 (+0x08)
    unsigned long DACOM_API GetHardpoint(ArchetypeIndex Handle, FHardpointKey const* Key,
                                         void* Out) override;
    unsigned long DACOM_API AddHardpoint(ArchetypeIndex Handle, FHardpointKey const* Key,
                                         const void* Data) override;
    GENRESULT DACOM_API EnumerateHardpoints(FHardpointEnumProc Callback, ArchetypeIndex Handle,
                                          void* Context) override;
    unsigned long DACOM_API ConnectHardpoints(InstanceIndex InstA, FHardpointKey const* KeyA, InstanceIndex InstB,
                                              FHardpointKey const* KeyB) override;
    char const* DACOM_API FindHardpoint(ArchetypeIndex Handle, unsigned long const* Crc) override;
    // IEngineComponent @ +4 (this = obj+4 in retail).
    int DACOM_API Initialize() override;                                                          // LAB_06625e00 (+0x0C)
    int DACOM_API CreateArchetype(ArchetypeIndex Archetype, IFileSystem* FileSystem) override;     // LAB_06625e60 (+0x10)
    int DACOM_API DuplicateArchetype(ArchetypeIndex NewArchetype, ArchetypeIndex OldArchetype) override; // LAB_06626b90 (+0x14)
    int DACOM_API DestroyArchetype(ArchetypeIndex Archetype) override;                            // LAB_06626a30 (+0x18)
    int DACOM_API QueryArchetype(ArchetypeIndex Archetype, const char* Iid, void** Out) override; // LAB_06626cf0 (+0x1C)
    int DACOM_API CreateInstance(InstanceIndex Instance, ArchetypeIndex Archetype) override;      // LAB_06626cd0 (+0x20)
    int DACOM_API DestroyInstance(InstanceIndex Instance) override;                               // 06612160 (+0x24)
    int DACOM_API UpdateInstance(InstanceIndex Instance, void* Arg) override;                     // 06626ce0 (+0x28)
    int DACOM_API QueryInstance(InstanceIndex Instance, const char* Iid, void** Out) override;    // LAB_06626cf0 (+0x2C)
    int DACOM_API Notify(void* Arg) override;                                                     // 06612160 (+0x30)

    // FUN_06625c70. Defined in EngBaseHardPoint.cpp.
    void Construct();

    // FUN_06625d00 (thiscall). Defined in EngBaseHardPoint.cpp.
    void Destroy();

private:
    // The cached lookup every IHardpoint / IEngineComponent method inlines (EngBaseHardPoint.cpp).
    FHardpointMap::iterator Lookup(FArchetypeHandle* Handle);
};

// ChannelArchetype, operator_new(0x20). LAB_0661d8d0 loads a 0xC-byte Header plus a Frames blob.
struct FChannelArchetypeObject : IChannelArchetype
{
    unsigned long FrameCount;
    float SampleRate;
    unsigned long Flags;
    unsigned char* Frames;
    unsigned long Stride;
    float Duration;
    unsigned long RefCount;

    GENRESULT DACOM_API QueryInterface(const char* Iid, void** Out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
    GENRESULT DACOM_API Load(IFileSystem* FileSystem) override;
    GENRESULT DACOM_API GetDuration(float* Out) override;
    GENRESULT DACOM_API GetFlags(unsigned long* Out) override;
    GENRESULT DACOM_API Sample(float Time, const unsigned char** OutA, const unsigned char** OutB,
                                float* Alpha) override;
    GENRESULT DACOM_API SamplePair(float Time, const unsigned char** OutLo,
                                    const unsigned char** OutHi, float* TimeLo, float* TimeHi,
                                    float* Alpha) override;
    GENRESULT DACOM_API GetFrame(unsigned char bLast, const unsigned char** Out) override;
    GENRESULT DACOM_API CollectRange(float Time0, float Time1, float* OutKeys,
                                        unsigned long Capacity, unsigned long* Count) override;
    GENRESULT DACOM_API CollectAt(float Time, float* OutKeys, unsigned long Capacity,
                                     unsigned long* Count) override;

    // FUN_0661d730. Defined in EngBaseChannelArch.cpp.
    void InnerCtor();

    // FUN_0661d750. Defined in EngBaseChannelArch.cpp.
    void Teardown();

    // FUN_0661d7a0. Defined in EngBaseChannelArch.cpp.
    const unsigned char* FramePayload(unsigned long Index) const;

    // FUN_0661d820. Defined in EngBaseChannelArch.cpp.
    double FrameTime(unsigned long Index) const;

    // FUN_0661d820. Defined in EngBaseChannelArch.cpp.
    unsigned long FrameIndexAt(float Time) const;

    // FUN_0661db70. Defined in EngBaseChannelArch.cpp.
    void DecompressFrames();

    // FUN_0661e3d0. Defined in EngBaseChannelArch.cpp.
    unsigned long RelocatedKey(unsigned long Index) const;
};

void EngBaseFdump(int Flags, const char* File, int Line, const char* Kind, const char* Message);

void RegisterEngBaseComponents();

// ---- File-scope helpers shared between the EngBase source files ---------------------------

struct IFileSystem;


// Local copy of DALib FFileSystemAggDesc (0x34). Do not include DALib.h.
struct FEngBaseFileSystemDesc
{
    unsigned long Size;
    const char* ComponentName;
    const char* BackendName;
    const char* DataPath;
    unsigned long Access;
    unsigned long ShareMode;
    unsigned long Security;
    unsigned long Creation;
    unsigned long Flags;
    unsigned long TemplateFile;
    unsigned long Parent;
    unsigned long Extra;
    unsigned long FindHandle;
};

static_assert(sizeof(FEngBaseFileSystemDesc) == 0x34, "FileSystem AGGDESC 0x34");

struct FInnerIidEntry
{
    const char* Iid;
    long Offset;
};

struct FAnimHandleNode
{
    FAnimHandleNode* Next;
    unsigned long Key;
};

// EngBase.cpp
GENRESULT MathQuatToMatrix(I3DMathEngine* Math, Matrix* Dst, const Quaternion* A);
char* FormatFdumpMessage(char* Buffer, const char* Format, ...);
int DACOM_API EngBaseAggregationHook(void* Desc);
int FileSystemOpenNode(IFileSystem* FileSystem, const char* Name);
int FileSystemFindFirst(IFileSystem* FileSystem, const char* Pattern, WIN32_FIND_DATAA* FindData);
int FileSystemFindNext(IFileSystem* FileSystem, int FindHandle, WIN32_FIND_DATAA* FindData);
void FileSystemFindClose(IFileSystem* FileSystem, int FindHandle);
void MathMulMatrix3(I3DMathEngine* Math, Matrix* Out, const Matrix* Left, const Matrix* Right);
void MathTransformVec(I3DMathEngine* Math, Vector* Out, const Matrix* Rotation, const Vector* In);

// EngBaseTypedChannel.cpp
bool IsTypedChannelType(unsigned long Type);
FTypedChannel* NewTypedChannelWithOwner(unsigned long Type, IChannelOwner* Owner);
FTypedChannel* NewTypedChannelWithArchetype(unsigned long Type, FChannelArchetypeObject* Archetype);

// EngBaseAnim.cpp
extern const char* const G_FdumpFileAnim;
extern FAnimHandleNode* G_AnimHandleHead;
unsigned long LoadAnimScriptNames(FAnimScript* Script, IFileSystem* FileSystem);
unsigned long LoadAnimScriptsByNameList(FAnimScript* Script, IFileSystem* FileSystem,
                                       const char** Names, int Count);
FAnimNameEntry* FindAnimName(FAnimScript* Script, unsigned long Crc);
bool FindAnimHandle(unsigned long Key);
unsigned long RegisterAnimHandle(unsigned long Key);
void UnregisterAnimHandle(unsigned long Key);

// EngBaseAnimComponent.cpp
GENRESULT InnerQueryTable(void* Object, const char* Iid, void** Out,
                          const FInnerIidEntry* Table);

// EngBaseEngine.cpp
extern FArchetypeHandle* const G_InvalidArchetype;
void FillFileSystemDesc(FEngBaseFileSystemDesc* Desc, const char* Path, const char* Backend);

// ---- Shared with EngBaseMixer.cpp -------------------------------------------------------------

// DAT_0662acec: the IEngine the Animation component QIs in LAB_06616d40.
extern FEngineObject* G_AnimEngine;
// FUN_06628190: create a 3DMathEngine through DACOM (no caching, no tests).
I3DMathEngine* Create3DMathEngine();
// Create-on-first-use over FUN_06628190. Retail caches it per call site
// (DAT_0662ace8 / DAT_0662b0f8 / DAT_0662acf4 / DAT_0662ace0 / DAT_0662b1b0); one cache serves
// the ported sites except FUN_0661f250 (DAT_0662b178) and the joint helpers (DAT_0662b1b0),
// which have their own.
I3DMathEngine* Acquire3DMathEngine();

                 // FUN_0661b070
            // FUN_0661b420

                             // FUN_06617220
                      // FUN_06617260
                                             // FUN_066172c0
 // FUN_066156f0
void MixerFreeNode(FMixerNode* Node);                                             // FUN_066281d0

                            // FUN_06612b80
                                 // FUN_06612c60
