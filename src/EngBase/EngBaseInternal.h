// Internal declarations of the engine and animation core: the Engine, Animation, Hardpoint and
// g_ChannelArchetype components, the archetype and instance tree, scripts, typed channels, the
// mixer nodes and playbacks.
//
// Interface methods are __stdcall (this on the stack); the C helpers are __cdecl. The public
// interfaces (IEngine, IAnimation2, IChannel, IHardpoint) are in src/include/EngBase/EngBase.h.
//
// Retail: EngBase.dll.

#pragma once

#include "DACOM/DACOM.h"
#include "LuaProfile/LuaProfile.h"
#include "EngBase/EngBase.h"
#include "X86Math/X86Math.h"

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
    Genresult DACOM_API CreateInstance(Aggdesc* desc, void** out) override; // LAB_06625380 (EngineObject.cpp)
};

struct CAnimationFactory : CDacomFactory
{
    Genresult DACOM_API CreateInstance(Aggdesc* desc, void** out) override; // FUN_0661a750 (AnimationObject.cpp)
};

struct CHardpointFactory : CDacomFactory
{
    Genresult DACOM_API CreateInstance(Aggdesc* desc, void** out) override; // FUN_06627c40 (HardpointObject.cpp)
};

struct CChannelArchetypeFactory : CDacomFactory
{
    Genresult DACOM_API CreateInstance(Aggdesc* desc, void** out) override; // LAB_0661e800 (ChannelArch.cpp)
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

    // FUN_066235d0. Defined in EngineObject.cpp.
    void Insert(unsigned long* count, const char* name, IDAComponent* object);
};

inline IEngineComponent* AsEngineComponent(IDAComponent* object)
{
    return static_cast<IEngineComponent*>(object);
}

// Parts of a split header, included in place.
#include "EngineObject.h"

#include "AnimationObject.h"

#include "TypedChannel.h"

#include "HardpointObject.h"

#include "ChannelArch.h"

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

// TypedChannel.cpp
bool IsTypedChannelType(unsigned long type);
CTypedChannel* NewTypedChannelWithOwner(unsigned long type, IChannelOwner* owner);
CTypedChannel* NewTypedChannelWithArchetype(unsigned long type, CChannelArchetypeObject* archetype);

// Anim.cpp
extern const char* const g_FdumpFileAnim;
extern AnimHandleNode* g_AnimHandleHead;
unsigned long LoadAnimScriptNames(CAnimScript* script, IFileSystem* fileSystem);
unsigned long LoadAnimScriptsByNameList(CAnimScript* script, IFileSystem* fileSystem,
                                       const char** names, int count);
AnimNameEntry* FindAnimName(CAnimScript* script, unsigned long crc);
bool FindAnimHandle(unsigned long key);
unsigned long RegisterAnimHandle(unsigned long key);
void UnregisterAnimHandle(unsigned long key);

// AnimationObject.cpp
Genresult InnerQueryTable(void* object, const char* iid, void** out,
                          const InnerIIDEntry* table);

// EngineObject.cpp
extern ArchetypeHandle* const g_InvalidArchetype;
void FillFileSystemDesc(EngBaseFileSystemDesc* desc, const char* path, const char* backend);

// ---- Shared with Mixer.cpp -------------------------------------------------------------

// DAT_0662acec: the IEngine the Animation component QIs in LAB_06616d40.
extern CEngineObject* g_AnimEngine;
// FUN_06628190: create a 3DMathEngine through DACOM (no caching, no tests).
CI3DMathEngine* Create3DMathEngine();
// Create-on-first-use over FUN_06628190. Retail caches it per call site
// (DAT_0662ace8 / DAT_0662b0f8 / DAT_0662acf4 / DAT_0662ace0 / DAT_0662b1b0); one cache serves
// the ported sites except FUN_0661f250 (DAT_0662b178) and the joint helpers (DAT_0662b1b0),
// which have their own.
CI3DMathEngine* Acquire3DMathEngine();

void MixerFreeNode(CMixerNode* node);                                             // FUN_066281d0
