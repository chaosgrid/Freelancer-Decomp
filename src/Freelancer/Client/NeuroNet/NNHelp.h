// The information window: what the player knows of the targeted object, or else of the base or
// system the player is in. It shares NN_Inventory's CHAR_infowindow.cmp mesh.
//
// Opened by the NeuroNet "info" main button (NNMainButton.cpp); the HUD target panel's view
// change (FUN_004e4690) refills it with the viewed object while it is open.
//
// Retail: freelancer.exe, class NN_Help.

#pragma once

// RTTI .?AVNN_Help@@ : WinControl. operator_new(0x33c); the ctor is inlined in the factory's
// Create. The IDataViewOwner face +0x7c has its own copy (0x005d0abc) of WinControl's two slots.
// WINFACTORY<NN_Help> DAT_0066dc18: static init LAB_00474b60, Create FUN_004770e0.
//
// vftable 0x005d0acc; scalar deleting dtor FUN_0055e9f0 (shared by ICF; NN_Help has no
// destructor body of its own).
//
// Layout: retail's -- WinControl (0x32c) and four dwords.

#include "Interface/WinControl.h"
#include "Common/RenderDisplayList.h"

#include "NeuroNet/Economy/BaseMarket.h" // ClientMarketGood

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

    // slot 9 FUN_00474b90 (RET 8) -- the mesh, the close button, the title and the text; then
    // the text: the ship's current target when there is one (and the player is in space), else
    // the base the player is docked at (its system, its infocard, the base goods sections) or,
    // in space, the system, the sector and the zone the player is in. Win3D's Create last.
    bool Create(CWin3D* newParent, void* data) override;
    // slot 23 LAB_00475430 (RET 0xc) -- 0xef02 removes the window from its parent and deletes it
    // (every child first); anything else is WinControl's ProcessMessage.
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;
    // slot 42 LAB_00475400 (RET 0xc) -- a click (0x26) on the close button closes the NeuroNet
    // screen (FUN_0045a460) and returns 1; everything else returns 0 (WinControl's SetProperty
    // is not called).
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // FUN_004754a0 (thiscall, RET 4) -- fill the title and the text with what the player knows
    // of Object: its name (or, never visited, its type and ids 0xd6ef), pilot, attitude, hull,
    // shield, group, affiliation, waypoint number, the base goods sections of its dock base and
    // the infocards. Nothing at all for a null Object, one without a CObject, or a non-CSimple.
    // Callers: Create, HUD_Target.
    void ShowObjectInfo(IObjRW* object);

    CWinControl* m_CloseButton;  // +0x32c "PlayerInfoCloseButton"
    CRichTextWin* m_Text;        // +0x330 "PlayerInfoText"
    CWinControl* m_Title;        // +0x334 "PlayerInfoTitle"
    unsigned Field_0x338;     // +0x338 not written or read by any NN_Help code (the ctor leaves it unwritten)

private:
    CNNHelp(CNNHelp const&) = delete;
    CNNHelp& operator=(CNNHelp const&) = delete;
};

static_assert(offsetof(CNNHelp, m_CloseButton) == 0x32c, "NN_Help +0x32c");
static_assert(offsetof(CNNHelp, m_Text) == 0x330, "NN_Help +0x330");
static_assert(offsetof(CNNHelp, m_Title) == 0x334, "NN_Help +0x334");
static_assert(sizeof(CNNHelp) == 0x33c, "retail NN_Help is 0x33c bytes (operator_new 0x004770f8)");

// FUN_00476080 (cdecl) -- the base goods sections of an info card, appended to Card for BaseId
// (nothing, not even the style, when no flag is set): a StyleNode 0x9ca4, then
//   bCommodities: title 0x668 -- every stocked commodity sold at or below its good_buy price,
//                 with the price; title 0x667 -- every good of GoodList whose price here is at or
//                 above its good_sell price, with the price;
//   bEquipment:   title 0x66a -- every stocked piece of equipment except ammunition (hp type 3);
//   bShips:       title 0x669 -- every ship for sale (ships first in the card).
// Each list ends with ids 0x67b ("none") when it named nothing. The prices come from a market
// filled for the occasion with the base's price variance (a random draw, FUN_00437de0).
// Callers: NN_Help::Create, NN_Help::ShowObjectInfo, the nav map's info card FUN_00497970.
void NNHelpAppendBaseGoods(RenderDisplayList* card, unsigned baseID, unsigned char commodities,
                           unsigned char equipment, unsigned char ships);

// FUN_00475dd0 (cdecl) -- order Goods by the equipment name of each good (_wcsicmp, bubble
// passes until one swaps nothing); a good without equipment sorts as an empty name. The nodes
// are rebuilt in the new order. Caller: FUN_00476080 (twice).
void NNHelpSortGoodsByName(std::list<ClientMarketGood const*>* goods);
