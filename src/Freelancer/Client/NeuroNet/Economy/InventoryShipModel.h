// InventoryShipModel, the inventory window's ship model (a member of CNNInventory): the ship view
// with its labels, the ship archetype and the loadout shown; and the base market's resale values
// of a loadout and of a hull.
//
// Retail: freelancer.exe (the source file name is not known).

#pragma once

#include "Common/EquipDesc.h"

class CShipViewControl;
class CWinControl;

// Pairs the CShipViewControl that shows the ship with the ship archetype and the loadout being
// shown (the player's, copied in by LoadShip), and the five ship-view labels BindControls looks
// up.
struct InventoryShipModel
{
    InventoryShipModel();
    // Frees the list; DPConnect and the view are left alone.
    ~InventoryShipModel();

    // Empty the loadout, DPConnect = 0, and clear the view's selection.
    void Clear();
    // Show the ship ShipArchID with source's loadout: reset the view,
    // store DPConnect, load the hull and source into the view, rebuild the loadout sorted, stamp
    // each good's owner, refresh the name label and the damage bar.
    void LoadShip(EquipDescList const* source, unsigned char newDPConnect);
    // The ship's hold size and the space the loadout occupies.
    void GetCargoCapacityAndUsed(float* outCapacity, float* outUsed) const;
    // Take count (0: all) of the loadout item desc points at; false
    // when desc is not an item of the loadout.
    bool RemoveItem(EquipDesc const* desc, int count);
    // Add count (0: desc's) of desc to the loadout, unequipped.
    bool AddItem(EquipDesc* desc, int count, bool playSound);
    // Mount count (0: desc's) of desc on hardpoint (the cargo bay or
    // one of the ship's hardpoints); false when it does not fit or the hardpoint is unknown.
    bool MountItem(EquipDesc* desc, CacheString const* hardpoint, int count, bool playSound);
    // The UI sound of an equipment class.
    static void PlayMountSound(unsigned archID);
    // Move the loadout item desc to the hardpoint named hardpoint.
    void SetItemHardpoint(EquipDesc* desc, char const* hardpoint);
    // Point the view at item (null clears it). An internal item is shown by its hardpoint class
    // when mode is NN_FILTER_WEAPONS or NN_FILTER_EQUIPMENT, otherwise by good; a mounted one by
    // its archetype and the instance on its hardpoint. flag goes to the view's select calls.
    bool ShowItem(EquipDesc const* item, bool flag, int mode);
    // Replace the loadout with source's items in display order.
    void SortFrom(EquipDescList const* source);
    // Hand the loadout to the view again.
    void RefreshView();

    CShipViewControl* ShipView;
    CWinControl* NameText;
    CWinControl* DamageBar;
    CWinControl* Frame;
    CWinControl* Toggle;
    CWinControl* InfoText;
    unsigned ShipArchID;
    EquipDescList Loadout;
    unsigned char DPConnect;   // LoadShip's flag for the view's LoadShip

private:
    InventoryShipModel(InventoryShipModel const&) = delete;
    InventoryShipModel& operator=(InventoryShipModel const&) = delete;
};

// CreateID("insufficient_cargo_space"). Defined in NNInventory.cpp.
extern unsigned g_NNInsufficientCargoSpaceID;

// What the base market pays for the items of list (only those whose
// Owner is owner, when owner is set); 0 when the player is not docked or the base has
// no market. saved is the loadout that decides the used-goods discount.
int NNLoadoutResaleValue(EquipDescList const* list, InventoryShipModel const* owner,
                         EquipDescList* saved);
// What the base market pays for shipArchID's hull: ftol(price); with
// applyCondition, ftol(ftol(price * mean collision-group health * hull scale) * 0.8). 0 when
// there is no ship, the player is not docked or the ship has no good.
int NNShipResaleValue(unsigned shipArchID, bool applyCondition);
