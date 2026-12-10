// CWatchable, the head of a chain of watchers, BaseWatcher, one link of that chain, and
// CCommReferrable, the holder of a message id prefix.
//
// Implemented in Core/Watchable.cpp.
//
// Retail: Common.dll, classes Watchable, BaseWatcher and CommReferrable.

#pragma once

#include "Exports.h"
#include "Reputation.h" // FixedString<N> (used by CCommReferrable::GetMsgIDPrefix)

#include <cstddef>

class INIReader;       // INIReader.h

// ---------------------------------------------------------------------------
// CWatchable — the head of an intrusive chain of watchers
// ---------------------------------------------------------------------------

struct BaseWatcher; // defined below

struct COMMON_API CWatchable  // retail: Watchable
{
    // First BaseWatcher of the chain watching this object (linked by BaseWatcher::m_Next).
    BaseWatcher* Head;

    CWatchable();
    ~CWatchable();
    CWatchable& operator=(const CWatchable& other);
    // Detaches every watcher and returns how many there were.
    unsigned int Unwatch();  // retail: unwatch
};

static_assert(sizeof(CWatchable) == 0x04, "Watchable size");

// ---------------------------------------------------------------------------
// CCommReferrable - holder of a voice "msg_id_prefix" (a base of Archetype::Ship and of
// CGoodInfo). The virtual functions are HasVoiceInfo, GetMsgIDPrefix and ReadCommINIData; there
// is no virtual destructor, and the original exports no destructor at all.
// ---------------------------------------------------------------------------

struct COMMON_API CCommReferrable  // retail: CommReferrable
{
    CCommReferrable();
    CCommReferrable(const CCommReferrable& other);
    CCommReferrable& operator=(const CCommReferrable& other);

    // True when m_MsgIDPrefix is not empty.
    virtual bool HasVoiceInfo() const;

    virtual FixedString<64> const& GetMsgIDPrefix() const;  // retail: GetMsgIdPrefix

    // "msg_id_prefix" -> m_MsgIDPrefix; false for any other key.
    virtual bool ReadCommINIData(INIReader& reader);  // retail: read_comm_ini_data

    // Non-virtual reads of the member (GetMsgIDPrefix is the virtual one).
    FixedString<64> const& GetStoredMsgIDPrefix() const { return m_MsgIDPrefix; }
    void SetMsgIDPrefix(char const* prefix) { m_MsgIDPrefix = prefix; }

private:
    FixedString<64> m_MsgIDPrefix;
};

struct IObjRW;

// ---------------------------------------------------------------------------
// BaseWatcher — intrusive watcher node for CWatchable objects
// ---------------------------------------------------------------------------
// Common.dll exports exactly five BaseWatcher members: the default ctor, the dtor, operator=,
// Set and SetPointer. Its other members below (the IObjRW* / CWatchable* const* ctors,
// Target(), GetWatchedID()) are unexported or inline, so the export is function-level, not
// class-level.
struct BaseWatcher
{
    COMMON_API BaseWatcher();
    // Watches target's CWatchable at once. ScanList's BaseWatcher[256] array uses it with a
    // null target.
    explicit BaseWatcher(IObjRW* target);
    // Zeroes both fields, then watches *src when it names a live CWatchable (no adjustment).
    explicit BaseWatcher(CWatchable* const* src);
    COMMON_API ~BaseWatcher();
    COMMON_API BaseWatcher& operator=(BaseWatcher const& other);

    COMMON_API void Set(CWatchable const* target);  // retail: set
    CWatchable const* Target() const { return m_Watched; }
    // 0 if nothing watched, else the watched IObjRW's unique id (GetID).
    unsigned int GetWatchedID() const;

protected:
    COMMON_API void SetPointer(CWatchable const* target);  // retail: set_pointer

private:
    // CWatchable::Unwatch walks the chain and clears both fields of every node.
    friend struct CWatchable;

    CWatchable const* m_Watched;   // +0x00
    BaseWatcher* m_Next;          // +0x04  next in watcher chain
};

static_assert(sizeof(BaseWatcher) == 0x08, "BaseWatcher sizeof 0x08 (two 4-byte pointers)");

struct CSimple;  // SimpleWatcher's owner

// The typed watcher: a BaseWatcher with no data and no vtable of its own whose m_Watched
// points at the CWatchable that sits watchableOffset bytes into a T (IObjRW for ObjRWWatcher,
// CSimple for SimpleWatcher). Its copy constructor re-derives the owner
// from the source and watches it again, which keeps the intrusive chain right when a
// std::vector of them reallocates (copy the element, destroy the old one). Its destructor is
// BaseWatcher's. The original only ever appends to the vectors of these and never erases or
// assigns an element, so assignment is deleted rather than inherited from BaseWatcher's raw
// two-dword operator=.
template <class T, unsigned watchableOffset>
struct Watcher : public BaseWatcher
{
    Watcher()
    {
    }

    // `object != 0 -> SetPointer(object + watchableOffset)`: the temporary built before an
    // append.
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

    // `w = m_Watched; w != 0 -> w - watchableOffset`, the owner every reader tests for null.
    T* Get() const
    {
        CWatchable const* const watched = Target();
        if (watched == nullptr)
            return nullptr;
        return reinterpret_cast<T*>(
            reinterpret_cast<char*>(const_cast<CWatchable*>(watched)) - watchableOffset);
    }

    // Watches object's CWatchable (null for a null object); Set skips the relink when that is
    // already the watched one.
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
