// InventoryShipModel, the inventory window's ship model (NN_Inventory +0x330): the ship view with
// its labels, the ship archetype and the loadout shown; and the base market's resale values of a
// loadout and of a hull.
//
// Retail: freelancer.exe, FUN_004c6140..FUN_004c6f70 (the source file name is not known).

#pragma once

#include "Common/EquipDesc.h"

class CShipViewControl;
class CWinControl;

// The member at NN_Inventory+0x330 (ctor FUN_004c6140, dtor FUN_004c6200). No vftable and no
// RTTI; its methods sit at 0x004c6140..0x004c6f70. It pairs the ShipViewControl that shows the
// ship with the ship archetype and the loadout being shown (the player's, copied in by
// FUN_004c62b0), and the five ship-view labels BindControls looks up.
//
// Retail layout (0x2c):
//   +0x00 ShipViewControl* ("ShipView_Control")
//   +0x04 "ShipView_Name"  +0x08 "ShipView_DamageBar"  +0x0c "Shipview_Frame"
//   +0x10 "ShipView_Toggle"  +0x14 "ShipView_Info"      (all WinControl*)
//   +0x18 ship archetype id
//   +0x1c EquipDescList (VC6 std::list<EquipDesc>: allocator byte, head, size)
//   +0x28 byte -- FUN_004c62b0's second argument
struct InventoryShipModel
{
    // FUN_004c6140
    InventoryShipModel();
    // FUN_004c6200 (the list clear + node free; the byte and the view are left alone)
    ~InventoryShipModel();

    // FUN_004c6250 -- empty the loadout, +0x28 = 0, and clear the view's selection.
    void Clear();
    // FUN_004c62b0 (RET 8) -- show the ship ShipArchId with Source's loadout: reset the view,
    // store m_DPConnect, load the hull and Source into the view, rebuild the loadout sorted, stamp
    // each good's owner, refresh the name label and the damage bar.
    void LoadShip(EquipDescList const* source, unsigned char newDPConnect);
    // FUN_004c63e0 (RET 8) -- the ship's hold size and the space the loadout occupies.
    void GetCargoCapacityAndUsed(float* outCapacity, float* outUsed) const;
    // FUN_004c6430 (RET 8) -- take Count (0: all) of the loadout item Desc points at; false
    // when Desc is not an item of the loadout.
    bool RemoveItem(EquipDesc const* desc, int count);
    // FUN_004c64b0 (RET 0xc) -- add Count (0: Desc's) of Desc to the loadout, unequipped.
    bool AddItem(EquipDesc* desc, int count, bool playSound);
    // FUN_004c6530 (RET 0x10) -- mount Count (0: Desc's) of Desc on Hardpoint (the cargo bay or
    // one of the ship's hardpoints); false when it does not fit or the hardpoint is unknown.
    bool MountItem(EquipDesc* desc, CacheString const* hardpoint, int count, bool playSound);
    // FUN_004c6860 (RET 4, this unused) -- the UI sound of an equipment class.
    static void PlayMountSound(unsigned archID);
    // FUN_004c6910 (RET 8) -- move the loadout item Desc to the hardpoint named Hardpoint.
    void SetItemHardpoint(EquipDesc* desc, char const* hardpoint);
    // FUN_004c6a50 (RET 0xc) -- point the view at Item (null clears it). An internal item is
    // shown by its hardpoint class when Mode is 0 or 2, otherwise by good; a mounted one by its
    // archetype and the instance on its hardpoint. bFlag goes to the view's select calls.
    bool ShowItem(EquipDesc const* item, bool flag, int mode);
    // FUN_004c6b80 (RET 4) -- replace the loadout with Source's items in display order.
    void SortFrom(EquipDescList const* source);
    // FUN_004c6e70 -- hand the loadout to the view again.
    void RefreshView();

    void SetNameText(CWinControl* nameText) { m_NameText = nameText; }
    void SetFrame(CWinControl* frame) { m_Frame = frame; }
    EquipDescList const& GetLoadout() const { return m_Loadout; }
    // The inventory window changes and selects loadout items in place.
    EquipDescList& GetLoadout() { return m_Loadout; }

public:
    CShipViewControl* ShipView;  // +0x00
private:
    CWinControl* m_NameText;       // +0x04
public:
    CWinControl* DamageBar;      // +0x08
private:
    CWinControl* m_Frame;          // +0x0c
public:
    CWinControl* Toggle;         // +0x10
    CWinControl* InfoText;       // +0x14
    unsigned ShipArchID;        // +0x18
private:
    EquipDescList m_Loadout;      // +0x1c
    unsigned char m_DPConnect;   // +0x28 -- LoadShip's flag for the view's LoadShip

private:
    InventoryShipModel(InventoryShipModel const&) = delete;
    InventoryShipModel& operator=(InventoryShipModel const&) = delete;
};

// DAT_0067339c -- CreateID("insufficient_cargo_space") (static init LAB_004c6120).
// Defined in NNInventory.cpp.
extern unsigned g_NNInsufficientCargoSpaceID;

// FUN_004c6f70 (cdecl) -- what the base market pays for the items of List (only those whose
// owner +0x24 is Owner, when Owner is set); 0 when the player is not docked or the base has
// no market. Saved is the loadout that decides the used-goods discount.
int NNLoadoutResaleValue(EquipDescList const* list, InventoryShipModel const* owner,
                         EquipDescList* saved);
// FUN_004c6e90 (cdecl) -- what the base market pays for ShipArchId's hull: ftol(price); with
// bApplyCondition, ftol(ftol(price * mean collision-group health * hull scale) * 0.8). 0 when
// there is no ship, the player is not docked or the ship has no good.
int NNShipResaleValue(unsigned shipArchID, bool applyCondition);
