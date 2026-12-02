// Internal declarations of the engine and animation core: the Engine, Animation, Hardpoint and
// g_ChannelArchetype components, the archetype and instance tree, scripts, typed channels, the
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

static const Genresult GR_E_FAIL = (Genresult)0x80004005;

static const char* const g_NameEngine = "Engine";
static const char* const g_NameAnimation = "Animation";
static const char* const g_NameHardpoint = "Hardpoint";
static const char* const g_NameChannelArchetype = "ChannelArchetype";
static const char* const g_NameSearchPath = "SearchPath";
static const char* const g_NameFileSystem = "FileSystem";
static const char* const g_NameHardpointsFolder = "Hardpoints";
static const char* const g_NameCmpnd = "Cmpnd";
static const char* const g_NameRoot = "Root";
static const char* const g_NamePartStar = "Part*";
static const char* const g_NameCons = "Cons";
static const char* const g_NameStar = "*";
static const char* const g_NameFix = "Fix";
static const char* const g_NamePris = "Pris";
static const char* const g_NameRev = "Rev";
static const char* const g_NameCyl = "Cyl";
static const char* const g_NameSphere = "Sphere";
static const char* const g_NameTrans = "Trans";
static const char* const g_NameLoose = "Loose";
static const char* const g_NamePosition = "Position";
static const char* const g_NameOrientation = "Orientation";
static const char* const g_NameAxis = "Axis";
static const char* const g_NameMin = "Min";
static const char* const g_NameMax = "Max";
static const char* const g_NameFixed = "Fixed";
static const char* const g_NameRevolute = "Revolute";
static const char* const g_NamePrismatic = "Prismatic";
static const char* const g_NameObjectName = "Object name";
static const char* const g_NameFileName = "File name";
static const char* const g_Name3DMathEngine = "3DMathEngine";
static const char* const g_NameScript = "Script";
static const char* const g_NameParentDot = "..";
static const char* const g_NameFrames = "Frames";
static const char* const g_NameChannel = "Channel";
static const char* const g_NameHeader = "Header";
// .data:0662a308: the implementation name g_ChannelArchetype::Load puts at +8 of its FileSystem
// open descriptor.
static const char* const g_NameDos = "DOS";
static const char* const g_NameJointMap = "Joint map";
static const char* const g_NameObjectMap = "Object map";
static const char* const g_NameEventMap = "Event map";
static const char* const g_NameParentName = "Parent name";
static const char* const g_NameChildName = "Child name";
static const char* const g_NameRootHeight = "Root height";

// g_ChannelArchetype Header flags (LAB_0661d8d0 stride).
static const unsigned long CHANNEL_FLAG_SCALAR = 0x1;
static const unsigned long CHANNEL_FLAG_POSITION = 0x2;
static const unsigned long CHANNEL_FLAG_QUAT = 0x4;
static const unsigned long CHANNEL_FLAG_SCALAR_ONLY = 0x8;
static const unsigned long CHANNEL_FLAG_ZERO_POS = 0x10;
static const unsigned long CHANNEL_FLAG_IDENT_QUAT = 0x20;
static const unsigned long CHANNEL_FLAG_COMP_QUAT3 = 0x40;
static const unsigned long CHANNEL_FLAG_COMP_AXIS = 0x80;
static const unsigned long CHANNEL_FLAG_COMP_QUAT4 = 0x100;
static const unsigned long CHANNEL_COMPRESS_MASK = 0x1F0;
static const unsigned long MIX_KIND_SCALAR = 1;
static const unsigned long MIX_KIND_VEC3 = 3;
static const unsigned long MIX_KIND_QUAT = 4;
static const unsigned long MIX_KIND_POS_QUAT = 7;
// CTypedChannel::GetType() / the creation switch of NewTypedChannelWithOwner: scalar, vector,
// quaternion, position + orientation, and the bare base class (no sampled value).
static const unsigned long TYPED_TYPE_SCALAR = 1;
static const unsigned long TYPED_TYPE_VECTOR = 2;
static const unsigned long TYPED_TYPE_QUAT = 4;
static const unsigned long TYPED_TYPE_POS_QUAT = 6;
static const unsigned long TYPED_TYPE_BASE = 8;
// AnimBindOut::Kind / CTypedChannel::Kind: what the channel is bound to.
static const unsigned long BIND_KIND_JOINT = 0;
static const unsigned long BIND_KIND_OBJECT = 1;
static const unsigned long BIND_KIND_ROOT = 2;
// CTypedChannel::LoopFlags (header[1]): bit 1 loop, bit 2 ping-pong; the mixer reads bits 3..5
// as the axis of a pose blend that survives (MixerStack::Evaluate) and bit 7 on attach.
static const unsigned long LOOP_FLAG_LOOP = 0x2;
static const unsigned long LOOP_FLAG_PING_PONG = 0x4;
static const unsigned long LOOP_FLAG_POSE_AXIS_X = 0x8;
static const unsigned long LOOP_FLAG_POSE_AXIS_Y = 0x10;
static const unsigned long LOOP_FLAG_POSE_AXIS_Z = 0x20;
static const unsigned long LOOP_FLAG_KEEP_OUTGOING = 0x80;
// CTypedChannel::m_PlayState bit 0: the channel is playing (IChannel::Play sets it, StopGraph
// and the mixer pass clear it).
static const unsigned long PLAY_STATE_PLAYING = 0x1;
// IChannel::Play flags: bit 0 plays backwards (the remaining bits become LoopFlags).
static const unsigned long PLAY_FLAG_REVERSE = 0x1;
// CTypedChannel::Collect's Mode: sample the first key time (T0) and / or the last (T1)
// themselves as well as the keys between them.
static const unsigned long COLLECT_INCLUDE_START = 0x1;
static const unsigned long COLLECT_INCLUDE_END = 0x2;
static const float SHORT_TO_UNIT = 3.051851e-05f;
static const unsigned long MIXER_TYPE_LEAF = 0;
static const unsigned long MIXER_TYPE_BLEND = 1;
static const unsigned long MIXER_TYPE_OVERLAY = 2;
static const unsigned long MIXER_FLAG_KEEP = 0x1;
static const unsigned long MIXER_FLAG_POSE = 0x2;
static const unsigned long CHANNEL_PLAY_FLAG = 0x1;
static const unsigned long CHANNEL_BLEND_FLAG = 0x2;
static const unsigned long CHANNEL_HOLD_FLAG = 0x4;

// FUN_06616c10: the first playback id IAnimation2::PlayScript hands out.
static const unsigned long ANIM_FIRST_PLAYBACK_ID = 0xED;

static const unsigned long ENGINE_INSTANCE_SIZE = 0xEC;
static const unsigned long TRANSFORM_OBJECT_SIZE = 0x48;
static const unsigned long INSTANCE_FLAG_OWNED_TRANSFORM = 2;
static const unsigned long AGG_DESC_SIZE_MATH = 0xC;

static const unsigned long PRIORITY_ENGINE = 0x40000000;
static const unsigned long PRIORITY_ANIMATION = 0x40000000;
static const unsigned long PRIORITY_HARDPOINT = 0x80000000;
static const unsigned long PRIORITY_CHANNEL_ARCHETYPE = 0x80000000;

static const unsigned long AGG_DESC_SIZE_ENGINE = 0x8;
static const unsigned long AGG_DESC_SIZE_SEARCH_PATH = 0x8;
static const unsigned long AGG_DESC_SIZE_CHANNEL_ARCHETYPE = 0x8;
static const unsigned long AGG_DESC_SIZE_ANIMATION = 0x18;
static const unsigned long AGG_DESC_SIZE_HARDPOINT = 0x18;

static const unsigned long ENGINE_OBJECT_SIZE = 0x64;
static const unsigned long ANIMATION_OBJECT_SIZE = 0x60;
static const unsigned long HARDPOINT_OBJECT_SIZE = 0x44;
static const unsigned long CHANNEL_ARCHETYPE_OBJECT_SIZE = 0x20;

struct AggDesc8
{
    unsigned long size;
    const char* name;
};

struct CDacomFactory : IComponentFactory
{
    unsigned long m_RefCount;
    const char* m_Name;

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
};

// One factory per component, each with its own four-slot table: slots 0-2 CDacomFactory's,
// slot 3 the component's CreateInstance (defined beside the component it creates).
struct CEngineFactory : CDacomFactory
{
    Genresult DACOM_API CreateInstance(Aggdesc* desc, void** out) override; // LAB_06625380 (EngBaseEngine.cpp)
};

struct CAnimationFactory : CDacomFactory
{
    Genresult DACOM_API CreateInstance(Aggdesc* desc, void** out) override; // FUN_0661a750 (EngBaseAnimComponent.cpp)
};

struct CHardpointFactory : CDacomFactory
{
    Genresult DACOM_API CreateInstance(Aggdesc* desc, void** out) override; // FUN_06627c40 (EngBaseHardPoint.cpp)
};

struct CChannelArchetypeFactory : CDacomFactory
{
    Genresult DACOM_API CreateInstance(Aggdesc* desc, void** out) override; // LAB_0661e800 (EngBaseChannelArch.cpp)
};

// Nondelegating inner unknowns own the aggregate lifetime.
struct CAnimationObject;
struct CHardpointObject;
struct CEngineObject;

struct CAnimationInner : IDAComponent
{
    unsigned long m_RefCount;      // +0x04
    CAnimationObject* m_Object;    // +0x08

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;  // LAB_0661a880
    unsigned long DACOM_API AddRef() override;                                 // LAB_06627ef0
    unsigned long DACOM_API Release() override;                                // LAB_0661a940
};

struct CHardpointInner : IDAComponent
{
    unsigned long m_RefCount;      // +0x04
    CHardpointObject* m_Object;    // +0x08

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;  // LAB_06627e30
    unsigned long DACOM_API AddRef() override;                                 // LAB_06627ef0
    unsigned long DACOM_API Release() override;                                // LAB_06627f00
};

// Node 0x3C of a circular list with a sentinel.
struct EngineChildNode
{
    EngineChildNode* m_Next;
    EngineChildNode* m_Prev;
    char m_Name[0x30];
    // +0x38: an inner unknown (component list) or an IEngineComponent facet (engine-component list).
    IDAComponent* m_Object;

    // FUN_066235d0. Defined in EngBaseEngine.cpp.
    void Insert(unsigned long* count, const char* name, IDAComponent* object);
};

inline IEngineComponent* AsEngineComponent(IDAComponent* object)
{
    return static_cast<IEngineComponent*>(object);
}

// Caller name wrapper (create_compound / slot 12): Text @ +0, CRC @ +4. FUN_0661f8b0 reads +4.
using ArchetypeName = EngineName;

// Compound child value; its archetype handle is managed by the engine.
struct ArchetypeChild
{
    char name[0x40];
    unsigned long crc;
    struct ArchetypeHandle* handle;
};

// Handle +0x2C vector element, stride 0x64, appended by insert(end, 1, record) (FUN_066237a0).
// The payload starts with the joint type; the rest is remapped from the UTF record (not linear).
struct ConstraintRecord
{
    ArchetypeChild* childPart;
    ArchetypeChild* parentPart;
    unsigned long payload[ENGINE_JOINT_PAYLOAD_DWORDS];  // 0x17, engine/engbase.h
};

// Pooled archetype handle; destroy members before returning storage.
struct ArchetypeHandle
{
    std::string m_Name;                          // +0x00
    unsigned long m_CRC;                         // +0x10
    unsigned long m_RefCount;                    // +0x14
    std::vector<ArchetypeChild> m_Children;     // +0x18
    std::vector<ConstraintRecord> m_Constraints; // +0x28

    explicit ArchetypeHandle(const ArchetypeName* source); // FUN_0661ea00

    // FUN_0661eab0. Defined in EngBaseEngine.cpp.
    unsigned long AddRef(CEngineObject* engine);

    // FUN_0661eaf0. Defined in EngBaseEngine.cpp.
    unsigned long Release(CEngineObject* engine);

    // FUN_0661eb30. Defined in EngBaseEngine.cpp.
    ArchetypeChild* FindChildByCRC(unsigned long crc);
};

// Archetype handles indexed by name CRC.
typedef std::map<unsigned long, ArchetypeHandle*> ArchetypeMap;

// Cached blocks are uninitialized; the first word links free entries.
struct EngBaseFreeList
{
    unsigned long m_ElementSize;
    void* m_FreeHead;
    long m_FreeLimit;
    long m_FreeCount;

    // FUN_06625bd0. Defined in EngBaseEngine.cpp.
    void* Alloc();

    // FUN_06625c00. Defined in EngBaseEngine.cpp.
    void Free(void* element);

    // FUN_06625c40. Defined in EngBaseEngine.cpp.
    void Drain();
};

struct EngineInstance;

// Root instances indexed by signed pointer keys.
typedef std::map<long, EngineInstance*> EngineInstanceMap;

// Owns a lowercase name and the hardpoint's 0x48-byte payload.
struct HardpointRecord
{
    unsigned long crc;
    char* name;
    HardpointData data;

    HardpointRecord(unsigned long inCRC, char const* inName);
    HardpointRecord(HardpointRecord const& other);
    ~HardpointRecord();
    HardpointRecord& operator=(HardpointRecord const& other) = delete;
};

// Retail keeps one std::list of records per archetype handle, in a std::map keyed by the
// handle as a signed int (FUN_06612e70 compares signed; the dtor prints it with %d).
typedef std::list<HardpointRecord> HardpointList;
typedef std::map<long, HardpointList> HardpointMap;

// Engine-owned IEngineInstance; only m_InstanceFlags is initialized by the constructor.
struct CInstanceTransform : IEngineInstance
{
    CInstanceTransform() { m_InstanceFlags = 0; } // FUN_0661f310; every other member keeps the block's bytes

    void DACOM_API InitializeInstance(long inst) override;                            // LAB_0661f340
    void DACOM_API CreateInstance(long inst) override;                                // LAB_06612160
    void DACOM_API DestroyInstance(long inst) override;                               // LAB_06612160
    void DACOM_API SetPosition(long inst, Vector const& pos) override;                // LAB_0661f380
    Vector const& DACOM_API GetPosition(long inst) const override;                    // LAB_0661f3a0
    void DACOM_API SetOrientation(long inst, Matrix const& orient) override;          // LAB_0661f3b0
    Matrix const& DACOM_API GetOrientation(long inst) const override;                 // LAB_0661f3d0
    void DACOM_API SetTransform(long inst, Transform const& newXform) override;       // LAB_0661f3e0
    Transform const& DACOM_API GetTransform(long inst) const override;                // LAB_0661f3d0
    void DACOM_API GetCenteredRadius(long inst, float* outRadius,
                                       Vector* outCenter) const override;              // LAB_0661f400
    void DACOM_API SetCenteredRadius(long inst, float newRadius,
                                       Vector const& newCenter) override;              // LAB_0661f430
    void DACOM_API SetInstanceFlags(long inst, unsigned long flags) override;        // LAB_0661f460
    unsigned long DACOM_API GetInstanceFlags(long inst) const override;              // LAB_0661f470
    bool DACOM_API JointChanged(long inst) override;                                  // LAB_0661f320

    Transform m_Xform;             // +0x04
    float m_Radius;                // +0x34
    Vector m_Center;               // +0x38
    unsigned long m_InstanceFlags; // +0x44

    // FUN_0661f330. Defined in EngBaseEngine.cpp.
    void Free();
};

// FUN_0661eb80 / pool DAT_0662b158 size 0xEC.
// Parent list: +0x10 / +0x14 / +0x18; children +0x1C / +0x20 / +0x24 (FUN_0661ec90).
// Part record @ +0xE8 (FUN_06622860). 3x4 identity @ +0x2C.
struct EngineInstance
{
    unsigned long m_Flags;
    IEngineInstance* m_Callbacks;      // +0x04: owned CInstanceTransform (flag 2) or a caller's
    ArchetypeHandle* m_Archetype;
    ArchetypeHandle* m_ParentArchetype;
    EngineInstance* m_Parent;
    EngineInstance* m_NextSibling;
    EngineInstance* m_PrevSibling;
    EngineInstance* m_FirstChild;
    EngineInstance* m_LastChild;
    unsigned long m_ChildCount;
    void* m_UserData;
    Transform m_Matrix;
    // FUN_06625560 applies it to Matrix.
    EngineJointBlock m_Relative;  // 0x17 dwords, engine/engbase.h
    float m_JointState[7];
    unsigned char m_WorldDirty;
    float m_Extent;
    Vector m_ExtentVec;
    ArchetypeChild* m_PartChild;

    // FUN_0661ed40. Defined in EngBaseEngine.cpp.
    void TransformExtra(float* outExtent, Vector* outVec);

    // FUN_0661ec90. Defined in EngBaseEngine.cpp.
    unsigned char ConnectChild(EngineInstance* child, const unsigned long* payload);

    // FUN_0661ed60. Defined in EngBaseEngine.cpp.
    unsigned char InvalidateExtentChain(unsigned char fromThis);

    // FUN_0661ece0. Defined in EngBaseEngine.cpp.
    void SetExtentAndInvalidate(float extent, const Vector* vec, unsigned char xform);

    // FUN_0661ec30. Defined in EngBaseEngine.cpp.
    unsigned char UnlinkChild(EngineInstance* node);

    // FUN_0661f250. Defined in EngBaseEngine.cpp.
    unsigned char ComposeWorld();

    // FUN_0661ed90. Defined in EngBaseEngine.cpp.
    void ComputeInstanceExtent(unsigned char recursive, float* outExtent, Vector* outVec);

    // FUN_0661eb80 (thiscall). Defined in EngBaseEngine.cpp.
    EngineInstance* Init(ArchetypeHandle* handle);
};

struct AggDescC
{
    unsigned long size;
    const char* name;
    unsigned long extra;
};

// Engine component lists, archetype map and root-instance cache.
struct CEngineObject : IEngine
{
    IDAComponent* m_SearchPath;                       // retail +0x04
    unsigned long m_InstanceLookupCount;              // retail +0x08
    unsigned long m_InstanceCacheHits;                // retail +0x0C
    EngineInstanceMap m_Instances;                   // retail +0x10
    EngineInstanceMap::iterator m_CachedInstance;    // retail +0x28
    unsigned char m_InstanceCacheValid;              // retail +0x2C
    ArchetypeMap m_Archetypes;                       // retail +0x30
    unsigned char m_Initialized;                     // retail +0x44
    EngineChildNode* m_ComponentList;                // retail +0x4C (list +0x48)
    unsigned long m_ComponentCount;                   // retail +0x50
    EngineChildNode* m_EngineComponentList;          // retail +0x58 (list +0x54)
    unsigned long m_EngineComponentCount;             // retail +0x5C
    unsigned long m_RefCount;                         // retail +0x60

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
    Genresult DACOM_API LoadEngineComponents(IDAComponent* systemContainer) override;
    unsigned long DACOM_API EnumerateEngineComponents(
        int(__cdecl* callback)(const char*, void*)) override;
    Genresult DACOM_API NotifyEngineComponents(void* arg) override;
    Genresult DACOM_API SetSearchPath(const char* path) override;
    Genresult DACOM_API QuerySearchPath(char* dest, unsigned long maxChars) override;
    Genresult DACOM_API SetFilesystem(IDAComponent* newPath) override;
    Genresult DACOM_API GetSearchPath(IDAComponent** out) override;
    Genresult DACOM_API CreateFileSystem(const char* path, IFileSystem** out, IComponentFactory* factory) override;
    ArchetypeIndex DACOM_API CreateCompoundArchetype(EngineName* name) override;
    ArchetypeIndex DACOM_API CreateArchetypeHandle(EngineName* name, IFileSystem* fileSystem) override; // LAB_06621150 (+0x30)
    ArchetypeIndex DACOM_API DuplicateArchetype(ArchetypeIndex archIn, EngineName* name) override;
    unsigned long DACOM_API AddRefHandle(ArchetypeIndex handle) override;   // LAB_066213b0 (+0x38)
    unsigned long DACOM_API ReleaseHandle(ArchetypeIndex handle) override;  // LAB_066213d0 (+0x3C)
    EngineName* DACOM_API GetArchetypeName(EngineName* out, ArchetypeIndex handle) override;
    ArchetypeIndex DACOM_API FindArchetype(EngineName* name) override;
    Genresult DACOM_API QueryEngineComponent(ArchetypeIndex archetype, const char* iid,
                                             void** out) override;
    unsigned long DACOM_API IsCompoundArchetype(ArchetypeIndex handle) override;
    Genresult DACOM_API EnumerateArchetypeConstraints(
        ArchetypeIndex handle, int(__cdecl* callback)(ArchetypeIndex, ArchetypeIndex, void*, void*),
        void* context) override;
    Genresult DACOM_API EnumerateArchetypeChildren(
        ArchetypeIndex handle, int(__cdecl* callback)(ArchetypeIndex, ArchetypeIndex, int, void*),
        void* context) override;
    InstanceIndex DACOM_API CreateInstanceFromName(EngineName* name, IFileSystem* fileSystem,
                                             IEngineInstance* transform) override;
    InstanceIndex DACOM_API CreateInstance(ArchetypeIndex handle, IEngineInstance* transform) override; // FUN_06621630 (+0x5C)
    Genresult DACOM_API DestroyInstance(InstanceIndex instance) override;
    ArchetypeIndex DACOM_API GetInstanceArchetype(InstanceIndex instance) override;
    EngineName* DACOM_API GetInstanceName(EngineName* out, InstanceIndex instance) override;
    Genresult DACOM_API UpdateInstance(InstanceIndex instance, unsigned long flags, void* arg) override;
    Genresult DACOM_API SetInstanceTransform(InstanceIndex instance, IEngineInstance* transform) override;
    Genresult DACOM_API GetInstanceTransformObject(InstanceIndex instance, IEngineInstance** out) override;
    Genresult DACOM_API QueryInstance(InstanceIndex instance, const char* iid, void** out) override;
    Genresult DACOM_API SetInstanceUserData(InstanceIndex instance, void* value) override;
    void* DACOM_API GetInstanceUserData(InstanceIndex instance) override;
    Genresult DACOM_API SetInstanceExtent(InstanceIndex instance, unsigned long flags, float extent,
                                          const Vector* vec) override;
    Genresult DACOM_API GetInstanceExtent(InstanceIndex instance, unsigned long flags, float* outExtent,
                                          Vector* outVec) override;
    void DACOM_API SetInstancePosition(InstanceIndex instance, const Vector* position) override;
    const Vector* DACOM_API GetInstancePosition(InstanceIndex instance) override;
    void DACOM_API SetInstanceOrientation(InstanceIndex instance, const Matrix* orient) override;
    const Matrix* DACOM_API GetInstanceOrientation(InstanceIndex instance) override;
    void DACOM_API SetInstanceMatrix(InstanceIndex instance, const Transform* matrix) override;
    const Transform* DACOM_API GetInstanceTransform(InstanceIndex instance) override;
    // 06626ce0 (+0xA4), shared with NoOp43 and the hardpoint's UpdateInstance. TODO: original
    // operation purpose.
    Genresult DACOM_API NoOp41(void* a, void* b) override;
    float* DACOM_API GetIdentityMatrix(void* unused) override;      // LAB_06621c30 (+0xA8)
    // 06626ce0 (+0xAC). TODO: original operation purpose.
    Genresult DACOM_API NoOp43(void* a, void* b) override;
    float* DACOM_API GetIdentityMatrix2(void* unused) override;     // LAB_06621c30 (+0xB0)
    void DACOM_API SetTransformUser(InstanceIndex instance, unsigned long user) override;
    unsigned long DACOM_API GetTransformUser(InstanceIndex instance) override;
    unsigned long DACOM_API CreateJoint(InstanceIndex parent, InstanceIndex child,
                                         const unsigned long* payload) override;
    unsigned long DACOM_API DestroyJoint(InstanceIndex parent, InstanceIndex child) override;
    EngineJointBlock* DACOM_API GetInstanceRelative(InstanceIndex instance) override;
    unsigned long DACOM_API SetJointParams(InstanceIndex instance, unsigned long index,
                                            const float* values) override;
    unsigned long DACOM_API GetJointParams(InstanceIndex instance, unsigned long index,
                                            float* out) override;
    InstanceIndex DACOM_API FindMappedInstance(InstanceIndex instance) override;
    InstanceIndex DACOM_API GetInstanceParent(InstanceIndex instance) override;
    InstanceIndex DACOM_API GetRelatedInstance(InstanceIndex from, unsigned long flags, InstanceIndex cursor) override;
    InstanceIndex DACOM_API GetInstanceRoot(InstanceIndex instance) override;
    void* DACOM_API FindArchetypeChild(ArchetypeIndex handle, ArchetypeIndex childHandle) override;
    unsigned long DACOM_API RejectOperation(void* a, void* b) override; // TODO: original operation purpose.

    // FUN_0661f550. Defined in EngBaseEngine.cpp.
    void Construct();

    // FUN_0661f750. Defined in EngBaseEngine.cpp.
    void Destruct();

    // FUN_0661f8b0. Defined in EngBaseEngine.cpp.
    ArchetypeHandle* LookupArchetype(ArchetypeName* name);

    // FUN_06621710. Defined in EngBaseEngine.cpp.
    void DestroyInstanceBody(EngineInstance* instance);

    // FUN_066201b0 (thiscall). Defined in EngBaseEngine.cpp.
    Genresult LinkCmpndPartHandle(const char* name, IFileSystem* cmpndFs, unsigned long findHandle,
                                  IFileSystem* parentFs, ArchetypeChild* child);

    // FUN_06620500 (thiscall). Defined in EngBaseEngine.cpp.
    Genresult ParseCmpndChildren(ArchetypeHandle* handle, IFileSystem* cmpndFs, IFileSystem* parentFs);

    // FUN_06622860 (thiscall). Defined in EngBaseEngine.cpp.
    EngineInstance* CreateInstanceTree(ArchetypeHandle* handle, IEngineInstance* callbacks);

private:
    // FUN_06621ea0 (thiscall). Defined in EngBaseEngine.cpp.
    void UpdateInstanceTree(EngineInstance* instance, unsigned long flags, void* arg);

    // Steps the retail functions named on each definition inline (EngBaseEngine.cpp).
    void ReplaceSearchPath(IDAComponent* newPath);
    void FanoutCreateArchetype(ArchetypeHandle* handle, IFileSystem* fileSystem);
    void FanoutDuplicateArchetype(ArchetypeHandle* newHandle, ArchetypeHandle* oldHandle);
    void FanoutUpdateInstance(EngineInstance* instance, void* arg);
    EngineInstance* CreateLeafInstance(ArchetypeHandle* handle, IEngineInstance* callbacks);
    void InsertRootInstance(EngineInstance* instance);
    void EraseRootInstance(EngineInstance* instance);
};

// Track copies retain the channel and duplicate names; destruction releases them.
struct AnimTrack
{
    struct CChannelArchetypeObject* m_Channel = nullptr; // +0x00
    unsigned long m_ParentCRC = 0;                       // +0x04
    unsigned long m_ChildCRC = 0;                        // +0x08
    char* m_ParentName = nullptr;                        // +0x0C (malloc'd by FUN_06611290)
    char* m_ChildName = nullptr;                         // +0x10

    AnimTrack() = default;
    AnimTrack(const AnimTrack& other);    // FUN_06613210
    ~AnimTrack();                          // FUN_066131d0
    AnimTrack& operator=(const AnimTrack&) = delete;

    // FUN_06611350. Defined in EngBaseAnim.cpp.
    void LoadChannelNode(IFileSystem* fileSystem);
};

// Script animation value owns tracks and retains its longest channel.
struct AnimNameEntry
{
    // Retail value +0: the channel archetype with the longest duration, AddRef'd. Read by
    // GetNamedDuration and GetScriptDuration.
    struct CChannelArchetypeObject* m_LongestChannel = nullptr;
    // Retail value +4: set to 1 once a "Root height" file was read.
    unsigned long m_HasRootHeight = 0;
    // Retail value +8: the "Root height" float, read back by GetNamedDurationOut and
    // GetDurationIfNamed.
    float m_RootHeight = 0.0f;
    char* m_Name = nullptr;                    // retail value +0xC (_strdup)
    std::vector<AnimTrack> m_Tracks;          // retail value +0x10 vector, in file order

    AnimNameEntry() = default;
    ~AnimNameEntry();                       // FUN_066113c0 (EngBaseAnim.cpp)
    AnimNameEntry(const AnimNameEntry&) = delete;
    AnimNameEntry& operator=(const AnimNameEntry&) = delete;

    // FUN_06611440. Defined in EngBaseAnim.cpp.
    void LoadScriptMaps(const char* name, IFileSystem* fileSystem);
};

// The script's name map, keyed by CRC32 of the name and compared unsigned; every walk over it
// (EnumScriptNames, GetFirstInstanceField) visits the keys in ascending order.
using AnimNameMap = std::map<unsigned long, AnimNameEntry>;

// Private reference-counted script handle; public callers use it opaquely.
class CAnimScript
{
public:
    // LAB_06612df0 (vtable +0x00): answers -1. The same body is also referenced from 06629714
    // (ICF fold); its name is not recovered.
    virtual unsigned long DACOM_API RejectOperation(void* argA, void* argB);
    // LAB_06612d20 (vtable +0x04).
    virtual unsigned long DACOM_API AddRef();
    // FUN_06612d30 (vtable +0x08); deletes the script at zero.
    virtual unsigned long DACOM_API Release();

    AnimNameMap m_Names;                      // retail +0x04..+0x17
    unsigned long m_RefCount = 1;              // retail +0x18

protected:
    // Only Release destroys a script (retail inlines the destructor there).
    ~CAnimScript() = default;
};

// Bind descriptor: kind, sink, context token and target instance.
struct AnimBindOut
{
    unsigned long kind;         // 0 joint, 1 object, 2 root (event channels only)
    void* sink;                 // IChannelSink*: PlayScript's sink, typed +0x0C
    void* sinkContext;          // PlayScript's sink context, typed +0x10
    EngineInstance* instance;
};

// The seven-dword play header FUN_066126e0 / FUN_066127e0 build and the typed channel's slot 1
// (BindHeader) takes; IChannel::Play passes the caller's own.
struct PlayHeader
{
    float startTime;            // [0] FUN_0661af70 accepts -1, 0, -2 or a time in range
    unsigned long loopFlags;    // [1] typed +0x20
    float rate;                 // [2] signed playback rate, typed +0x28
    float blendDuration;        // [3] the mixer blend time (MixerBlendAttach)
    float scale;                // [4] typed +0x2C
    float translationScale;     // [5] typed +0x30
    const ::Transform* transform; // [6] type 6 only: 3x3 orientation + translation, or null
};
static_assert(sizeof(PlayHeader) == 7 * 4, "play header is seven dwords");

// Constructors leave unspecified members uninitialized; release the archetype before freeing.
struct CTypedChannel
{
    explicit CTypedChannel(IChannelOwner* newOwner); // FUN_0661ad50
    explicit CTypedChannel(struct CChannelArchetypeObject* newArchetype);    // FUN_0661acf0

    // Base table 066294ac.
    virtual unsigned long Interpolate(float* out, const float* left, const float* right, double alpha); // LAB_0661b820 (+0x00)
    virtual unsigned long BindHeader(const PlayHeader* header);                                       // FUN_0661af30 (+0x04)
    virtual unsigned long Apply(const float* left, const float* right, double alpha);                  // LAB_0661b810 (+0x08)
    virtual unsigned long InterpolatePose(float* out, const float* left, const float* right, double alpha); // LAB_0661b820 (+0x0C)
    virtual unsigned long SetTime(float time);
    virtual unsigned long GetType();
    virtual unsigned long CopySampled(float* out);
    virtual unsigned long BindMap(unsigned long* map, void* bind);                                     // FUN_0661adc0 (+0x1C)
    virtual unsigned long SetOverlayPos(const Vector* pos);
    virtual unsigned long SetOverlayExtra(const Matrix* extra);
    virtual unsigned long AddOverlayPos(const Vector* delta);
    virtual float* GetSampled();
    virtual unsigned long TouchMapped(Vector* outPos, Vector* outSampledPos);
    virtual unsigned long UpdateDeltaRate(float dt);
    virtual unsigned long Step(Vector* out, float dt);

    IChannelOwner* m_Owner;                            // +0x04
    unsigned long m_Kind;                              // +0x08
    unsigned long m_Sink;                              // +0x0C IChannelSink* / callback sink
    unsigned long m_SinkContext;                       // +0x10 sink user context
    unsigned long m_Instance;                          // +0x14 EngineInstance* / 0xFFFFFFFF unbound
    void* m_Bind;                                      // +0x18
    float m_Time;                                      // +0x1C
    // Retail +0x20: header[1] as FUN_0661af30 stores it; bit 1 loop, bit 2 ping-pong.
    unsigned long m_LoopFlags;                         // +0x20
    struct CChannelArchetypeObject* m_Archetype;       // +0x24
    // Signed playback rate: Time advances by Dt * Rate, < 0 plays backwards, ping-pong negates it.
    float m_Rate;                                      // +0x28 (header[2])
    float m_Scale;                                     // +0x2C (header[4])
    // Multiplies every sampled translation (with Scale for the position kinds). TODO: what the
    // callers' header[5] stands for.
    float m_TranslationScale;                          // +0x30 (header[5])
    unsigned long m_PlayFlags;                         // +0x34
    // Retail +0x38, a byte: bit 0 is set from FUN_0661ad90's result by IChannel::Play, tested by
    // IChannel::StopGraph and the standalone pass of LAB_066157f0, cleared by FUN_06611f90.
    unsigned char m_PlayState;                         // +0x38

    // Typed-channel members the mixer drives (EngBaseTypedChannel.cpp).
    void ApplyFromArchetype();
    unsigned long Tick(float dt);

    // FUN_0661af70. Defined in EngBaseTypedChannel.cpp.
    unsigned long DACOM_API TimePlayable(const float* time);

    // FUN_0661ad90. Defined in EngBaseTypedChannel.cpp.
    unsigned long DACOM_API TryBindIfTimeValid(const PlayHeader* header);

    // FUN_0661b120. Defined in EngBaseTypedChannel.cpp.
    unsigned long Collect(float t0, float t1, unsigned long mode, float* buf, unsigned long cap,
                          unsigned long* count);

    // &typed+0x08: Kind / Sink / SinkContext / Instance read as the 16-byte bind descriptor
    // (layout checked below the class).
    AnimBindOut* BindDesc()
    {
        return reinterpret_cast<AnimBindOut*>(&m_Kind);
    }

    // The mixer-map key: Bind (+0x18) read as a signed int, the key CAnimationObject::MixerFindKey
    // (FUN_06614f70) looks up.
    long MixerKey() const
    {
        return (long)(ptrdiff_t)(m_Bind);
    }

private:
    // FUN_0661acd0 (thiscall), called by both constructors. Defined in EngBaseTypedChannel.cpp.
    void ResetPlayState();
};

// Type 1, operator new 0x44, table 066291a4: one float sampled at +0x3C.
struct CScalarTypedChannel : CTypedChannel
{
    explicit CScalarTypedChannel(IChannelOwner* newOwner);
    explicit CScalarTypedChannel(struct CChannelArchetypeObject* newArchetype);

    unsigned long Apply(const float* left, const float* right, double alpha) override;          // LAB_0661b880
    unsigned long InterpolatePose(float* out, const float* left, const float* right, double alpha) override; // LAB_0661b8a0
    unsigned long GetType() override;                                                         // LAB_0661b870
    unsigned long CopySampled(float* out) override;                                           // LAB_06612190
    unsigned long BindMap(unsigned long* map, void* bind) override;                           // FUN_0661b830
    float* GetSampled() override;                                                             // LAB_066121a0

    float m_Sampled[1];                                // +0x3C
    // Retail +0x40: 0xFFFFFFFF at construction, the bound instance's joint type (IEngine+0xC4
    // result [0]) after slot 7 FUN_0661b830, tested `== 2` by the slot 3 wrap-lerp LAB_0661b8a0.
    unsigned long m_JointType;                         // +0x40
};

// Type 2, operator new 0x48, table 06629168: a three-float vector sampled at +0x3C.
struct CVectorTypedChannel : CTypedChannel
{
    explicit CVectorTypedChannel(IChannelOwner* newOwner);
    explicit CVectorTypedChannel(struct CChannelArchetypeObject* newArchetype);

    unsigned long Apply(const float* left, const float* right, double alpha) override;          // LAB_0661b880
    unsigned long InterpolatePose(float* out, const float* left, const float* right, double alpha) override; // LAB_0661cfa0
    unsigned long GetType() override;                                                         // LAB_0661d040
    unsigned long CopySampled(float* out) override;                                           // LAB_066121d0
    float* GetSampled() override;                                                             // LAB_066121a0

    Vector m_Sampled;                                  // +0x3C
};

// Type 4, operator new 0x4C, table 0662912c: a quaternion sampled at +0x3C.
struct CQuatTypedChannel : CTypedChannel
{
    explicit CQuatTypedChannel(IChannelOwner* newOwner);
    explicit CQuatTypedChannel(struct CChannelArchetypeObject* newArchetype);

    unsigned long Apply(const float* left, const float* right, double alpha) override;          // LAB_0661b880
    unsigned long InterpolatePose(float* out, const float* left, const float* right, double alpha) override; // LAB_0661b950
    unsigned long GetType() override;                                                         // LAB_0661b940
    unsigned long CopySampled(float* out) override;                                           // LAB_066121b0
    float* GetSampled() override;                                                             // LAB_066121a0

    Quaternion m_Sampled;                              // +0x3C
};

// Type 6, operator new 0x94, table 066290f0: position + orientation.
struct CPosQuatTypedChannel : CTypedChannel
{
    explicit CPosQuatTypedChannel(IChannelOwner* newOwner);
    explicit CPosQuatTypedChannel(struct CChannelArchetypeObject* newArchetype);

    unsigned long Interpolate(float* out, const float* left, const float* right, double alpha) override;
    unsigned long BindHeader(const PlayHeader* header) override;
    unsigned long Apply(const float* left, const float* right, double alpha) override;
    unsigned long InterpolatePose(float* out, const float* left, const float* right, double alpha) override;
    unsigned long GetType() override;
    unsigned long CopySampled(float* out) override;
    unsigned long SetOverlayPos(const Vector* pos) override;
    unsigned long SetOverlayExtra(const Matrix* extra) override;
    unsigned long AddOverlayPos(const Vector* delta) override;
    float* GetSampled() override;
    unsigned long TouchMapped(Vector* outPos, Vector* outSampledPos) override;
    unsigned long UpdateDeltaRate(float dt) override;
    unsigned long Step(Vector* out, float dt) override;

    Matrix m_Orientation;                              // +0x3C
    Vector m_Delta;                                    // +0x60
    Vector m_StepDelta;                                // +0x6C (LAB_0661c320)
    Vector m_AppliedPos;                               // +0x78
    Quaternion m_AppliedQuat;                          // +0x84

private:
    // Steps the retail functions inline twice (EngBaseTypedChannel.cpp): one sampling pass of
    // LAB_0661c320, and the scaled end frame of LAB_0661bd30.
    void SampleXform(float time, const float** keyA, const float** keyB, float* alpha, Vector* xformed);
    void ScaledFrame(unsigned char last, Vector* out);
};

// Retail sizes, on the 32-bit target the port builds for.
static_assert(sizeof(void*) != 4 || sizeof(CTypedChannel) == 0x3C, "type-8 channel 0x3C");
static_assert(sizeof(void*) != 4 || sizeof(CScalarTypedChannel) == 0x44, "type-1 channel 0x44");
static_assert(sizeof(void*) != 4 || sizeof(CVectorTypedChannel) == 0x48, "type-2 channel 0x48");
static_assert(sizeof(void*) != 4 || sizeof(CQuatTypedChannel) == 0x4C, "type-4 channel 0x4C");
static_assert(sizeof(void*) != 4 || sizeof(CPosQuatTypedChannel) == 0x94, "type-6 channel 0x94");

// &typed+0x08: the 16-byte bind descriptor. CTypedChannel keeps Kind/Sink/SinkContext/Instance
// as four consecutive dwords, which is AnimBindOut's layout on this 32-bit target.
static_assert(offsetof(CTypedChannel, m_Instance) - offsetof(CTypedChannel, m_Kind) == 0xC,
              "bind descriptor is four consecutive dwords");
static_assert(sizeof(AnimBindOut) == 0x10, "bind descriptor is 16 bytes");

// Live typed channels keyed by pointer, also shared by playback records.
using TypedChannelSet = std::set<CTypedChannel*>;

// Animation mixer: bind-key and descriptor maps hold linked evaluation nodes.

struct CMixerNode;

// FUN_0661d0b0 / FUN_0661d0d0 / FUN_0661d0f0: 0x101 dwords on FUN_066152d0's frame, the node
// pointers first and the count at +0x400. No bound check in retail.
struct MixerStack
{
    CMixerNode* m_Nodes[0x100];
    unsigned long m_Count;

    // FUN_0661d0b0. Defined in EngBaseMixer.cpp.
    void Push(CMixerNode* node);
    // FUN_0661d0d0. Defined in EngBaseMixer.cpp.
    CMixerNode* Pop();
    // FUN_0661d0f0. Defined in EngBaseMixer.cpp.
    void Evaluate(float* out, unsigned long kind);
};

// The value of the inner map (node +0x1C): head, tail, count, and at +0xC the blend
// duration FUN_06616090 records and FUN_066152d0 reads back.
struct MixerList
{
    CMixerNode* m_Head;
    CMixerNode* m_Tail;
    unsigned long m_Count;
    float m_BlendDuration;

    // Mixer list primitives (EngBaseMixer.cpp).
    void Unlink(CMixerNode* node);
    void UnlinkAndFree(CMixerNode* node);
    void FreeList();
    void UnlinkParentBlend(CMixerNode* node, unsigned char outer);
};

// Nodes have no virtual destructor; MixerFreeNode deallocates their storage directly.
struct CMixerNode
{
    // Slot 0: advance by Dt; 1 means "finished".
    virtual unsigned long Tick(float dt) = 0;
    // Slot 1: write this node's value into Out, popping any inputs it needs from Stack.
    // FUN_0661d0f0 enters it with a tail jump.
    virtual void Evaluate(float* out, MixerStack* stack) = 0;
    // Slot 2: advance the sampled delta rate; blend and overlay nodes ignore Dt.
    virtual void UpdateDeltaRate(float dt) = 0;
    // Slot 3: sample displacement into Out and return its address.
    virtual Vector* SampleDisplacement(Vector* out, float dt) = 0;

    unsigned long m_Type;     // +0x04: 0 leaf, 1 blend, 2 overlay
    CMixerNode* m_Prev;       // +0x08
    CMixerNode* m_Next;       // +0x0C
    unsigned char m_Remove;  // +0x10: FUN_066152d0's third pass unlinks and frees these
};

// operator_new(0x18), vtable PTR_LAB_06629228 (built by FUN_06616090).
struct CMixerLeaf : CMixerNode
{
    CTypedChannel* m_Typed;   // +0x14

    unsigned long Tick(float dt) override;                    // LAB_0661d110
    void Evaluate(float* out, MixerStack* stack) override;   // LAB_0661d120
    void UpdateDeltaRate(float dt) override;
    Vector* SampleDisplacement(Vector* out, float dt) override;
};

// operator_new(0x48), vtable PTR_LAB_06629210 (built by FUN_06616090 and FUN_066152d0).
struct CMixerBlend : CMixerNode
{
    float m_Time;             // +0x14
    float m_Duration;         // +0x18
    float m_InvDuration;      // +0x1C
    // +0x20, a byte: bit 0 "drop the outgoing side when done" (FUN_066152d0),
    // bit 1 "carry the root's position through the blend".
    unsigned char m_Flags;
    Vector m_PoseStart;       // +0x24: IEngine+0x90 of the root when the blend was attached
    Vector m_PoseRate;        // +0x30: predecessor's slot 3 over the duration, times InvDuration
    Vector m_PoseCtrl;        // +0x3C: new leaf's slot 3 times InvDuration, minus m_PoseRate

    unsigned long Tick(float dt) override;                    // LAB_0661d130
    void Evaluate(float* out, MixerStack* stack) override;   // LAB_0661d160
    void UpdateDeltaRate(float dt) override;
    Vector* SampleDisplacement(Vector* out, float dt) override;
};

// operator_new(0x34), FUN_0661d5b0, vtable PTR_FUN_06629518: the value the target had when
// the first blend was attached, replayed as the bottom of the stack.
struct CMixerOverlay : CMixerNode
{
    unsigned long m_Count;    // +0x14: dwords LAB_0661d710 copies (1/2/3/4/7, 0 = none)
    float m_Values[7];        // +0x18

    explicit CMixerOverlay(const AnimBindOut* desc);         // FUN_0661d5b0

    unsigned long Tick(float dt) override;                    // FUN_0661d700
    void Evaluate(float* out, MixerStack* stack) override;   // LAB_0661d710
    void UpdateDeltaRate(float dt) override;
    Vector* SampleDisplacement(Vector* out, float dt) override;
};

// FUN_06612b20, the inner map's ordering.
struct AnimBindLess
{
    bool operator()(const AnimBindOut& left, const AnimBindOut& right) const;
};

using MixerDescMap = std::map<AnimBindOut, MixerList, AnimBindLess>;
// Retail compares the outer key as a signed int (FUN_06614f70).
using MixerKeyMap = std::map<long, MixerDescMap>;

// Playback value: track channels, root instance, longest channel and retained script.
struct AnimPlayback
{
    AnimNameEntry* m_Name;                 // +0x00: set by FUN_06611f90
    EngineInstance* m_Root;                // +0x04: -1 until FUN_066124e0 binds it
    // +0x08: VC6 vector (allocator byte, First +0xC, Last +0x10, End +0x14) of the channels
    // FUN_06611f90 created, one per track, minus the ones FUN_066124e0 failed to bind.
    std::vector<CTypedChannel*> m_Typed;
    CTypedChannel* m_LongestTyped;          // +0x18: set by FUN_066124e0, 0 when none bound
    CAnimScript* m_Script;                  // +0x1C: set by LAB_06614920

    // Playback overlay writers (EngBaseMixer.cpp). Inner is the playback root's entry in the
    // mixer map (FUN_06614f70 on playback+4).
    void WriteOverlayPos(const Vector* pos, MixerDescMap* inner);
    void AddOverlayPos(const Vector* delta, MixerDescMap* inner);

    // FUN_06612a00. Defined in EngBaseAnim.cpp.
    void FreeTyped();

    // FUN_06611f90. Defined in EngBaseAnim.cpp.
    void CloneTypedChannels(AnimNameEntry* entry);

    // FUN_06612250. Defined in EngBaseAnim.cpp.
    unsigned long FilterTyped(IChannel* filter);

    // FUN_066122a0. Defined in EngBaseAnim.cpp.
    unsigned long HasTyped(void* object);

    // FUN_066122d0. Defined in EngBaseAnim.cpp.
    unsigned long TouchMappedTyped(Vector* outPos, Vector* outSampledPos);

    // FUN_066128f0. Defined in EngBaseAnim.cpp.
    void StopTyped();

    // FUN_06612920. Defined in EngBaseAnim.cpp.
    void ApplyTyped();

    // FUN_066126e0. Defined in EngBaseAnim.cpp.
    unsigned long EvalTyped(unsigned long flags, float start, float speed,
                            unsigned long blendDurationBits, unsigned long scaleBits,
                            unsigned long translationScaleBits, const ::Transform* transform);

    // FUN_066127e0. Defined in EngBaseAnim.cpp.
    unsigned long EvalStoredTyped();

    // FUN_06612940. Defined in EngBaseAnim.cpp.
    CTypedChannel* FindTypedByHeader(const AnimBindOut* header);

    // FUN_066129c0. Defined in EngBaseAnim.cpp.
    void SetTypedTime(float time);

    // FUN_066129f0. Defined in EngBaseAnim.cpp.
    float StoredDuration();

                                   // FUN_06612a70
    void WriteOverlayOrient(const Matrix* mat, MixerDescMap* inner);

    // FUN_066124e0 (thiscall). Defined in EngBaseAnim.cpp.
    void BindTracks(EngineInstance* root, void* sink, void* sinkContext);
};

// Retail Animation+0x14: playback id -> record. FUN_06614580 / FUN_06612e70 compare the key
// signed.
using AnimPlaybackMap = std::map<long, AnimPlayback>;

// Animation exposes four facets sharing the aggregate's controlling unknown.
struct CAnimation2Facet : IAnimation2
{
    unsigned long DACOM_API SetOverlayPos(unsigned long playbackID, const Vector* pos) override;
    unsigned long DACOM_API SetOverlayExtra(unsigned long playbackID, const Matrix* extra) override;
    unsigned long DACOM_API AddOverlayPos(unsigned long playbackID, const Vector* delta) override;
};

// IChannel @ Animation +8 (slots 3..18 of 06629370: LAB_06615950 .. LAB_06616a80).
struct CAnimationChannelFacet : IChannel
{
    unsigned long DACOM_API CreateTyped(void* owner, unsigned long type, void* bindA,
                                        void* bindB) override;
    unsigned long DACOM_API CreateFromObject(void* object, void* bindA, void* bindB) override;
    unsigned long DACOM_API Destroy(unsigned long key) override;
    unsigned long DACOM_API GetObject(unsigned long key, void** out) override;
    unsigned long DACOM_API Play(unsigned long key, float* time) override;
    unsigned long DACOM_API StopGraph(unsigned long key) override;
    float DACOM_API GetDuration(unsigned long key) override;
    unsigned long DACOM_API Blend(unsigned long key, float duration) override;
    Genresult DACOM_API SetUser(unsigned long key, unsigned long user) override;
    float DACOM_API GetUser(unsigned long key) override;
    Genresult DACOM_API SetOverlayPos(unsigned long key, const Vector* pos) override;
    Genresult DACOM_API SetOverlayExtra(unsigned long key, const Matrix* extra) override;
    unsigned long DACOM_API InMixer(unsigned long key) override;
    unsigned long* DACOM_API GetHeader(unsigned long* out, unsigned long key) override;
    Genresult DACOM_API AddOverlayPos(unsigned long key, const Vector* delta) override;
    Genresult DACOM_API GetMapped(unsigned long key, unsigned char* out) override;
};

struct CAnimationObject : CAnimation2Facet, IAggregateComponent, CAnimationChannelFacet, IRootData
{
    // Retail +0x10: the next playback id, seeded with 0xED by FUN_06616c10.
    unsigned long m_NextPlaybackID;
    // No retail ABI: retail holds the three trees below in place (VC6 _Tree, 0x14 bytes each:
    // allocator and comparator bytes, head node, nil node, _Multi, _Size; constructed by
    // FUN_06616c10). The port holds them through pointers so the object keeps its 0x60 size
    // under every iterator-debug level; allocated by CAnimationFactory::CreateInstance, released
    // by DestroyLists. Each pointer sits in the tree's first word; the four words after it are
    // the rest of retail's tree and are not used.
    // Retail +0x14: the playback map.
    AnimPlaybackMap* m_Playbacks;
    unsigned m_PlaybacksHeadSlot;   // +0x18 retail: head node*
    unsigned m_PlaybacksNilSlot;    // +0x1C retail: nil node*
    bool m_PlaybacksMulti;          // +0x20 retail: _Multi
    unsigned m_PlaybacksSize;       // +0x24 retail: _Size
    // Retail +0x28: the typed-channel set.
    TypedChannelSet* m_Channels;
    unsigned m_ChannelsHeadSlot;    // +0x2C
    unsigned m_ChannelsNilSlot;     // +0x30
    bool m_ChannelsMulti;           // +0x34
    unsigned m_ChannelsSize;        // +0x38
    // Retail +0x3C: the mixer map.
    MixerKeyMap* m_Mixers;
    unsigned m_MixersHeadSlot;      // +0x40
    unsigned m_MixersNilSlot;       // +0x44
    bool m_MixersMulti;             // +0x48
    unsigned m_MixersSize;          // +0x4C
    IDAComponent* m_Controller;    // +0x50: desc +8 (the aggregating outer) or &Inner
    CAnimationInner m_Inner;       // +0x54

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override; // LAB_0661a980 (+0x00)
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
    void* DACOM_API OpenScript(IFileSystem* fileSystem) override;
    Genresult DACOM_API CloseScript(void* script) override;
    float DACOM_API GetScriptDuration(void* script) override;
    float DACOM_API GetNamedDuration(void* script, const char* name) override;
    Genresult DACOM_API EnumScriptNames(AnimNameProc callback, void* script, void* context) override;
    Genresult DACOM_API FindScriptName(AnimChannelProc callback, void* script, const char* name,
                                        void* context) override;
    unsigned long DACOM_API PlayScript(void* script, InstanceIndex root, const char* name, void* sink,
                                         void* sinkContext) override;
    Genresult DACOM_API DestroyScript(void* script) override;
    unsigned long DACOM_API EvalPlayback(unsigned long playbackID, unsigned long flags, float time,
                                         float speed, void* blendDuration, void* scale,
                                         void* translationScale, const Transform* xform) override;
    unsigned long DACOM_API EvalStored(unsigned long playbackID) override;
    unsigned long DACOM_API ApplyChannels(unsigned long playbackID) override;
    unsigned long DACOM_API StopPlayback(unsigned long playbackID) override;
    unsigned long DACOM_API StopChannels(unsigned long playbackID, void* unused) override;
    float DACOM_API GetStoredDuration(unsigned long playbackID) override;
    unsigned long DACOM_API FilterObjects(void* filter) override;
    unsigned long DACOM_API HasObject(unsigned long playbackID, void* object) override;
    unsigned long DACOM_API TouchMapped(unsigned long playbackID, Vector* outPos,
                                        Vector* outSampledPos) override;
    unsigned long DACOM_API GetFirstInstanceField(unsigned long playbackID, unsigned long* out) override;
    unsigned long DACOM_API GetDurationIfNamed(unsigned long playbackID, float* out) override;
    unsigned long DACOM_API GetNamedDurationOut(void* script, const char* name, float* out) override;
    unsigned long DACOM_API FindObject(unsigned long playbackID, void* query) override;
    unsigned long DACOM_API MixerWalk(unsigned long key, float dt) override;  // LAB_06616800 (+0x6C, EngBaseMixer.cpp)
    unsigned long DACOM_API MixerWalkAll(float dt) override;                  // LAB_066157f0 (+0x70, EngBaseMixer.cpp)
    void* DACOM_API CreateEmptyScript() override;
    unsigned long DACOM_API AddScriptNames(void* script, IFileSystem* fileSystem, const char** names,
                                           int count) override;
    unsigned long DACOM_API RemoveScriptNames(void* script, const char** names, int count) override;
    unsigned long DACOM_API EnumFsScripts(AnimNameProc callback, IFileSystem* fileSystem, void* context) override;
    unsigned long DACOM_API HasScriptName(void* script, const char* name) override;
    unsigned long DACOM_API GetScriptNameCount(void* script, unsigned long* out) override;
    unsigned long DACOM_API EnumObjects(AnimObjectProc callback, unsigned long playbackID,
                                         void* context) override;
    unsigned long DACOM_API RegisterHandle(unsigned long key) override;
    unsigned long DACOM_API HasHandle(unsigned long key, unsigned char* out) override;
    unsigned long DACOM_API HasAnyHandle(unsigned long key) override;

    // IAggregateComponent @ +4, slot 3 (LAB_06616d40).
    Genresult DACOM_API Initialize() override;
    // IRootData @ +0xC, slot 3 (LAB_06614b30).
    unsigned char DACOM_API Eval(unsigned long playbackID, Vector* outSampledPos, unsigned long flags,
                                 float time, float speed, void* blendDuration, void* scale,
                                 float translationScale) override;

    // Mixer maps on the Animation object (EngBaseMixer.cpp).
    MixerDescMap* MixerFindKey(long key);            // FUN_06614f70 (thiscall)
    MixerDescMap* MixerFindOrAddKey(long key);       // FUN_06614e20 (thiscall)
    void MixerDestroyAll();                           // FUN_06616d90 (+0x3C part)
    // FUN_066152d0 (thiscall; this is not read).
    void MixerWalkPlayback(const AnimBindOut* desc, MixerList* list, float dt);
    // FUN_06616090 (thiscall).
    void MixerBlendAttach(CTypedChannel* typed, float duration, unsigned long flags);
    // FUN_06615ec0 (thiscall).
    void MixerUnbindTyped(CTypedChannel* typed);

    // Playbacks and channels (EngBaseAnimComponent.cpp). The facet classes call them, so they
    // are public.
    // FUN_06614580 (thiscall).
    unsigned char FindPlayback(unsigned long key, AnimPlayback** out);
    // The shared tail IChannel::CreateTyped and CreateFromObject inline.
    unsigned long BindAndInsertChannel(CTypedChannel* typed, void* bindA, void* bindB,
                                       unsigned char freeOnRefusal);
    // The channel-set lookup the IChannel methods inline: the channel whose pointer is Key, or
    // null for the key 0xFFFFFFFF or a key not in the set.
    CTypedChannel* FindTypedChannel(unsigned long key);
    // The work of the destructor FUN_06616d90 (thiscall): the handle list, the mixer map, the
    // channel set and the playback map.
    void DestroyLists();
};

// Hardpoint and g_EngineComponent facets share a cache and nondelegating inner unknown.
struct CHardpointObject : IHardpoint, IEngineComponent
{
    unsigned long m_LookupCount;
    unsigned long m_CacheHits;
    HardpointMap m_Archetypes;
    unsigned long Field_0x24; // +0x24 zeroed by the ctor (FUN_06625c70, .text:06625cd7); nothing else reads or writes
                              // it
    HardpointMap::iterator m_CachedNode;
    unsigned char m_CacheValid;
    IEngine* m_Engine;
    IDAComponent* m_Controller;    // desc +8 (the aggregating outer) or &Inner
    CHardpointInner m_Inner;

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override; // FUN_06627f40 (+0x00)
    unsigned long DACOM_API AddRef() override;                                // FUN_06627f50 (+0x04)
    unsigned long DACOM_API Release() override;                               // FUN_06627f60 (+0x08)
    unsigned long DACOM_API GetHardpoint(ArchetypeIndex handle, HardpointKey const* key,
                                         void* out) override;
    unsigned long DACOM_API AddHardpoint(ArchetypeIndex handle, HardpointKey const* key,
                                         const void* data) override;
    Genresult DACOM_API EnumerateHardpoints(HardpointEnumProc callback, ArchetypeIndex handle,
                                          void* context) override;
    unsigned long DACOM_API ConnectHardpoints(InstanceIndex instA, HardpointKey const* keyA, InstanceIndex instB,
                                              HardpointKey const* keyB) override;
    char const* DACOM_API FindHardpoint(ArchetypeIndex handle, unsigned long const* crc) override;
    // IEngineComponent @ +4 (this = obj+4 in retail).
    int DACOM_API Initialize() override;                                                          // LAB_06625e00 (+0x0C)
    int DACOM_API CreateArchetype(ArchetypeIndex archetype, IFileSystem* fileSystem) override;     // LAB_06625e60 (+0x10)
    int DACOM_API DuplicateArchetype(ArchetypeIndex newArchetype, ArchetypeIndex oldArchetype) override; // LAB_06626b90 (+0x14)
    int DACOM_API DestroyArchetype(ArchetypeIndex archetype) override;                            // LAB_06626a30 (+0x18)
    int DACOM_API QueryArchetype(ArchetypeIndex archetype, const char* iid, void** out) override; // LAB_06626cf0 (+0x1C)
    int DACOM_API CreateInstance(InstanceIndex instance, ArchetypeIndex archetype) override;      // LAB_06626cd0 (+0x20)
    int DACOM_API DestroyInstance(InstanceIndex instance) override;                               // 06612160 (+0x24)
    int DACOM_API UpdateInstance(InstanceIndex instance, void* arg) override;                     // 06626ce0 (+0x28)
    int DACOM_API QueryInstance(InstanceIndex instance, const char* iid, void** out) override;    // LAB_06626cf0 (+0x2C)
    int DACOM_API Notify(void* arg) override;                                                     // 06612160 (+0x30)

    // FUN_06625c70. Defined in EngBaseHardPoint.cpp.
    void Construct();

    // FUN_06625d00 (thiscall). Defined in EngBaseHardPoint.cpp.
    void Destroy();

private:
    // The cached lookup every IHardpoint / IEngineComponent method inlines (EngBaseHardPoint.cpp).
    HardpointMap::iterator Lookup(ArchetypeHandle* handle);
};

// g_ChannelArchetype, operator_new(0x20). LAB_0661d8d0 loads a 0xC-byte Header plus a Frames blob.
struct CChannelArchetypeObject : IChannelArchetype
{
    unsigned long m_FrameCount;
    float m_SampleRate;
    unsigned long m_Flags;
    unsigned char* m_Frames;
    unsigned long m_Stride;
    float m_Duration;
    unsigned long m_RefCount;

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
    Genresult DACOM_API Load(IFileSystem* fileSystem) override;
    Genresult DACOM_API GetDuration(float* out) override;
    Genresult DACOM_API GetFlags(unsigned long* out) override;
    Genresult DACOM_API Sample(float time, const unsigned char** outA, const unsigned char** outB,
                                float* alpha) override;
    Genresult DACOM_API SamplePair(float time, const unsigned char** outLo,
                                    const unsigned char** outHi, float* timeLo, float* timeHi,
                                    float* alpha) override;
    Genresult DACOM_API GetFrame(unsigned char last, const unsigned char** out) override;
    Genresult DACOM_API CollectRange(float time0, float time1, float* outKeys,
                                        unsigned long capacity, unsigned long* count) override;
    Genresult DACOM_API CollectAt(float time, float* outKeys, unsigned long capacity,
                                     unsigned long* count) override;

    // FUN_0661d730. Defined in EngBaseChannelArch.cpp.
    void InnerCtor();

    // FUN_0661d750. Defined in EngBaseChannelArch.cpp.
    void Teardown();

    // FUN_0661d7a0. Defined in EngBaseChannelArch.cpp.
    const unsigned char* FramePayload(unsigned long index) const;

    // FUN_0661d820. Defined in EngBaseChannelArch.cpp.
    double FrameTime(unsigned long index) const;

    // FUN_0661d820. Defined in EngBaseChannelArch.cpp.
    unsigned long FrameIndexAt(float time) const;

    // FUN_0661db70. Defined in EngBaseChannelArch.cpp.
    void DecompressFrames();

    // FUN_0661e3d0. Defined in EngBaseChannelArch.cpp.
    unsigned long RelocatedKey(unsigned long index) const;
};

void EngBaseFdump(int flags, const char* file, int line, const char* kind, const char* message);

void RegisterEngBaseComponents();

// ---- File-scope helpers shared between the EngBase source files ---------------------------

struct IFileSystem;


// Local copy of DALib FFileSystemAggDesc (0x34). Do not include DALib.h.
struct EngBaseFileSystemDesc
{
    unsigned long size;
    const char* componentName;
    const char* backendName;
    const char* dataPath;
    unsigned long access;
    unsigned long shareMode;
    unsigned long security;
    unsigned long creation;
    unsigned long flags;
    unsigned long templateFile;
    unsigned long parent;
    unsigned long extra;
    unsigned long findHandle;
};

static_assert(sizeof(EngBaseFileSystemDesc) == 0x34, "FileSystem AGGDESC 0x34");

struct InnerIIDEntry
{
    const char* iid;
    long offset;
};

struct AnimHandleNode
{
    AnimHandleNode* next;
    unsigned long key;
};

// EngBase.cpp
Genresult MathQuatToMatrix(CI3DMathEngine* math, Matrix* dst, const Quaternion* a);
char* FormatFdumpMessage(char* buffer, const char* format, ...);
int DACOM_API EngBaseAggregationHook(void* desc);
int FileSystemOpenNode(IFileSystem* fileSystem, const char* name);
int FileSystemFindFirst(IFileSystem* fileSystem, const char* pattern, WIN32_FIND_DATAA* findData);
int FileSystemFindNext(IFileSystem* fileSystem, int findHandle, WIN32_FIND_DATAA* findData);
void FileSystemFindClose(IFileSystem* fileSystem, int findHandle);
void MathMulMatrix3(CI3DMathEngine* math, Matrix* out, const Matrix* left, const Matrix* right);
void MathTransformVec(CI3DMathEngine* math, Vector* out, const Matrix* rotation, const Vector* in);

// EngBaseTypedChannel.cpp
bool IsTypedChannelType(unsigned long type);
CTypedChannel* NewTypedChannelWithOwner(unsigned long type, IChannelOwner* owner);
CTypedChannel* NewTypedChannelWithArchetype(unsigned long type, CChannelArchetypeObject* archetype);

// EngBaseAnim.cpp
extern const char* const g_FdumpFileAnim;
extern AnimHandleNode* g_AnimHandleHead;
unsigned long LoadAnimScriptNames(CAnimScript* script, IFileSystem* fileSystem);
unsigned long LoadAnimScriptsByNameList(CAnimScript* script, IFileSystem* fileSystem,
                                       const char** names, int count);
AnimNameEntry* FindAnimName(CAnimScript* script, unsigned long crc);
bool FindAnimHandle(unsigned long key);
unsigned long RegisterAnimHandle(unsigned long key);
void UnregisterAnimHandle(unsigned long key);

// EngBaseAnimComponent.cpp
Genresult InnerQueryTable(void* object, const char* iid, void** out,
                          const InnerIIDEntry* table);

// EngBaseEngine.cpp
extern ArchetypeHandle* const g_InvalidArchetype;
void FillFileSystemDesc(EngBaseFileSystemDesc* desc, const char* path, const char* backend);

// ---- Shared with EngBaseMixer.cpp -------------------------------------------------------------

// DAT_0662acec: the IEngine the Animation component QIs in LAB_06616d40.
extern CEngineObject* g_AnimEngine;
// FUN_06628190: create a 3DMathEngine through DACOM (no caching, no tests).
CI3DMathEngine* Create3DMathEngine();
// Create-on-first-use over FUN_06628190. Retail caches it per call site
// (DAT_0662ace8 / DAT_0662b0f8 / DAT_0662acf4 / DAT_0662ace0 / DAT_0662b1b0); one cache serves
// the ported sites except FUN_0661f250 (DAT_0662b178) and the joint helpers (DAT_0662b1b0),
// which have their own.
CI3DMathEngine* Acquire3DMathEngine();

                 // FUN_0661b070
            // FUN_0661b420

                             // FUN_06617220
                      // FUN_06617260
                                             // FUN_066172c0
 // FUN_066156f0
void MixerFreeNode(CMixerNode* node);                                             // FUN_066281d0

                            // FUN_06612b80
                                 // FUN_06612c60
