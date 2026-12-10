// The method bodies of CFXEffectArchetype. Declared in FXEffectArchetype.h.
//
// Retail: alchemy.dll.

#include "FXEffectArchetype.h"

#include "Shared.h"

#include <cstring>
#include <new>

namespace AlchemyImpl
{
    // Retail: 0x06222840
    Genresult DACOM_API CFXEffectArchetype::QueryInterface(const char* iid, void** out)
    {
        if (Iids::EqualNoNullTest(iid, Iids::g_FXEffectArchetype) || Iids::EqualNoNullTest(iid, Iids::g_DAComponent))
        {
            AddRef();
            *out = static_cast<IFxEffectArchetype*>(this);
            return GR_OK;
        }
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    // Retail: 0x06222900
    unsigned long DACOM_API CFXEffectArchetype::Release()
    {
        // The decrement saturates at 0, and the count is set back to 1 before teardown and
        // operator delete, so a reentrant AddRef/Release during teardown does not see 0.
        if (!DacomReleaseReachesZero(m_RefCount))
            return m_RefCount;
        delete this;
        return 0;
    }

    // Retail: 0x0621e670
    Genresult DACOM_API CFXEffectArchetype::ResetRecords()
    {
        m_NextID = 0;
        m_Rec16Count = 0;
        m_Rec8Count = 0;
        std::memset(m_Header16, 0, sizeof(m_Header16));
        return GR_OK;
    }

    // Retail: 0x0621e6f0
    Genresult DACOM_API CFXEffectArchetype::SetName(const char* name)
    {
        m_Name = name;
        return GR_OK;
    }

    // Retail: 0x0621e7d0
    Genresult DACOM_API CFXEffectArchetype::AddRec16(const ALERec16* rec, unsigned long* outID,
                                                      unsigned long flag)
    {
        unsigned long assigned = flag;
        if (flag != 0)
        {
            for (unsigned long index = 0; index < m_Rec16Count; ++index)
            {
                const ALERec16* stored = &m_Rec16[index];
                if (rec->d == stored->b && rec->b == stored->d && rec->c == stored->a &&
                    rec->a == stored->c)
                    return GR_GENERIC;
            }
        }

        ALERec16 stored;
        stored.a = rec->c;
        stored.b = rec->d;
        stored.c = rec->a;
        stored.d = rec->b;
        AppendRec16(stored);
        if (flag == 0)
        {
            ++m_NextID;
            assigned = m_NextID;
        }
        m_Rec16[m_Rec16Count - 1].b = assigned;

        if ((long)m_NextID <= (long)assigned)
            m_NextID = assigned;
        if (outID != nullptr)
            *outID = assigned;
        return GR_OK;
    }

    // Retail: 0x0621e890
    Genresult DACOM_API CFXEffectArchetype::RemoveRec16(unsigned long id)
    {
        unsigned long found = m_Rec16Count;
        for (unsigned long index = 0; index < m_Rec16Count; ++index)
        {
            if (m_Rec16[index].b == id)
            {
                found = index;
                break;
            }
        }
        if (found == m_Rec16Count)
            return GR_GENERIC;

        for (unsigned long index = found + 1; index < m_Rec16Count; ++index)
            m_Rec16[index - 1] = m_Rec16[index];
        m_Rec16Count -= 1;

        for (unsigned long index = 0; index < m_Rec8Count;)
        {
            if (m_Rec8[index].a != id && m_Rec8[index].b != id)
            {
                ++index;
            }
            else
            {
                for (unsigned long shiftIndex = index + 1; shiftIndex < m_Rec8Count; ++shiftIndex)
                    m_Rec8[shiftIndex - 1] = m_Rec8[shiftIndex];
                --m_Rec8Count;
            }
        }
        return GR_OK;
    }

    // Retail: 0x0621e950
    Genresult DACOM_API CFXEffectArchetype::SetRec16Parent(unsigned long id, unsigned long value)
    {
        for (unsigned long index = 0; index < m_Rec16Count; ++index)
        {
            if (m_Rec16[index].b == id)
            {
                m_Rec16[index].a = value;
                return GR_OK;
            }
        }
        return GR_GENERIC;
    }

    // Retail: 0x0621e990
    Genresult DACOM_API CFXEffectArchetype::AddRec8(const ALERec8* rec)
    {
        for (unsigned long index = 0; index < m_Rec8Count; ++index)
        {
            if (m_Rec8[index].a == rec->a && m_Rec8[index].b == rec->b)
                return GR_GENERIC;
        }
        ALERec8 stored;
        stored.a = rec->a;
        stored.b = rec->b;
        AppendRec8(stored);
        return GR_OK;
    }

    // Retail: 0x0621eb70
    Genresult DACOM_API CFXEffectArchetype::RemoveRec8(const ALERec8* rec)
    {
        unsigned long found = m_Rec8Count;
        for (unsigned long index = 0; index < m_Rec8Count; ++index)
        {
            if (m_Rec8[index].a == rec->a && m_Rec8[index].b == rec->b)
            {
                found = index;
                break;
            }
        }
        if (found == m_Rec8Count)
            return GR_GENERIC;
        for (unsigned long index = found + 1; index < m_Rec8Count; ++index)
            m_Rec8[index - 1] = m_Rec8[index];
        m_Rec8Count -= 1;
        return GR_OK;
    }

    // Retail: 0x0621ec80
    Genresult DACOM_API CFXEffectArchetype::GetRec16(unsigned long index, ALERec16* out)
    {
        const ALERec16* stored = &m_Rec16[index];
        out->d = stored->b;
        out->b = stored->d;
        out->c = stored->a;
        out->a = stored->c;
        return GR_OK;
    }

    // Retail: 0x0621ecc0
    Genresult DACOM_API CFXEffectArchetype::GetRec8(unsigned long index, ALERec8* out)
    {
        out->a = m_Rec8[index].a;
        out->b = m_Rec8[index].b;
        return GR_OK;
    }

    // Retail: 0x0621ebe0
    Genresult DACOM_API CFXEffectArchetype::GetRec16ByID(unsigned long id, ALERec16* out)
    {
        const ALERec16* stored = m_Rec16;
        const ALERec16* const end = m_Rec16Count == 0 ? stored : stored + m_Rec16Count;
        while (stored != end)
        {
            if (stored->b == id)
                break;
            ++stored;
        }
        // The record loads are unconditional, including an unchecked end cursor.
        out->d = stored->b;
        out->b = stored->d;
        out->c = stored->a;
        out->a = stored->c;
        return GR_OK;
    }

    // Retail: 0x0621ec20
    Genresult DACOM_API CFXEffectArchetype::FindRec8Index(const ALERec8* rec,
                                                           unsigned long* outIndex)
    {
        for (unsigned long index = 0; index < m_Rec8Count; ++index)
        {
            if (m_Rec8[index].a != rec->a || m_Rec8[index].b != rec->b)
                continue;
            if (outIndex != nullptr)
                *outIndex = index;
            return GR_OK;
        }
        return GR_GENERIC;
    }

    // Retail: 0x0621ecf0
    Genresult DACOM_API CFXEffectArchetype::RemapRec16FieldD(unsigned long oldID,
                                                              unsigned long newID)
    {
        for (unsigned long index = 0; index < m_Rec16Count; ++index)
        {
            if (m_Rec16[index].d == oldID)
                m_Rec16[index].d = newID;
        }
        return GR_OK;
    }

    // Retail: 0x0621ed20
    Genresult DACOM_API CFXEffectArchetype::GetHeader16(unsigned char* out16)
    {
        for (unsigned long index = 0; index < 16; index += 4)
        {
            unsigned long word;
            std::memcpy(&word, m_Header16 + index, sizeof(word));
            std::memcpy(out16 + index, &word, sizeof(word));
        }
        return GR_OK;
    }

    // Retail: 0x0621ed50
    Genresult DACOM_API CFXEffectArchetype::SetHeader16(const unsigned char* header16)
    {
        for (unsigned long index = 0; index < 16; index += 4)
        {
            unsigned long word;
            std::memcpy(&word, header16 + index, sizeof(word));
            std::memcpy(m_Header16 + index, &word, sizeof(word));
        }
        return GR_OK;
    }

    void CFXEffectArchetype::AppendRec16(const ALERec16& record)
    {
        const unsigned long position = m_Rec16Count;
        if (m_Rec16Capacity - m_Rec16Count < 1)
        {
            const unsigned long growth = m_Rec16Count > 1 ? m_Rec16Count : 1;
            const unsigned long capacity = m_Rec16Count + growth;
            const unsigned long allocationCount = (long)capacity < 0 ? 0 : capacity;
            ALERec16* next = new ALERec16[allocationCount];
            for (unsigned long index = 0; index < position; ++index)
                next[index] = m_Rec16[index];
            next[position] = record;
            for (unsigned long index = position; index < m_Rec16Count; ++index)
                next[index + 1] = m_Rec16[index];
            delete[] m_Rec16;
            m_Rec16Capacity = capacity;
            const unsigned long currentCount = m_Rec16 != nullptr ? m_Rec16Count : 0;
            m_Rec16 = next;
            m_Rec16Count = currentCount + 1;
            return;
        }
        m_Rec16[position] = record;
        ++m_Rec16Count;
    }

    void CFXEffectArchetype::AppendRec8(const ALERec8& record)
    {
        const unsigned long position = m_Rec8Count;
        if (m_Rec8Capacity - m_Rec8Count < 1)
        {
            const unsigned long growth = m_Rec8Count > 1 ? m_Rec8Count : 1;
            const unsigned long capacity = m_Rec8Count + growth;
            const unsigned long allocationCount = (long)capacity < 0 ? 0 : capacity;
            ALERec8* next = new ALERec8[allocationCount];
            for (unsigned long index = 0; index < position; ++index)
                next[index] = m_Rec8[index];
            next[position] = record;
            for (unsigned long index = position; index < m_Rec8Count; ++index)
                next[index + 1] = m_Rec8[index];
            delete[] m_Rec8;
            m_Rec8Capacity = capacity;
            const unsigned long currentCount = m_Rec8 != nullptr ? m_Rec8Count : 0;
            m_Rec8 = next;
            m_Rec8Count = currentCount + 1;
            return;
        }
        m_Rec8[position] = record;
        ++m_Rec8Count;
    }

} // namespace AlchemyImpl
