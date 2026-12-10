// The cargo scan window the target panel opens: an NN_Inventory in commodity mode that lists the
// scanned ship's cargo instead of the player's, with the player cash, jettison button, ship-view
// toggle, cargo label and full cargo bar hidden.
//
// Opened from the target HUD through OpenNNScanner. CNNScanner derives from CNNInventory.
//
// Retail: freelancer.exe, class NN_Scanner.

#pragma once

#include "Interface/EventHandler.h"
#include "NeuroNet/Economy/NNInventory.h"

class CNNScanner : public CNNInventory, public CEventHandler
{
public:
    CNNScanner();
    ~CNNScanner() override;

    // CNNInventory's Create, then (on success) bind the
    // controls, the title ids 0xbcb, hide the controls a scan does not use and switch to the
    // commodity filter; RegisterEvent(USER_CANCEL) either way.
    bool Create(CWin3D* newParent, void* data) override;
    // Close when the scan can no longer stand, otherwise the child walk
    // and the rows of the scanned cargo.
    void Update() override;
    // WIN_MSG_HIDE plays UI_SOUND_END_SCAN and closes the window; anything else goes to
    // CNNInventory.
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;
    // WIN_NOTIFY_CLICK on the close button, INV_SCANNER_PROP_SET_CARGO (a = the cargo list,
    // b = the scanned ship's archetype), INV_SCANNER_PROP_SHOW; then CNNInventory's SetProperty.
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;
    // True; CNNInventory reads it to tell the scan window apart.
    bool IsScanner() override;

    // USER_CANCEL closes the window.
    bool OnEvent(unsigned msgID) override;

private:
    EquipDescList m_ScannedCargo;

private:
    CNNScanner(CNNScanner const&) = delete;
    CNNScanner& operator=(CNNScanner const&) = delete;
};

// Opens the NN_Scanner window on cargo, the cargo of the ship whose archetype is shipArchID.
// Called from the target HUD.
void OpenNNScanner(EquipDescList const* cargo, unsigned shipArchID);
