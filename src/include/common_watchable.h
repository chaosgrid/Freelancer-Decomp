// Watchable, the head of a chain of watchers, BaseWatcher, one link of that chain, and
// CommReferrable, the holder of a message id prefix.
//
// Implemented in Core/common_watchable.cpp.
//
// Retail: Common.dll, classes Watchable, BaseWatcher and CommReferrable.

#pragma once

#include "common_exports.h"
#include "common_reputation.h" // TString<N> (used by CommReferrable::GetMsgIdPrefix)

#include <cstddef>

class INI_Reader;       // common_ini.h

// ---------------------------------------------------------------------------
// Watchable — intrusive doubly-linked watcher list node
// Layout: single pointer at +0x00 (head of watcher chain)
// sizeof == 4
// ---------------------------------------------------------------------------

struct BaseWatcher; // defined below

struct COMMON_API Watchable
{
    BaseWatcher* Head; // +0x00 — first BaseWatcher of the chain watching this object (linked by BaseWatcher::Next)

    Watchable();
    ~Watchable();
    Watchable& operator=(const Watchable& Other);
    // 0x063415e0 ?unwatch@Watchable@@QAEIXZ: detach every watcher, return how many.
    unsigned int unwatch();
};

static_assert(sizeof(Watchable) == 0x04, "Watchable size");

// ---------------------------------------------------------------------------
// CommReferrable - holder of a voice "msg_id_prefix" (base of Archetype::Ship at +0x94 and
// of GoodInfo at +0x00). Layout: vptr +0x00, TString<64> +0x04 (sizeof 0x48; the copy ctor
// .text:06261080 copies 0x11 dwords from +4). Retail vftable ??_7CommReferrable@@6B@
// (.rdata:063993e8): HasVoiceInfo, GetMsgIdPrefix, read_comm_ini_data -- no virtual
// destructor, and retail exports no ??1 at all.
// ---------------------------------------------------------------------------

struct COMMON_API CommReferrable
{
    CommReferrable();
    CommReferrable(const CommReferrable& Other);
    CommReferrable& operator=(const CommReferrable& Other);

    // Slot 0. .text:0629d860 (ICF-folded with TractorArm::IsOn): `return MsgIdPrefix.Length != 0`.
    virtual bool HasVoiceInfo() const;

    // Slot 1. .text:0632e7a0 (`LEA EAX,[ECX+4]; RET`, ICF-folded with unrelated getters).
    virtual TString<64> const& GetMsgIdPrefix() const;

    // Slot 2. .text:0632e7b0: "msg_id_prefix" -> MsgIdPrefix; false for any other key.
    virtual bool read_comm_ini_data(INI_Reader& Reader);

    TString<64> MsgIdPrefix;    // +0x04
};

static_assert(sizeof(CommReferrable) == 0x48, "CommReferrable size");
static_assert(offsetof(CommReferrable, MsgIdPrefix) == 0x04, "CommReferrable+0x04 msg_id_prefix");

struct IObjRW;

// ---------------------------------------------------------------------------
// BaseWatcher — intrusive watcher node for Watchable objects
// ---------------------------------------------------------------------------
// Retail Common.dll exports exactly five BaseWatcher members: ??0 (default), ??1, ??4, set,
// set_pointer. Its other members below (the IObjRW* / Watchable* const* ctors, target(),
// get_watched_id()) are unexported retail code (FUN_062c2920 / FUN_062ed070 / FUN_062c2ab0) or
// inline, so the export is function-level, not class-level.
struct BaseWatcher
{
    COMMON_API BaseWatcher();
    // FUN_062c2920: watches Target's Watchable (IObjRW+8) at once. ScanList's
    // BaseWatcher[256] array uses it with a null Target; 0x062d47bb with a real one.
    explicit BaseWatcher(IObjRW* Target);
    // FUN_062ed070: zero both fields, then `Watchable* V = *Src; if (V != nullptr &&
    // V != (Watchable*)8) set_pointer(V);` (no +8 adjustment). Sole caller 0x062e8720.
    explicit BaseWatcher(Watchable* const* Src);
    COMMON_API ~BaseWatcher();
    COMMON_API BaseWatcher& operator=(BaseWatcher const& Other);

    COMMON_API void set(Watchable const* Target);
    Watchable const* target() const { return Watched; }
    // FUN_062c2ab0: 0 if nothing watched, else the watched
    // IObjRW's unique id (vtable slot +0x20, the same "GetId" slot used throughout
    // this cluster -- see CEScanner::add_obj / ScanList::add_in_range).
    unsigned int get_watched_id() const;

protected:
    COMMON_API void set_pointer(Watchable const* Target);

private:
    // Watchable::unwatch (.text:063415e0) walks the chain and clears both fields of every node.
    friend struct Watchable;

    Watchable const* Watched;   // +0x00
    BaseWatcher* Next;          // +0x04  next in watcher chain
};

static_assert(sizeof(BaseWatcher) == 0x08, "BaseWatcher sizeof 0x08 (two 4-byte pointers)");
