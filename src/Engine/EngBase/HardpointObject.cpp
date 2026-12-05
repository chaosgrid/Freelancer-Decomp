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

// FUN_06625c70 (ctor): the map is set up empty, +0x20 / +0x24 / +0x08 / +0x0C zeroed and the
// cache byte cleared. Called on calloc'd memory through placement new.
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
    // .data:0662aac0 (from the PE bytes): the __FILE__ of every FDUMP site in HardPoint.cpp
    // (06625d4d..06626dd8).
    const char* const g_FdumpFileHardPoint =
        "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\EngBase\\Hardpoint\\HardPoint.cpp";
} // namespace

// FUN_06625d00 (dtor, thiscall). Reports each archetype still in the map, in ascending key order.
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

// LAB_06625e00 (IEC+0xC, this = obj+4). QI through the object's QueryInterface slot to the
// controlling unknown; retail calls the IEC facet's slot 0, after a null test of the facet
// pointer it converts to.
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
    // The fixed-size field read LAB_06625e60 inlines four times. Dest is written only on a full read.
    void ReadHardpointField(IFileSystem* fs, const char* name, void* dest, unsigned long size)
    {
        FileSystemDesc desc;
        desc.Init(name, g_NameFileSystem);
        const int fileHandle = fs->OpenByDesc(&desc); // +0x7C
        if (fileHandle == -1)
            return;
        unsigned char temp[0xC];
        unsigned long bytesRead = 0;
        if (fs->Read((unsigned long)fileHandle, temp, size, &bytesRead, 0) != 0 && // +0x14
            bytesRead == size)
            std::memcpy(dest, temp, size);
        fs->CloseFile((unsigned long)fileHandle); // +0x10
    }

    // The map key: retail stores the archetype handle as a signed int (FUN_06612e70).
    long HardpointKeyOf(ArchetypeHandle* handle)
    {
        return (long)((intptr_t)handle);
    }
} // namespace

// LAB_06625e60 (IEC+0x10, this = obj+4). No argument checks.
int DACOM_API CHardpointObject::CreateArchetype(ArchetypeIndex archetype, IFileSystem* fileSystem)
{
    ArchetypeHandle* handle = reinterpret_cast<ArchetypeHandle*>(archetype);
    HardpointMap::iterator entry = m_Archetypes.end();

    if (fileSystem->OpenNode(g_NameHardpointsFolder) == 0) // +0x60
        return 0;

    WIN32_FIND_DATAA outer;
    const int outerFind = fileSystem->FindFirst(g_NameStar, // +0x48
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
        const int innerFind = fileSystem->FindFirst("*.*", // +0x48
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
                HardpointInfo* data = &entry->second.back().data;
                const long type = ParseHardpointJointType(outer.cFileName);
                data->type = (unsigned long)type;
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
                        ReadHardpointField(fileSystem, g_NameAxis, &data->axis, 0xC);
                        ReadHardpointField(fileSystem, g_NameMin, &data->minimum, 4);
                        ReadHardpointField(fileSystem, g_NameMax, &data->maximum, 4);
                    }
                    ReadHardpointField(fileSystem, g_NamePosition, &data->position, 0xC);
                    ReadHardpointOrientation(fileSystem, g_NameOrientation,
                                             &data->orient.e[0][0]);
                }
                fileSystem->OpenNode(g_NameParentDot); // +0x60
            } while (fileSystem->FindNext((unsigned long)innerFind, // +0x4C
                                &inner) != 0);
            fileSystem->FindClose((unsigned long)innerFind); // +0x50
        }
        fileSystem->OpenNode(g_NameParentDot); // +0x60
    } while (fileSystem->FindNext((unsigned long)outerFind, // +0x4C
                        &outer) != 0);
    fileSystem->FindClose((unsigned long)outerFind); // +0x50
    fileSystem->OpenNode(g_NameParentDot);                     // +0x60
    return entry != m_Archetypes.end() ? 1 : 0;
}

unsigned long DACOM_API CHardpointInner::AddRef()
{
    m_RefCount += 1;
    return m_RefCount;
}

// Helpers local to this file.
namespace
{
    // _strdup + _strlwr, the pair every hardpoint-record builder calls through the MSVCRT imports.
    char* DuplicateLoweredName(char const* name)
    {
        char* copy = _strdup(name);
        _strlwr(copy);
        return copy;
    }
} // namespace

// FUN_06626310 (create_archetype, 0662604b) / FUN_066265e0 behind DAT_0662ace4 (add_hardpoint).
HardpointRecord::HardpointRecord(unsigned long inCRC, char const* inName)
    : crc(inCRC)
    , name(DuplicateLoweredName(TextOrEmpty(inName)))
{
    std::memset(&data, 0, sizeof(data));
}

// The cached lookup every IHardpoint / IEngineComponent method of this object inlines.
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

// FUN_06626350 (IHardpoint+0x0C). No argument checks.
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
        if (it->crc == key->crc)
        {
            std::memcpy(out, &it->data, sizeof(it->data));
            return 1;
        }
    }
    return 0;
}

// LAB_066263e0 (IHardpoint+0x10). No argument checks.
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
        if (it->crc == key->crc)
        {
            std::memcpy(&it->data, data, sizeof(it->data));
            return 1;
        }
    }
    HardpointRecord temp(key->crc, key->name);
    std::memcpy(&temp.data, data, sizeof(temp.data));
    list.push_back(temp);
    return 1;
}

// FUN_06626610 (IHardpoint+0x14). No argument checks.
Genresult DACOM_API CHardpointObject::EnumerateHardpoints(HardpointEnumProc callback,
                                                          ArchetypeIndex inHandle, void* context)
{
    ArchetypeHandle* handle = reinterpret_cast<ArchetypeHandle*>(inHandle);
    HardpointMap::iterator entry = Lookup(handle);
    if (entry == m_Archetypes.end())
        return GR_OK;
    HardpointList& list = entry->second;
    for (HardpointList::iterator it = list.begin(); it != list.end(); ++it)
        callback(it->name, context);
    return GR_OK;
}

// LAB_06626690 (IHardpoint+0x18): connect InstA's hardpoint NameA to InstB's NameB with a joint.
// Status 1/2/3 says which step failed; 0 is success.
unsigned long DACOM_API CHardpointObject::ConnectHardpoints(InstanceIndex inInstA, NameKey const* nameA,
                                                            InstanceIndex inInstB, NameKey const* nameB)
{
    EngineInstance* instA = reinterpret_cast<EngineInstance*>(inInstA);
    EngineInstance* instB = reinterpret_cast<EngineInstance*>(inInstB);
    IEngine* engine = this->m_Engine;
    ArchetypeIndex handleB = (ArchetypeIndex)g_InvalidArchetype;
    unsigned long status = 1;
    unsigned char dataA[0x48];
    unsigned char dataB[0x48];

    ArchetypeIndex handleA = engine->GetInstanceArchetype((InstanceIndex)instA);
    if (handleA != (ArchetypeIndex)g_InvalidArchetype && GetHardpoint(handleA, nameA, dataA) != 0)
    {
        status = 2;
        handleB = engine->GetInstanceArchetype((InstanceIndex)instB);
        if (handleB != (ArchetypeIndex)g_InvalidArchetype && GetHardpoint(handleB, nameB, dataB) != 0)
        {
            unsigned long payload[ENGINE_JOINT_PAYLOAD_DWORDS];
            std::memset(payload, 0, sizeof(payload));
            status = 3;
            const HardpointInfo* const hardpointA = reinterpret_cast<const HardpointInfo*>(dataA);
            const HardpointInfo* const hardpointB = reinterpret_cast<const HardpointInfo*>(dataB);
            const unsigned long typeB = hardpointB->type;
            EngineJointBlock* const block = reinterpret_cast<EngineJointBlock*>(payload);
            block->type = typeB;
            const Vector* posA = &hardpointA->position;
            const Vector* posB = &hardpointB->position;
            const Matrix* orientA = &hardpointA->orient;
            const Matrix* orientB = &hardpointB->orient;
            const Vector* axisB = &hardpointB->axis;

            if (typeB == JOINT_TYPE_FIX)
            {
                const Matrix transposed(orientB->e[0][0], orientB->e[1][0], orientB->e[2][0],
                                        orientB->e[0][1], orientB->e[1][1], orientB->e[2][1],
                                        orientB->e[0][2], orientB->e[1][2], orientB->e[2][2]);
                Matrix outMat;
                Vector outVec;
                Acquire3DMathEngine()->MulMatrix(outMat, *orientA, transposed);
                Acquire3DMathEngine()->TransformMatrix(outVec, outMat, *posB);
                block->childPos.x = posA->x - outVec.x;
                block->childPos.y = posA->y - outVec.y;
                block->childPos.z = posA->z - outVec.z;
                block->orient = outMat;
            }
            else if (typeB == JOINT_TYPE_PRIS || typeB == JOINT_TYPE_REV)
            {
                block->parentPos = *posA;
                block->childPos = *posB;
                Matrix outMat;
                Vector axisXformed;
                Acquire3DMathEngine()->MulMatrix(outMat, *orientA, *orientB);
                Acquire3DMathEngine()->TransformMatrix(axisXformed, outMat, *axisB);
                block->orient = outMat;
                block->axis = axisXformed;
                // File values passed on to CreateJoint: copied as stored.
                BitCopy(block->minimum, hardpointB->minimum);
                BitCopy(block->maximum, hardpointB->maximum);
            }

            if (engine->CreateJoint((InstanceIndex)instA, (InstanceIndex)instB, payload) != 0)
                status = 0;
        }
    }

    engine->ReleaseHandle(handleB);
    engine->ReleaseHandle(handleA);
    return status;
}

// FUN_066269b0 (IHardpoint+0x1C). No argument checks.
char const* DACOM_API CHardpointObject::FindHardpoint(ArchetypeIndex inHandle, unsigned long const* crc)
{
    ArchetypeHandle* handle = reinterpret_cast<ArchetypeHandle*>(inHandle);
    HardpointMap::iterator entry = Lookup(handle);
    if (entry == m_Archetypes.end())
        return nullptr;
    HardpointList& list = entry->second;
    for (HardpointList::iterator it = list.begin(); it != list.end(); ++it)
    {
        if (it->crc == *crc)
            return it->name;
    }
    return nullptr;
}

// LAB_06626a30 (IEC+0x18, this = obj+4). No argument checks.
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

// LAB_06626b90 (IEC+0x14, this = obj+4).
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

// LAB_06626cd0 (IEC+0x20): returns 0.
int DACOM_API CHardpointObject::CreateInstance(InstanceIndex instance, ArchetypeIndex archetype)
{
    (void)instance;
    (void)archetype;
    return GR_OK;
}

// LAB_06626cf0 (IEC+0x1C and +0x2C, one function in both slots): returns -1. QueryInstance has
// the same body and is folded with it by the linker.
int DACOM_API CHardpointObject::QueryArchetype(ArchetypeIndex archetype, const char* iid, void** out)
{
    (void)archetype;
    (void)iid;
    (void)out;
    return -1;
}

int DACOM_API CHardpointObject::QueryInstance(InstanceIndex instance, const char* iid, void** out)
{
    (void)instance;
    (void)iid;
    (void)out;
    return -1;
}

// 06612160 (IEC+0x24 DestroyInstance and +0x30 Notify) and 06626ce0 (IEC+0x28 UpdateInstance):
// a bare RET 8 / RET 0Ch shared by many tables, leaving EAX unset; the port returns GR_GENERIC.
// The linker folds the identical empty methods as in retail.
int DACOM_API CHardpointObject::DestroyInstance(InstanceIndex instance)
{
    (void)instance;
    return GR_GENERIC;
}

int DACOM_API CHardpointObject::UpdateInstance(InstanceIndex instance, void* arg)
{
    (void)instance;
    (void)arg;
    return GR_GENERIC;
}

int DACOM_API CHardpointObject::Notify(void* arg)
{
    (void)arg;
    return GR_GENERIC;
}

// Helpers local to this file.
namespace
{
    // FUN_06626d00 (thiscall, ECX unused). Case-sensitive compares, in this order. No null check.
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

    // FUN_06627b30: the same open as ReadHardpointField, a 0x24-byte read.
    Genresult ReadHardpointOrientation(IFileSystem* fs, const char* name, float* out)
    {
        FileSystemDesc desc;
        desc.Init(name, g_NameFileSystem);
        const int fileHandle = fs->OpenByDesc(&desc); // +0x7C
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
            fs->CloseFile((unsigned long)fileHandle); // +0x10
        }
        return read ? GR_OK : GR_E_FAIL;
    }
} // namespace

// FUN_06627c40. No checks of Desc / Out.
Genresult DACOM_API CHardpointFactory::CreateInstance(Aggdesc* desc, void** out)
{
    if (desc->size != AGG_DESC_SIZE_HARDPOINT || std::strcmp(desc->interfaceName, m_Name) != 0)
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
    // Inner unknown {table 06629838 (installed by CHardpointObject::Construct's placement new), 1, object}.
    object->m_Inner.m_RefCount = 1;
    object->m_Inner.m_Object = object;

    AggDesc18* agg = reinterpret_cast<AggDesc18*>(desc);
    IDAComponent* const innerUnknown = &object->m_Inner;
    object->m_Controller = agg->outer;
    if (agg->outer == nullptr)
        object->m_Controller = innerUnknown;
    else
        *agg->innerOut = innerUnknown;

    const int hookResult = EngBaseAggregationHook(desc);
    if (hookResult != 0)
    {
        if (agg->innerOut != nullptr)
            *agg->innerOut = nullptr;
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
    // Inner QI table @ 06629844 (PE bytes): {IHardpoint, 0}, {IEngineComponent, 4},
    // {IAggregateComponent, 4}, then a null iid. IAggregateComponent answers with the IEC facet.
    const InterfaceEntry g_HardpointInnerIids[] = {
        {Iids::g_Hardpoint, 0},
        {Iids::g_EngineComponent, 0x04},
        {Iids::g_AggregateComponent, 0x04},
        {nullptr, 0},
    };
} // namespace

// LAB_06627e30 (inner QI, RET 0xC) over 06629844, the table walk inlined.
Genresult DACOM_API CHardpointInner::QueryInterface(const char* iid, void** out)
{
    return QueryInterfaceTable(m_Object, g_HardpointInnerIids, iid, out);
}

// LAB_06627f00. Unsigned decrement guarded at zero; at zero the count is reset to 1 and the
// object (dtor FUN_06625d00) is freed.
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

// FUN_06627f40 / 06627f50 / 06627f60: forward to the controlling unknown at +0x34. No checks.
// The IEngineComponent facet reaches them through the compiler's adjustor thunks.
Genresult DACOM_API CHardpointObject::QueryInterface(const char* iid, void** out)
{
    return m_Controller->QueryInterface(iid, out);
}

unsigned long DACOM_API CHardpointObject::AddRef()
{
    return m_Controller->AddRef();
}

unsigned long DACOM_API CHardpointObject::Release()
{
    return m_Controller->Release();
}

// FUN_06627f70 / the element loops of FUN_06627d60 and FUN_06627fe0: Crc and blob copied, the
// name duplicated + lowercased only when the source has one.
HardpointRecord::HardpointRecord(HardpointRecord const& other)
    : crc(other.crc)
    , name(nullptr)
{
    data = other.data;
    if (other.name != nullptr)
        name = DuplicateLoweredName(other.name);
}

// FUN_066280b0's per-node step: free the name when there is one.
HardpointRecord::~HardpointRecord()
{
    if (name != nullptr)
        std::free(name);
}
