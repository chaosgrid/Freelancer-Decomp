// The information window: what the player knows of the targeted object, or else of the base or
// system the player is in. It shares NN_Inventory's CHAR_infowindow.cmp mesh.
//
// Opened by the NeuroNet "info" main button (NNMainButton.cpp); the HUD target panel's view
// change refills it with the viewed object while it is open.
//
// Retail: freelancer.exe, class NN_Help.

#pragma once

#include "Interface/WinControl.h"
#include "Common/RenderDisplayList.h"

#include "NeuroNet/Economy/BaseMarket.h"

#include <list>
#include <stddef.h>
#include <stdint.h>

class RenderDisplayList;
class CRichTextWin;
struct IObjRW;

class CNNHelp : public CWinControl
{
public:
    CNNHelp() = default;

    // The mesh, the close button, the title and the text; then
    // the text: the ship's current target when there is one (and the player is in space), else
    // the base the player is docked at (its system, its infocard, the base goods sections) or,
    // in space, the system, the sector and the zone the player is in. CWin3D's Create last.
    bool Create(CWin3D* newParent, void* data) override;
    // WIN_MSG_HIDE removes the window from its parent and deletes it
    // (every child first); anything else is CWinControl's ProcessMessage.
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;
    // A click (WIN_NOTIFY_CLICK) on the close button closes the main button's panel and returns
    // 1; everything else returns 0 (CWinControl's SetProperty is not called).
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // Fill the title and the text with what the player knows
    // of object: its name (or, never visited, its type and ids 0xd6ef), pilot, attitude, hull,
    // shield, group, affiliation, waypoint number, the base goods sections of its dock base and
    // the infocards. Nothing at all for a null object, one without a CObject, or a non-CSimple.
    // Callers: Create, the target HUD.
    void ShowObjectInfo(IObjRW* object);

private:
    CWinControl* m_CloseButton;  // "PlayerInfoCloseButton"
    CRichTextWin* m_Text;        // "PlayerInfoText"
    CWinControl* m_Title;        // "PlayerInfoTitle"
    // The original has a dword here that nothing writes or reads.

private:
    CNNHelp(CNNHelp const&) = delete;
    CNNHelp& operator=(CNNHelp const&) = delete;
};

// The base goods sections of an info card, appended to card for baseID (nothing, not even the
// style, when no flag is set): a CStyleNode TEXT_STYLE_BODY, then
//   commodities: title IDS_COMMODITIES_SELLING -- every stocked commodity sold at or below its
//                good_buy price, with the price; title IDS_COMMODITIES_BUYING -- every good of
//                GoodList whose price here is at or above its good_sell price, with the price;
//   equipment:   title IDS_EQUIPMENT_FOR_SALE -- every stocked piece of equipment except
//                ammunition (HP_TYPE_MUNITION);
//   ships:       title IDS_SHIPS_FOR_SALE -- every ship for sale (ships first in the card).
// Each list ends with IDS_NONE_DASHED when it named nothing. The prices come from a market
// filled for the occasion with the base's price variance (a random draw in ClientMarketFill).
// Callers: CNNHelp::Create, CNNHelp::ShowObjectInfo, the nav map's info card.
void NNHelpAppendBaseGoods(RenderDisplayList* card, unsigned baseID, unsigned char commodities,
                           unsigned char equipment, unsigned char ships);

// Orders goods by the equipment name of each good (_wcsicmp, bubble passes until one swaps
// nothing); a good without equipment sorts as an empty name. The nodes are rebuilt in the new
// order. Caller: NNHelpAppendBaseGoods (twice).
void NNHelpSortGoodsByName(std::list<ClientMarketGood const*>* goods);
