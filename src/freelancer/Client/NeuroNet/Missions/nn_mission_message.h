// The server pop-up window of the NeuroNet screens, with two uses: the cargo-scan notice (a ship
// is scanning the player's cargo; Drop Cargo or Cancel) and the mission pop-up (a title and text
// with Yes, No, Later or Ok buttons whose answer goes back through IServer::PopUpDialog).
//
// The same retail file's voice queue is nn_messaging.h.
//
// Retail: freelancer.exe, Client\nn\NN_Messaging.cpp, class NeuroNetMissionMessage
// (00489fe0..0048b280).

#pragma once

// RTTI .?AVNeuroNetMissionMessage@@ : WinControl, 0x36c bytes.
// WINFACTORY DAT_00671fb8 (static init LAB_00489fe0 -> FUN_0048b150, atexit LAB_0048a000),
// Create FUN_0048b1c0: operator_new(0x36c); vftable 0x005d24f4 (IDataViewOwner face 0x005d24e4
// at +0x7c); instance DAT_00671ff4 (g_NNMissionMessage, nn_modal.h), which the ctor sets and
// the dtor clears. NNMissionMessageDestroy (FUN_0048a130, nn_modal.cpp) tears it down.
//
// One window, two uses, picked by DAT_00671ff8 (copied to +0x360 by Create):
//   kind 4 -- the scan notice (FUN_0048a180, IClient slot 109): a ship is scanning the player's
//             cargo; "Drop Cargo" jettisons the scanned good, "Cancel" closes. It closes by
//             itself after 20 s, and at the next frame once the scanner is gone or hostile.
//   kind 6 -- the mission pop-up (FUN_0048a380, IClient slot 95): a title and a text from the
//             server, with Yes / No / Later / Ok buttons picked by DAT_00671f7c's bits 0..3.
//             The answer goes back through IServer::PopUpDialog as 1 / 2 / 4 / 8.
//
// vftable 0x005d24f4 -- WinControl's 0x005e5e44 with five overrides:
//   0 FUN_0048a420 (scalar deleting dtor around FUN_0048a440), 9 FUN_0048a4c0 Create,
//   11 FUN_0048adf0 Update, 13 FUN_0048af10 Draw, 42 LAB_0048af30 SetProperty.

#include "Interface/wincontrol_base.h"

#include "common_text.h"

#include <stddef.h>
#include <stdint.h>

class CRichTextWin;

class CNeuroNetMissionMessage : public CWinControl  // retail: NeuroNetMissionMessage
{
public:
    // Inlined into FUN_0048b1c0 (0x0048b1f9); sets DAT_00671ff4 = this.
    CNeuroNetMissionMessage();
    // FUN_0048a440
    ~CNeuroNetMissionMessage() override;

    // slot 9 FUN_0048a4c0 (RET 8)
    bool Create(CWin3D* newParent, void* data) override;
    // slot 11 FUN_0048adf0
    void Update() override;
    // slot 13 FUN_0048af10
    void Draw() override;
    // slot 42 LAB_0048af30 (RET 0xc) -- 0x26, a button was clicked
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    unsigned char m_SavedCursorDrawFlag; // +0x32c -- FUN_004a7670's result (kind 6, in space)
    unsigned char Pad32d[3];
    CWinControl* m_CloseButton;        // +0x330 "MissionCloseButton"
    CWinControl* m_Title;              // +0x334 "MissionMessageTitle"
    CRichTextWin* m_Text;              // +0x338 "MissionMessageText"
    int Field_0x33c;                // +0x33c -- never written or read by this class
    CWinControl* m_DropCargoButton;    // +0x340 "m_DropCargoButton" (kind 4)
    CWinControl* m_DropCargoText;      // +0x344 "m_DropCargoText"
    CWinControl* m_CancelButton;       // +0x348 "DCCancelButton"
    CWinControl* m_CancelText;         // +0x34c "DCCancelText"
    CWinControl* m_YesButton;          // +0x350 "MMYesButton" (kind 6, bit 0)
    CWinControl* m_NoButton;           // +0x354 "MMNoButton" (bit 1)
    CWinControl* m_LaterButton;        // +0x358 "MMLaterButton" (bit 2)
    CWinControl* m_OkButton;           // +0x35c "MMOkButton" (bit 3)
    int m_Kind;                       // +0x360 -- DAT_00671ff8 when Create ran
    float m_Elapsed;                  // +0x364 -- kind 4: seconds shown (ctor 0)
    unsigned char m_PausedGame;      // +0x368 -- Create paused the game (FUN_004a7670); ctor 0
    unsigned char Pad369[3];

private:
    CNeuroNetMissionMessage(CNeuroNetMissionMessage const&) = delete;
    CNeuroNetMissionMessage& operator=(CNeuroNetMissionMessage const&) = delete;
};

static_assert(sizeof(void*) != 4 || sizeof(CNeuroNetMissionMessage) == 0x36c,
              "retail CNeuroNetMissionMessage is 0x36c bytes (0x0048b1d8)");
static_assert(sizeof(void*) != 4 || offsetof(CNeuroNetMissionMessage, m_CloseButton) == 0x330,
              "CNeuroNetMissionMessage +0x330");
static_assert(sizeof(void*) != 4 || offsetof(CNeuroNetMissionMessage, m_DropCargoButton) == 0x340,
              "CNeuroNetMissionMessage +0x340");
static_assert(sizeof(void*) != 4 || offsetof(CNeuroNetMissionMessage, m_OkButton) == 0x35c,
              "CNeuroNetMissionMessage +0x35c");
static_assert(sizeof(void*) != 4 || offsetof(CNeuroNetMissionMessage, m_Kind) == 0x360,
              "CNeuroNetMissionMessage +0x360");
static_assert(sizeof(void*) != 4 || offsetof(CNeuroNetMissionMessage, m_PausedGame) == 0x368,
              "CNeuroNetMissionMessage +0x368");

// FUN_0048a180 (cdecl) -- the scan notice: ScannerId (DAT_00671f78) is scanning the player's
// GoodId (DAT_00671f74). Builds mad-lib 0x51e {good, ids 0x3ca, the player's count of it,
// ids 0x3cb} into DAT_00671f98, closes any open message and opens kind 4. Caller: IClient
// slot 109 (0x0053db53), only with a player ship.
void NNMissionMessageShowScanNotice(unsigned scannerID, unsigned goodID);

// FUN_0048a380 (cdecl) -- the mission pop-up: Title into DAT_00671f80, Buttons into
// DAT_00671f7c, NN_MainButton's open panel dropped (FUN_0045cef0), any open message closed,
// Text into DAT_00671f98, kind 6 opened. Caller: IClient slot 95 (0x0053c3ff).
void NNMissionMessagePopUp(FmtStr const* title, FmtStr const* text, unsigned buttons);
