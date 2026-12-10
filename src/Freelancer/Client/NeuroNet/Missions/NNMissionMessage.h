// The server pop-up window of the NeuroNet screens, with two uses: the cargo-scan notice (a ship
// is scanning the player's cargo; Drop Cargo or Cancel) and the mission pop-up (a title and text
// with Yes, No, Later or Ok buttons whose answer goes back through IServer::PopUpDialog).
//
// The same retail file's voice queue is NNMessaging.h.
//
// Retail: freelancer.exe, Client\nn\NN_Messaging.cpp, class NeuroNetMissionMessage.

#pragma once

// g_NNMissionMessage (NNModal.h) is the open window, which the constructor sets and the
// destructor clears. NNMissionMessageDestroy (NNModal.cpp) tears it down.
//
// One window, two uses, picked by the builder's kind (copied to m_Kind by Create):
//   kind 4 -- the scan notice (NNMissionMessageShowScanNotice): a ship is scanning the player's
//             cargo; "Drop Cargo" jettisons the scanned good, "Cancel" closes. It closes by
//             itself after 20 s, and at the next frame once the scanner is gone or hostile.
//   kind 6 -- the mission pop-up (NNMissionMessagePopUp): a title and a text from the server,
//             with Yes / No / Later / Ok buttons picked by the POP_UP_BUTTON_* bits.
//             The answer goes back through IServer::PopUpDialog as 1 / 2 / 4 / 8.

#include "Interface/WinControl.h"

#include "Common/FmtStr.h"

#include <stddef.h>
#include <stdint.h>

class CRichTextWin;

class CNNMissionMessage : public CWinControl  // retail: NeuroNetMissionMessage
{
public:
    // Sets g_NNMissionMessage.
    CNNMissionMessage();
    ~CNNMissionMessage() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    // WIN_NOTIFY_CLICK: a button was clicked
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

private:
    unsigned char m_SavedCursorDrawFlag; // NNModalPauseGame's result (kind 6, in space)
    CWinControl* m_CloseButton;        // "MissionCloseButton"
    CWinControl* m_Title;              // "MissionMessageTitle"
    CRichTextWin* m_Text;              // "MissionMessageText"
    // The original has an int here that nothing writes or reads.
    CWinControl* m_DropCargoButton;    // "DropCargoButton" (kind 4)
    CWinControl* m_DropCargoText;      // "DropCargoText"
    CWinControl* m_CancelButton;       // "DCCancelButton"
    CWinControl* m_CancelText;         // "DCCancelText"
    CWinControl* m_YesButton;          // "MMYesButton" (kind 6, POP_UP_BUTTON_YES)
    CWinControl* m_NoButton;           // "MMNoButton" (POP_UP_BUTTON_NO)
    CWinControl* m_LaterButton;        // "MMLaterButton" (POP_UP_BUTTON_LATER)
    CWinControl* m_OkButton;           // "MMOkButton" (POP_UP_BUTTON_CLOSE)
    int m_Kind;                       // the builder's kind when Create ran
    float m_Elapsed;                  // kind 4: seconds shown (ctor 0)
    unsigned char m_PausedGame;      // Create paused the game (NNModalPauseGame); ctor 0

private:
    CNNMissionMessage(CNNMissionMessage const&) = delete;
    CNNMissionMessage& operator=(CNNMissionMessage const&) = delete;
};

// The scan notice: scannerID is scanning the player's goodID. Builds mad-lib 0x51e {good,
// ids 0x3ca, the player's count of it, ids 0x3cb} as the message text, closes any open message
// and opens kind 4. Caller: the server's cargo-scan message, only with a player ship.
void NNMissionMessageShowScanNotice(unsigned scannerID, unsigned goodID);

// The mission pop-up: title and buttons stored, the main button's open panel dropped, any open
// message closed, text stored, kind 6 opened. Caller: the server's pop-up message.
void NNMissionMessagePopUp(FmtStr const* title, FmtStr const* text, unsigned buttons);
