// The cargo scan window the target panel opens: an NN_Inventory in commodity mode that lists the
// scanned ship's cargo instead of the player's, with the player cash, jettison button, ship-view
// toggle, cargo label and full cargo bar hidden.
//
// Opened by HUD_Target (FUN_004e54c0 -> FUN_004b6b60). CNNScanner derives from CNNInventory.
//
// Retail: freelancer.exe, class NN_Scanner.

#pragma once

// Layout (size 0x984, WINFACTORY Create FUN_004b7270 = operator_new(0x984)):
//   +0x000 NN_Inventory (0x974)
//   +0x974 Event::Handler face (vftable 0x005d5604)
//   +0x978 EquipDescList -- the scanned cargo (VC6 list: allocator byte, +0x97c head,
//          +0x980 size)
//
// vftable 0x005d561c (NN_Inventory's 47 slots) overrides:
//    0 FUN_004b6c60 scalar deleting dtor (dtor FUN_004b6c80)
//    9 FUN_004b6d40 Create      11 LAB_004b6e30 Update      23 LAB_004b7180 ProcessMessage
//   42 LAB_004b7050 SetProperty 46 FUN_004b6c50 IsScanner
// Event::Handler vftable 0x005d5604: slot 0 FUN_004b71c0 OnEvent.
//
// WINFACTORY<NN_Scanner> vftable 0x005d56dc, Create FUN_004b7270 (see nn_scanner.cpp).

#include "Interface/event_handler.h"
#include "NeuroNet/Economy/nn_inventory.h"

#include "common_goods.h"

class CNNScanner : public CNNInventory, public CEventHandler
{
public:
    // Inlined in FUN_004b7270 (0x004b72af), after the NN_Inventory ctor FUN_00477cf0.
    CNNScanner();
    // FUN_004b6c80 -- the list, the handler (FUN_00576010), then FUN_00477da0.
    ~CNNScanner() override;

    // slot 9 FUN_004b6d40 (RET 8) -- NN_Inventory's Create, then (on success) bind the
    // controls, the title ids 0xbcb, hide the controls a scan does not use and switch to the
    // commodity filter; RegisterEvent(0xf) either way.
    bool Create(CWin3D* newParent, void* data) override;
    // slot 11 LAB_004b6e30 -- close when the scan can no longer stand, otherwise the child walk
    // and the rows of the scanned cargo.
    void Update() override;
    // slot 23 LAB_004b7180 (RET 0xc) -- 0xef02: UI sound 0xe and FUN_0047ad20; else NN_Inventory.
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;
    // slot 42 LAB_004b7050 (RET 0xc) -- 0x26 on the close button, 0x49 (A = the cargo list,
    // B = the scanned ship's archetype), 0x4a (show); then NN_Inventory's SetProperty.
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;
    // slot 46 FUN_004b6c50 -- true (read by NN_Inventory at 0x0047f6bf).
    bool IsScanner() override;

    // Event::Handler slot 0 FUN_004b71c0 (RET 4) -- command 0xf closes the window.
    bool OnEvent(unsigned msgID) override;

    EquipDescList m_ScannedCargo;  // +0x978

private:
    CNNScanner(CNNScanner const&) = delete;
    CNNScanner& operator=(CNNScanner const&) = delete;
};

// FUN_004b6b60 (cdecl) -- open the NN_Scanner window on Cargo, the cargo of the ship whose
// archetype is ShipArchId. Caller: HUD_Target FUN_004e54c0 (0x004e55b1).
void OpenNNScanner(EquipDescList const* cargo, unsigned shipArchID);
