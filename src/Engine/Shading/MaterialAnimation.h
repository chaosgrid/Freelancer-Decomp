// Declarations of the material animation service: animation data (CImaData), playing
// instances (CImaInstance) and the IMatAnimLibrary component that owns them.
//
// Retail: Shading.dll, MaterialAnimation.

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


    unsigned long NameCRC;
private:
    MaKeyBlock m_Keys;
    unsigned long m_RefCount;
};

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

    CImaInstance* GetNext() const { return m_Next; }
    // Appends the instance to the tick list / takes it out again.
    void LinkInstance();
    void UnlinkInstance();

private:
    CImaData* m_Data;
    float m_Time;
    unsigned long m_Frame;
    // Links of the tick list.
    CImaInstance* m_Next;
    CImaInstance* m_Prev;
    unsigned long m_RefCount;
};

class CMaterialAnimation;

// The non-delegating unknown of CMaterialAnimation. The factory writes it to
// AggregatedComponentDesc::InnerOut when Outer is set; the aggregate face is not handed out there.
class CMaterialAnimationController final : public IDAComponent
{
public:
    explicit CMaterialAnimationController(CMaterialAnimation* inOwner);

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

private:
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

    void SetOwner(CMaterialAnimation* value) { m_Owner = value; }

private:
    CMaterialAnimation* m_Owner;
};

struct CRCAnimSlot
{
    unsigned long CRC;
    CImaData* Data;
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
    Genresult DACOM_API CreateAnimationInstance(int unused, const NameKey* query, IImaInstance** outInstance) override;
    Genresult DACOM_API TickAnimationInstances(int filter, float dt) override;

    // The aggregate wiring: with an outer, the outer receives the non-delegating unknown.
    void AttachOuter(IDAComponent* outer, IDAComponent** innerOut);

private:
    // The aggregate face and the non-delegating unknown work on the library's own state.
    friend class CMatAnimAggregate;
    friend class CMaterialAnimationController;

    CMatAnimAggregate m_Aggregate;
    unsigned long m_RefCount;
    IDAComponent* m_Outer; // controlling unknown
    CMaterialAnimationController m_Controller; // non-delegating unknown
    std::vector<CRCAnimSlot> m_CRCMap;

public:
    void StoreData(unsigned long crc, CImaData* data);
};
