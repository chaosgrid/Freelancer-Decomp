// The repair window of a base: nine rows over what the player can have repaired (the hull, the
// damaged collision groups and the damaged equipment), each with a check box, icon, name, price
// and health bar; the OK button charges the checked rows' total.
//
// Retail: freelancer.exe, Client\nn\NN_Repair.cpp, class NN_Repair.

#pragma once

#include "Interface/EventHandler.h"
#include "Interface/WinControl.h"

#include <stddef.h>
#include <stdint.h>
#include <vector>

class CUIScroll;

// RepairItem::Kind.
enum RepairItemKind
{
    REPAIR_ITEM_HULL = 0,
    REPAIR_ITEM_COLLISION_GROUP = 1,
    REPAIR_ITEM_EQUIPMENT = 2
};

// One entry of the repair list; PopulateList builds it on the stack.
struct RepairItem
{
    int Kind;                   // a RepairItemKind
    unsigned short ID;          // CollisionGroupDesc::ID / EquipDesc::ID (0 for the hull)
    int NameIDs;
    int Cost;                   // credits
    int HealthPercent;          // (int)(health * 100)
    char const* IconMesh;       // equipment only
    char const* IconMaterial;   // equipment only
    unsigned char Selected;
};

class CNNRepair : public CWinControl, public CEventHandler
{
public:
    CNNRepair();
    ~CNNRepair() override;

    // Every control, then Win3D's Create. The list is filled by
    // the first Update (the revisions start at -1).
    bool Create(CWin3D* newParent, void* data) override;
    // Closes without a base; otherwise Win3D's Update and, when the
    // player's equipment, collision groups or hull moved, the list rebuilt.
    void Update() override;
    // The OK button against the credits, the row layers and the three
    // frame columns, then WinControl's Draw.
    void Draw() override;
    // Clicks (WIN_NOTIFY_CLICK), hover (WIN_NOTIFY_HIGHLIGHT / WIN_NOTIFY_UNHIGHLIGHT), a check
    // box (WIN_NOTIFY_TOGGLED), scroll (WIN_NOTIFY_SCROLL_VALUE), a move
    // (WIN_PROP_PLACE_AT_OFFSET), close (WIN_PROP_CLOSE_FROM_OUTSIDE); returns 0.
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // USER_STACKABLE_CANCEL closes the window.
    bool OnEvent(unsigned msgID) override;

    // Whether anything of the player's ship is damaged: the hull, a collision group, or an item
    // (other than hp class 1) whose health is not 1. Called by the NavBar.
    static bool PlayerNeedsRepair();

private:
    std::vector<RepairItem> m_Items;
    int m_ScrollOffset;                    // first item in row 0
    CWinControl* m_OkButton;                // "RepairOkButton"
    CWinControl* m_CancelButton;            // "RepairCancelButton"
    CWinControl* m_CheckBoxes[9];           // "RepairCheckBox%d"
    CWinControl* m_CheckBoxFrames[9];       // "RepairCheckBoxFrame%d"
    CWinControl* m_IconFrames[9];           // "RepairIconFrames%d"
    CWinControl* m_SmallIcons[9];           // "RepairSmallIcons%d"
    CWinControl* m_TextAreas[9];            // "RepairTextArea%d"
    CWinControl* m_ItemNames[9];            // "RepairItemName%d"
    CWinControl* m_ItemPrices[9];           // "RepairItemPrice%d"
    CWinControl* m_ItemDamages[9];          // "RepairItemDamage%d"
    CUIScroll* m_Scroll;                    // "RepairScroll"
    CWinControl* m_ToggleChecks;            // "RepairToggleChecks"
    CWinControl* m_TotalCost;               // "RepairTotalCost"
    CWinControl* m_RepairText;              // "m_RepairText"
    CWinControl* m_PlayerCash;              // "RepairPlayerCash"
    CWinControl* m_NotEnoughCash;           // "RepairNotEnoughCash"
    int m_Hovered;                         // row under the mouse, -1 none
    unsigned m_EquipRevision;              // GetPlayerEquipRevision() when the list was built
    unsigned m_CollisionRevision;          // GetPlayerCollisionRevision() when the list was built
    float m_HealthScale;                   // GetPlayerHealthScale() when the list was built

private:
    // The list rebuilt from the player's hull, collision groups and equipment,
    // and the scroll range.
    void PopulateList();
    // The nine rows filled from m_ScrollOffset.
    void RefreshRows();
    // Pay for the checked items and ask the server to repair them.
    void DoRepair();
    // The checked items' cost.
    int SelectedTotal() const;
    // SelectedTotal() into m_TotalCost.
    void ShowTotalCost();
    // The player's credits into m_PlayerCash.
    void ShowPlayerCash();

    CNNRepair(CNNRepair const&) = delete;
    CNNRepair& operator=(CNNRepair const&) = delete;
};
