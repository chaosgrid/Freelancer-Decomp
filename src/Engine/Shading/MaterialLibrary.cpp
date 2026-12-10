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

// Retail: 0x06ecf100
Genresult DACOM_API CMaterialLibraryController::QueryInterface(const char* iid, void** out)
{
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

// Retail: 0x06ecb930
unsigned long DACOM_API CMaterialLibraryController::AddRef()
{
    return ++m_Owner->m_RefCount;
}

// Retail: 0x06ecf1c0
unsigned long DACOM_API CMaterialLibraryController::Release()
{
    // The count saturates at 0; the destructor sees 1.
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

// Retail: 0x06ecbfb0
Genresult CMaterialLibrary::InitializeFromDescriptor(const AggregatedComponentDesc* desc)
{
    // desc is not tested for null; its Outer becomes m_Outer.
    m_Outer = desc->Outer;
    return GR_OK;
}

// Retail: 0x06ecc1f0
Genresult CMaterialLibrary::InitializeBase(IDAComponent* inOuter)
{
    // This path is separate from the batcher startup.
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

void CMaterialLibrary::AttachOuter(IDAComponent* outer, IDAComponent** innerOut)
{
    m_ControllingUnknown = outer != nullptr
        ? outer : static_cast<IDAComponent*>(&m_Controller);
    if (outer != nullptr)
        *innerOut = static_cast<IDAComponent*>(&m_Controller);
}

CMaterialLibrary::CMaterialLibrary()
    : m_RefCount(1), m_Outer(nullptr), m_OwnerBatcher(nullptr), m_NextGroupID(1), m_Controller(this), m_ControllingUnknown(&m_Controller)
{
    m_Aggregate.SetOwner(this);
    m_RemapScratch[0] = '\0';
}

// Retail: 0x06ecc270
Genresult CMaterialLibrary::ClearRuntime()
{
    // Clears the map rules and the groups; m_CRCMap stays.
    m_MapRules.clear();
    m_Groups.clear();
    return (Genresult)-1;
}

// Retail: 0x06ecbe70
CMaterialLibrary::~CMaterialLibrary()
{
    // Container cleanup only; the materials in m_CRCMap are not released here.
    m_MapRules.clear();
    m_Groups.clear();
    m_CRCMap.clear();
}

Genresult DACOM_API CMaterialLibrary::QueryInterface(const char* iid, void** out)
{
    // m_ControllingUnknown is m_Controller, or the batcher when the library is embedded in one.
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

// Retail: 0x06ecd1d0
Genresult DACOM_API CMaterialLibrary::AddMapRule(int key, const char* pattern, const char* typeName)
{
    // MAP_RULE_NAME matches the material name, MAP_RULE_TYPE the type name.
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
    rule.Key = key;
    rule.NamePattern = (key == MAP_RULE_NAME);
    rule.Expression = MaterialRegex::Compile(pattern);
    rule.Pattern.assign(pattern);
    rule.Type.assign(typeCopy);
    m_MapRules.insert(m_MapRules.begin(), std::move(rule));
    return GR_OK;
}

// Retail: 0x06ecd360
Genresult DACOM_API CMaterialLibrary::FindMapRule(int key, const char* pattern, void* /*unused*/,
                                                  char* outType)
{
    for (size_t index = 0; index < m_MapRules.size(); ++index)
    {
        const MaterialMapRule& rule = m_MapRules[index];
        if (rule.Key == key && std::strcmp(rule.Pattern.c_str(), pattern) == 0)
        {
            std::strcpy(outType, rule.Type.c_str());
            return GR_OK;
        }
    }
    return GR_GENERIC;
}

Genresult DACOM_API CMaterialLibrary::RemapType(const char* name, const char* type,
                                                void* /*unused*/, char* outType)
{
    for (size_t index = 0; index < m_MapRules.size(); ++index)
    {
        const MaterialMapRule& rule = m_MapRules[index];
        if (rule.Key != MAP_RULE_NAME && rule.Key != MAP_RULE_TYPE)
            continue;
        const char* candidate = rule.NamePattern ? name : type;
        if (!MaterialRegex::Search(rule.Expression.get(), candidate))
            continue;
        std::strcpy(outType, rule.Type.c_str());
        return GR_OK;
    }
    return (Genresult)-1;
}

// Retail: 0x06ecd480
Genresult DACOM_API CMaterialLibrary::RemoveMapRule(int key, const char* pattern)
{
    for (size_t index = 0; index < m_MapRules.size(); ++index)
    {
        const MaterialMapRule& rule = m_MapRules[index];
        if (rule.Key != key || std::strcmp(rule.Pattern.c_str(), pattern) != 0)
            continue;
        m_MapRules.erase(m_MapRules.begin() + (long)index);
        return GR_OK;
    }
    return GR_GENERIC;
}

Genresult DACOM_API CMaterialLibrary::AllocateGroup(unsigned long* outID)
{
    MaterialGroup& group = m_Groups[m_NextGroupID];
    group.ID = m_NextGroupID;
    group.Name.clear();
    group.HasName = false;
    group.Members.clear();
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
    if (files->OpenNode("Material library") == 0)
    {
        if (outGroupID != nullptr)
            *outGroupID = (unsigned long)-1;
        return (Genresult)-1;
    }

    FileSystemDesc desc;
    desc.Init("Material count", "FileSystem");
    const int countHandle = files->OpenByDesc(&desc);
    if (countHandle != -1)
    {
        unsigned long materialCount;
        unsigned long bytesRead;
        files->Read((unsigned long)countHandle, &materialCount, 4, &bytesRead, 0);
        files->CloseFile((unsigned long)countHandle);
    }

    std::vector<unsigned long> loadedMembers;
    WIN32_FIND_DATAA findData;
    const int findHandle = files->FindFirst("*.*", &findData);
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
                    ++slot->RefCount;
                    slot->Material->AddRef();
                    loadedMembers.push_back(crc);
                }
                continue;
            }
            if (files->OpenNode(childName) == 0)
                continue;

            desc.Path = "Type";
            const int typeHandle = files->OpenByDesc(&desc);
            char type[0x104];
            bool typeRead = false;
            if (typeHandle != -1)
            {
                unsigned long size = files->GetSize((unsigned long)typeHandle, 0);
                if (size >= 0x103)
                    size = 0x103;
                unsigned long bytesRead;
                const int readResult =
                    files->Read((unsigned long)typeHandle, type, size, &bytesRead, 0);
                if (readResult != 0 && bytesRead == size)
                {
                    type[bytesRead] = '\0';
                    typeRead = true;
                }
                files->CloseFile((unsigned long)typeHandle);
            }
            if (typeRead)
            {
                slot = CreateAfterMap(childName, type, 1, nullptr);
                if (slot != nullptr)
                {
                    if (slot->Material->LoadFromFileSystem(fileSystem) >= 0)
                    {
                        slot->Material->SetName(childName);
                        if (outGroupID != nullptr)
                        {
                            ++slot->RefCount;
                            slot->Material->AddRef();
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
                        NameKey record = {childName, crc};
                        RemoveMaterial(0, &record);
                    }
                }
            }
            files->OpenNode("..");
        }
        while (files->FindNext((unsigned long)findHandle, &findData) != 0);
        files->FindClose((unsigned long)findHandle);
    }
    files->OpenNode("..");
    if (outGroupID == nullptr)
        return GR_OK;

    MaterialGroup* group = &m_Groups[m_NextGroupID];
    group->ID = m_NextGroupID;
    group->Name.clear();
    group->HasName = false;
    group->Members = loadedMembers;
    *outGroupID = m_NextGroupID;
    ++m_NextGroupID;
    return GR_OK;
}

// Retail: 0x06eccce0
Genresult DACOM_API CMaterialLibrary::UnsupportedOperation(void* /*arg1*/, void* /*arg2*/)
{
    return (Genresult)0xFFFFFFF9;
}

// Retail: 0x06ecccf0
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
            if ((int)slot.RefCount <= 1)
            {
                --slot.RefCount;
                slot.Material->Release();
                slot.Material = nullptr;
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
    for (size_t index = 0; index < group->Members.size(); ++index)
    {
        CRCSlot* slot = FindByCRC(group->Members[index]);
        if (slot == nullptr)
            continue;
        if ((int)slot->RefCount > 1)
        {
            --slot->RefCount;
            slot->Material->Release();
        }
        if ((int)slot->RefCount > 1)
            continue;

        --slot->RefCount;
        slot->Material->Release();
        slot->Material = nullptr;
        m_CRCMap.erase(group->Members[index]);
    }
    m_Groups.erase((unsigned long)groupID);
    return GR_OK;
}

Genresult DACOM_API CMaterialLibrary::ApplyVerifyGroup(int groupID, void* context, float extra)
{
    if (groupID == -1)
        return (Genresult)-1;
    if (groupID != 0)
    {
        MaterialGroup* group = FindGroup((unsigned long)groupID);
        if (group == nullptr)
            return GR_OK;
        for (size_t index = 0; index < group->Members.size(); ++index)
        {
            CRCSlot* slot = FindByCRC(group->Members[index]);
            if (slot != nullptr)
                slot->Material->ApplyVerify(context, extra);
        }
        return GR_OK;
    }
    for (std::map<unsigned long, CRCSlot>::iterator it = m_CRCMap.begin();
         it != m_CRCMap.end(); ++it)
    {
        it->second.Material->ApplyVerify(context, extra);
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
        for (size_t index = 0; index < group->Members.size(); ++index)
        {
            CRCSlot* slot = FindByCRC(group->Members[index]);
            if (slot != nullptr)
                slot->Material->ResolveTextures(delta);
        }
        return GR_OK;
    }
    for (std::map<unsigned long, CRCSlot>::iterator it = m_CRCMap.begin();
         it != m_CRCMap.end(); ++it)
    {
        it->second.Material->ResolveTextures(delta);
    }
    return GR_OK;
}

// Retail: 0x06ecd080
Genresult DACOM_API CMaterialLibrary::SetGroupName(int groupID, const char* name)
{
    if (groupID == -1 || groupID == 0)
        return (Genresult)-1;
    MaterialGroup* group = FindGroup((unsigned long)groupID);
    if (group == nullptr)
        return (Genresult)-1;
    group->Name.clear();
    group->HasName = false;
    if (name != nullptr)
    {
        group->Name = name;
        group->HasName = true;
    }
    return GR_OK;
}

// Retail: 0x06ecd130
Genresult DACOM_API CMaterialLibrary::GetGroupName(int groupID, char* buffer, unsigned long size)
{
    if (groupID == -1 || groupID == 0)
        return (Genresult)-1;
    MaterialGroup* group = FindGroup((unsigned long)groupID);
    if (group == nullptr)
        return (Genresult)-1;
    if (group->HasName)
    {
        std::strncpy(buffer, group->Name.c_str(), size);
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
    slot.CRC = crc;
    slot.Material = material;
    if (material != nullptr)
        material->AddRef();
    slot.RefCount = 1;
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
    *out = record->Material;
    if (record->Material != nullptr)
        record->Material->AddRef();
    return GR_OK;
}

// Retail: 0x06ecd5c0
Genresult DACOM_API CMaterialLibrary::FindMaterialByCRC(const NameKey* query, IMaterial** out)
{
    // A miss leaves *out untouched.
    const unsigned long crc = query->CRC;
    CRCSlot* slot = FindByCRC(crc);
    if (slot == nullptr)
        return (Genresult)-1;
    *out = slot->Material;
    slot->Material->AddRef();
    return GR_OK;
}

Genresult DACOM_API CMaterialLibrary::AddMaterial(int groupID, const NameKey* record, IMaterial* material)
{
    const unsigned long crc = record->CRC;
    MaterialGroup* group = nullptr;
    if (groupID != 0)
    {
        group = FindGroup((unsigned long)groupID);
        if (group == nullptr)
            return (Genresult)-1;
        // The retail group append precedes the master lookup and its error path.
        group->Members.push_back(crc);
    }
    CRCSlot* slot = FindByCRC(crc);
    if (slot != nullptr)
    {
        if (group == nullptr)
            return (Genresult)-1;
        ++slot->RefCount;
        slot->Material->AddRef();
        return GR_OK;
    }
    StoreCRC(crc, material);
    if (group != nullptr)
    {
        slot = FindByCRC(crc);
        slot->RefCount = 2;
        slot->Material->AddRef();
    }
    return GR_OK;
}

Genresult DACOM_API CMaterialLibrary::RemoveMaterial(unsigned long groupID, const NameKey* record)
{
    const unsigned long crc = record->CRC;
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
            for (size_t index = 0; index < group->Members.size(); ++index)
            {
                if (group->Members[index] != crc)
                    continue;
                group->Members.erase(group->Members.begin() + index);
                if (slot == nullptr)
                    break;

                if ((int)slot->RefCount <= 1)
                {
                    m_CRCMap.erase(crc);
                    return result;
                }
                --slot->RefCount;
                slot->Material->Release();
                break;
            }
        }
    }
    else if (slot != nullptr)
    {
        --slot->RefCount;
        slot->Material->Release();
        slot->Material = nullptr;
    }
    // The original reads the slot's count also when the CRC is not registered; here the slot
    // is tested first (erasing an absent key would change nothing).
    if (slot != nullptr && (int)slot->RefCount <= 1)
        m_CRCMap.erase(crc);
    return result;
}

// Retail: 0x06ecd830
Genresult DACOM_API CMaterialLibrary::GetGroupCount(unsigned long* outCount)
{
    // Includes the reserved all-materials group at ordinal zero.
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
    *outID = it->second.ID;
    return GR_OK;
}

// Retail: 0x06ecd8f0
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
    *outCount = (int)group->Members.size();
    return GR_OK;
}

// Retail: 0x06ecd990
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
        *out = it->second.Material;
        it->second.Material->AddRef();
        return GR_OK;
    }
    MaterialGroup* group = FindGroup(groupID);
    if (group == nullptr || index >= group->Members.size())
        return (Genresult)-1;
    CRCSlot* slot = FindByCRC(group->Members[index]);
    if (slot == nullptr)
        return (Genresult)-1;
    *out = slot->Material;
    if (slot->Material != nullptr)
        slot->Material->AddRef();
    return GR_OK;
}

struct GlobalMaterialRecord
{
    unsigned char Active;
    unsigned long Value;
};

static_assert(sizeof(GlobalMaterialRecord) == 8, "global material record stride");

// Storage of the global material records, independent of the standard vector layout.
// Byte counts keep the 32-bit shifts and wrap; each record includes uninitialized padding.
struct GlobalMaterialRecordBuffer
{
private:
    unsigned char* m_Data;
    unsigned long m_SizeBytes;
    unsigned long m_CapacityBytes;

public:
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

    // The vector operations the original calls on the record buffer.
    void Reserve(unsigned long capacity);
    // The insert retail only calls at the end.
    void Append(unsigned long count, const GlobalMaterialRecord& value);
    void Resize(unsigned long size);

    unsigned char* GetData() const { return m_Data; }

    // Releases the storage and clears the buffer.
    void Free()
    {
        delete[] m_Data;
        m_Data = nullptr;
        m_SizeBytes = 0;
        m_CapacityBytes = 0;
    }

    void Clear()
    {
        m_Data = nullptr;
        m_SizeBytes = 0;
        m_CapacityBytes = 0;
    }

    // Releases the old storage and takes Data, full, with Bytes of capacity.
    void ReplaceStorage(unsigned char* data, unsigned long bytes)
    {
        delete[] m_Data;
        m_CapacityBytes = bytes;
        m_SizeBytes = bytes;
        m_Data = data;
    }
};

// Helpers local to this file.
namespace
{
    GlobalMaterialRecordBuffer g_GlobalMaterialRecords = {};
    unsigned char g_GlobalMaterialRecordsInitialized = 0;

    // Retail: 0x06ecf780
    void DestroyGlobalMaterialRecords()
    {
        // Release the storage and clear it; the lazy guard stays set.
        g_GlobalMaterialRecords.Free();
    }

    // Retail: 0x06ecf670
    GlobalMaterialRecordBuffer& GlobalMaterialRecords()
    {
        // The guard is set before the allocation, so it stays set on failure and reentry.
        // Register teardown only after the five records have been published.
        if ((g_GlobalMaterialRecordsInitialized & 1) == 0)
        {
            g_GlobalMaterialRecordsInitialized |= 1;
            g_GlobalMaterialRecords.Clear();
            GlobalMaterialRecord empty;
            empty.Active = 0;
            empty.Value = (unsigned long)-1;
            unsigned char* data = new unsigned char[5 * sizeof(GlobalMaterialRecord)];
            for (unsigned long index = 0; index < 5; ++index)
            {
                unsigned char* destination = (unsigned char*)((uintptr_t)data + index * 8UL);
                if (destination != nullptr)
                    std::memcpy(destination, &empty, sizeof(empty));
            }
            g_GlobalMaterialRecords.ReplaceStorage(data, 5 * 8);
            std::atexit(DestroyGlobalMaterialRecords);
        }
        return g_GlobalMaterialRecords;
    }

    unsigned char* GlobalRecordAddress(unsigned char* data, unsigned long offset)
    {
        return (unsigned char*)((uintptr_t)data + offset);
    }

    void CopyGlobalRecordBytes(unsigned char* destination, const unsigned char* source,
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

    void FillGlobalRecords(unsigned char* destination, unsigned long count,
                           const GlobalMaterialRecord& value)
    {
        for (unsigned long index = 0; index < count; ++index)
        {
            unsigned char* target = GlobalRecordAddress(destination, index * 8UL);
            if (target != nullptr)
                std::memcpy(target, &value, sizeof(value));
        }
    }
} // namespace

void GlobalMaterialRecordBuffer::Reserve(unsigned long capacity)
{
    // Signed allocation count, wrapping 32-bit byte size.
    const unsigned long allocationCount = (long)capacity < 0 ? 0 : capacity;
    unsigned char* data = new unsigned char[allocationCount * 8UL];
    CopyGlobalRecordBytes(data, m_Data, m_SizeBytes);
    delete[] m_Data;
    m_CapacityBytes = capacity * 8UL;
    m_SizeBytes = Size() * 8UL;
    m_Data = data;
}

// Retail: 0x06ecdf00
void GlobalMaterialRecordBuffer::Append(unsigned long count, const GlobalMaterialRecord& value)
{
    // The original insert is only ever called at the end.
    const unsigned long available = (unsigned long)((long)(m_CapacityBytes - m_SizeBytes) >> 3);
    if (available >= count)
    {
        FillGlobalRecords(GlobalRecordAddress(m_Data, m_SizeBytes), count, value);
        m_SizeBytes += count * 8UL;
        return;
    }
    const unsigned long size = Size();
    const unsigned long growth = size > count ? size : count;
    const unsigned long capacity = size + growth;
    const unsigned long allocationCount = (long)capacity < 0 ? 0 : capacity;
    unsigned char* data = new unsigned char[allocationCount * 8UL];
    CopyGlobalRecordBytes(data, m_Data, m_SizeBytes);
    FillGlobalRecords(GlobalRecordAddress(data, m_SizeBytes), count, value);
    delete[] m_Data;
    m_CapacityBytes = capacity * 8UL;
    m_SizeBytes = (size + count) * 8UL;
    m_Data = data;
}

void GlobalMaterialRecordBuffer::Resize(unsigned long size)
{
    const unsigned long oldSize = Size();
    if (oldSize < size)
    {
        GlobalMaterialRecord empty;
        empty.Active = 0;
        empty.Value = (unsigned long)-1;
        Append(size - oldSize, empty);
    }
    else if (m_Data != nullptr && size < oldSize)
    {
        // The original erase always runs to the end, so only the size changes.
        m_SizeBytes = size * 8UL;
    }
}

void ActivateMaterialGlobalRecord(unsigned long index)
{
    // Inline in RegisterMaterialComponents() in the original; the buffer is fetched again on
    // every call.
    GlobalMaterialRecordBuffer& records = GlobalMaterialRecords();
    if (records.Size() <= index)
    {
        if (records.Capacity() <= index && records.Capacity() < index + 6)
            records.Reserve(index + 6);
        records.Resize(index + 1);
    }
    GlobalMaterialRecord* record = records.Record(index);
    record->Value = 1;
    record->Active = 1;
}

unsigned long GetMaterialGlobalRecordValue(unsigned long index)
{
    return GlobalMaterialRecords().Record(index)->Value;
}

// Retail: 0x06ecdaa0
Genresult DACOM_API CMaterialLibrary::SetGlobalRecord(unsigned long index,
                                                       const unsigned long* value)
{
    // No range or input check.
    GlobalMaterialRecordBuffer& records = GlobalMaterialRecords();
    if (records.Size() <= index)
    {
        if (records.Capacity() <= index && records.Capacity() < index + 6)
            records.Reserve(index + 6);
        records.Resize(index + 1);
    }
    GlobalMaterialRecord* record = records.Record(index);
    record->Value = *value;
    record->Active = 1;
    return GR_OK;
}

// Retail: 0x06ecdc10
Genresult DACOM_API CMaterialLibrary::SetGlobalRecordValue(unsigned long index,
                                                            const unsigned long* value)
{
    GlobalMaterialRecordBuffer& records = GlobalMaterialRecords();
    unsigned long* recordValue = (unsigned long*)((uintptr_t)records.GetData() +
        index * sizeof(GlobalMaterialRecord) + offsetof(GlobalMaterialRecord, Value));
    // Only the computed address is tested; index is not range-checked.
    if (recordValue == nullptr)
        return (Genresult)-1;
    *recordValue = *value;
    return GR_OK;
}

// Retail: 0x06ecdc40
Genresult DACOM_API CMaterialLibrary::GetGlobalRecordValue(unsigned long index,
                                                            unsigned long* outValue)
{
    GlobalMaterialRecordBuffer& records = GlobalMaterialRecords();
    const unsigned long* recordValue = (const unsigned long*)((uintptr_t)records.GetData() +
        index * sizeof(GlobalMaterialRecord) + offsetof(GlobalMaterialRecord, Value));
    // As above; outValue is not null-checked.
    if (recordValue == nullptr)
        return (Genresult)-1;
    *outValue = *recordValue;
    return GR_OK;
}

// Retail: 0x06ecc2d0
MaterialLibraryRecord* CMaterialLibrary::CreateGenericRecord(const char* name, const char* type,
                                                               unsigned char remap,
                                                               IDAComponent* aggregateOuter)
{
    // The CRC is taken before the name is truncated and lowercased.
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

    AggregatedComponentDesc desc = {};
    IDAComponent* inner;
    desc.Size = sizeof(desc);
    desc.InterfaceName = selectedType;
    desc.Outer = aggregateOuter;
    desc.InnerOut = &inner;
    IDAComponent* created = nullptr;
    IMaterial* material = nullptr;
    MaterialLibraryRecord* record = nullptr;
    const Genresult result = DACOM_Acquire()->CreateInstance(
        &desc, (void**)&created);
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

// Retail: 0x06ec9aa0
MaterialLibraryRecord* DACOM_API CMaterialLibrary::CreateAfterMap(const char* name, const char* type,
                                                                unsigned char remap,
                                                                IDAComponent* aggregateOuter)
{
    if (m_OwnerBatcher == nullptr)
        return CreateGenericRecord(name, type, remap, aggregateOuter);

    // A batch rule selects the BatchedMaterial wrapper after the ordinary type remapping.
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
    for (size_t index = 0; index < m_OwnerBatcher->GetRuleList().size(); ++index)
    {
        const BatchRule& rule = m_OwnerBatcher->GetRuleList()[index];
        const char* candidate = nullptr;
        if (rule.Kind == BATCH_RULE_TYPE)
            candidate = selectedType;
        else if (rule.Kind == BATCH_RULE_NAME)
            candidate = nameCopy;
        if (MaterialRegex::Search(rule.Expression.get(), candidate))
        {
            wrap = true;
            break;
        }
    }
    if (!wrap)
        return CreateGenericRecord(nameCopy, selectedType, 0, aggregateOuter);

    AggregatedComponentDesc desc = {};
    IDAComponent* inner;
    desc.Size = sizeof(desc);
    desc.InterfaceName = "BatchedMaterial";
    desc.Outer = aggregateOuter;
    desc.InnerOut = &inner;
    IDAComponent* created = nullptr;
    IMaterial* material = nullptr;
    IBatchedMaterial* batched = nullptr;
    MaterialLibraryRecord* record = nullptr;
    if (DACOM_Acquire()->CreateInstance(&desc,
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

// Retail: 0x06ecbfe0
Genresult CMaterialLibrary::ParseMaterialMap()
{
    // Acquires its own profile parser.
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
