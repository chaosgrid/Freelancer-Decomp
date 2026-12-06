// The mission board of a base: the list of offered missions, the text of the selected one and
// the accept button.
//
// RTTI NN_MissionVendor : WinControl, Event::Handler.
//
// Retail: freelancer.exe, Client\nn\NN_MissionVendor.cpp, class NN_MissionVendor
// (0048b280..0048d6b6).

#pragma once

// RTTI .?AVNN_MissionVendor@@ : WinControl, Event::Handler. operator_new(0x45c) (0x0048d638).
// WINFACTORY<NN_MissionVendor> DAT_00671ffc "NN_MissionVendor": static init LAB_0048b2b0 (ctor
// FUN_0048d5b0, the WINFACTORY ctor inlined, vftable 0x005d2d90; atexit LAB_0048b2d0 ->
// FUN_00579380); Create FUN_0048d620.
//
// vftable 0x005d26bc -- WinControl's with these overrides:
//   0 FUN_0048b4f0 scalar deleting dtor (FUN_0048b510), 9 LAB_0048b6e0 Create, 11 LAB_0048d440
//   Update, 13 FUN_0048d360 Draw, 42 LAB_0048c460 SetProperty.
// IDataViewOwner face +0x7c: vftable 0x005d26ac (WinControl's).
// Event::Handler face +0x32c: vftable 0x005d26a4, slot 0 LAB_0048d540.
//
// Up to five rows of the base's mission offers (the LocationController's MissionVendorProperties
// bucket, copied once by LoadOffers), a scroll bar, the selected offer's text, its icon and a
// video window whose material "MV_vidmaterial" gets the offer's icon texture swapped in.
//
// Layout: retail's, except that the std::string at +0x34c is the current CRT's (retail's VC6
// string is 0x10 bytes); every later member sits MISSION_VENDOR_STRING_DELTA bytes further on. The
// comments give retail offsets. The row arrays +0x3b0..+0x458 keep retail's relative layout,
// which Draw depends on (it indexes them out of range, see RowDword).

#include "Interface/EventHandler.h"
#include "Common/Graphics/SwappedMaterial.h"
#include "Interface/WinControl.h"

#include "Common/FmtStr.h" // FmtStr
#include "Server/Pub.h"    // MVEmptyReason

#include <stddef.h>
#include <stdint.h>
#include <string>

class MissionVendorAcceptanceInfo;
class MissionVendorProperties;
class CRichTextWin;
class CUIScroll;

// DAT_00672038 -- why the base has no offers (Create's no-missions text). Its only writer is
// LAB_00437a40 (RET 8, the second argument): IClient slot 42 (ch2 0x5a
// GFMISSIONVENDORWHYEMPTY), ported as IClientImpl::SendServerGFMissionVendorWhyEmpty
// (IClientImpl.cpp).
extern MVEmptyReason g_MissionVendorNoMissionsReason;

class CNNMissionVendor : public CWinControl, public CEventHandler
{
public:
    // cdecl (Context, bAccepted): 0 when the window is closed or cancelled, 1 on accept. No
    // writer of +0x33c / +0x340 exists in freelancer.exe besides the ctor's zero.
    typedef void (*ResultCallback)(void* context, int accepted);

    // FUN_0048b2e0.
    CNNMissionVendor();
    // FUN_0048b510 (FUN_0048b4f0 the scalar deleting wrapper).
    ~CNNMissionVendor() override;

    // slot 9 LAB_0048b6e0 (RET 8) -- every control, the offers, Win3D's Create last.
    bool Create(CWin3D* newParent, void* data) override;
    // slot 11 LAB_0048d440 -- Win3D's Update, then a close requested by OnAcceptResult.
    void Update() override;
    // slot 13 FUN_0048d360 -- row layers and the two frame columns, then WinControl's Draw.
    void Draw() override;
    // slot 42 LAB_0048c460 (RET 0xc) -- clicks (0x26), hover (0x2c / 0x2d), scroll (0x3e),
    // close (0x4e); returns 0.
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // Event::Handler face LAB_0048d540 (RET 4) -- USER_STACKABLE_CANCEL (0x10) closes the window.
    bool OnEvent(unsigned msgID) override;

    // FUN_0048c720 (thiscall) -- NavBar FUN_004424f0(0), then (for a non-null window) every
    // child, slot 10, delete. Caller: the destructor at 0x0044d580 (vftable 0x005cc0a4), on the
    // window FUN_0059da10("NN_MissionVendor") finds.
    void CloseWindow();

    // FUN_0048d4a0 (cdecl) -- the server's answer to an accept: bAccepted closes the window at
    // the next Update, otherwise the selection is cleared and the reason is shown. Caller:
    // FUN_004379b0, ch2 0x20 GFMISSIONVENDORACCEPTANCE (IClientImpl.cpp).
    static void OnAcceptResult(MissionVendorAcceptanceInfo const& result);

private:
    Vector m_BasePosition;               // +0x330 {0, -0.1, -1.498}, set by Create
    ResultCallback m_ResultCallback;      // +0x33c
    void* m_ResultContext;                 // +0x340
    unsigned char m_CloseRequested;       // +0x344 OnAcceptResult -> Update
    int m_MaterialGroup;                   // +0x348 MV_videoscreen.3db (FUN_0041c850); the ctor
                                         //        leaves it unwritten
    std::string m_VideoTexture;            // +0x34c the swapped-in texture name
    SwappedMaterial m_VideoMaterial;      // +0x35c "MV_vidmaterial"
    int m_ScrollOffset;                    // +0x370 first offer in row 0
    int Field_0x374;                     // +0x374 zeroed by the ctor and LoadOffers, never read
    int m_Selected;                        // +0x378 offer index, -1 none
    FmtStr m_StatusText;                   // +0x37c the full text without a selection
    MissionVendorProperties* m_Offers;     // +0x394 new[] copy of the bucket
    int m_OfferCount;                      // +0x398
    char const** m_IconPaths;              // +0x39c 7 mesh paths (operator_new(0x1c))
    unsigned m_IconPathCount;              // +0x3a0 7
    CWinControl* m_AcceptButton;            // +0x3a4 "MissionVendorAcceptButton"
    CWinControl* m_CloseButton;             // +0x3a8 "MissionVendorCloseButton"
    CWinControl* m_Title;                   // +0x3ac "MissionVendorTitle"
    CWinControl* m_SummaryIcons[5];         // +0x3b0 "MissionVendorSummaryIcon%d"
    CWinControl* m_IconFrames[5];           // +0x3c4 "MissionVendorIconFrame%d"
    CWinControl* m_SummaryBoxes[5];         // +0x3d8 "MissionVendorSummaryBox%d"
    CWinControl* m_SummaryDests[5];         // +0x3ec "MissionVendorSummaryDest%d" (offer +0x14)
    CWinControl* m_SummaryTitles[5];        // +0x400 "MissionVendorSummaryTitle%d" (offer +0x2c)
    CWinControl* m_SummaryRewards[5];       // +0x414 "MissionVendorSummaryReward%d"
    CUIScroll* m_SummaryScroll;             // +0x428 "MissionVendorSummaryScroll"
    CWinControl* m_MissionDest;             // +0x42c "MissionVendorMissionDest"
    CWinControl* m_MissionTitle;            // +0x430 "MissionVendorMissionTitle"
    CWinControl* m_MissionReward;           // +0x434 "MissionVendorMissionReward"
    CRichTextWin* m_FullText;               // +0x438 "MissionVendorMissionFullText"
    unsigned Field_0x43c;                // +0x43c not written or read by this class
    CWinControl* m_MissionReject;           // +0x440 "MissionVendorMissionReject"
    unsigned Field_0x444;                // +0x444 not written or read by this class
    int m_Hovered;                         // +0x448 offer index under the mouse, -1 none
    int m_Clicked;                         // +0x44c row last clicked, -1 none
    CWinControl* m_MissionIcon;             // +0x450 "MissionVendorIcon"
    CWinControl* m_Background;              // +0x454 "MissionVendorBackground"
    unsigned char m_NoMissions;           // +0x458

private:
    // FUN_0048c770 -- copy the current base's offers, rows from the top, select offer 0.
    void LoadOffers();
    // FUN_0048c8a0 -- fill the five rows from m_ScrollOffset.
    void RefreshRows();
    // FUN_0048cce0 -- the selected offer's texts (or m_StatusText), then UpdateVideo.
    void ShowSelected();
    // FUN_0048d140 -- the selected offer's texture in the video window and its icon.
    void UpdateVideo();
    // Port-only helper for the sequence inlined at 0x0048b593 and 0x0048d17c: the string
    // cleared, the swap released, the string cleared again, the swap's fields zeroed.
    void ResetVideo();
    // The three FUN_00459950 calls on the selected offer (Create, SetProperty 0x26,
    // OnAcceptResult).
    void RevealSelectedOffer();
    // Draw's `[this + Row*4 + 0x3c4]` / `+0x3d8` with Row outside 0..4 (a selection or hover
    // scrolled out of the rows): the dword that far from the array in retail's layout.
    uintptr_t RowDword(size_t arrayOffset, int index) const;

    struct LayoutCheck;

    CNNMissionVendor(CNNMissionVendor const&) = delete;
    CNNMissionVendor& operator=(CNNMissionVendor const&) = delete;
};

// Retail's VC6 std::string is 0x10 bytes; everything after +0x34c moves by the difference.
constexpr size_t MISSION_VENDOR_STRING_DELTA = sizeof(std::string) - 0x10;

struct CNNMissionVendor::LayoutCheck
{
    static_assert(offsetof(CNNMissionVendor, m_BasePosition) == 0x330, "NN_MissionVendor +0x330");
    static_assert(offsetof(CNNMissionVendor, m_MaterialGroup) == 0x348, "NN_MissionVendor +0x348");
    static_assert(offsetof(CNNMissionVendor, m_VideoTexture) == 0x34c, "NN_MissionVendor +0x34c");
    static_assert(offsetof(CNNMissionVendor, m_VideoMaterial) == 0x35c + MISSION_VENDOR_STRING_DELTA, "NN_MissionVendor +0x35c");
    static_assert(offsetof(CNNMissionVendor, m_StatusText) == 0x37c + MISSION_VENDOR_STRING_DELTA, "NN_MissionVendor +0x37c");
    static_assert(offsetof(CNNMissionVendor, m_AcceptButton) == 0x3a4 + MISSION_VENDOR_STRING_DELTA, "NN_MissionVendor +0x3a4");
    static_assert(offsetof(CNNMissionVendor, m_SummaryIcons) == 0x3b0 + MISSION_VENDOR_STRING_DELTA, "NN_MissionVendor +0x3b0");
    static_assert(offsetof(CNNMissionVendor, m_IconFrames) == 0x3c4 + MISSION_VENDOR_STRING_DELTA, "NN_MissionVendor +0x3c4");
    static_assert(offsetof(CNNMissionVendor, m_SummaryScroll) == 0x428 + MISSION_VENDOR_STRING_DELTA, "NN_MissionVendor +0x428");
    static_assert(offsetof(CNNMissionVendor, m_Hovered) == 0x448 + MISSION_VENDOR_STRING_DELTA, "NN_MissionVendor +0x448");
    static_assert(offsetof(CNNMissionVendor, m_NoMissions) == 0x458 + MISSION_VENDOR_STRING_DELTA, "NN_MissionVendor +0x458");
};
static_assert(sizeof(CNNMissionVendor) == 0x45c + MISSION_VENDOR_STRING_DELTA, "retail NN_MissionVendor is 0x45c bytes (operator_new 0x0048d638)");
