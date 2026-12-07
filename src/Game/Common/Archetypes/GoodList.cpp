// The goods list: GoodDesc and GoodDescList, GoodInfo and GoodInfoList, and the Good2Arch /
// Arch2Good lookups.
//
// Also the good-item helpers (add / remove / find), TradeResponseInfo, the GoodList_* entry
// points, and the exported OwnerList<CargoDesc>, MetaList<GoodDesc> and OwnerList<GoodDesc>
// instantiations. g_GoodInfoList is dynamically initialised: this file follows EquipDesc.cpp,
// Constants.cpp and Loadout.cpp in static-initialisation order.
//
// Retail: Common.dll, Common\GoodList.cpp.

#include "Common/EquipmentArchetype.h"
#include "Common/GoodList.h"
#include "GoodsInternal.h" // PATH_CHARS
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"   // GetFileSysPath
#include "Server/Pub.h" // OWNERLIST_CARGODESC_EXPORTS
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "DACOM/CallDacomStricmp.h"

#include <cstdlib>
#include <cstring>
#include <list>
#include <map>
#include <new>
#include <vector>

using CmnGoods::PATH_CHARS;

// Helpers local to this file.
namespace
{
    const char g_GoodListSource[] = "E:\\FL\\Scratch\\Source\\Common\\GoodList.cpp";

    // Set by read_Good_block when it stops at a nickname already in the list; read by load.
    bool g_GoodBlockDuplicate = false;
} // namespace

// ---------------------------------------------------------------------------
// GoodDesc / GoodDescList. GoodDescList is
// OwnerList<GoodDesc> plus retail's own copy members; the list operations are
// the MetaList<T> / OwnerList<T> templates (MetaList.h).
// ---------------------------------------------------------------------------

// ??2GoodDesc (0x9d560): JMP msvcrt!malloc.
void* GoodDesc::operator new(size_t size)
{
    return malloc(size);
}

// ??3GoodDesc (0x9d570): JMP msvcrt!free.
void GoodDesc::operator delete(void* ptr)
{
    free(ptr);
}

// .text:0627be30
CGoodDescList::CGoodDescList()
    : COwnerList<GoodDesc>()
{
}

// .text:0630e350: OwnerList<GoodDesc>() (m_UseHeap = 0), then m_UseHeap taken from
// Other, then operator='s append loop inlined.
CGoodDescList::CGoodDescList(CGoodDescList const& other)
    : COwnerList<GoodDesc>()
{
    m_UseHeap = other.m_UseHeap;
    *this = other;
}

// .text:0630e450: walks Other forward and appends a default-constructed GoodDesc
// overwritten with each source element. This list is not cleared first, there is
// no self-assignment check, and m_UseHeap is left alone.
CGoodDescList const& CGoodDescList::operator=(CGoodDescList const& other)
{
    MetaNode<GoodDesc>* node = nullptr;
    while (other.Traverse(node, true))
    {
        GoodDesc* copy = new GoodDesc;
        *copy = *node->Data;
        Append(copy);
    }
    return *this;
}

// 0xaa9d0. The walk keeps the LAST element whose GoodId matches; with bCombinable it is
// combined into and 1 returned, otherwise a new GoodDesc is appended and 0 returned. No null
// check on List.
COMMON_API int __cdecl AddGoodItem(unsigned int goodID, int count, float price, float field0C,
                                     bool combinable, CGoodDescList* list)
{
    GoodDesc* found = nullptr;
    MetaNode<GoodDesc>* node = nullptr;
    while (list->Traverse(node, true))
    {
        if (node->Data->GoodID == goodID)
            found = node->Data;
    }

    if (found != nullptr && combinable == true)
    {
        found->Count += count;
        return 1;
    }

    GoodDesc* item = new GoodDesc;
    item->GoodID = goodID;
    item->Count = count;
    item->Price = price;
    item->Field0C = field0C;
    list->Append(item);
    return 0;
}

// 0xaaab0. The walk keeps the LAST node whose GoodId matches; none -> -1. Count -1 zeroes the
// element. A non-zero result returns 1; at zero the element and its node are removed and 0
// returned. No null check on List.
COMMON_API int __cdecl RemoveGoodItem(unsigned int goodID, int count, CGoodDescList* list)
{
    GoodDesc* found = nullptr;
    MetaNode<GoodDesc>* foundNode = nullptr;
    MetaNode<GoodDesc>* node = nullptr;
    while (list->Traverse(node, true))
    {
        if (node->Data->GoodID == goodID)
        {
            found = node->Data;
            foundNode = node;
        }
    }
    if (found == nullptr)
        return -1;

    if (count == -1)
        found->Count = 0;
    else
        found->Count -= count;

    if (found->Count != 0)
        return 1;

    delete foundNode->Data;
    foundNode->Data = nullptr;
    list->Remove(foundNode);
    return 0;
}

// 0xaa990. Returns the LAST node/GoodDesc with a matching GoodId, not the first. No null check
// on List.
COMMON_API GoodDesc* __cdecl FindGoodItem(CGoodDescList* list, unsigned int goodID,
                                            MetaNode<GoodDesc>** outNode)
{
    MetaNode<GoodDesc>* found = nullptr;
    GoodDesc* result = nullptr;
    MetaNode<GoodDesc>* node = nullptr;
    while (list->Traverse(node, true))
    {
        if (node->Data->GoodID == goodID)
        {
            result = node->Data;
            found = node;
        }
    }
    if (outNode != nullptr)
        *outNode = found;
    return result;
}

// ---------------------------------------------------------------------------
// TradeResponseInfo -- a network message.
// ---------------------------------------------------------------------------

// 0x1c2b0
void TradeResponseInfo::Marshal(MarshalBuffer* buf) const
{
    buf->PutInt(m_Field00);
    buf->PutInt(m_Field04);
    buf->PutBool(m_Flag08);
    buf->PutGoodDescList(m_OfferedGoods);
    buf->PutGoodDescList(m_RequestedGoods);
}

// 0x1c310
void TradeResponseInfo::Unmarshal(MarshalBuffer* buf)
{
    m_Field00 = buf->GetInt();
    m_Field04 = buf->GetInt();
    m_Flag08 = buf->GetBool();
    m_OfferedGoods = buf->GetGoodDescList();
    m_RequestedGoods = buf->GetGoodDescList();
}
// ---------------------------------------------------------------------------
// GoodInfo / GoodList
// ---------------------------------------------------------------------------

// Variables local to this file.
namespace
{
    GoodInfoList g_GoodInfoList;
} // namespace

CGoodInfo::CGoodInfo()
    : CCommReferrable()
    , ID(CreateID(nullptr))
    , Category(GOOD_CATEGORY_UNKNOWN)
    , ArchID(0)
    , ShipArchID(0)
    , Price(0.0f)
    , GoodBuyPrice(0.0f)
    , BadBuyPrice(0.0f)
    , GoodSellPrice(0.0f)
    , BadSellPrice(0.0f)
    , JumpDist(0x32)
    , Combinable(false)
    , IDsName(0)
    , IDsInfo(0)
    , HullGoodID(0)
    , FreeAmmoArchID(0)
    , FreeAmmoCount(0)
{
    // +0x74..+0x84 get the string pool's shared empty string, not a literal.
    ShopArchetype.Clear();
    ItemIcon.Clear();
    MaterialLibrary.Clear();
    HPChild.Clear();
    AttachmentArchetype.Clear();
}

CGoodInfo::~CGoodInfo()
{
}

GoodInfoList::GoodInfoList()
{
}

GoodInfoList::~GoodInfoList()
{
    Destroy();
}

// 0x062704a0
void GoodInfoList::Destroy()
{
    std::list<CGoodInfo*>::iterator it = m_Goods.begin();
    for (; it != m_Goods.end(); ++it)
    {
        if (*it != nullptr)
            delete *it;
    }
    m_Goods.clear();
    m_ByID.clear();
    m_ByArch.clear();
}

CGoodInfo const* GoodInfoList::FindByID(unsigned id) const
{
    std::map<unsigned, CGoodInfo*>::const_iterator found = m_ByID.find(id);
    if (found == m_ByID.end())
        return nullptr;
    return found->second;
}

// 0x06271290
CGoodInfo const* GoodInfoList::FindByName(char const* name) const
{
    return FindByID(CreateID(name));
}

CGoodInfo const* GoodInfoList::FindByArchetype(unsigned archID) const
{
    std::map<unsigned, CGoodInfo*>::const_iterator found = m_ByArch.find(archID);
    if (found == m_ByArch.end())
        return nullptr;
    return found->second;
}

CGoodInfo const* GoodInfoList::FindByShipArch(unsigned archID) const
{
    // 0x06271300: the first match in insertion order. Retail dereferences each entry without a
    // null test.
    std::list<CGoodInfo*>::const_iterator it = m_Goods.begin();
    for (; it != m_Goods.end(); ++it)
    {
        if ((*it)->ShipArchID == archID)
            return *it;
    }
    return nullptr;
}

std::list<CGoodInfo*> const* GoodInfoList::GetList() const
{
    return &m_Goods;
}

// 0x06270620 ?read_Good_block@GoodInfoList@@AAEXPAVINI_Reader@@PAUGoodInfo@@@Z. Offsets in the
// comments are GoodInfo's retail ones (+0x48 nickname id ... +0xbc free ammo count).
void GoodInfoList::ReadGoodBlock(INIReader* reader, CGoodInfo* info)
{
    g_GoodBlockDuplicate = false;

    // 063ea6c0: {name, category} x4, walked with DACOM stricmp; a null name is skipped.
    struct CategoryName
    {
        char const* Name;
        unsigned Category;
    };
    static CategoryName const CATEGORIES[4] = {
        {"Commodity", GOOD_CATEGORY_COMMODITY},
        {"Equipment", GOOD_CATEGORY_EQUIPMENT},
        {"ShipHull", GOOD_CATEGORY_SHIP_HULL},
        {"Ship", GOOD_CATEGORY_SHIP},
    };

    unsigned equipmentArch = 0;

    while (reader->ReadValue())
    {
        if (reader->IsValue("nickname"))
        {
            // A nickname already in this list's id map ends the whole function at once -- the
            // rest of the block and the post-loop equipment fix-up are skipped.
            unsigned const nicknameID = CreateID(reader->GetValueString());
            std::map<unsigned, CGoodInfo*>::const_iterator found = m_ByID.find(nicknameID);
            if (found != m_ByID.end() && found->second != nullptr)
            {
                g_GoodBlockDuplicate = true;
                return;
            }
            info->ID = nicknameID;
        }
        else if (reader->IsValue("equipment"))
        {
            equipmentArch = CreateID(reader->GetValueString());
        }
        else if (reader->IsValue("free_ammo"))
        {
            info->FreeAmmoArchID = CreateID(reader->GetValueString(0)); // +0xb8
            info->FreeAmmoCount = reader->GetValueInt(1);               // +0xbc
        }
        else if (reader->IsValue("ids_name") || reader->IsValue("name"))
        {
            info->IDsName = reader->GetValueInt(0); // +0x88
        }
        else if (reader->IsValue("ids_info") || reader->IsValue("info_desc"))
        {
            info->IDsInfo = reader->GetValueInt(0); // +0x8c
        }
        else if (reader->IsValue("category"))
        {
            // No match: an error and +0x4c keeps its value.
            char const* const text = reader->GetValueString();
            bool found = false;
            unsigned index = 0;
            for (index = 0; index < 4; ++index)
            {
                if (CATEGORIES[index].Name != nullptr &&
                    CallDacomStricmp(text, CATEGORIES[index].Name) == 0)
                {
                    info->Category = CATEGORIES[index].Category;
                    found = true;
                    break;
                }
            }
            if (!found)
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: unknown value: category = %s",
                      g_GoodListSource, 0xab, reader->GetValueString());
            }
        }
        else if (reader->IsValue("ship"))
        {
            info->ShipArchID = CreateID(reader->GetValueString()); // +0x54
        }
        else if (reader->IsValue("price"))
        {
            // Each still-zero bound becomes the exact integer price * 0.95f / 1.05f, rounded
            // once. The double product is exact for any |price| < 2^29.
            int const whole = reader->GetValueInt(0);
            double const exact = whole;
            float const LOW = 0.949999988079071f;   // .rdata:06399e78
            float const HIGH = 1.0499999523162842f; // .rdata:06399e74
            info->Price = (float)exact;
            if (info->GoodBuyPrice == 0.0f)
                info->GoodBuyPrice = (float)(LOW * exact);
            if (info->BadBuyPrice == 0.0f)
                info->BadBuyPrice = (float)(HIGH * exact);
            if (info->GoodSellPrice == 0.0f)
                info->GoodSellPrice = (float)(HIGH * exact);
            if (info->BadSellPrice == 0.0f)
                info->BadSellPrice = (float)(exact * LOW);
        }
        else if (reader->IsValue("good_buy_price"))
        {
            // The unrounded value times Price, rounded once (also the three below).
            info->GoodBuyPrice = (float)(reader->ValueNum(0) * info->Price);
        }
        else if (reader->IsValue("bad_buy_price"))
        {
            info->BadBuyPrice = (float)(reader->ValueNum(0) * info->Price);
        }
        else if (reader->IsValue("good_sell_price"))
        {
            info->GoodSellPrice = (float)(reader->ValueNum(0) * info->Price);
        }
        else if (reader->IsValue("bad_sell_price"))
        {
            info->BadSellPrice = (float)(reader->ValueNum(0) * info->Price);
        }
        else if (reader->IsValue("jump_dist"))
        {
            info->JumpDist = reader->GetValueInt(0);
        }
        else if (reader->IsValue("shop_archetype"))
        {
            info->ShopArchetype.Value = StringAlloc(reader->GetValueString(), true); // +0x74
        }
        else if (reader->IsValue("material_library"))
        {
            info->MaterialLibrary.Value = StringAlloc(reader->GetValueString(), true); // +0x7c
        }
        else if (reader->IsValue("item_icon"))
        {
            info->ItemIcon.Value = StringAlloc(reader->GetValueString(), true); // +0x78
        }
        else if (reader->IsValue("HP_child"))
        {
            info->HPChild.Value = StringAlloc(reader->GetValueString(), false); // +0x80
        }
        else if (reader->IsValue("attachment_archetype"))
        {
            info->AttachmentArchetype.Value = StringAlloc(reader->GetValueString(), true); // +0x84
        }
        else if (reader->IsValue("hull"))
        {
            // The lookup goes to the global good list's id map (DAT_063fbb80), not this one, and
            // a miss dereferences null -- retail's crash, kept.
            unsigned const hullID = CreateID(reader->GetValueString());
            std::map<unsigned, CGoodInfo*>::const_iterator found = g_GoodInfoList.m_ByID.find(hullID);
            CGoodInfo* hull = nullptr;
            if (found != g_GoodInfoList.m_ByID.end())
                hull = found->second;
            info->HullGoodID = hull->ID; // +0x90
        }
        else if (reader->IsValue("addon"))
        {
            // value(1) is StringAlloc'd before anything is decided, even when it turns out to be
            // "internal".
            unsigned const addonArch = CreateID(reader->GetValueString(0));
            CacheString hp;
            hp.Value = StringAlloc(reader->GetValueString(1), false);
            int count = reader->GetValueInt(2);
            if (count <= 0)
                count = 1;

            // value(3) into a 0x40-byte buffer, at most 0x3f chars.
            char slot[0x40];
            slot[0] = '\0';
            if (!reader->IsValueEmpty(3))
            {
                char const* const slotText = reader->GetValueString(3);
                if (slotText != nullptr)
                {
                    size_t length = strlen(slotText);
                    if (length >= 0x40)
                        length = 0x3f;
                    memcpy(slot, slotText, length);
                    slot[length] = '\0';
                }
            }

            // A default EquipDesc is appended to the chosen list (+0xa0 mid, +0xac high,
            // +0x94 otherwise) and then filled in place.
            std::vector<EquipDesc>* target = &info->AddonLow;
            if (CallDacomStricmp(slot, "mid") == 0)
                target = &info->AddonMid;
            else if (CallDacomStricmp(slot, "high") == 0)
                target = &info->AddonHigh;
            target->push_back(EquipDesc());
            EquipDesc& addon = target->back();
            addon.SetArchID(addonArch);
            addon.SetCount(count);
            addon.SetStatus(1.0f);
            addon.SetEquipped(true);
            if (CallDacomStricmp(hp.Value, "internal") == 0)
                addon.MakeInternal();
            else
                addon.SetHardpoint(hp);
        }
        else if (reader->IsValue("combinable"))
        {
            info->Combinable = reader->GetValueBool(0); // +0x70
        }
        else
        {
            // The last fallback takes "msg_id_prefix" and ignores every other key.
            info->ReadCommINIData(*reader);
        }
    }

    // Commodity and Equipment goods take their arch from "equipment" and inherit ids and, for
    // attached equipment, the visual strings from the archetype. GetEquipment's result is used with no null test, as in retail.
    if (info->Category == GOOD_CATEGORY_COMMODITY || info->Category == GOOD_CATEGORY_EQUIPMENT)
    {
        info->ArchID = equipmentArch;
        Archetype::CEquipmentArchetype* const equip = Archetype::GetEquipment(equipmentArch);
        if (info->IDsName == 0)
            info->IDsName = equip->IDsName;
        if (info->IDsInfo == 0)
            info->IDsInfo = equip->IDsInfo;
        if (equip->IsAttached())
        {
            if (info->AttachmentArchetype.Value[0] == '\0' && equip->DAArchetype.Value[0] != '\0')
                info->AttachmentArchetype = equip->DAArchetype;
            Archetype::CAttachedEquipmentArchetype* const attached = static_cast<Archetype::CAttachedEquipmentArchetype*>(equip);
            if (info->HPChild.Value[0] == '\0' && attached->HPChild.Value[0] != '\0')
                info->HPChild = attached->HPChild;
        }
    }
    else
    {
        info->ArchID = 0;
    }

    if (info->ShopArchetype.Value[0] == '\0' && info->AttachmentArchetype.Value[0] != '\0')
        info->ShopArchetype = info->AttachmentArchetype;
}

// 0x06270e50 ?load@GoodInfoList@@QAEXPBD@Z.
void GoodInfoList::Load(char const* relPath)
{
    char fullPath[PATH_CHARS];
    GetFileSysPath(fullPath, relPath, DALib::g_Data);

    INIReader reader;
    if (!reader.Open(fullPath, false))
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Cannot open goods file %s\n", g_GoodListSource,
              0x1c2, fullPath);
        return;
    }

    while (reader.ReadHeader())
    {
        if (reader.IsHeader("Good"))
        {
            CGoodInfo* info = new CGoodInfo();
            ReadGoodBlock(&reader, info);
            // Retail (06270e50) pushes and keys the record also when read_Good_block stopped at a
            // duplicate nickname, so a good with Id 0 (blank unless keys preceded the nickname
            // line) lands in the list and in m_ByID[0] / m_ByArch[0]. The port drops it; the first
            // good with that nickname is kept as before.
            if (g_GoodBlockDuplicate)
            {
                delete info;
                continue;
            }
            // Unconditional.
            m_Goods.push_back(info);
            if (info->ID != 0 && info->ArchID != 0 && info->ID != info->ArchID)
            {
                IDString name;
                name.ID = info->ID;
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Good (%s) nickname different from equipment",
                      g_GoodListSource, 0x1b0, name.GetString());
            }
            // No zero-key test: a later good with the same key overwrites the earlier one.
            m_ByID[info->ID] = info;
            m_ByArch[info->ArchID] = info;
        }
        else if (reader.IsHeader("GoodType"))
        {
            // The argument is the caller's relative path, not the reader's name.
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: [GoodType] is obsolete in ini file %s\n",
                  g_GoodListSource, 0x1ba, relPath);
        }
    }
    reader.Close();
}

void __cdecl GoodListLoad(char const* relPath)
{
    g_GoodInfoList.Load(relPath);
}

void __cdecl GoodListDestroy()
{
    g_GoodInfoList.Destroy();
}

GoodInfoList* __cdecl GoodListGet()
{
    return &g_GoodInfoList;
}

CGoodInfo const* __cdecl GoodList::FindByID(unsigned id)
{
    return g_GoodInfoList.FindByID(id);
}

CGoodInfo const* __cdecl GoodList::FindByNickname(char const* name)
{
    return g_GoodInfoList.FindByName(name);
}

CGoodInfo const* __cdecl GoodList::FindByArchetype(unsigned archID)
{
    return g_GoodInfoList.FindByArchetype(archID);
}

unsigned int __cdecl Good2Arch(unsigned int goodID)
{
    CGoodInfo const* info = g_GoodInfoList.FindByID(goodID);
    if (info == nullptr)
        return 0;
    return info->ArchID;
}

unsigned int __cdecl Arch2Good(unsigned int archID)
{
    CGoodInfo const* info = g_GoodInfoList.FindByArchetype(archID);
    if (info == nullptr)
        return 0;
    return info->ID;
}

bool __cdecl ArchIsCombinable(unsigned int archID)
{
    CGoodInfo const* info = g_GoodInfoList.FindByArchetype(archID);
    if (info == nullptr)
        return false;
    return info->Combinable;
}

// ===========================================================================
// OwnerList<pub::SpaceObj::CargoDesc> -- template defined in src/include/
// Pub.h. This explicit instantiation definition makes Common.dll emit
// and export the six members retail's Common.dll exports: ??0 (ord 4,
// .text:062ed4d0), copy ??0 (ord 3, .text:062ed4f0), ??1 (ord 495, .text:062eed20),
// ??4 (ord 697, .text:062ed500, ICF-shared with OwnerList<GoodDesc>::operator= and
// others), ??_7 (ord 962, .rdata:063a0880) and free (ord 2562, .text:062eecb0).
// Server.dll and freelancer.exe carry the same instantiation.
// ===========================================================================
// Member-level export (Pub.h): ??_7 is the one retail export this cannot emit.
OWNERLIST_CARGODESC_EXPORTS

// MetaList<GoodDesc> and OwnerList<GoodDesc>: Common.dll exports every member of both
// (MetaList .text:0627bde0 ??_F, 0627c5c0-0627ca17, getters 062a66a0 / 062d1ad0,
// operator= 062ed730; OwnerList 0627be00, 0627be20, 0627be50, 062ed500, 0627ca20).
// The importing declarations are in GoodList.h.
template class COMMON_API CMetaList<GoodDesc>;
template class COMMON_API COwnerList<GoodDesc>;
