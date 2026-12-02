// The character body cache: building a skeletal deformable from a Costume (four bodyparts and
// up to four accessories), finding an already built body, and playing animations on it.
//
// The structures and the retail layout checks are in engine_character.h.
//
// Retail: freelancer.exe, cmn\EngineCharacter.

#include "Common/Graphics/engine_character.h"

#include "GameFlow/character_info.h" // GetCharacterInfoDB (FUN_004356c0), AcquireScriptByName (FUN_00434e90)
#include "Common/Goods.h"
#include "Common/INIReader.h"
#include "Common/misc_util.h"

#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "EngBase/EngBase.h"
#include "ReadFile/ReadFile.h" // IFileSystem : IComponentFactory (DALib::g_Data into DeformLODDesc)
#include "Port/BitCast.h"

#include <stdint.h>
#include <string.h>

static_assert(sizeof(EngineCharacterPartPath) == 0x94, "EngineCharacter part path is 0x94");
static_assert(sizeof(DeformPartDesc) == 0x18, "EngineCharacter part entry is 0x18");
static_assert(sizeof(DeformLODDesc) == 0xc, "EngineCharacter part source is 0xc");
static_assert(offsetof(EngineCharacterBodyDesc, m_Entry) == 0x68, "BodyDesc entries at +0x68");
static_assert(offsetof(EngineCharacterBodyDesc, m_Part) == 0x128, "BodyDesc paths at +0x128");
static_assert(sizeof(EngineCharacterBodyDesc) == 0x5c8, "BodyDesc is 0x5c8");
static_assert(sizeof(EngineCharacterBody) == 0x298, "EngineCharacter body is 0x298");
static_assert(offsetof(EngineCharacterBody, m_AnimNames) == 0x44, "body anim names at +0x44");
static_assert(offsetof(EngineCharacterBody, m_AnimIDs) == 0x254, "body anim ids at +0x254");
static_assert(offsetof(EngineCharacterBody, m_RootTransform) == 0x268, "body transform at +0x268");
static_assert(offsetof(EngineCharacterAccessoryLink, m_AccessoryHardpoint) == 0x84, "link +0x84");
static_assert(offsetof(EngineCharacterAccessoryLink, m_CharacterHardpoint) == 0xc8, "link +0xc8");
static_assert(offsetof(EngineCharacterAccessoryLink, m_MaterialPaths) == 0x10c, "link +0x10c");

namespace
{
    char const g_EngineCharacterH[] = "cmn\\EngineCharacter.h";

    // The MSVCP60 empty string every "CStr or empty" read falls back to.
    char const g_Empty[] = "";

    // std::string::CStr() of a VC6 string reads its +4 pointer and falls back to the shared
    // empty string when it is null.
    char const* CStrOrEmpty(std::string const& text)
    {
        return text.c_str();
    }

    void EmptyName(FixedString<0x80>& name)
    {
        name.length = 0;
        name.data[0] = '\0';
    }
}

// ============================================================================================
// EngineCharacterBodyDesc
// ============================================================================================

EngineCharacterBodyDesc::EngineCharacterBodyDesc(Costume const& source)
{
    // FUN_004c9f00.
    for (int index = 0; index < 8; ++index)
    {
        m_Entry[index].lodCount = 0;
        m_Entry[index].lods = nullptr;
        m_Entry[index].field08 = 0;
        m_Entry[index].path = nullptr;
        m_Entry[index].flags = 0;
        m_Entry[index].lodLimit = 0xFFFFFFFF;
    }
    for (int index = 0; index < 8; ++index)
    {
        m_Part[index].path.length = 0;
        m_Part[index].path.data[0] = '\0';
    }
    m_Count = 0;
    m_Entries = &m_Entry[0];

    // m_PartIDs[1] as type 0, in front of whatever is there.
    unsigned long const id1 = source.m_PartIDs[1];
    CostumeDescriptions const* descs = GetCostumeDescriptions();
    if (id1 != 0)
    {
        char const* path = nullptr;
        Bodypart const* const found = descs->FindBodypart(0, id1);
        if (found != nullptr)
            path = CStrOrEmpty(found->m_Mesh);
        int const old = m_Count;
        if (old < 8)
        {
            m_Count = old + 1;
            int slot = old;
            if (old != 0)
            {
                ShiftPartsUp();
                slot = 0;
            }
            SetPart(slot, 0, path);
        }
    }

    // m_PartIDs[0] as type 1, appended.
    unsigned long const id0 = source.m_PartIDs[0];
    descs = GetCostumeDescriptions();
    if (id0 != 0)
    {
        char const* path = nullptr;
        Bodypart const* const found = descs->FindBodypart(1, id0);
        if (found != nullptr)
            path = CStrOrEmpty(found->m_Mesh);
        int const old = m_Count;
        if (old < 8)
        {
            m_Count = old + 1;
            SetPart(old, 1, path);
        }
    }

    // m_PartIDs[2] as type 2 through AddPart.
    unsigned long const id2 = source.m_PartIDs[2];
    descs = GetCostumeDescriptions();
    if (id2 != 0)
    {
        char const* path = nullptr;
        Bodypart const* const found = descs->FindBodypart(2, id2);
        if (found != nullptr)
            path = CStrOrEmpty(found->m_Mesh);
        AddPart(2, path);
    }

    // m_PartIDs[3] as type 3, appended.
    unsigned long const id3 = source.m_PartIDs[3];
    descs = GetCostumeDescriptions();
    if (id3 == 0)
        return;

    char const* path = nullptr;
    Bodypart const* const found = descs->FindBodypart(3, id3);
    if (found != nullptr)
        path = CStrOrEmpty(found->m_Mesh);
    int const old = m_Count;
    if (old < 8)
    {
        m_Count = old + 1;
        SetPart(old, 3, path);
    }
}

void EngineCharacterBodyDesc::AddPart(int typeID, char const* path)
{
    // FUN_004ca070.
    int slot = m_Count;
    if (slot >= 8)
        return;
    m_Count = slot + 1;
    if (typeID == 0 && slot != 0)
    {
        // FUN_004ca2f0's body, inlined in retail.
        ShiftPartsUp();
        slot = 0;
    }
    // FUN_004ca220's body, inlined in retail.
    SetPart(slot, typeID, path);
}

void EngineCharacterBodyDesc::SetPart(int index, int typeID, char const* path)
{
    // FUN_004ca220.
    EngineCharacterPartPath& record = m_Part[index];
    record.path = path; // null -> "", else <= 0x7f chars
    record.source.fileSystem = DALib::g_Data;
    record.source.name = record.path.data;
    DeformPartDesc& slot = m_Entry[index];
    slot.lods = &record.source;
    slot.field08 = 0;
    slot.path = nullptr;
    slot.lodCount = 1;
    slot.flags = 1;
    record.typeID = typeID;
}

void EngineCharacterBodyDesc::ShiftPartsUp()
{
    // FUN_004ca2f0: from slot 7 down to slot 1, each takes slot - 1.
    for (int index = 7; index >= 1; --index)
    {
        EngineCharacterPartPath& to = m_Part[index];
        EngineCharacterPartPath const& from = m_Part[index - 1];
        to.path = from.path.data;                    // strlen, <= 0x7f
        to.typeID = from.typeID;                     // +0x90
        to.source = from.source;                     // +0x84..+0x8c
        m_Entry[index] = m_Entry[index - 1];             // six dwords
        m_Entry[index].lods = &to.source;
        to.source.name = to.path.data;
    }
}

void* EngineCharacterBodyDesc::CreateDeformable()
{
    // FUN_004ca3c0.
    void* instance = nullptr;
    if (m_Count == 0)
        return nullptr;

    Archetype::CliMaterialEntry* materials[8];
    for (int index = 0; index < m_Count; ++index)
    {
        char const* const pathText = m_Entries[index].lods->name;
        materials[index] = Archetype::ResolveMaterialEntry(pathText, true, 0xffffffff);
    }

    if (DALib::g_Deform->CreateAlias(&instance, reinterpret_cast<DeformPartTable*>(this), nullptr,
                                   nullptr, nullptr) != 0)
    {
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: BodyDesc - failed to create deformable with %d parts\n",
              g_EngineCharacterH, 0xd5, m_Count);
        instance = nullptr;
    }

    for (int index = 0; index < m_Count; ++index)
        Archetype::ReleaseMaterialEntrySlot(&materials[index]); // FUN_0041b030
    return instance;
}

// ============================================================================================
// EngineCharacterAccessoryLink
// ============================================================================================

EngineCharacterAccessoryLink::EngineCharacterAccessoryLink()
{
    // FUN_004c9de0.
    m_Mesh.length = 0;
    m_Mesh.data[0] = '\0';
    m_AccessoryHardpoint.length = 0;
    m_AccessoryHardpoint.data[0] = '\0';
    m_CharacterHardpoint.length = 0;
    m_CharacterHardpoint.data[0] = '\0';
    m_MaterialPaths.cookie = 0;
    m_MaterialPaths.begin = nullptr;
    m_MaterialPaths.end = nullptr;
    m_MaterialPaths.capacity = nullptr;
}

EngineCharacterAccessoryLink::~EngineCharacterAccessoryLink()
{
    // FUN_004de730 / FUN_004ca610: free the buffer, zero the three pointers.
    delete[] m_MaterialPaths.begin;
    m_MaterialPaths.begin = nullptr;
    m_MaterialPaths.end = nullptr;
    m_MaterialPaths.capacity = nullptr;
}

InstanceIndex EngineCharacterAccessoryLink::Connect(long bone)
{
    // FUN_004c9e20.
    const InstanceIndex instance = MiscUtilLoadEngineInstance(m_Mesh.data, DALib::g_Data, nullptr, nullptr,
                                                      &m_MaterialPaths, nullptr, nullptr);
    long hardpoint = -1;
    bool failed = true;
    if (FindHardpoint(bone, m_CharacterHardpoint.data, hardpoint))
    {
        HardpointKey accessoryKey;
        accessoryKey.name = m_AccessoryHardpoint.data;
        accessoryKey.crc = DACOM_CRC::GetCRC32(m_AccessoryHardpoint.data);
        HardpointKey characterKey;
        characterKey.name = m_CharacterHardpoint.data;
        characterKey.crc = DACOM_CRC::GetCRC32(m_CharacterHardpoint.data);
        failed = DALib::g_Hardpoint->ConnectHardpoints(hardpoint,
                                                     &characterKey, instance,
                                                     &accessoryKey) != 0;
    }
    if (!failed)
        return instance;

    g_Fdump(FDUMP_WARNING,
          "%s(%d) : *** WARNING: Accessory - connection failed! (%s)  acc_hp='%s'  "
          "obj_hp='%s'\n",
          g_EngineCharacterH, 0x4e, m_Mesh.data, m_AccessoryHardpoint.data,
          m_CharacterHardpoint.data);
    return instance;
}

// ============================================================================================
// EngineCharacterBody
// ============================================================================================

EngineCharacterBody::EngineCharacterBody()
{
    // The holders are built by their member initialisers (FUN_00420d40: instance -1, both
    // material slots null). The names are emptied twice, as in retail.
    for (int index = 0; index < 4; ++index)
        EmptyName(m_AnimNames[index]);
    // FUN_004215b0 on +0x268, then +0x28c..+0x294 zeroed.
    TransformSetIdentity(m_RootTransform);
    m_Deformable = nullptr;
    for (int index = 0; index < 4; ++index)
    {
        EmptyName(m_AnimNames[index]);
        m_AnimIDs[index] = -1;
    }
    m_AnimRate = 1.0f;
}

EngineCharacterBody::~EngineCharacterBody()
{
    // FUN_004ca530.
    Reset();
}

void EngineCharacterBody::StopAnimations()
{
    // FUN_004c9a30.
    if (m_Deformable == nullptr)
        return;
    DALib::g_Deform->DestroyAll(m_Deformable);
    for (int index = 0; index < 4; ++index)
    {
        if (m_AnimIDs[index] != -1)
        {
            EmptyName(m_AnimNames[index]);
            m_AnimIDs[index] = -1;
        }
    }
}

void EngineCharacterBody::Reset()
{
    // FUN_004ca4b0.
    StopAnimations();
    for (int index = 0; index < 4; ++index)
        m_Accessories[index].Release(); // FUN_00420f70
    if (m_Deformable != nullptr)
    {
        DALib::g_Deform->Destroy(m_Deformable);
        m_Deformable = nullptr;
    }
}

long EngineCharacterBody::GetRootBone() const
{
    // FUN_004ca480.
    int bone = -1;
    if (m_Deformable != nullptr)
        DALib::g_Deform->GetFirstBone(m_Deformable, &bone);
    return bone;
}

Transform* EngineCharacterBody::GetRootTransform(Transform* out) const
{
    // FUN_004cba10. The bone lookup is inlined (the same body as FUN_004ca480).
    int bone = -1;
    if (m_Deformable != nullptr)
        DALib::g_Deform->GetFirstBone(m_Deformable, &bone);
    const Transform* const source = DALib::g_Engine->GetInstanceTransform(bone);
    *out = *source;
    return out;
}

void EngineCharacterBody::Advance(float dt)
{
    // FUN_004cba60.
    if (m_Deformable == nullptr)
        return;
    float const scaled = dt * m_AnimRate;

    int bone = -1;
    DALib::g_Deform->GetFirstBone(m_Deformable, &bone);
    DALib::g_Anim->MixerWalk((unsigned long)bone, scaled);

    // The bone read again (the same test as FUN_004ca480), then UpdateInstance with the scaled
    // time as its third argument.
    int root = -1;
    if (m_Deformable != nullptr)
        DALib::g_Deform->GetFirstBone(m_Deformable, &root);
    DALib::g_Engine->UpdateInstance(root, 0, AsOpaqueDword(scaled));

    // No playback left -> every slot emptied (no id test here, unlike StopAnimations).
    int running = 0;
    DALib::g_Deform->GetListCount(m_Deformable, &running);
    if (running != 0)
        return;

    for (int index = 0; index < 4; ++index)
    {
        EmptyName(m_AnimNames[index]);
        m_AnimIDs[index] = -1;
    }
}

bool EngineCharacterBody::Build(Costume const& key)
{
    // FUN_0059b220 (thiscall on UIWinDeform +0x8c, RET 4) -- UIWin.cpp's own copy of the body
    // build FindOrCreate (FUN_004c9a80) inlines.
    Reset();

    // The part description (FUN_0059b6b0 per bodypart, in FUN_004c9f00's order) and the
    // deformable (FUN_004ca3c0's body).
    {
        EngineCharacterBodyDesc desc(key);
        m_Deformable = desc.CreateDeformable();
    }

    // The accessories, as FindOrCreate's loop (the same off-by-one bound; the holder pointer
    // advanced for every index); FUN_004c9e20's body is inlined here.
    CostumeDescriptions const* const descs = GetCostumeDescriptions();
    CMeshHolder* holder = &m_Accessories[0];
    for (int index = 0; index < (int)key.m_AccessoryCount; ++index, ++holder)
    {
        if ((unsigned)index > 4)
            break;
        Accessory const* const found = descs->FindAccessory(key.m_AccessoryIDs[index]);
        if (found == nullptr)
            continue;

        EngineCharacterAccessoryLink link; // FUN_005a6900 + the three TString clears
        link.m_Mesh = CStrOrEmpty(found->m_Mesh);                              // FUN_004cec20
        link.m_CharacterHardpoint = CStrOrEmpty(found->m_CharacterHardpoint);  // FUN_004cebc0
        link.m_AccessoryHardpoint = CStrOrEmpty(found->m_AccessoryHardpoint);  // FUN_004cebc0
        holder->m_EngineInstance = link.Connect(GetRootBone());

        // With a material library, the first one into the holder (FUN_00420f30).
        if (found->m_Materials.empty())
            continue;

        char const* const first = CStrOrEmpty(found->m_Materials.front());
        CacheString material;
        material.Clear();
        material.m_Value = StringAlloc(first, true);
        holder->SetMaterials(material.m_Value, nullptr);
    } // Link destroyed (FUN_004de730)

    return m_Deformable != nullptr;
}

bool EngineCharacterBody::IsPlaybackIdle() const
{
    // FUN_00560a80. Retail does not test Deformable for null.
    int running = 0;
    DALib::g_Deform->GetListCount(m_Deformable, &running);
    return running == 0;
}

bool EngineCharacterBody::PlayAnimation(char const* name, unsigned arg2, float arg3, float arg4,
                                         int arg5)
{
    // FUN_00560ab0. FUN_004cba10's body first.
    GetRootTransform(&m_RootTransform);

    if (name == nullptr || name[0] == '\0')
        return false;

    // The first slot whose id is -1.
    int slot = -1;
    for (int index = 0; index < 4; ++index)
    {
        if (m_AnimIDs[index] == -1)
        {
            slot = index;
            break;
        }
    }

    // Retail (FUN_00560ab0, 00560b11..00560b36) goes on with slot -1 when all four are in use:
    // the name is copied 0x84 bytes in front of m_AnimNames[0], over the heap memory before the
    // body, and Play writes the id into the tail of the fourth name. The port starts nothing then
    // and returns false, as for an empty name; the four running playbacks are left alone.
    if (slot == -1)
        return false;
    m_AnimNames[slot] = name;

    void* const script = GetCharacterInfoDB()->AcquireScriptByName(m_AnimNames[slot].data);

    // IDeformable::Play takes every trailing argument as a dword; a float goes through as its
    // bit pattern.
    Genresult const result = DALib::g_Deform->Play(m_Deformable, &m_AnimIDs[slot], script,
                                                 const_cast<char*>(name), BitCast<void*>(arg2),
                                                 BitCast<void*>(arg3), BitCast<void*>(arg4),
                                                 BitCast<void*>(1.0f),
                                                 BitCast<void*>((unsigned)arg5),
                                                 BitCast<void*>(-1.0f), nullptr);
    if (result != 0)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: failed to play character animation '%s'\n",
              g_EngineCharacterH, 0x1f7, name);
    }
    return result == 0;
}

// ============================================================================================
// EngineCharacterCache
// ============================================================================================

EngineCharacterCache g_EngineCharacterCache;

EngineCharacterCache::EngineCharacterCache()
{
    // FUN_004c98c0: the sentinel node, size 0.
}

EngineCharacterCache::~EngineCharacterCache()
{
    // FUN_004c9900.
    std::list<EngineCharacterCacheNode>::iterator it = m_Nodes.begin();
    while (it != m_Nodes.end())
    {
        EngineCharacterBody* const body = it->body;
        if (body != nullptr)
        {
            // FUN_004ca530 + free, inlined in retail.
            delete body;
        }
        it->body = nullptr;
        it = m_Nodes.erase(it);
    }
}

EngineCharacterBody* EngineCharacterCache::FindOrCreate(Costume const& key)
{
    // FUN_004c9a80.
    for (std::list<EngineCharacterCacheNode>::iterator it = m_Nodes.begin(); it != m_Nodes.end();
         ++it)
    {
        if (CostumeIsEqual(it->costumeKey, key))
        {
            ++it->refCount;
            return it->body;
        }
    }

    // Only the first Count accessory ids are copied.
    EngineCharacterCacheNode node;
    node.costumeKey.m_PartIDs[0] = key.m_PartIDs[0];
    node.costumeKey.m_PartIDs[1] = key.m_PartIDs[1];
    node.costumeKey.m_PartIDs[2] = key.m_PartIDs[2];
    node.costumeKey.m_PartIDs[3] = key.m_PartIDs[3];
    node.costumeKey.m_AccessoryCount = key.m_AccessoryCount;
    for (unsigned index = 0; (int)index < (int)key.m_AccessoryCount;
         ++index)
        node.costumeKey.m_AccessoryIDs[index] = key.m_AccessoryIDs[index];

    EngineCharacterBody* body = new EngineCharacterBody();

    body->Reset();
    {
        EngineCharacterBodyDesc desc(key);
        body->m_Deformable = desc.CreateDeformable();
    }

    // Retail bug, kept: the bound is `i > 4`, so a costume with five or more accessories
    // reaches index 4 -- one holder past the four the body has, over m_AnimNames[0]. Shipped
    // costume tables never have that many.
    CostumeDescriptions const* const descs = GetCostumeDescriptions();
    CMeshHolder* holder = &body->m_Accessories[0];
    for (int index = 0; index < (int)key.m_AccessoryCount; ++index, ++holder)
    {
        if ((unsigned)index > 4)
            break;
        Accessory const* const found = descs->FindAccessory(key.m_AccessoryIDs[index]);
        if (found == nullptr)
            continue;

        EngineCharacterAccessoryLink link;
        link.m_Mesh = CStrOrEmpty(found->m_Mesh);
        link.m_CharacterHardpoint = CStrOrEmpty(found->m_CharacterHardpoint);
        link.m_AccessoryHardpoint = CStrOrEmpty(found->m_AccessoryHardpoint);
        holder->m_EngineInstance = link.Connect(body->GetRootBone());

        // With a material library, the first one (the local is never cleared again) into the
        // holder's first material slot.
        if (found->m_Materials.empty())
            continue;

        char const* const first = CStrOrEmpty(found->m_Materials.front());
        CacheString material;
        material.Clear();
        material.m_Value = StringAlloc(first, true);
        holder->SetMaterials(material.m_Value, nullptr);
    }

    if (body->m_Deformable == nullptr)
    {
        delete body;
        body = nullptr;
    }

    // Appended with count 1, the null body included.
    node.body = body;
    node.refCount = 1;
    m_Nodes.push_back(node);
    return body;
}

void EngineCharacterCache::DeleteAll()
{
    // Inlined in HUD_Receiver's destructor.
    std::list<EngineCharacterCacheNode>::iterator it = m_Nodes.begin();
    while (it != m_Nodes.end())
    {
        if (it->body != nullptr)
            delete it->body; // FUN_004ceb30(1): FUN_004ca530 + free
        it->body = nullptr;
        it = m_Nodes.erase(it);
    }
}
