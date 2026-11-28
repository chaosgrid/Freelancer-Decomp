// GoodDesc and GoodDescList, the good-item helpers, TradeResponseInfo, GoodInfo and
// GoodInfoList, the GoodList_* entry points and the Good2Arch / Arch2Good lookups.
//
// Implemented in Archetypes/common_goodinfo.cpp. See docs/re/common.md (goods).
//
// Retail: Common.dll, Common\GoodList.cpp.

#pragma once

#include "common_exports.h"
#include "common_archetype.h"
#include "common_metalist.h" // MetaList<T>, OwnerList<T> (GoodDescList)
#include "common_watchable.h" // CommReferrable (GoodInfo)
#include "common_marshalbuffer.h"
#include "common_equipdesc.h"

#include <list>
#include <map>
#include <vector>

class INI_Reader;
struct GoodDescList;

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
// three are the templates in common_metalist.h; Common.dll exports the GoodDesc
// instantiations of MetaList and OwnerList.
// ---------------------------------------------------------------------------
struct COMMON_API GoodDesc
{
    // User-declared so that no implicit move members are generated and exported:
    // VC6 had none, and retail exports exactly the copy assignment.
    GoodDesc& operator=(GoodDesc const&) = default;

    GoodDesc() : GoodId(0), Count(-1), Price(1.0f), Field0C(1.0f) {}

    // ??2/??3GoodDesc: class-scope allocation, a bare jump to msvcrt malloc/free
    // (listing 0x9d560 / 0x9d570, ICF-shared with CEquip's).
    static void* operator new(size_t Size);
    static void operator delete(void* Ptr);

    unsigned GoodId;   // +0x00  default 0; match key for add_good_item's combine check
    int Count;         // +0x04  default -1; accumulated by add_good_item when combining
    float Price;       // +0x08  default 1.0
    float Field0C;     // +0x0C default 1.0; add_good_item stores it, put_GoodDescList marshals it; nothing reads it
};

static_assert(sizeof(GoodDesc) == 0x10, "GoodDesc sizeof 0x10");

// OwnerList<GoodDesc>::free releases each element through ??3GoodDesc (.text:0627be93).
template <>
inline void OwnerListDeleteData<GoodDesc>(GoodDesc* Data)
{
    delete Data;
}

// Importing modules take both instantiations from Common.dll; inside Common the explicit
// instantiation definitions in common_goodinfo.cpp export them (dllexport + extern is C4910).
#ifndef COMMON_EXPORTS
extern template class COMMON_API MetaList<GoodDesc>;
extern template class COMMON_API OwnerList<GoodDesc>;
#endif

struct COMMON_API GoodDescList : public OwnerList<GoodDesc>
{
    // .text:0627be30: OwnerList<GoodDesc>() inlined, then the GoodDescList vptr.
    GoodDescList();

    // .text:0630e350: bUseHeap copied from Other, then a copy of every GoodDesc of
    // Other appended.
    GoodDescList(GoodDescList const& Other);

    // .text:0630e450: appends a copy of every GoodDesc of Other WITHOUT clearing this
    // list first, and returns a const reference.
    GoodDescList const& operator=(GoodDescList const& Other);
};

// 0xaa9d0. Adds a GoodDesc{GoodId, Count, Price, Field0C} to List, merging into an
// existing entry with the same GoodId (accumulating Count) when bCombinable is set
// and a match exists. Returns 1 on merge, 0 on a fresh append.
COMMON_API int __cdecl add_good_item(unsigned int GoodId, int Count, float Price, float Field0C,
                                     bool bCombinable, GoodDescList* List);
// 0xaaab0. Finds the entry with GoodId in List and subtracts Count from it (Count
// of -1 zeroes it outright); once its count reaches zero the entry is unlinked and
// freed. Returns -1 if not found, 1 if the entry survives with a reduced count, 0
// if it was removed.
COMMON_API int __cdecl remove_good_item(unsigned int GoodId, int Count, GoodDescList* List);

// 0xaa990. Finds the entry with GoodId in List. Retail keeps overwriting its result on
// every match while walking the whole list rather than stopping at the first hit, so
// this returns the LAST matching node/GoodDesc, not the first. Optionally reports the
// owning node via OutNode (left untouched if List has no match and OutNode is null;
// set to nullptr on no match otherwise). Does not null-check List, matching retail.
COMMON_API GoodDesc* __cdecl find_good_item(GoodDescList* List, unsigned int GoodId,
                                            MetaNode<GoodDesc>** OutNode);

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
class COMMON_API TradeResponseInfo
{
public:
    // .text:0627bfe0: Field00 and bFlag08 zeroed, Field04 not written, both lists
    // default-constructed.
    TradeResponseInfo() : Field00(0), bFlag08(false) {}
    // .text:0627bf70: memberwise -- the three scalars, then GoodDescList's copy
    // constructor for each list.
    TradeResponseInfo(TradeResponseInfo const& Other) = default;
    // .text:0627c010: destroy() inlined, then the two GoodDescList destructors.
    ~TradeResponseInfo() { destroy(); }

    // .text:0627c4c0: destroy() inlined, the three scalars copied, then
    // GoodDescList::operator= (which appends) for each list. No self-assignment
    // check.
    TradeResponseInfo& operator=(TradeResponseInfo const& Other)
    {
        destroy();
        Field00 = Other.Field00;
        Field04 = Other.Field04;
        bFlag08 = Other.bFlag08;
        OfferedGoods = Other.OfferedGoods;
        RequestedGoods = Other.RequestedGoods;
        return *this;
    }

    // .text:0627c1e0 -- retail's clear() is surprisingly shallow: it only resets
    // Field00/bFlag08 and does NOT touch the goods lists or Field04.
    void clear()
    {
        Field00 = 0;
        bFlag08 = false;
    }

    // .text:0627c1f0 -- OwnerList<GoodDesc>::free() on both lists (inlined), then
    // clear() (Field00 = 0, bFlag08 = 0). Field04 is left alone.
    void destroy()
    {
        OfferedGoods.free();
        RequestedGoods.free();
        clear();
    }

    void marshal(class MarshalBuffer* Buf) const;
    void unmarshal(class MarshalBuffer* Buf);

    int Field00;                    // +0x00 default 0; marshaled and forwarded (Server TradeResponse 06d45840, message
                                    // 0x3f), never read
    int Field04;                    // +0x04 not set by the ctor; marshaled and forwarded with message 0x3f, never read
    bool bFlag08;                   // +0x08  default false
    GoodDescList OfferedGoods;      // +0x0C
    GoodDescList RequestedGoods;    // +0x20
};

static_assert(sizeof(GoodDescList) == 0x14, "GoodDescList sizeof 0x14");
static_assert(sizeof(TradeResponseInfo) == 0x34, "TradeResponseInfo sizeof 0x34 (retail layout)");

// ---------------------------------------------------------------------------
// GoodInfo — retail operator_new(0xC0). Port is not layout-compatible (no VC6
// list<> of addons). Lookups key on Id / ArchId only.
// ---------------------------------------------------------------------------
enum EGoodCategory
{
    GoodCategoryCommodity = 0,
    GoodCategoryEquipment = 1,
    GoodCategoryShipHull = 2,
    GoodCategoryShip = 3,
    GoodCategoryUnknown = 0xFFFFFFFF,
};

// Retail GoodInfo derives from CommReferrable at +0x00: the ctor (.text:0626ff6e/0627001c) stores
// CommReferrable's then GoodInfo's vptr, ??_7GoodInfo@@6B@ (.rdata:063993f8) is CommReferrable's
// three slots unchanged, read_Good_block's last fallback is its slot 2 (.text:06270d5f), and
// Server.dll pub::TranslateGoodToMsgIdPrefix calls slot 1 on the GoodInfo* (.text:06d5e068).
struct COMMON_API GoodInfo : public CommReferrable
{
    GoodInfo();
    ~GoodInfo();

    // .text:06270230: true when AttachmentArchetype (+0x84) is a non-empty string.
    bool has_visual_attachment() const { return AttachmentArchetype.Value[0] != '\0'; }

    unsigned Id;                    // nickname CreateID
    unsigned Category;              // EGoodCategory
    unsigned ArchId;                // equipment / hull arch
    unsigned ShipArchId;
    float Price;
    float GoodBuyPrice;
    float BadBuyPrice;
    float GoodSellPrice;
    float BadSellPrice;
    int JumpDist;                   // default 50
    bool bCombinable;
    // +0x74..+0x84: CacheStrings (the ctor CacheString::clear's each, 0626ff79-0626ffa2;
    // read_Good_block StringAlloc's into them).
    CacheString ShopArchetype;          // +0x74
    CacheString ItemIcon;               // +0x78
    CacheString MaterialLibrary;        // +0x7c
    CacheString HpChild;                // +0x80
    CacheString AttachmentArchetype;    // +0x84
    int IdsName;
    int IdsInfo;
    unsigned HullGoodId;                // +0x90
    // Retail +0x94 / +0xa0 / +0xac: three std::list<EquipDesc> filled by "addon" (no slot or
    // anything else / "mid" / "high"). Kept as vectors; only the order of the elements matters.
    std::vector<EquipDesc> AddonLow;
    std::vector<EquipDesc> AddonMid;
    std::vector<EquipDesc> AddonHigh;
    unsigned FreeAmmoArchId;            // +0xb8
    int FreeAmmoCount;                  // +0xbc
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
    GoodInfoList(GoodInfoList const& Other) = default;
    GoodInfoList& operator=(GoodInfoList const& Other) = default;

    void load(char const* RelPath);
    void destroy();

    GoodInfo const* find_by_id(unsigned Id) const;
    // 0x06271290 ?find_by_name@GoodInfoList@@QBEPBUGoodInfo@@PBD@Z: CreateID(Name), then
    // the ById lookup of find_by_id.
    GoodInfo const* find_by_name(char const* Name) const;
    GoodInfo const* find_by_archetype(unsigned ArchId) const;
    GoodInfo const* find_by_ship_arch(unsigned ArchId) const;

    // 0x06261260 ?get_list@GoodInfoList@@QBEPBV?$list@PAUGoodInfo@@...@std@@XZ:
    // `MOV EAX,ECX ; RET` -- the list sits at offset 0.
    std::list<GoodInfo*> const* get_list() const;

private:
    // ?read_Good_block@GoodInfoList@@AAEXPAVINI_Reader@@PAUGoodInfo@@@Z (0x06270620).
    void read_Good_block(INI_Reader* Reader, GoodInfo* Info);

    std::list<GoodInfo*> Goods;             // +0x00
    std::map<unsigned, GoodInfo*> ById;     // +0x0c
    std::map<unsigned, GoodInfo*> ByArch;   // +0x20
};

COMMON_API void __cdecl GoodList_load(char const* RelPath);
COMMON_API void __cdecl GoodList_destroy();
COMMON_API GoodInfoList* __cdecl GoodList_get();

namespace GoodList
{
    COMMON_API GoodInfo const* __cdecl find_by_id(unsigned Id);
    COMMON_API GoodInfo const* __cdecl find_by_nickname(char const* Name);
    COMMON_API GoodInfo const* __cdecl find_by_archetype(unsigned ArchId);
}

COMMON_API unsigned int __cdecl Good2Arch(unsigned int GoodId);
COMMON_API unsigned int __cdecl Arch2Good(unsigned int ArchId);
COMMON_API bool __cdecl arch_is_combinable(unsigned int ArchId);
