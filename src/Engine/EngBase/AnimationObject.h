// The Animation component: animation tracks and names, CAnimScript, the bind and play
// records, the mixer nodes and stacks, the playbacks, the animation facets and
// CAnimationObject.
//
// Not standalone: it relies on the factories, inners and constants of EngBaseInternal.h having
// been seen, and is included from there.
//
// Retail: EngBase.dll, class AnimationObject.

#pragma once

#include "EngBaseInternal.h"

// Track copies retain the channel and duplicate names; destruction releases them.
struct AnimTrack
{
    struct CChannelArchetypeObject* Channel = nullptr; // +0x00
    unsigned long ParentCRC = 0;                       // +0x04
    unsigned long ChildCRC = 0;                        // +0x08
    char* ParentName = nullptr;                        // +0x0C (malloc'd by FUN_06611290)
    char* ChildName = nullptr;                         // +0x10

    AnimTrack() = default;
    AnimTrack(const AnimTrack& other);    // FUN_06613210
    ~AnimTrack();                          // FUN_066131d0
    AnimTrack& operator=(const AnimTrack&) = delete;

    // FUN_06611350. Defined in Anim.cpp.
    void LoadChannelNode(IFileSystem* fileSystem);
};

// Script animation value owns tracks and retains its longest channel.
struct AnimNameEntry
{
    // Retail value +0: the channel archetype with the longest duration, AddRef'd. Read by
    // GetNamedDuration and GetScriptDuration.
    struct CChannelArchetypeObject* LongestChannel = nullptr;
    // Retail value +4: set to 1 once a "Root height" file was read.
    unsigned long HasRootHeight = 0;
    // Retail value +8: the "Root height" float, read back by GetNamedDurationOut and
    // GetDurationIfNamed.
    float RootHeight = 0.0f;
    char* Name = nullptr;                    // retail value +0xC (_strdup)
    std::vector<AnimTrack> Tracks;          // retail value +0x10 vector, in file order

    AnimNameEntry() = default;
    ~AnimNameEntry();                       // FUN_066113c0 (Anim.cpp)
    AnimNameEntry(const AnimNameEntry&) = delete;
    AnimNameEntry& operator=(const AnimNameEntry&) = delete;

    // FUN_06611440. Defined in Anim.cpp.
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

    AnimNameMap Names;                      // retail +0x04..+0x17
    unsigned long RefCount = 1;              // retail +0x18

protected:
    // Only Release destroys a script (retail inlines the destructor there).
    ~CAnimScript() = default;
};

// Bind descriptor: kind, sink, context token and target instance.
struct AnimBindOut
{
    unsigned long Kind;         // 0 joint, 1 object, 2 root (event channels only)
    void* Sink;                 // IChannelSink*: PlayScript's sink, typed +0x0C
    void* SinkContext;          // PlayScript's sink context, typed +0x10
    EngineInstance* Instance;
};

// The seven-dword play header FUN_066126e0 / FUN_066127e0 build and the typed channel's slot 1
// (BindHeader) takes; IChannel::Play passes the caller's own.
struct PlayHeader
{
    float StartTime;            // [0] FUN_0661af70 accepts -1, 0, -2 or a time in range
    unsigned long LoopFlags;    // [1] typed +0x20
    float Rate;                 // [2] signed playback rate, typed +0x28
    float BlendDuration;        // [3] the mixer blend time (MixerBlendAttach)
    float Scale;                // [4] typed +0x2C
    float TranslationScale;     // [5] typed +0x30
    const ::Transform* PlayTransform; // [6] type 6 only: 3x3 orientation + translation, or null
};
static_assert(sizeof(PlayHeader) == 7 * 4, "play header is seven dwords");

#include "TypedChannel.h"  // TypedChannelSet, CTypedChannel (the mixer below)

// Animation mixer: bind-key and descriptor maps hold linked evaluation nodes.

struct CMixerNode;

// FUN_0661d0b0 / FUN_0661d0d0 / FUN_0661d0f0: 0x101 dwords on FUN_066152d0's frame, the node
// pointers first and the count at +0x400. No bound check in retail.
struct MixerStack
{
private:
    CMixerNode* m_Nodes[0x100];
    unsigned long m_Count;

public:
    unsigned long GetCount() const { return m_Count; }

    // FUN_0661d0b0. Defined in Mixer.cpp.
    void Push(CMixerNode* node);
    // FUN_0661d0d0. Defined in Mixer.cpp.
    CMixerNode* Pop();
    // FUN_0661d0f0. Defined in Mixer.cpp.
    void Evaluate(float* out, unsigned long kind);
};

// The value of the inner map (node +0x1C): head, tail, count, and at +0xC the blend
// duration FUN_06616090 records and FUN_066152d0 reads back.
struct MixerList
{
private:
    CMixerNode* m_Head;
    CMixerNode* m_Tail;
    unsigned long m_Count;
    float m_BlendDuration;

public:
    CMixerNode* GetHead() const { return m_Head; }
    CMixerNode* GetTail() const { return m_Tail; }
    unsigned long GetCount() const { return m_Count; }
    float GetBlendDuration() const { return m_BlendDuration; }
    void SetBlendDuration(float value) { m_BlendDuration = value; }

    // The empty list.
    void Reset()
    {
        m_Head = nullptr;
        m_Tail = nullptr;
        m_Count = 0;
        m_BlendDuration = 0.0f;
    }

    // Mixer list primitives (Mixer.cpp).
    void Append(CMixerNode* node);
    void InsertBefore(CMixerNode* where, CMixerNode* node);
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

    unsigned long GetType() const { return m_Type; }
    CMixerNode* GetPrev() const { return m_Prev; }
    CMixerNode* GetNext() const { return m_Next; }
    bool IsRemove() const { return m_Remove != 0; }
    void SetPrev(CMixerNode* value) { m_Prev = value; }
    void SetNext(CMixerNode* value) { m_Next = value; }
    void SetRemove(unsigned char value) { m_Remove = value; }

    // The fresh node: unlinked, kept, of the given kind.
    void InitNode(unsigned long type)
    {
        m_Next = nullptr;
        m_Prev = nullptr;
        m_Remove = 0;
        m_Type = type;
    }

private:
    unsigned long m_Type;     // +0x04: 0 leaf, 1 blend, 2 overlay
    CMixerNode* m_Prev;       // +0x08
    CMixerNode* m_Next;       // +0x0C
    unsigned char m_Remove;  // +0x10: FUN_066152d0's third pass unlinks and frees these
};

// operator_new(0x18), vtable PTR_LAB_06629228 (built by FUN_06616090).
struct CMixerLeaf : CMixerNode
{
private:
    CTypedChannel* m_Typed;   // +0x14

public:
    CTypedChannel* GetTyped() const { return m_Typed; }
    void SetTyped(CTypedChannel* value) { m_Typed = value; }

    unsigned long Tick(float dt) override;                    // LAB_0661d110
    void Evaluate(float* out, MixerStack* stack) override;   // LAB_0661d120
    void UpdateDeltaRate(float dt) override;
    Vector* SampleDisplacement(Vector* out, float dt) override;
};

// operator_new(0x48), vtable PTR_LAB_06629210 (built by FUN_06616090 and FUN_066152d0).
struct CMixerBlend : CMixerNode
{
private:
    float m_Time;             // +0x14
    float m_Duration;         // +0x18
    float m_InvDuration;      // +0x1C
    // +0x20, a byte: bit 0 "drop the outgoing side when done" (FUN_066152d0),
    // bit 1 "carry the root's position through the blend".
    unsigned char m_Flags;
    Vector m_PoseStart;       // +0x24: IEngine+0x90 of the root when the blend was attached
    Vector m_PoseRate;        // +0x30: predecessor's slot 3 over the duration, times InvDuration
    Vector m_PoseCtrl;        // +0x3C: new leaf's slot 3 times InvDuration, minus m_PoseRate

public:
    float GetDuration() const { return m_Duration; }
    float GetInvDuration() const { return m_InvDuration; }
    unsigned char GetFlags() const { return m_Flags; }
    void SetTime(float value) { m_Time = value; }
    void SetDuration(float value) { m_Duration = value; }
    void SetInvDuration(float value) { m_InvDuration = value; }
    void SetFlags(unsigned char value) { m_Flags = value; }
    void SetFlagBits(unsigned char flags) { m_Flags |= flags; }
    void ClearFlagBits(unsigned char flags) { m_Flags &= ~flags; }
    void SetPoseStart(const Vector& value) { m_PoseStart = value; }

    // Rate and Predicted are displacements over the blend; both become per-unit-time rates, the
    // predicted one relative to Rate. Defined in Mixer.cpp.
    void SetPoseCurve(const Vector* rate, const Vector& predicted);

    unsigned long Tick(float dt) override;                    // LAB_0661d130
    void Evaluate(float* out, MixerStack* stack) override;   // LAB_0661d160
    void UpdateDeltaRate(float dt) override;
    Vector* SampleDisplacement(Vector* out, float dt) override;
};

// operator_new(0x34), FUN_0661d5b0, vtable PTR_FUN_06629518: the value the target had when
// the first blend was attached, replayed as the bottom of the stack.
struct CMixerOverlay : CMixerNode
{
private:
    unsigned long m_Count;    // +0x14: dwords LAB_0661d710 copies (1/2/3/4/7, 0 = none)
    float m_Values[7];        // +0x18

public:
    explicit CMixerOverlay(const AnimBindOut* desc);         // FUN_0661d5b0

    unsigned long GetCount() const { return m_Count; }
    const float* GetValues() const { return m_Values; }

    // The position (values 0..2) and the orientation (values 3..6, w first) of a
    // position-quaternion overlay.
    void SetOverlayPos(const Vector* pos)
    {
        m_Values[0] = pos->x;
        m_Values[1] = pos->y;
        m_Values[2] = pos->z;
    }
    void SetOverlayQuat(const Quaternion& quat)
    {
        m_Values[3] = quat.w;
        m_Values[4] = quat.x;
        m_Values[5] = quat.y;
        m_Values[6] = quat.z;
    }
    void AddOverlayPos(const Vector* delta)
    {
        m_Values[0] = (float)((double)(delta->x) + m_Values[0]);
        m_Values[1] = (float)((double)(delta->y) + m_Values[1]);
        m_Values[2] = (float)((double)(delta->z) + m_Values[2]);
    }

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
private:
    AnimNameEntry* m_Name;                 // +0x00: set by FUN_06611f90
    EngineInstance* m_Root;                // +0x04: -1 until FUN_066124e0 binds it
    // +0x08: VC6 vector (allocator byte, First +0xC, Last +0x10, End +0x14) of the channels
    // FUN_06611f90 created, one per track, minus the ones FUN_066124e0 failed to bind.
    std::vector<CTypedChannel*> m_Typed;
    CTypedChannel* m_LongestTyped;          // +0x18: set by FUN_066124e0, 0 when none bound
    CAnimScript* m_Script;                  // +0x1C: set by LAB_06614920

public:
    AnimNameEntry* GetName() const { return m_Name; }
    EngineInstance* GetRoot() const { return m_Root; }
    const std::vector<CTypedChannel*>& GetTyped() const { return m_Typed; }
    CAnimScript* GetScript() const { return m_Script; }
    void SetScript(CAnimScript* value) { m_Script = value; }

    // The unbound record: no name, root -1, no longest channel, no script.
    void Init()
    {
        m_Name = nullptr;
        m_Root = reinterpret_cast<EngineInstance*>((ptrdiff_t)(-1));
        m_LongestTyped = nullptr;
        m_Script = nullptr;
    }

    // Playback overlay writers (Mixer.cpp). Inner is the playback root's entry in the
    // mixer map (FUN_06614f70 on playback+4).
    void WriteOverlayPos(const Vector* pos, MixerDescMap* inner);
    void AddOverlayPos(const Vector* delta, MixerDescMap* inner);

    // FUN_06612a00. Defined in Anim.cpp.
    void FreeTyped();

    // FUN_06611f90. Defined in Anim.cpp.
    void CloneTypedChannels(AnimNameEntry* entry);

    // FUN_06612250. Defined in Anim.cpp.
    unsigned long FilterTyped(IChannel* filter);

    // FUN_066122a0. Defined in Anim.cpp.
    unsigned long HasTyped(void* object);

    // FUN_066122d0. Defined in Anim.cpp.
    unsigned long TouchMappedTyped(Vector* outPos, Vector* outSampledPos);

    // FUN_066128f0. Defined in Anim.cpp.
    void StopTyped();

    // FUN_06612920. Defined in Anim.cpp.
    void ApplyTyped();

    // FUN_066126e0. Defined in Anim.cpp.
    unsigned long EvalTyped(unsigned long flags, float start, float speed,
                            unsigned long blendDurationBits, unsigned long scaleBits,
                            unsigned long translationScaleBits, const ::Transform* transform);

    // FUN_066127e0. Defined in Anim.cpp.
    unsigned long EvalStoredTyped();

    // FUN_06612940. Defined in Anim.cpp.
    CTypedChannel* FindTypedByHeader(const AnimBindOut* header);

    // FUN_066129c0. Defined in Anim.cpp.
    void SetTypedTime(float time);

    // FUN_066129f0. Defined in Anim.cpp.
    float StoredDuration();

    void WriteOverlayOrient(const Matrix* mat, MixerDescMap* inner);

    // FUN_066124e0 (thiscall). Defined in Anim.cpp.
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
private:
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

    // The factory constructs the object in place and wires its lists, inner unknown and
    // controller.
    friend struct CAnimationFactory;
    struct LayoutCheck;

public:
    TypedChannelSet* GetChannels() const { return m_Channels; }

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
    unsigned long DACOM_API MixerWalk(unsigned long key, float dt) override;  // LAB_06616800 (+0x6C, Mixer.cpp)
    unsigned long DACOM_API MixerWalkAll(float dt) override;                  // LAB_066157f0 (+0x70, Mixer.cpp)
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

    // Mixer maps on the Animation object (Mixer.cpp).
    MixerDescMap* MixerFindKey(long key);            // FUN_06614f70 (thiscall)
    MixerDescMap* MixerFindOrAddKey(long key);       // FUN_06614e20 (thiscall)
    void MixerDestroyAll();                           // FUN_06616d90 (+0x3C part)
    // FUN_066152d0 (thiscall; this is not read).
    void MixerWalkPlayback(const AnimBindOut* desc, MixerList* list, float dt);
    // FUN_06616090 (thiscall).
    void MixerBlendAttach(CTypedChannel* typed, float duration, unsigned long flags);
    // FUN_06615ec0 (thiscall).
    void MixerUnbindTyped(CTypedChannel* typed);

    // Playbacks and channels (AnimationObject.cpp). The facet classes call them, so they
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
