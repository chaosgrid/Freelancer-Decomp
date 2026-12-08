// The material animation service: loads UV animation data from the MaterialAnim nodes of a
// file, creates instances and advances them on the tick. Declared in MaterialAnimation.h.
//
// Retail: Shading.dll, g_MaterialAnimation.

#include "MaterialAnimation.h"

// Variables local to this file.
namespace
{
    CImaInstance* g_ImaHead = nullptr;
    CImaInstance* g_ImaTail = nullptr;
    unsigned long g_ImaCount = 0;
} // namespace

struct MatAnimLoadEntry
{
    unsigned long CRC;
    CImaData* Data;
};

struct MatAnimLoadGroup
{
    std::vector<MatAnimLoadEntry> Entries;
};

void CImaInstance::LinkInstance()
{
    m_Next = nullptr;
    m_Prev = g_ImaTail;
    if (g_ImaTail != nullptr)
        g_ImaTail->m_Next = this;
    else
        g_ImaHead = this;
    g_ImaTail = this;
    ++g_ImaCount;
}

void CImaInstance::UnlinkInstance()
{
    if (m_Prev != nullptr)
        m_Prev->m_Next = m_Next;
    else
        g_ImaHead = m_Next;
    if (m_Next != nullptr)
        m_Next->m_Prev = m_Prev;
    else
        g_ImaTail = m_Prev;
    // The dying instance's own links stay intact through Data->Release.
    --g_ImaCount;
}

// Helpers local to this file.
namespace
{
    void ParseMaKeys(IFileSystem* fs, MaKeyBlock* block)
    {
        // FUN_06ec6a60: scalar reads commit only on success with four bytes;
        // array reads retain their published allocation regardless of read result/size.
        FileSystemDesc desc;
        unsigned long bytesRead;
        unsigned long scalar;
        desc.Init("MACount", "FileSystem");
        int handle = fs->OpenByDesc(&desc);
        if (handle != -1)
        {
            const int readResult = fs->Read(handle, &scalar, 4, &bytesRead, 0);
            if (readResult != 0 && bytesRead == 4)
                block->Count = scalar;
            fs->CloseFile(handle);
        }
        if (block->Count == 0)
            return;

        desc.Init("MAFlags", "FileSystem");
        handle = fs->OpenByDesc(&desc);
        if (handle != -1)
        {
            const int readResult = fs->Read(handle, &scalar, 4, &bytesRead, 0);
            if (readResult != 0 && bytesRead == 4)
                block->Flags = scalar;
            fs->CloseFile(handle);
        }

        unsigned long deltaCount = block->Count;
        desc.Init("MADeltas", "FileSystem");
        handle = fs->OpenByDesc(&desc);
        if (handle != -1)
        {
            if (deltaCount == 0)
                deltaCount = fs->GetSize(handle, 0) / 0x14;
            const unsigned long deltaBytes = deltaCount * 0x14;
            // The wrapped byte size may be smaller than a whole array of records.
            MaDelta* deltas = static_cast<MaDelta*>(operator new(deltaBytes));
            if (deltas != nullptr)
            {
                block->Deltas = deltas;
                fs->Read(handle, deltas, deltaBytes, &bytesRead, 0);
            }
            fs->CloseFile(handle);
        }

        // The MAKeys branch is independent of MADeltas open/allocation/read success.
        if (block->Count <= 1)
            return;
        unsigned long keyCount = block->Count - 1;
        desc.Init("MAKeys", "FileSystem");
        handle = fs->OpenByDesc(&desc);
        if (handle == -1)
            return;

        if (keyCount == 0)
            keyCount = fs->GetSize(handle, 0) >> 4;
        const unsigned long keyBytes = keyCount << 4;
        MaKey* keys = static_cast<MaKey*>(operator new(keyBytes));
        if (keys != nullptr)
        {
            block->Keys = keys;
            fs->Read(handle, keys, keyBytes, &bytesRead, 0);
        }
        fs->CloseFile(handle);
    }
} // namespace

CImaData::CImaData() : NameCRC(0), m_RefCount(1)
{
    m_Keys.Count = 0;
    m_Keys.Flags = 0;
    m_Keys.Deltas = nullptr;
    m_Keys.Keys = nullptr;
}

Genresult DACOM_API CImaData::QueryInterface(const char* iid, void** out)
{
    if (std::strcmp(iid, g_IIDImaData) != 0)
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    AddRef();
    *out = static_cast<IImaData*>(this);
    return GR_OK;
}

unsigned long DACOM_API CImaData::AddRef()
{
    return ++m_RefCount;
}

unsigned long DACOM_API CImaData::Release()
{
    if (m_RefCount != 0)
        --m_RefCount;
    const unsigned long next = m_RefCount;
    if (next == 0)
    {
        m_RefCount = 1;
        // Deallocate only: the key buffers (Keys.Deltas, Keys.Keys) are not freed.
        operator delete(this);
    }
    return next;
}

MaKeyBlock* DACOM_API CImaData::KeyBlock()
{
    return &m_Keys;
}

void DACOM_API CImaData::CRCOut(unsigned long* out)
{
    *out = NameCRC;
}

CImaInstance::CImaInstance()
    : m_Data(nullptr), m_Time(0.0f), m_Frame(0), m_Next(nullptr), m_Prev(nullptr), m_RefCount(1)
{
    LinkInstance();
}

CImaInstance::~CImaInstance()
{
    UnlinkInstance();
    if (m_Data != nullptr)
    {
        m_Data->Release();
        m_Data = nullptr;
    }
}

Genresult DACOM_API CImaInstance::QueryInterface(const char* iid, void** out)
{
    if (std::strcmp(iid, g_IIDImaInstance) != 0)
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    AddRef();
    *out = static_cast<IImaInstance*>(this);
    return GR_OK;
}

unsigned long DACOM_API CImaInstance::AddRef()
{
    return ++m_RefCount;
}

unsigned long DACOM_API CImaInstance::Release()
{
    if (m_RefCount != 0)
        --m_RefCount;
    const unsigned long next = m_RefCount;
    if (next == 0)
    {
        m_RefCount = 1;
        delete this;
    }
    return next;
}

void CImaInstance::AttachData(CImaData* newData)
{
    if (m_Data != nullptr)
    {
        m_Data->Release();
        m_Data = nullptr;
    }
    m_Data = newData;
    if (m_Data != nullptr)
        m_Data->AddRef();
}

MaKeyBlock* DACOM_API CImaInstance::GetKeyBlock()
{
    return m_Data->KeyBlock();
}

void DACOM_API CImaInstance::ResetTime()
{
    m_Frame = 0;
    m_Time = 0.0f;
}

void DACOM_API CImaInstance::Tick(float dt)
{
    // A NaN Dt returns too.
    if (m_Data == nullptr || !(dt > 0.0f))
        return;
    MaKeyBlock* block = GetKeyBlock();
    if (block->Count == 0)
        return;
    double comparisonTime = (double)dt + m_Time;
    m_Time = (float)comparisonTime; // the first compare uses the unrounded sum
    while (comparisonTime > block->Deltas[m_Frame].Duration)
    {
        const double remainingTime = (double)m_Time - block->Deltas[m_Frame].Duration;
        ++m_Frame;
        m_Time = (float)remainingTime; // later compares use the rounded float
        if (m_Frame >= block->Count)
            m_Frame = 0;
        comparisonTime = m_Time;
    }
}

unsigned char DACOM_API CImaInstance::FillUVMatrix(float* out)
{
    // LAB_06ec7330: only Out==null has an early return.
    if (out == nullptr)
        return 0;
    std::memset(out, 0, 16 * sizeof(float));
    out[0] = 1.0f;
    out[5] = 1.0f;
    out[10] = 1.0f;
    out[15] = 1.0f;
    MaKeyBlock* block = m_Data->KeyBlock();

    // DAT_06ed1284 = float 0: Frame==0 initializes all four key values to 0.
    float keyA = 0.0f;
    float keyB = 0.0f;
    float keyC = 0.0f;
    float keyD = 0.0f;
    if (m_Frame != 0)
    {
        const MaKey& key = block->Keys[m_Frame - 1];
        keyA = key.a;
        keyB = key.b;
        keyC = key.c;
        keyD = key.d;
    }
    const MaDelta& delta = block->Deltas[m_Frame];
    // Retail rounds B and D to float before use; C and the A product stay double.
    const float valueB = (float)((double)delta.VOffsetRate * m_Time + keyB);
    const double valueC = (double)delta.UScaleRate * m_Time + keyC;
    const float valueD = (float)((double)delta.VScaleRate * m_Time + keyD);
    const double valueAProduct = (double)delta.UOffsetRate * m_Time;
    out[6] = valueB;
    out[2] = (float)(valueAProduct + keyA);
    out[0] = (float)(valueC + 1.0); // DAT_06ed2bd8 = double 1
    out[5] = (float)((double)valueD + 1.0);
    return 1;
}

CMatAnimAggregate::CMatAnimAggregate() : m_Owner(nullptr) {}

Genresult DACOM_API CMatAnimAggregate::QueryInterface(const char* iid, void** out)
{
    return m_Owner->QueryInterface(iid, out);
}

unsigned long DACOM_API CMatAnimAggregate::AddRef()
{
    return m_Owner->AddRef();
}

unsigned long DACOM_API CMatAnimAggregate::Release()
{
    return m_Owner->Release();
}

Genresult DACOM_API CMatAnimAggregate::Initialize()
{
    return GR_OK;
}

CMaterialAnimationController::CMaterialAnimationController(CMaterialAnimation* inOwner)
    : m_Owner(inOwner)
{
}

Genresult DACOM_API CMaterialAnimationController::QueryInterface(const char* iid, void** out)
{
    // LAB_06ec8020: interface table DAT_06ed2c00 (IMatAnimLibrary +0, IAggregateComponent +4).
    IDAComponent* face;
    if (std::strcmp(iid, Iids::g_MatAnimLibrary) == 0)
        face = static_cast<IMatAnimLibrary*>(m_Owner);
    else if (std::strcmp(iid, Iids::g_AggregateComponent) == 0)
        face = static_cast<IAggregateComponent*>(&m_Owner->m_Aggregate);
    else
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    face->AddRef();
    *out = face;
    return GR_OK;
}

unsigned long DACOM_API CMaterialAnimationController::AddRef()
{
    return ++m_Owner->m_RefCount;
}

unsigned long DACOM_API CMaterialAnimationController::Release()
{
    if (m_Owner->m_RefCount != 0)
        --m_Owner->m_RefCount;
    const unsigned long next = m_Owner->m_RefCount;
    if (next == 0)
    {
        CMaterialAnimation* deleteOwner = m_Owner;
        deleteOwner->m_RefCount = 1;
        // LAB_06ec80e0 keeps its owning-object pointer live during teardown.
        delete deleteOwner;
    }
    return next;
}

void CMaterialAnimation::AttachOuter(IDAComponent* outer, IDAComponent** innerOut)
{
    m_Outer = outer;
    if (m_Outer != nullptr)
        *innerOut = static_cast<IDAComponent*>(&m_Controller);
}

CMaterialAnimation::CMaterialAnimation() : m_RefCount(1), m_Outer(nullptr), m_Controller(this)
{
    m_Aggregate.SetOwner(this);
}

CMaterialAnimation::~CMaterialAnimation()
{
    for (size_t index = 0; index < m_CRCMap.size(); ++index)
    {
        if (m_CRCMap[index].Data != nullptr)
        {
            m_CRCMap[index].Data->Release();
            m_CRCMap[index].Data = nullptr; // FUN_06ec8240 clears after Release.
        }
    }
    m_CRCMap.clear();
}

Genresult DACOM_API CMaterialAnimation::QueryInterface(const char* iid, void** out)
{
    IDAComponent* controlling = m_Outer != nullptr ? m_Outer : &m_Controller;
    return controlling->QueryInterface(iid, out);
}

unsigned long DACOM_API CMaterialAnimation::AddRef()
{
    IDAComponent* controlling = m_Outer != nullptr ? m_Outer : &m_Controller;
    return controlling->AddRef();
}

unsigned long DACOM_API CMaterialAnimation::Release()
{
    IDAComponent* controlling = m_Outer != nullptr ? m_Outer : &m_Controller;
    return controlling->Release();
}

void CMaterialAnimation::StoreData(unsigned long crc, CImaData* data)
{
    size_t index = 0;
    while (index < m_CRCMap.size() && m_CRCMap[index].CRC != crc)
        ++index;
    if (index == m_CRCMap.size())
    {
        CRCAnimSlot slot;
        slot.CRC = crc;
        slot.Data = nullptr;
        m_CRCMap.push_back(slot);
    }
    if (m_CRCMap[index].Data == data)
        return;
    if (m_CRCMap[index].Data != nullptr)
    {
        m_CRCMap[index].Data->Release();
        m_CRCMap[index].Data = nullptr;
    }
    m_CRCMap[index].Data = data;
    if (data != nullptr)
        data->AddRef();
}

void* DACOM_API CMaterialAnimation::LoadAnimationGroup(IFileSystem* fileSystem)
{
    // LAB_06ec6e40: each subdirectory is read through a child filesystem.
    IFileSystem* fs = fileSystem;
    if (fs->OpenNode("MaterialAnim") == 0)
        return nullptr;

    MatAnimLoadGroup* group = nullptr;
    WIN32_FIND_DATAA findData;
    const int find = fileSystem->FindFirst("*.*", &findData);
    if (find != -1)
    {
        do
        {
            const char* childName = findData.cFileName;
            if ((findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 || childName[0] == '.')
                continue;

            const unsigned long crc = DACOM_CRC::GetCRC32(childName);
            CImaData* data = new CImaData();
            data->NameCRC = crc;
            FileSystemDesc desc;
            desc.Init(childName, "FileSystem");
            desc.FindHandle = (unsigned long)find;
            IFileSystem* childFs = nullptr;
            const Genresult result = fs->CreateInstance(
                reinterpret_cast<Aggdesc*>(&desc), (void**)&childFs);
            if (result >= 0)
            {
                // ParseMaKeys always succeeds in retail, including missing key files.
                ParseMaKeys(childFs, data->KeyBlock());
                if (group == nullptr)
                    group = new MatAnimLoadGroup();
                StoreData(data->NameCRC, data);
                MatAnimLoadEntry entry;
                entry.CRC = data->NameCRC;
                entry.Data = data;
                data->AddRef(); // Temporary smart-pointer source (06ec7010).
                group->Entries.push_back(entry);
                data->AddRef(); // Copied group payload (FUN_06ec7460).
                data->Release(); // Temporary source (06ec7035).
            }
            data->Release();
            if (childFs != nullptr)
                childFs->Release();
        } while (fileSystem->FindNext((unsigned long)find, &findData) != 0);
    }
    // Retail calls OpenNode("..") after enumeration; there is no FindClose call.
    fs->OpenNode("..");
    return group;
}

Genresult DACOM_API CMaterialAnimation::UnloadAnimationGroup(void* arg)
{
    if (arg == nullptr || arg == (void*)(uintptr_t)-1)
        return GR_OK;

    MatAnimLoadGroup* group = static_cast<MatAnimLoadGroup*>(arg);
    // LAB_06ec70c0: remove every live CRC before releasing any group reference.
    for (size_t entryIndex = 0; entryIndex < group->Entries.size(); ++entryIndex)
    {
        unsigned long crc;
        group->Entries[entryIndex].Data->CRCOut(&crc);
        size_t mapIndex = 0;
        while (mapIndex < m_CRCMap.size())
        {
            if (m_CRCMap[mapIndex].CRC != crc)
            {
                ++mapIndex;
                continue;
            }
            CImaData* data = m_CRCMap[mapIndex].Data;
            m_CRCMap.erase(m_CRCMap.begin() + mapIndex);
            if (data != nullptr)
                data->Release();
        }
    }
    // FUN_06ec75d0 unlinks each group node before releasing its payload.
    while (!group->Entries.empty())
    {
        CImaData* data = group->Entries.front().Data;
        group->Entries.erase(group->Entries.begin());
        if (data != nullptr)
            data->Release();
    }
    delete group;
    return GR_OK;
}

Genresult DACOM_API CMaterialAnimation::CreateAnimationInstance(int /*Unused*/, const NameKey* query, IImaInstance** outInstance)
{
    // LAB_06ec7190: lookup miss leaves the caller's output untouched.
    const unsigned long crc = query->CRC;
    size_t mapIndex = 0;
    while (mapIndex < m_CRCMap.size() && m_CRCMap[mapIndex].CRC != crc)
        ++mapIndex;
    if (mapIndex == m_CRCMap.size())
        return GR_GENERIC;
    CImaInstance* inst = new CImaInstance();
    // Reload map payload after construction, as retail does after linking the instance.
    inst->AttachData(m_CRCMap[mapIndex].Data);
    *outInstance = inst;
    return GR_OK;
}

Genresult DACOM_API CMaterialAnimation::TickAnimationInstances(int filter, float dt)
{
    if (filter != -1)
        return GR_OK;
    CImaInstance* inst = g_ImaHead;
    while (inst != nullptr)
    {
        inst->Tick(dt);
        inst = inst->GetNext();
    }
    return GR_OK;
}
