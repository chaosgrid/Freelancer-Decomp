// The Hardpoint component (CHardpointObject, IHardpoint and IEngineComponent): reads the
// hardpoints of an archetype and answers lookups by name CRC.
//
// Retail: EngBase.dll, Src\EngBase\Hardpoint\HardPoint.cpp.

#include "X86Math/X86Math.h"
#include "EngBaseInternal.h"
#include "HardpointObject.h"
#include "Port/BitCast.h"
#include "ReadFile/ReadFile.h"
#include "Port/TextOrEmpty.h"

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
    long ParseHardpointJointType(const char* name);
    Genresult ReadHardpointOrientation(IFileSystem* fs, const char* name, float* out);
} // namespace

// The map is set up empty, the counters and Field_0x24 zeroed and the cache byte cleared.
// Called on calloc'd memory through placement new.
// Retail: 0x06625c70
void CHardpointObject::Construct()
{
    new (this) CHardpointObject();
    m_LookupCount = 0;
    m_CacheHits = 0;
    Field_0x24 = 0;
    m_CacheValid = 0;
}

// Constants local to this file.
namespace
{
    // The __FILE__ of every FDUMP site in HardPoint.cpp.
    const char* const g_FdumpFileHardPoint =
        "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\EngBase\\Hardpoint\\HardPoint.cpp";
} // namespace

// Reports each archetype still in the map, in ascending key order.
// Retail: 0x06625d00
void CHardpointObject::Destroy()
{
    for (HardpointMap::iterator it = m_Archetypes.begin(); it != m_Archetypes.end();
         ++it)
    {
        char message[0x2000];
        FdumpAt(FDUMP_NOTICE, g_FdumpFileHardPoint, 0xC8,
                FormatFdumpText(message,
                                        "Hardpoint: dtor: Archetype %d has dangling hardpoints\n",
                                        it->first));
    }
    m_Engine = nullptr;
    this->~CHardpointObject();
}

// Queries IEngine through the object's QueryInterface, which goes to the controlling unknown.
// The original calls it through the IEngineComponent facet, after a null test of that facet.
// Retail: 0x06625e00
int DACOM_API CHardpointObject::Initialize()
{
    if (QueryInterface(Iids::g_Engine, (void**)(&m_Engine)) < 0)
    {
        FdumpAt(FDUMP_ERROR, g_FdumpFileHardPoint, 0xDC,
                "HardPoint: Initialize: unable to acquire IID_IEngine, cannot continue");
        return GR_GENERIC;
    }
    m_Engine->Release();
    return GR_OK;
}

// Helpers local to this file.
namespace
{
    // The fixed-size field read CreateArchetype makes four times. Dest is written only on a full
    // read.
    void ReadHardpointField(IFileSystem* fs, const char* name, void* dest, unsigned long size)
    {
        FileSystemDesc desc;
        desc.Init(name, g_NameFileSystem);
        const int fileHandle = fs->OpenByDesc(&desc);
        if (fileHandle == -1)
            return;
        unsigned char temp[0xC];
        unsigned long bytesRead = 0;
        if (fs->Read((unsigned long)fileHandle, temp, size, &bytesRead, 0) != 0 &&
            bytesRead == size)
            std::memcpy(dest, temp, size);
        fs->CloseFile((unsigned long)fileHandle);
    }

    // The map key: the archetype handle as a signed int, as in the original.
    long HardpointKeyOf(ArchetypeHandle* handle)
    {
        return (long)((intptr_t)handle);
    }
} // namespace

// No argument checks.
// Retail: 0x06625e60
int DACOM_API CHardpointObject::CreateArchetype(ArchetypeIndex archetype, IFileSystem* fileSystem)
{
    ArchetypeHandle* handle = reinterpret_cast<ArchetypeHandle*>(archetype);
    HardpointMap::iterator entry = m_Archetypes.end();

    if (fileSystem->OpenNode(g_NameHardpointsFolder) == 0)
        return 0;

    WIN32_FIND_DATAA outer;
    const int outerFind = fileSystem->FindFirst(g_NameStar,
                                     &outer);
    if (outerFind == -1)
        return 0;

    do
    {
        if (fileSystem->OpenNode(outer.cFileName) == 0)
        {
            char message[0x2000];
            FdumpAt(FDUMP_WARNING, g_FdumpFileHardPoint, 0xFF,
                    FormatFdumpText(message,
                                            "Hardpoint: create_archetype: '%s' has old hardpoint "
                                            "layout. If you see this message, mail pbleisch\n",
                                            outer.cFileName));
            continue;
        }

        WIN32_FIND_DATAA inner;
        const int innerFind = fileSystem->FindFirst("*.*",
                                         &inner);
        if (innerFind != -1)
        {
            do
            {
                if (fileSystem->OpenNode(inner.cFileName) == 0)
                    continue;
                if (entry == m_Archetypes.end())
                {
                    entry = m_Archetypes
                                .insert(HardpointMap::value_type(HardpointKeyOf(handle),
                                                                  HardpointList()))
                                .first;
                    if (entry != m_Archetypes.end())
                    {
                        m_CachedNode = entry;
                        m_CacheValid = 1;
                    }
                }
                {
                    HardpointRecord temp(DACOM_CRC::GetCRC32(inner.cFileName), inner.cFileName);
                    entry->second.push_back(temp);
                }
                HardpointInfo* data = &entry->second.back().Data;
                const long type = ParseHardpointJointType(outer.cFileName);
                data->Type = (unsigned long)type;
                // Signed compares against 0 and 2.
                if (type < 0 || type > 2)
                {
                    FdumpAt(FDUMP_WARNING, g_FdumpFileHardPoint, 0x120,
                            "Hardpoint: unknown hardpoint type, probably random garbage");
                }
                else
                {
                    if (type != 0)
                    {
                        ReadHardpointField(fileSystem, g_NameAxis, &data->Axis, 0xC);
                        ReadHardpointField(fileSystem, g_NameMin, &data->Minimum, 4);
                        ReadHardpointField(fileSystem, g_NameMax, &data->Maximum, 4);
                    }
                    ReadHardpointField(fileSystem, g_NamePosition, &data->Position, 0xC);
                    ReadHardpointOrientation(fileSystem, g_NameOrientation,
                                             &data->Orient.e[0][0]);
                }
                fileSystem->OpenNode(g_NameParentDot);
            } while (fileSystem->FindNext((unsigned long)innerFind,
                                &inner) != 0);
            fileSystem->FindClose((unsigned long)innerFind);
        }
        fileSystem->OpenNode(g_NameParentDot);
    } while (fileSystem->FindNext((unsigned long)outerFind,
                        &outer) != 0);
    fileSystem->FindClose((unsigned long)outerFind);
    fileSystem->OpenNode(g_NameParentDot);
    return entry != m_Archetypes.end() ? 1 : 0;
}

// Retail: 0x06627ef0
unsigned long DACOM_API CHardpointInner::AddRef()
{
    m_RefCount += 1;
    return m_RefCount;
}

// Helpers local to this file.
namespace
{
    // _strdup + _strlwr, the pair every hardpoint-record builder calls.
    char* DuplicateLoweredName(char const* name)
    {
        char* copy = _strdup(name);
        _strlwr(copy);
        return copy;
    }
} // namespace

// Used by CreateArchetype and AddHardpoint.
// Retail: 0x06626310
HardpointRecord::HardpointRecord(unsigned long inCRC, char const* inName)
    : CRC(inCRC)
    , Name(DuplicateLoweredName(TextOrEmpty(inName)))
{
    std::memset(&Data, 0, sizeof(Data));
}

// The cached lookup every IHardpoint / IEngineComponent method of this object makes.
HardpointMap::iterator CHardpointObject::Lookup(ArchetypeHandle* handle)
{
    const long key = HardpointKeyOf(handle);
    m_LookupCount += 1;
    if (m_CacheValid != 0 && m_CachedNode->first == key)
    {
        m_CacheHits += 1;
        return m_CachedNode;
    }
    HardpointMap::iterator found = m_Archetypes.find(key);
    if (found != m_Archetypes.end())
    {
        m_CachedNode = found;
        m_CacheValid = 1;
    }
    return found;
}

// No argument checks.
// Retail: 0x06626350
unsigned long DACOM_API CHardpointObject::GetHardpoint(ArchetypeIndex inHandle, NameKey const* key,
                                                       void* out)
{
    ArchetypeHandle* handle = reinterpret_cast<ArchetypeHandle*>(inHandle);
    HardpointMap::iterator entry = Lookup(handle);
    if (entry == m_Archetypes.end())
        return 0;
    HardpointList& list = entry->second;
    for (HardpointList::iterator it = list.begin(); it != list.end(); ++it)
    {
        if (it->CRC == key->CRC)
        {
            std::memcpy(out, &it->Data, sizeof(it->Data));
            return 1;
        }
    }
    return 0;
}

// No argument checks.
// Retail: 0x066263e0
unsigned long DACOM_API CHardpointObject::AddHardpoint(ArchetypeIndex inHandle, NameKey const* key,
                                                       const void* data)
{
    ArchetypeHandle* handle = reinterpret_cast<ArchetypeHandle*>(inHandle);
    HardpointMap::iterator entry = Lookup(handle);
    if (entry == m_Archetypes.end())
    {
        entry = m_Archetypes
                    .insert(HardpointMap::value_type(HardpointKeyOf(handle), HardpointList()))
                    .first;
        if (entry != m_Archetypes.end())
        {
            m_CachedNode = entry;
            m_CacheValid = 1;
        }
        if (entry == m_Archetypes.end())
            return 0;
    }
    HardpointList& list = entry->second;
    for (HardpointList::iterator it = list.begin(); it != list.end(); ++it)
    {
        if (it->CRC == key->CRC)
        {
            std::memcpy(&it->Data, data, sizeof(it->Data));
            return 1;
        }
    }
    HardpointRecord temp(key->CRC, key->Name);
    std::memcpy(&temp.Data, data, sizeof(temp.Data));
    list.push_back(temp);
    return 1;
}

// No argument checks.
// Retail: 0x06626610
Genresult DACOM_API CHardpointObject::EnumerateHardpoints(HardpointEnumProc callback,
                                                          ArchetypeIndex inHandle, void* context)
{
    ArchetypeHandle* handle = reinterpret_cast<ArchetypeHandle*>(inHandle);
    HardpointMap::iterator entry = Lookup(handle);
    if (entry == m_Archetypes.end())
        return GR_OK;
    HardpointList& list = entry->second;
    for (HardpointList::iterator it = list.begin(); it != list.end(); ++it)
        callback(it->Name, context);
    return GR_OK;
}

// Connect InstA's hardpoint NameA to InstB's NameB with a joint.
// Status 1/2/3 says which step failed; 0 is success.
// Retail: 0x06626690
unsigned long DACOM_API CHardpointObject::ConnectHardpoints(InstanceIndex inInstA, NameKey const* nameA,
                                                            InstanceIndex inInstB, NameKey const* nameB)
{
    EngineInstance* instA = reinterpret_cast<EngineInstance*>(inInstA);
    EngineInstance* instB = reinterpret_cast<EngineInstance*>(inInstB);
    IEngine* engine = this->m_Engine;
    ArchetypeIndex handleB = (ArchetypeIndex)INVALID_ARCHETYPE;
    unsigned long status = 1;
    HardpointInfo hardpointA;
    HardpointInfo hardpointB;

    ArchetypeIndex handleA = engine->GetInstanceArchetype((InstanceIndex)instA);
    if (handleA != (ArchetypeIndex)INVALID_ARCHETYPE && GetHardpoint(handleA, nameA, &hardpointA) != 0)
    {
        status = 2;
        handleB = engine->GetInstanceArchetype((InstanceIndex)instB);
        if (handleB != (ArchetypeIndex)INVALID_ARCHETYPE && GetHardpoint(handleB, nameB, &hardpointB) != 0)
        {
            EngineJointBlock block = {};
            status = 3;
            const unsigned long typeB = hardpointB.Type;
            block.Type = typeB;
            const Vector* posA = &hardpointA.Position;
            const Vector* posB = &hardpointB.Position;
            const Matrix* orientA = &hardpointA.Orient;
            const Matrix* orientB = &hardpointB.Orient;
            const Vector* axisB = &hardpointB.Axis;

            if (typeB == JOINT_TYPE_FIX)
            {
                const Matrix transposed(orientB->e[0][0], orientB->e[1][0], orientB->e[2][0],
                                        orientB->e[0][1], orientB->e[1][1], orientB->e[2][1],
                                        orientB->e[0][2], orientB->e[1][2], orientB->e[2][2]);
                Matrix outMat;
                Vector outVec;
                Acquire3DMathEngine()->MulMatrix(outMat, *orientA, transposed);
                Acquire3DMathEngine()->TransformMatrix(outVec, outMat, *posB);
                block.ChildPos.x = posA->x - outVec.x;
                block.ChildPos.y = posA->y - outVec.y;
                block.ChildPos.z = posA->z - outVec.z;
                block.Orient = outMat;
            }
            else if (typeB == JOINT_TYPE_PRIS || typeB == JOINT_TYPE_REV)
            {
                block.ParentPos = *posA;
                block.ChildPos = *posB;
                Matrix outMat;
                Vector axisXformed;
                Acquire3DMathEngine()->MulMatrix(outMat, *orientA, *orientB);
                Acquire3DMathEngine()->TransformMatrix(axisXformed, outMat, *axisB);
                block.Orient = outMat;
                block.Axis = axisXformed;
                // File values passed on to CreateJoint: copied as stored.
                BitCopy(block.Minimum, hardpointB.Minimum);
                BitCopy(block.Maximum, hardpointB.Maximum);
            }

            // IEngine::CreateJoint takes the joint block as its payload words.
            if (engine->CreateJoint((InstanceIndex)instA, (InstanceIndex)instB,
                                    reinterpret_cast<const unsigned long*>(&block)) != 0)
                status = 0;
        }
    }

    engine->ReleaseHandle(handleB);
    engine->ReleaseHandle(handleA);
    return status;
}

// No argument checks.
// Retail: 0x066269b0
char const* DACOM_API CHardpointObject::FindHardpoint(ArchetypeIndex inHandle, unsigned long const* crc)
{
    ArchetypeHandle* handle = reinterpret_cast<ArchetypeHandle*>(inHandle);
    HardpointMap::iterator entry = Lookup(handle);
    if (entry == m_Archetypes.end())
        return nullptr;
    HardpointList& list = entry->second;
    for (HardpointList::iterator it = list.begin(); it != list.end(); ++it)
    {
        if (it->CRC == *crc)
            return it->Name;
    }
    return nullptr;
}

// No argument checks.
// Retail: 0x06626a30
int DACOM_API CHardpointObject::DestroyArchetype(ArchetypeIndex archetype)
{
    ArchetypeHandle* handle = reinterpret_cast<ArchetypeHandle*>(archetype);
    if (Lookup(handle) == m_Archetypes.end())
        return GR_OK;
    const long key = HardpointKeyOf(handle);
    if (m_CacheValid != 0 && m_CachedNode->first == key)
        m_CacheValid = 0;
    m_Archetypes.erase(key);
    return GR_OK;
}

// Retail: 0x06626b90
int DACOM_API CHardpointObject::DuplicateArchetype(ArchetypeIndex newArchetype, ArchetypeIndex oldArchetype)
{
    ArchetypeHandle* newHandle = reinterpret_cast<ArchetypeHandle*>(newArchetype);
    ArchetypeHandle* oldHandle = reinterpret_cast<ArchetypeHandle*>(oldArchetype);
    HardpointMap::iterator source = Lookup(oldHandle);
    if (source == m_Archetypes.end())
        return GR_OK;
    HardpointList copy;
    for (HardpointList::iterator it = source->second.begin(); it != source->second.end(); ++it)
        copy.push_back(*it);
    HardpointMap::iterator inserted =
        m_Archetypes.insert(HardpointMap::value_type(HardpointKeyOf(newHandle), copy)).first;
    if (inserted != m_Archetypes.end())
    {
        m_CachedNode = inserted;
        m_CacheValid = 1;
    }
    return GR_OK;
}

// Returns 0.
// Retail: 0x06626cd0
int DACOM_API CHardpointObject::CreateInstance(InstanceIndex instance, ArchetypeIndex archetype)
{
    (void)instance;
    (void)archetype;
    return GR_OK;
}

// Returns -1. QueryInstance has the same body and shares its address.
// Retail: 0x06626cf0
int DACOM_API CHardpointObject::QueryArchetype(ArchetypeIndex archetype, const char* iid, void** out)
{
    (void)archetype;
    (void)iid;
    (void)out;
    return -1;
}

// Retail: 0x06626cf0
int DACOM_API CHardpointObject::QueryInstance(InstanceIndex instance, const char* iid, void** out)
{
    (void)instance;
    (void)iid;
    (void)out;
    return -1;
}

// Empty, like Notify and UpdateInstance. The original leaves the result unset; here it is
// GR_GENERIC. Notify shares this address with many other empty methods.
// Retail: 0x06612160
int DACOM_API CHardpointObject::DestroyInstance(InstanceIndex instance)
{
    (void)instance;
    return GR_GENERIC;
}

// Retail: 0x06626ce0
int DACOM_API CHardpointObject::UpdateInstance(InstanceIndex instance, void* arg)
{
    (void)instance;
    (void)arg;
    return GR_GENERIC;
}

// Retail: 0x06612160
int DACOM_API CHardpointObject::Notify(void* arg)
{
    (void)arg;
    return GR_GENERIC;
}

// Helpers local to this file.
namespace
{
    // Case-sensitive compares, in this order. No null check.
    // Retail: 0x06626d00
    long ParseHardpointJointType(const char* name)
    {
        if (std::strcmp(name, g_NameFixed) == 0)
            return 0;
        if (std::strcmp(name, g_NameRevolute) == 0)
            return 2;
        if (std::strcmp(name, g_NamePrismatic) == 0)
            return 1;
        FdumpAt(FDUMP_WARNING, g_FdumpFileHardPoint, 0x25F,
                "HardPoint: unknown joint type, returning JT_FIXED");
        return 0;
    }

    // The same open as ReadHardpointField, a 0x24-byte read.
    // Retail: 0x06627b30
    Genresult ReadHardpointOrientation(IFileSystem* fs, const char* name, float* out)
    {
        FileSystemDesc desc;
        desc.Init(name, g_NameFileSystem);
        const int fileHandle = fs->OpenByDesc(&desc);
        bool read = false;
        if (fileHandle != -1)
        {
            float temp[9];
            unsigned long bytesRead = 0;
            if (fs->Read((unsigned long)fileHandle, temp, sizeof(temp), &bytesRead, 0) !=
                    0 &&
                bytesRead == sizeof(temp))
            {
                read = true;
                std::memcpy(out, temp, sizeof(temp));
            }
            fs->CloseFile((unsigned long)fileHandle);
        }
        return read ? GR_OK : GR_E_FAIL;
    }
} // namespace

// No checks of Desc / Out.
// Retail: 0x06627c40
Genresult DACOM_API CHardpointFactory::CreateInstance(ComponentDesc* desc, void** out)
{
    if (desc->Size != AGG_DESC_SIZE_HARDPOINT || std::strcmp(desc->InterfaceName, Name) != 0)
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    CHardpointObject* object =
        static_cast<CHardpointObject*>(std::calloc(1, sizeof(CHardpointObject)));
    if (object == nullptr)
    {
        *out = nullptr;
        return GR_OUT_OF_MEMORY;
    }

    object->Construct();
    // The inner unknown: a count of 1 and the object as its owner.
    object->m_Inner.Init(object);

    EngineComponentDesc* agg = static_cast<EngineComponentDesc*>(desc);
    IDAComponent* const innerUnknown = &object->m_Inner;
    object->m_Controller = agg->Outer;
    if (agg->Outer == nullptr)
        object->m_Controller = innerUnknown;
    else
        *agg->InnerOut = innerUnknown;

    const int hookResult = EngBaseAggregationHook(desc);
    if (hookResult != 0)
    {
        if (agg->InnerOut != nullptr)
            *agg->InnerOut = nullptr;
        object->Destroy();
        std::free(object);
        *out = nullptr;
        return (Genresult)hookResult;
    }

    *out = object;
    return (Genresult)hookResult;
}

// Constants local to this file.
namespace
{
    // Inner QI table: IHardpoint answers with the object, IEngineComponent and
    // IAggregateComponent with the IEngineComponent facet; a null iid ends it.
    const InterfaceEntry g_HardpointInnerIids[] = {
        {Iids::g_Hardpoint, 0},
        {Iids::g_EngineComponent, 0x04},
        {Iids::g_AggregateComponent, 0x04},
        {nullptr, 0},
    };
} // namespace

// Walks g_HardpointInnerIids.
// Retail: 0x06627e30
Genresult DACOM_API CHardpointInner::QueryInterface(const char* iid, void** out)
{
    return QueryInterfaceTable(m_Object, g_HardpointInnerIids, iid, out);
}

// Unsigned decrement guarded at zero; at zero the count is reset to 1 and the object is
// destroyed and freed.
// Retail: 0x06627f00
unsigned long DACOM_API CHardpointInner::Release()
{
    if (m_RefCount > 0)
        m_RefCount -= 1;
    if (m_RefCount != 0)
        return m_RefCount;
    m_RefCount = 1;
    CHardpointObject* owner = m_Object;
    if (owner != nullptr)
    {
        owner->Destroy();
        std::free(owner);
    }
    return 0;
}

// QueryInterface, AddRef and Release forward to m_Controller. No checks. The IEngineComponent
// facet reaches them too.
// Retail: 0x06627f40
Genresult DACOM_API CHardpointObject::QueryInterface(const char* iid, void** out)
{
    return m_Controller->QueryInterface(iid, out);
}

// Retail: 0x06627f50
unsigned long DACOM_API CHardpointObject::AddRef()
{
    return m_Controller->AddRef();
}

// Retail: 0x06627f60
unsigned long DACOM_API CHardpointObject::Release()
{
    return m_Controller->Release();
}

// CRC and Data copied, the name duplicated and lowercased only when the source has one.
// Retail: 0x06627f70
HardpointRecord::HardpointRecord(HardpointRecord const& other)
    : CRC(other.CRC)
    , Name(nullptr)
{
    Data = other.Data;
    if (other.Name != nullptr)
        Name = DuplicateLoweredName(other.Name);
}

// Frees the name when there is one.
HardpointRecord::~HardpointRecord()
{
    if (Name != nullptr)
        std::free(Name);
}
