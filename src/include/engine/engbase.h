// The public DACOM contracts of EngBase.dll and Deformable2.dll: IEngine, IEngineComponent,
// IAnimation2, IChannel, IHardpoint, IChannelArchetype and IDeformable with their descriptor
// records.
//
// EngineName is the name wrapper (handle at +0, CRC at +4) that CreateCompound and FindArchetype
// take. IEngineInstance and the instance and archetype indices are in engine_instance.h.
//
// Retail: EngBase.dll and Deformable2.dll.

#pragma once


#include "dacom.h"
#include "engine/engine_instance.h" // IEngineInstance, InstanceIndex, ArchetypeIndex
#include "bit_cast.h"

struct IFileSystem;
struct IChannelArchetype;

#include <cstddef>
#include <cstring>


// CreateCompound / FindArchetype name wrapper (handle+0 / CRC+4).
struct EngineName
{
    const char* text;
    unsigned long crc;
};

// The aggregate descriptor EngBase's load_engine_components (LAB_0661f930) builds on the stack
// for every engine component it creates from a profile line; the component factories check
// size == 0x18 and the name.
struct AggDesc18
{
    unsigned long size;             // +0x00 0x18
    const char* name;               // +0x04 the component's registered name
    IDAComponent* outer;            // +0x08 the controlling outer (the engine), or null
    IDAComponent** innerOut;        // +0x0C receives the component's inner IDAComponent
    const char* value;              // +0x10 the profile line's value text
    IDAComponent* systemContainer;  // +0x14
};
static_assert(sizeof(AggDesc18) == 0x18, "engine aggregate descriptor is 0x18 bytes");

// Joint payload contains 23 DWORDs; mixed values are copied without numeric conversion.
static const unsigned long ENGINE_JOINT_PAYLOAD_DWORDS = 0x17;

// The joint kinds: EngineJointBlock::Type, the first dword of a Hardpoints record
// (HardpointData::Type) and what EngBase maps the hardpoint type names "Fix", "Pris", "Rev",
// "Cyl", "Sphere", "Trans" and "Loose" to.
enum EngineJointType
{
    JOINT_TYPE_FIX = 0,
    JOINT_TYPE_PRIS = 1,
    JOINT_TYPE_REV = 2,
    JOINT_TYPE_CYL = 3,
    JOINT_TYPE_SPHERE = 4,
    JOINT_TYPE_TRANS = 5,
    JOINT_TYPE_LOOSE = 6,
};

// The joint block of an instance: the payload CreateJoint copies in and GetInstanceRelative
// (slot 49) hands out, null for a root. EngBase keeps it as raw dwords at instance +0x5C and
// writes Type = 0xFFFFFFFF for no joint. Layout as Common reads it (FUN_062940c0 builds a
// revolute block, CEGun and PhySys read it); which of the fields a joint type uses varies:
// EngBase's fixed joint takes its translation from +0x10, Deformable2's sphere test reads the
// vector at +0x10 as an axis.
struct EngineJointBlock
{
    unsigned long type;   // +0x00  EngineJointType
    Vector parentPos;     // +0x04  the parent hardpoint position
    Vector childPos;      // +0x10  the child hardpoint position
    Matrix orient;        // +0x1c  parent * child hardpoint orientation
    // +0x40..+0x58: seven dwords with two layouts, one per kind of joint. EngBase and Common
    // use the hinge form; the character code in Deformable2 (IK) reads the limit form.
    union
    {
        struct
        {
            Vector axis;  // +0x40  the rotation axis in that frame
            float minimum;    // +0x4c  angle limits
            float maximum;    // +0x50
            // +0x54 / +0x58 are never written by FUN_062940c0 (stack garbage in retail); a
            // revolute joint does not use them.
            // min2 / max2: second limit pair, low and high (Cyl: slide); never written for Rev
            // (FUN_062940c0). Declared as dwords: common_cattachment.cpp zeroes them with integer
            // stores, and a float store of 0 compiles to a different instruction sequence there.
            unsigned long min2;   // +0x54
            unsigned long max2;   // +0x58
        };
        struct
        {
            float rollMin;   // +0x40  Euler limits (Sphere joints, Deformable2 IkEulerClamp)
            float rollMax;   // +0x44
            float unused48;  // +0x48
            float yawMin;    // +0x4c
            float yawMax;    // +0x50
            float pitchMin;  // +0x54
            float pitchMax;  // +0x58
        };
    };
};
static_assert(sizeof(EngineJointBlock) == ENGINE_JOINT_PAYLOAD_DWORDS * sizeof(unsigned long),
              "FEngineJointBlock is the whole IEngine joint block");

struct IEngine : IDAComponent
{
    virtual Genresult DACOM_API LoadEngineComponents(IDAComponent* systemContainer) = 0; // 3 +0x0C
    virtual unsigned long DACOM_API EnumerateEngineComponents(
        int(__cdecl* callback)(const char*, void*)) = 0;                                 // 4
    virtual Genresult DACOM_API NotifyEngineComponents(void* arg) = 0;                 // 5
    virtual Genresult DACOM_API SetSearchPath(const char* path) = 0;                     // 6
    virtual Genresult DACOM_API QuerySearchPath(char* dest, unsigned long maxChars) = 0; // 7
    virtual Genresult DACOM_API SetFilesystem(IDAComponent* newPath) = 0;                 // 8
    virtual Genresult DACOM_API GetSearchPath(IDAComponent** out) = 0;                  // 9
    // 10 -- Factory (null: DACOM for an absolute path, else the search path) creates the
    // file system for Path through its CreateInstance.
    virtual Genresult DACOM_API CreateFileSystem(const char* path, IFileSystem** out,
                                                IComponentFactory* factory) = 0;        // 10
    virtual ArchetypeIndex DACOM_API CreateCompoundArchetype(EngineName* name) = 0;    // 11
    virtual ArchetypeIndex DACOM_API CreateArchetypeHandle(EngineName* name,
                                                           IFileSystem* fileSystem) = 0; // 12
    virtual ArchetypeIndex DACOM_API DuplicateArchetype(ArchetypeIndex archIn,
                                                  EngineName* name) = 0;               // 13
    virtual unsigned long DACOM_API AddRefHandle(ArchetypeIndex handle) = 0;             // 14
    virtual unsigned long DACOM_API ReleaseHandle(ArchetypeIndex handle) = 0;            // 15
    // LAB_06621850 RET 0xC: Out is the FIRST argument ([ESP+8]), Handle the second
    // ([ESP+0xC]) -- same order as slot 26; FUN_06622860 pushes Handle, &Out, this.
    virtual EngineName* DACOM_API GetArchetypeName(EngineName* out,
                                                    ArchetypeIndex handle) = 0;         // 16
    virtual ArchetypeIndex DACOM_API FindArchetype(EngineName* name) = 0;                // 17
    // 18 -- FUN_06621350: IEngineComponent::QueryArchetype(Archetype, Iid, Out) on every engine
    // component until one answers >= 0.
    virtual Genresult DACOM_API QueryEngineComponent(ArchetypeIndex archetype, const char* iid,
                                                     void** out) = 0;                   // 18
    virtual unsigned long DACOM_API IsCompoundArchetype(ArchetypeIndex handle) = 0;       // 19
    // LAB_06622360: walks the ARCHETYPE handle's constraint records (+0x2C, stride 0x64);
    // Callback is cdecl (parent part handle, child part handle, record + 8, ctx), AL 0 stops.
    virtual Genresult DACOM_API EnumerateArchetypeConstraints(
        ArchetypeIndex handle,
        int(__cdecl* callback)(ArchetypeIndex, ArchetypeIndex, void*, void*),
        void* context) = 0;                                                              // 20
    // Callback is cdecl (parent, childHandle, 0, ctx) — retail FUN_066223b0.
    virtual Genresult DACOM_API EnumerateArchetypeChildren(
        ArchetypeIndex handle,
        int(__cdecl* callback)(ArchetypeIndex, ArchetypeIndex, int, void*),
        void* context) = 0;                                                              // 21
    // 22 / 23 / 28: Callbacks null -> the engine's own IEngineInstance (FInstanceTransform).
    virtual InstanceIndex DACOM_API CreateInstanceFromName(EngineName* name,
                                                           IFileSystem* fileSystem,
                                                           IEngineInstance* callbacks) = 0; // 22
    virtual InstanceIndex DACOM_API CreateInstance(ArchetypeIndex handle,
                                                   IEngineInstance* callbacks) = 0;     // 23
    virtual Genresult DACOM_API DestroyInstance(InstanceIndex instance) = 0;            // 24
    virtual ArchetypeIndex DACOM_API GetInstanceArchetype(InstanceIndex instance) = 0;  // 25
    virtual EngineName* DACOM_API GetInstanceName(EngineName* out,
                                                   InstanceIndex instance) = 0;         // 26
    virtual Genresult DACOM_API UpdateInstance(InstanceIndex instance, unsigned long flags,
                                              void* arg) = 0;                           // 27
    virtual Genresult DACOM_API SetInstanceTransform(InstanceIndex instance,
                                                     IEngineInstance* callbacks) = 0;   // 28
    virtual Genresult DACOM_API GetInstanceTransformObject(InstanceIndex instance,
                                                           IEngineInstance** out) = 0;  // 29
    virtual Genresult DACOM_API QueryInstance(InstanceIndex instance, const char* iid,
                                              void** out) = 0;                          // 30
    virtual Genresult DACOM_API SetInstanceUserData(InstanceIndex instance,
                                                    void* value) = 0;                   // 31
    virtual void* DACOM_API GetInstanceUserData(InstanceIndex instance) = 0;           // 32
    // 33 / 34: the bounding sphere (radius, centre in the instance's frame).
    virtual Genresult DACOM_API SetInstanceExtent(InstanceIndex instance, unsigned long flags,
                                                 float extent, const Vector* center) = 0; // 33
    virtual Genresult DACOM_API GetInstanceExtent(InstanceIndex instance, unsigned long flags,
                                                 float* outExtent, Vector* outCenter) = 0; // 34
    // 35..40 forward to the instance's IEngineInstance (slots 3..8).
    virtual void DACOM_API SetInstancePosition(InstanceIndex instance,
                                               const Vector* position) = 0;            // 35
    virtual const Vector* DACOM_API GetInstancePosition(InstanceIndex instance) = 0;   // 36
    virtual void DACOM_API SetInstanceOrientation(InstanceIndex instance,
                                                  const Matrix* orient) = 0;           // 37
    virtual const Matrix* DACOM_API GetInstanceOrientation(InstanceIndex instance) = 0; // 38
    virtual void DACOM_API SetInstanceMatrix(InstanceIndex instance,
                                             const Transform* xform) = 0;              // 39
    virtual const Transform* DACOM_API GetInstanceTransform(InstanceIndex instance) = 0; // 40
    virtual Genresult DACOM_API NoOp41(void* a, void* b) = 0; // 41 TODO: original operation purpose.
    // 42 / 44: never called in the tree; both answer the identity's zero translation.
    virtual float* DACOM_API GetIdentityMatrix(void* unused) = 0;                      // 42
    virtual Genresult DACOM_API NoOp43(void* a, void* b) = 0; // 43 TODO: original operation purpose.
    virtual float* DACOM_API GetIdentityMatrix2(void* unused) = 0;                     // 44 = 42
    virtual void DACOM_API SetTransformUser(InstanceIndex instance, unsigned long user) = 0; // 45
    virtual unsigned long DACOM_API GetTransformUser(InstanceIndex instance) = 0;      // 46
    virtual unsigned long DACOM_API CreateJoint(InstanceIndex parent, InstanceIndex child,
                                                 const unsigned long* payload) = 0;     // 47
    // Detach Child from its current parent; Parent is diagnostic context.
    virtual unsigned long DACOM_API DestroyJoint(InstanceIndex parent,
                                                 InstanceIndex child) = 0;             // 48
    virtual EngineJointBlock* DACOM_API GetInstanceRelative(InstanceIndex instance) = 0; // 49
    virtual unsigned long DACOM_API SetJointParams(InstanceIndex instance, unsigned long index,
                                                    const float* values) = 0;          // 50
    virtual unsigned long DACOM_API GetJointParams(InstanceIndex instance, unsigned long index,
                                                    float* out) = 0;                   // 51
    // 52 -- LAB_066222a0: an iterator over the engine's hierarchy-root map. -1 -> the first
    // root (or -1 when there is none); a mapped root -> the next root in key order (or -1 at
    // the end); anything not in the map -> -1. The port name is a label, not retail's.
    virtual InstanceIndex DACOM_API FindMappedInstance(InstanceIndex instance) = 0;    // 52
    virtual InstanceIndex DACOM_API GetInstanceParent(InstanceIndex instance) = 0;     // 53
    virtual InstanceIndex DACOM_API GetRelatedInstance(InstanceIndex from, unsigned long flags,
                                                       InstanceIndex cursor) = 0;      // 54
    virtual InstanceIndex DACOM_API GetInstanceRoot(InstanceIndex instance) = 0;       // 55
    // 56 -- the archetype's child record (FArchetypeChild in EngBase) whose handle is
    // ChildHandle, or null.
    virtual void* DACOM_API FindArchetypeChild(ArchetypeIndex handle,
                                               ArchetypeIndex childHandle) = 0;        // 56
    virtual unsigned long DACOM_API RejectOperation(void* a, void* b) = 0; // 57 TODO: original operation purpose.
};

#ifndef FREELANCER_IENGINE2_DEFINED
#define FREELANCER_IENGINE2_DEFINED
// Same vtable as IEngine. DALib.h keeps a distinct incomplete IEngine2 for export mangling.
using CIEngine2 = IEngine;  // retail: IEngine2
#endif

#ifndef FREELANCER_IENGINECOMPONENT
#define FREELANCER_IENGINECOMPONENT
// g_EngineComponent dispatch fans out archetype, instance and notification operations.
struct IEngineComponent : IDAComponent
{
    virtual int DACOM_API Initialize() = 0;                                  // 3  +0x0C
    // 4 +0x10 -- (archetype, IFileSystem). RendComp loads the archetype's LODs from it.
    virtual int DACOM_API CreateArchetype(ArchetypeIndex archetype, IFileSystem* fileSystem) = 0;
    // 5 +0x14 -- (new archetype, old archetype). RendComp AddRefs each LOD handle.
    virtual int DACOM_API DuplicateArchetype(ArchetypeIndex newArchetype,
                                             ArchetypeIndex oldArchetype) = 0;
    // 6 +0x18 -- (archetype). RendComp destroys every LOD handle and drops the entry.
    virtual int DACOM_API DestroyArchetype(ArchetypeIndex archetype) = 0;
    // 7 +0x1C -- (archetype, name, out). First result >= 0 wins across the component list.
    virtual int DACOM_API QueryArchetype(ArchetypeIndex archetype, const char* name, void** out) = 0;
    // 8 +0x20 -- (instance, archetype). RendComp rolls the LODs back if one refuses.
    virtual int DACOM_API CreateInstance(InstanceIndex instance, ArchetypeIndex archetype) = 0;
    virtual int DACOM_API DestroyInstance(InstanceIndex instance) = 0;                // 9  +0x24
    virtual int DACOM_API UpdateInstance(InstanceIndex instance, void* arg) = 0;      // 10 +0x28
    // 11 +0x2C -- (instance, iid, out); resolves the instance to its archetype first.
    virtual int DACOM_API QueryInstance(InstanceIndex instance, const char* iid, void** out) = 0;
    virtual int DACOM_API Notify(void* arg) = 0;                             // 12 +0x30
};
#endif

// Raw DWORD tokens use explicit bit-preserving transport at animation boundaries.
inline void* AsOpaqueDword(float value)
{
    return BitCast<void*>(value);
}

inline void* AsOpaqueDword(int value)
{
    return (void*)((ptrdiff_t)value);
}

inline void* AsOpaqueDword(unsigned long value)
{
    return (void*)value;
}

// The other direction: a dword a caller is carrying as void* going into one of the slots
// engbase.h types as float (EvalPlayback's Time / Scale).
inline float FloatFromOpaqueDword(void* value)
{
    return BitCast<float>(value);
}

// IAnimation2 enumeration callbacks (cdecl; EngBase calls them through these types and
// ignores their result, EnumObjects excepted).
// EnumScriptNames / EnumFsScripts: one script or animation name.
typedef void(__cdecl* AnimNameProc)(const char* name, void* context);
// FindScriptName: one channel archetype of the named animation, AddRef'd.
typedef void(__cdecl* AnimChannelProc)(IChannelArchetype* channel, void* context);
// EnumObjects: one typed channel of the playback (EngBase's FTypedChannel); 0 stops the walk.
typedef unsigned char(__cdecl* AnimObjectProc)(void* channel, void* context);

struct IAnimation2 : IDAComponent
{
    virtual void* DACOM_API OpenScript(IFileSystem* fileSystem) = 0;                            // 3
    virtual Genresult DACOM_API CloseScript(void* script) = 0;                           // 4
    // Duration/destroy/filter slots carry a playback ID encoded as void*.
    virtual float DACOM_API GetScriptDuration(void* playbackID) = 0;                    // 5
    virtual float DACOM_API GetNamedDuration(void* script, const char* name) = 0;       // 6
    virtual Genresult DACOM_API EnumScriptNames(AnimNameProc callback, void* script,
                                                void* context) = 0;                     // 7
    // Callback(IChannelArchetype*, Context) cdecl once per channel of the named animation;
    // each archetype arrives AddRef'd (engbase FUN_06614d40). -2 for a miss, else 0.
    virtual Genresult DACOM_API FindScriptName(AnimChannelProc callback, void* script,
                                              const char* name, void* context) = 0;    // 8
    // Root precedes Name. Sink (an IChannelSink*) and SinkContext go to every bound channel; a
    // track bound to the root itself (an event channel) needs a sink.
    virtual unsigned long DACOM_API PlayScript(void* script, InstanceIndex root, const char* name,
                                               void* sink, void* sinkContext) = 0;     // 9
    virtual Genresult DACOM_API DestroyScript(void* playbackID) = 0;                     // 10
    // Speed is |Speed|, negated when Flags bit 0 (reverse) is set. The last four are play
    // header [3]..[6] as raw dwords: blend duration, scale and translation scale (floats) and
    // the type-6 transform block.
    virtual unsigned long DACOM_API EvalPlayback(unsigned long playbackID, unsigned long flags,
                                                 float time, float speed, void* blendDuration,
                                                 void* scale, void* translationScale,
                                                 const Transform* xform) = 0;            // 11
    virtual unsigned long DACOM_API EvalStored(unsigned long playbackID) = 0;             // 12
    virtual unsigned long DACOM_API ApplyChannels(unsigned long playbackID) = 0;          // 13
    virtual unsigned long DACOM_API StopPlayback(unsigned long playbackID) = 0;           // 14
    virtual unsigned long DACOM_API StopChannels(unsigned long playbackID, void* unused) = 0; // 15
    virtual float DACOM_API GetStoredDuration(unsigned long playbackID) = 0;              // 16
    virtual unsigned long DACOM_API FilterObjects(void* playbackID) = 0;                 // 17
    virtual unsigned long DACOM_API SetOverlayPos(unsigned long playbackID, const Vector* pos) = 0; // 18
    virtual unsigned long DACOM_API SetOverlayExtra(unsigned long playbackID,
                                                    const Matrix* extra) = 0;          // 19
    virtual unsigned long DACOM_API HasObject(unsigned long playbackID, void* object) = 0; // 20
    virtual unsigned long DACOM_API TouchMapped(unsigned long playbackID, Vector* outPos,
                                               Vector* outSampledPos) = 0;             // 21
    virtual unsigned long DACOM_API AddOverlayPos(unsigned long playbackID,
                                                  const Vector* delta) = 0;            // 22
    virtual unsigned long DACOM_API GetFirstInstanceField(unsigned long playbackID,
                                                      unsigned long* out) = 0;         // 23
    virtual unsigned long DACOM_API GetDurationIfNamed(unsigned long playbackID,
                                                     float* out) = 0;                  // 24
    virtual unsigned long DACOM_API GetNamedDurationOut(void* script, const char* name,
                                                         float* out) = 0;              // 25
    virtual unsigned long DACOM_API FindObject(unsigned long playbackID, void* query) = 0; // 26
    virtual unsigned long DACOM_API MixerWalk(unsigned long playbackID, float time) = 0; // 27
    virtual unsigned long DACOM_API MixerWalkAll(float time) = 0;                      // 28
    virtual void* DACOM_API CreateEmptyScript() = 0;                                      // 29
    virtual unsigned long DACOM_API AddScriptNames(void* script, IFileSystem* fileSystem,
                                                   const char** names, int count) = 0; // 30
    virtual unsigned long DACOM_API RemoveScriptNames(void* script, const char** names,
                                                    int count) = 0;                    // 31
    // Callback(name, Context) cdecl per "Animation\Script\<dir>" (engbase FUN_06611a40; the
    // callback is argument 1, not 3 -- freelancer.exe 0x00435272..0x00435282 agrees).
    virtual unsigned long DACOM_API EnumFsScripts(AnimNameProc callback, IFileSystem* fileSystem,
                                                  void* context) = 0;                  // 32
    virtual unsigned long DACOM_API HasScriptName(void* script, const char* name) = 0; // 33
    virtual unsigned long DACOM_API GetScriptNameCount(void* script, unsigned long* out) = 0; // 34
    virtual unsigned long DACOM_API EnumObjects(AnimObjectProc callback, unsigned long playbackID,
                                                 void* context) = 0;                    // 35
    virtual unsigned long DACOM_API RegisterHandle(unsigned long key) = 0;              // 36
    virtual unsigned long DACOM_API HasHandle(unsigned long key, unsigned char* out) = 0; // 37
    virtual unsigned long DACOM_API HasAnyHandle(unsigned long key) = 0;                 // 38
};

using CIAnimation = IAnimation2;

// Owner callbacks receive samples, channel key, bind descriptor and time.
struct IChannelOwner
{
    virtual int DACOM_API Apply(float* sampled, unsigned long channelKey, void* bindDesc,
                                float time) = 0; // +0x00
};
// Keys an event channel (archetype flags 8) crossed in one tick: FUN_0661b120 fills at most
// 0x40 {time, value} pairs, FUN_0661b420 copies them here with the count behind them
// (frame +0xA0 .. +0x2A0).
struct ChannelKeyBatch
{
    float keys[0x40][2];
    unsigned long count;
};
// Key batches and loop transforms borrow context from the bind descriptor.
struct IChannelSink
{
    virtual void DACOM_API OnKeys(unsigned long channelKey, void* context,
                                  ChannelKeyBatch* batch) = 0; // +0x00
    // TODO: purpose of both opaque notification arguments remains unknown.
    virtual void DACOM_API OnOpaqueNotification(void* a, void* b) = 0; // +0x04
    virtual void DACOM_API OnLoop(unsigned long channelKey, Transform* xform,
                                  void* context) = 0; // +0x08
};

struct IChannel : IDAComponent
{
    virtual unsigned long DACOM_API CreateTyped(void* owner, unsigned long type, void* bindA,
                                                  void* bindB) = 0;                     // 3
    virtual unsigned long DACOM_API CreateFromObject(void* object, void* bindA,
                                                     void* bindB) = 0;                  // 4
    virtual unsigned long DACOM_API Destroy(unsigned long key) = 0;                    // 5
    virtual unsigned long DACOM_API GetObject(unsigned long key, void** out) = 0;       // 6
    virtual unsigned long DACOM_API Play(unsigned long key, float* time) = 0;          // 7
    virtual unsigned long DACOM_API StopGraph(unsigned long key) = 0;                  // 8
    virtual float DACOM_API GetDuration(unsigned long key) = 0;                         // 9
    virtual unsigned long DACOM_API Blend(unsigned long key, float duration) = 0;        // 10
    virtual Genresult DACOM_API SetUser(unsigned long key, unsigned long user) = 0;         // 11
    virtual float DACOM_API GetUser(unsigned long key) = 0;                            // 12
    virtual Genresult DACOM_API SetOverlayPos(unsigned long key, const Vector* pos) = 0;  // 13
    virtual Genresult DACOM_API SetOverlayExtra(unsigned long key, const Matrix* extra) = 0; // 14
    virtual unsigned long DACOM_API InMixer(unsigned long key) = 0;                    // 15
    // Hidden result buffer precedes Key and receives the 16-byte bind descriptor.
    virtual unsigned long* DACOM_API GetHeader(unsigned long* out, unsigned long key) = 0;
    virtual Genresult DACOM_API AddOverlayPos(unsigned long key, const Vector* delta) = 0; // 17
    virtual Genresult DACOM_API GetMapped(unsigned long key, unsigned char* out) = 0;      // 18
};

// IRootData — 4 slots. Facet at Animation+0xC.
struct IRootData : IDAComponent
{
    // As IAnimation2::EvalPlayback without a transform block; then the first channel of type 2
    // or 6 is touched (type 6 writes its sampled local position to OutSampledPos) and the
    // playback stops. Nonzero when such a channel exists.
    virtual unsigned char DACOM_API Eval(unsigned long playbackID, Vector* outSampledPos,
                                         unsigned long flags, float time, float speed,
                                         void* blendDuration, void* scale,
                                         float translationScale) = 0; // 3
};

// Hardpoint lookup key: name and its CRC.
struct HardpointKey
{
    char const* name;
    unsigned long crc;
};

// The 0x48-byte record of one hardpoint (IHardpoint::GetHardpoint / AddHardpoint). EngBase's
// create_archetype (LAB_06625e60) fills it from the archetype's Hardpoints folder: the joint
// type from the folder name, then the files "Position" and "Orientation", and for a non-fixed
// joint "Axis", "Min" and "Max"; ConnectHardpoints (LAB_06626690) builds an EngineJointBlock
// from two of them.
struct HardpointData
{
    unsigned long type;   // +0x00  EngineJointType (only Fix, Pris, Rev are read)
    Vector position;      // +0x04
    Matrix orient;        // +0x10
    Vector axis;          // +0x34
    float minimum;            // +0x40
    float maximum;            // +0x44
};
static_assert(offsetof(HardpointData, orient) == 0x10, "FHardpointData::Orient");
static_assert(offsetof(HardpointData, axis) == 0x34, "FHardpointData::Axis");
static_assert(offsetof(HardpointData, minimum) == 0x40, "FHardpointData::Min");
static_assert(sizeof(HardpointData) == 0x48, "FHardpointData is the 0x48-byte hardpoint record");

// Enumerates borrowed lowercase names in insertion order; callback result is discarded.
typedef void(__cdecl* HardpointEnumProc)(char const* name, void* context);

// IHardpoint — 8 slots.
struct IHardpoint : IDAComponent
{
    // 3 -- look one hardpoint up by name on an archetype handle and copy its 0x48-byte blob
    // into Out. Non-zero on a hit.
    virtual unsigned long DACOM_API GetHardpoint(ArchetypeIndex handle, HardpointKey const* key,
                                                 void* out) = 0;                        // 3
    virtual unsigned long DACOM_API AddHardpoint(ArchetypeIndex handle, HardpointKey const* key,
                                                  const void* data) = 0;                // 4
    virtual Genresult DACOM_API EnumerateHardpoints(HardpointEnumProc callback,
                                                    ArchetypeIndex handle,
                                                    void* context) = 0;                 // 5
    // Nonzero reports failure when connecting two hardpoints.
    virtual unsigned long DACOM_API ConnectHardpoints(InstanceIndex instA, HardpointKey const* keyA,
                                                      InstanceIndex instB,
                                                      HardpointKey const* keyB) = 0;     // 6
    // Lookup by a bare CRC; returns a borrowed lowercase name or nullptr.
    virtual char const* DACOM_API FindHardpoint(ArchetypeIndex handle,
                                                unsigned long const* crc) = 0;          // 7
};

// A key of a position + orientation channel (EngBase channel type 6, mixer kind 7) and the
// sample interpolated from two of them: the seven floats EngBase's type-6 Interpolate /
// InterpolatePose read and write and FUN_0661d460 blends (vec3 lerp, slerp of the quaternion
// at +0xC); Deformable2's PlayAnimChain (FUN_065f4660) reads its root keys the same way.
struct PosQuatSample
{
    Vector pos;        // +0x00
    Quaternion quat;   // +0x0C  W, X, Y, Z
};
static_assert(offsetof(PosQuatSample, quat) == 0xC, "pos/quat sample Quat");
static_assert(sizeof(PosQuatSample) == 7 * sizeof(float), "pos/quat sample is seven floats");

// g_ChannelArchetype — 11 slots. Not in [Engine] INI.
struct IChannelArchetype : IDAComponent
{
    virtual Genresult DACOM_API Load(IFileSystem* fileSystem) = 0;                             // 3
    virtual Genresult DACOM_API GetDuration(float* out) = 0;                             // 4
    virtual Genresult DACOM_API GetFlags(unsigned long* out) = 0;                         // 5
    virtual Genresult DACOM_API Sample(float time, const unsigned char** outA,
                                        const unsigned char** outB, float* alpha) = 0; // 6
    virtual Genresult DACOM_API SamplePair(float time, const unsigned char** outLo,
                                            const unsigned char** outHi, float* timeLo,
                                            float* timeHi, float* alpha) = 0;           // 7
    virtual Genresult DACOM_API GetFrame(unsigned char last, const unsigned char** out) = 0; // 8
    virtual Genresult DACOM_API CollectRange(float time0, float time1, float* outKeys,
                                                unsigned long capacity, unsigned long* count) = 0; // 9
    virtual Genresult DACOM_API CollectAt(float time, float* outKeys, unsigned long capacity,
                                             unsigned long* count) = 0;                // 10
};

// DeformAimDesc::Flags, which become FIkEvent::AimFlags (bit 0 and the axis bits steer
// IkLookAt, 0x20 / 0x40 / 0x80 the solver).
enum IkAimFlag
{
    IK_AIM_TARGET_IS_POINT = 0x1,      // TargetA is a point (else a direction)
    IK_AIM_AXIS_X = 0x4,              // the aim direction becomes column 0 of the look matrix
    IK_AIM_AXIS_Y = 0x8,              // ... column 1
    IK_AIM_AXIS_Z = 0x10,             // ... column 2
    IK_AIM_POSITION_TARGET = 0x20,    // position target
    IK_AIM_ORIENTATION_TARGET = 0x40, // orientation target (TargetB is a matrix)
    IK_AIM_NO_CLAMP = 0x80,           // no rest pull and no joint-limit clamp
};

// Aim event parameters; target pointers are borrowed. IDeformable::StartAim takes it as raw
// bytes; the receiver (Deformable2 FUN_065f5400) does not read Name and reads LockCount int
// joint ids behind the struct at +0x20 (freelancer passes 0).
struct DeformAimDesc
{
    char const* name;    // +0x00
    long rootPart;       // +0x04 the chain's root (end effector's count_to_root-th ancestor)
    long endPart;        // +0x08 the end effector
    unsigned long flags; // +0x0c
    Vector* targetPos;   // +0x10 the point or direction the aim follows
    Matrix* targetOrient; // +0x14 the orientation target
    float damping;       // +0x18
    int lockCount;       // +0x1c number of locked joint ids that follow at +0x20 (freelancer passes 0)
};

// The part table IDeformable::Create / CreateAlias read (Deformable2 FUN_065f36c0):
// Parts[0] = entry count, Parts[1] = DeformPartDesc* (stride 0x18). Read and written by
// 065f3749..065f3bf3.
struct DeformLODDesc
{
    // 065f3773..3779: used only when the entry's Path is null -- the part file is then
    // Name opened through FileSystem (DACOM_Acquire() when FileSystem is null too).
    IComponentFactory* fileSystem; // +0x00
    char const* name;              // +0x04
    float fraction;                // +0x08 written back: the "Fractions" value of each LOD loaded
};

struct DeformPartDesc
{
    int lodCount;           // +0x00 in: the most LODs to load; out: how many were loaded
    DeformLODDesc* lods;   // +0x04
    int field08;            // +0x08 not read by 065f36c0 (Create / CreateAlias)
    char const* path;       // +0x0C the part file, opened through DACOM_Acquire()
    unsigned long flags;    // +0x10 bit 1 (2): skip LOD 0; bit 0 (1): stop after LOD 0
    unsigned long lodLimit; // +0x14 a mesh whose LOD index is below this (unsigned) gets
                            //       mesh+0x70 = 1 (065f3b3a SETC)
};

// What the Parts argument of IDeformable::Create / CreateAlias points at (FUN_065f36c0 reads
// the count, then the entries; the client builds it at the head of FEngineCharacterBodyDesc).
struct DeformPartTable
{
    int count;                 // +0x00
    DeformPartDesc* entries;  // +0x04 Count entries
};
static_assert(offsetof(DeformPartTable, entries) == 4, "FDeformPartTable::Entries");
static_assert(sizeof(DeformPartTable) == 8, "FDeformPartTable is two dwords");

// IDeformable — 39 slots (docs/re/deformable2.md). Facet at object+0.
struct IDeformable : IDAComponent
{
    virtual Genresult DACOM_API Create(void** outInstance, DeformPartTable* parts, void* arg3,
                                       void* arg4, void* arg5) = 0;                      // 3
    virtual Genresult DACOM_API CreateUnused(void* a, void* b, void* c, void* d, void* e,
                                              void* f, void* g) = 0;                     // 4 always -1
    virtual Genresult DACOM_API CreateAlias(void** outInstance, DeformPartTable* parts,
                                            void* arg3, void* arg4, void* arg5) = 0;     // 5
    virtual Genresult DACOM_API Destroy(void* instance) = 0;                              // 6
    virtual Genresult DACOM_API Play(void* instance, int* out, void* name, void* extra, void* argC,
                                      void* argD, void* argE, void* argF, void* argG, void* argH,
                                      void* script) = 0;                                 // 7
    virtual Genresult DACOM_API PlayAlt(void* instance, int* out, void* name, void* extra,
                                          void* argC, void* argD, void* argE, void* argF,
                                          void* argG, void* argH, InstanceIndex joint) = 0;    // 8
    virtual Genresult DACOM_API DestroyAll(void* instance) = 0;                          // 9
    virtual Genresult DACOM_API DestroyHandle(void* instance, int handle) = 0;         // 10
    virtual Genresult DACOM_API StartAim(void* instance, void** out, unsigned char* aimDesc,
                                          void* arg3) = 0;                              // 11
    virtual Genresult DACOM_API StopAim(void* instance, void* node) = 0;                // 12
    virtual Genresult DACOM_API Unused13(void* a) = 0;                                  // 13
    virtual Genresult DACOM_API Unused14(void* a) = 0;                                  // 14
    // Dt precedes the per-part LOD array.
    virtual Genresult DACOM_API SetLOD(void* instance, float dt, int* lodIDs) = 0;     // 15
    virtual Genresult DACOM_API Draw(void* instance, void* camera, void* unusedB, void* renderArg,
                                       int* outLOD, unsigned int flags) = 0;            // 16
    virtual Genresult DACOM_API Unused17(void* a, void* b, void* c, void* d) = 0;         // 17
    virtual Genresult DACOM_API GetFirstBone(void* instance, int* out) = 0;             // 18
    virtual Genresult DACOM_API SetPosePos(void* instance, const Vector* pos) = 0;     // 19
    virtual Genresult DACOM_API SetPoseOri(void* instance, const Matrix* ori) = 0;       // 20
    virtual Genresult DACOM_API Unused21(void* a, void* b) = 0;                        // 21
    virtual Genresult DACOM_API Unused22(void* a, void* b) = 0;                        // 22
    virtual Genresult DACOM_API Unused23(void* a, void* b) = 0;                        // 23
    virtual Genresult DACOM_API SetHeight(void* instance, float height) = 0;             // 24
    virtual Genresult DACOM_API Unused25(void* a, void* b, void* c, void* d) = 0;      // 25
    virtual Genresult DACOM_API GetListCount(void* instance, int* out) = 0;             // 26
    virtual Genresult DACOM_API CopyList(void* instance, int* out) = 0;                   // 27
    virtual Genresult DACOM_API Unused28(void* a, void* b) = 0;                        // 28
    virtual Genresult DACOM_API Unused29(void* a, void* b, void* c, void* d, void* e, void* f,
                                          void* g, void* h, void* i) = 0;                // 29
    virtual Genresult DACOM_API Unused30(void* a, void* b) = 0;                        // 30
    virtual Genresult DACOM_API Unused31(void* a, void* b) = 0;                        // 31
    virtual Genresult DACOM_API Unused32(void* a, void* b) = 0;                        // 32
    virtual Genresult DACOM_API Unused33(void* a, void* b, void* c) = 0;               // 33
    virtual Genresult DACOM_API Unused34(void* a, void* b, void* c, void* d) = 0;      // 34
    virtual Genresult DACOM_API GetOffset(void* instance, float* out) = 0;            // 35
    virtual Genresult DACOM_API WalkHardpoints(void* instance, void* userFn,
                                               void* userData) = 0;                    // 36
    virtual Genresult DACOM_API GetMeshStats(void* instance, unsigned int* out) = 0;      // 37
    virtual Genresult DACOM_API GetBoundSphere(void* instance, float* outRadius,
                                                 Vector* outCenter) = 0;                // 38
};
