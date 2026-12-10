// GoodDesc and CGoodDescList, the good-item helpers, TradeResponseInfo, CGoodInfo and
// GoodInfoList, the GoodList_* entry points and the Good2Arch / Arch2Good lookups.
//
// Implemented in Archetypes/GoodList.cpp. See docs/re/common.md (goods).
//
// Retail: Common.dll, Common\GoodList.cpp.

#pragma once

#include "Exports.h"
#include "Archetype.h"
#include "MetaList.h"
#include "Watchable.h"
#include "MarshalBuffer.h"
#include "EquipDesc.h"

#include <list>
#include <map>
#include <vector>

class INIReader;
struct CGoodDescList;

// ---------------------------------------------------------------------------
// GoodDesc / CGoodDescList: trade negotiation item records, consumed by TradeResponseInfo below
// and MarshalBuffer.
//
// GoodDesc defaults to {0, -1, 1.0f, 1.0f}. GoodID is the match key when AddGoodItem combines
// two entries, and Count accumulates on combine. Price and Field0C are never seen set
// independently of each other in any caller; named conservatively.
//
// The type hierarchy: CMetaList<GoodDesc> (non-owning) <- COwnerList<GoodDesc> (frees each
// Data) <- CGoodDescList (no members of its own). All three are the templates in MetaList.h;
// Common.dll exports the GoodDesc instantiations of CMetaList and COwnerList.
// ---------------------------------------------------------------------------
struct COMMON_API GoodDesc
{
    // User-declared so that no implicit move members are generated and exported:
    // VC6 had none, and retail exports exactly the copy assignment.
    GoodDesc& operator=(GoodDesc const&) = default;

    GoodDesc() : GoodID(0), Count(-1), Price(1.0f), Field0C(1.0f) {}

    // Class-scope allocation through malloc / free.
    static void* operator new(size_t size);
    static void operator delete(void* ptr);

    unsigned GoodID;   // default 0; match key for AddGoodItem's combine check
    int Count;         // default -1; accumulated by AddGoodItem when combining
    float Price;       // default 1.0
    float Field0C;     // default 1.0; AddGoodItem stores it, PutGoodDescList marshals it; nothing reads it
};

// COwnerList<GoodDesc>::Free releases each element through GoodDesc's operator delete.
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

struct COMMON_API CGoodDescList : public COwnerList<GoodDesc>  // retail: GoodDescList
{
    // Only the COwnerList<GoodDesc> base is constructed.
    CGoodDescList();

    // m_UseHeap copied from other, then a copy of every GoodDesc of other appended.
    CGoodDescList(CGoodDescList const& other);

    // Appends a copy of every GoodDesc of other without clearing this list first, and returns
    // a const reference.
    CGoodDescList const& operator=(CGoodDescList const& other);
};

// Adds a GoodDesc{goodID, count, price, field0C} to list, merging into an existing entry with
// the same GoodID (accumulating Count) when combinable is set and a match exists. Returns 1 on
// merge, 0 on a fresh append.
// retail: add_good_item
COMMON_API int __cdecl AddGoodItem(unsigned int goodID, int count, float price, float field0C,
                                     bool combinable, CGoodDescList* list);
// Finds the entry with goodID in list and subtracts count from it (a count of -1 zeroes it
// outright); once its count reaches zero the entry is unlinked and freed. Returns -1 if not found, 1 if the entry survives with a reduced count, 0
// if it was removed.
// retail: remove_good_item
COMMON_API int __cdecl RemoveGoodItem(unsigned int goodID, int count, CGoodDescList* list);

// Finds the entry with goodID in list. The whole list is walked and every match overwrites the
// result, so this returns the last matching node / GoodDesc, as in the original. Optionally
// reports the owning node through outNode (nullptr on no match). Does not null-check list, as
// in the original.
// retail: find_good_item
COMMON_API GoodDesc* __cdecl FindGoodItem(CGoodDescList* list, unsigned int goodID,
                                            MetaNode<GoodDesc>** outNode);

// ---------------------------------------------------------------------------
// TradeResponseInfo: a network message. IServerImpl::TradeResponse unmarshals a wire buffer
// into one: the two sides of a trade (goods offered / requested).
//
// Field00, Field04 and Flag08 are marshaled; the default constructor leaves Field04
// uninitialized, as in the original. Server.dll's IServerImpl::TradeResponse copies all three
// unread into controller message 0x3f; no reader of them is known.
// ---------------------------------------------------------------------------
class COMMON_API TradeResponseInfo
{
public:
    // Field00 and Flag08 zeroed, Field04 not written, both lists default-constructed.
    TradeResponseInfo() : Field00(0), Flag08(false) {}
    // Memberwise: the three scalars, then CGoodDescList's copy constructor for each list.
    TradeResponseInfo(TradeResponseInfo const& other) = default;
    // Destroy(), then the two CGoodDescList destructors.
    ~TradeResponseInfo() { Destroy(); }

    // Destroy(), the three scalars copied, then CGoodDescList::operator= (which appends) for
    // each list. No self-assignment check.
    TradeResponseInfo& operator=(TradeResponseInfo const& other)
    {
        Destroy();
        Field00 = other.Field00;
        Field04 = other.Field04;
        Flag08 = other.Flag08;
        OfferedGoods = other.OfferedGoods;
        RequestedGoods = other.RequestedGoods;
        return *this;
    }

    // Shallow, as in the original: it only resets Field00 and Flag08 and leaves the goods lists
    // and Field04 alone.
    void Clear()  // retail: clear
    {
        Field00 = 0;
        Flag08 = false;
    }

    // COwnerList<GoodDesc>::Free() on both lists, then Clear(). Field04 is left alone.
    void Destroy()  // retail: destroy
    {
        OfferedGoods.Free();
        RequestedGoods.Free();
        Clear();
    }

    void Marshal(class MarshalBuffer* buf) const;  // retail: marshal
    void Unmarshal(class MarshalBuffer* buf);  // retail: unmarshal

    // Field00 and Field04 are marshaled and forwarded with message 0x3f, never read.
    int Field00;                   // default 0
    int Field04;                    // not set by the constructor
    bool Flag08;                   // default false
    CGoodDescList OfferedGoods;
    CGoodDescList RequestedGoods;
};

// ---------------------------------------------------------------------------
// CGoodInfo: one [Good] section of the goods file. Lookups key on ID / ArchID only.
// ---------------------------------------------------------------------------
enum GoodCategory
{
    GOOD_CATEGORY_COMMODITY = 0,
    GOOD_CATEGORY_EQUIPMENT = 1,
    GOOD_CATEGORY_SHIP_HULL = 2,
    GOOD_CATEGORY_SHIP = 3,
    GOOD_CATEGORY_UNKNOWN = 0xFFFFFFFF,
};

// Derives from CCommReferrable, as in the original, without overriding it: ReadGoodBlock's last
// fallback is its ReadCommINIData, and Server.dll's pub::TranslateGoodToMsgIDPrefix uses its
// CCommReferrable interface.
struct COMMON_API CGoodInfo : public CCommReferrable  // retail: GoodInfo
{
    CGoodInfo();
    ~CGoodInfo();

    // True when AttachmentArchetype is a non-empty string.
    // retail: has_visual_attachment
    bool HasVisualAttachment() const { return AttachmentArchetype.Value[0] != '\0'; }

    unsigned ID;                    // nickname CreateID
    unsigned Category;              // GoodCategory
    unsigned ArchID;                // equipment / hull arch
    unsigned ShipArchID;
    float Price;
    float GoodBuyPrice;
    float BadBuyPrice;
    float GoodSellPrice;
    float BadSellPrice;
    int JumpDist;                   // default 50
    bool Combinable;
    // The constructor clears each; ReadGoodBlock StringAllocs into them.
    CacheString ShopArchetype;
    CacheString ItemIcon;
    CacheString MaterialLibrary;
    CacheString HPChild;
    CacheString AttachmentArchetype;
    int IDsName;
    int IDsInfo;
    unsigned HullGoodID;
    // Filled by "addon" (no slot or anything else / "mid" / "high"). Lists in the original;
    // vectors here, as only the order of the elements matters.
    std::vector<EquipDesc> AddonLow;
    std::vector<EquipDesc> AddonMid;
    std::vector<EquipDesc> AddonHigh;
    unsigned FreeAmmoArchID;
    int FreeAmmoCount;
};

// The goods in insertion order, with one map keyed by CGoodInfo::ID and one keyed by ArchID.
class COMMON_API GoodInfoList
{
public:
    GoodInfoList();
    ~GoodInfoList();

    // Memberwise copies, as in the original: the list is copied node by node (the pointers,
    // not the CGoodInfo objects) and both maps are copied. Shallow: the copy shares the
    // CGoodInfo objects with its source.
    GoodInfoList(GoodInfoList const& other) = default;
    GoodInfoList& operator=(GoodInfoList const& other) = default;

    void Load(char const* relPath);  // retail: load
    void Destroy();  // retail: destroy

    CGoodInfo const* FindByID(unsigned id) const;  // retail: find_by_id
    // CreateID(name), then the m_ByID lookup of FindByID.
    CGoodInfo const* FindByName(char const* name) const;  // retail: find_by_name
    CGoodInfo const* FindByArchetype(unsigned archID) const;  // retail: find_by_archetype
    CGoodInfo const* FindByShipArch(unsigned archID) const;  // retail: find_by_ship_arch

    // The goods in insertion order.
    std::list<CGoodInfo*> const* GetList() const;  // retail: get_list

private:
    void ReadGoodBlock(INIReader* reader, CGoodInfo* info);  // retail: read_Good_block

    std::list<CGoodInfo*> m_Goods;
    std::map<unsigned, CGoodInfo*> m_ByID;
    std::map<unsigned, CGoodInfo*> m_ByArch;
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
