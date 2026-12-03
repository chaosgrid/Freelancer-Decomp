// The Animation component (CAnimationObject): its IAnimation2, IChannel, IAggregateComponent
// and IRootData facets, script management, playback start and stop, and queries on playbacks.
//
// Retail: EngBase.dll, Src\EngBase\Anim\AnimComponent.cpp.

#include "X86Math/X86Math.h"
#include "EngBaseInternal.h"
#include "Port/BitCast.h"
#include "ReadFile/ReadFile.h"

#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <new>

static_assert(offsetof(CAnimationObject, m_NextPlaybackID) == 0x10, "Animation.NextPlaybackId");
static_assert(offsetof(CAnimationObject, m_Playbacks) == 0x14, "Animation.Playbacks");
static_assert(offsetof(CAnimationObject, m_Channels) == 0x28, "Animation.Channels");
static_assert(offsetof(CAnimationObject, m_Controller) == 0x50, "Animation.Controller");
static_assert(offsetof(CAnimationObject, m_Inner) == 0x54, "Animation.Inner");
static_assert(sizeof(CAnimationObject) == ANIMATION_OBJECT_SIZE, "Animation object size");

static CAnimScript* AllocAnimScript()
{
    return new (std::nothrow) CAnimScript();
}

static CAnimScript* const g_InvalidAnimScript =
    reinterpret_cast<CAnimScript*>((ptrdiff_t)(-1));

void* DACOM_API CAnimationObject::OpenScript(IFileSystem* fileSystem)
{
    CAnimScript* script = AllocAnimScript();
    if (fileSystem->OpenNode(g_NameAnimation) == 0)
    {
        script->Release();
        return g_InvalidAnimScript;
    }
    LoadAnimScriptNames(script, fileSystem);
    fileSystem->OpenNode(g_NameParentDot);
    return script;
}

void* DACOM_API CAnimationObject::CreateEmptyScript()
{

    return AllocAnimScript();
}

static bool IsValidAnimScript(CAnimScript* script)
{
    return script != g_InvalidAnimScript && script != nullptr;
}

unsigned long DACOM_API CAnimationObject::AddScriptNames(void* inScript, IFileSystem* fileSystem,
                                                       const char** names, int count)
{
    CAnimScript* script = static_cast<CAnimScript*>(inScript);
    if (!IsValidAnimScript(script))
        return 0xFFFFFFFF;
    if (fileSystem->OpenNode(g_NameAnimation) == 0)
        return 0xFFFFFFFF;
    const unsigned long result = LoadAnimScriptsByNameList(script, fileSystem, names, count);
    fileSystem->OpenNode(g_NameParentDot);
    return result;
}

static bool RemoveAnimNameByCRC(CAnimScript* script, unsigned long crc)
{
    return script->m_Names.erase(crc) != 0;
}

unsigned long DACOM_API CAnimationObject::RemoveScriptNames(void* inScript, const char** names, int count)
{
    CAnimScript* script = static_cast<CAnimScript*>(inScript);
    if (!IsValidAnimScript(script))
        return 0xFFFFFFFF;
    for (int index = 0; index < count; ++index)
    {
        const char* name = names[index];
        if (name == nullptr)
            continue;
        if (!RemoveAnimNameByCRC(script, DACOM_CRC::GetCRC32(name)))
        {
            char message[0x2000];
            FormatFdumpMessage(message,"Failed to remove animation \"%s\".\n", name);
            EngBaseFdump(FDUMP_WARNING, g_FdumpFileAnim, 0x1D8, "WARNING", message);
        }
    }
    return 0;
}

unsigned long DACOM_API CAnimationObject::GetScriptNameCount(void* inScript, unsigned long* out)
{
    CAnimScript* script = static_cast<CAnimScript*>(inScript);

    if (!IsValidAnimScript(script))
        return 0xFFFFFFFF;
    *out = (unsigned long)(script->m_Names.size());
    return 0;
}

Genresult DACOM_API CAnimationObject::CloseScript(void* inScript)
{
    CAnimScript* script = static_cast<CAnimScript*>(inScript);

    if (!IsValidAnimScript(script))
        return (Genresult)((size_t)script);
    return (Genresult)(script->Release());
}

float DACOM_API CAnimationObject::GetNamedDuration(void* inScript, const char* name)
{
    CAnimScript* script = static_cast<CAnimScript*>(inScript);
    if (!IsValidAnimScript(script))
        return -1.0f;
    AnimNameEntry* entry = FindAnimName(script, DACOM_CRC::GetCRC32(name));
    if (entry == nullptr)
        return -1.0f;
    float duration = -1.0f;
    entry->m_LongestChannel->GetDuration(&duration);
    return duration;
}

// FUN_06614580.
unsigned char CAnimationObject::FindPlayback(unsigned long key, AnimPlayback** out)
{
    AnimPlaybackMap::iterator it = m_Playbacks->find((long)key);
    if (it == m_Playbacks->end())
        return 0;
    *out = &it->second;
    return 1;
}

// LAB_06614860 (IAnimation2+0x3C): FUN_066129c0. The interface carries the time as void*.
unsigned long DACOM_API CAnimationObject::StopChannels(unsigned long playbackID, void* time)
{
    AnimPlayback* playback = nullptr;
    if (FindPlayback(playbackID, &playback) != 0)
        playback->SetTypedTime(FloatFromOpaqueDword(time));
    return 0;
}

float DACOM_API CAnimationObject::GetStoredDuration(unsigned long playbackID)
{
    AnimPlayback* playback = nullptr;
    if (FindPlayback(playbackID, &playback) == 0)
        return -1.0f;
    return playback->StoredDuration();
}

unsigned long DACOM_API CAnimationObject::FilterObjects(void* filter)
{
    unsigned long playbackID = (unsigned long)((size_t)filter);
    AnimPlayback* playback = nullptr;
    if (FindPlayback(playbackID, &playback) == 0)
        return 0;
    IChannel* channelFacet = static_cast<IChannel*>(this);
    return playback->FilterTyped(channelFacet);
}

// LAB_06614920 (IAnimation2 slot 9). Sink / SinkContext become every bound channel's
// IChannelSink and its context (typed +0x0C / +0x10); a root-bound (event) track needs a sink.
unsigned long DACOM_API CAnimationObject::PlayScript(void* inScript, InstanceIndex inRoot, const char* name,
                                                      void* sink, void* sinkContext)
{
    CAnimScript* script = static_cast<CAnimScript*>(inScript);
    EngineInstance* root = reinterpret_cast<EngineInstance*>(inRoot);
    if (!IsValidAnimScript(script))
        return 0xFFFFFFFF;
    AnimNameEntry* entry = FindAnimName(script, DACOM_CRC::GetCRC32(name));
    if (entry == nullptr)
        return 0xFFFFFFFF;
    AnimPlayback record;
    record.m_Name = nullptr;                                         // FUN_06611f60
    record.m_Root = reinterpret_cast<EngineInstance*>((ptrdiff_t)(-1));
    record.m_LongestTyped = nullptr;
    record.m_Script = nullptr;
    record.CloneTypedChannels(entry);
    record.m_Script = script;
    record.BindTracks(root, sink, sinkContext);
    std::vector<CTypedChannel*>::iterator cursor = record.m_Typed.begin();
    while (cursor != record.m_Typed.end())
    {
        m_Channels->insert(*cursor);
        ++cursor;
    }
    script->AddRef();
    const unsigned long id = m_NextPlaybackID;
    m_NextPlaybackID = id + 1;
    m_Playbacks->insert(AnimPlaybackMap::value_type((long)id, record));
    return id;
}

Genresult DACOM_API CAnimationObject::DestroyScript(void* inScript)
{
    unsigned long playbackID = (unsigned long)((size_t)inScript);
    AnimPlaybackMap::iterator it = m_Playbacks->find((long)playbackID);
    if (it == m_Playbacks->end())
        return GR_OK;
    AnimPlayback* playback = &it->second;
    CAnimScript* script = playback->m_Script;
    std::vector<CTypedChannel*>::iterator cursor = playback->m_Typed.begin();
    while (cursor != playback->m_Typed.end())
    {
        MixerUnbindTyped(*cursor);
        m_Channels->erase(*cursor);
        ++cursor;
    }
    playback->FreeTyped();
    m_Playbacks->erase(it);
    script->Release();
    return GR_OK;
}

// LAB_06614b30 (IRootData+0x0C).
unsigned char DACOM_API CAnimationObject::Eval(unsigned long playbackID, Vector* outSampledPos,
                                               unsigned long flags, float time, float speed,
                                               void* blendDuration, void* scale,
                                               float translationScale)
{
    AnimPlayback* playback = nullptr;
    if (FindPlayback(playbackID, &playback) == 0)
        return 0;
    const unsigned long eval = playback->EvalTyped(flags, time, speed, (unsigned long)((size_t)blendDuration),
        (unsigned long)((size_t)scale), BitCast<unsigned long>(translationScale), nullptr);
    if (eval == 0xFFFFFFFF)
        return 0;
    // The world position lands in a 12-byte local of this frame and is dropped; the sampled
    // (local) position goes to the caller.
    Vector worldPos;
    std::memset(&worldPos, 0, sizeof(worldPos));
    unsigned char touch = 0;
    if (playback->TouchMappedTyped(&worldPos, outSampledPos) != 0)
        touch = 1;
    playback->StopTyped();
    return touch;
}

// LAB_06614bb0 (IAnimation2+0x2C): FUN_066126e0, then every channel joins its mixer with the
// blend duration. The last four arguments are play header [3]..[6], carried as dwords.
unsigned long DACOM_API CAnimationObject::EvalPlayback(unsigned long playbackID, unsigned long flags,
                                                     float time, float speed, void* blendDuration,
                                                     void* scale, void* translationScale,
                                                     const Transform* xform)
{
    AnimPlayback* playback = nullptr;
    if (FindPlayback(playbackID, &playback) == 0)
        return 0xFFFFFFFF;
    const unsigned long result = playback->EvalTyped(flags, time, speed, (unsigned long)((size_t)blendDuration),
        (unsigned long)((size_t)scale), (unsigned long)((size_t)translationScale), xform);
    if (result == 0xFFFFFFFF)
        return result;
    const float blendTime = FloatFromOpaqueDword(blendDuration);
    unsigned long index = 0;
    while (index < playback->m_Typed.size())
    {
        MixerBlendAttach(playback->m_Typed[index], blendTime, flags);
        index += 1;
    }
    return result;
}

// LAB_06614c40 (IAnimation2+0x30): FUN_066127e0.
unsigned long DACOM_API CAnimationObject::EvalStored(unsigned long playbackID)
{
    AnimPlayback* playback = nullptr;
    if (FindPlayback(playbackID, &playback) == 0)
        return 0xFFFFFFFF;
    return playback->EvalStoredTyped();
}

// LAB_06614c70 (IAnimation2+0x38): FUN_066128f0, then every channel leaves its mixer
// (FUN_06615ec0).
unsigned long DACOM_API CAnimationObject::StopPlayback(unsigned long playbackID)
{
    AnimPlayback* playback = nullptr;
    if (FindPlayback(playbackID, &playback) == 0)
        return 0;
    playback->StopTyped();
    unsigned long index = 0;
    while (index < playback->m_Typed.size())
    {
        MixerUnbindTyped(playback->m_Typed[index]);
        index += 1;
    }
    return 0;
}

// LAB_06614cc0 (IAnimation2+0x34): FUN_06612920.
unsigned long DACOM_API CAnimationObject::ApplyChannels(unsigned long playbackID)
{
    AnimPlayback* playback = nullptr;
    if (FindPlayback(playbackID, &playback) != 0)
        playback->ApplyTyped();
    return 0;
}

Genresult DACOM_API CAnimationObject::EnumScriptNames(AnimNameProc callback, void* inScript, void* context)
{
    CAnimScript* script = static_cast<CAnimScript*>(inScript);

    if (callback == nullptr || !IsValidAnimScript(script))
        return GR_OK;
    AnimNameProc enumObject = callback;
    AnimNameMap::iterator it = script->m_Names.begin();
    while (it != script->m_Names.end())
    {
        enumObject(it->second.m_Name, context);
        ++it;
    }
    return GR_OK;
}

Genresult DACOM_API CAnimationObject::FindScriptName(AnimChannelProc callback, void* inScript, const char* name,
                                                     void* context)
{
    CAnimScript* script = static_cast<CAnimScript*>(inScript);
    const Genresult miss = GR_INVALID_PARMS;
    if (callback == nullptr || !IsValidAnimScript(script))
        return miss;
    AnimNameEntry* entry = FindAnimName(script, DACOM_CRC::GetCRC32(name));
    if (entry == nullptr)
        return miss;
    AnimChannelProc enumObject = callback;
    std::vector<AnimTrack>::iterator track = entry->m_Tracks.begin();
    while (track != entry->m_Tracks.end())
    {
        if (track->m_Channel != nullptr)
        {
            track->m_Channel->AddRef();
            enumObject(track->m_Channel, context);
        }
        ++track;
    }
    return 0;
}

// LAB_06614de0 (IAnimation2+0x48): the playback's root entry in the mixer map
// (FUN_06614f70 on playback +4); when there is one, FUN_06612a70 writes the position into the
// channels and the object overlays.
unsigned long DACOM_API CAnimation2Facet::SetOverlayPos(unsigned long playbackID, const Vector* pos)
{
    CAnimationObject* animation = static_cast<CAnimationObject*>(this);
    AnimPlayback* playback = nullptr;
    if (animation->FindPlayback(playbackID, &playback) == 0)
        return 0;
    MixerDescMap* inner =
        animation->MixerFindKey((long)((ptrdiff_t)(playback->m_Root)));
    if (inner != nullptr)
        playback->WriteOverlayPos(pos, inner);
    return 0;
}

// LAB_06614fd0 (IAnimation2+0x4C): as above with FUN_06612b80 (orientation matrix).
unsigned long DACOM_API CAnimation2Facet::SetOverlayExtra(unsigned long playbackID, const Matrix* extra)
{
    CAnimationObject* animation = static_cast<CAnimationObject*>(this);
    AnimPlayback* playback = nullptr;
    if (animation->FindPlayback(playbackID, &playback) == 0)
        return 0;
    MixerDescMap* inner =
        animation->MixerFindKey((long)((ptrdiff_t)(playback->m_Root)));
    if (inner != nullptr)
        playback->WriteOverlayOrient(extra, inner);
    return 0;
}

unsigned long DACOM_API CAnimationObject::GetNamedDurationOut(void* inScript, const char* name, float* out)
{
    CAnimScript* script = static_cast<CAnimScript*>(inScript);
    if (!IsValidAnimScript(script))
        return 0;
    AnimNameEntry* entry = FindAnimName(script, DACOM_CRC::GetCRC32(name));
    if (entry == nullptr)
        return 0;
    if (entry->m_HasRootHeight == 0)
        return 0;
    *out = entry->m_RootHeight;
    return 1;
}

unsigned long DACOM_API CAnimationObject::HasObject(unsigned long playbackID, void* object)
{
    AnimPlayback* playback = nullptr;
    if (FindPlayback(playbackID, &playback) == 0)
        return 0;
    return playback->HasTyped(object);
}

// LAB_066150e0 (IAnimation2+0x54): lookup FUN_06614580, then FUN_066122d0.
unsigned long DACOM_API CAnimationObject::TouchMapped(unsigned long playbackID, Vector* outPos,
                                                      Vector* outSampledPos)
{
    AnimPlayback* playback = nullptr;
    if (FindPlayback(playbackID, &playback) == 0)
        return 0;
    return playback->TouchMappedTyped(outPos, outSampledPos);
}

// LAB_06615120 (IAnimation2+0x58): as SetOverlayPos with FUN_06612c60 (add a delta).
unsigned long DACOM_API CAnimation2Facet::AddOverlayPos(unsigned long playbackID, const Vector* delta)
{
    CAnimationObject* animation = static_cast<CAnimationObject*>(this);
    AnimPlayback* playback = nullptr;
    if (animation->FindPlayback(playbackID, &playback) == 0)
        return 0;
    MixerDescMap* inner =
        animation->MixerFindKey((long)((ptrdiff_t)(playback->m_Root)));
    if (inner != nullptr)
        playback->AddOverlayPos(delta, inner);
    return 0;
}

// Slots 5, 10 and 17 take a playback id, not a script (FUN_06615160 / LAB_06614a50 /
// LAB_066148d0 all open with FUN_06614580 or FUN_06612e70 on the +0x14 map); the shared
// header still carries the dword as void*.
float DACOM_API CAnimationObject::GetScriptDuration(void* script)
{
    unsigned long playbackID = (unsigned long)((size_t)script);
    AnimPlayback* playback = nullptr;
    if (FindPlayback(playbackID, &playback) == 0)
        return 0.0f;
    float duration = -1.0f;
    playback->m_Name->m_LongestChannel->GetDuration(&duration);
    return duration;
}

unsigned long DACOM_API CAnimationObject::GetFirstInstanceField(unsigned long playbackID,
                                                               unsigned long* out)
{
    AnimPlaybackMap::iterator it = m_Playbacks->find((long)playbackID);
    if (it == m_Playbacks->end())
        return 0;
    AnimNameMap& names = it->second.m_Script->m_Names;
    AnimNameMap::iterator cursor = names.begin();
    while (cursor != names.end())
    {
        if (&cursor->second == it->second.m_Name)
        {
            *out = (unsigned long)((size_t)(cursor->second.m_Name));
            return 1;
        }
        ++cursor;
    }
    return 0;
}

unsigned long DACOM_API CAnimationObject::GetDurationIfNamed(unsigned long playbackID, float* out)
{
    AnimPlayback* playback = nullptr;
    if (FindPlayback(playbackID, &playback) == 0)
        return 0;
    if (playback->m_Name == nullptr)
        return 0;
    if (playback->m_Name->m_HasRootHeight == 0)
        return 0;
    *out = playback->m_Name->m_RootHeight;
    return 1;
}

unsigned long DACOM_API CAnimationObject::FindObject(unsigned long playbackID, void* query)
{
    AnimPlayback* playback = nullptr;
    if (FindPlayback(playbackID, &playback) == 0)
        return 0xFFFFFFFF;
    return (unsigned long)(
        playback->FindTypedByHeader(static_cast<const AnimBindOut*>(query)));
}

// .data:0662a208 (from the PE bytes): the __FILE__ that the
// "Unknown data type!" sites of IChannel::CreateTyped (06615a5f, line 0x44D) and
// CreateFromObject (06615c16, line 0x479) push.
static const char* const g_FdumpFileAnimComponent =
    "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\EngBase\\Anim\\AnimComponent.cpp";

// The shared tail of IChannel::CreateTyped and CreateFromObject.
unsigned long CAnimationObject::BindAndInsertChannel(CTypedChannel* typed, void* bindA, void* bindB,
                                                    unsigned char freeOnRefusal)
{
    const unsigned long bound =
        typed->BindMap((unsigned long*)bindA, bindB);
    if ((bound & 0xFF) == 0)
    {
        if (freeOnRefusal == 0)
            return 0xFFFFFFFF;

        if (typed->m_Archetype != nullptr)
        {
            typed->m_Archetype->Release();
            typed->m_Archetype = nullptr;
        }
        ::operator delete(typed); // FUN_066281d0; nonvirtual base, trivial tails.
        return 0xFFFFFFFF;
    }
    m_Channels->insert(typed);
    return (unsigned long)((size_t)typed);
}

// LAB_06615950 (IChannel+0x0C).
unsigned long DACOM_API CAnimationChannelFacet::CreateTyped(void* owner, unsigned long type,
                                                            void* bindA, void* bindB)
{
    CAnimationObject* animation = static_cast<CAnimationObject*>(this);
    if (owner == nullptr)
        return 0xFFFFFFFF;
    if (!IsTypedChannelType(type))
    {
        EngBaseFdump(FDUMP_FATAL, g_FdumpFileAnimComponent, 0x44D, "FATAL", "Unknown data type!\n");
        // Retail's invalid-type continuation reinterprets the owner as a channel.
        const unsigned long bound =
            static_cast<CTypedChannel*>(owner)->BindMap((unsigned long*)bindA, bindB);
        if ((bound & 0xFF) == 0)
        {
            CTypedChannel* const channel = static_cast<CTypedChannel*>(owner);
            if (channel->m_Archetype != nullptr)
            {
                channel->m_Archetype->Release();
                channel->m_Archetype = nullptr;
            }
            ::operator delete(owner);                            // FUN_066281d0
            return 0xFFFFFFFF;
        }
        animation->m_Channels->insert(static_cast<CTypedChannel*>(owner));
        return (unsigned long)((size_t)owner);
    }
    CTypedChannel* typed = NewTypedChannelWithOwner(type, static_cast<IChannelOwner*>(owner));
    return animation->BindAndInsertChannel(typed, bindA, bindB, 1);
}

// LAB_06615b00 (IChannel+0x10): the type is the archetype's flags.
unsigned long DACOM_API CAnimationChannelFacet::CreateFromObject(void* object, void* bindA,
                                                                 void* bindB)
{
    CAnimationObject* animation = static_cast<CAnimationObject*>(this);
    if (object == nullptr)
        return 0xFFFFFFFF;
    CChannelArchetypeObject* archetype =
        static_cast<CChannelArchetypeObject*>(object);
    unsigned long type = 0;
    archetype->GetFlags(&type);
    if (!IsTypedChannelType(type))
    {
        EngBaseFdump(FDUMP_FATAL, g_FdumpFileAnimComponent, 0x479, "FATAL", "Unknown data type!\n");
        return 0xFFFFFFFF;
    }
    CTypedChannel* typed = NewTypedChannelWithArchetype(type, archetype);
    return animation->BindAndInsertChannel(typed, bindA, bindB, 0);
}

// The channel-set lookup; the original inlines it into each IChannel method.
CTypedChannel* CAnimationObject::FindTypedChannel(unsigned long key)
{
    if (key == 0xFFFFFFFF)
        return nullptr;
    CTypedChannel* wanted = reinterpret_cast<CTypedChannel*>((size_t)key);
    TypedChannelSet::iterator it = m_Channels->find(wanted);
    if (it == m_Channels->end())
        return nullptr;
    return *it;
}

// LAB_06615d80 (IChannel+0x18): the archetype is at +0x24. A miss leaves Out untouched.
unsigned long DACOM_API CAnimationChannelFacet::GetObject(unsigned long key, void** out)
{
    CAnimationObject* animation = static_cast<CAnimationObject*>(this);
    CTypedChannel* typed = animation->FindTypedChannel(key);
    if (typed == nullptr)
        return 0xFFFFFFFF;
    *out = static_cast<IChannelArchetype*>(typed->m_Archetype);
    if (typed->m_Archetype != nullptr)
        typed->m_Archetype->AddRef();
    return 0;
}

// FUN_06615e10 (IChannel+0x14). Retail frees the channel before erasing its pointer from the
// set (FUN_06617c90).
unsigned long DACOM_API CAnimationChannelFacet::Destroy(unsigned long key)
{
    CAnimationObject* animation = static_cast<CAnimationObject*>(this);
    CTypedChannel* typed = animation->FindTypedChannel(key);
    if (typed == nullptr)
        return 0xFFFFFFFF;
    animation->MixerUnbindTyped(typed);                          // FUN_06615ec0
    if (typed->m_Archetype != nullptr)
    {
        typed->m_Archetype->Release();
        typed->m_Archetype = nullptr;
    }
    ::operator delete(typed); // FUN_066281d0; nonvirtual base, trivial tails.
    animation->m_Channels->erase(typed);
    return 0;
}

// LAB_06616430 (IChannel+0x1C): rebind the channel with the caller's play header; the play bit
// follows the bind result, and a playing channel joins its mixer.
unsigned long DACOM_API CAnimationChannelFacet::Play(unsigned long key, float* time)
{
    CAnimationObject* animation = static_cast<CAnimationObject*>(this);
    if (key == 0xFFFFFFFF || time == nullptr)
        return 0;
    CTypedChannel* typed = animation->FindTypedChannel(key);
    if (typed == nullptr)
        return 0;
    const PlayHeader* header = reinterpret_cast<const PlayHeader*>(time);
    const unsigned long bound = typed->TryBindIfTimeValid(header);
    typed->m_PlayState = (unsigned char)(
        ((typed->m_PlayState ^ (unsigned char)bound) & 1) ^ typed->m_PlayState);
    const unsigned char playing = typed->m_PlayState & 1;
    if (playing != 0)
        animation->MixerBlendAttach(typed, header->blendDuration, header->loopFlags);
    return playing;
}

// FUN_066164d0 (IChannel+0x20): a playing channel (m_PlayState bit 0) is posed where it stands
// and stops playing.
unsigned long DACOM_API CAnimationChannelFacet::StopGraph(unsigned long key)
{
    CAnimationObject* animation = static_cast<CAnimationObject*>(this);
    CTypedChannel* typed = animation->FindTypedChannel(key);
    if (typed == nullptr || (typed->m_PlayState & PLAY_STATE_PLAYING) == 0)
        return 0;
    typed->ApplyFromArchetype();
    typed->m_PlayState &= ~PLAY_STATE_PLAYING;
    return 1;
}

// LAB_06616550 (IChannel+0x24): typed +0x1C, the channel's current time despite the slot's name.
float DACOM_API CAnimationChannelFacet::GetDuration(unsigned long key)
{
    CAnimationObject* animation = static_cast<CAnimationObject*>(this);
    CTypedChannel* typed = animation->FindTypedChannel(key);
    if (typed == nullptr)
        return -1.0f;
    return typed->m_Time;
}

// FUN_066165d0 (IChannel+0x28): typed slot 0x10 (SetTime).
unsigned long DACOM_API CAnimationChannelFacet::Blend(unsigned long key, float duration)
{
    CAnimationObject* animation = static_cast<CAnimationObject*>(this);
    CTypedChannel* typed = animation->FindTypedChannel(key);
    if (typed == nullptr)
        return 0;
    return typed->SetTime(duration);
}

// FUN_06616640 (IChannel+0x2C): the dword goes to typed +0x2C (Scale).
Genresult DACOM_API CAnimationChannelFacet::SetUser(unsigned long key, unsigned long user)
{
    CAnimationObject* animation = static_cast<CAnimationObject*>(this);
    CTypedChannel* typed = animation->FindTypedChannel(key);
    if (typed == nullptr)
        return GR_OK;
    BitCopy(typed->m_Scale, user); // any dword, stored as is
    return GR_OK;
}

// FUN_066166a0 (IChannel+0x30): typed +0x2C (Scale).
float DACOM_API CAnimationChannelFacet::GetUser(unsigned long key)
{
    CAnimationObject* animation = static_cast<CAnimationObject*>(this);
    CTypedChannel* typed = animation->FindTypedChannel(key);
    if (typed == nullptr)
        return 0.0f;
    return typed->m_Scale;
}

// FUN_06616720 (IChannel+0x34): typed slot 0x20 and nothing else -- unlike IAnimation2's playback setter (FUN_06612a70), no mixer overlay is touched here.
Genresult DACOM_API CAnimationChannelFacet::SetOverlayPos(unsigned long key, const Vector* pos)
{
    CAnimationObject* animation = static_cast<CAnimationObject*>(this);
    CTypedChannel* typed = animation->FindTypedChannel(key);
    if (typed == nullptr)
        return GR_OK;
    typed->SetOverlayPos(pos);
    return GR_OK;
}

// FUN_06616790 (IChannel+0x38): typed slot 0x24 only.
Genresult DACOM_API CAnimationChannelFacet::SetOverlayExtra(unsigned long key, const Matrix* extra)
{
    CAnimationObject* animation = static_cast<CAnimationObject*>(this);
    CTypedChannel* typed = animation->FindTypedChannel(key);
    if (typed == nullptr)
        return GR_OK;
    typed->SetOverlayExtra(extra);
    return GR_OK;
}

// FUN_066168f0 (IChannel+0x3C): 1 when the channel is a leaf of its mixer list.
unsigned long DACOM_API CAnimationChannelFacet::InMixer(unsigned long key)
{
    CAnimationObject* animation = static_cast<CAnimationObject*>(this);
    CTypedChannel* typed = animation->FindTypedChannel(key);
    if (typed == nullptr)
        return 0;
    MixerDescMap* inner = animation->MixerFindKey(typed->MixerKey());
    if (inner == nullptr)
        return 0;
    MixerDescMap::iterator entry = inner->find(*typed->BindDesc());
    if (entry == inner->end())
        return 0;
    CMixerNode* node = entry->second.m_Head;
    while (node != nullptr)
    {
        if (node->m_Type == MIXER_TYPE_LEAF && static_cast<CMixerLeaf*>(node)->m_Typed == typed)
            return 1;
        node = node->m_Next;
    }
    return 0;
}

// LAB_066169b0 (IChannel+0x40): Out always receives 16 bytes, the defaults on a miss.
unsigned long* DACOM_API CAnimationChannelFacet::GetHeader(unsigned long* out, unsigned long key)
{
    CAnimationObject* animation = static_cast<CAnimationObject*>(this);
    unsigned long defaultObject[4];
    defaultObject[0] = 2;
    defaultObject[1] = 0;
    defaultObject[2] = 0;
    defaultObject[3] = 0xFFFFFFFF;
    const unsigned long* source = defaultObject;
    CTypedChannel* typed = animation->FindTypedChannel(key);
    if (typed != nullptr)
        source = (const unsigned long*)(typed->BindDesc());
    std::memcpy(out, source, sizeof(defaultObject));
    return out;
}

// FUN_06616a50 (IChannel+0x44): typed slot 0x28 only.
Genresult DACOM_API CAnimationChannelFacet::AddOverlayPos(unsigned long key, const Vector* delta)
{
    CAnimationObject* animation = static_cast<CAnimationObject*>(this);
    CTypedChannel* typed = animation->FindTypedChannel(key);
    if (typed == nullptr)
        return GR_OK;
    typed->AddOverlayPos(delta);
    return GR_OK;
}

// FUN_06616ac0 (IChannel+0x48): Rate is +0x28; unordered counts as forward. A miss leaves
// Out untouched.
Genresult DACOM_API CAnimationChannelFacet::GetMapped(unsigned long key, unsigned char* out)
{
    CAnimationObject* animation = static_cast<CAnimationObject*>(this);
    CTypedChannel* typed = animation->FindTypedChannel(key);
    if (typed == nullptr)
        return GR_INVALID_PARMS;
    *out = typed->m_Rate < 0.0f ? 0 : 1;
    return GR_OK;
}

unsigned long DACOM_API CAnimationObject::EnumFsScripts(AnimNameProc callback, IFileSystem* fileSystem, void* context)
{

    if (FileSystemOpenNode(fileSystem, g_NameAnimation) == 0)
        return 0xFFFFFFFF;

    if (FileSystemOpenNode(fileSystem, g_NameScript) == 0)
    {
        FileSystemOpenNode(fileSystem, g_NameParentDot);
        return 0xFFFFFFFF;
    }

    WIN32_FIND_DATAA findData = {};
    const int findHandle = FileSystemFindFirst(fileSystem, g_NameStar, &findData);
    if (findHandle != -1)
    {
        AnimNameProc enumObject = callback;
        do
        {

            if (findData.cFileName[0] != '.' &&
                (findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
            {
                enumObject(findData.cFileName, context);
            }
        } while (FileSystemFindNext(fileSystem, findHandle, &findData) != 0);

        fileSystem->GetFileSystemError();
        FileSystemFindClose(fileSystem, findHandle);
    }
    FileSystemOpenNode(fileSystem, g_NameParentDot);
    FileSystemOpenNode(fileSystem, g_NameParentDot);
    return 0;
}

unsigned long DACOM_API CAnimationObject::HasScriptName(void* inScript, const char* name)
{
    CAnimScript* script = static_cast<CAnimScript*>(inScript);
    if (!IsValidAnimScript(script) || name == nullptr)
        return 0xFFFFFFFF;

    const unsigned long crc = DACOM_CRC::GetCRC32(name);
    if (script->m_Names.find(crc) != script->m_Names.end())
        return 0;
    return 0xFFFFFFFF;
}

unsigned long DACOM_API CAnimationObject::AddRef()
{
    return m_Controller->AddRef();
}

unsigned long DACOM_API CAnimationObject::Release()
{
    return m_Controller->Release();
}

// Shared engine cache; g_Engine2 has its own QI output slot.
CEngineObject* g_AnimEngine = nullptr;
static CEngineObject* g_AnimEngine2 = nullptr;

// LAB_06616d40 (IAggregateComponent slot 3): both queries go through the object's own QueryInterface slot.
Genresult DACOM_API CAnimationObject::Initialize()
{
    Genresult result = QueryInterface(Iids::g_Engine, (void**)(&g_AnimEngine));
    if (result != 0)
        return result;
    g_AnimEngine->Release();
    result = QueryInterface(Iids::g_Engine2, (void**)(&g_AnimEngine2));
    if (result != 0)
        return result;
    g_AnimEngine2->Release();
    return GR_OK;
}

unsigned long DACOM_API CAnimationObject::EnumObjects(AnimObjectProc callback, unsigned long playbackID,
                                                       void* context)
{
    AnimPlayback* playback = nullptr;
    if (FindPlayback(playbackID, &playback) == 0)
        return 0xFFFFFFFF;
    AnimObjectProc enumObject = callback;
    std::vector<CTypedChannel*>::iterator cursor = playback->m_Typed.begin();
    while (cursor != playback->m_Typed.end())
    {
        if (enumObject(*cursor, context) == 0)
            break;
        ++cursor;
    }
    return 0;
}

unsigned long DACOM_API CAnimationObject::RegisterHandle(unsigned long key)
{
    return RegisterAnimHandle(key);
}

unsigned long DACOM_API CAnimationObject::HasHandle(unsigned long key, unsigned char* out)
{
    if (out != nullptr)
        *out = FindAnimHandle(key) ? 1 : 0;
    return 0;
}

unsigned long DACOM_API CAnimationObject::HasAnyHandle(unsigned long key)
{
    if (!FindAnimHandle(key))
        return 0xFFFFFFFF;
    UnregisterAnimHandle(key);
    return 0;
}

void CAnimationObject::DestroyLists()
{

    while (g_AnimHandleHead != nullptr)
    {
        AnimHandleNode* next = g_AnimHandleHead->next;
        std::free(g_AnimHandleHead);
        g_AnimHandleHead = next;
    }

    MixerDestroyAll();
    delete m_Channels;
    m_Channels = nullptr;

    delete m_Playbacks;
    m_Playbacks = nullptr;
}

// FUN_0661a750. No checks of Desc / Out.
Genresult DACOM_API CAnimationFactory::CreateInstance(Aggdesc* desc, void** out)
{
    if (desc->size != AGG_DESC_SIZE_ANIMATION || std::strcmp(desc->interfaceName, m_Name) != 0)
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    CAnimationObject* object = static_cast<CAnimationObject*>(std::calloc(1, sizeof(CAnimationObject)));
    if (object == nullptr)
    {
        *out = nullptr;
        return GR_OUT_OF_MEMORY;
    }

    new (object) CAnimationObject(); // the four facet tables and the inner unknown's table
    object->m_NextPlaybackID = ANIM_FIRST_PLAYBACK_ID;
    // Retail constructs the three trees in place (FUN_06616c10); see CAnimationObject.
    object->m_Playbacks = new AnimPlaybackMap;
    object->m_Channels = new TypedChannelSet;
    object->m_Mixers = new MixerKeyMap;
    // Inner unknown {table 0662946c (installed by the placement new above), 1, object}.
    object->m_Inner.m_RefCount = 1;
    object->m_Inner.m_Object = object;

    AggDesc18* agg = reinterpret_cast<AggDesc18*>(desc);
    IDAComponent* const innerUnknown = &object->m_Inner;
    object->m_Controller = agg->outer;
    if (agg->outer != nullptr)
        *agg->innerOut = innerUnknown;
    else
        object->m_Controller = innerUnknown;

    const int hookResult = EngBaseAggregationHook(desc);
    if (hookResult != 0)
    {
        if (agg->innerOut != nullptr)
            *agg->innerOut = nullptr;
        object->DestroyLists();
        std::free(object);
        *out = nullptr;
        return (Genresult)hookResult;
    }

    *out = object;
    return GR_OK;
}

// The {iid, offset} walk both inner unknowns inline (LAB_0661a880, LAB_06627e30).
Genresult InnerQueryTable(void* object, const char* iid, void** out,
                          const InnerIIDEntry* table)
{
    for (int index = 0; table[index].iid != nullptr; ++index)
    {
        if (std::strcmp(table[index].iid, iid) != 0)
            continue;
        unsigned char* base = (unsigned char*)object;
        const long offset = table[index].offset;
        IDAComponent* interfaceObject = nullptr;
        if (offset < 0)
            std::memcpy(&interfaceObject, base + ((unsigned long)offset & 0x7FFFFFFF),
                        sizeof(interfaceObject));
        else
            interfaceObject = reinterpret_cast<IDAComponent*>(base + offset);
        interfaceObject->AddRef();
        *out = interfaceObject;
        return GR_OK;
    }
    *out = nullptr;
    return GR_INTERFACE_UNSUPPORTED;
}

// Inner QI table @ 06629478 (PE bytes): {IAnimation2, 0}, {IAnimation, 0}, {IChannel, 8},
// {IRootData, 0xC}, {IAggregateComponent, 4}, then a null iid.
static const InnerIIDEntry g_AnimationInnerIids[] = {
    {Iids::g_Animation2, 0},
    {Iids::g_Animation, 0},
    {Iids::g_Channel, 0x08},
    {Iids::g_RootData, 0x0C},
    {Iids::g_AggregateComponent, 0x04},
    {nullptr, 0},
};

// LAB_0661a880 (inner QI, RET 0xC) over 06629478; the facet offsets are added to the object
// pointer at inner +8.
Genresult DACOM_API CAnimationInner::QueryInterface(const char* iid, void** out)
{
    return InnerQueryTable(m_Object, iid, out, g_AnimationInnerIids);
}

// LAB_06627ef0, ICF-shared by six inner/factory vtables. No null check of this.
unsigned long DACOM_API CAnimationInner::AddRef()
{
    m_RefCount += 1;
    return m_RefCount;
}

// LAB_0661a940. Same shape as CHardpointInner::Release; object pointer at +8, dtor FUN_06616d90.
unsigned long DACOM_API CAnimationInner::Release()
{
    if (m_RefCount > 0)
        m_RefCount -= 1;
    if (m_RefCount != 0)
        return m_RefCount;
    m_RefCount = 1;
    CAnimationObject* owner = m_Object;
    if (owner != nullptr)
    {
        owner->DestroyLists();
        std::free(owner);
    }
    return 0;
}

// LAB_0661a980 (IAnimation2 slot 0, also reached from the three facet thunks): forward to the
// controller at +0x50. No checks. AddRef and Release are LAB_0661a990 / LAB_0661a9a0.
Genresult DACOM_API CAnimationObject::QueryInterface(const char* iid, void** out)
{
    return m_Controller->QueryInterface(iid, out);
}

