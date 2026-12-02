// The material library service: loads the "Material library" node of a file, creates each
// material by type name (after the [MaterialMap] renaming and regex rules), and finds materials
// by name CRC. Declared in MaterialLibrary.h.
//
// Retail: Shading.dll, Src\Shading\Materials\MaterialLibrary.cpp.

#include "MaterialLibrary.h"

#include "Material.h"
#include "MaterialBatcher.h"

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <new>

CMaterialLibraryController::CMaterialLibraryController(CMaterialLibrary* inOwner)
    : m_Owner(inOwner)
{
}

Genresult DACOM_API CMaterialLibraryController::QueryInterface(const char* iid, void** out)
{
    // LAB_06ecf100: interface table DAT_06ed2fe0 (IMaterialLibrary +0, IAggregateComponent +4).
    IDAComponent* face;
    if (std::strcmp(iid, Iids::g_MaterialLibrary) == 0)
        face = m_Owner;
    else if (std::strcmp(iid, Iids::g_AggregateComponent) == 0)
        face = &m_Owner->m_Aggregate;
    else
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    face->AddRef();
    *out = face;
    return GR_OK;
}

unsigned long DACOM_API CMaterialLibraryController::AddRef()
{
    // FUN_06ecb930 (identical-code-folded, shared).
    return ++m_Owner->m_RefCount;
}

unsigned long DACOM_API CMaterialLibraryController::Release()
{
    // LAB_06ecf1c0: the count saturates at 0; the destructor sees 1.
    if (m_Owner->m_RefCount > 0)
        --m_Owner->m_RefCount;
    const unsigned long result = m_Owner->m_RefCount;
    if (result == 0)
    {
        m_Owner->m_RefCount = 1;
        delete m_Owner;
        return 0;
    }
    return result;
}

CFLibraryAggregate::CFLibraryAggregate() : m_Owner(nullptr) {}

Genresult DACOM_API CFLibraryAggregate::QueryInterface(const char* iid, void** out)
{
    return m_Owner->QueryInterface(iid, out);
}

unsigned long DACOM_API CFLibraryAggregate::AddRef()
{
    return m_Owner->AddRef();
}

unsigned long DACOM_API CFLibraryAggregate::Release()
{
    return m_Owner->Release();
}

Genresult DACOM_API CFLibraryAggregate::Initialize()
{
    if (m_Owner->m_OwnerBatcher != nullptr)
        return m_Owner->m_OwnerBatcher->StartupFromOuter();
    return m_Owner->InitializeBase(m_Owner->m_Outer);
}

Genresult CMaterialLibrary::InitializeFromDescriptor(const MaterialAggregateDesc* desc)
{
    // FUN_06ecbfb0: mandatory descriptor, copy +8 outer into library +40.
    m_Outer = desc->outerAt8;
    return GR_OK;
}

Genresult CMaterialLibrary::InitializeBase(IDAComponent* inOuter)
{
    // FUN_06ecc1f0: the base initialization path is distinct from batcher startup.
    m_Outer = inOuter;
    IProfileParser* parser = nullptr;
    const Genresult result = DACOM_Acquire()->QueryInterface(
        Iids::g_ProfileParser, (void**)&parser);
    if (result < 0)
    {
        if (parser != nullptr)
            parser->Release();
        return (Genresult)-1;
    }
    ParseMaterialMap();
    if (parser != nullptr)
        parser->Release();
    return GR_OK;
}

CMaterialLibrary::CMaterialLibrary()
    : m_RefCount(1), m_Outer(nullptr), m_OwnerBatcher(nullptr), m_NextGroupID(1), m_Controller(this), m_ControllingUnknown(&m_Controller)
{
    m_Aggregate.m_Owner = this;
    m_RemapScratch[0] = '\0';
}

Genresult CMaterialLibrary::ClearRuntime()
{
    // 06ecc270: clear map rules and group payloads; retain the master map.
    m_MapRules.clear();
    m_Groups.clear();
    return (Genresult)-1;
}

CMaterialLibrary::~CMaterialLibrary()
{
    // 06ecbe70: container cleanup only; material payloads have no Release here.
    m_MapRules.clear();
    m_Groups.clear();
    m_CRCMap.clear();
}

static_assert(offsetof(CMaterialLibrary, m_Aggregate) == 0x04, "IAggregateComponent at library+4");

Genresult DACOM_API CMaterialLibrary::QueryInterface(const char* iid, void** out)
{
    // m_ControllingUnknown (+0x44) is the own controller, or the batcher when embedded in one.
    return m_ControllingUnknown->QueryInterface(iid, out);
}

unsigned long DACOM_API CMaterialLibrary::AddRef()
{
    return m_ControllingUnknown->AddRef();
}

unsigned long DACOM_API CMaterialLibrary::Release()
{
    return m_ControllingUnknown->Release();
}

Genresult DACOM_API CMaterialLibrary::AddMapRule(int key, const char* pattern, const char* typeName)
{
    // LAB_06ecd1d0 and LAB_06ecd3e0: 0 is a name rule; 1 is a type rule.
    char message[0x2000];
    _snprintf(message, sizeof(message), "Adding material map: %s:%s:%s",
              key == MAP_RULE_TYPE ? "Type" : "Name", pattern, typeName);
    g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s",
          "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Shading\\Materials\\MaterialLibrary.cpp",
          0x362, message);
    MaterialMapRule rule;
    char typeCopy[64];
    std::strncpy(typeCopy, typeName, sizeof(typeCopy));
    typeCopy[sizeof(typeCopy) - 1] = '\0';
    rule.key = key;
    rule.namePattern = (key == MAP_RULE_NAME);
    rule.expression = MaterialRegex::Compile(pattern);
    rule.pattern.assign(pattern);
    rule.type.assign(typeCopy);
    m_MapRules.insert(m_MapRules.begin(), std::move(rule));
    return GR_OK;
}

Genresult DACOM_API CMaterialLibrary::FindMapRule(int key, const char* pattern, void* /*Unused*/,
                                                  char* outType)
{
    for (size_t index = 0; index < m_MapRules.size(); ++index)
    {
        const MaterialMapRule& rule = m_MapRules[index];
        if (rule.key == key && std::strcmp(rule.pattern.c_str(), pattern) == 0)
        {
            std::strcpy(outType, rule.type.c_str());
            return GR_OK;
        }
    }
    return GR_GENERIC;
}

Genresult DACOM_API CMaterialLibrary::RemapType(const char* name, const char* type,
                                                void* /*Unused*/, char* outType)
{
    for (size_t index = 0; index < m_MapRules.size(); ++index)
    {
        const MaterialMapRule& rule = m_MapRules[index];
        if (rule.key != MAP_RULE_NAME && rule.key != MAP_RULE_TYPE)
            continue;
        const char* candidate = rule.namePattern ? name : type;
        if (!MaterialRegex::Search(rule.expression.get(), candidate))
            continue;
        std::strcpy(outType, rule.type.c_str());
        return GR_OK;
    }
    return (Genresult)-1;
}

Genresult DACOM_API CMaterialLibrary::RemoveMapRule(int key, const char* pattern)
{
    for (size_t index = 0; index < m_MapRules.size(); ++index)
    {
        const MaterialMapRule& rule = m_MapRules[index];
        if (rule.key != key || std::strcmp(rule.pattern.c_str(), pattern) != 0)
            continue;
        m_MapRules.erase(m_MapRules.begin() + (long)index);
        return GR_OK;
    }
    return GR_GENERIC;
}

Genresult DACOM_API CMaterialLibrary::AllocateGroup(unsigned long* outID)
{
    MaterialGroup& group = m_Groups[m_NextGroupID];
    group.id = m_NextGroupID;
    group.name.clear();
    group.hasName = false;
    group.members.clear();
    *outID = m_NextGroupID;
    ++m_NextGroupID;
    return GR_OK;
}

Genresult DACOM_API CMaterialLibrary::LoadFromFileSystem(IFileSystem* fileSystem, void* extra)
{
    unsigned long* outGroupID = (unsigned long*)extra;
    IFileSystem* files = fileSystem;
    const char* sourceFile = "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Shading\\Materials\\MaterialLibrary.cpp";
    if (fileSystem == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", sourceFile, 0x195,
              "IFileSystem argument is NULL in MaterialLibrary::load_library");
        return (Genresult)-1;
    }
    if (FileSystemOpenNode(files, "Material library") == 0)
    {
        if (outGroupID != nullptr)
            *outGroupID = (unsigned long)-1;
        return (Genresult)-1;
    }

    FileSystemDesc desc = {};
    desc.m_Size = offsetof(FileSystemDesc, m_MemBuffer);
    desc.m_ComponentName = "FileSystem";
    desc.m_Path = "Material count";
    desc.m_Access = GENERIC_READ;
    desc.m_ShareMode = FILE_SHARE_READ;
    desc.m_Creation = OPEN_EXISTING;
    desc.m_Flags = FILE_FLAG_SEQUENTIAL_SCAN | FILE_ATTRIBUTE_NORMAL;
    desc.m_FindHandle = 0xFFFFFFFF;
    const int countHandle = FileSystemOpenByDesc(files, &desc);
    if (countHandle != -1)
    {
        unsigned long materialCount;
        unsigned long bytesRead;
        FileSystemRead(files, (unsigned long)countHandle,
                       &materialCount, 4, &bytesRead);
        FileSystemClose(files, (unsigned long)countHandle);
    }

    std::vector<unsigned long> loadedMembers;
    WIN32_FIND_DATAA findData;
    const int findHandle = FileSystemFindFirst(files, "*.*", &findData);
    if (findHandle != -1)
    {
        do
        {
            const char* childName = findData.cFileName;
            if (childName[0] == '.' ||
                (findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
                continue;
            const unsigned long crc = DACOM_CRC::GetCRC32(childName);
            MaterialLibraryRecord* slot = FindByCRC(crc);
            if (slot != nullptr)
            {
                if (outGroupID != nullptr)
                {
                    ++slot->refCount;
                    slot->material->AddRef();
                    loadedMembers.push_back(crc);
                }
                continue;
            }
            if (FileSystemOpenNode(files, childName) == 0)
                continue;

            desc.m_Path = "Type";
            const int typeHandle = FileSystemOpenByDesc(files, &desc);
            char type[0x104];
            bool typeRead = false;
            if (typeHandle != -1)
            {
                unsigned long size = FileSystemGetSize(files,
                    (unsigned long)typeHandle);
                if (size >= 0x103)
                    size = 0x103;
                unsigned long bytesRead;
                const int readResult = FileSystemRead(files,
                    (unsigned long)typeHandle, type, size, &bytesRead);
                if (readResult != 0 && bytesRead == size)
                {
                    type[bytesRead] = '\0';
                    typeRead = true;
                }
                FileSystemClose(files, (unsigned long)typeHandle);
            }
            if (typeRead)
            {
                slot = CreateAfterMap(childName, type, 1, nullptr);
                if (slot != nullptr)
                {
                    if (slot->material->LoadFromFileSystem(fileSystem) >= 0)
                    {
                        slot->material->SetName(childName);
                        if (outGroupID != nullptr)
                        {
                            ++slot->refCount;
                            slot->material->AddRef();
                            loadedMembers.push_back(crc);
                        }
                    }
                    else
                    {
                        char message[0x2000];
                        std::snprintf(message, sizeof(message),
                            "Unable to load material '%s' as type '%s'\n", childName, type);
                        g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s",
                              sourceFile, 0x1C1, message);
                        unsigned long record[2] = {
                            (unsigned long)childName, crc};
                        RemoveMaterial(0, record);
                    }
                }
            }
            FileSystemOpenNode(files, "..");
        }
        while (FileSystemFindNext(files, findHandle, &findData) != 0);
        FileSystemFindClose(files, findHandle);
    }
    FileSystemOpenNode(files, "..");
    if (outGroupID == nullptr)
        return GR_OK;

    MaterialGroup* group = &m_Groups[m_NextGroupID];
    group->id = m_NextGroupID;
    group->name.clear();
    group->hasName = false;
    group->members = loadedMembers;
    *outGroupID = m_NextGroupID;
    ++m_NextGroupID;
    return GR_OK;
}

Genresult DACOM_API CMaterialLibrary::UnsupportedOperation(void* /*Arg1*/, void* /*Arg2*/)
{
    return (Genresult)0xFFFFFFF9;
}

Genresult DACOM_API CMaterialLibrary::DeleteGroup(int groupID)
{
    if (groupID == -1)
        return (Genresult)-1;
    if (groupID == 0)
    {
        std::map<unsigned long, CRCSlot>::iterator it = m_CRCMap.begin();
        while (it != m_CRCMap.end())
        {
            CRCSlot& slot = it->second;
            if ((int)slot.refCount <= 1)
            {
                --slot.refCount;
                slot.material->Release();
                slot.material = nullptr;
                it = m_CRCMap.erase(it);
            }
            else
            {
                ++it;
            }
        }
        return GR_OK;
    }
    MaterialGroup* group = FindGroup((unsigned long)groupID);
    if (group == nullptr)
        return (Genresult)-1;
    for (size_t index = 0; index < group->members.size(); ++index)
    {
        CRCSlot* slot = FindByCRC(group->members[index]);
        if (slot == nullptr)
            continue;
        if ((int)slot->refCount > 1)
        {
            --slot->refCount;
            slot->material->Release();
        }
        if ((int)slot->refCount > 1)
            continue;

        --slot->refCount;
        slot->material->Release();
        slot->material = nullptr;
        m_CRCMap.erase(group->members[index]);
    }
    m_Groups.erase((unsigned long)groupID);
    return GR_OK;
}

Genresult DACOM_API CMaterialLibrary::ApplyVerifyGroup(int groupID, void* context, void* extra)
{
    if (groupID == -1)
        return (Genresult)-1;
    if (groupID != 0)
    {
        MaterialGroup* group = FindGroup((unsigned long)groupID);
        if (group == nullptr)
            return GR_OK;
        for (size_t index = 0; index < group->members.size(); ++index)
        {
            CRCSlot* slot = FindByCRC(group->members[index]);
            if (slot != nullptr)
                slot->material->ApplyVerify(context, extra);
        }
        return GR_OK;
    }
    for (std::map<unsigned long, CRCSlot>::iterator it = m_CRCMap.begin();
         it != m_CRCMap.end(); ++it)
    {
        it->second.material->ApplyVerify(context, extra);
    }
    return GR_OK;
}

Genresult DACOM_API CMaterialLibrary::ResolveTexturesGroup(int groupID, float delta)
{
    if (groupID == -1)
        return (Genresult)-1;
    if (groupID != 0)
    {
        MaterialGroup* group = FindGroup((unsigned long)groupID);
        if (group == nullptr)
            return GR_OK;
        for (size_t index = 0; index < group->members.size(); ++index)
        {
            CRCSlot* slot = FindByCRC(group->members[index]);
            if (slot != nullptr)
                slot->material->ResolveTextures(delta);
        }
        return GR_OK;
    }
    for (std::map<unsigned long, CRCSlot>::iterator it = m_CRCMap.begin();
         it != m_CRCMap.end(); ++it)
    {
        it->second.material->ResolveTextures(delta);
    }
    return GR_OK;
}

Genresult DACOM_API CMaterialLibrary::SetGroupName(int groupID, const char* name)
{
    if (groupID == -1 || groupID == 0)
        return (Genresult)-1;
    MaterialGroup* group = FindGroup((unsigned long)groupID);
    if (group == nullptr)
        return (Genresult)-1;
    group->name.clear();
    group->hasName = false;
    if (name != nullptr)
    {
        group->name = name;
        group->hasName = true;
    }
    return GR_OK;
}

Genresult DACOM_API CMaterialLibrary::GetGroupName(int groupID, char* buffer, unsigned long size)
{
    if (groupID == -1 || groupID == 0)
        return (Genresult)-1;
    MaterialGroup* group = FindGroup((unsigned long)groupID);
    if (group == nullptr)
        return (Genresult)-1;
    if (group->hasName)
    {
        std::strncpy(buffer, group->name.c_str(), size);
        buffer[size - 1] = '\0';
    }
    else
    {
        buffer[0] = '\0';
    }
    return GR_OK;
}

CRCSlot* CMaterialLibrary::FindByCRC(unsigned long crc)
{
    const std::map<unsigned long, CRCSlot>::iterator found = m_CRCMap.find(crc);
    return found == m_CRCMap.end() ? nullptr : &found->second;
}

void CMaterialLibrary::StoreCRC(unsigned long crc, IMaterial* material)
{
    CRCSlot& slot = m_CRCMap[crc];
    slot.crc = crc;
    slot.material = material;
    if (material != nullptr)
        material->AddRef();
    slot.refCount = 1;
}

MaterialGroup* CMaterialLibrary::FindGroup(unsigned long id)
{
    const std::map<unsigned long, MaterialGroup>::iterator it = m_Groups.find(id);
    return it == m_Groups.end() ? nullptr : &it->second;
}

Genresult DACOM_API CMaterialLibrary::FindOrCreate(const char* name, const char* type,
                                                  IDAComponent* aggregateOuter, IMaterial** out)
{
    const unsigned long crc = DACOM_CRC::GetCRC32(name);
    MaterialLibraryRecord* record = FindByCRC(crc);
    if (record == nullptr)
    {
        record = CreateAfterMap(name, type, 1, aggregateOuter);
        if (record == nullptr)
            return (Genresult)-1;
    }
    *out = record->material;
    if (record->material != nullptr)
        record->material->AddRef();
    return GR_OK;
}

Genresult DACOM_API CMaterialLibrary::FindMaterialByCRC(void* query, IMaterial** out)
{
    // LAB_06ecd5c0: a miss leaves the caller's output untouched.
    const unsigned long crc = ((unsigned long*)query)[1];
    CRCSlot* slot = FindByCRC(crc);
    if (slot == nullptr)
        return (Genresult)-1;
    *out = slot->material;
    slot->material->AddRef();
    return GR_OK;
}

Genresult DACOM_API CMaterialLibrary::AddMaterial(int groupID, void* record, IMaterial* material)
{
    const unsigned long crc = ((unsigned long*)record)[1];
    MaterialGroup* group = nullptr;
    if (groupID != 0)
    {
        group = FindGroup((unsigned long)groupID);
        if (group == nullptr)
            return (Genresult)-1;
        // The retail group append precedes the master lookup and its error path.
        group->members.push_back(crc);
    }
    CRCSlot* slot = FindByCRC(crc);
    if (slot != nullptr)
    {
        if (group == nullptr)
            return (Genresult)-1;
        ++slot->refCount;
        slot->material->AddRef();
        return GR_OK;
    }
    StoreCRC(crc, material);
    if (group != nullptr)
    {
        slot = FindByCRC(crc);
        slot->refCount = 2;
        slot->material->AddRef();
    }
    return GR_OK;
}

Genresult DACOM_API CMaterialLibrary::RemoveMaterial(unsigned long groupID, void* record)
{
    const unsigned long crc = ((unsigned long*)record)[1];
    CRCSlot* slot = FindByCRC(crc);
    Genresult result = GR_OK;
    if (groupID != 0)
    {
        MaterialGroup* group = FindGroup(groupID);
        if (group == nullptr)
        {
            result = (Genresult)-1;
        }
        else
        {
            for (size_t index = 0; index < group->members.size(); ++index)
            {
                if (group->members[index] != crc)
                    continue;
                group->members.erase(group->members.begin() + index);
                if (slot == nullptr)
                    break;

                if ((int)slot->refCount <= 1)
                {
                    m_CRCMap.erase(crc);
                    return result;
                }
                --slot->refCount;
                slot->material->Release();
                break;
            }
        }
    }
    else if (slot != nullptr)
    {
        --slot->refCount;
        slot->material->Release();
        slot->material = nullptr;
    }
    // Retail (06ecd7c7) reads the slot's count also when the CRC is not registered; the port
    // tests the slot first (erasing an absent key would change nothing).
    if (slot != nullptr && (int)slot->refCount <= 1)
        m_CRCMap.erase(crc);
    return result;
}

Genresult DACOM_API CMaterialLibrary::GetGroupCount(unsigned long* outCount)
{
    // LAB_06ecd830 reads the RB-tree node count at this+0x38 and includes the
    // reserved all-materials group at ordinal zero.
    *outCount = (unsigned long)m_Groups.size() + 1;
    return GR_OK;
}

Genresult DACOM_API CMaterialLibrary::EnumGroup(unsigned long index, unsigned long* outID)
{
    const unsigned long count = (unsigned long)m_Groups.size() + 1;
    if (index >= count)
        return (Genresult)-1;
    if (index == 0)
    {
        *outID = 0;
        return GR_OK;
    }
    std::map<unsigned long, MaterialGroup>::iterator it = m_Groups.begin();
    for (unsigned long ordinal = 1; ordinal < index; ++ordinal)
        ++it;
    *outID = it->second.id;
    return GR_OK;
}

Genresult DACOM_API CMaterialLibrary::GetGroupMaterialCount(unsigned long groupID, int* outCount)
{
    if (groupID == (unsigned long)-1)
        return (Genresult)-1;
    if (groupID == 0)
    {
        *outCount = (int)m_CRCMap.size();
        return GR_OK;
    }
    MaterialGroup* group = FindGroup(groupID);
    if (group == nullptr)
        return (Genresult)-1;
    *outCount = (int)group->members.size();
    return GR_OK;
}

Genresult DACOM_API CMaterialLibrary::EnumGroupMaterial(unsigned long groupID, unsigned long index,
                                                         IMaterial** out)
{
    if (groupID == (unsigned long)-1)
        return (Genresult)-1;
    if (groupID == 0)
    {
        if (index >= m_CRCMap.size())
            return (Genresult)-1;
        std::map<unsigned long, CRCSlot>::iterator it = m_CRCMap.begin();
        for (unsigned long ordinal = 0; ordinal < index; ++ordinal)
            ++it;
        *out = it->second.material;
        it->second.material->AddRef();
        return GR_OK;
    }
    MaterialGroup* group = FindGroup(groupID);
    if (group == nullptr || index >= group->members.size())
        return (Genresult)-1;
    CRCSlot* slot = FindByCRC(group->members[index]);
    if (slot == nullptr)
        return (Genresult)-1;
    *out = slot->material;
    if (slot->material != nullptr)
        slot->material->AddRef();
    return GR_OK;
}

struct GlobalMaterialRecord
{
    unsigned char active;
    unsigned char padding[3];
    unsigned long value;
};

static_assert(sizeof(GlobalMaterialRecord) == 8, "global material record stride");

// Private game record storage, independent of the compiler's vector layout.
// Byte counts preserve 32-bit shifts/wrap; each record includes uninitialized padding.
struct GlobalMaterialRecordBuffer
{
    unsigned char* m_Data;
    unsigned long m_SizeBytes;
    unsigned long m_CapacityBytes;

    unsigned long Size() const
    {
        return m_Data != nullptr ? (unsigned long)((long)m_SizeBytes >> 3) : 0;
    }

    unsigned long Capacity() const
    {
        return m_Data != nullptr ? (unsigned long)((long)m_CapacityBytes >> 3) : 0;
    }

    GlobalMaterialRecord* Record(unsigned long index) const
    {
        return reinterpret_cast<GlobalMaterialRecord*>(((uintptr_t)m_Data + index * 8UL));
    }
};

static GlobalMaterialRecordBuffer g_GlobalMaterialRecords = {};
static unsigned char g_GlobalMaterialRecordsInitialized = 0;

static void DestroyGlobalMaterialRecords()
{
    // FUN_06ecf780: release storage and clear it; the lazy guard stays set.
    delete[] g_GlobalMaterialRecords.m_Data;
    g_GlobalMaterialRecords.m_Data = nullptr;
    g_GlobalMaterialRecords.m_SizeBytes = 0;
    g_GlobalMaterialRecords.m_CapacityBytes = 0;
}

static GlobalMaterialRecordBuffer& GlobalMaterialRecords()
{
    // FUN_06ecf670: set the guard BEFORE allocation, also on failure/reentry.
    // Register teardown only after the five records have been published.
    if ((g_GlobalMaterialRecordsInitialized & 1) == 0)
    {
        g_GlobalMaterialRecordsInitialized |= 1;
        g_GlobalMaterialRecords.m_Data = nullptr;
        g_GlobalMaterialRecords.m_SizeBytes = 0;
        g_GlobalMaterialRecords.m_CapacityBytes = 0;
        GlobalMaterialRecord empty;
        empty.active = 0;
        empty.value = (unsigned long)-1;
        unsigned char* data = new unsigned char[5 * sizeof(GlobalMaterialRecord)];
        for (unsigned long index = 0; index < 5; ++index)
        {
            unsigned char* destination = (unsigned char*)((uintptr_t)data + index * 8UL);
            if (destination != nullptr)
                std::memcpy(destination, &empty, sizeof(empty));
        }
        delete[] g_GlobalMaterialRecords.m_Data;
        g_GlobalMaterialRecords.m_CapacityBytes = 5 * 8;
        g_GlobalMaterialRecords.m_SizeBytes = 5 * 8;
        g_GlobalMaterialRecords.m_Data = data;
        std::atexit(DestroyGlobalMaterialRecords);
    }
    return g_GlobalMaterialRecords;
}

static unsigned char* GlobalRecordAddress(unsigned char* data, unsigned long offset)
{
    return (unsigned char*)((uintptr_t)data + offset);
}

static void CopyGlobalRecordBytes(unsigned char* destination, const unsigned char* source,
                                 unsigned long sizeBytes)
{
    // Whole 8-byte records, padding included.
    for (unsigned long offset = 0; offset != sizeBytes; offset += 8)
    {
        unsigned char* target = GlobalRecordAddress(destination, offset);
        if (target != nullptr)
            std::memcpy(target, (const unsigned char*)((uintptr_t)source + offset), sizeof(GlobalMaterialRecord));
    }
}

static void FillGlobalRecords(unsigned char* destination, unsigned long count,
                              const GlobalMaterialRecord& value)
{
    for (unsigned long index = 0; index < count; ++index)
    {
        unsigned char* target = GlobalRecordAddress(destination, index * 8UL);
        if (target != nullptr)
            std::memcpy(target, &value, sizeof(value));
    }
}

static void ReserveGlobalRecords(GlobalMaterialRecordBuffer& records, unsigned long capacity)
{
    // Signed allocation count, wrapping 32-bit byte size.
    const unsigned long allocationCount = (long)capacity < 0 ? 0 : capacity;
    unsigned char* data = new unsigned char[allocationCount * 8UL];
    CopyGlobalRecordBytes(data, records.m_Data, records.m_SizeBytes);
    delete[] records.m_Data;
    records.m_CapacityBytes = capacity * 8UL;
    records.m_SizeBytes = records.Size() * 8UL;
    records.m_Data = data;
}

static void AppendGlobalRecords(GlobalMaterialRecordBuffer& records, unsigned long count,
                                const GlobalMaterialRecord& value)
{
    // Retail's insert (06ecdf00) is only ever called at the end.
    const unsigned long available = (unsigned long)((long)(records.m_CapacityBytes - records.m_SizeBytes) >> 3);
    if (available >= count)
    {
        FillGlobalRecords(GlobalRecordAddress(records.m_Data, records.m_SizeBytes), count, value);
        records.m_SizeBytes += count * 8UL;
        return;
    }
    const unsigned long size = records.Size();
    const unsigned long growth = size > count ? size : count;
    const unsigned long capacity = size + growth;
    const unsigned long allocationCount = (long)capacity < 0 ? 0 : capacity;
    unsigned char* data = new unsigned char[allocationCount * 8UL];
    CopyGlobalRecordBytes(data, records.m_Data, records.m_SizeBytes);
    FillGlobalRecords(GlobalRecordAddress(data, records.m_SizeBytes), count, value);
    delete[] records.m_Data;
    records.m_CapacityBytes = capacity * 8UL;
    records.m_SizeBytes = (size + count) * 8UL;
    records.m_Data = data;
}

static void ResizeGlobalRecords(GlobalMaterialRecordBuffer& records, unsigned long size)
{
    const unsigned long oldSize = records.Size();
    if (oldSize < size)
    {
        GlobalMaterialRecord empty;
        empty.active = 0;
        empty.value = (unsigned long)-1;
        AppendGlobalRecords(records, size - oldSize, empty);
    }
    else if (records.m_Data != nullptr && size < oldSize)
    {
        // Retail's erase (06ece150) always runs to the end, so only the size changes.
        records.m_SizeBytes = size * 8UL;
    }
}

void ActivateMaterialGlobalRecord(unsigned long index)
{
    // FUN_06ecf440; the buffer is reacquired on every call.
    GlobalMaterialRecordBuffer& records = GlobalMaterialRecords();
    if (records.Size() <= index)
    {
        if (records.Capacity() <= index && records.Capacity() < index + 6)
            ReserveGlobalRecords(records, index + 6);
        ResizeGlobalRecords(records, index + 1);
    }
    GlobalMaterialRecord* record = records.Record(index);
    record->value = 1;
    record->active = 1;
}

unsigned long GetMaterialGlobalRecordValue(unsigned long index)
{
    return GlobalMaterialRecords().Record(index)->value;
}

Genresult DACOM_API CMaterialLibrary::SetGlobalRecord(unsigned long index,
                                                       const unsigned long* value)
{
    // No range or input check.
    GlobalMaterialRecordBuffer& records = GlobalMaterialRecords();
    if (records.Size() <= index)
    {
        if (records.Capacity() <= index && records.Capacity() < index + 6)
            ReserveGlobalRecords(records, index + 6);
        ResizeGlobalRecords(records, index + 1);
    }
    GlobalMaterialRecord* record = records.Record(index);
    record->value = *value;
    record->active = 1;
    return GR_OK;
}

Genresult DACOM_API CMaterialLibrary::SetGlobalRecordValue(unsigned long index,
                                                            const unsigned long* value)
{
    GlobalMaterialRecordBuffer& records = GlobalMaterialRecords();
    unsigned long* recordValue = (unsigned long*)((uintptr_t)records.m_Data +
        index * sizeof(GlobalMaterialRecord) + offsetof(GlobalMaterialRecord, value));
    // Retail tests only the computed address; Index is not range-checked.
    if (recordValue == nullptr)
        return (Genresult)-1;
    *recordValue = *value;
    return GR_OK;
}

Genresult DACOM_API CMaterialLibrary::GetGlobalRecordValue(unsigned long index,
                                                            unsigned long* outValue)
{
    GlobalMaterialRecordBuffer& records = GlobalMaterialRecords();
    const unsigned long* recordValue = (const unsigned long*)((uintptr_t)records.m_Data +
        index * sizeof(GlobalMaterialRecord) + offsetof(GlobalMaterialRecord, value));
    // As above; OutValue is not null-checked.
    if (recordValue == nullptr)
        return (Genresult)-1;
    *outValue = *recordValue;
    return GR_OK;
}

MaterialLibraryRecord* CMaterialLibrary::CreateGenericRecord(const char* name, const char* type,
                                                               unsigned char remap,
                                                               IDAComponent* aggregateOuter)
{
    // 06ecc2d0: CRC is computed before truncating/lowercasing the name.
    const unsigned long crc = DACOM_CRC::GetCRC32(name);
    char nameCopy[0x40];
    std::strncpy(nameCopy, name, sizeof(nameCopy));
    nameCopy[sizeof(nameCopy) - 1] = '\0';
    _strlwr(nameCopy);
    char typeCopy[0x40];
    std::strncpy(typeCopy, type, sizeof(typeCopy));
    typeCopy[sizeof(typeCopy) - 1] = '\0';
    char selectedType[0x104];
    if (remap == 0 ||
        RemapType(nameCopy, typeCopy, (void*)0x104, selectedType) < 0)
        std::strcpy(selectedType, typeCopy);

    MaterialAggregateDesc desc = {};
    IDAComponent* inner;
    desc.size = sizeof(desc);
    desc.nameAt4 = selectedType;
    desc.outerAt8 = aggregateOuter;
    desc.innerOutAtC = (void**)&inner;
    IDAComponent* created = nullptr;
    IMaterial* material = nullptr;
    MaterialLibraryRecord* record = nullptr;
    const Genresult result = DACOM_Acquire()->CreateInstance(
        reinterpret_cast<Aggdesc*>(&desc), (void**)&created);
    if (result < 0)
    {
        char message[0x2000];
        std::snprintf(message, sizeof(message),
            "Unable to create material '%s' ('%s', '%s')\n", nameCopy, typeCopy, selectedType);
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
            "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Shading\\Materials\\MaterialLibrary.cpp",
            0x14F, message);
        return nullptr;
    }
    if (created->QueryInterface(Iids::g_Material, (void**)&material) >= 0)
    {
        if (material->Initialize(m_Outer) >= 0)
        {
            material->SetName(nameCopy);
            StoreCRC(crc, material);
            record = FindByCRC(crc);
        }
        if (material != nullptr)
            material->Release();
    }
    if (created != nullptr)
        created->Release();
    return record;
}

MaterialLibraryRecord* DACOM_API CMaterialLibrary::CreateAfterMap(const char* name, const char* type,
                                                                unsigned char remap,
                                                                IDAComponent* aggregateOuter)
{
    if (m_OwnerBatcher == nullptr)
        return CreateGenericRecord(name, type, remap, aggregateOuter);

    // 06ec9aa0: override selects a wrapper after ordinary material remapping.
    const unsigned long crc = DACOM_CRC::GetCRC32(name);
    char nameCopy[0x40];
    std::strncpy(nameCopy, name, sizeof(nameCopy));
    nameCopy[sizeof(nameCopy) - 1] = '\0';
    _strlwr(nameCopy);
    char typeCopy[0x40];
    std::strncpy(typeCopy, type, sizeof(typeCopy));
    typeCopy[sizeof(typeCopy) - 1] = '\0';
    char selectedType[0x104];
    if (remap == 0 ||
        RemapType(nameCopy, typeCopy, (void*)0x104, selectedType) < 0)
        std::strcpy(selectedType, typeCopy);

    bool wrap = false;
    for (size_t index = 0; index < m_OwnerBatcher->m_RuleList.size(); ++index)
    {
        const BatchRule& rule = m_OwnerBatcher->m_RuleList[index];
        const char* candidate = nullptr;
        if (rule.kind == BATCH_RULE_TYPE)
            candidate = selectedType;
        else if (rule.kind == BATCH_RULE_NAME)
            candidate = nameCopy;
        if (MaterialRegex::Search(rule.expression.get(), candidate))
        {
            wrap = true;
            break;
        }
    }
    if (!wrap)
        return CreateGenericRecord(nameCopy, selectedType, 0, aggregateOuter);

    MaterialAggregateDesc desc = {};
    IDAComponent* inner;
    desc.size = sizeof(desc);
    desc.nameAt4 = "BatchedMaterial";
    desc.outerAt8 = aggregateOuter;
    desc.innerOutAtC = (void**)&inner;
    IDAComponent* created = nullptr;
    IMaterial* material = nullptr;
    IBatchedMaterial* batched = nullptr;
    MaterialLibraryRecord* record = nullptr;
    if (DACOM_Acquire()->CreateInstance(reinterpret_cast<Aggdesc*>(&desc),
                                      (void**)&created) < 0)
        return record;

    if (created->QueryInterface(Iids::g_Material, (void**)&material) >= 0)
    {
        if (created->QueryInterface(Iids::g_BatchedMaterial,
                                    (void**)&batched) >= 0)
        {
            if (batched->CreateInnerMaterial(selectedType) >= 0)
            {
                if (material->Initialize(m_Outer) >= 0)
                {
                    material->SetName(nameCopy);
                    StoreCRC(crc, material);
                    record = FindByCRC(crc);
                }
            }
            else
            {
                char message[0x2000];
                std::snprintf(message, sizeof(message),
                    "Unable to set super type for '%s' (%s) [%s]\n",
                    nameCopy, typeCopy, selectedType);
                g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s",
                    "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Shading\\Materials\\MaterialBatcher.cpp",
                    0x441, message);
            }
            if (batched != nullptr)
                batched->Release();
        }
        if (material != nullptr)
            material->Release();
    }
    if (created != nullptr)
        created->Release();
    return record;
}

Genresult CMaterialLibrary::ParseMaterialMap()
{
    // FUN_06ecbfe0: acquires its own ProfileParser.
    IProfileParser* parser = nullptr;
    const Genresult result = DACOM_Acquire()->QueryInterface(
        Iids::g_ProfileParser, (void**)&parser);
    if (result >= 0)
    {
        void* section = parser->OpenSection("MaterialMap", 3);
        if (section != nullptr)
        {
            char line[0x400];
            int lineIndex = 0;
            while (parser->ReadLine(section, lineIndex, line, sizeof(line)) != 0)
            {
                char* lastEq = std::strrchr(line, '=');
                if (lastEq != nullptr)
                {
                    char* firstEq = std::strchr(line, '=');
                    int mode = MAP_RULE_TYPE;
                    char* pattern = line;
                    if (firstEq != nullptr && firstEq != lastEq)
                    {
                        char* selector = line;
                        while (*selector == ' ' || *selector == '\t')
                            ++selector;
                        char* selectorEnd = firstEq;
                        while (*selectorEnd != '\0' &&
                               (*selectorEnd == '=' || *selectorEnd == ';' ||
                                *selectorEnd == ' ' || *selectorEnd == '\t'))
                            --selectorEnd;
                        selectorEnd[1] = '\0';
                        mode = _stricmp(selector, "name") != 0 ? MAP_RULE_TYPE : MAP_RULE_NAME;
                        pattern = firstEq + 1;
                    }
                    while (*pattern == ' ' || *pattern == '\t')
                        ++pattern;
                    char* patternEnd = lastEq;
                    while (*patternEnd != '\0' &&
                           (*patternEnd == '=' || *patternEnd == ';' ||
                            *patternEnd == ' ' || *patternEnd == '\t'))
                        --patternEnd;
                    patternEnd[1] = '\0';
                    char* type = lastEq + 1;
                    while (*type == ' ' || *type == '\t')
                        ++type;
                    char* typeEnd = type + std::strlen(type) - 1;
                    while (*typeEnd != '\0' &&
                           (*typeEnd == ';' || *typeEnd == ' ' || *typeEnd == '\t'))
                        --typeEnd;
                    typeEnd[1] = '\0';
                    AddMapRule(mode, pattern, type);
                }
                ++lineIndex;
            }
            parser->CloseSection(section);
        }
    }
    if (parser != nullptr)
        parser->Release();
    return GR_OK;
}
