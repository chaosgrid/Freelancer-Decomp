// The information window's Create, message handling and ShowObjectInfo, with the base goods
// sections (NNHelpAppendBaseGoods) that the nav map's info card reuses. See nn_help.h.
//
// Retail: freelancer.exe, class NN_Help.

#include "NeuroNet/nn_help.h"

#include "NeuroNet/Chat/chat_init.h"                // TEXT_STYLE_BODY / TEXT_STYLE_CARD_TITLE
#include "NeuroNet/Missions/best_path.h"              // BestPathGetWaypoint (FUN_004c4ff0), BestPathWaypoint
#include "Core/player_state.h" // GetPlayerStarSystemIDRetail (FUN_004c4830),
                                    // GetPlayerBaseIDRetail (*FUN_004c4900),
                                    // GetPlayerVisitFlagsRetail (FUN_004c4da0)
#include "NeuroNet/Economy/client_base_market.h"     // ClientMarketFill (FUN_00437de0),
                                    // ClientMarketCollectCategory (FUN_00437f70),
                                    // ClientMarketGetPrice (FUN_00438060)
#include "Space/client_gameobj.h"         // CClientGameobj
#include "Space/client_objdb.h"           // ClientObjDB_FindObject (FUN_005416c0)
#include "Space/HUD/hud_status_core.h"        // HUDSampleShieldHitPoints (FUN_004d4b50)
#include "Space/HUD/hud_target.h"             // HUDObjectVisitFlags (FUN_004d4d00), HUDObjectTypeIDs
                                    // (FUN_004d4d50), GetObjectIDsName (FUN_005472a0),
                                    // GetShipPilotName (FUN_005472d0), NavMapSectorName
                                    // (FUN_0048dc10), HUDWideText
#include "Space/HUD/hud_waypoint.h"           // GetHUDWaypoint (DAT_00674bc8), GetWaypointEntry
                                    // (FUN_004f42a0)
#include "Common/Fonts/ids_rdl.h"                // AppendTextMaybeXMLRdl (FUN_0057e2c0), LoadIDsIntoRdl
                                    // (FUN_0057da40), RdlAppendNode
#include "Common/Fonts/ids_strings.h"            // GetIDsStringWWithRawFallback (FUN_004347e0)
#include "NeuroNet/Economy/infocard_map.h"           // InfocardMapFind (FUN_00458890)
#include "GameFlow/location_controller.h"     // GetClientCurrentBaseStridName (FUN_0043bbe0)
#include "Common/misc_util.h"              // FormatGroupedNumber (FUN_004779a0),
                                    // FmtStrSprintf (FUN_0041c970)
#include "Space/Environment/mission_created_solars.h" // LoadMissionCreatedSolars (FUN_00476c40)
#include "NeuroNet/Economy/nn_inventory.h"           // IsPlayerDockedRetail (FUN_004c4810)
#include "NeuroNet/nn_modal.h"               // NNMainButtonOnModalOpen (FUN_0045a460)
#include "NeuroNet/NavMap/nn_navmap.h"              // NavMapZoneAt (FUN_004a1b50)
#include "NeuroNet/Controls/nn_button_control.h"
#include "NeuroNet/Controls/nn_text_control.h"
#include "NeuroNet/Controls/nn_text_scratch.h"        // g_NNTextScratchA / B, g_NNTextScratchCapacity
#include "Space/player_behavior.h"        // GetPlayerObjRW (FUN_0054baf0)
#include "Interface/rich_text_win.h"
#include "Space/Environment/star_sys.h"               // GetAttitudeClass (FUN_0045a490)
#include "Interface/win3d.h"                  // Win3DReparent (FUN_0059dd00), Win3DDeleteTree (FUN_0043d2a0)
#include "Interface/win_factory.h"

#include "common_archetype.h"       // Archetype::GetEquipment / GetShip
#include "common_cobject.h"         // CObject, CSimple, CEqObj, CShip, CLoot
#include "common_goods.h"           // GoodList, GoodInfo, BaseDataList_get, Good2Arch
#include "common_iface.h"           // IObjRW, IObjInspectImpl
#include "common_id.h"              // CreateID
#include "common_reputation.h"      // Reputation::Vibe::GetAffiliation / GetInfocard,
                                    // Reputation::get_info_card
#include "common_text.h"            // RenderDisplayList, StyleNode
#include "common_universe.h"        // Universe::get_system, ISystem, IZone, SystemObject
#include "string_ids.h"

#include <list>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>
#include <wchar.h>
#include <windows.h>                // CharUpperW (FUN_005b74d9)

// Retail DAT_0066dc18 -- WINFACTORY<NN_Help> static (LAB_00474b60 -> FUN_00477070; Create
// FUN_004770e0; atexit LAB_00474b80 -> FUN_00579380).
CWinfactory<CNNHelp> g_NNHelpFactory("NN_Help");

namespace
{
    char const g_InfoWindowMesh[] = "Interface\\NeuroNet\\Inventory\\CHAR_infowindow.cmp"; // 0x005ce994
    char const g_CloseButtonMesh[] = "Interface\\NeuroNet\\Inventory\\x.3db";            // 0x005d01d0

    wchar_t const g_LineBreak[] = L"\n";                                    // DAT_005d0254
    wchar_t const g_DoubleLineBreak[] = L"\n\n";                            // DAT_005d0a08
    wchar_t const g_EmptyParagraph[] = L"<RDL><TEXT><PARA/></TEXT></RDL>";  // 0x005d09c8
    wchar_t const g_TitleTail[] = L"\n    ";                                // 0x005d0a64
    wchar_t const g_ItemTail[] = L"\n     ";                                // 0x005d0a54
    wchar_t const g_PriceLead[] = L" ";                                     // DAT_005cef90

    // DAT_0066dc54 / DAT_0066dc58 -- the id of the ship's target, kept by Create between its
    // head and its text; nothing else reads or writes them.
    unsigned g_NNHelpPendingTargetID = 0;
    unsigned char g_NNHelpPendingTarget = 0;

    // Not a retail function: the append every text builder here spells out -- a string into
    // the second scratch buffer (wcscpy), then FUN_0057e2c0 with its wcslen and no text pointer.
    void AppendScratchB(RenderDisplayList& card)
    {
        AppendTextMaybeXMLRdl(g_NNTextScratchB, (unsigned)wcslen(g_NNTextScratchB),
                              card, false);
    }

    void AppendText(RenderDisplayList& card, wchar_t const* text)
    {
        wcscpy(g_NNTextScratchB, text);
        AppendScratchB(card);
    }

    void AppendStyle(RenderDisplayList& card, unsigned short styleID)
    {
        // StyleNode ctor, clone (vt+0x1c), the clone into the list (FUN_0046c800 or the same
        // push_back inline), the StyleNode dtor.
        CStyleNode style(styleID);
        RdlAppendNode(card, style.Clone());
    }

    // Not a retail function: the header FUN_00476080 writes before each of its four lists
    // -- style 0xf64, a line break, the title ids, the title tail
    // and style 0x9ca4.
    void AppendSectionTitle(RenderDisplayList& card, unsigned titleIDs)
    {
        AppendStyle(card, TEXT_STYLE_CARD_TITLE);
        AppendText(card, g_LineBreak);
        LoadIDsIntoRdl(titleIDs, card);
        AppendText(card, g_TitleTail);
        AppendStyle(card, TEXT_STYLE_BODY);
    }

    // Not a retail function: one priced line (inlined twice) -- the name, then " " + the grouped price (ids 0x2140 prefix) + the item tail.
    void AppendPricedItem(RenderDisplayList& card, unsigned nameIDs, float price)
    {
        LoadIDsIntoRdl(nameIDs, card);
        FormatGroupedNumber(g_NNTextScratchA, (int)price, -1); // ftol
        wcscpy(g_NNTextScratchB, g_PriceLead);
        wcscat(g_NNTextScratchB, g_NNTextScratchA);
        wcscat(g_NNTextScratchB, g_ItemTail);
        AppendScratchB(card);
    }

    // The ids string of Ids into Out (Chars wide characters), Out emptied when there is none
    // (FUN_004347e0; a zero result empties Out).
    void IDsIntoOrEmpty(unsigned ids, wchar_t* out, int chars)
    {
        if (GetIDsStringWWithRawFallback(ids, out, chars) == 0)
            out[0] = L'\0';
    }

    // The "%d%\n" lines (u"%d%\n" at 0x005d0a48, MSVCRT swprintf): the legacy printf state
    // machine drops a '%' followed by a character that is no conversion and writes that
    // character, so retail prints the number and a line break -- no percent sign. The port's
    // CRT rejects "%\n" as an invalid conversion, so the same output is spelled "%d\n".
    void FormatPercentLine(wchar_t* out, int value)
    {
        _swprintf(out, L"%d\n", value);
    }

    // FUN_00475dd0's 8-byte record: the entry and its index into the name buffer.
    struct NNHelpNameSortRecord
    {
        ClientMarketGood const* entry; // +0
        int nameIndex;                  // +4
    };
}

void NNHelpSortGoodsByName(std::list<ClientMarketGood const*>* goods)
{
    // FUN_00475dd0 (cdecl).
    int const count = (int)goods->size();
    std::vector<NNHelpNameSortRecord> records((size_t)count);
    std::vector<wchar_t> names((size_t)count * 0x40);

    // Per node, in list order -- the record {entry, i} and the equipment's name (empty without
    // one).
    int index = 0;
    for (std::list<ClientMarketGood const*>::iterator it = goods->begin(); it != goods->end();
         ++it, ++index)
    {
        ClientMarketGood const* const entry = *it;
        records[index].entry = entry;
        records[index].nameIndex = index;
        Archetype::CEquipmentArchetype const* const equip =
            Archetype::GetEquipment(Good2Arch(entry->info.goodID));
        wchar_t* const name = &names[(size_t)index * 0x40];
        if (equip == nullptr)
            name[0] = L'\0';
        else
            GetIDsStringWWithRawFallback((unsigned)equip->m_IDsName, name, 0x40);
    }

    // Bubble passes until one makes no swap.
    bool sorted = false;
    while (!sorted)
    {
        sorted = true;
        for (int pair = 0; pair < count - 1; ++pair)
        {
            NNHelpNameSortRecord& a = records[pair];
            NNHelpNameSortRecord& b = records[pair + 1];
            if (_wcsicmp(&names[(size_t)a.nameIndex * 0x40],
                         &names[(size_t)b.nameIndex * 0x40]) <= 0)
                continue;

            NNHelpNameSortRecord const saved = a;
            a = b;
            b = saved;
            sorted = false;
        }
    }

    goods->clear();
    for (int out = 0; out < count; ++out)
        goods->push_back(records[out].entry);
}

void NNHelpAppendBaseGoods(RenderDisplayList* card, unsigned baseID, unsigned char commoditiesFlag,
                           unsigned char equipment, unsigned char ships)
{
    // FUN_00476080 (cdecl).
    if (commoditiesFlag == 0 && equipment == 0 && ships == 0)
        return;

    AppendStyle(*card, TEXT_STYLE_BODY);

    // A market of the base's goods, priced with its variance (the
    // BaseData is used untested, as in retail).
    BaseData* const base = BaseDataListGet()->GetBaseData(baseID);
    ClientMarket market; // FUN_0042abc0; FUN_00437b70 at 0x00476bd0
    ClientMarketFill(&market, base->m_PriceVariance, base);

    // Ships for sale (category 3) -- the package's hull good's ship.
    if (ships != 0)
    {
        AppendSectionTitle(*card, IDS_SHIPS_FOR_SALE);
        std::list<ClientMarketGood const*> goods;
        ClientMarketCollectCategory(&market, &goods, 3);
        int listed = 0;
        for (std::list<ClientMarketGood const*>::iterator it = goods.begin(); it != goods.end();
             ++it)
        {
            // GoodList::find_by_id(good)->m_HullGoodID (+0x90) ->
            // find_by_id -> ShipArchId (+0x54) -> GetShip -> ids_name (+0x14); no null tests.
            CGoodInfo const* const package = GoodList::FindByID((*it)->info.goodID);
            CGoodInfo const* const hull = GoodList::FindByID(package->m_HullGoodID);
            Archetype::CShipArchetype const* const ship = Archetype::GetShip(hull->m_ShipArchID);
            LoadIDsIntoRdl((unsigned)ship->m_IDsName, *card);
            AppendText(*card, g_ItemTail);
            ++listed;
        }
        if (listed == 0)
            LoadIDsIntoRdl(IDS_NONE_DASHED, *card);
    }

    if (commoditiesFlag != 0)
    {
        // The base's stocked commodities (category 0), by name, that sell
        // here at or below their good_buy price (GoodInfo +0x5c).
        AppendSectionTitle(*card, IDS_COMMODITIES_SELLING);
        std::list<ClientMarketGood const*> commodities;
        ClientMarketCollectCategory(&market, &commodities, 0);
        NNHelpSortGoodsByName(&commodities);
        int listed = 0;
        for (std::list<ClientMarketGood const*>::iterator it = commodities.begin();
             it != commodities.end(); ++it)
        {
            ClientMarketGood const* const entry = *it;
            if (entry->stock <= 0) // +0x1c, JLE
                continue;
            unsigned const arch = Good2Arch(entry->info.goodID);
            Archetype::CEquipmentArchetype const* const equip = Archetype::GetEquipment(arch);
            CGoodInfo const* const info = GoodList::FindByArchetype(arch);
            float const price = ClientMarketGetPrice(&market, info->m_ID); // +0x48
            // x87: skipped when the price is greater or unordered; listed when less or equal.
            if (!(price <= info->m_GoodBuyPrice))
                continue;
            AppendPricedItem(*card, (unsigned)equip->m_IDsName, price);
            ++listed;
        }
        if (listed == 0)
            LoadIDsIntoRdl(IDS_NONE_DASHED, *card);

        // Every good of GoodList (a copy of its list, FUN_0053e430 /
        // FUN_0041d630) with an archetype whose price here is at or above its good_sell price
        // (GoodInfo +0x64).
        AppendSectionTitle(*card, IDS_COMMODITIES_BUYING);
        std::list<CGoodInfo*> const* const allGoods = GoodListGet()->GetList();
        std::list<CGoodInfo*> candidates(allGoods->begin(), allGoods->end());
        listed = 0;
        for (std::list<CGoodInfo*>::iterator it = candidates.begin(); it != candidates.end(); ++it)
        {
            CGoodInfo const* const good = *it;
            if (good->m_ArchID == 0) // +0x50, JBE
                continue;
            Archetype::CEquipmentArchetype const* const equip = Archetype::GetEquipment(good->m_ArchID);
            CGoodInfo const* const info = GoodList::FindByArchetype(good->m_ArchID);
            float const price = ClientMarketGetPrice(&market, info->m_ID);
            // x87: skipped when the price is less or unordered; listed when greater or equal.
            if (!(price >= info->m_GoodSellPrice))
                continue;
            AppendPricedItem(*card, (unsigned)equip->m_IDsName, price);
            ++listed;
        }
        if (listed == 0)
            LoadIDsIntoRdl(IDS_NONE_DASHED, *card);
    }

    // The base's stocked equipment (category 1), by name, without
    // ammunition (Equipment vt+0x18 get_hp_type 3).
    if (equipment == 0)
        return;

    AppendSectionTitle(*card, IDS_EQUIPMENT_FOR_SALE);
    std::list<ClientMarketGood const*> goods;
    ClientMarketCollectCategory(&market, &goods, 1);
    NNHelpSortGoodsByName(&goods);
    int listed = 0;
    for (std::list<ClientMarketGood const*>::iterator it = goods.begin(); it != goods.end();
         ++it)
    {
        ClientMarketGood const* const entry = *it;
        if (entry->stock <= 0)
            continue;
        Archetype::CEquipmentArchetype const* const equip =
            Archetype::GetEquipment(Good2Arch(entry->info.goodID));
        if ((int)equip->GetHPType() == 3)
            continue;
        LoadIDsIntoRdl((unsigned)equip->m_IDsName, *card);
        AppendText(*card, g_ItemTail);
        ++listed;
    }
    if (listed == 0)
        LoadIDsIntoRdl(IDS_NONE_DASHED, *card);
}

bool CNNHelp::Create(CWin3D* newParent, void* data)
{
    // FUN_00474b90. In space, the id of the ship's target is
    // kept for the text below (the player's gameobj -> +0xc CBase -> +4 CObject, a CShip).
    if (g_NNHelpPendingTarget == 0 && !IsPlayerDockedRetail())
    {
        CClientGameobj* const player = static_cast<CClientGameobj*>(GetPlayerObjRW());
        if (player != nullptr)
        {
            CBase* const playerBase = static_cast<IObjInspectImpl*>(player);
            if (playerBase != nullptr)
            {
                CObject* const playerObject = playerBase->Cobject();
                if (playerObject != nullptr &&
                    IsObjectClass(playerObject, CObject::CLASS_SHIP))
                {
                    IObjRW* const target = static_cast<CShip*>(playerObject)->GetTarget();
                    if (target != nullptr)
                    {
                        g_NNHelpPendingTargetID = target->GetID(); // vt+0x20
                        g_NNHelpPendingTarget = 1;
                    }
                }
            }
        }
    }

    // The window mesh (slot 38) and the hit box from it.
    SetMesh(g_InfoWindowMesh, 0);
    WinControlHalfExtentsFromMesh(&m_HalfExtents, &m_MeshHolder); // FUN_005a1340

    {
        Vector const position = {0.397f, 0.238f, 0.0f};
        Vector const half = {0.018f, 0.018f, 0.0f};
        m_CloseButton = CreateButtonControl("PlayerInfoCloseButton", g_CloseButtonMesh, nullptr,
                                          "ui_select_item", nullptr, &position, nullptr, &half, 0, 0,
                                          0, 0, IDS_TIP_CLOSE, 0, 0);
    }
    {
        Vector const position = {-0.418f, 0.256f, 0.0f};
        m_Title = CreateTextControl("PlayerInfoTitle", "PageHeader", &position, nullptr, 0.836f, 0.03f,
                                  1.65f, IDS_CURRENT_INFORMATION, 1, 0, 1);
    }
    {
        Vector const position = {-0.409f, 0.208f, 0.0f};
        m_Text = CreateRichTextWin("PlayerInfoText", 0.795f, 0.455f, &position, true);
    }

    if (g_NNHelpPendingTarget != 0)
    {
        // The target, looked up again by id, fills the window.
        CClientGameobj* const found = ClientObjDB_FindObject(g_NNHelpPendingTargetID, 0);
        if (found != nullptr)
            ShowObjectInfo(found);
        g_NNHelpPendingTargetID = 0;
        g_NNHelpPendingTarget = 0;
    }
    else
    {
        // The strid_name of the player's system (ISystem slot 3).
        int systemName = 0; // [ESP+0x24]
        Universe::ISystem const* const system = Universe::GetSystem(GetPlayerStarSystemIDRetail());
        if (system != nullptr)
            systemName = system->GetStridName();

        RenderDisplayList card; // [ESP+0x18]
        AppendStyle(card, TEXT_STYLE_BODY);

        if (IsPlayerDockedRetail())
        {
            // The base's strid_name; nothing more without it or the
            // system's.
            int const baseName = GetClientCurrentBaseStridName(); // FUN_0043bbe0
            if (baseName != 0 && systemName != 0)
            {
                // ids 0x55c formatted with the base name and the system
                // name, each loaded into one half of the first scratch buffer.
                wchar_t format[0x80]; // [ESP+0x158]
                GetIDsStringWWithRawFallback(IDS_BASE_AND_SYSTEM_FORMAT, format, 0x80);
                int const half = g_NNTextScratchCapacity / 2;
                wchar_t* const secondHalf = &g_NNTextScratchA[half]; // DAT_0066ec60
                GetIDsStringWWithRawFallback((unsigned)baseName, g_NNTextScratchA,
                                             half);
                GetIDsStringWWithRawFallback((unsigned)systemName, secondHalf, half);
                _swprintf(g_NNTextScratchB, format, g_NNTextScratchA, secondHalf);
                AppendScratchB(card);

                // The system object that is the player's base.
                unsigned char visitFlags = 0; // [ESP+0x12]
                unsigned const baseID = GetPlayerBaseIDRetail(); // [ESP+0x24], *FUN_004c4900
                int idsInfo = 0;                                 // ESI
                bool show = false;
                Universe::SystemObject object; // [ESP+0x40], shared by both passes
                unsigned const count = (unsigned)system->GetObjectCount();

                // The visit bits of a matching object: its "visit" byte OR the visit-map flags of
                // its nickname (FUN_004c4da0(id, &flags, 0, 0)). Retail ORs the stack byte
                // [ESP+0x13] whatever the call did; when the nickname has no visit-map entry
                // nothing is written there and retail ORs a stale stack byte -- the port ORs 0.
                // Returns whether the object carries an ids_info (the show path).
                auto takeMatch = [&visitFlags, &idsInfo](Universe::SystemObject const& match)
                {
                    visitFlags = match.visit; // +0x114
                    idsInfo = match.idsInfo;  // +0x58
                    unsigned char mapFlags = 0;
                    GetPlayerVisitFlagsRetail(CreateID(match.nickname.data), &mapFlags, 0, 0);
                    visitFlags = (unsigned char)(visitFlags | mapFlags);
                    return idsInfo != 0;
                };

                // First pass, an object whose "base" is BaseId (+0x88).
                // A match without an ids_info ends the pass and falls into the second one.
                for (unsigned index = 0; index < count; ++index)
                {
                    if (system->GetSystemObject(index, &object) && object.baseID == baseID)
                    {
                        show = takeMatch(object);
                        break;
                    }
                }
                // Second pass, an object that docks with BaseId (+0x80).
                if (!show)
                {
                    for (unsigned index = 0; index < count; ++index)
                    {
                        if (system->GetSystemObject(index, &object) && object.dockWith == baseID)
                        {
                            show = takeMatch(object);
                            break;
                        }
                    }
                }
                // A mission-created base's ids_info (the visit bits as
                // the passes left them); nothing without one.
                if (!show)
                {
                    LoadMissionCreatedSolars();
                    int const solarCount = (int)g_MissionCreatedSolars.size();
                    for (int index = 0; index < solarCount; ++index)
                    {
                        if (g_MissionCreatedSolars[index].baseID == baseID)
                        {
                            idsInfo = g_MissionCreatedSolars[index].idsInfo;
                            show = idsInfo != 0;
                            break;
                        }
                    }
                }

                if (show)
                {
                    // Two line breaks, the infocard, then the infocard
                    // map's entry of it.
                    AppendText(card, g_DoubleLineBreak);
                    LoadIDsIntoRdl((unsigned)idsInfo, card);
                    InfocardMapEntry const* entry = nullptr; // [ESP+0x14]
                    unsigned char commodities = 0;           // [ESP+0x28]
                    unsigned char equipment = 0;             // [ESP+0x2c]
                    unsigned char ships = 0;                 // [ESP+0x38]
                    if (InfocardMapFind((unsigned)idsInfo, &entry))
                    {
                        // A section only when the visit bit and the
                        // entry's value for it are both set.
                        if ((visitFlags & VISIT_COMMODITIES) != 0 && entry->showCommodities != 0)
                            commodities = 1;
                        if ((visitFlags & VISIT_EQUIPMENT) != 0 && entry->showEquipment != 0)
                            equipment = 1;
                        if ((visitFlags & VISIT_SHIPS) != 0 && entry->showShips != 0)
                            ships = 1;
                        NNHelpAppendBaseGoods(&card, baseID, commodities, equipment, ships);

                        // The entry's extra infocard after an empty
                        // paragraph.
                        if ((visitFlags & VISIT_EXTRA_INFO) != 0 && entry->extraIDs != 0)
                        {
                            AppendText(card, g_EmptyParagraph);
                            LoadIDsIntoRdl((unsigned)entry->extraIDs, card);
                        }
                    }
                }
            }
        }
        else
        {
            // In space -- the system's name, ids 0x561 and the sector,
            // then the zone the player is in (named, any visit state).
            IObjRW* const player = GetPlayerObjRW();
            if (player != nullptr)
            {
                int const capacity = g_NNTextScratchCapacity;
                GetIDsStringWWithRawFallback((unsigned)systemName, g_NNTextScratchA,
                                             capacity);
                wcscpy(g_NNTextScratchB, g_NNTextScratchA);
                GetIDsStringWWithRawFallback(IDS_SYSTEM_COMMA, g_NNTextScratchA, capacity);
                wcscat(g_NNTextScratchB, g_NNTextScratchA);
                // Retail also pushes the capacity as a third argument;
                // FUN_0048dc10 reads only the first two.
                NavMapSectorName(&player->GetPosition(), g_NNTextScratchA);
                wcscat(g_NNTextScratchB, g_NNTextScratchA);
                AppendScratchB(card);

                // The zone (FUN_004a1b50(system, pos, 1, 0, 0)).
                Universe::IZone const* const zone = NavMapZoneAt(
                    system, reinterpret_cast<float const*>(&player->GetPosition()), 1, 0, 0);
                if (zone != nullptr)
                {
                    // Its name (vt+0x84) after two line breaks, then its
                    // ids_info (vt+0x88) after an empty paragraph.
                    AppendText(card, g_DoubleLineBreak);
                    LoadIDsIntoRdl((unsigned)zone->GetName(), card);
                    AppendText(card, g_EmptyParagraph);
                    LoadIDsIntoRdl((unsigned)zone->GetIDsInfo(), card);
                }
            }
        }

        // The text replaced by the card, the card destroyed.
        m_Text->ClearContent();     // FUN_0057b370
        m_Text->AppendContent(card); // FUN_0057b3e0
    }

    SetOffset(0.0f, 0.0f, 0.0f);
    SetPosition(&m_Position);
    return CWin3D::Create(newParent, data); // FUN_004b5060
}

bool CNNHelp::ProcessMessage(unsigned msg, unsigned a, unsigned b)
{
    // LAB_00475430.
    if (msg != WIN_MSG_HIDE)
        return CWinControl::ProcessMessage(msg, a, b); // FUN_005a0840

    // Out of the parent (no parent test), every child deleted, Destroy, delete.
    Win3DReparent(this, nullptr); // FUN_0059dd00
    CWin3D* child = childHead;
    while (child != nullptr)
    {
        CWin3D* const next = child->nextSibling;
        Win3DDeleteTree(child); // FUN_0043d2a0
        child = next;
    }
    Destroy();
    delete this;
    return true;
}

intptr_t CNNHelp::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // LAB_00475400 (RET 0xc).
    (void)b;
    if (msg == WIN_NOTIFY_CLICK && a == reinterpret_cast<uintptr_t>(m_CloseButton))
    {
        NNMainButtonOnModalOpen(); // FUN_0045a460
        return 1;
    }
    return 0;
}

void CNNHelp::ShowObjectInfo(IObjRW* object)
{
    // FUN_004754a0. A CSimple ((class & 3) == 3) or nothing.
    if (object == nullptr)
        return;
    CObject const* const target = object->Cobject(); // vt+0x150
    if (target == nullptr)
        return;
    if (!IsObjectClass(target, CObject::CLASS_SIMPLE))
        return;
    CSimple const* const simple = static_cast<CSimple const*>(target);

    unsigned const typeBits = simple->m_TypeBits; // +0xe0
    unsigned infoIDs = 0;
    RenderDisplayList card;
    AppendStyle(card, TEXT_STYLE_BODY);

    unsigned char const visit = HUDObjectVisitFlags(target); // [ESP+0x17]
    g_NNTextScratchB[0] = L'\0';
    wchar_t name[0x80]; // [ESP+0x48]

    if ((visit & VISIT_SHOWN) == 0)
    {
        // Never visited -- the type caption as the title (upper case)
        // and ids 0xd6ef as the text.
        IDsIntoOrEmpty(HUDObjectTypeIDs(simple), name, 0x80);
        wcscat(g_NNTextScratchB, name);
        CharUpperW(g_NNTextScratchB);
        m_Title->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB), 0);
        GetIDsStringWWithRawFallback(IDS_UNKNOWN_NO_FURTHER_DATA_AVAILABLE, g_NNTextScratchB, g_NNTextScratchCapacity);
        AppendScratchB(card);
    }
    else
    {
        int const capacity = g_NNTextScratchCapacity;

        // The name as the title (upper case).
        IDsIntoOrEmpty(GetObjectIDsName(target), name, 0x80);
        wcscat(g_NNTextScratchB, name);
        CharUpperW(g_NNTextScratchB);
        m_Title->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB), 0);
        g_NNTextScratchB[0] = L'\0';

        // The pilot (ids 0x454).
        IObjRW* const player = GetPlayerObjRW(); // EBP
        HUDWideText pilot = {nullptr, 0};                             // [ESP+0x38]
        GetShipPilotName(target, &pilot);
        if (pilot.m_Text != nullptr && pilot.m_Text[0] != L'\0')
        {
            GetIDsStringWWithRawFallback(IDS_PILOT, g_NNTextScratchA, capacity);
            wcscat(g_NNTextScratchB, g_NNTextScratchA);
            wcscat(g_NNTextScratchB, pilot.m_Text);
            wcscat(g_NNTextScratchB, g_LineBreak);
        }

        // The attitude towards the player (ids 0x455, then 0x466
        // hostile / 0x467 neutral / 0x468 friendly).
        if (player != nullptr && (typeBits & (OBJ_SHIP_MASK | OBJ_STATION)) != 0)
        {
            int const attitude = GetAttitudeClass(player, object); // FUN_0045a490
            GetIDsStringWWithRawFallback(IDS_ATTITUDE, g_NNTextScratchA, capacity);
            wcscat(g_NNTextScratchB, g_NNTextScratchA);
            unsigned attitudeIDs = 0;
            if (attitude == -1)
                attitudeIDs = 0x466;
            else if (attitude == 0)
                attitudeIDs = 0x467;
            else if (attitude == 1)
                attitudeIDs = 0x468;
            if (attitudeIDs != 0)
            {
                GetIDsStringWWithRawFallback(attitudeIDs, g_NNTextScratchA, capacity);
                wcscat(g_NNTextScratchB, g_NNTextScratchA);
            }
            wcscat(g_NNTextScratchB, g_LineBreak);
        }

        if ((typeBits & OBJ_SHIP_MASK) != 0)
        {
            // The hull (ids 0x457): ftol(hit / max * 100). The x87 divide and multiply are
            // carried in double here; only max is rounded to float.
            float const maxHitPts = simple->GetMaxHitPts();
            int const hull = (int)((double)simple->GetHitPts() /
                                              (double)maxHitPts * 100.0);
            GetIDsStringWWithRawFallback(IDS_HEALTH, g_NNTextScratchA, capacity);
            wcscat(g_NNTextScratchB, g_NNTextScratchA);
            FormatPercentLine(g_NNTextScratchA, hull);
            wcscat(g_NNTextScratchB, g_NNTextScratchA);

            // A CEqObj's shield (ids 0x464) when its capacity is above 0.
            if (IsObjectClass(target, CObject::CLASS_EQ_OBJ))
            {
                float shieldMax = 0.0f;
                float shieldCur = 0.0f;
                HUDSampleShieldHitPoints(
                    const_cast<CEqObj*>(static_cast<CEqObj const*>(target)), &shieldMax, &shieldCur,
                    nullptr);
                // x87: skipped when not greater (or unordered).
                if (shieldMax > 0.0f)
                {
                    int const shield = (int)((double)shieldCur /
                                                        (double)shieldMax * 100.0);
                    GetIDsStringWWithRawFallback(IDS_SHIELD, g_NNTextScratchA, capacity);
                    wcscat(g_NNTextScratchB, g_NNTextScratchA);
                    FormatPercentLine(g_NNTextScratchA, shield);
                    wcscat(g_NNTextScratchB, g_NNTextScratchA);
                }
            }

            // A ship's group (ids 0x456 + CShip::get_group_name), and the
            // affiliation's infocard kept for the text.
            if (IsObjectClass(target, CObject::CLASS_SHIP))
            {
                CShip const* const ship = static_cast<CShip const*>(target);
                unsigned const group = ship->GetGroupName();
                if (group != 0)
                {
                    GetIDsStringWWithRawFallback(IDS_FACTION, g_NNTextScratchA, capacity);
                    wcscat(g_NNTextScratchB, g_NNTextScratchA);
                    wchar_t groupName[0x80]; // [ESP+0x148]
                    IDsIntoOrEmpty(group, groupName, 0x80);
                    wcscat(g_NNTextScratchB, groupName);
                    wcscat(g_NNTextScratchB, g_LineBreak);

                    int const vibe = (int)ship->m_VibeID; // [ESP+0x50], +0x104
                    unsigned affiliation = 0;                        // [ESP+0x44]
                    Reputation::Vibe::GetAffiliation(vibe, affiliation, false);
                    unsigned const affiliationCard = Reputation::GetInfoCard(affiliation);
                    if (affiliationCard != 0)
                    {
                        wcscat(g_NNTextScratchB, g_LineBreak);
                        infoIDs = affiliationCard;
                    }
                }
            }
        }

        // A waypoint -- the player's own is numbered (ids 0x465), a
        // route's shows its marker.
        if ((typeBits & OBJ_WAYPOINT) != 0)
        {
            unsigned char userWaypoint = 0; // [ESP+0x1f]
            int waypointIndex = 0;           // [ESP+0x18]
            // ECX = DAT_00674bc8, used untested as in retail.
            if (GetHUDWaypoint()->GetWaypointEntry(&userWaypoint, &waypointIndex))
            {
                if (userWaypoint != 0)
                {
                    GetIDsStringWWithRawFallback(IDS_PLAYER_WAYPOINT, g_NNTextScratchA, capacity);
                    wcscat(g_NNTextScratchB, g_NNTextScratchA);
                    FormatPercentLine(g_NNTextScratchA, waypointIndex + 1);
                    wcscat(g_NNTextScratchB, g_NNTextScratchA);
                }
                else
                {
                    BestPathWaypoint* const waypoint = BestPathGetWaypoint(waypointIndex);
                    if (waypoint != nullptr)
                    {
                        FmtStrSprintf(&waypoint->m_Marker, g_NNTextScratchA, capacity);
                        wcscat(g_NNTextScratchB, g_NNTextScratchA);
                        wcscat(g_NNTextScratchB, g_LineBreak);
                    }
                }
            }
        }

        // Loot -- the text so far becomes the title, and the infocard
        // is the contents' good's (+0x8c), or the contents archetype's ids_info (+0x18).
        if ((typeBits & OBJ_LOOT) != 0)
        {
            m_Title->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB), 0);
            CObject const* const loot = object->Cobject();
            if (loot != nullptr && IsObjectClass(loot, CObject::CLASS_LOOT))
            {
                Archetype::CEquipmentArchetype const* const contents =
                    static_cast<CLoot const*>(loot)->m_ContentsArch; // +0xec
                if (contents != nullptr)
                {
                    CGoodInfo const* const good = GoodList::FindByArchetype(contents->m_Nickname.m_ID);
                    if (good != nullptr)
                        infoIDs = (unsigned)good->m_IDsInfo;
                    else
                        infoIDs = (unsigned)contents->m_IDsInfo;
                }
            }
        }

        // The collected lines, then the kept infocard.
        if (g_NNTextScratchB[0] != L'\0')
            AppendScratchB(card);
        if (infoIDs != 0)
            LoadIDsIntoRdl(infoIDs, card);

        // A CEqObj's own infocard (Reputation::Vibe::GetInfocard), and
        // with an infocard map entry and a dock base the base goods sections by the visit bits.
        CObject const* const owner = object->Cobject();
        if (owner != nullptr && IsObjectClass(owner, CObject::CLASS_EQ_OBJ))
        {
            CEqObj const* const eqObj = static_cast<CEqObj const*>(owner);
            int const vibe = (int)eqObj->m_VibeID; // [ESP+0x34]
            unsigned infocard = 0;                            // [ESP+0x10]
            Reputation::Vibe::GetInfocard(vibe, infocard);
            if (infocard != 0)
            {
                LoadIDsIntoRdl(infocard, card);
                AppendText(card, g_LineBreak);
                unsigned const dockBase = eqObj->m_DockingBaseID; // ESI, +0x160
                InfocardMapEntry const* entry = nullptr;      // [ESP+0x34]
                if (InfocardMapFind(infocard, &entry) && dockBase != 0)
                {
                    // The visit bits alone pick the sections here.
                    unsigned char const commodities = (visit & VISIT_COMMODITIES) != 0 ? 1 : 0; // [ESP+0x20]
                    unsigned char const equipment = (visit & VISIT_EQUIPMENT) != 0 ? 1 : 0;   // [ESP+0x24]
                    unsigned char const ships = (visit & VISIT_SHIPS) != 0 ? 1 : 0;    // [ESP+0x18]
                    NNHelpAppendBaseGoods(&card, dockBase, commodities, equipment, ships);
                    AppendText(card, g_LineBreak);
                    if ((visit & VISIT_EXTRA_INFO) != 0 && entry->extraIDs != 0)
                    {
                        LoadIDsIntoRdl((unsigned)entry->extraIDs, card);
                        AppendText(card, g_LineBreak);
                    }
                }
            }
        }

        // The pilot name's buffer (CRT free).
        if (pilot.m_Text != nullptr)
            free(pilot.m_Text);
    }

    // The text replaced by the card and scrolled to the top.
    m_Text->ClearContent();     // FUN_0057b370
    m_Text->AppendContent(card); // FUN_0057b3e0
    m_Text->ScrollToTop();      // FUN_00579a40
}
