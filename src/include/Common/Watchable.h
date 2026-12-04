// Watchable, the head of a chain of watchers, BaseWatcher, one link of that chain, and
// CommReferrable, the holder of a message id prefix.
//
// Implemented in Core/Watchable.cpp.
//
// Retail: Common.dll, classes Watchable, BaseWatcher and CommReferrable.

#pragma once

#include "Exports.h"
#include "Reputation.h" // TString<N> (used by CommReferrable::GetMsgIdPrefix)

#include <cstddef>

class INIReader;       // INIReader.h

// ---------------------------------------------------------------------------
// Watchable — intrusive doubly-linked watcher list node
// Layout: single pointer at +0x00 (head of watcher chain)
// sizeof == 4
// ---------------------------------------------------------------------------

struct BaseWatcher; // defined below

struct COMMON_API CWatchable  // retail: Watchable
{
    BaseWatcher* m_Head; // +0x00 — first BaseWatcher of the chain watching this object (linked by BaseWatcher::Next)

    CWatchable();
    ~CWatchable();
    CWatchable& operator=(const CWatchable& other);
    // 0x063415e0 ?unwatch@Watchable@@QAEIXZ: detach every watcher, return how many.
    unsigned int Unwatch();  // retail: unwatch
};

static_assert(sizeof(CWatchable) == 0x04, "Watchable size");

// ---------------------------------------------------------------------------
// CommReferrable - holder of a voice "msg_id_prefix" (base of Archetype::Ship at +0x94 and
// of GoodInfo at +0x00). Layout: vptr +0x00, TString<64> +0x04 (sizeof 0x48; the copy ctor
// .text:06261080 copies 0x11 dwords from +4). Retail vftable ??_7CommReferrable@@6B@
// (.rdata:063993e8): HasVoiceInfo, GetMsgIdPrefix, read_comm_ini_data -- no virtual
// destructor, and retail exports no ??1 at all.
// ---------------------------------------------------------------------------

struct COMMON_API CCommReferrable  // retail: CommReferrable
{
    CCommReferrable();
    CCommReferrable(const CCommReferrable& other);
    CCommReferrable& operator=(const CCommReferrable& other);

    // Slot 0. .text:0629d860 (ICF-folded with TractorArm::IsOn): `return m_MsgIDPrefix.Length != 0`.
    virtual bool HasVoiceInfo() const;

    // Slot 1. .text:0632e7a0 (`LEA EAX,[ECX+4]; RET`, ICF-folded with unrelated getters).
    virtual FixedString<64> const& GetMsgIDPrefix() const;  // retail: GetMsgIdPrefix

    // Slot 2. .text:0632e7b0: "msg_id_prefix" -> m_MsgIDPrefix; false for any other key.
    virtual bool ReadCommINIData(INIReader& reader);  // retail: read_comm_ini_data

    FixedString<64> m_MsgIDPrefix;    // +0x04
};

static_assert(sizeof(CCommReferrable) == 0x48, "CCommReferrable size");
static_assert(offsetof(CCommReferrable, m_MsgIDPrefix) == 0x04, "CCommReferrable+0x04 msg_id_prefix");

struct IObjRW;

// ---------------------------------------------------------------------------
// BaseWatcher — intrusive watcher node for Watchable objects
// ---------------------------------------------------------------------------
// Retail Common.dll exports exactly five BaseWatcher members: ??0 (default), ??1, ??4, set,
// set_pointer. Its other members below (the IObjRW* / Watchable* const* ctors, target(),
// GetWatchedID()) are unexported retail code (FUN_062c2920 / FUN_062ed070 / FUN_062c2ab0) or
// inline, so the export is function-level, not class-level.
struct BaseWatcher
{
    COMMON_API BaseWatcher();
    // FUN_062c2920: watches Target's Watchable (IObjRW+8) at once. ScanList's
    // BaseWatcher[256] array uses it with a null Target; 0x062d47bb with a real one.
    explicit BaseWatcher(IObjRW* target);
    // FUN_062ed070: zero both fields, then `Watchable* V = *Src; if (V != nullptr &&
    // V != (Watchable*)8) set_pointer(V);` (no +8 adjustment). Sole caller 0x062e8720.
    explicit BaseWatcher(CWatchable* const* src);
    COMMON_API ~BaseWatcher();
    COMMON_API BaseWatcher& operator=(BaseWatcher const& other);

    COMMON_API void Set(CWatchable const* target);  // retail: set
    CWatchable const* Target() const { return m_Watched; }
    // FUN_062c2ab0: 0 if nothing watched, else the watched
    // IObjRW's unique id (vtable slot +0x20, the same "GetId" slot used throughout
    // this cluster -- see CEScanner::add_obj / ScanList::add_in_range).
    unsigned int GetWatchedID() const;

protected:
    COMMON_API void SetPointer(CWatchable const* target);  // retail: set_pointer

private:
    // Watchable::unwatch (.text:063415e0) walks the chain and clears both fields of every node.
    friend struct CWatchable;

    CWatchable const* m_Watched;   // +0x00
    BaseWatcher* m_Next;          // +0x04  next in watcher chain
};

static_assert(sizeof(BaseWatcher) == 0x08, "BaseWatcher sizeof 0x08 (two 4-byte pointers)");

// A watcher target that names an object: neither 0 nor the literal 8. Retail tests the watched
// pointer for 0, subtracts 8 (the Watchable -> IObjRW downcast) and tests again, so 8 counts
// as empty too; the same as WatchedObject(watcher) != nullptr.
inline bool IsLiveWatchable(CWatchable const* target)
{
    return target != nullptr && target != reinterpret_cast<CWatchable const*>(8);
}

inline bool IsWatcherLive(BaseWatcher const& watcher)
{
    return IsLiveWatchable(watcher.Target());
}

struct CSimple;  // SimpleWatcher's owner

// Retail's typed watcher: a BaseWatcher with no data and no vtable of its own whose Watched
// points at the Watchable that sits WatchableOffset bytes into a T. Its copy constructor
// re-derives the owner from the source and watches it again, which keeps the intrusive chain
// right when a std::vector of them reallocates (copy the element, destroy the old one):
//   FUN_062904d0 (T = IObjRW, Watchable at +8):     zero both words; W = Src.Watched;
//       W != 0 -> Owner = W - 8; Owner != 0 -> set_pointer(Owner + 8)        (.text:062904ee..0629051b)
//   FUN_06290530 (T = CSimple, Watchable at +0x9c): the same with 0x9c          (.text:0629054e..0629057f)
// Its destructor is BaseWatcher's (FUN_062b57e0 = ~BaseWatcher, then an optional free).
// Retail only ever appends to the vectors of these (FUN_062b5200 / FUN_062b54f0 insert at
// _Last) and never erases or assigns an element, so assignment is deleted rather than
// inherited from BaseWatcher's raw two-dword operator=.
template <class T, unsigned watchableOffset>
struct Watcher : public BaseWatcher
{
    Watcher()
    {
    }

    // `Object != 0 -> set_pointer(Object + WatchableOffset)`: the temporary retail builds
    // before an append (.text:062b48b4..062b48d2, 062b2541..062b2568).
    explicit Watcher(T* object)
    {
        if (object != nullptr)
            SetPointer(WatchableOf(object));
    }

    Watcher(Watcher const& other)
        : Watcher(other.Get())
    {
    }

    Watcher& operator=(Watcher const&) = delete;

    // `W = Watched; W != 0 -> W - WatchableOffset`, the owner every reader tests for null.
    T* Get() const
    {
        CWatchable const* const watched = Target();
        if (watched == nullptr)
            return nullptr;
        return reinterpret_cast<T*>(
            reinterpret_cast<char*>(const_cast<CWatchable*>(watched)) - watchableOffset);
    }

    // `EAX = Object ? Object + WatchableOffset : 0; CMP EAX,[this]; JZ; set_pointer(EAX)`.
    void Watch(T* object)
    {
        Set(object != nullptr ? WatchableOf(object) : nullptr);
    }

    static CWatchable const* WatchableOf(T* object)
    {
        return reinterpret_cast<CWatchable const*>(reinterpret_cast<char*>(object) + watchableOffset);
    }
};

using ObjRWWatcher = Watcher<IObjRW, 0x08>;
using SimpleWatcher = Watcher<CSimple, 0x9c>;

static_assert(sizeof(ObjRWWatcher) == 0x08, "TWatcher adds no data to BaseWatcher");
