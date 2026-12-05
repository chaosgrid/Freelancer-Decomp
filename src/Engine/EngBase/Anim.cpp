// Animation scripts and playbacks: loading a channel node into a track, CAnimScript, and
// AnimPlayback, which filters and evaluates typed channels.
//
// Retail: EngBase.dll, Src\EngBase\Anim\Anim.cpp.

#include "X86Math/X86Math.h"
#include "EngBaseInternal.h"
#include "Port/BitCast.h"
#include "Port/TextOrEmpty.h"
#include "ReadFile/ReadFile.h"

#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <new>


// Helpers local to this file.
namespace
{
    // FUN_06611190: From itself, then its descendants through IEngine GetRelatedInstance.
    EngineInstance* AnimEngineFindInstanceByName(EngineInstance* from, const char* name)
    {
        EngineInstance* const invalid =
            reinterpret_cast<EngineInstance*>((ptrdiff_t)(-1));
        ArchetypeName out;
        const char* text = g_AnimEngine->GetInstanceName(&out, (InstanceIndex)from)->name;
        if (text == nullptr)
            text = "";
        if (std::strcmp(text, name) == 0)
            return from;
        EngineInstance* cursor =
            reinterpret_cast<EngineInstance*>(g_AnimEngine->GetRelatedInstance((InstanceIndex)from, 0, (InstanceIndex)invalid));
        while (cursor != invalid)
        {
            text = g_AnimEngine->GetInstanceName(&out, (InstanceIndex)cursor)->name;
            if (text == nullptr)
                text = "";
            if (std::strcmp(text, name) == 0)
                return cursor;
            cursor = reinterpret_cast<EngineInstance*>(g_AnimEngine->GetRelatedInstance((InstanceIndex)from, 0, (InstanceIndex)cursor));
        }
        return invalid;
    }

    // FUN_06611290 (thiscall on the track, which it does not use). No checks.
    unsigned long ReadUTFNameCRC(IFileSystem* fileSystem, const char* name, char** out)
    {
        IFileSystem* fs = fileSystem;
        FileSystemDesc desc;
        desc.Init(name, g_NameFileSystem);
        const int handle = fs->OpenByDesc(&desc); // +0x7C
        if (handle != -1)
        {
            const unsigned long size = fs->GetSize((unsigned long)handle, 0); // +0x28
            *out = (char*)(std::malloc(size));
            unsigned long bytesRead = 0;
            fs->Read((unsigned long)handle, *out, size, &bytesRead, 0); // +0x14
            fs->CloseFile((unsigned long)handle); // +0x10
        }
        return DACOM_CRC::GetCRC32(*out);
    }
} // namespace

// FUN_06611350. No checks.
void AnimTrack::LoadChannelNode(IFileSystem* fileSystem)
{
    if (fileSystem->OpenNode(g_NameChannel) == 0) // +0x60
        return;
    if (m_Channel != nullptr)
    {
        m_Channel->Release();
        m_Channel = nullptr;
    }
    Aggdesc desc;
    desc.size = AGG_DESC_SIZE_CHANNEL_ARCHETYPE;
    desc.interfaceName = g_NameChannelArchetype;
    ICOManager* dacom = DACOM_Acquire();
    if (dacom->CreateInstance(reinterpret_cast<Aggdesc*>(&desc),
                              (void**)(&m_Channel)) == 0) // +0xC
        m_Channel->Load(fileSystem); // +0xC
    fileSystem->OpenNode(g_NameParentDot); // +0x60
}

AnimNameEntry::~AnimNameEntry()
{
    std::free(m_Name);
    std::vector<AnimTrack>().swap(m_Tracks);
    if (m_LongestChannel != nullptr)
    {
        m_LongestChannel->Release();
        m_LongestChannel = nullptr;
    }
}

// Variables local to this file.
namespace
{
    unsigned long g_JointMapLength = 0;
    unsigned long g_ObjectMapLength = 0;
    unsigned long g_EventMapLength = 0;
} // namespace

// FUN_06611440. Retail returns 1, which no caller reads.
void AnimNameEntry::LoadScriptMaps(const char* name, IFileSystem* fileSystem)
{
    this->m_Name = _strdup(name);
    WIN32_FIND_DATAA findData;
    const int findHandle = fileSystem->FindFirst(g_NameStar, // +0x48
                                      &findData);
    if (findHandle == -1)
        return;
    float bestDuration = -1.0f;
    do
    {
        if ((findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
        {
            if (std::strcmp(findData.cFileName, g_NameRootHeight) != 0)
                continue;
            FileSystemDesc desc;
            desc.Init(findData.cFileName, g_NameFileSystem);
            desc.m_FindHandle = (unsigned long)findHandle;
            const int handle = fileSystem->OpenByDesc(&desc); // +0x7C
            if (handle == -1)
                continue;
            unsigned long bytesRead = 0;
            fileSystem->Read((unsigned long)handle, &m_RootHeight, 4, &bytesRead, 0); // +0x14
            fileSystem->CloseFile((unsigned long)handle); // +0x10
            m_HasRootHeight = 1;
            continue;
        }
        if (findData.cFileName[0] == '.')
            continue;
        FileSystemDesc desc;
        desc.Init(findData.cFileName, g_NameFileSystem);
        desc.m_FindHandle = (unsigned long)findHandle;
        IFileSystem* mapFs = nullptr;
        fileSystem->CreateInstance(reinterpret_cast<Aggdesc*>(&desc), (void**)&mapFs); // +0xC
        if (std::strncmp(findData.cFileName, g_NameEventMap, g_EventMapLength) != 0)
        {
            m_Tracks.resize(m_Tracks.size() + 1, AnimTrack());
            AnimTrack* track = &m_Tracks.back();
            if (std::strncmp(findData.cFileName, g_NameJointMap, g_JointMapLength) == 0)
            {
                track->m_ParentCRC = ReadUTFNameCRC(mapFs, g_NameParentName, &track->m_ParentName);
                track->m_ChildCRC = ReadUTFNameCRC(mapFs, g_NameChildName, &track->m_ChildName);
                track->LoadChannelNode(mapFs);
            }
            else if (std::strncmp(findData.cFileName, g_NameObjectMap, g_ObjectMapLength) == 0)
            {
                track->m_ParentCRC = ReadUTFNameCRC(mapFs, g_NameParentName, &track->m_ParentName);
                track->LoadChannelNode(mapFs);
            }
            // Retail: unreachable under the outer "Event map" test, so event maps are never loaded.
            else if (std::strncmp(findData.cFileName, g_NameEventMap, g_EventMapLength) == 0)
            {
                track->LoadChannelNode(mapFs);
            }
            if (track->m_Channel != nullptr)
            {
                float duration;
                track->m_Channel->GetDuration(&duration); // +0x10
                if (bestDuration < duration)
                {
                    if (m_LongestChannel != nullptr)
                    {
                        m_LongestChannel->Release();
                        m_LongestChannel = nullptr;
                    }
                    m_LongestChannel = track->m_Channel;
                    m_LongestChannel->AddRef();
                    bestDuration = duration;
                }
            }
        }
        if (mapFs != nullptr)
            mapFs->Release();
    } while (fileSystem->FindNext((unsigned long)findHandle, // +0x4C
                        &findData) != 0);
    fileSystem->GetFileSystemError(); // +0x78
    fileSystem->FindClose((unsigned long)findHandle); // +0x50
}

// Helpers local to this file.
namespace
{
    AnimNameEntry* InsertAnimName(CAnimScript* script, unsigned long crc)
    {
        return &script->m_Names[crc];
    }

    void StoreAnimMapNameLengths()
    {
        g_JointMapLength = (unsigned long)(std::strlen(g_NameJointMap));
        g_ObjectMapLength = (unsigned long)(std::strlen(g_NameObjectMap));
        g_EventMapLength = (unsigned long)(std::strlen(g_NameEventMap));
    }
} // namespace

unsigned long LoadAnimScriptNames(CAnimScript* script, IFileSystem* fileSystem)
{
    if (fileSystem->OpenNode(g_NameScript) == 0)
        return 0;
    StoreAnimMapNameLengths();
    WIN32_FIND_DATAA findData;
    const int findHandle = fileSystem->FindFirst(g_NameStar,
                                      &findData);
    if (findHandle != -1)
    {
        do
        {
            if (findData.cFileName[0] == '.')
                continue;
            FileSystemDesc desc;
            desc.Init(findData.cFileName, g_NameFileSystem);
            desc.m_FindHandle = (unsigned long)findHandle;
            IFileSystem* nestedFs = nullptr;
            fileSystem->CreateInstance(reinterpret_cast<Aggdesc*>(&desc), (void**)&nestedFs);
            if (((findData.dwFileAttributes >> 4) & 1) != 0)
            {
                AnimNameEntry* entry =
                    InsertAnimName(script, DACOM_CRC::GetCRC32(findData.cFileName));
                entry->LoadScriptMaps(findData.cFileName, nestedFs);
            }
            if (nestedFs != nullptr)
                nestedFs->Release();
        } while (fileSystem->FindNext((unsigned long)findHandle,
                            &findData) != 0);
        fileSystem->GetFileSystemError();
        fileSystem->FindClose((unsigned long)findHandle);
    }
    fileSystem->OpenNode(g_NameParentDot);
    return 0;
}

// .data:0662a0f0 (from the PE bytes): the __FILE__ the FDUMPs of FUN_06611b00 (0x176 / 0x189 /
// 0x193), FUN_06611e50 (0x1D8) and FUN_066124e0 (0x2F5 / 0x2FA) push.
const char* const g_FdumpFileAnim =
    "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\EngBase\\Anim\\Anim.cpp";

AnimNameEntry* FindAnimName(CAnimScript* script, unsigned long crc)
{
    AnimNameMap::iterator it = script->m_Names.find(crc);
    if (it == script->m_Names.end())
        return nullptr;
    return &it->second;
}

unsigned long LoadAnimScriptsByNameList(CAnimScript* script, IFileSystem* fileSystem,
                                       const char** names, int count)
{
    if (fileSystem->OpenNode(g_NameScript) == 0)
        return 0;
    StoreAnimMapNameLengths();
    for (int index = 0; index < count; ++index)
    {
        const char* name = names[index];
        if (name == nullptr)
        {
            FdumpAt(FDUMP_WARNING, g_FdumpFileAnim, 0x176,
                    "Null name in animation sub set. Aborting subset load.\n");
            break;
        }
        char message[0x2000];
        if ((fileSystem->GetPathAttributes(name) & 0x10) == 0)
        {
            FormatFdumpText(message,"Unknown or old style animation \"%s\". Skipping.\n", name);
            FdumpAt(FDUMP_WARNING, g_FdumpFileAnim, 0x193, message);
            continue;
        }
        if (FindAnimName(script, DACOM_CRC::GetCRC32(name)) != nullptr)
            continue;
        FileSystemDesc desc;
        desc.Init(name, g_NameFileSystem);
        IFileSystem* nestedFs = nullptr;
        if (fileSystem->CreateInstance(reinterpret_cast<Aggdesc*>(&desc), (void**)&nestedFs) == 0)
        {
            AnimNameEntry* entry = InsertAnimName(script, DACOM_CRC::GetCRC32(name));
            entry->LoadScriptMaps(name, nestedFs);
        }
        else
        {
            FormatFdumpText(message,"Failed to open animation \"%s\". Skipping.\n", name);
            FdumpAt(FDUMP_WARNING, g_FdumpFileAnim, 0x189, message);
        }
        if (nestedFs != nullptr)
            nestedFs->Release();
    }
    fileSystem->OpenNode(g_NameParentDot);
    return 0;
}

// FUN_06611f90. Record +0 is the name entry.
void AnimPlayback::CloneTypedChannels(AnimNameEntry* entry)
{
    m_Name = entry;
    this->m_Typed.resize(entry->m_Tracks.size(), nullptr);
    std::vector<CTypedChannel*>::iterator slot = this->m_Typed.begin();
    std::vector<AnimTrack>::iterator cursor = entry->m_Tracks.begin();
    while (cursor != entry->m_Tracks.end())
    {
        unsigned long type = 0;
        cursor->m_Channel->GetFlags(&type);
        CTypedChannel* typed = NewTypedChannelWithArchetype(type, cursor->m_Channel);
        typed->m_PlayState &= ~PLAY_STATE_PLAYING;
        *slot = typed;
        ++slot;
        ++cursor;
    }
}

// FUN_06612250.
unsigned long AnimPlayback::FilterTyped(IChannel* filter)
{
    std::vector<CTypedChannel*>::iterator cursor = this->m_Typed.begin();
    while (cursor != this->m_Typed.end())
    {
        CTypedChannel* typed = *cursor;
        const unsigned long type = typed->GetType();
        if (type != TYPED_TYPE_BASE)
        {
            if (filter->InMixer((unsigned long)((size_t)typed)) != 0)
                return 0;
        }
        ++cursor;
    }
    return 1;
}

// FUN_066122a0. Sole XREF LAB_066150a0.
unsigned long AnimPlayback::HasTyped(void* object)
{
    std::vector<CTypedChannel*>::iterator cursor = m_Typed.begin();
    while (cursor != m_Typed.end())
    {
        if (*cursor == object)
            return 1;
        ++cursor;
    }
    return 0;
}

// FUN_066122d0.
unsigned long AnimPlayback::TouchMappedTyped(Vector* outPos, Vector* outSampledPos)
{
    std::vector<CTypedChannel*>::iterator cursor = this->m_Typed.begin();
    while (cursor != this->m_Typed.end())
    {
        CTypedChannel* typed = *cursor;
        const unsigned long type = typed->GetType();
        if ((type & 2) != 0)
        {
            typed->TouchMapped(outPos, outSampledPos);
            return 1;
        }
        ++cursor;
    }
    return 0;
}

AnimHandleNode* g_AnimHandleHead = nullptr;

bool FindAnimHandle(unsigned long key)
{
    AnimHandleNode* node = g_AnimHandleHead;
    while (node != nullptr)
    {
        if (node->key == key)
            return true;
        node = node->next;
    }
    return false;
}

// Helpers local to this file.
namespace
{
    // FUN_06612320.
    unsigned char BindTrackTarget(AnimBindOut* out, EngineInstance* root, AnimTrack* track,
                                 void* sink, void* sinkContext, unsigned char* already)
    {
        EngineInstance* const invalid =
            reinterpret_cast<EngineInstance*>((ptrdiff_t)(-1));
        *already = 0;
        if (root == invalid && sink == nullptr)
        {
            out->kind = 0;
            out->sink = nullptr;
            out->sinkContext = nullptr;
            out->instance = nullptr;
            return 0;
        }
        out->sinkContext = sinkContext;
        if (track->m_ChildCRC != 0)
        {
            const char* childName = TextOrEmpty(track->m_ChildName);
            EngineInstance* inst = AnimEngineFindInstanceByName(root, childName);
            if (inst == invalid)
                return 0;
            const bool mapped = FindAnimHandle((unsigned long)((size_t)inst));
            *already = mapped ? 1 : 0;
            if (mapped)
                return 0;
            EngineInstance* parent = reinterpret_cast<EngineInstance*>(g_AnimEngine->GetInstanceParent((InstanceIndex)inst));
            if (parent == invalid)
                return 0;
            ArchetypeName nameOut;
            if (track->m_ParentCRC != g_AnimEngine->GetInstanceName(&nameOut, (InstanceIndex)parent)->crc)
                return 0;
            out->kind = BIND_KIND_JOINT;
            out->instance = inst;
            out->sink = sink;
            return 1;
        }
        if (track->m_ParentCRC != 0)
        {
            const char* parentName = TextOrEmpty(track->m_ParentName);
            EngineInstance* inst = AnimEngineFindInstanceByName(root, parentName);
            if (inst == invalid)
                inst = root;
            const bool mapped = FindAnimHandle((unsigned long)((size_t)inst));
            *already = mapped ? 1 : 0;
            if (mapped)
                return 0;
            out->instance = inst;
            out->kind = BIND_KIND_OBJECT;
            out->sink = sink;
            return 1;
        }
        out->instance = root;
        out->kind = BIND_KIND_ROOT;
        out->sink = sink;
        return sink != nullptr ? 1 : 0;
    }
} // namespace

// FUN_066124e0. Record +4 is Root.
void AnimPlayback::BindTracks(EngineInstance* root, void* sink, void* sinkContext)
{
    this->m_Root = root;
    m_LongestTyped = nullptr;
    float bestDuration = -1.0f;
    if (this->m_Typed.empty())
        return;
    std::vector<CTypedChannel*>::iterator cursor = this->m_Typed.begin();
    // The track cursor walks the name value's vector (+0x14 first) alongside, advancing once
    // per iteration whether or not the channel was kept.
    AnimTrack* track = m_Name->m_Tracks.data();
    while (cursor != this->m_Typed.end())
    {
        AnimBindOut bind;
        bind.kind = BIND_KIND_ROOT;
        bind.sink = nullptr;
        bind.sinkContext = nullptr;
        bind.instance = reinterpret_cast<EngineInstance*>((ptrdiff_t)-1);
        unsigned char already = 0;
        unsigned char bound = BindTrackTarget(&bind, root, track, sink, sinkContext, &already);
        if (bound != 0)
        {
            CTypedChannel* typed = *cursor;
            bound = (unsigned char)(
                typed->BindMap(
                    (unsigned long*)(&bind), root));
        }
        if (bound != 0)
        {
            float duration = 0.0f;
            track->m_Channel->GetDuration(&duration);
            if (bestDuration < duration)
            {
                m_LongestTyped = *cursor;
                bestDuration = duration;
            }
            ++cursor;
        }
        else
        {
            if (already == 0)
            {
                if (track->m_ChildCRC != 0)
                {
                    const char* parent = TextOrEmpty(track->m_ParentName);
                    const char* child = TextOrEmpty(track->m_ChildName);
                    char message[0x2000];
                    _snprintf(message, sizeof(message),
                              "%s failed to map JOINT (parent: %s, child: %s) channel",
                              m_Name->m_Name, parent, child);
                    message[sizeof(message) - 1] = '\0';
                    FdumpAt(FDUMP_WARNING, g_FdumpFileAnim, 0x2F5, message);
                }
                else if (track->m_ParentCRC != 0)
                {
                    const char* parent = TextOrEmpty(track->m_ParentName);
                    char message[0x2000];
                    _snprintf(message, sizeof(message), "%s failed to map OBJECT (%s) channel",
                              m_Name->m_Name, parent);
                    message[sizeof(message) - 1] = '\0';
                    FdumpAt(FDUMP_WARNING, g_FdumpFileAnim, 0x2FA, message);
                }
            }
            CTypedChannel* typed = *cursor;
            if (typed != nullptr)
            {
                if (typed->m_Archetype != nullptr)
                {
                    typed->m_Archetype->Release();
                    typed->m_Archetype = nullptr;
                }
                ::operator delete(typed); // Nonvirtual base: archetype released above, trivial tails.
            }
            cursor = this->m_Typed.erase(cursor);
        }
        ++track;
    }
}

// Helpers local to this file.
namespace
{
    // Rebind every channel with one play header (inlined in FUN_066126e0 and FUN_066127e0).
    unsigned long PlaybackBindAll(AnimPlayback* playback, const PlayHeader* header,
                                  unsigned long result)
    {
        unsigned long index = 0;
        while (index < playback->m_Typed.size())
        {
            if ((playback->m_Typed[index]->TryBindIfTimeValid(header) & 0xFF) == 0)
                result = 0xFFFFFFFF;                                 // no break
            index += 1;
        }
        return result;
    }

    // Reverse playback requires compatible track durations.
    unsigned long PlaybackDurationsDiffer(AnimPlayback* playback)
    {
        unsigned long result = 0;
        float first = -1.0f;
        unsigned long index = 0;
        while (index < playback->m_Typed.size())
        {
            CTypedChannel* typed = playback->m_Typed[index];
            if (first < 0.0f)
                typed->m_Archetype->GetDuration(&first);
            else
            {
                float duration = 0.0f;
                typed->m_Archetype->GetDuration(&duration);
                if (!(first == duration))
                    result = 1;
            }
            index += 1;
        }
        return result;
    }
} // namespace

// FUN_066126e0: build the play header and bind every channel with it. The three float fields
// after Rate arrive as raw dwords and are stored bit for bit.
unsigned long AnimPlayback::EvalTyped(unsigned long flags, float start, float speed,
                                       unsigned long blendDurationBits, unsigned long scaleBits,
                                       unsigned long translationScaleBits, const ::Transform* transform)
{
    // Flags bit 0 means reverse.
    const long sign = (flags & PLAY_FLAG_REVERSE) == 0 ? 1 : -1;
    const float rate = (float)(std::fabs((double)speed) *
                                          (double)sign);
    PlayHeader header;
    header.startTime = start;
    header.loopFlags = flags & 0xFE;
    header.rate = rate;
    BitCopy(header.blendDuration, blendDurationBits);
    BitCopy(header.scale, scaleBits);
    BitCopy(header.translationScale, translationScaleBits);
    header.transform = transform;
    unsigned long result = 0;
    if ((flags & 1) != 0 && m_Typed.size() != 0)
        result = PlaybackDurationsDiffer(this);
    return PlaybackBindAll(this, &header, result);
}

// FUN_066127e0: rebind every channel from the longest one's own state.
unsigned long AnimPlayback::EvalStoredTyped()
{
    CTypedChannel* longest = m_LongestTyped;
    const float start = -2.0f;
    PlayHeader header;
    header.startTime = start;
    header.loopFlags = longest->m_LoopFlags & 0xFE;
    header.rate = longest->m_Rate;
    header.blendDuration = 0.0f;
    BitCopy(header.scale, longest->m_Scale); // may hold a SetUser dword
    header.translationScale = longest->m_TranslationScale;
    header.transform = nullptr;
    return PlaybackBindAll(this, &header, 0);
}

// FUN_066128f0: clear the play bit first, then pose (unlike ChannelStopGraph).
void AnimPlayback::StopTyped()
{
    unsigned long index = 0;
    while (index < this->m_Typed.size())
    {
        CTypedChannel* typed = this->m_Typed[index];
        typed->m_PlayState &= ~PLAY_STATE_PLAYING;
        typed->ApplyFromArchetype();
        index += 1;
    }
}

// FUN_06612920.
void AnimPlayback::ApplyTyped()
{
    unsigned long index = 0;
    while (index < m_Typed.size())
    {
        m_Typed[index]->ApplyFromArchetype();
        index += 1;
    }
}

// FUN_06612940: match on the bind descriptor (typed +8). Kinds 0/1 compare the instance (+0xC),
// kind 2 the sink (+4); other kinds never match.
CTypedChannel* AnimPlayback::FindTypedByHeader(const AnimBindOut* header)
{
    unsigned long index = 0;
    while (index < this->m_Typed.size())
    {
        CTypedChannel* typed = this->m_Typed[index];
        const AnimBindOut* desc = typed->BindDesc();
        if (desc->kind == header->kind)
        {
            if (desc->kind == BIND_KIND_JOINT || desc->kind == BIND_KIND_OBJECT)
            {
                if (desc->instance == header->instance)
                    return typed;
            }
            else if (desc->kind == BIND_KIND_ROOT)
            {
                if (desc->sink == header->sink)
                    return typed;
            }
        }
        index += 1;
    }
    return reinterpret_cast<CTypedChannel*>((ptrdiff_t)(-1));
}

// FUN_066129c0.
void AnimPlayback::SetTypedTime(float time)
{
    unsigned long index = 0;
    while (index < this->m_Typed.size())
    {
        CTypedChannel* typed = this->m_Typed[index];
        typed->SetTime(time);
        index += 1;
    }
}

// FUN_066129f0: the longest channel's current time (+0x1C), despite the caller's name.
float AnimPlayback::StoredDuration()
{
    return m_LongestTyped->m_Time;
}

unsigned long RegisterAnimHandle(unsigned long key)
{
    if (key == 0xFFFFFFFF)
        return 0xFFFFFFFF;
    if (FindAnimHandle(key))
        return 0;
    AnimHandleNode* node = static_cast<AnimHandleNode*>(std::calloc(1, sizeof(AnimHandleNode)));
    if (node == nullptr)
        return 0xFFFFFFFF;
    node->key = key;
    node->next = g_AnimHandleHead;
    g_AnimHandleHead = node;
    return 0;
}

void UnregisterAnimHandle(unsigned long key)
{
    AnimHandleNode* prev = nullptr;
    AnimHandleNode* node = g_AnimHandleHead;
    while (node != nullptr)
    {
        if (node->key == key)
        {
            if (prev != nullptr)
                prev->next = node->next;
            else
                g_AnimHandleHead = node->next;
            std::free(node);
            return;
        }
        prev = node;
        node = node->next;
    }
}

// FUN_06612a00.
void AnimPlayback::FreeTyped()
{
    std::vector<CTypedChannel*>::iterator cursor = this->m_Typed.begin();
    while (cursor != this->m_Typed.end())
    {
        CTypedChannel* typed = *cursor;
        if (typed != nullptr)
        {
            if (typed->m_Archetype != nullptr)
            {
                typed->m_Archetype->Release();
                typed->m_Archetype = nullptr;
            }
            ::operator delete(typed); // Nonvirtual base: archetype released above, trivial tails.
        }
        ++cursor;
    }
    this->m_Typed.clear();
    m_LongestTyped = nullptr;
}

unsigned long DACOM_API CAnimScript::AddRef()
{
    m_RefCount += 1;
    return m_RefCount;
}

unsigned long DACOM_API CAnimScript::Release()
{
    m_RefCount -= 1;
    const unsigned long left = m_RefCount;
    if (left != 0)
        return left;
    delete this;
    return 0;
}

unsigned long DACOM_API CAnimScript::RejectOperation(void* argA, void* argB)
{
    (void)argA;
    (void)argB;
    return 0xFFFFFFFF;
}

AnimTrack::~AnimTrack()
{
    if (m_ParentName != nullptr)
        std::free(m_ParentName);
    if (m_ChildName != nullptr)
        std::free(m_ChildName);
    if (m_Channel != nullptr)
    {
        m_Channel->Release();
        m_Channel = nullptr;
    }
}

AnimTrack::AnimTrack(const AnimTrack& other)
    : m_Channel(other.m_Channel)
    , m_ParentCRC(other.m_ParentCRC)
    , m_ChildCRC(other.m_ChildCRC)
    , m_ParentName(nullptr)
    , m_ChildName(nullptr)
{
    if (m_Channel != nullptr)
        m_Channel->AddRef();
    if (other.m_ParentName != nullptr)
        m_ParentName = _strdup(other.m_ParentName);
    if (other.m_ChildName != nullptr)
        m_ChildName = _strdup(other.m_ChildName);
}
