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
    struct CChannelArchetypeObject* Channel = nullptr;
    unsigned long ParentCRC = 0;
    unsigned long ChildCRC = 0;
    char* ParentName = nullptr;                        // malloc'd by ReadUTFNameCRC
    char* ChildName = nullptr;

    AnimTrack() = default;
    AnimTrack(const AnimTrack& other);
    ~AnimTrack();
    AnimTrack& operator=(const AnimTrack&) = delete;

    // Defined in Anim.cpp.
    void LoadChannelNode(IFileSystem* fileSystem);
};

// Script animation value owns tracks and retains its longest channel.
struct AnimNameEntry
{
    // The channel archetype with the longest duration, AddRef'd. Read by GetNamedDuration and
    // GetScriptDuration.
    struct CChannelArchetypeObject* LongestChannel = nullptr;
    // Set to 1 once a "Root height" file was read.
    unsigned long HasRootHeight = 0;
    // The "Root height" float, read back by GetNamedDurationOut and GetDurationIfNamed.
    float RootHeight = 0.0f;
    char* Name = nullptr;                    // _strdup'd
    std::vector<AnimTrack> Tracks;          // in file order

    AnimNameEntry() = default;
    ~AnimNameEntry();                       // Anim.cpp
    AnimNameEntry(const AnimNameEntry&) = delete;
    AnimNameEntry& operator=(const AnimNameEntry&) = delete;

    // Defined in Anim.cpp.
    void LoadScriptMaps(const char* name, IFileSystem* fileSystem);
};

// The script's name map, keyed by CRC32 of the name and compared unsigned; every walk over it
// (EnumScriptNames, GetFirstInstanceField) visits the keys in ascending order.
using AnimNameMap = std::map<unsigned long, AnimNameEntry>;

// Private reference-counted script handle; public callers use it opaquely.
class CAnimScript
{
public:
    // Answers -1. The original shares this body with another function whose name is not
    // known.
    virtual unsigned long DACOM_API RejectOperation(void* argA, void* argB);
    virtual unsigned long DACOM_API AddRef();
    // Deletes the script at zero.
    virtual unsigned long DACOM_API Release();

    AnimNameMap Names;
    unsigned long RefCount = 1;

protected:
    // Only Release destroys a script.
    ~CAnimScript() = default;
};

// The invalid script handle as a script pointer.
CAnimScript* const INVALID_ANIM_SCRIPT = reinterpret_cast<CAnimScript*>((ptrdiff_t)-1);

// Bind descriptor: kind, sink, context token and target instance.
struct AnimBindOut
{
    // BIND_KIND_JOINT, BIND_KIND_OBJECT or BIND_KIND_ROOT (event channels only)
    unsigned long Kind;
    void* Sink;                 // IChannelSink*: PlayScript's sink
    void* SinkContext;          // PlayScript's sink context
    EngineInstance* Instance;
};

// The seven-dword play header AnimPlayback::EvalTyped / EvalStoredTyped build and
// CTypedChannel::BindHeader takes; IChannel::Play passes the caller's own.
struct PlayHeader
{
    float StartTime;            // [0] TimePlayable accepts -1, 0, -2 or a time in range
    unsigned long LoopFlags;    // [1] CTypedChannel::LoopFlags
    float Rate;                 // [2] signed playback rate, CTypedChannel::Rate
    float BlendDuration;        // [3] the mixer blend time (MixerBlendAttach)
    float Scale;                // [4] CTypedChannel::Scale
    float TranslationScale;     // [5] CTypedChannel::TranslationScale
    const ::Transform* PlayTransform; // [6] TYPED_TYPE_POS_QUAT only: 3x3 orientation + translation, or null
};
static_assert(sizeof(PlayHeader) == 7 * 4, "play header is seven dwords");

#include "TypedChannel.h"  // the mixer below needs CTypedChannel

// Animation mixer: bind-key and descriptor maps hold linked evaluation nodes.

struct CMixerNode;

// The evaluation stack MixerWalkPlayback keeps on its frame: up to 0x100 node pointers and the
// count. No bound check, as in the original.
struct MixerStack
{
private:
    CMixerNode* m_Nodes[0x100];
    unsigned long m_Count;

public:
    unsigned long GetCount() const { return m_Count; }

    // Defined in Mixer.cpp.
    void Push(CMixerNode* node);
    // Defined in Mixer.cpp.
    CMixerNode* Pop();
    // Defined in Mixer.cpp.
    void Evaluate(float* out, unsigned long kind);
};

// The value of the inner map: head, tail, count, and the blend duration MixerBlendAttach
// records and MixerWalkPlayback reads back.
struct MixerList
{
    CMixerNode* Head;
    CMixerNode* Tail;
    unsigned long Count;
    float BlendDuration;

    // The empty list.
    void Reset()
    {
        Head = nullptr;
        Tail = nullptr;
        Count = 0;
        BlendDuration = 0.0f;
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
    // The kind of node, in Type.
    enum NodeType : unsigned long
    {
        LEAF_NODE = 0,
        BLEND_NODE = 1,
        OVERLAY_NODE = 2
    };

    // Advance by Dt; 1 means "finished".
    virtual unsigned long Tick(float dt) = 0;
    // Write this node's value into Out, popping any inputs it needs from Stack.
    virtual void Evaluate(float* out, MixerStack* stack) = 0;
    // Advance the sampled delta rate; blend and overlay nodes ignore Dt.
    virtual void UpdateDeltaRate(float dt) = 0;
    // Sample displacement into Out and return its address.
    virtual Vector* SampleDisplacement(Vector* out, float dt) = 0;

    bool IsRemove() const { return Remove != 0; }

    // The fresh node: unlinked, kept, of the given kind.
    void InitNode(NodeType type)
    {
        Next = nullptr;
        Prev = nullptr;
        Remove = 0;
        Type = type;
    }

    NodeType Type;
    CMixerNode* Prev;
    CMixerNode* Next;
    unsigned char Remove;  // MixerWalkPlayback's third pass unlinks and frees these
};

// A typed channel in a mixer list, built by MixerBlendAttach.
struct CMixerLeaf : CMixerNode
{
    CTypedChannel* Typed;

    unsigned long Tick(float dt) override;
    void Evaluate(float* out, MixerStack* stack) override;
    void UpdateDeltaRate(float dt) override;
    Vector* SampleDisplacement(Vector* out, float dt) override;
};

// A fade between the two nodes before it, from the older to the newer, built by
// MixerBlendAttach and MixerWalkPlayback.
struct CMixerBlend : CMixerNode
{
    float Time;
    float Duration;
    float InvDuration;
    // MIXER_FLAG_KEEP: drop the outgoing side when done (MixerWalkPlayback);
    // MIXER_FLAG_POSE: carry the root's position through the blend.
    unsigned char Flags;
    // The bound instance's position when the blend was attached
    Vector PoseStart;
    // The predecessor's SampleDisplacement over the duration, times InvDuration
    Vector PoseRate;
    // The new leaf's SampleDisplacement times InvDuration, minus PoseRate
    Vector PoseCtrl;

    // Rate and Predicted are displacements over the blend; both become per-unit-time rates, the
    // predicted one relative to Rate. Defined in Mixer.cpp.
    void SetPoseCurve(const Vector* rate, const Vector& predicted);

    unsigned long Tick(float dt) override;
    void Evaluate(float* out, MixerStack* stack) override;
    void UpdateDeltaRate(float dt) override;
    Vector* SampleDisplacement(Vector* out, float dt) override;
};

// The value the target had when the first blend was attached, replayed as the bottom of the
// stack.
struct CMixerOverlay : CMixerNode
{
private:
    unsigned long m_Count;    // floats Evaluate copies (1, 2, 3, 4 or 7; 0 = none)
    float m_Values[7];

public:
    explicit CMixerOverlay(const AnimBindOut* desc);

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

    unsigned long Tick(float dt) override;
    void Evaluate(float* out, MixerStack* stack) override;
    void UpdateDeltaRate(float dt) override;
    Vector* SampleDisplacement(Vector* out, float dt) override;
};

// The inner map's ordering.
struct AnimBindLess
{
    bool operator()(const AnimBindOut& left, const AnimBindOut& right) const;
};

using MixerDescMap = std::map<AnimBindOut, MixerList, AnimBindLess>;
// The outer key compares as a signed int, as in the original.
using MixerKeyMap = std::map<long, MixerDescMap>;

// Playback value: track channels, root instance, longest channel and retained script.
struct AnimPlayback
{
    AnimNameEntry* Name;                 // set by CloneTypedChannels
    EngineInstance* Root;                // INVALID_INSTANCE until BindTracks binds it
    // The channels CloneTypedChannels created, one per track, minus the ones BindTracks failed
    // to bind.
    std::vector<CTypedChannel*> Typed;
    CTypedChannel* LongestTyped;          // set by BindTracks, null when none bound
    CAnimScript* Script;                  // set by PlayScript

    // The unbound record: no name, root -1, no longest channel, no script.
    void Init()
    {
        Name = nullptr;
        Root = INVALID_INSTANCE;
        LongestTyped = nullptr;
        Script = nullptr;
    }

    // Playback overlay writers (Mixer.cpp). Inner is the playback root's entry in the
    // mixer map (MixerFindKey on Root).
    void WriteOverlayPos(const Vector* pos, MixerDescMap* inner);
    void AddOverlayPos(const Vector* delta, MixerDescMap* inner);

    // Defined in Anim.cpp.
    void FreeTyped();

    // Defined in Anim.cpp.
    void CloneTypedChannels(AnimNameEntry* entry);

    // Defined in Anim.cpp.
    unsigned long FilterTyped(IChannel* filter);

    // Defined in Anim.cpp.
    unsigned long HasTyped(void* object);

    // Defined in Anim.cpp.
    unsigned long TouchMappedTyped(Vector* outPos, Vector* outSampledPos);

    // Defined in Anim.cpp.
    void StopTyped();

    // Defined in Anim.cpp.
    void ApplyTyped();

    // Defined in Anim.cpp.
    unsigned long EvalTyped(unsigned long flags, float start, float speed,
                            unsigned long blendDurationBits, unsigned long scaleBits,
                            unsigned long translationScaleBits, const ::Transform* transform);

    // Defined in Anim.cpp.
    unsigned long EvalStoredTyped();

    // Defined in Anim.cpp.
    CTypedChannel* FindTypedByHeader(const AnimBindOut* header);

    // Defined in Anim.cpp.
    void SetTypedTime(float time);

    // Defined in Anim.cpp.
    float StoredDuration();

    void WriteOverlayOrient(const Matrix* mat, MixerDescMap* inner);

    // Defined in Anim.cpp.
    void BindTracks(EngineInstance* root, void* sink, void* sinkContext);
};

// Playback id -> record. The key compares signed, as in the original.
using AnimPlaybackMap = std::map<long, AnimPlayback>;

// Animation exposes four facets sharing the aggregate's controlling unknown.
struct CAnimation2Facet : IAnimation2
{
    unsigned long DACOM_API SetOverlayPos(unsigned long playbackID, const Vector* pos) override;
    unsigned long DACOM_API SetOverlayExtra(unsigned long playbackID, const Matrix* extra) override;
    unsigned long DACOM_API AddOverlayPos(unsigned long playbackID, const Vector* delta) override;
};

// The IChannel facet of CAnimationObject.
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
    // The next playback id, starting at ANIM_FIRST_PLAYBACK_ID.
    unsigned long m_NextPlaybackID;
    // The original holds the three containers below in place, five words each. Here each is
    // held through a pointer in its first word so the object keeps its 0x60 size under every
    // iterator-debug level; CAnimationFactory::CreateInstance allocates them and DestroyLists
    // releases them. The four words after each pointer are not used.
    // The playback map.
    AnimPlaybackMap* m_Playbacks;
    unsigned m_PlaybacksHeadSlot;
    unsigned m_PlaybacksNilSlot;
    bool m_PlaybacksMulti;
    unsigned m_PlaybacksSize;
    // The typed-channel set.
    TypedChannelSet* m_Channels;
    unsigned m_ChannelsHeadSlot;
    unsigned m_ChannelsNilSlot;
    bool m_ChannelsMulti;
    unsigned m_ChannelsSize;
    // The mixer map.
    MixerKeyMap* m_Mixers;
    unsigned m_MixersHeadSlot;
    unsigned m_MixersNilSlot;
    bool m_MixersMulti;
    unsigned m_MixersSize;
    IDAComponent* m_Controller;    // the aggregating outer (EngineComponentDesc::Outer) or &m_Inner
    CAnimationInner m_Inner;

    // The factory constructs the object in place and wires its lists, inner unknown and
    // controller.
    friend struct CAnimationFactory;
    struct LayoutCheck;

public:
    TypedChannelSet* GetChannels() const { return m_Channels; }

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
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
    unsigned long DACOM_API MixerWalk(unsigned long key, float dt) override;  // Mixer.cpp
    unsigned long DACOM_API MixerWalkAll(float dt) override;                  // Mixer.cpp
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

    // IAggregateComponent.
    Genresult DACOM_API Initialize() override;
    // IRootData.
    unsigned char DACOM_API Eval(unsigned long playbackID, Vector* outSampledPos, unsigned long flags,
                                 float time, float speed, void* blendDuration, void* scale,
                                 float translationScale) override;

    // Mixer maps on the Animation object (Mixer.cpp).
    MixerDescMap* MixerFindKey(long key);
    MixerDescMap* MixerFindOrAddKey(long key);
    void MixerDestroyAll();                           // the mixer-map part of DestroyLists
    // Does not read this.
    void MixerWalkPlayback(const AnimBindOut* desc, MixerList* list, float dt);
    void MixerBlendAttach(CTypedChannel* typed, float duration, unsigned long flags);
    void MixerUnbindTyped(CTypedChannel* typed);

    // Playbacks and channels (AnimationObject.cpp). The facet classes call them, so they
    // are public.
    unsigned char FindPlayback(unsigned long key, AnimPlayback** out);
    // The shared tail IChannel::CreateTyped and CreateFromObject inline.
    unsigned long BindAndInsertChannel(CTypedChannel* typed, void* bindA, void* bindB,
                                       unsigned char freeOnRefusal);
    // The channel-set lookup the IChannel methods inline: the channel whose pointer is Key, or
    // null for the key 0xFFFFFFFF or a key not in the set.
    CTypedChannel* FindTypedChannel(unsigned long key);
    // The work of the destructor: the handle list, the mixer map, the channel set and the
    // playback map.
    void DestroyLists();
};
