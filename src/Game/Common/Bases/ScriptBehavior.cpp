// ScriptBehavior: the description of a base character's script behavior, with its copy,
// clear, destroy, init, marshal and unmarshal.
//
// It holds the ids, strings and dialogue and offer settings of one character behavior record
// (pub::GF::CharacterBehaviorCreate); it is not one of the AI behaviors. The class is declared
// in IObjInspectImpl.h.
//
// Retail: Common.dll, class ScriptBehavior.

#include "Common/IObjInspectImpl.h"
#include "Common/ScriptBehavior.h"
#include "Common/CmnMisc.h" // malloc_strcpy / malloc_strfree -- ScriptBehavior string slots

#include <cstring>

// ============================================================================
// ScriptBehavior
// ============================================================================

// The string slots (StringArray[i] / StringArray2[i]) own _strdup / MarshalBuffer::get_string
// heap copies that malloc_strfree releases. Only the first IdArrayCount entries of StringArray
// are ever freed (destroy, dtor, operator=, init all loop `i < [this+0x118]`), while all 32
// StringArray2 entries are freed unconditionally. Neither count is clamped to 32 in retail; the
// port clamps them in unmarshal, the only reader of peer data, and every other producer keeps
// them <= 32.

// .text:0632dcb0. The FmtStr members are zero-constructed inline, then clear() -- which only
// zeroes, never frees, so the uninitialised string slots are never touched.
ScriptBehavior::ScriptBehavior()
{
    Clear();
}

// .text:0632d760. A plain memberwise copy: the pointer arrays are block-copied, so the copy
// shares the source's strings; only the FmtStr members are deep-copied. Destroying both would
// free the shared strings twice -- retail's own hazard; no retail consumer calls this overload
// (Server.dll and freelancer.exe import only the default ctor, ordinal 417).
ScriptBehavior::ScriptBehavior(ScriptBehavior const& other)
    : m_NameFmtStr(other.m_NameFmtStr)
    , m_DescFmtStr(other.m_DescFmtStr)
{
    m_BehaviorID = other.m_BehaviorID;
    m_LocationID = other.m_LocationID;
    m_ApplySpatial = other.m_ApplySpatial;
    m_Autoplay = other.m_Autoplay;
    m_GenericScript = other.m_GenericScript;
    m_RelocateLocationID = other.m_RelocateLocationID;
    m_StartRoomLocationID = other.m_StartRoomLocationID;
    m_BindSingleCharacter = other.m_BindSingleCharacter;
    for (int i = 0; i < 32; ++i)
    {
        m_IDArray[i] = other.m_IDArray[i];
    }
    for (int i = 0; i < 32; ++i)
    {
        m_StringArray[i] = other.m_StringArray[i];
    }
    m_IDArrayCount = other.m_IDArrayCount;
    for (int i = 0; i < 32; ++i)
    {
        m_StringArray2[i] = other.m_StringArray2[i];
    }
    for (int i = 0; i < 32; ++i)
    {
        m_StringArray2Dword[i] = other.m_StringArray2Dword[i];
    }
    m_StringArray2Count = other.m_StringArray2Count;
    m_DialogType = other.m_DialogType;
    m_OfferID = other.m_OfferID;
    m_OfferKind = other.m_OfferKind;
    m_RTCID = other.m_RTCID;
}

// .text:0632ddb0. destroy() inlined, then the compiler-generated ~FmtStr member destructors.
ScriptBehavior::~ScriptBehavior()
{
    Destroy();
}

// .text:0632e370. No self-assignment test: retail releases its own strings and FmtStr first
// (destroy() inlined) and then copies from Other.
ScriptBehavior& ScriptBehavior::operator=(ScriptBehavior const& other)
{
    Destroy();
    m_BehaviorID = other.m_BehaviorID;
    m_LocationID = other.m_LocationID;
    m_ApplySpatial = other.m_ApplySpatial;
    m_Autoplay = other.m_Autoplay;
    m_GenericScript = other.m_GenericScript;
    m_RelocateLocationID = other.m_RelocateLocationID;
    m_StartRoomLocationID = other.m_StartRoomLocationID;
    m_BindSingleCharacter = other.m_BindSingleCharacter;

    m_IDArrayCount = other.m_IDArrayCount;
    for (int i = 0; i < m_IDArrayCount; ++i)
    {
        m_IDArray[i] = other.m_IDArray[i];
        MallocStrcpy(&m_StringArray[i], other.m_StringArray[i]);
    }

    m_StringArray2Count = other.m_StringArray2Count;
    for (int i = 0; i < m_StringArray2Count; ++i)
    {
        MallocStrcpy(&m_StringArray2[i], other.m_StringArray2[i]);
        m_StringArray2Dword[i] = other.m_StringArray2Dword[i];
    }

    m_DialogType = other.m_DialogType;
    m_OfferID = other.m_OfferID;
    m_OfferKind = other.m_OfferKind;
    m_NameFmtStr = other.m_NameFmtStr;
    m_DescFmtStr = other.m_DescFmtStr;
    m_RTCID = other.m_RTCID;
    return *this;
}

// .text:0632de70. Resets every field without releasing anything: the string slots are only
// overwritten with 0, so a behaviour that still owns strings leaks them -- retail's contract,
// and what makes clear() safe to run from the default ctor on uninitialised slots. The FmtStr
// members are destroyed and then their 0x18 bytes zeroed.
void ScriptBehavior::Clear()
{
    m_ApplySpatial = 1;
    m_GenericScript = 1;
    m_BindSingleCharacter = 1;
    m_BehaviorID = -1;
    m_LocationID = 0;
    m_Autoplay = 0;
    m_RelocateLocationID = 0;
    m_StartRoomLocationID = 0;
    for (int i = 0; i < 32; ++i)
    {
        m_IDArray[i] = 0;
        m_StringArray[i] = nullptr;
    }
    m_IDArrayCount = 0;
    for (int i = 0; i < 32; ++i)
    {
        m_StringArray2[i] = nullptr;
        m_StringArray2Dword[i] = 0;
    }
    m_StringArray2Count = 0;
    m_DialogType = 0;
    m_OfferID = 0;
    m_OfferKind = 0;
    m_NameFmtStr.Destroy();
    memset(&m_NameFmtStr, 0, sizeof(m_NameFmtStr));
    m_DescFmtStr.Destroy();
    memset(&m_DescFmtStr, 0, sizeof(m_DescFmtStr));
    m_RTCID = 0;
}

// .text:0632df20. Releases the owned strings and the FmtStr contents; counts and the other
// fields are left as they are.
void ScriptBehavior::Destroy()
{
    for (int i = 0; i < m_IDArrayCount; ++i)
    {
        MallocStrfree(&m_StringArray[i]);
    }
    for (int i = 0; i < 32; ++i)
    {
        MallocStrfree(&m_StringArray2[i]);
    }
    m_NameFmtStr.Destroy();
    m_DescFmtStr.Destroy();
}

unsigned long ScriptBehavior::GetKey() const
{
    // .text:06261d90 (export 2848, ICF-folded with a dozen trivial getters): the dword at
    // +0x00, BehaviorId.
    return (unsigned long)m_BehaviorID;
}

// .text:0632e530. Starts with destroy() inlined (StringArray freed for i < the old
// IdArrayCount) -- no clear(), no zeroing -- then copies the description. malloc_strcpy
// stores a null slot for a null source.
void ScriptBehavior::Init(CharacterBehaviorDescription const& desc)
{
    Destroy();
    m_BehaviorID = -1;
    m_LocationID = (unsigned)desc.locationID;
    m_ApplySpatial = desc.applySpatial;
    m_Autoplay = desc.autoplay;
    m_GenericScript = desc.genericScript;
    m_RelocateLocationID = desc.relocateLocationID;
    m_StartRoomLocationID = desc.startRoomLocationID;
    m_BindSingleCharacter = desc.bindSingleCharacter;

    m_IDArrayCount = desc.idArrayCount;
    for (int i = 0; i < m_IDArrayCount; ++i)
    {
        m_IDArray[i] = desc.idArray[i];
        MallocStrcpy(&m_StringArray[i], desc.stringArray[i]);
    }

    m_StringArray2Count = desc.stringArray2Count;
    for (int i = 0; i < m_StringArray2Count; ++i)
    {
        MallocStrcpy(&m_StringArray2[i], desc.stringArray2[i]);
        m_StringArray2Dword[i] = desc.stringArray2Dword[i];
    }

    m_DialogType = desc.dialogType;
    m_OfferID = desc.offerID;
    m_OfferKind = desc.offerKind;
    m_NameFmtStr = desc.nameFmtStr;
    m_DescFmtStr = desc.descFmtStr;
    m_RTCID = desc.rtcID;
}

// .text:0632df90. Field order on the wire as retail; put_bool normalises to 0/1 itself.
void ScriptBehavior::Marshal(MarshalBuffer* buf) const
{
    buf->PutVoid(&m_BehaviorID, 4);
    buf->PutVoid(&m_LocationID, 4);
    buf->PutBool(m_ApplySpatial != 0);
    buf->PutBool(m_Autoplay != 0);
    buf->PutBool(m_GenericScript != 0);
    buf->PutVoid(&m_RelocateLocationID, 4);
    buf->PutVoid(&m_StartRoomLocationID, 4);
    buf->PutBool(m_BindSingleCharacter != 0);
    buf->PutVoid(&m_IDArrayCount, 4);
    for (int i = 0; i < m_IDArrayCount; ++i)
    {
        buf->PutVoid(&m_IDArray[i], 4);
        buf->PutString(m_StringArray[i]);
    }
    buf->PutVoid(&m_StringArray2Count, 4);
    for (int i = 0; i < m_StringArray2Count; ++i)
    {
        buf->PutString(m_StringArray2[i]);
        buf->PutVoid(&m_StringArray2Dword[i], 4);
    }
    buf->PutVoid(&m_DialogType, 4);
    buf->PutVoid(&m_OfferID, 4);
    buf->PutVoid(&m_OfferKind, 4);
    buf->PutFmtStr(m_NameFmtStr);
    buf->PutFmtStr(m_DescFmtStr);
    buf->PutVoid(&m_RTCID, 4);
}

// .text:0632e160. No clear(): every field is overwritten in place (string slots
// that still owned a string leak, as in retail). Each dword is read through one scratch slot
// (retail reuses its `param_1` stack cell), so when get_void has too few bytes left and
// writes nothing, the field receives the slot's previous content (initially the
// MarshalBuffer pointer itself). Deviation: the trailing +0x25c dword goes through a
// never-initialised stack cell in retail; the port starts it at 0 (differs only on a
// truncated buffer).
void ScriptBehavior::Unmarshal(MarshalBuffer* buf)
{
    unsigned int scratch = (unsigned int)reinterpret_cast<uintptr_t>(buf);

    buf->GetVoid(&scratch, 4);
    m_BehaviorID = (int)scratch;
    buf->GetVoid(&scratch, 4);
    m_LocationID = scratch;
    m_ApplySpatial = buf->GetBool();
    m_Autoplay = buf->GetBool();
    m_GenericScript = buf->GetBool();
    buf->GetVoid(&scratch, 4);
    m_RelocateLocationID = scratch;
    buf->GetVoid(&scratch, 4);
    m_StartRoomLocationID = scratch;
    m_BindSingleCharacter = buf->GetBool();
    buf->GetVoid(&scratch, 4);
    m_IDArrayCount = (int)scratch;
    // Retail reads IdArrayCount entries into the 32-entry arrays and re-reads the bound from the
    // object each pass (0632e23f), so the 33rd string pointer lands on the count. The port reads
    // at most 32.
    if (m_IDArrayCount > 32)
        m_IDArrayCount = 32;
    for (int i = 0; i < m_IDArrayCount; ++i)
    {
        buf->GetVoid(&scratch, 4);
        m_IDArray[i] = scratch;
        m_StringArray[i] = buf->GetString();
    }
    buf->GetVoid(&scratch, 4);
    m_StringArray2Count = (int)scratch;
    // The same for the second pair (0632e28f): StringArray2Dword[32] is the count itself.
    if (m_StringArray2Count > 32)
        m_StringArray2Count = 32;
    for (int i = 0; i < m_StringArray2Count; ++i)
    {
        m_StringArray2[i] = buf->GetString();
        buf->GetVoid(&scratch, 4);
        m_StringArray2Dword[i] = scratch;
    }
    buf->GetVoid(&scratch, 4);
    m_DialogType = scratch;
    buf->GetVoid(&scratch, 4);
    m_OfferID = scratch;
    buf->GetVoid(&scratch, 4);
    m_OfferKind = scratch;
    m_NameFmtStr = buf->GetFmtStr();
    m_DescFmtStr = buf->GetFmtStr();
    unsigned int trailingScratch = 0;
    buf->GetVoid(&trailingScratch, 4);
    m_RTCID = trailingScratch;
}
