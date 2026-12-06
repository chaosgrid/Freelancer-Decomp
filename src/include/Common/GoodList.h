// GoodDesc and GoodDescList, the good-item helpers, TradeResponseInfo, GoodInfo and
// GoodInfoList, the GoodList_* entry points and the Good2Arch / Arch2Good lookups.
//
// Implemented in Archetypes/GoodList.cpp. See docs/re/common.md (goods).
//
// Retail: Common.dll, Common\GoodList.cpp.

#pragma once

#include "Exports.h"
#include "Archetype.h"
#include "MetaList.h" // MetaList<T>, OwnerList<T> (GoodDescList)
#include "Watchable.h" // CommReferrable (GoodInfo)
#include "MarshalBuffer.h"
#include "EquipDesc.h"

#include <list>
#include <map>
#include <vector>

class INIReader;
struct CGoodDescList;

// ---------------------------------------------------------------------------
// GoodDesc / GoodDescList — retail Common.dll GOODS batch (trade negotiation
// item records; consumed by TradeResponseInfo below and MarshalBuffer).
//
// GoodDesc is a flat 0x10-byte record (ctor 0x1bdc0, ??0GoodDesc@@QAE@XZ):
// defaults {0, -1, 1.0f, 1.0f}. Field semantics recovered from add_good_item
// (Common.dll 0xaa9d0): GoodId is the match key when combining two entries,
// Count accumulates on combine. Price/Field0C are never observed set
// independently of each other in any traced caller; named conservatively.
//
// Retail's type hierarchy: MetaList<GoodDesc> (non-owning) <- OwnerList<GoodDesc>
// (frees each Data, .text:0627ca20) <- GoodDescList (no members of its own). All
// three are the templates in MetaList.h; Common.dll exports the GoodDesc
// instantiations of MetaList and OwnerList.
// ---------------------------------------------------------------------------
// Retail size 0x10.
struct COMMON_API GoodDesc
{
    // User-declared so that no implicit move members are generated and exported:
    // VC6 had none, and retail exports exactly the copy assignment.
    GoodDesc& operator=(GoodDesc const&) = default;

    GoodDesc() : goodID(0), count(-1), price(1.0f), field0C(1.0f) {}

    // ??2/??3GoodDesc: class-scope allocation, a bare jump to msvcrt malloc/free
    // (listing 0x9d560 / 0x9d570, ICF-shared with CEquip's).
    static void* operator new(size_t size);
    static void operator delete(void* ptr);

    unsigned goodID;   // +0x00  default 0; match key for add_good_item's combine check
    int count;         // +0x04  default -1; accumulated by add_good_item when combining
    float price;       // +0x08  default 1.0
    float field0C;     // +0x0C default 1.0; add_good_item stores it, put_GoodDescList marshals it; nothing reads it
};

// OwnerList<GoodDesc>::free releases each element through ??3GoodDesc (.text:0627be93).
template <>
inline void OwnerListDeleteData<GoodDesc>(GoodDesc* data)
{
    delete data;
}

// Importing modules take both instantiations from Common.dll; inside Common the explicit
// instantiation definitions in GoodList.cpp export them (dllexport + extern is C4910).
#ifndef COMMON_EXPORTS
extern template class COMMON_API CMetaList<GoodDesc>;
extern template class COMMON_API COwnerList<GoodDesc>;
#endif

// Retail size 0x14.
struct COMMON_API CGoodDescList : public COwnerList<GoodDesc>  // retail: GoodDescList
{
    // .text:0627be30: OwnerList<GoodDesc>() inlined, then the GoodDescList vptr.
    CGoodDescList();

    // .text:0630e350: m_UseHeap copied from Other, then a copy of every GoodDesc of
    // Other appended.
    CGoodDescList(CGoodDescList const& other);

    // .text:0630e450: appends a copy of every GoodDesc of Other WITHOUT clearing this
    // list first, and returns a const reference.
    CGoodDescList const& operator=(CGoodDescList const& other);
};

// 0xaa9d0. Adds a GoodDesc{GoodId, Count, Price, Field0C} to List, merging into an
// existing entry with the same GoodId (accumulating Count) when bCombinable is set
// and a match exists. Returns 1 on merge, 0 on a fresh append.
// retail: add_good_item
COMMON_API int __cdecl AddGoodItem(unsigned int goodID, int count, float price, float field0C,
                                     bool combinable, CGoodDescList* list);
// 0xaaab0. Finds the entry with GoodId in List and subtracts Count from it (Count
// of -1 zeroes it outright); once its count reaches zero the entry is unlinked and
// freed. Returns -1 if not found, 1 if the entry survives with a reduced count, 0
// if it was removed.
// retail: remove_good_item
COMMON_API int __cdecl RemoveGoodItem(unsigned int goodID, int count, CGoodDescList* list);

// 0xaa990. Finds the entry with GoodId in List. Retail keeps overwriting its result on
// every match while walking the whole list rather than stopping at the first hit, so
// this returns the LAST matching node/GoodDesc, not the first. Optionally reports the
// owning node via OutNode (left untouched if List has no match and OutNode is null;
// set to nullptr on no match otherwise). Does not null-check List, matching retail.
// retail: find_good_item
COMMON_API GoodDesc* __cdecl FindGoodItem(CGoodDescList* list, unsigned int goodID,
                                            MetaNode<GoodDesc>** outNode);

// ---------------------------------------------------------------------------
// TradeResponseInfo — retail Common.dll GOODS batch network message
// (~0x0627bf70..0x0627c400). IServerImpl::TradeResponse (0x062c5840) unmarshals a
// wire buffer into one: the two sides of a trade (goods offered / requested).
//
// Field00/Field04/bFlag08 are marshaled (put_void x2, put_bool); the default ctor
// leaves Field04 uninitialized (retail quirk kept). Server.dll's IServerImpl::TradeResponse
// (.text:06d45840) copies all three unread into controller message 0x3f; no reader of them
// is identified.
// ---------------------------------------------------------------------------
// Retail size 0x34.
class COMMON_API TradeResponseInfo
{
public:
    // .text:0627bfe0: Field00 and bFlag08 zeroed, Field04 not written, both lists
    // default-constructed.
    TradeResponseInfo() : m_Field00(0), m_Flag08(false) {}
    // .text:0627bf70: memberwise -- the three scalars, then GoodDescList's copy
    // constructor for each list.
    TradeResponseInfo(TradeResponseInfo const& other) = default;
    // .text:0627c010: destroy() inlined, then the two GoodDescList destructors.
    ~TradeResponseInfo() { Destroy(); }

    // .text:0627c4c0: destroy() inlined, the three scalars copied, then
    // GoodDescList::operator= (which appends) for each list. No self-assignment
    // check.
    TradeResponseInfo& operator=(TradeResponseInfo const& other)
    {
        Destroy();
        m_Field00 = other.m_Field00;
        m_Field04 = other.m_Field04;
        m_Flag08 = other.m_Flag08;
        m_OfferedGoods = other.m_OfferedGoods;
        m_RequestedGoods = other.m_RequestedGoods;
        return *this;
    }

    // .text:0627c1e0 -- retail's clear() is surprisingly shallow: it only resets
    // Field00/bFlag08 and does NOT touch the goods lists or Field04.
    void Clear()  // retail: clear
    {
        m_Field00 = 0;
        m_Flag08 = false;
    }

    // .text:0627c1f0 -- OwnerList<GoodDesc>::free() on both lists (inlined), then
    // clear() (Field00 = 0, bFlag08 = 0). Field04 is left alone.
    void Destroy()  // retail: destroy
    {
        m_OfferedGoods.Free();
        m_RequestedGoods.Free();
        Clear();
    }

    void Marshal(class MarshalBuffer* buf) const;  // retail: marshal
    void Unmarshal(class MarshalBuffer* buf);  // retail: unmarshal

public:
    int GetField00() const { return m_Field00; }
    int GetField04() const { return m_Field04; }
    bool GetFlag08() const { return m_Flag08; }
    const CGoodDescList& GetOfferedGoods() const { return m_OfferedGoods; }
    const CGoodDescList& GetRequestedGoods() const { return m_RequestedGoods; }

private:
    int m_Field00;                   // +0x00 default 0; marshaled and forwarded (Server TradeResponse 06d45840, message
                                    // 0x3f), never read
    int m_Field04;                    // +0x04 not set by the ctor; marshaled and forwarded with message 0x3f, never read
    bool m_Flag08;                   // +0x08  default false
    CGoodDescList m_OfferedGoods;      // +0x0C
    CGoodDescList m_RequestedGoods;    // +0x20
};

// ---------------------------------------------------------------------------
// GoodInfo — retail operator_new(0xC0). Port is not layout-compatible (no VC6
// list<> of addons). Lookups key on Id / ArchId only.
// ---------------------------------------------------------------------------
enum GoodCategory
{
    GOOD_CATEGORY_COMMODITY = 0,
    GOOD_CATEGORY_EQUIPMENT = 1,
    GOOD_CATEGORY_SHIP_HULL = 2,
    GOOD_CATEGORY_SHIP = 3,
    GOOD_CATEGORY_UNKNOWN = 0xFFFFFFFF,
};

// Retail GoodInfo derives from CommReferrable at +0x00: the ctor (.text:0626ff6e/0627001c) stores
// CommReferrable's then GoodInfo's vptr, ??_7GoodInfo@@6B@ (.rdata:063993f8) is CommReferrable's
// three slots unchanged, read_Good_block's last fallback is its slot 2 (.text:06270d5f), and
// Server.dll pub::TranslateGoodToMsgIdPrefix calls slot 1 on the GoodInfo* (.text:06d5e068).
struct COMMON_API CGoodInfo : public CCommReferrable  // retail: GoodInfo
{
    CGoodInfo();
    ~CGoodInfo();

    // .text:06270230: true when m_AttachmentArchetype (+0x84) is a non-empty string.
    // retail: has_visual_attachment
    bool HasVisualAttachment() const { return m_AttachmentArchetype.m_Value[0] != '\0'; }

    unsigned m_ID;                    // nickname CreateID
    unsigned m_Category;              // GoodCategory
    unsigned m_ArchID;                // equipment / hull arch
    unsigned m_ShipArchID;
    float m_Price;
    float m_GoodBuyPrice;
    float m_BadBuyPrice;
    float m_GoodSellPrice;
    float m_BadSellPrice;
    int m_JumpDist;                   // default 50
    bool m_Combinable;
    // +0x74..+0x84: CacheStrings (the ctor CacheString::clear's each, 0626ff79-0626ffa2;
    // read_Good_block StringAlloc's into them).
    CacheString m_ShopArchetype;          // +0x74
    CacheString m_ItemIcon;               // +0x78
    CacheString m_MaterialLibrary;        // +0x7c
    CacheString m_HPChild;                // +0x80
    CacheString m_AttachmentArchetype;    // +0x84
    int m_IDsName;
    int m_IDsInfo;
    unsigned m_HullGoodID;                // +0x90
    // Retail +0x94 / +0xa0 / +0xac: three std::list<EquipDesc> filled by "addon" (no slot or
    // anything else / "mid" / "high"). Kept as vectors; only the order of the elements matters.
    std::vector<EquipDesc> m_AddonLow;
    std::vector<EquipDesc> m_AddonMid;
    std::vector<EquipDesc> m_AddonHigh;
    unsigned m_FreeAmmoArchID;            // +0xb8
    int m_FreeAmmoCount;                  // +0xbc
};

// Retail layout (ctor 0x06270250, destroy 0x062704a0, find_by_* 0x062711d0..0x06271300):
// +0x00 std::list<GoodInfo*> (insertion order; get_list returns `this`), +0x0c
// std::map<unsigned, GoodInfo*> keyed by GoodInfo::Id, +0x20 the same keyed by ArchId.
class COMMON_API GoodInfoList
{
public:
    GoodInfoList();
    ~GoodInfoList();

    // 0x062645e0 / 0x06264730: retail's compiler-generated memberwise copies -- the
    // std::list<GoodInfo*> is copied node by node (the pointers, not the GoodInfos) and
    // both maps are copied as trees. Shallow, exactly like retail: the copy shares the
    // GoodInfo objects with the original.
    GoodInfoList(GoodInfoList const& other) = default;
    GoodInfoList& operator=(GoodInfoList const& other) = default;

    void Load(char const* relPath);  // retail: load
    void Destroy();  // retail: destroy

    CGoodInfo const* FindByID(unsigned id) const;  // retail: find_by_id
    // 0x06271290 ?find_by_name@GoodInfoList@@QBEPBUGoodInfo@@PBD@Z: CreateID(Name), then
    // the m_ByID lookup of find_by_id.
    CGoodInfo const* FindByName(char const* name) const;  // retail: find_by_name
    CGoodInfo const* FindByArchetype(unsigned archID) const;  // retail: find_by_archetype
    CGoodInfo const* FindByShipArch(unsigned archID) const;  // retail: find_by_ship_arch

    // 0x06261260 ?get_list@GoodInfoList@@QBEPBV?$list@PAUGoodInfo@@...@std@@XZ:
    // `MOV EAX,ECX ; RET` -- the list sits at offset 0.
    std::list<CGoodInfo*> const* GetList() const;  // retail: get_list

private:
    // ?read_Good_block@GoodInfoList@@AAEXPAVINI_Reader@@PAUGoodInfo@@@Z (0x06270620).
    void ReadGoodBlock(INIReader* reader, CGoodInfo* info);  // retail: read_Good_block

    std::list<CGoodInfo*> m_Goods;             // +0x00
    std::map<unsigned, CGoodInfo*> m_ByID;     // +0x0c
    std::map<unsigned, CGoodInfo*> m_ByArch;   // +0x20
};

COMMON_API void __cdecl GoodListLoad(char const* relPath);  // retail: GoodList_load
COMMON_API void __cdecl GoodListDestroy();  // retail: GoodList_destroy
COMMON_API GoodInfoList* __cdecl GoodListGet();  // retail: GoodList_get

namespace GoodList
{
    COMMON_API CGoodInfo const* __cdecl FindByID(unsigned id);  // retail: find_by_id
    // retail: find_by_nickname
    COMMON_API CGoodInfo const* __cdecl FindByNickname(char const* name);
    // retail: find_by_archetype
    COMMON_API CGoodInfo const* __cdecl FindByArchetype(unsigned archID);
}

COMMON_API unsigned int __cdecl Good2Arch(unsigned int goodID);
COMMON_API unsigned int __cdecl Arch2Good(unsigned int archID);
COMMON_API bool __cdecl ArchIsCombinable(unsigned int archID);  // retail: arch_is_combinable
