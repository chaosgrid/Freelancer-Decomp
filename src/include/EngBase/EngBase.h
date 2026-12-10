// The public DACOM contracts of EngBase.dll: IEngine, IEngineComponent, IAnimation2, IChannel,
// IHardpoint and IChannelArchetype with their descriptor records. Deformable2.dll's IDeformable
// is in Deformable2/IDeformable.h.
//
// NameKey is the name wrapper (name text and CRC) that CreateCompoundArchetype and FindArchetype
// take. IEngineInstance and the instance and archetype indices are in IEngineInstance.h.
//
// Retail: EngBase.dll and Deformable2.dll.

#pragma once


#include "DACOM/DACOM.h"
#include "EngBase/HardpointInfo.h"
#include "EngBase/IEngineInstance.h"
#include "Port/BitCast.h"

struct IFileSystem;
struct IChannelArchetype;

#include <cstddef>
#include <cstring>



// Joint payload contains 23 DWORDs; mixed values are copied without numeric conversion.
static const unsigned long ENGINE_JOINT_PAYLOAD_DWORDS = 0x17;

// The joint kinds: EngineJointBlock::Type, the first dword of a Hardpoints record
// (HardpointInfo::Type) and what EngBase maps the hardpoint type names "Fix", "Pris", "Rev",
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
// hands out, null for a root. EngBase keeps it in EngineInstance::Relative and writes
// Type = 0xFFFFFFFF for no joint. Layout as Common reads it (Common builds a revolute block,
// CEGun and PhySys read it); which of the fields a joint type uses varies: EngBase's fixed joint
// takes its translation from +0x10, Deformable2's sphere test reads the vector at +0x10 as an
// axis.
struct EngineJointBlock
{
    unsigned long Type;   // +0x00  EngineJointType
    Vector ParentPos;     // +0x04  the parent hardpoint position
    Vector ChildPos;      // +0x10  the child hardpoint position
    Matrix Orient;        // +0x1c  parent * child hardpoint orientation
    // +0x40..+0x58: seven dwords with two layouts, one per kind of joint. EngBase and Common
    // use the hinge form; the character code in Deformable2 (IK) reads the limit form.
    union
    {
        struct
        {
            Vector Axis;  // +0x40  the rotation axis in that frame
            float Minimum;    // +0x4c  angle limits
            float Maximum;
            // Min2 / Max2: the second limit pair, low and high (Cyl: slide). Common leaves them
            // unset when it builds a revolute block, which does not use them. Declared as
            // dwords: AttachmentObj.cpp zeroes them with integer stores.
            unsigned long Min2;
            unsigned long Max2;
        };
        struct
        {
            float RollMin;   // +0x40  Euler limits (Sphere joints, Deformable2 IkEulerClamp)
            float RollMax;
            float Unused48;
            float YawMin;
            float YawMax;
            float PitchMin;
            float PitchMax;
        };
    };
};
static_assert(sizeof(EngineJointBlock) == ENGINE_JOINT_PAYLOAD_DWORDS * sizeof(unsigned long),
              "FEngineJointBlock is the whole IEngine joint block");

struct IEngine : IDAComponent
{
    virtual Genresult DACOM_API LoadEngineComponents(IDAComponent* systemContainer) = 0;
    virtual unsigned long DACOM_API EnumerateEngineComponents(
        int(__cdecl* callback)(const char*, void*)) = 0;
    virtual Genresult DACOM_API NotifyEngineComponents(void* arg) = 0;
    virtual Genresult DACOM_API SetSearchPath(const char* path) = 0;
    virtual Genresult DACOM_API QuerySearchPath(char* dest, unsigned long maxChars) = 0;
    virtual Genresult DACOM_API SetFilesystem(IDAComponent* newPath) = 0;
    virtual Genresult DACOM_API GetSearchPath(IDAComponent** out) = 0;
    // Factory (null: DACOM for an absolute path, else the search path) creates the file system
    // for Path through its CreateInstance.
    virtual Genresult DACOM_API CreateFileSystem(const char* path, IFileSystem** out,
                                                IComponentFactory* factory) = 0;
    virtual ArchetypeIndex DACOM_API CreateCompoundArchetype(NameKey* name) = 0;
    virtual ArchetypeIndex DACOM_API CreateArchetypeHandle(NameKey* name,
                                                           IFileSystem* fileSystem) = 0;
    virtual ArchetypeIndex DACOM_API DuplicateArchetype(ArchetypeIndex archIn,
                                                  NameKey* name) = 0;
    virtual unsigned long DACOM_API AddRefHandle(ArchetypeIndex handle) = 0;
    virtual unsigned long DACOM_API ReleaseHandle(ArchetypeIndex handle) = 0;
    // Out is the first argument and Handle the second, the same order as GetInstanceName.
    virtual NameKey* DACOM_API GetArchetypeName(NameKey* out,
                                                    ArchetypeIndex handle) = 0;
    virtual ArchetypeIndex DACOM_API FindArchetype(NameKey* name) = 0;
    // IEngineComponent::QueryArchetype(Archetype, Iid, Out) on every engine component until one
    // answers >= 0.
    virtual Genresult DACOM_API QueryEngineComponent(ArchetypeIndex archetype, const char* iid,
                                                     void** out) = 0;
    virtual unsigned long DACOM_API IsCompoundArchetype(ArchetypeIndex handle) = 0;
    // Walks the archetype handle's constraint records. Callback gets (parent part handle, child
    // part handle, record + 8, ctx); a zero result stops.
    virtual Genresult DACOM_API EnumerateArchetypeConstraints(
        ArchetypeIndex handle,
        int(__cdecl* callback)(ArchetypeIndex, ArchetypeIndex, void*, void*),
        void* context) = 0;
    // Callback gets (parent, childHandle, 0, ctx).
    virtual Genresult DACOM_API EnumerateArchetypeChildren(
        ArchetypeIndex handle,
        int(__cdecl* callback)(ArchetypeIndex, ArchetypeIndex, int, void*),
        void* context) = 0;
    // CreateInstanceFromName, CreateInstance, SetInstanceTransform: null Callbacks -> the
    // engine's own IEngineInstance (CInstanceTransform).
    virtual InstanceIndex DACOM_API CreateInstanceFromName(NameKey* name,
                                                           IFileSystem* fileSystem,
                                                           IEngineInstance* callbacks) = 0;
    virtual InstanceIndex DACOM_API CreateInstance(ArchetypeIndex handle,
                                                   IEngineInstance* callbacks) = 0;
    virtual Genresult DACOM_API DestroyInstance(InstanceIndex instance) = 0;
    virtual ArchetypeIndex DACOM_API GetInstanceArchetype(InstanceIndex instance) = 0;
    virtual NameKey* DACOM_API GetInstanceName(NameKey* out,
                                                   InstanceIndex instance) = 0;
    virtual Genresult DACOM_API UpdateInstance(InstanceIndex instance, unsigned long flags,
                                              void* arg) = 0;
    virtual Genresult DACOM_API SetInstanceTransform(InstanceIndex instance,
                                                     IEngineInstance* callbacks) = 0;
    virtual Genresult DACOM_API GetInstanceTransformObject(InstanceIndex instance,
                                                           IEngineInstance** out) = 0;
    virtual Genresult DACOM_API QueryInstance(InstanceIndex instance, const char* iid,
                                              void** out) = 0;
    virtual Genresult DACOM_API SetInstanceUserData(InstanceIndex instance,
                                                    void* value) = 0;
    virtual void* DACOM_API GetInstanceUserData(InstanceIndex instance) = 0;
    // The bounding sphere (radius, centre in the instance's frame).
    virtual Genresult DACOM_API SetInstanceExtent(InstanceIndex instance, unsigned long flags,
                                                 float extent, const Vector* center) = 0;
    virtual Genresult DACOM_API GetInstanceExtent(InstanceIndex instance, unsigned long flags,
                                                 float* outExtent, Vector* outCenter) = 0;
    // SetInstancePosition through GetInstanceTransform forward to the instance's
    // IEngineInstance.
    virtual void DACOM_API SetInstancePosition(InstanceIndex instance,
                                               const Vector* position) = 0;
    virtual const Vector* DACOM_API GetInstancePosition(InstanceIndex instance) = 0;
    virtual void DACOM_API SetInstanceOrientation(InstanceIndex instance,
                                                  const Matrix* orient) = 0;
    virtual const Matrix* DACOM_API GetInstanceOrientation(InstanceIndex instance) = 0;
    virtual void DACOM_API SetInstanceMatrix(InstanceIndex instance,
                                             const Transform* xform) = 0;
    virtual const Transform* DACOM_API GetInstanceTransform(InstanceIndex instance) = 0;
    // Its purpose is not known; never called in the tree.
    virtual Genresult DACOM_API NoOp41(void* a, void* b) = 0;
    // GetIdentityMatrix and GetIdentityMatrix2: never called in the tree; both answer the
    // identity's zero translation.
    virtual float* DACOM_API GetIdentityMatrix(void* unused) = 0;
    // Its purpose is not known; never called in the tree.
    virtual Genresult DACOM_API NoOp43(void* a, void* b) = 0;
    virtual float* DACOM_API GetIdentityMatrix2(void* unused) = 0;
    virtual void DACOM_API SetTransformUser(InstanceIndex instance, unsigned long user) = 0;
    virtual unsigned long DACOM_API GetTransformUser(InstanceIndex instance) = 0;
    virtual unsigned long DACOM_API CreateJoint(InstanceIndex parent, InstanceIndex child,
                                                 const unsigned long* payload) = 0;
    // Detach Child from its current parent; Parent is diagnostic context.
    virtual unsigned long DACOM_API DestroyJoint(InstanceIndex parent,
                                                 InstanceIndex child) = 0;
    virtual EngineJointBlock* DACOM_API GetInstanceRelative(InstanceIndex instance) = 0;
    virtual unsigned long DACOM_API SetJointParams(InstanceIndex instance, unsigned long index,
                                                    const float* values) = 0;
    virtual unsigned long DACOM_API GetJointParams(InstanceIndex instance, unsigned long index,
                                                    float* out) = 0;
    // An iterator over the engine's hierarchy-root map. -1 -> the first root (or -1 when there
    // is none); a mapped root -> the next root in key order (or -1 at the end); anything not in
    // the map -> -1. The name is a label; the original name is not known.
    virtual InstanceIndex DACOM_API FindMappedInstance(InstanceIndex instance) = 0;
    virtual InstanceIndex DACOM_API GetInstanceParent(InstanceIndex instance) = 0;
    virtual InstanceIndex DACOM_API GetRelatedInstance(InstanceIndex from, unsigned long flags,
                                                       InstanceIndex cursor) = 0;
    virtual InstanceIndex DACOM_API GetInstanceRoot(InstanceIndex instance) = 0;
    // The archetype's child record (ArchetypeChild in EngBase) whose handle is ChildHandle, or
    // null.
    virtual void* DACOM_API FindArchetypeChild(ArchetypeIndex handle,
                                               ArchetypeIndex childHandle) = 0;
    // Its purpose is not known; never called in the tree.
    virtual unsigned long DACOM_API RejectOperation(void* a, void* b) = 0;
};

#ifndef FREELANCER_IENGINE2_DEFINED
#define FREELANCER_IENGINE2_DEFINED
// Same vtable as IEngine. DALib.h keeps a distinct incomplete IEngine2 for export mangling.
using CIEngine2 = IEngine;  // retail: IEngine2
#endif

#ifndef FREELANCER_IENGINECOMPONENT
#define FREELANCER_IENGINECOMPONENT
// The engine fans archetype, instance and notification operations out to every engine
// component through this interface.
struct IEngineComponent : IDAComponent
{
    virtual int DACOM_API Initialize() = 0;
    // (archetype, IFileSystem). RendComp loads the archetype's LODs from it.
    virtual int DACOM_API CreateArchetype(ArchetypeIndex archetype, IFileSystem* fileSystem) = 0;
    // (new archetype, old archetype). RendComp AddRefs each LOD handle.
    virtual int DACOM_API DuplicateArchetype(ArchetypeIndex newArchetype,
                                             ArchetypeIndex oldArchetype) = 0;
    // (archetype). RendComp destroys every LOD handle and drops the entry.
    virtual int DACOM_API DestroyArchetype(ArchetypeIndex archetype) = 0;
    // (archetype, name, out). First result >= 0 wins across the component list.
    virtual int DACOM_API QueryArchetype(ArchetypeIndex archetype, const char* name, void** out) = 0;
    // (instance, archetype). RendComp rolls the LODs back if one refuses.
    virtual int DACOM_API CreateInstance(InstanceIndex instance, ArchetypeIndex archetype) = 0;
    virtual int DACOM_API DestroyInstance(InstanceIndex instance) = 0;
    virtual int DACOM_API UpdateInstance(InstanceIndex instance, void* arg) = 0;
    // (instance, iid, out); resolves the instance to its archetype first.
    virtual int DACOM_API QueryInstance(InstanceIndex instance, const char* iid, void** out) = 0;
    virtual int DACOM_API Notify(void* arg) = 0;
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
// EngBase.h types as float (EvalPlayback's Time / Scale).
inline float FloatFromOpaqueDword(void* value)
{
    return BitCast<float>(value);
}

// IAnimation2 enumeration callbacks (EngBase calls them through these types and ignores their
// result, EnumObjects excepted).
// EnumScriptNames / EnumFsScripts: one script or animation name.
typedef void(__cdecl* AnimNameProc)(const char* name, void* context);
// FindScriptName: one channel archetype of the named animation, AddRef'd.
typedef void(__cdecl* AnimChannelProc)(IChannelArchetype* channel, void* context);
// EnumObjects: one typed channel of the playback (EngBase's CTypedChannel); 0 stops the walk.
typedef unsigned char(__cdecl* AnimObjectProc)(void* channel, void* context);

struct IAnimation2 : IDAComponent
{
    virtual void* DACOM_API OpenScript(IFileSystem* fileSystem) = 0;
    virtual Genresult DACOM_API CloseScript(void* script) = 0;
    // GetScriptDuration, DestroyScript and FilterObjects take a playback ID encoded as void*.
    virtual float DACOM_API GetScriptDuration(void* playbackID) = 0;
    virtual float DACOM_API GetNamedDuration(void* script, const char* name) = 0;
    virtual Genresult DACOM_API EnumScriptNames(AnimNameProc callback, void* script,
                                                void* context) = 0;
    // Callback(IChannelArchetype*, Context) once per channel of the named animation; each
    // archetype arrives AddRef'd. -2 for a miss, else 0.
    virtual Genresult DACOM_API FindScriptName(AnimChannelProc callback, void* script,
                                              const char* name, void* context) = 0;
    // Root precedes Name. Sink (an IChannelSink*) and SinkContext go to every bound channel; a
    // track bound to the root itself (an event channel) needs a sink.
    virtual unsigned long DACOM_API PlayScript(void* script, InstanceIndex root, const char* name,
                                               void* sink, void* sinkContext) = 0;
    virtual Genresult DACOM_API DestroyScript(void* playbackID) = 0;
    // Speed is |Speed|, negated when Flags bit 0 (reverse) is set. The last four are play
    // header [3]..[6] as raw dwords: blend duration, scale and translation scale (floats) and
    // the transform block of a position + orientation channel.
    virtual unsigned long DACOM_API EvalPlayback(unsigned long playbackID, unsigned long flags,
                                                 float time, float speed, void* blendDuration,
                                                 void* scale, void* translationScale,
                                                 const Transform* xform) = 0;
    virtual unsigned long DACOM_API EvalStored(unsigned long playbackID) = 0;
    virtual unsigned long DACOM_API ApplyChannels(unsigned long playbackID) = 0;
    virtual unsigned long DACOM_API StopPlayback(unsigned long playbackID) = 0;
    virtual unsigned long DACOM_API StopChannels(unsigned long playbackID, void* unused) = 0;
    virtual float DACOM_API GetStoredDuration(unsigned long playbackID) = 0;
    virtual unsigned long DACOM_API FilterObjects(void* playbackID) = 0;
    virtual unsigned long DACOM_API SetOverlayPos(unsigned long playbackID, const Vector* pos) = 0;
    virtual unsigned long DACOM_API SetOverlayExtra(unsigned long playbackID,
                                                    const Matrix* extra) = 0;
    virtual unsigned long DACOM_API HasObject(unsigned long playbackID, void* object) = 0;
    virtual unsigned long DACOM_API TouchMapped(unsigned long playbackID, Vector* outPos,
                                               Vector* outSampledPos) = 0;
    virtual unsigned long DACOM_API AddOverlayPos(unsigned long playbackID,
                                                  const Vector* delta) = 0;
    virtual unsigned long DACOM_API GetFirstInstanceField(unsigned long playbackID,
                                                      unsigned long* out) = 0;
    virtual unsigned long DACOM_API GetDurationIfNamed(unsigned long playbackID,
                                                     float* out) = 0;
    virtual unsigned long DACOM_API GetNamedDurationOut(void* script, const char* name,
                                                         float* out) = 0;
    virtual unsigned long DACOM_API FindObject(unsigned long playbackID, void* query) = 0;
    virtual unsigned long DACOM_API MixerWalk(unsigned long playbackID, float time) = 0;
    virtual unsigned long DACOM_API MixerWalkAll(float time) = 0;
    virtual void* DACOM_API CreateEmptyScript() = 0;
    virtual unsigned long DACOM_API AddScriptNames(void* script, IFileSystem* fileSystem,
                                                   const char** names, int count) = 0;
    virtual unsigned long DACOM_API RemoveScriptNames(void* script, const char** names,
                                                    int count) = 0;
    // Callback(name, Context) per "Animation\Script\<dir>". The callback is the first argument,
    // as Freelancer.exe passes it.
    virtual unsigned long DACOM_API EnumFsScripts(AnimNameProc callback, IFileSystem* fileSystem,
                                                  void* context) = 0;
    virtual unsigned long DACOM_API HasScriptName(void* script, const char* name) = 0;
    virtual unsigned long DACOM_API GetScriptNameCount(void* script, unsigned long* out) = 0;
    virtual unsigned long DACOM_API EnumObjects(AnimObjectProc callback, unsigned long playbackID,
                                                 void* context) = 0;
    virtual unsigned long DACOM_API RegisterHandle(unsigned long key) = 0;
    virtual unsigned long DACOM_API HasHandle(unsigned long key, unsigned char* out) = 0;
    virtual unsigned long DACOM_API HasAnyHandle(unsigned long key) = 0;
};

using CIAnimation = IAnimation2;

// Owner callbacks receive samples, channel key, bind descriptor and time.
struct IChannelOwner
{
    virtual int DACOM_API Apply(float* sampled, unsigned long channelKey, void* bindDesc,
                                float time) = 0;
};
// Keys an event channel (CHANNEL_FLAG_SCALAR_ONLY) crossed in one tick: CTypedChannel::Collect
// fills at most 0x40 {time, value} pairs, CTypedChannel::Tick copies them here with the count
// behind them.
struct ChannelKeyBatch
{
    float Keys[0x40][2];
    unsigned long Count;
};
// Key batches and loop transforms borrow context from the bind descriptor.
struct IChannelSink
{
    virtual void DACOM_API OnKeys(unsigned long channelKey, void* context,
                                  ChannelKeyBatch* batch) = 0;
    // The purpose of both arguments is not known. Only CDeformInstance calls it, passing on
    // what it receives.
    virtual void DACOM_API OnOpaqueNotification(void* a, void* b) = 0;
    virtual void DACOM_API OnLoop(unsigned long channelKey, Transform* xform,
                                  void* context) = 0;
};

struct IChannel : IDAComponent
{
    virtual unsigned long DACOM_API CreateTyped(void* owner, unsigned long type, void* bindA,
                                                  void* bindB) = 0;
    virtual unsigned long DACOM_API CreateFromObject(void* object, void* bindA,
                                                     void* bindB) = 0;
    virtual unsigned long DACOM_API Destroy(unsigned long key) = 0;
    virtual unsigned long DACOM_API GetObject(unsigned long key, void** out) = 0;
    virtual unsigned long DACOM_API Play(unsigned long key, float* time) = 0;
    virtual unsigned long DACOM_API StopGraph(unsigned long key) = 0;
    virtual float DACOM_API GetDuration(unsigned long key) = 0;
    virtual unsigned long DACOM_API Blend(unsigned long key, float duration) = 0;
    virtual Genresult DACOM_API SetUser(unsigned long key, unsigned long user) = 0;
    virtual float DACOM_API GetUser(unsigned long key) = 0;
    virtual Genresult DACOM_API SetOverlayPos(unsigned long key, const Vector* pos) = 0;
    virtual Genresult DACOM_API SetOverlayExtra(unsigned long key, const Matrix* extra) = 0;
    virtual unsigned long DACOM_API InMixer(unsigned long key) = 0;
    // Hidden result buffer precedes Key and receives the 16-byte bind descriptor.
    virtual unsigned long* DACOM_API GetHeader(unsigned long* out, unsigned long key) = 0;
    virtual Genresult DACOM_API AddOverlayPos(unsigned long key, const Vector* delta) = 0;
    virtual Genresult DACOM_API GetMapped(unsigned long key, unsigned char* out) = 0;
};

// IRootData: a facet of the Animation component.
struct IRootData : IDAComponent
{
    // As IAnimation2::EvalPlayback without a transform block; then the first vector or
    // position + orientation channel is touched (the latter writes its sampled local position
    // to OutSampledPos) and the playback stops. Nonzero when such a channel exists.
    virtual unsigned char DACOM_API Eval(unsigned long playbackID, Vector* outSampledPos,
                                         unsigned long flags, float time, float speed,
                                         void* blendDuration, void* scale,
                                         float translationScale) = 0;
};

// Enumerates borrowed lowercase names in insertion order; callback result is discarded.
typedef void(__cdecl* HardpointEnumProc)(char const* name, void* context);

// The hardpoints of each archetype, looked up by name or CRC.
struct IHardpoint : IDAComponent
{
    // Look one hardpoint up by name on an archetype handle and copy its 0x48-byte blob into
    // Out. Non-zero on a hit.
    virtual unsigned long DACOM_API GetHardpoint(ArchetypeIndex handle, NameKey const* key,
                                                 void* out) = 0;
    virtual unsigned long DACOM_API AddHardpoint(ArchetypeIndex handle, NameKey const* key,
                                                  const void* data) = 0;
    virtual Genresult DACOM_API EnumerateHardpoints(HardpointEnumProc callback,
                                                    ArchetypeIndex handle,
                                                    void* context) = 0;
    // Nonzero reports failure when connecting two hardpoints.
    virtual unsigned long DACOM_API ConnectHardpoints(InstanceIndex instA, NameKey const* keyA,
                                                      InstanceIndex instB,
                                                      NameKey const* keyB) = 0;
    // Lookup by a bare CRC; returns a borrowed lowercase name or nullptr.
    virtual char const* DACOM_API FindHardpoint(ArchetypeIndex handle,
                                                unsigned long const* crc) = 0;
};

// A key of a position + orientation channel (TYPED_TYPE_POS_QUAT, MIX_KIND_POS_QUAT) and the
// sample interpolated from two of them: the seven floats that channel's Interpolate /
// InterpolatePose read and write and MixerBlendPosQuat blends (vec3 lerp, slerp of the
// quaternion at +0xC); Deformable2's PlayAnimChain reads its root keys the same way.
struct PosQuatSample
{
    Vector Pos;        // +0x00
    Quaternion Quat;   // +0x0C  W, X, Y, Z
};
static_assert(offsetof(PosQuatSample, Quat) == 0xC, "pos/quat sample Quat");
static_assert(sizeof(PosQuatSample) == 7 * sizeof(float), "pos/quat sample is seven floats");

// The ChannelArchetype component: one animation channel's keyframes. Not in the [Engine] INI.
struct IChannelArchetype : IDAComponent
{
    virtual Genresult DACOM_API Load(IFileSystem* fileSystem) = 0;
    virtual Genresult DACOM_API GetDuration(float* out) = 0;
    virtual Genresult DACOM_API GetFlags(unsigned long* out) = 0;
    virtual Genresult DACOM_API Sample(float time, const unsigned char** outA,
                                        const unsigned char** outB, float* alpha) = 0;
    virtual Genresult DACOM_API SamplePair(float time, const unsigned char** outLo,
                                            const unsigned char** outHi, float* timeLo,
                                            float* timeHi, float* alpha) = 0;
    virtual Genresult DACOM_API GetFrame(unsigned char last, const unsigned char** out) = 0;
    virtual Genresult DACOM_API CollectRange(float time0, float time1, float* outKeys,
                                                unsigned long capacity, unsigned long* count) = 0;
    virtual Genresult DACOM_API CollectAt(float time, float* outKeys, unsigned long capacity,
                                             unsigned long* count) = 0;
};
