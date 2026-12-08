// The character body cache: building a skeletal deformable from a Costume (four bodyparts and
// up to four accessories), finding an already built body, and playing animations on it.
//
// The structures and the retail layout checks are in EngineCharacter.h.
//
// Retail: freelancer.exe, cmn\EngineCharacter.h.

#include "EngineCharacter.h"

#include "GameFlow/CharacterInfoDB.h" // GetCharacterInfoDB (FUN_004356c0), AcquireScriptByName (FUN_00434e90)
#include "Common/Hardpoint.h"
#include "Common/INIReader.h"
#include "Common/MiscUtil.h"

#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "EngBase/EngBase.h"
#include "ReadFile/ReadFile.h" // IFileSystem : IComponentFactory (DALib::g_DataFileSystem into DeformLODDesc)
#include "Port/BitCast.h"

#include <stdint.h>
#include <string.h>

static_assert(sizeof(EngineCharacterBodyDesc) == 0x5c8, "BodyDesc is 0x5c8");

// Helpers local to this file.
namespace
{
    char const g_EngineCharacterH[] = "cmn\\EngineCharacter.h";

    // std::string::CStr() of a VC6 string reads its +4 pointer and falls back to the shared
    // empty string when it is null.
    char const* CStrOrEmpty(std::string const& text)
    {
        return text.c_str();
    }

    void EmptyName(FixedString<0x80>& name)
    {
        name.Length = 0;
        name.Data[0] = '\0';
    }
} // namespace

// ============================================================================================
// EngineCharacterBodyDesc
// ============================================================================================

EngineCharacterBodyDesc::EngineCharacterBodyDesc(Costume const& source)
{
    // FUN_004c9f00.
    for (int index = 0; index < 8; ++index)
    {
        m_Entry[index].LODCount = 0;
        m_Entry[index].LODs = nullptr;
        m_Entry[index].Field08 = 0;
        m_Entry[index].Path = nullptr;
        m_Entry[index].Flags = 0;
        m_Entry[index].LODLimit = 0xFFFFFFFF;
    }
    for (int index = 0; index < 8; ++index)
    {
        m_Part[index].Path.Length = 0;
        m_Part[index].Path.Data[0] = '\0';
    }
    m_Count = 0;
    m_Entries = &m_Entry[0];

    // partIDs[1] as type 0, in front of whatever is there.
    unsigned long const id1 = source.PartIDs[1];
    CostumeDescriptions const* descs = GetCostumeDescriptions();
    if (id1 != 0)
    {
        char const* path = nullptr;
        Bodypart const* const found = descs->FindBodypart(0, id1);
        if (found != nullptr)
            path = CStrOrEmpty(found->Mesh);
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

    // partIDs[0] as type 1, appended.
    unsigned long const id0 = source.PartIDs[0];
    descs = GetCostumeDescriptions();
    if (id0 != 0)
    {
        char const* path = nullptr;
        Bodypart const* const found = descs->FindBodypart(1, id0);
        if (found != nullptr)
            path = CStrOrEmpty(found->Mesh);
        int const old = m_Count;
        if (old < 8)
        {
            m_Count = old + 1;
            SetPart(old, 1, path);
        }
    }

    // partIDs[2] as type 2 through AddPart.
    unsigned long const id2 = source.PartIDs[2];
    descs = GetCostumeDescriptions();
    if (id2 != 0)
    {
        char const* path = nullptr;
        Bodypart const* const found = descs->FindBodypart(2, id2);
        if (found != nullptr)
            path = CStrOrEmpty(found->Mesh);
        AddPart(2, path);
    }

    // partIDs[3] as type 3, appended.
    unsigned long const id3 = source.PartIDs[3];
    descs = GetCostumeDescriptions();
    if (id3 == 0)
        return;

    char const* path = nullptr;
    Bodypart const* const found = descs->FindBodypart(3, id3);
    if (found != nullptr)
        path = CStrOrEmpty(found->Mesh);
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
    record.Path = path; // null -> "", else <= 0x7f chars
    record.Source.FileSystem = DALib::g_DataFileSystem;
    record.Source.Name = record.Path.Data;
    DeformPartDesc& slot = m_Entry[index];
    slot.LODs = &record.Source;
    slot.Field08 = 0;
    slot.Path = nullptr;
    slot.LODCount = 1;
    slot.Flags = 1;
    record.TypeID = typeID;
}

void EngineCharacterBodyDesc::ShiftPartsUp()
{
    // FUN_004ca2f0: from slot 7 down to slot 1, each takes slot - 1.
    for (int index = 7; index >= 1; --index)
    {
        EngineCharacterPartPath& to = m_Part[index];
        EngineCharacterPartPath const& from = m_Part[index - 1];
        to.Path = from.Path.Data;                    // strlen, <= 0x7f
        to.TypeID = from.TypeID;                     // +0x90
        to.Source = from.Source;                     // +0x84..+0x8c
        m_Entry[index] = m_Entry[index - 1];             // six dwords
        m_Entry[index].LODs = &to.Source;
        to.Source.Name = to.Path.Data;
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
        char const* const pathText = m_Entries[index].LODs->Name;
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
    Mesh.Length = 0;
    Mesh.Data[0] = '\0';
    AccessoryHardpoint.Length = 0;
    AccessoryHardpoint.Data[0] = '\0';
    CharacterHardpoint.Length = 0;
    CharacterHardpoint.Data[0] = '\0';
    MaterialPaths.Cookie = 0;
    MaterialPaths.Begin = nullptr;
    MaterialPaths.End = nullptr;
    MaterialPaths.Capacity = nullptr;
}

EngineCharacterAccessoryLink::~EngineCharacterAccessoryLink()
{
    // FUN_004de730 / FUN_004ca610: free the buffer, zero the three pointers.
    delete[] MaterialPaths.Begin;
    MaterialPaths.Begin = nullptr;
    MaterialPaths.End = nullptr;
    MaterialPaths.Capacity = nullptr;
}

InstanceIndex EngineCharacterAccessoryLink::Connect(long bone)
{
    // FUN_004c9e20.
    const InstanceIndex instance = MiscUtilLoadEngineInstance(Mesh.Data, DALib::g_DataFileSystem, nullptr, nullptr,
                                                      &MaterialPaths, nullptr, nullptr);
    long hardpoint = -1;
    bool failed = true;
    if (FindHardpoint(bone, CharacterHardpoint.Data, hardpoint))
    {
        NameKey accessoryKey;
        accessoryKey.Name = AccessoryHardpoint.Data;
        accessoryKey.CRC = DACOM_CRC::GetCRC32(AccessoryHardpoint.Data);
        NameKey characterKey;
        characterKey.Name = CharacterHardpoint.Data;
        characterKey.CRC = DACOM_CRC::GetCRC32(CharacterHardpoint.Data);
        failed = DALib::g_Hardpoint->ConnectHardpoints(hardpoint,
                                                     &characterKey, instance,
                                                     &accessoryKey) != 0;
    }
    if (!failed)
        return instance;

    g_Fdump(FDUMP_WARNING,
          "%s(%d) : *** WARNING: Accessory - connection failed! (%s)  acc_hp='%s'  "
          "obj_hp='%s'\n",
          g_EngineCharacterH, 0x4e, Mesh.Data, AccessoryHardpoint.Data,
          CharacterHardpoint.Data);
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
    for (int index = 0; index < (int)key.AccessoryCount; ++index, ++holder)
    {
        if ((unsigned)index > 4)
            break;
        Accessory const* const found = descs->FindAccessory(key.AccessoryIDs[index]);
        if (found == nullptr)
            continue;

        EngineCharacterAccessoryLink link; // FUN_005a6900 + the three TString clears
        link.Mesh = CStrOrEmpty(found->Mesh);                              // FUN_004cec20
        link.CharacterHardpoint = CStrOrEmpty(found->CharacterHardpoint);  // FUN_004cebc0
        link.AccessoryHardpoint = CStrOrEmpty(found->AccessoryHardpoint);  // FUN_004cebc0
        holder->EngineInstance = link.Connect(GetRootBone());

        // With a material library, the first one into the holder (FUN_00420f30).
        if (found->Materials.empty())
            continue;

        char const* const first = CStrOrEmpty(found->Materials.front());
        CacheString material;
        material.Clear();
        material.Value = StringAlloc(first, true);
        holder->SetMaterials(material.Value, nullptr);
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

bool EngineCharacterBody::PlayAnimation(char const* name, unsigned time, float blendDuration, float speed,
                                         int flags)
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

    void* const script = GetCharacterInfoDB()->AcquireScriptByName(m_AnimNames[slot].Data);

    // IDeformable::Play takes every trailing argument as a dword; a float goes through as its
    // bit pattern.
    Genresult const result = DALib::g_Deform->Play(m_Deformable, &m_AnimIDs[slot], script,
                                                 const_cast<char*>(name), BitCast<void*>(time),
                                                 BitCast<void*>(blendDuration), BitCast<void*>(speed),
                                                 BitCast<void*>(1.0f),
                                                 BitCast<void*>((unsigned)flags),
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
        EngineCharacterBody* const body = it->Body;
        if (body != nullptr)
        {
            // FUN_004ca530 + free, inlined in retail.
            delete body;
        }
        it->Body = nullptr;
        it = m_Nodes.erase(it);
    }
}

EngineCharacterBody* EngineCharacterCache::FindOrCreate(Costume const& key)
{
    // FUN_004c9a80.
    for (std::list<EngineCharacterCacheNode>::iterator it = m_Nodes.begin(); it != m_Nodes.end();
         ++it)
    {
        if (CostumeIsEqual(it->CostumeKey, key))
        {
            ++it->RefCount;
            return it->Body;
        }
    }

    // Only the first Count accessory ids are copied.
    EngineCharacterCacheNode node;
    node.CostumeKey.PartIDs[0] = key.PartIDs[0];
    node.CostumeKey.PartIDs[1] = key.PartIDs[1];
    node.CostumeKey.PartIDs[2] = key.PartIDs[2];
    node.CostumeKey.PartIDs[3] = key.PartIDs[3];
    node.CostumeKey.AccessoryCount = key.AccessoryCount;
    for (unsigned index = 0; (int)index < (int)key.AccessoryCount;
         ++index)
        node.CostumeKey.AccessoryIDs[index] = key.AccessoryIDs[index];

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
    for (int index = 0; index < (int)key.AccessoryCount; ++index, ++holder)
    {
        if ((unsigned)index > 4)
            break;
        Accessory const* const found = descs->FindAccessory(key.AccessoryIDs[index]);
        if (found == nullptr)
            continue;

        EngineCharacterAccessoryLink link;
        link.Mesh = CStrOrEmpty(found->Mesh);
        link.CharacterHardpoint = CStrOrEmpty(found->CharacterHardpoint);
        link.AccessoryHardpoint = CStrOrEmpty(found->AccessoryHardpoint);
        holder->EngineInstance = link.Connect(body->GetRootBone());

        // With a material library, the first one (the local is never cleared again) into the
        // holder's first material slot.
        if (found->Materials.empty())
            continue;

        char const* const first = CStrOrEmpty(found->Materials.front());
        CacheString material;
        material.Clear();
        material.Value = StringAlloc(first, true);
        holder->SetMaterials(material.Value, nullptr);
    }

    if (body->m_Deformable == nullptr)
    {
        delete body;
        body = nullptr;
    }

    // Appended with count 1, the null body included.
    node.Body = body;
    node.RefCount = 1;
    m_Nodes.push_back(node);
    return body;
}

void EngineCharacterCache::DeleteAll()
{
    // Inlined in HUD_Receiver's destructor.
    std::list<EngineCharacterCacheNode>::iterator it = m_Nodes.begin();
    while (it != m_Nodes.end())
    {
        if (it->Body != nullptr)
            delete it->Body; // FUN_004ceb30(1): FUN_004ca530 + free
        it->Body = nullptr;
        it = m_Nodes.erase(it);
    }
}
