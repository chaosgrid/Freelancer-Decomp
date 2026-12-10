// The mission board of a base: the list of offered missions, the text of the selected one and
// the accept button.
//
// Retail: freelancer.exe, Client\nn\NN_MissionVendor.cpp, class NN_MissionVendor.

#pragma once

// Up to five rows of the base's mission offers (the LocationController's MissionVendorProperties
// bucket, copied once by LoadOffers), a scroll bar, the selected offer's text, its icon and a
// video window whose material "MV_vidmaterial" gets the offer's icon texture swapped in.

#include "Interface/EventHandler.h"
#include "Common/Graphics/SwappedMaterial.h"
#include "Interface/WinControl.h"

#include "Common/FmtStr.h"
#include "Server/Pub.h"

#include <stdint.h>
#include <string>

class MissionVendorAcceptanceInfo;
class MissionVendorProperties;
class CRichTextWin;
class CUIScroll;

// Why the base has no offers (Create's no-missions text). Its only writer is the
// GFMISSIONVENDORWHYEMPTY message, IClientImpl::SendServerGFMissionVendorWhyEmpty
// (IClientImpl.cpp).
extern MVEmptyReason g_MissionVendorNoMissionsReason;

class CNNMissionVendor : public CWinControl, public CEventHandler
{
public:
    // (context, accepted): 0 when the window is closed or cancelled, 1 on accept. Nothing sets
    // m_ResultCallback or m_ResultContext besides the constructor's zero.
    typedef void (*ResultCallback)(void* context, int accepted);

    CNNMissionVendor();
    ~CNNMissionVendor() override;

    // Every control, the offers, Win3D's Create last.
    bool Create(CWin3D* newParent, void* data) override;
    // Win3D's Update, then a close requested by OnAcceptResult.
    void Update() override;
    // Row layers and the two frame columns, then WinControl's Draw.
    void Draw() override;
    // Clicks (WIN_NOTIFY_CLICK), hover (WIN_NOTIFY_HIGHLIGHT / WIN_NOTIFY_UNHIGHLIGHT), scroll
    // (WIN_NOTIFY_SCROLL_VALUE), close (WIN_PROP_CLOSE_FROM_OUTSIDE); returns 0.
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // The CEventHandler face: USER_STACKABLE_CANCEL closes the window.
    bool OnEvent(unsigned msgID) override;

    // The NavBar's service closed, then the window and its children deleted. Caller: another
    // window's destructor, on the window found by the name "NN_MissionVendor".
    void CloseWindow();

    // The server's answer to an accept: an accepted offer closes the window at the next Update,
    // otherwise the selection is cleared and the reason is shown. Caller: the
    // GFMISSIONVENDORACCEPTANCE message (IClientImpl.cpp).
    static void OnAcceptResult(MissionVendorAcceptanceInfo const& result);

private:
    Vector m_BasePosition;                  // {0, -0.1, -1.498}, set by Create
    ResultCallback m_ResultCallback;
    void* m_ResultContext;
    unsigned char m_CloseRequested;         // OnAcceptResult -> Update
    // MV_videoscreen.3db's material group; the ctor leaves it unwritten
    int m_MaterialGroup;
    std::string m_VideoTexture;             // the swapped-in texture name
    SwappedMaterial m_VideoMaterial;        // "MV_vidmaterial"
    int m_ScrollOffset;                     // first offer in row 0
    // The original has an int here that the constructor and LoadOffers() zero; nothing reads it.
    int m_Selected;                         // offer index, -1 none
    FmtStr m_StatusText;                    // the full text without a selection
    MissionVendorProperties* m_Offers;      // new[] copy of the bucket
    int m_OfferCount;
    char const** m_IconPaths;               // 7 mesh paths (operator_new(0x1c))
    unsigned m_IconPathCount;               // 7
    CWinControl* m_AcceptButton;            // "MissionVendorAcceptButton"
    CWinControl* m_CloseButton;             // "MissionVendorCloseButton"
    CWinControl* m_Title;                   // "MissionVendorTitle"
    CWinControl* m_SummaryIcons[5];         // "MissionVendorSummaryIcon%d"
    CWinControl* m_IconFrames[5];           // "MissionVendorIconFrame%d"
    CWinControl* m_SummaryBoxes[5];         // "MissionVendorSummaryBox%d"
    CWinControl* m_SummaryDests[5];         // "MissionVendorSummaryDest%d" (offer Title)
    CWinControl* m_SummaryTitles[5];        // "MissionVendorSummaryTitle%d" (offer Description)
    CWinControl* m_SummaryRewards[5];       // "MissionVendorSummaryReward%d"
    CUIScroll* m_SummaryScroll;             // "MissionVendorSummaryScroll"
    CWinControl* m_MissionDest;             // "MissionVendorMissionDest"
    CWinControl* m_MissionTitle;            // "MissionVendorMissionTitle"
    CWinControl* m_MissionReward;           // "MissionVendorMissionReward"
    CRichTextWin* m_FullText;               // "MissionVendorMissionFullText"
    // The original has a dword here that nothing writes or reads.
    CWinControl* m_MissionReject;           // "MissionVendorMissionReject"
    // The original has a dword here that nothing writes or reads.
    int m_Hovered;                          // offer index under the mouse, -1 none
    int m_Clicked;                          // row last clicked, -1 none
    CWinControl* m_MissionIcon;             // "MissionVendorIcon"
    CWinControl* m_Background;              // "MissionVendorBackground"
    unsigned char m_NoMissions;

private:
    // Copy the current base's offers, rows from the top, select offer 0.
    void LoadOffers();
    // Fill the five rows from m_ScrollOffset.
    void RefreshRows();
    // The selected offer's texts (or m_StatusText), then UpdateVideo.
    void ShowSelected();
    // The selected offer's texture in the video window and its icon.
    void UpdateVideo();
    // The string cleared, the swap released, the string cleared again, the swap's fields zeroed.
    void ResetVideo();
    // The three KnowledgeMapRevealFmtStr calls on the selected offer (Create, a click,
    // OnAcceptResult).
    void RevealSelectedOffer();
    // The control of a row in a column of row controls, null for a row outside 0..4.
    static CWinControl* RowControl(CWinControl* const (&column)[5], int row);

    CNNMissionVendor(CNNMissionVendor const&) = delete;
    CNNMissionVendor& operator=(CNNMissionVendor const&) = delete;
};
