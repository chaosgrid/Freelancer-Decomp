// Watchable, the head of a BaseWatcher chain, BaseWatcher, one link of that chain (the safe
// reference by which the AI and other code hold an object that may be destroyed), and
// CommReferrable, the holder of a message id prefix.
//
// Watchable's destructor and unwatch detach every watcher still pointing at the object. Watchable
// and CommReferrable are declared in common_net.h, BaseWatcher in common_goods.h.
//
// Retail: Common.dll, classes Watchable, BaseWatcher and CommReferrable.

#include "Common/Net.h"
#include "Common/INIReader.h" // INI_Reader -- CommReferrable::read_comm_ini_data
#include "Common/Goods.h" // BaseWatcher (the nodes of Watchable's chain)
#include "Common/IObjInspectImpl.h" // IObjRW, ObjRwFromWatchable (BaseWatcher::GetWatchedID)

// ===========================================================================
// Watchable
// ===========================================================================

CWatchable::CWatchable()
    : m_Head(nullptr)
{
}

CWatchable::~CWatchable()
{
    // .text:06280b30: JMP Watchable::unwatch (the count is discarded).
    Unwatch();
}

CWatchable& CWatchable::operator=(const CWatchable& other)
{
    // Retail copies a single DWORD
    m_Head = other.m_Head;
    return *this;
}

unsigned int CWatchable::Unwatch()
{
    // 0x063415e0: detaches every node and returns how many there were.
    unsigned int count = 0;
    BaseWatcher* node = m_Head;
    while (node != nullptr)
    {
        BaseWatcher* const next = node->m_Next;
        count++;
        node->m_Watched = nullptr;
        node->m_Next = nullptr;
        node = next;
    }
    m_Head = nullptr;
    return count;
}

// ===========================================================================
// CommReferrable
// ===========================================================================

CCommReferrable::CCommReferrable()
{
    // .text:06261060
    m_MsgIDPrefix.length = 0;
    m_MsgIDPrefix.data[0] = '\0';
}

CCommReferrable::CCommReferrable(const CCommReferrable& other)
{
    // .text:06261080: the whole TString<64> block-copied.
    m_MsgIDPrefix = other.m_MsgIDPrefix;
}

CCommReferrable& CCommReferrable::operator=(const CCommReferrable& other)
{
    // .text:062610a0: TString<64>::operator=(Other.m_MsgIDPrefix.Data) inlined; no self check.
    m_MsgIDPrefix = other.m_MsgIDPrefix.data;
    return *this;
}

bool CCommReferrable::ReadCommINIData(INIReader& reader)
{
    // .text:0632e7b0
    if (!reader.IsValue("msg_id_prefix"))
        return false;

    m_MsgIDPrefix = reader.GetValueString();
    return true;
}

FixedString<64> const& CCommReferrable::GetMsgIDPrefix() const
{
    // .text:0632e7a0
    return m_MsgIDPrefix;
}

bool CCommReferrable::HasVoiceInfo() const
{
    // .text:0629d860
    return m_MsgIDPrefix.length != 0;
}

// Retail's three "clear the BaseWatcher embedded at +0x14 / +0x28 / +0x8" helpers
// (FUN_062c3040 / FUN_062c5c20 / FUN_062d27b0) are called only from EH unwind funclets
// (Unwind@06394a48 .. Unwind@0639536e): they are the compiler's member destructor on the
// exception path. In the port the BaseWatcher members' own destructor (set(nullptr)) runs
// there, so those helpers have no body of their own here.

// ---------------------------------------------------------------------------
// BaseWatcher
// ---------------------------------------------------------------------------

BaseWatcher::BaseWatcher()
    : m_Watched(nullptr)
    , m_Next(nullptr)
{
}

BaseWatcher::BaseWatcher(IObjRW* target)
    : m_Watched(nullptr)
    , m_Next(nullptr)
{
    // FUN_062c2920. Target+8 is IObjRW's Watchable sub-object. Retail's redundant
    // "(Watchable*)(param_1+8) != 0" test, never false once param_1 != 0, is omitted.
    if (target != nullptr)
    {
        CWatchable* watchedObj = target;   // IObjRW -> its Watchable base (+8)
        SetPointer(watchedObj);
    }
}

BaseWatcher::BaseWatcher(CWatchable* const* src)
    : m_Watched(nullptr)
    , m_Next(nullptr)
{
    // FUN_062ed070. Dereferences Src once (no +8 adjustment, unlike the IObjRW* overload
    // above) and also treats the literal pointer value 0x8 as a sentinel alongside null.
    CWatchable* v = *src;
    if (v != nullptr && v != reinterpret_cast<CWatchable*>(8))
        SetPointer(v);
}

BaseWatcher::~BaseWatcher()
{
    Set(nullptr);
}

BaseWatcher& BaseWatcher::operator=(BaseWatcher const& other)
{
    // .text:06280ee0: a raw copy of both dwords (Watched, Next). It does not unlink from the
    // old chain or link into the new one.
    m_Watched = other.m_Watched;
    m_Next = other.m_Next;
    return *this;
}

void BaseWatcher::Set(CWatchable const* target)
{
    if (target != m_Watched)
        SetPointer(target);
}

void BaseWatcher::SetPointer(CWatchable const* target)
{
    // Retail 0xe1610: unlink `this` from its current chain, which is rooted at
    // Watched->Head (not this->Next): walk the slot that holds `this` from &Watched->Head.
    if (m_Watched != nullptr)
    {
        BaseWatcher** slot = &const_cast<CWatchable*>(m_Watched)->m_Head;
        while (*slot != this)
            slot = &(*slot)->m_Next;
        *slot = m_Next;
        m_Next = nullptr;
    }

    if (target != nullptr)
    {
        // Link into target's watcher chain
        m_Next = target->m_Head;
        const_cast<CWatchable*>(target)->m_Head = this;
    }
    m_Watched = target;
}

unsigned int BaseWatcher::GetWatchedID() const
{
    // FUN_062c2ab0, thiscall: Watched - 8 (the Watchable -> IObjRW downcast), then a tail
    // JMP to IObjInspect slot 0x20, get_id(), a plain thiscall virtual (not __stdcall).
    IObjRW* const owner = ObjRwFromWatchable(m_Watched);
    if (owner == nullptr)
        return 0;
    return owner->GetID();
}
