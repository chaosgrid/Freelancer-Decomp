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
#include "Archetype.h"
#include "WeightedVector.h"

#include <cstdlib>
#include <list>
#include <vector>

class INIReader;
class EquipDescList;

// ---------------------------------------------------------------------------
// EquipDesc: one equipment or cargo item. The hardpoint "BAY" means internal cargo.
// ---------------------------------------------------------------------------
struct COMMON_API EquipDesc
{
    EquipDesc();
    // A plain member-by-member copy; the original exports it.
    EquipDesc(EquipDesc const& other);
    // The original exports an explicit operator= too; it is the same plain member-by-member
    // copy as the copy ctor (there are no owned resources).
    EquipDesc& operator=(EquipDesc const& other) = default;

    // The hardpoint name of the internal cargo bay, "BAY", allocated by a dynamic initialiser.
    // Read by the ctor, MakeInternal, IsInternal, GetCargoSpaceOccupied and CECargo::Init.
    static CacheString const CARGO_BAY_HP_NAME;

    // All four relational operators compare only ID.
    bool operator==(EquipDesc const& other) const { return ID == other.ID; }
    bool operator!=(EquipDesc const& other) const { return ID != other.ID; }
    bool operator<(EquipDesc const& other) const { return ID < other.ID; }
    bool operator>(EquipDesc const& other) const { return ID > other.ID; }

    unsigned short GetID() const;  // retail: get_id
    CacheString const& GetHardpoint() const;  // retail: get_hardpoint
    unsigned GetArchID() const;  // retail: get_arch_id
    unsigned char IsEquipped() const;  // retail: is_equipped
    int GetCount() const;  // retail: get_count
    void SetTemporary(bool on);  // retail: set_temporary
    int GetOwner() const;  // retail: get_owner
    void SetOwner(int newOwner);  // retail: set_owner
    void SetID(unsigned short newID);  // retail: set_id
    void SetArchID(unsigned arch);  // retail: set_arch_id
    // rpclocal.dll imports it for FLPACKET_SERVER_OBJECTCARGOUPDATE.
    void SetCount(int newCount);  // retail: set_count
    void SetHardpoint(CacheString const& hp);  // retail: set_hardpoint
    void SetEquipped(unsigned char on);  // retail: set_equipped
    float GetStatus() const;  // retail: get_status
    void SetStatus(float healthValue);  // retail: set_status
    void MakeInternal();  // retail: make_internal
    bool IsInternal() const;  // retail: is_internal
    bool GetTemporary() const;  // retail: get_temporary
    // Only counts toward cargo space when the item sits in the internal cargo-bay hardpoint;
    // externally-mounted equipment (guns, shields, etc.) always returns 0. Returns double:
    // the original declares float but returns the Count * Volume product unrounded, and
    // freelancer.exe's callers use it unrounded.
    double GetCargoSpaceOccupied() const;  // retail: get_cargo_space_occupied

    // True when `other` stacks onto this entry: same archetype, mission flag, owner and
    // hardpoint (DACOM stricmp).
    bool IsSameStack(EquipDesc const& other) const;
    // Adds `added` to this stack with the health-aware merge of the AddEquipmentItem
    // functions.
    void AddToStack(EquipDesc const& added);

    // The client's trade screens keep an entry's selection mark here.
    unsigned char Cached;          // +0x00
    unsigned short ID;              // +0x02
    unsigned ArchID;                // +0x04
    CacheString Hardpoint;          // +0x08
    unsigned char Equipped;        // +0x0C; native raw BYTE, preserved by RPC
    float Health;                   // +0x10  default 1
    int Count;                      // +0x14  default 1
    bool Mission;                  // +0x18
    unsigned Owner;                 // +0x1C
};

static_assert(sizeof(EquipDesc) == 0x20, "EquipDesc sizeof 0x20");

// The original Common.dll exports every member of this STL instantiation (std::list, 55
// members, imported by name by FreeLancer.exe, Server.dll and rpclocal.dll). Here the current
// instantiation is exported instead: the definition is in EquipDesc.cpp; other modules
// import it through this declaration. It must precede the first use that would implicitly
// instantiate the class, which is why it sits directly after the element type.
#ifndef COMMON_EXPORTS
extern template class COMMON_API std::list<EquipDesc>;
#endif
// The original Common.dll exports every member of this STL instantiation (std::vector, 47
// members, imported by name by FreeLancer.exe, Server.dll and rpclocal.dll). Here the current
// instantiation is exported instead: the definition is in EquipDesc.cpp; other modules
// import it through this declaration. It must precede the first use that would implicitly
// instantiate the class, which is why it sits directly after the element type.
#ifndef COMMON_EXPORTS
extern template class COMMON_API std::vector<EquipDesc>;
#endif

// A vector of EquipDesc in the original's layout: an allocator byte and three pointers,
// stride 0x20. Not std::vector. The default ctor zeroes all four fields.
struct COMMON_API EquipDescVector
{
    EquipDescVector();
    // Deep copy: allocates a buffer sized to other's element count and copies each EquipDesc
    // by value.
    EquipDescVector(EquipDescVector const& other);

    // operator delete(Begin), then Begin/End/Cap = 0. The buffer always comes from
    // ::operator new (this struct's own members, Server's pub::GetLoadout, RemoteCommon's
    // RPCServerEquipVectorFromHandle and push-back).
    ~EquipDescVector();

    // Reuses the buffer when other fits in size() or capacity() (element copy, End = Begin +
    // n), otherwise frees it and copies into an exactly-sized new buffer. AllocPad is not
    // copied.
    EquipDescVector& operator=(EquipDescVector const& other);

    // Builds a vector holding a copy of every item in a list, in the list's own (insertion)
    // order.
    explicit EquipDescVector(EquipDescList const& other);

    // Appends a copy of every element of other after this vector's existing elements
    // (reallocating if needed).
    void Append(EquipDescVector const& other);  // retail: append

    // When combinable and an existing element matches desc's ArchID, Mission, Owner and
    // Hardpoint, merges desc into it (EquipDesc::AddToStack) and returns 1. Otherwise appends
    // desc as a new element and returns 0.
    int AddEquipmentItem(EquipDesc const& desc, bool combinable);  // retail: add_equipment_item

    // Linear scan for the element whose ArchID == type. Pass prev == nullptr to get the first
    // match; pass a previously returned pointer as prev to get the next match after it.
    // Returns nullptr once no further match exists.
    // retail: traverse_equipment_type
    EquipDesc* TraverseEquipmentType(unsigned type, EquipDesc const* prev);

    EquipDesc* begin() const { return Begin; }

private:
    void EnsureCapacity(unsigned extraCount);
    void PushBack(EquipDesc const& item);

public:
    unsigned AllocPad;
    EquipDesc* Begin;
    EquipDesc* End;
    EquipDesc* Cap;
};

// ---------------------------------------------------------------------------
// EquipDescList: a Common.dll class that freelancer.exe uses as a single client-side static
// instance, which it adds to and searches. The container is a std::list<EquipDesc>, as in the
// original. The list matters: element addresses never move, and callers keep raw EquipDesc
// pointers into it across inserts and erases of other elements. freelancer.exe's trade screen
// holds its selected item while it adds to the same list, and the trade rows point into it
// between refreshes.
// ---------------------------------------------------------------------------
class COMMON_API EquipDescList
{
public:
    EquipDescList();
    // The original's copy ctor deep-copies its list node by node. std::list<EquipDesc>'s own
    // copy ctor does the same deep copy in the same order, so the implicit memberwise copy
    // matches; declared `= default` explicitly since EquipDescList also declares a destructor.
    EquipDescList(EquipDescList const& other) = default;
    ~EquipDescList();

    // The original exports no clear(): callers empty the list with inline list code, which is
    // Clear() here.

    // When combinable and an existing element matches desc's ArchID, Mission, Owner and
    // Hardpoint, merges desc into it (the same health-aware rule as
    // EquipDescVector::AddEquipmentItem) and returns 1; otherwise appends a copy of desc as it
    // is (desc.ID is kept, no fresh ID is assigned) and returns 0.
    int AddEquipmentItem(EquipDesc const& desc, bool combinable);  // retail: add_equipment_item

    // Linear search by ID; returns nullptr if not found.
    EquipDesc* FindEquipmentItem(unsigned short id);  // retail: find_equipment_item
    EquipDesc const* FindEquipmentItem(unsigned short id) const;  // retail: find_equipment_item

    // Both overloads share one body. Linear search by Hardpoint identity: compares the item's
    // Hardpoint pointer directly against hp.Value (CacheString values are interned), unlike
    // AddEquipmentItem's stricmp match.
    EquipDesc* FindEquipmentItem(CacheString const& hp);  // retail: find_equipment_item
    EquipDesc const* FindEquipmentItem(CacheString const& hp) const;  // retail: find_equipment_item

    // Same "first match, or next match after prev" semantics as
    // EquipDescVector::TraverseEquipmentType, over m_Items instead of a raw buffer.
    // retail: traverse_equipment_type
    EquipDesc* TraverseEquipmentType(unsigned type, EquipDesc const* prev);
    // retail: traverse_equipment_type
    EquipDesc const* TraverseEquipmentType(unsigned type, EquipDesc const* prev) const;

    // Looks for an existing cargo item of type to combine into (or repair-match against):
    //  - if ArchIsCombinable(type): returns the first non-mission item of type whose Count is
    //    already >= needCount, or nullptr.
    //  - otherwise: returns the non-mission, non-equipped item of type with the smallest
    //    targetHealth - Health (the search starts from 2.0, the "nothing found yet" value),
    //    or nullptr.
    // retail: find_matching_cargo
    EquipDesc const* FindMatchingCargo(unsigned type, int needCount, float targetHealth) const;

    // countToRemove == -1 removes the whole item; otherwise Count -= countToRemove and Health
    // resets to a full 1.0. Returns -1 if id isn't found, 0 if Count reached 0 (item erased),
    // 1 if the item still has Count left.
    int RemoveEquipmentItem(unsigned short id, int countToRemove);  // retail: remove_equipment_item

    // The sum of EquipDesc::GetCargoSpaceOccupied() over every item.
    float GetCargoSpaceOccupied() const;  // retail: get_cargo_space_occupied

    // Appends a copy of every element of other, in other's order.
    void Append(EquipDescList const& other);  // retail: append

    // Builds a list holding a copy of every item in a vector, in the vector's order.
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
    // The only member, as in the original (whose list is an allocator byte, a head and a size).
    // There is no id counter.
    std::list<EquipDesc> m_Items;
};
