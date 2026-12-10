// The information window's Create, message handling and ShowObjectInfo, with the base goods
// sections (NNHelpAppendBaseGoods) that the nav map's info card reuses. See NNHelp.h.
//
// Retail: freelancer.exe, class NN_Help.

#include "NNHelp.h"

#include "NeuroNet/Chat/ChatInit.h"
#include "NeuroNet/Missions/BestPath.h"
#include "Core/Player.h"
#include "NeuroNet/Economy/BaseMarket.h"
#include "Space/Objects/GameObj.h"
#include "Common/Loot.h"
#include "Space/Objects/ClientObjDB.h"
#include "Space/HUD/HUD_Core.h"
#include "Space/HUD/HUDTarget.h"
#include "Space/HUD/HUD_Waypoint.h"
#include "Common/Fonts/IDsRdl.h"
#include "Common/Fonts/IDsStrings.h"
#include "NeuroNet/Economy/InfocardMap.h"
#include "GameFlow/LocationController.h"
#include "Common/MiscUtil.h"
#include "Space/Environment/MissionCreatedSolars.h"
#include "NNModal.h"
#include "NeuroNet/NavMap/NNNavMap.h"
#include "Interface/Controls/NNButtonControl.h"
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Controls/TextScratch.h"
#include "Space/PlayerBehavior.h"
#include "Interface/Controls/RichDisplay.h"
#include "Space/Environment/StarSys.h"
#include "Interface/Win3D.h"
#include "Interface/WinFactory.h"

#include "Common/Archetype.h"
#include "Common/Object.h"
#include "Common/GoodList.h"
#include "Common/IObjInspectImpl.h"
#include "Common/FLIDMaker.h"
#include "Common/Reputation.h"
#include "Common/Universe.h"
#include "Resources/StringIDs.h"

#include <list>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>
#include <wchar.h>
#include <windows.h>

CWinfactory<CNNHelp> g_NNHelpFactory("NN_Help");

// Types and helpers local to this file.
namespace
{
    char const g_InfoWindowMesh[] = "Interface\\NeuroNet\\Inventory\\CHAR_infowindow.cmp";
    char const g_CloseButtonMesh[] = "Interface\\NeuroNet\\Inventory\\x.3db";

    wchar_t const g_LineBreak[] = L"\n";
    wchar_t const g_DoubleLineBreak[] = L"\n\n";
    wchar_t const g_EmptyParagraph[] = L"<RDL><TEXT><PARA/></TEXT></RDL>";
    wchar_t const g_TitleTail[] = L"\n    ";
    wchar_t const g_ItemTail[] = L"\n     ";
    wchar_t const g_PriceLead[] = L" ";

    // The id of the ship's target, kept by Create between its head and its text; nothing else
    // reads or writes them.
    unsigned g_NNHelpPendingTargetID = 0;
    unsigned char g_NNHelpPendingTarget = 0;

    // Appends the second scratch buffer to card as text.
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
        // A clone of the style node goes into the card.
        CStyleNode style(styleID);
        RdlAppendNode(card, style.Clone());
    }

    // The header NNHelpAppendBaseGoods writes before each of its four lists: TEXT_STYLE_CARD_TITLE,
    // a line break, the title ids, the title tail and TEXT_STYLE_BODY.
    void AppendSectionTitle(RenderDisplayList& card, unsigned titleIDs)
    {
        AppendStyle(card, TEXT_STYLE_CARD_TITLE);
        AppendText(card, g_LineBreak);
        LoadIDsIntoRdl(titleIDs, card);
        AppendText(card, g_TitleTail);
        AppendStyle(card, TEXT_STYLE_BODY);
    }

    // One priced line: the name, then " " + the grouped price + the item tail.
    void AppendPricedItem(RenderDisplayList& card, unsigned nameIDs, float price)
    {
        LoadIDsIntoRdl(nameIDs, card);
        FormatGroupedNumber(g_NNTextScratchA, (int)price, -1);
        wcscpy(g_NNTextScratchB, g_PriceLead);
        wcscat(g_NNTextScratchB, g_NNTextScratchA);
        wcscat(g_NNTextScratchB, g_ItemTail);
        AppendScratchB(card);
    }

    // The ids string of ids into out (chars wide characters); out is emptied when there is
    // none.
    void IDsIntoOrEmpty(unsigned ids, wchar_t* out, int chars)
    {
        if (GetIDsStringWWithRawFallback(ids, out, chars) == 0)
            out[0] = L'\0';
    }

    // The original formats these lines with "%d%\n". Its CRT drops a '%' followed by a
    // character that is no conversion and writes that character, so it prints the number and a
    // line break, no percent sign. Today's CRT rejects "%\n" as an invalid conversion, so the
    // same output is spelled "%d\n".
    void FormatPercentLine(wchar_t* out, int value)
    {
        _swprintf(out, L"%d\n", value);
    }

    // NNHelpSortGoodsByName's record: the entry and its index into the name buffer.
    struct NNHelpNameSortRecord
    {
        ClientMarketGood const* Entry;
        int NameIndex;
    };
} // namespace

// Retail: 0x00475dd0
void NNHelpSortGoodsByName(std::list<ClientMarketGood const*>* goods)
{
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
        records[index].Entry = entry;
        records[index].NameIndex = index;
        Archetype::CEquipmentArchetype const* const equip =
            Archetype::GetEquipment(Good2Arch(entry->Info.GoodID));
        wchar_t* const name = &names[(size_t)index * 0x40];
        if (equip == nullptr)
            name[0] = L'\0';
        else
            GetIDsStringWWithRawFallback((unsigned)equip->IDsName, name, 0x40);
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
            if (_wcsicmp(&names[(size_t)a.NameIndex * 0x40],
                         &names[(size_t)b.NameIndex * 0x40]) <= 0)
                continue;

            NNHelpNameSortRecord const saved = a;
            a = b;
            b = saved;
            sorted = false;
        }
    }

    goods->clear();
    for (int out = 0; out < count; ++out)
        goods->push_back(records[out].Entry);
}

// Retail: 0x00476080
void NNHelpAppendBaseGoods(RenderDisplayList* card, unsigned baseID, unsigned char commoditiesFlag,
                           unsigned char equipment, unsigned char ships)
{
    if (commoditiesFlag == 0 && equipment == 0 && ships == 0)
        return;

    AppendStyle(*card, TEXT_STYLE_BODY);

    // A market of the base's goods, priced with its variance (the
    // BaseData is used untested, as in the original).
    BaseData* const base = BaseDataListGet()->GetBaseData(baseID);
    ClientMarket market;
    ClientMarketFill(&market, base->PriceVariance, base);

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
            // The package good's hull good, its ship archetype and its ids_name; no null tests.
            CGoodInfo const* const package = GoodList::FindByID((*it)->Info.GoodID);
            CGoodInfo const* const hull = GoodList::FindByID(package->HullGoodID);
            Archetype::CShipArchetype const* const ship = Archetype::GetShip(hull->ShipArchID);
            LoadIDsIntoRdl((unsigned)ship->IDsName, *card);
            AppendText(*card, g_ItemTail);
            ++listed;
        }
        if (listed == 0)
            LoadIDsIntoRdl(IDS_NONE_DASHED, *card);
    }

    if (commoditiesFlag != 0)
    {
        // The base's stocked commodities (category 0), by name, that sell
        // here at or below their good_buy price.
        AppendSectionTitle(*card, IDS_COMMODITIES_SELLING);
        std::list<ClientMarketGood const*> commodities;
        ClientMarketCollectCategory(&market, &commodities, 0);
        NNHelpSortGoodsByName(&commodities);
        int listed = 0;
        for (std::list<ClientMarketGood const*>::iterator it = commodities.begin();
             it != commodities.end(); ++it)
        {
            ClientMarketGood const* const entry = *it;
            if (entry->Stock <= 0)
                continue;
            unsigned const arch = Good2Arch(entry->Info.GoodID);
            Archetype::CEquipmentArchetype const* const equip = Archetype::GetEquipment(arch);
            CGoodInfo const* const info = GoodList::FindByArchetype(arch);
            float const price = ClientMarketGetPrice(&market, info->ID);
            // x87: skipped when the price is greater or unordered; listed when less or equal.
            if (!(price <= info->GoodBuyPrice))
                continue;
            AppendPricedItem(*card, (unsigned)equip->IDsName, price);
            ++listed;
        }
        if (listed == 0)
            LoadIDsIntoRdl(IDS_NONE_DASHED, *card);

        // Every good of GoodList (a copy of its list) with an archetype whose price here is at
        // or above its good_sell price.
        AppendSectionTitle(*card, IDS_COMMODITIES_BUYING);
        std::list<CGoodInfo*> const* const allGoods = GoodListGet()->GetList();
        std::list<CGoodInfo*> candidates(allGoods->begin(), allGoods->end());
        listed = 0;
        for (std::list<CGoodInfo*>::iterator it = candidates.begin(); it != candidates.end(); ++it)
        {
            CGoodInfo const* const good = *it;
            if (good->ArchID == 0)
                continue;
            Archetype::CEquipmentArchetype const* const equip = Archetype::GetEquipment(good->ArchID);
            CGoodInfo const* const info = GoodList::FindByArchetype(good->ArchID);
            float const price = ClientMarketGetPrice(&market, info->ID);
            // x87: skipped when the price is less or unordered; listed when greater or equal.
            if (!(price >= info->GoodSellPrice))
                continue;
            AppendPricedItem(*card, (unsigned)equip->IDsName, price);
            ++listed;
        }
        if (listed == 0)
            LoadIDsIntoRdl(IDS_NONE_DASHED, *card);
    }

    // The base's stocked equipment (category 1), by name, without
    // ammunition (GetHPType HP_TYPE_MUNITION).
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
        if (entry->Stock <= 0)
            continue;
        Archetype::CEquipmentArchetype const* const equip =
            Archetype::GetEquipment(Good2Arch(entry->Info.GoodID));
        if (equip->GetHPType() == HP_TYPE_MUNITION)
            continue;
        LoadIDsIntoRdl((unsigned)equip->IDsName, *card);
        AppendText(*card, g_ItemTail);
        ++listed;
    }
    if (listed == 0)
        LoadIDsIntoRdl(IDS_NONE_DASHED, *card);
}

// Retail: 0x00474b90
bool CNNHelp::Create(CWin3D* newParent, void* data)
{
    // In space, the id of the player ship's target is kept for the text below.
    if (g_NNHelpPendingTarget == 0 && !IsPlayerDocked())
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
                        g_NNHelpPendingTargetID = target->GetID();
                        g_NNHelpPendingTarget = 1;
                    }
                }
            }
        }
    }

    // The window mesh and the hit box from it.
    SetMesh(g_InfoWindowMesh, 0);
    WinControlHalfExtentsFromMesh(&HalfExtents, &m_MeshHolder);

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
                                  1.65f, IDS_CURRENT_INFORMATION, FONT_ALIGN_CENTER, 0, 1);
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
        // The strid_name of the player's system.
        int systemName = 0;
        Universe::ISystem const* const system = Universe::GetSystem(GetPlayerStarSystemID());
        if (system != nullptr)
            systemName = system->GetStridName();

        RenderDisplayList card;
        AppendStyle(card, TEXT_STYLE_BODY);

        if (IsPlayerDocked())
        {
            // The base's strid_name; nothing more without it or the
            // system's.
            int const baseName = GetClientCurrentBaseStridName();
            if (baseName != 0 && systemName != 0)
            {
                // ids 0x55c formatted with the base name and the system
                // name, each loaded into one half of the first scratch buffer.
                wchar_t format[0x80];
                GetIDsStringWWithRawFallback(IDS_BASE_AND_SYSTEM_FORMAT, format, 0x80);
                int const half = g_NNTextScratchCapacity / 2;
                wchar_t* const secondHalf = &g_NNTextScratchA[half];
                GetIDsStringWWithRawFallback((unsigned)baseName, g_NNTextScratchA,
                                             half);
                GetIDsStringWWithRawFallback((unsigned)systemName, secondHalf, half);
                _swprintf(g_NNTextScratchB, format, g_NNTextScratchA, secondHalf);
                AppendScratchB(card);

                // The system object that is the player's base.
                unsigned char visitFlags = 0;
                unsigned const baseID = GetPlayerBaseID();
                int idsInfo = 0;
                bool show = false;
                // Shared by both passes.
                Universe::SystemObject object;
                unsigned const count = (unsigned)system->GetObjectCount();

                // The visit bits of a matching object: its "visit" byte OR the visit-map flags of
                // its nickname. When the nickname has no visit-map entry the original ORs in an
                // uninitialized byte; here it ORs 0.
                // Returns whether the object carries an ids_info (the show path).
                auto takeMatch = [&visitFlags, &idsInfo](Universe::SystemObject const& match)
                {
                    visitFlags = match.Visit;
                    idsInfo = match.IDsInfo;
                    unsigned char mapFlags = 0;
                    GetPlayerVisitFlags(CreateID(match.Nickname.Data), &mapFlags, 0, 0);
                    visitFlags = (unsigned char)(visitFlags | mapFlags);
                    return idsInfo != 0;
                };

                // First pass, an object whose "base" is baseID.
                // A match without an ids_info ends the pass and falls into the second one.
                for (unsigned index = 0; index < count; ++index)
                {
                    if (system->GetSystemObject(index, &object) && object.BaseID == baseID)
                    {
                        show = takeMatch(object);
                        break;
                    }
                }
                // Second pass, an object that docks with baseID.
                if (!show)
                {
                    for (unsigned index = 0; index < count; ++index)
                    {
                        if (system->GetSystemObject(index, &object) && object.DockWith == baseID)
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
                        if (g_MissionCreatedSolars[index].BaseID == baseID)
                        {
                            idsInfo = g_MissionCreatedSolars[index].IDsInfo;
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
                    InfocardMapEntry const* entry = nullptr;
                    unsigned char commodities = 0;
                    unsigned char equipment = 0;
                    unsigned char ships = 0;
                    if (InfocardMapFind((unsigned)idsInfo, &entry))
                    {
                        // A section only when the visit bit and the
                        // entry's value for it are both set.
                        if ((visitFlags & VISIT_COMMODITIES) != 0 && entry->ShowCommodities != 0)
                            commodities = 1;
                        if ((visitFlags & VISIT_EQUIPMENT) != 0 && entry->ShowEquipment != 0)
                            equipment = 1;
                        if ((visitFlags & VISIT_SHIPS) != 0 && entry->ShowShips != 0)
                            ships = 1;
                        NNHelpAppendBaseGoods(&card, baseID, commodities, equipment, ships);

                        // The entry's extra infocard after an empty
                        // paragraph.
                        if ((visitFlags & VISIT_EXTRA_INFO) != 0 && entry->ExtraIDs != 0)
                        {
                            AppendText(card, g_EmptyParagraph);
                            LoadIDsIntoRdl((unsigned)entry->ExtraIDs, card);
                        }
                    }
                }
            }
        }
        else
        {
            // In space -- the system's name, IDS_SYSTEM_COMMA and the sector,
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
                // The original also passes the capacity as a third argument, which
                // NavMapSectorName does not read.
                NavMapSectorName(&player->GetPosition(), g_NNTextScratchA);
                wcscat(g_NNTextScratchB, g_NNTextScratchA);
                AppendScratchB(card);

                // The zone the player is in.
                Universe::IZone const* const zone = NavMapZoneAt(
                    system, &player->GetPosition(), 1, 0, 0);
                if (zone != nullptr)
                {
                    // Its name after two line breaks, then its ids_info after an empty
                    // paragraph.
                    AppendText(card, g_DoubleLineBreak);
                    LoadIDsIntoRdl((unsigned)zone->GetName(), card);
                    AppendText(card, g_EmptyParagraph);
                    LoadIDsIntoRdl((unsigned)zone->GetIDsInfo(), card);
                }
            }
        }

        // The text replaced by the card, the card destroyed.
        m_Text->ClearContent();
        m_Text->AppendContent(card);
    }

    SetOffset(0.0f, 0.0f, 0.0f);
    SetPosition(&Placement.translation);
    return CWin3D::Create(newParent, data);
}

// Retail: 0x00475430
bool CNNHelp::ProcessMessage(unsigned msg, unsigned a, unsigned b)
{
    if (msg != WIN_MSG_HIDE)
        return CWinControl::ProcessMessage(msg, a, b);

    // Out of the parent (no parent test), then the whole subtree deleted.
    CWin3D::Reparent(this, nullptr);
    CWin3D::DeleteTree(this);
    return true;
}

// Retail: 0x00475400
intptr_t CNNHelp::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    (void)b;
    if (msg == WIN_NOTIFY_CLICK && a == reinterpret_cast<uintptr_t>(m_CloseButton))
    {
        NNMainButtonOnModalOpen();
        return 1;
    }
    return 0;
}

// Retail: 0x004754a0
void CNNHelp::ShowObjectInfo(IObjRW* object)
{
    // A CSimple or nothing.
    if (object == nullptr)
        return;
    CObject const* const target = object->Cobject();
    if (target == nullptr)
        return;
    if (!IsObjectClass(target, CObject::CLASS_SIMPLE))
        return;
    CSimple const* const simple = static_cast<CSimple const*>(target);

    unsigned const typeBits = simple->GetType();
    unsigned infoIDs = 0;
    RenderDisplayList card;
    AppendStyle(card, TEXT_STYLE_BODY);

    unsigned char const visit = HUDObjectVisitFlags(target);
    g_NNTextScratchB[0] = L'\0';
    wchar_t name[0x80];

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

        // The pilot (IDS_PILOT).
        IObjRW* const player = GetPlayerObjRW();
        HUDWideText pilot = {nullptr, 0};
        GetShipPilotName(target, &pilot);
        if (pilot.Text != nullptr && pilot.Text[0] != L'\0')
        {
            GetIDsStringWWithRawFallback(IDS_PILOT, g_NNTextScratchA, capacity);
            wcscat(g_NNTextScratchB, g_NNTextScratchA);
            wcscat(g_NNTextScratchB, pilot.Text);
            wcscat(g_NNTextScratchB, g_LineBreak);
        }

        // The attitude towards the player (IDS_ATTITUDE, then 0x466
        // hostile / 0x467 neutral / 0x468 friendly).
        if (player != nullptr && (typeBits & (OBJ_SHIP_MASK | OBJ_STATION)) != 0)
        {
            int const attitude = GetAttitudeClass(player, object);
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
            // The hull (IDS_HEALTH): hit / max * 100, truncated. The x87 divide and multiply
            // are carried in double; only max is rounded to float.
            float const maxHitPts = simple->GetMaxHitPts();
            int const hull = (int)((double)simple->GetHitPts() /
                                              (double)maxHitPts * 100.0);
            GetIDsStringWWithRawFallback(IDS_HEALTH, g_NNTextScratchA, capacity);
            wcscat(g_NNTextScratchB, g_NNTextScratchA);
            FormatPercentLine(g_NNTextScratchA, hull);
            wcscat(g_NNTextScratchB, g_NNTextScratchA);

            // A CEqObj's shield (IDS_SHIELD) when its capacity is above 0.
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

            // A ship's group (IDS_FACTION + CShip::GetGroupName), and the
            // affiliation's infocard kept for the text.
            if (IsObjectClass(target, CObject::CLASS_SHIP))
            {
                CShip const* const ship = static_cast<CShip const*>(target);
                unsigned const group = ship->GetGroupName();
                if (group != 0)
                {
                    GetIDsStringWWithRawFallback(IDS_FACTION, g_NNTextScratchA, capacity);
                    wcscat(g_NNTextScratchB, g_NNTextScratchA);
                    wchar_t groupName[0x80];
                    IDsIntoOrEmpty(group, groupName, 0x80);
                    wcscat(g_NNTextScratchB, groupName);
                    wcscat(g_NNTextScratchB, g_LineBreak);

                    int const vibe = (int)ship->GetVibe();
                    unsigned affiliation = 0;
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

        // A waypoint -- the player's own is numbered (IDS_PLAYER_WAYPOINT), a
        // route's shows its marker.
        if ((typeBits & OBJ_WAYPOINT) != 0)
        {
            unsigned char userWaypoint = 0;
            int waypointIndex = 0;
            // The waypoint HUD instance is used untested, as in the original.
            if (CHUD_Waypoint::GetInstance()->GetWaypointEntry(&userWaypoint, &waypointIndex))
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
                        waypoint->Marker.Sprintf(g_NNTextScratchA, capacity);
                        wcscat(g_NNTextScratchB, g_NNTextScratchA);
                        wcscat(g_NNTextScratchB, g_LineBreak);
                    }
                }
            }
        }

        // Loot -- the text so far becomes the title, and the infocard
        // is the contents' good's, or else the contents archetype's ids_info.
        if ((typeBits & OBJ_LOOT) != 0)
        {
            m_Title->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB), 0);
            CObject const* const loot = object->Cobject();
            if (loot != nullptr && IsObjectClass(loot, CObject::CLASS_LOOT))
            {
                Archetype::CEquipmentArchetype const* const contents =
                    static_cast<CLoot const*>(loot)->ContentsArch();
                if (contents != nullptr)
                {
                    CGoodInfo const* const good = GoodList::FindByArchetype(contents->Nickname.ID);
                    if (good != nullptr)
                        infoIDs = (unsigned)good->IDsInfo;
                    else
                        infoIDs = (unsigned)contents->IDsInfo;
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
            int const vibe = (int)eqObj->GetVibe();
            unsigned infocard = 0;
            Reputation::Vibe::GetInfocard(vibe, infocard);
            if (infocard != 0)
            {
                LoadIDsIntoRdl(infocard, card);
                AppendText(card, g_LineBreak);
                unsigned const dockBase = eqObj->GetBase();
                InfocardMapEntry const* entry = nullptr;
                if (InfocardMapFind(infocard, &entry) && dockBase != 0)
                {
                    // The visit bits alone pick the sections here.
                    unsigned char const commodities = (visit & VISIT_COMMODITIES) != 0 ? 1 : 0;
                    unsigned char const equipment = (visit & VISIT_EQUIPMENT) != 0 ? 1 : 0;
                    unsigned char const ships = (visit & VISIT_SHIPS) != 0 ? 1 : 0;
                    NNHelpAppendBaseGoods(&card, dockBase, commodities, equipment, ships);
                    AppendText(card, g_LineBreak);
                    if ((visit & VISIT_EXTRA_INFO) != 0 && entry->ExtraIDs != 0)
                    {
                        LoadIDsIntoRdl((unsigned)entry->ExtraIDs, card);
                        AppendText(card, g_LineBreak);
                    }
                }
            }
        }

        // The pilot name's buffer (CRT free).
        if (pilot.Text != nullptr)
            free(pilot.Text);
    }

    // The text replaced by the card and scrolled to the top.
    m_Text->ClearContent();
    m_Text->AppendContent(card);
    m_Text->ScrollToTop();
}
