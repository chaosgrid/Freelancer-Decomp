// Declarations of the new-character database of Common.dll, NewChar::Database, and the umbrella
// over common_rtcslider.h and common_pubstategraph.h.
//
// Linked into freelancer.exe; not MSVCP60 STL. See docs/re/common.md (NewChar, RtcSlider,
// m_StateGraph).
//
// Retail: Common.dll, NewChar::Database.

#pragma once

#include "common_exports.h"

// Common.dll NewChar::Database + RtcSlider + pub::m_StateGraph (state_graph.db).
// Linked into freelancer.exe. Not a Common.dll project. Not MSVCP60 STL.
// See docs/re/common.md (NewChar, RtcSlider, m_StateGraph).

#include "common_id.h"

#include <map>
#include <set>
#include <string>
#include <vector>

class INIReader;

// ---------------------------------------------------------------------------
// NewChar::Database — DAT_064012e0, TheDB = &object.
// DataConfig vcall +0x38 (slot 14) = Load; shutdown vcall +0x14 (slot 5) = Shutdown.
// Retail vtable is 15 thiscall slots; this port is not layout-compatible.
//
// Retail ctor is FUN_06313890 (stamps PTR_LAB_063a37bc, inits all 4
// collections empty). Retail dtor is FUN_06313c80 (it also re-stamps the vptr):
// frees every node of Extras (this+0x40), Pilots (this+0x2c), Packages (this+0x18)
// then Factions (this+0x4) with Shutdown's erase helpers (FUN_06318070 /
// FUN_06317bd0 / FUN_06317730 + FUN_06391d5a per node). The port's
// `~Database() { Shutdown(); }` uses STL container clears instead.
//
// The tree at this+0x04 is the faction tree and this+0x2c the pilot tree. From
// Common.dll's Load (.text:063149d0):
//   [Faction] (.text:06314a40) -> CALL [EDX+0x18] (.text:06314d42, slot 6) and
//             CALL [EAX+0x24] (.text:06314c3c, slot 9, the home-base table)
//   [Package] (.text:06314d8d) -> CALL [EAX+0x1c] (.text:06314fb2, slot 7)
//   [Pilot]   (.text:06314fd8) -> CALL [EDX+0x20] (.text:0631543c, slot 8)
// and slot 6 LAB_06314100 inserts into `LEA ESI,[EDI+0x4]`, slot 8
// LAB_063144c0 into `LEA ESI,[EDI+0x2c]`. The finds agree: slot 0
// LAB_06313e10 reads EDI+0x4, slot 2 LAB_06313eb0 reads EDI+0x2c; so do the
// removes (slot 10 LAB_06314850: EDI+0x4, slot 12 FUN_06314910: EDI+0x2c).
// Server.dll's FUN_06d4b790 agrees: slot 0 gets the request's faction id, slot 2
// its pilot id.
//
// Retail slots 0-3 (vcall +0x00../+0x0c, LAB_06313e10/e60/eb0/f00) are
// FindFaction/FindPackage/FindPilot/FindExtra respectively -- identical
// std::_Tree find-via-comparator (FUN_062fcfb0) shape, one per collection
// offset (this+0x4/0x18/0x2c/0x40).
//
// Retail slot 4 (vcall +0x10, LAB_06313f50) is ForEachFaction below. It is a
// classic in-order (ascending NicknameId) walk of the tree at this+0x04 --
// `MOV EAX,[ECX+0x8]` is that tree's head -- invoking callback(NicknameId,
// &Faction, Context) per node and stopping early if the callback returns
// false in AL. The byte at [node+0x8+0x61] it tests is the tree's nil/header
// marker (the ctor sets it to 1 on the header node; the node allocators
// FUN_06319370 / FUN_06319120 / FUN_063195e0 zero it), used only to find the
// in-order successor. Caller: freelancer.exe 0x005aaebc with callback
// LAB_005aaee0, which reads only its context argument and grows a caller-owned
// array -- the multiplayer new-character faction picker. std::map iterates in the
// same ascending key order.
//
// Retail slots 6-13 (vcall +0x18.. +0x34, LAB_06314100.. FUN_06314970) are a
// uniform Insert/Remove pair per collection, confirmed by reading each one
// against the raw disasm:
//   slot 6  +0x18 LAB_06314100  Insert Faction (record @ this+0x04)
//   slot 7  +0x1c LAB_06314280  Insert Package (record @ this+0x18)
//   slot 8  +0x20 LAB_063144c0  Insert Pilot   (record @ this+0x2c)
//   slot 9  +0x24 LAB_063146c0  Insert 4th     (record @ this+0x40)
//   slot 10 +0x28 LAB_06314850  Remove Faction (erases by key, shares the
//   slot 11 +0x2c FUN_063148b0  Remove Package  std::_Tree erase helper also
//   slot 12 +0x30 FUN_06314910  Remove Pilot    used by Shutdown's own loop)
//   slot 13 +0x34 FUN_06314970  Remove 4th
// All four collections are MSVCP60 std::_Tree (red-black tree / std::map),
// not VC6 std::list -- confirmed by the shared node-erase helper
// (FUN_06317c90 for the 4th collection) doing classic RB-tree rotation with
// a node "color" byte at +0x25, and by Shutdown (LAB_06313fd0) walking all
// four collections through the same erase-in-a-loop pattern.
//
// The 4th collection (this+0x40, LAB_063146c0 / FUN_06314970) is the home-base
// table: every [Faction] `base = X` inserts {CreateID(X), X} through slot 9
// (.text:06314ba8 .. 06314c3c); Shutdown clears it after Factions. Its record,
// read off LAB_063146c0, is `{ ID_String Key; std::basic_string<char> Value; }` --
// the node constructor (FUN_06316330) default-inits the key via
// `ID_String::clear` (see common_id.h: ID_String is Common's own 4-byte
// nickname-id wrapper, sizeof 4), the comparator FUN_062fcfb0 does a plain
// unsigned dword compare, and the insert path inlines std::basic_string::
// assign to copy Value. So Key follows the exact same CreateID()-style
// nickname-id convention as Pilots/Packages/Factions. Insert fails (first
// wins) on a duplicate key, matching the other three collections and this
// port's ReadPilot/ReadPackage/ReadFaction semantics.
//
// NewChar::TheDB (DAT_063ed464) has no call-through xrefs in Common.dll; its
// Server.dll caller is FUN_06d4b790, the CreateNewCharacter handler (builds NewCharacter.fl /
// MPNewCharacter.fl from a template, logs "LOG: Create character on account
// ..."). It Finds all 4 collections (Pilot/Package/this 4th one/Faction) from
// four consecutive dword ids in a request struct as an OR-gate before
// proceeding, then fills template placeholders %%Faction%%/%%Package%%/
// %%Base_Costume%%/%%Comm_Costume%%/%%Voice%%/%%Money%%/%%Home_System%%/
// %%Home_Base%%/%%Name%%. Load() fills the collection from every [Faction]
// `base` ({CreateID(base), base}); FindExtra returns that stored record and
// Server.dll writes its string as %%Home_Base%% (.text:06d4be80-06d4be8b).
// ---------------------------------------------------------------------------
// The [Pilot] record, 0x64 bytes in retail. Layout read off Common.dll's Load
// (.text:06314ff1..06315082: the local at [ESP+0x40] -- ID_String::clear on +0x00, string ctors
// on +0x04 / +0x24 / +0x44 / +0x54, the vector at +0x14 zeroed inline, a vector ctor on +0x34)
// and the slot 8 insert LAB_063144c0 (copies +0x00, assigns +0x04, vector operator= on +0x14,
// assigns +0x24, FUN_06315b90 on +0x34, assigns +0x44 / +0x54). The nickname is not stored.
// Server.dll's FUN_06d4b790 reads +0x08 / +0x28 / +0x48 (the three strings' pointers).
struct NewCharPilot
{
    unsigned nicknameID;                // +0x00 "nickname" -> CreateID (.text:063150c2)
    std::string body;                   // +0x04 "body"
    std::vector<std::string> bodyAnims; // +0x14 "body.anim", every parameter
    std::string comm;                   // +0x24 "comm"
    std::vector<std::string> commAnims; // +0x34 "comm.anim", every parameter
    std::string voice;                  // +0x44 "voice"
    std::string thumb;                  // +0x54 "thumb"
};

// The [Package] record, 0x30 bytes in retail. Layout read off Common.dll's Load
// (.text:06314da6..06314df3: the local at [ESP+0xa4] -- ID_String::clear on +0x00, string ctors
// on +0x0c / +0x1c; +0x04 / +0x08 / +0x2c are not initialised) and the slot 7 insert
// LAB_06314280 (copies +0x00 / +0x04 / +0x08, assigns +0x0c / +0x1c, copies +0x2c). The
// nickname is not stored. Server.dll's FUN_06d4b790 reads +0x10 / +0x20 (the strings'
// pointers) and +0x2c.
struct NewCharPackage
{
    unsigned nicknameID; // +0x00 "nickname" -> CreateID (.text:06314e2a)
    int stridName;       // +0x04 "strid_name", ftol(get_value_float(0))
    int stridDesc;       // +0x08 "strid_desc", ftol(get_value_float(0))
    std::string ship;    // +0x0c "ship"
    std::string loadout; // +0x1c "loadout"
    int money;           // +0x2c "money", ftol(get_value_float(0))
};

// The fourth tree's record (slot 9 LAB_063146c0): {+0x00 id, +0x04 std::string}. Load builds one
// for every [Faction] "base" (.text:06314ba8..06314c3c).
struct NewCharExtra
{
    unsigned id;       // +0x00 CreateID(base)
    std::string value; // +0x04 the base nickname
};

// The [Faction] record, 0x50 bytes in retail. Layout read off Common.dll's Load
// (.text:06314a59..06314d42: the local at [ESP+0xf4] -- ID_String::clear on +0x00, a
// basic_string ctor on +0x04, FUN_063159e0 (set ctor) on +0x14 / +0x28 / +0x3c) and the
// slot 6 insert LAB_06314100 (copies +0x00, assigns the string at +0x04, then the three
// trees at +0x14 / +0x28 / +0x3c). freelancer.exe copies the same 0x50-byte record into
// CLoginMgr+0x1d8 (LAB_005aaee0 / FUN_005af120) and reads the first key of each tree
// (0x0056aaa7..0x0056aae3); Server.dll's FUN_06d4b790 reads repGroup (+0x08, the string's
// pointer) for %%Faction%%.
struct NewCharFaction
{
    unsigned nicknameID;          // +0x00 "nickname" -> CreateID (.text:06314b1e)
    std::string repGroup;         // +0x04 "rep_group" (.text:06314b5e assign)
    std::set<unsigned> bases;     // +0x14 "base" -> CreateID, FUN_063167e0 insert (.text:06314c5b)
    std::set<unsigned> packages;  // +0x28 "package" -> CreateID (.text:06314d19 via 0x06314cc1)
    std::set<unsigned> pilots;    // +0x3c "pilot" -> CreateID (.text:06314d19 via 0x06314d12)
};

namespace NewChar
{
    // -----------------------------------------------------------------------
    // Retail's IDatabase is pure-abstract with sixteen virtuals, in retail slot order:
    //   - the interface vftable PTR_LAB_063a3804 (063a3804..063a3840) is sixteen
    //     _purecall (LAB_06391fb0) entries;
    //   - the concrete vftable PTR_LAB_063a37bc (063a37bc..063a37f8) has sixteen
    //     matching slots (063a37fc is padding, 063a3800 the interface's COL);
    //   - RTTI: COL 063aa0d4 -> ".?AVIDatabase@NewChar@@" (063ed468); the
    //     implementation is ".?AVDatabase@NewChar@@" (063ed488).
    //
    // No virtual destructor: slot 0 is FindFaction. The sole instance is the static
    // singleton (retail .data:064012e0), never deleted through the interface.
    // -----------------------------------------------------------------------
    class IDatabase
    {
    public:
        virtual NewCharFaction const* FindFaction(unsigned nicknameID) const = 0;  // slot 0,  vcall +0x00
        virtual NewCharPackage const* FindPackage(unsigned nicknameID) const = 0;  // slot 1,  vcall +0x04
        virtual NewCharPilot const* FindPilot(unsigned nicknameID) const = 0;      // slot 2,  vcall +0x08
        virtual NewCharExtra const* FindExtra(unsigned id) const = 0;              // slot 3,  vcall +0x0c
        virtual bool ForEachFaction(bool(__cdecl* callback)(unsigned, NewCharFaction const*, void*),
                                    void* context) const = 0;                       // slot 4,  vcall +0x10
        virtual void Shutdown() = 0;                                                // slot 5,  vcall +0x14
        // Slots 6..9 take a finished record by pointer (RET 4) and answer true when it was
        // inserted, false when its key is already there (first wins). Load parses each INI
        // section inline and hands the record over through the vtable.
        virtual bool InsertFaction(NewCharFaction const& faction) = 0;             // slot 6,  vcall +0x18
        virtual bool InsertPackage(NewCharPackage const& package) = 0;             // slot 7,  vcall +0x1c
        virtual bool InsertPilot(NewCharPilot const& pilot) = 0;                   // slot 8,  vcall +0x20
        virtual bool InsertExtra(NewCharExtra const& extra) = 0;                   // slot 9,  vcall +0x24
        virtual bool RemoveFaction(unsigned nicknameID) = 0;                        // slot 10, vcall +0x28
        virtual bool RemovePackage(unsigned nicknameID) = 0;                        // slot 11, vcall +0x2c
        virtual bool RemovePilot(unsigned nicknameID) = 0;                          // slot 12, vcall +0x30
        virtual bool RemoveExtra(unsigned id) = 0;                                  // slot 13, vcall +0x34
        virtual bool Load(char const* path) = 0;                                    // slot 14, vcall +0x38

        // Slot 15 (vcall +0x3c) -- a REAL slot, not the trailing-COL artifact:
        // 063a37f8 holds a live code pointer and the padding/COL only begins at
        // 063a37fc/063a3800. Its implementation address 0x0629ba10 carries the
        // symbol CEShield::GetEquipDesc only through ICF: the body is
        // `XOR AL,AL ; RET 0x4`, folded into ~14 unrelated vtables. It is
        // __thiscall, takes 4 bytes of argument and returns false.
        // TODO: identify slot 15's meaning from a caller outside Common.dll.
        virtual bool Slot15(void* arg) = 0;                                         // slot 15, vcall +0x3c
    };

    // Not exported: retail Common.dll exports none of Database's members or its vftable,
    // only the ?TheDB@NewChar@@3PAVIDatabase@1@A pointer below. Other modules reach it
    // through IDatabase.
    class CDatabase : public IDatabase  // retail: Database
    {
    public:
        CDatabase();
        ~CDatabase();

        CDatabase(CDatabase const&) = delete;
        CDatabase& operator=(CDatabase const&) = delete;

        bool Load(char const* path) override;
        void Shutdown() override;

        bool Slot15(void* arg) override;

        NewCharFaction const* FindFaction(unsigned nicknameID) const override;
        NewCharPackage const* FindPackage(unsigned nicknameID) const override;
        NewCharPilot const* FindPilot(unsigned nicknameID) const override;

        // Retail slot 4 (vcall +0x10, LAB_06313f50): walk Factions in ascending
        // NicknameId order, invoking Callback(NicknameId, &Faction, Context) per
        // entry and stopping early if Callback returns false (see the Database
        // comment above). Returns true if the walk completed; retail's callers
        // ignore it.
        bool ForEachFaction(bool(__cdecl* callback)(unsigned, NewCharFaction const*, void*), void* context) const override;

        // Retail slot 10/11/12 (vcall +0x28/+0x2c/+0x30, LAB_06314850 /
        // FUN_063148b0 / FUN_06314910): per-key erase on Factions/Packages/
        // Pilots, same find-then-erase-by-key shape as RemoveExtra below.
        bool RemoveFaction(unsigned nicknameID) override;
        bool RemovePackage(unsigned nicknameID) override;
        bool RemovePilot(unsigned nicknameID) override;

        // Retail slot 9 (vcall +0x24, LAB_063146c0) / slot 13 (vcall +0x34,
        // FUN_06314970): the home-base table at retail this+0x40, filled by
        // Load from every [Faction] "base".
        bool InsertExtra(NewCharExtra const& extra) override;
        bool RemoveExtra(unsigned id) override;
        // LAB_06313f00 returns the whole stored record (node+0x10); Server.dll reads its
        // string (+0x08 = the string's pointer) as %%Home_Base%%.
        NewCharExtra const* FindExtra(unsigned id) const override;

        // Retail slots 6/7/8 (vcall +0x18/+0x1c/+0x20, LAB_06314100 /
        // LAB_06314280 / LAB_063144c0): the Faction / Package / Pilot inserts of a
        // finished record -- find by the +0 key, false when present, else a new
        // node with every member copied, true. Load() (slot 14) is their only
        // in-module caller.
        bool InsertFaction(NewCharFaction const& faction) override;
        bool InsertPackage(NewCharPackage const& package) override;
        bool InsertPilot(NewCharPilot const& pilot) override;

    private:
        std::map<unsigned, NewCharPilot> m_Pilots;
        std::map<unsigned, NewCharPackage> m_Packages;
        std::map<unsigned, NewCharFaction> m_Factions;
        std::map<unsigned, NewCharExtra> m_Extras;
    };

    // ?TheDB@NewChar@@3PAVIDatabase@1@A
    COMMON_API extern IDatabase* g_TheDB;  // retail: TheDB
}

#include "common_rtcslider.h"
#include "common_pubstategraph.h"
