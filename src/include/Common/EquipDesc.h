// EquipDesc, EquipDescVector and EquipDescList: the description of one piece of equipment or
// cargo on an object, and the collections of them.
//
// Also the extern declarations of the exported std::list / std::vector<EquipDesc> instantiations.
// Implemented in Equipment/EquipDesc.cpp. See docs/re/common.md (goods, loadouts).
//
// Retail: Common.dll.

#pragma once

#include "Exports.h"
#include "Csys.h"
#include "Archetype.h" // CacheString
#include "WeightedVector.h" // weighted_vector<T>

#include <cstdlib>
#include <list>
#include <vector>

class INIReader;
class EquipDescList;

// ---------------------------------------------------------------------------
// EquipDesc — sizeof 0x20. ctor 0xa9ae0. Hardpoint "BAY" = internal cargo.
// ---------------------------------------------------------------------------
struct COMMON_API EquipDesc
{
    EquipDesc();
    // 06263c60 -- a plain member-by-member copy. Worth having explicitly because retail
    // exports it, and because the copy reads +0x00 as a BYTE and +0x02 as a WORD, which is
    // how we know Cached is one byte with a pad behind it rather than a short.
    EquipDesc(EquipDesc const& other);
    // 06263ca0 -- retail exports an explicit operator= too, but it's the same plain
    // member-by-member copy as the copy ctor (no owned resources here to worry about).
    EquipDesc& operator=(EquipDesc const& other) = default;

    // ?CARGO_BAY_HP_NAME@EquipDesc@@2UCacheString@@B (.data:063fcf0c): the hardpoint name
    // of the internal cargo bay. Set by the static initialiser at .text:06309bc0
    // (StringAlloc("BAY", false)); read by the ctor, make_internal, is_internal,
    // get_cargo_space_occupied and CECargo::Init.
    static CacheString const CARGO_BAY_HP_NAME;

    // 06263be0/06263c00/06263c20/06263c40 -- retail compares only the Id field for all
    // four relational operators.
    bool operator==(EquipDesc const& other) const { return m_ID == other.m_ID; }
    bool operator!=(EquipDesc const& other) const { return m_ID != other.m_ID; }
    bool operator<(EquipDesc const& other) const { return m_ID < other.m_ID; }
    bool operator>(EquipDesc const& other) const { return m_ID > other.m_ID; }

    unsigned short GetID() const;  // retail: get_id
    CacheString const& GetHardpoint() const;  // retail: get_hardpoint
    // Retail exports these by name; each is a single load or store at the offset given:
    //   ?get_arch_id@EquipDesc@@QBEIXZ    0xa9ad0 -> [this+0x04]
    //   ?is_equipped@EquipDesc@@QBE_NXZ   0x3b90  -> [this+0x0c] (byte)
    //   ?get_count@EquipDesc@@QBEHXZ      0x3bb0  -> [this+0x14]
    //   ?set_temporary@EquipDesc@@QAEX_N@Z 0x3bd0 -> [this+0x18] = arg (byte)
    //   ?get_owner@EquipDesc@@QBEHXZ      0x29e0  -> [this+0x1c]
    //   ?set_owner@EquipDesc@@QAEXH@Z     (same one-line shape)
    // Several addresses are /OPT:ICF folds; the mangled name binds each to EquipDesc.
    unsigned GetArchID() const;  // retail: get_arch_id
    unsigned char IsEquipped() const;  // retail: is_equipped
    int GetCount() const;  // retail: get_count
    void SetTemporary(bool on);  // retail: set_temporary
    int GetOwner() const;  // retail: get_owner
    void SetOwner(int newOwner);  // retail: set_owner
    void SetID(unsigned short newID);  // retail: set_id
    void SetArchID(unsigned arch);  // retail: set_arch_id
    // 0xdbad0 ?set_count@EquipDesc@@QAEXH@Z -- `MOV EAX,[ESP+4] ; MOV [ECX+0x14],EAX ;
    // RET 4`, ICF-folded onto several other one-line "[this+0x14] = arg" setters.
    // rpclocal.dll imports it for ch2 op 0x55 FLPACKET_SERVER_OBJECTCARGOUPDATE (IAT
    // .rdata:06db3084).
    void SetCount(int newCount);  // retail: set_count
    void SetHardpoint(CacheString const& hp);  // retail: set_hardpoint
    void SetEquipped(unsigned char on);  // retail: set_equipped
    float GetStatus() const;  // retail: get_status
    void SetStatus(float healthValue);  // retail: set_status
    void MakeInternal();  // retail: make_internal
    bool IsInternal() const;  // retail: is_internal
    bool GetTemporary() const;  // retail: get_temporary
    // 0xa9b90 ?get_cargo_space_occupied@EquipDesc@@QBEMXZ (Common.dll). Only counts
    // toward cargo space when the item sits in the internal cargo-bay hardpoint;
    // externally-mounted equipment (guns, shields, etc.) always returns 0. Returns double
    // (retail mangling M = float): the FILD Count * FMUL Volume product is left unrounded
    // in ST0 and freelancer.exe's callers consume it there (0x0047dd88 ftol, 0x004c1ca7
    // FSTP double).
    double GetCargoSpaceOccupied() const;  // retail: get_cargo_space_occupied

    unsigned short m_Cached;          // +0x00
    unsigned short m_ID;              // +0x02
    unsigned m_ArchID;                // +0x04
    char const* m_Hardpoint;          // +0x08  CacheString
    unsigned char m_Equipped;        // +0x0C; native raw BYTE, preserved by RPC
    float m_Health;                   // +0x10  default 1
    int m_Count;                      // +0x14  default 1
    bool m_Mission;                  // +0x18
    unsigned m_Owner;                 // +0x1C
};

static_assert(sizeof(EquipDesc) == 0x20, "EquipDesc sizeof 0x20");

// Retail Common.dll exports every member of this STL instantiation (VC6 std::list, 55
// members, imported by name by FreeLancer.exe, Server.dll and rpclocal.dll). The port
// exports the modern MSVC instantiation instead: the definition is in EquipDesc.cpp; other modules
// import it through this declaration. It must precede the first use that would implicitly
// instantiate the class, which is why it sits directly after the element type.
#ifndef COMMON_EXPORTS
extern template class COMMON_API std::list<EquipDesc>;
#endif
// Retail Common.dll exports every member of this STL instantiation (VC6 std::vector, 47
// members, imported by name by FreeLancer.exe, Server.dll and rpclocal.dll). The port
// exports the modern MSVC instantiation instead: the definition is in EquipDesc.cpp; other modules
// import it through this declaration. It must precede the first use that would implicitly
// instantiate the class, which is why it sits directly after the element type.
#ifndef COMMON_EXPORTS
extern template class COMMON_API std::vector<EquipDesc>;
#endif

// Retail VC6 vector: allocator byte + 3 pointers. Stride 0x20. Not std::vector.
// Default ctor (0x06266310, ??0EquipDescVector@@QAE@XZ) just zeroes all four dwords;
// retail's linker /OPT:ICF-folded it onto the identical weighted_vector<unsigned>
// default ctor (??0?$weighted_vector@I@@QAE@XZ) since both are "zero four dwords".
// Retail size 0x10.
struct COMMON_API EquipDescVector
{
    EquipDescVector();
    // 06263cf0 -- deep copy: allocates a buffer sized to Other's element count and copies
    // each EquipDesc by value.
    EquipDescVector(EquipDescVector const& other);

    // 0x06269110 ??1EquipDescVector@@QAE@XZ (ICF-shared with the VC6 vector dtors and
    // ??1?$weighted_vector@I@@QAE@XZ): operator delete(Begin), then Begin/End/Cap = 0.
    // The buffer always comes from ::operator new (this struct's own members, Server's
    // pub::GetLoadout, RemoteCommon's RPCServerEquipVectorFromHandle / push-back).
    ~EquipDescVector();

    // 0x06263d90 -- VC6 vector assignment: reuses the buffer when Other fits in size()
    // or capacity() (element copy, End = Begin + n), otherwise frees it and copies into
    // an exactly-sized new buffer. m_AllocPad (+0) is not copied.
    EquipDescVector& operator=(EquipDescVector const& other);

    // 0xa9e40 -- builds a vector holding a copy of every item in a List, in the
    // List's own (insertion) order.
    explicit EquipDescVector(EquipDescList const& other);

    // 0xa9be0 -- appends a copy of every element of Other after this vector's
    // existing elements (reallocating if needed).
    void Append(EquipDescVector const& other);  // retail: append

    // 0xaa0b0. When bCombinable and an existing element matches Desc's
    // m_ArchID+bMission+Owner+Hardpoint, folds Desc into it (Health-aware: a
    // full-health existing element just absorbs Desc's Count and takes Desc's
    // Health; otherwise Health/Count are summed, rolling over into "-1 count,
    // -Health 1.0" once combined Health reaches 1.0) and returns 1. Otherwise
    // appends Desc as a new element and returns 0.
    int AddEquipmentItem(EquipDesc const& desc, bool combinable);  // retail: add_equipment_item

    // 0xaa350 ?traverse_equipment_type@EquipDescVector@@QAEPAUEquipDesc@@IPBU2@@Z.
    // Linear scan for the element whose m_ArchID == Type. Pass Prev == nullptr to get
    // the first match; pass a previously-returned pointer as Prev to get the NEXT
    // match after it (retail: once the scan reaches the element == Prev, it clears
    // its internal "looking for this one" flag and keeps scanning for the next hit).
    // Returns nullptr once no further match exists.
    // retail: traverse_equipment_type
    EquipDesc* TraverseEquipmentType(unsigned type, EquipDesc const* prev);

    unsigned GetAllocPad() const { return m_AllocPad; }
    void SetAllocPad(unsigned value) { m_AllocPad = value; }
    EquipDesc* begin() const { return m_Begin; }
    EquipDesc* end() const { return m_End; }
    EquipDesc* GetCap() const { return m_Cap; }
    void SetBegin(EquipDesc* value) { m_Begin = value; }
    void SetEnd(EquipDesc* value) { m_End = value; }
    void SetCap(EquipDesc* value) { m_Cap = value; }
    // Steps the end past an element just constructed in place at end().
    void AdvanceEnd() { ++m_End; }

private:
    void EnsureCapacity(unsigned extraCount);
    void PushBack(EquipDesc const& item);

    unsigned m_AllocPad; // +0x00
    EquipDesc* m_Begin;    // +0x04
    EquipDesc* m_End;      // +0x08
    EquipDesc* m_Cap;      // +0x0C
};

// ---------------------------------------------------------------------------
// EquipDescList — retail Common.dll class, imported by freelancer.exe as a
// single client-side static singleton (freelancer.exe FUN_004c3ba0/LAB_004c3bc0
// construct/destroy it at static init; FUN_004c4170/FUN_004c4260 call
// add_equipment_item/find_equipment_item on it). Retail's container is a VC6
// std::list<EquipDesc>, and so is the port's (current-CRT std::list, not the VC6
// node layout). The list matters: element addresses never move, and callers keep
// raw EquipDesc pointers into it across inserts and erases of other elements --
// freelancer.exe NN_Trade holds its selected item (+0x428, and CTradeEquipList
// +0x58) while it adds to the same list (AddTargetItem 0x004c2380), and the trade
// rows (CTradeEquipListLine +0x24) point into it between refreshes.
// ---------------------------------------------------------------------------
// A class in retail: Common.dll exports ??0EquipDescList@@QAE@ABV0@@Z and
// ?append@EquipDescList@@QAEXABV1@@Z, Server.dll/rpclocal ?ReqCargo@IServerImpl@@UAEXABVEquipDescList@@I@Z.
class COMMON_API EquipDescList
{
public:
    EquipDescList();
    // 06263f40/06263f70 -- retail's copy ctor deep-copies its VC6 std::list<EquipDesc>
    // node-by-node. std::list<EquipDesc>'s own copy ctor does the same deep copy in
    // the same order, so the implicit memberwise copy matches; declared `= default` explicitly
    // since EquipDescList also declares a destructor.
    EquipDescList(EquipDescList const& other) = default;
    ~EquipDescList();

    // Retail exports no clear(): callers empty the list with inlined std::list code
    // (freelancer.exe FUN_004c4070, .text:004c4071-004c40ac), which is Clear() here.

    // 0xaa4d0 ?add_equipment_item@EquipDescList@@QAEHABUEquipDesc@@_N@Z. When
    // bCombinable and an existing element matches Desc's
    // m_ArchID+bMission+Owner+Hardpoint, folds Desc into it (same Health-aware
    // rule as EquipDescVector::add_equipment_item) and returns 1; otherwise
    // appends a copy of Desc verbatim (retail does NOT assign it a fresh Id
    // here -- Desc.Id is copied as-is) and returns 0. Does not touch m_NextID.
    int AddEquipmentItem(EquipDesc const& desc, bool combinable);  // retail: add_equipment_item

    // Linear search by Id; returns nullptr if not found.
    EquipDesc* FindEquipmentItem(unsigned short id);  // retail: find_equipment_item
    EquipDesc const* FindEquipmentItem(unsigned short id) const;  // retail: find_equipment_item

    // 0xaa6e0 ?find_equipment_item@EquipDescList@@Q[AB]EP[AB]UEquipDesc@@ABUCacheString@@@Z
    // (const/non-const overloads ICF-folded onto one retail body). Linear search by
    // Hardpoint identity: retail compares the node's Hardpoint pointer directly
    // against Hp.Value (CacheString values are interned), unlike add_equipment_item's
    // _stricmp match.
    EquipDesc* FindEquipmentItem(CacheString const& hp);  // retail: find_equipment_item
    EquipDesc const* FindEquipmentItem(CacheString const& hp) const;  // retail: find_equipment_item

    // 0xaa710 (non-const) / 0xaa750 (const) ?traverse_equipment_type@EquipDescList@@...
    // Same "first match, or next match after Prev" semantics as
    // EquipDescVector::traverse_equipment_type, over Items instead of a raw buffer.
    // retail: traverse_equipment_type
    EquipDesc* TraverseEquipmentType(unsigned type, EquipDesc const* prev);
    // retail: traverse_equipment_type
    EquipDesc const* TraverseEquipmentType(unsigned type, EquipDesc const* prev) const;

    // 0xaa790 ?find_matching_cargo@EquipDescList@@QBEPBUEquipDesc@@IHM@Z. Looks for
    // an existing cargo item of Type to combine into (or repair-match against):
    //  - if arch_is_combinable(Type): returns the first non-mission item of Type
    //    whose Count is already >= NeedCount, or nullptr.
    //  - otherwise: returns the non-mission, non-equipped item of Type whose Health
    //    is closest to (but not over) TargetHealth (smallest TargetHealth - Health,
    //    capped at retail's 2.0f "nothing found yet" sentinel), or nullptr.
    // retail: find_matching_cargo
    EquipDesc const* FindMatchingCargo(unsigned type, int needCount, float targetHealth) const;

    // 0xaa660 ?remove_equipment_item@EquipDescList@@QAEHGH@Z. CountToRemove == -1
    // removes the whole item; otherwise Count -= CountToRemove and Health resets
    // to a full 1.0. Returns -1 if Id isn't found, 0 if Count reached 0 (item
    // erased), 1 if the item still has Count left.
    int RemoveEquipmentItem(unsigned short id, int countToRemove);  // retail: remove_equipment_item

    // 0xaa8e0 ?get_cargo_space_occupied@EquipDescList@@QBEMXZ (Common.dll). Sum of
    // EquipDesc::get_cargo_space_occupied() over every item (retail walks its VC6
    // list inline; the port just folds over Items).
    float GetCargoSpaceOccupied() const;  // retail: get_cargo_space_occupied

    // 0xaa460 -- appends a copy of every element of Other, in Other's order.
    void Append(EquipDescList const& other);  // retail: append

    // 0xaa380 -- builds a list holding a copy of every item in a Vector, in the
    // vector's order.
    explicit EquipDescList(EquipDescVector const& other);

    // Walk the items with iterators; element pointers stay valid until that element is erased.
    std::list<EquipDesc>::iterator begin() { return m_Items.begin(); }
    std::list<EquipDesc>::const_iterator begin() const { return m_Items.begin(); }
    std::list<EquipDesc>::iterator end() { return m_Items.end(); }
    std::list<EquipDesc>::const_iterator end() const { return m_Items.end(); }
    std::list<EquipDesc> const& GetItems() const { return m_Items; }
    std::size_t Count() const { return m_Items.size(); }
    EquipDesc& Front() { return m_Items.front(); }
    EquipDesc& Back() { return m_Items.back(); }
    void Add(EquipDesc const& desc) { m_Items.push_back(desc); }
    std::list<EquipDesc>::iterator Erase(std::list<EquipDesc>::const_iterator where) { return m_Items.erase(where); }
    void Clear() { m_Items.clear(); }
    template <class Iterator>
    void Assign(Iterator first, Iterator last) { m_Items.assign(first, last); }

private:
    // Retail's only member is a VC6 std::list<EquipDesc> (0x0c bytes: allocator byte,
    // head, size -- freelancer.exe DAT_00672960/64/68). There is no id counter.
    std::list<EquipDesc> m_Items;
};
