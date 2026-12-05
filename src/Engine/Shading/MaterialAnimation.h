// Declarations of the material animation service: animation data (CImaData), playing
// instances (CImaInstance) and the IMatAnimLibrary component that owns them.
//
// Retail: Shading.dll, g_MaterialAnimation.

#pragma once

#include "ShadingInternal.h"

// Implementations of the animation interfaces declared in Shading/Shading.h.

class CImaData final : public IImaData
{
public:
    CImaData();

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

    MaKeyBlock* DACOM_API KeyBlock() override;
    void DACOM_API CRCOut(unsigned long* out) override;

    unsigned long m_NameCRC; // +4
    MaKeyBlock m_Keys;      // +8
    unsigned long m_RefCount; // +18
};

static_assert(offsetof(CImaData, m_NameCRC) == 0x04, "IMAData CRC +4");
static_assert(offsetof(CImaData, m_Keys) == 0x08, "IMAData keys +8");
static_assert(offsetof(CImaData, m_RefCount) == 0x18, "IMAData ref +18");

class CImaInstance final : public IImaInstance
{
public:
    CImaInstance();
    ~CImaInstance();

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

    void AttachData(CImaData* newData);
    MaKeyBlock* DACOM_API GetKeyBlock() override;
    void DACOM_API ResetTime() override;
    void DACOM_API Tick(float dt) override;
    unsigned char DACOM_API FillUVMatrix(float* out) override;

    CImaData* m_Data;        // +4
    float m_Time;            // +8
    unsigned long m_Frame;   // +C
    CImaInstance* m_Next;    // +10 DAT_06ed57e4 walk
    CImaInstance* m_Prev;    // +14
    unsigned long m_RefCount; // +18
};

static_assert(offsetof(CImaInstance, m_Data) == 0x04, "IMAInstance data +4");
static_assert(offsetof(CImaInstance, m_Time) == 0x08, "IMAInstance time +8");
static_assert(offsetof(CImaInstance, m_Frame) == 0x0C, "IMAInstance frame +C");
static_assert(offsetof(CImaInstance, m_Next) == 0x10, "IMAInstance next +10");
static_assert(offsetof(CImaInstance, m_Prev) == 0x14, "IMAInstance prev +14");
static_assert(offsetof(CImaInstance, m_RefCount) == 0x18, "IMAInstance ref +18");

class CMaterialAnimation;

// Retail non-delegating IUnknown at g_MaterialAnimation+0x20 (LAB_06ec8020 / PTR_LAB_06ed2b68).
// Factory writes this to AGGDESC innerOut when Outer is set — not the Aggregate face at +4.
class CMaterialAnimationController final : public IDAComponent
{
public:
    explicit CMaterialAnimationController(CMaterialAnimation* inOwner);

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

    CMaterialAnimation* m_Owner;
};

class CMatAnimAggregate final : public IAggregateComponent
{
public:
    CMatAnimAggregate();

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
    Genresult DACOM_API Initialize() override;

    CMaterialAnimation* m_Owner;
};

struct CRCAnimSlot
{
    unsigned long crc;
    CImaData* data;
};

class CMaterialAnimation final : public IMatAnimLibrary
{
public:
    CMaterialAnimation();
    ~CMaterialAnimation();

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
    void* DACOM_API LoadAnimationGroup(IFileSystem* fileSystem) override;
    Genresult DACOM_API UnloadAnimationGroup(void* arg) override;
    Genresult DACOM_API CreateAnimationInstance(int unused, void* query, IImaInstance** outInstance) override;
    Genresult DACOM_API TickAnimationInstances(int filter, float dt) override;

    CMatAnimAggregate m_Aggregate; // +4
    unsigned long m_RefCount;
    IDAComponent* m_Outer; // retail controlling unknown at +0x1C
    CMaterialAnimationController m_Controller; // retail non-delegating unknown @ +0x20
    std::vector<CRCAnimSlot> m_CRCMap;

    CImaData* FindData(unsigned long crc) const;
    void StoreData(unsigned long crc, CImaData* data);
};
