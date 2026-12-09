// CFXEffectArchetype, the effect archetype component (IFxEffectArchetype): the stored node
// records and association pairs from which an effect is instantiated.
//
// Retail: alchemy.dll.

#pragma once

#include "AlchemyInternal.h"

#include <cstring>
#include <string>

namespace AlchemyImpl
{
    class CFXEffectArchetype final : public IFxEffectArchetype
    {
    public:
        CFXEffectArchetype()
            : m_RefCount(1), m_NextID(0), m_Rec16(nullptr), m_Rec16Count(0), m_Rec16Capacity(0),
              m_Rec8(nullptr), m_Rec8Count(0), m_Rec8Capacity(0)
        {
            std::memset(m_Header16, 0, sizeof(m_Header16));
        }

        ~CFXEffectArchetype()
        {
            delete[] m_Rec8;
            m_Rec8 = nullptr;
            m_Rec8Count = 0;
            m_Rec8Capacity = 0;
            delete[] m_Rec16;
            m_Rec16 = nullptr;
            m_Rec16Count = 0;
            m_Rec16Capacity = 0;
        }

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override { return ++m_RefCount; }
        unsigned long DACOM_API Release() override;

        Genresult DACOM_API ResetRecords() override;
        Genresult DACOM_API SetName(const char* name) override;
        const char* DACOM_API GetName() override { return m_Name.c_str(); }

        Genresult DACOM_API AddRec16(const ALERec16* rec, unsigned long* outID,
                                     unsigned long flag) override;
        Genresult DACOM_API RemoveRec16(unsigned long id) override;
        Genresult DACOM_API SetRec16Parent(unsigned long id, unsigned long value) override;
        Genresult DACOM_API AddRec8(const ALERec8* rec) override;
        Genresult DACOM_API RemoveRec8(const ALERec8* rec) override;

        unsigned long DACOM_API GetRec16Count() override { return m_Rec16Count; }
        unsigned long DACOM_API GetRec8Count() override { return m_Rec8Count; }

        Genresult DACOM_API GetRec16(unsigned long index, ALERec16* out) override;
        Genresult DACOM_API GetRec8(unsigned long index, ALERec8* out) override;
        Genresult DACOM_API GetRec16ByID(unsigned long id, ALERec16* out) override;
        Genresult DACOM_API FindRec8Index(const ALERec8* rec, unsigned long* outIndex) override;
        Genresult DACOM_API RemapRec16FieldD(unsigned long oldID, unsigned long newID) override;
        Genresult DACOM_API GetHeader16(unsigned char* out16) override;
        Genresult DACOM_API SetHeader16(const unsigned char* header16) override;

        Genresult DACOM_API Initialize(ComponentDesc* /*Desc*/) override
        {
            ResetRecords();
            return GR_OK;
        }

    private:
        void AppendRec16(const ALERec16& record);
        void AppendRec8(const ALERec8& record);

        unsigned long m_RefCount;
        std::string m_Name;
        unsigned char m_Header16[16];
        unsigned long m_NextID;
        ALERec16* m_Rec16;
        unsigned long m_Rec16Count;
        unsigned long m_Rec16Capacity;
        ALERec8* m_Rec8;
        unsigned long m_Rec8Count;
        unsigned long m_Rec8Capacity;
    };

} // namespace AlchemyImpl
